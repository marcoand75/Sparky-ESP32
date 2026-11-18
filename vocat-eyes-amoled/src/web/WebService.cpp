// The web server library waits up to 5 s for a line, a POST, an ACK and a close:
// those values are baked into the prebuilt library, so they are not changed here.
// What keeps the device responsive is the shape of the traffic: one connection at a
// time, one request per frame, and "Connection: close" so no socket stays idle.

#include "WebService.h"

#include <Arduino.h>
#include <esp_heap_caps.h>
#include <WiFi.h>
#include <WebServer.h>
#include <uri/UriGlob.h>
#include <ArduinoJson.h>
#include <Preferences.h>
#include <LittleFS.h>
#include <FS.h>
#include <SD_MMC.h>
#include <WiFiClientSecure.h>
#include <Wire.h>
#include <math.h>

#include "../audio/Listener.h"
#include "../brain/Sensors.h"
#include "../brain/Metrics.h"
#include "../brain/Brain.h"
#include "../face/Acts.h"
#include "../app/Config.h"
#include "../app/InputMap.h"
#include "../app/Registry.h"
#include "../ble/BleManager.h"
#include "../ble/VideoStream.h"
#include "../core/Canvas.h"
#include "../net/Net.h"

// The framebuffer and the power state are owned by the shell (main.cpp).
extern Canvas canvas;
extern bool gLowPower;
#include "../ui/Settings.h"
// The live settings object also belongs to the shell (main.cpp).
extern Settings settings;
#include "../ui/NewsScreen.h"
#include "../ui/StreamScreen.h"
#include "../media/CameraStream.h"
#include "../ui/NetActivity.h"
#include "../brain/Perf.h"
#include "../hw/AmoledLcd.h"
#include "../audio/AudioIo.h"
#include "../audio/Player.h"
#include "../audio/Codec.h"
#include "../audio/Spectrum.h"
#include "../voice/GeminiLive.h"
#include "ChartJs.h"
#include "../../secrets.h"
#define MINIMP3_IMPLEMENTATION
#include <minimp3.h>

static WebServer *server = nullptr;
static Sensors *sensors_ = nullptr;
static GeminiLive *gemini_ = nullptr;
static Codec *codec_ = nullptr;
static Player *player_ = nullptr;

// Buffers of the voice chain, shared by its functions (they all run in the voice task:
// voiceTtsTask, one answer at a time). They are static ON PURPOSE: the task has 20 KB of
// stack and the streaming already needs a lot of it — an 8 KB buffer on the stack, plus the
// downmix one, overflowed the canary during a long answer (14 s of audio).
// The calls of the voice chain (diagnostic, read by /api/diag): how many times the answer's
// samples were handed to the player, with how many frames, at what rate.
static uint32_t gPaCalls = 0, gPaFrames = 0, gPaRate = 0, gPaCh = 0, gPaRet = 0;
static uint32_t gSrcFrames = 0;  // the source frames of the answer already handed to the player
static uint8_t gPcmBuf[8192];   // the PCM of the answer, before it is queued
static int16_t gDownmix[2048];  // the downmix of a stereo answer (mono in, mono out)
static WebService::SettingsApplyFn apply_ = nullptr;
static WebService::LevelsApplyFn levelsApply_ = nullptr;
static WebService::ScreenPowerFn screenApply_ = nullptr;
static WebService::AppJsonFn appJson_ = nullptr;
static WebService::AppOpenFn appOpen_ = nullptr;
static WebService::AppCloseFn appClose_ = nullptr;
static bool gScreenOn = true;

// Defined at the bottom of this file (large PROGMEM page).
extern const char kHtmlPage[];
extern const char kControlPage[];  // /control: the remote control page
extern const char kFacesPage[];    // /faces: the expressions, rendered in the browser
// The free handlers cannot reach the class members: the open callback is mirrored here.
static WebService::AppOpenFn gOpenAppById = nullptr;

// ---- audio playback state -----------------------------------------------------------
static File playFile_;
static bool playing_ = false;
static char playingName_[32] = {0};

// ---- upload / conversion progress ---------------------------------------------------
static volatile int gConvState = 0;  // 0 idle, 1 converting, 2 done, 3 error
static volatile int gConvPct = 0;    // 0..100
static char gConvName[28] = {0};

// Dedicated SD folders: /voki/audio (uploaded clips), /voki/music (SD library).
static const char *AUD_DIR = "/voki/audio";
static const char *MUS_DIR = "/voki/music";

static void sendJson(int code, const String &body) {
  if (!server) return;
  // No Nagle: a 100-byte answer must not wait for the ACK of the previous one.
  server->client().setNoDelay(true);
  // The UI is served by this device, so same-origin is enough. A wildcard CORS header
  // would expose Wi-Fi and stream credentials to unrelated pages on the LAN.
  server->sendHeader("Connection", "close");  // one socket per request, no keep-alive
  server->send(code, "application/json", body);
}

// ---- settings ------------------------------------------------------------------------
// There is ONE settings object in RAM, the one the shell owns (main.cpp): the scalars of
// /system.json (~40 bytes). The three lists are not in RAM: each handler loads the group
// it needs into a store allocated in PSRAM, works on it and frees it before answering, so
// a web request never keeps a list alive and never puts one on the loop stack.
static Settings &readSettings() { return settings; }

// Saves the system group. If the storage fails, the RAM is restored from the file, so the
// screen and the card never disagree.
static bool persistSettings() {
  if (Config::saveSystem(settings)) return true;
  settings.load();
  return false;
}

// ---- audio helpers -------------------------------------------------------------------
static String cleanName(const String &in) {
  String out;
  for (size_t i = 0; i < in.length() && out.length() < 24; i++) {
    char c = in[i];
    if (isalnum((unsigned char)c) || c == '-' || c == '_') out += c;
  }
  if (!out.length()) out = "clip";
  return out;
}

static String queryName() {
  if (!server) return "";
  String v = server->arg("name");  // query parameter ?name=...
  if (!v.length()) return "";
  return cleanName(v);
}

static String resolveClip(const String &name) {
  if (!name.length()) return "";
  for (size_t i = 0; i < name.length(); i++) {
    char c = name[i];
    if (!(isalnum((unsigned char)c) || c == '-' || c == '_' || c == '.')) return "";
  }
  const char *exts[] = {".vok", ".pcm", ".wav", ""};
  for (int i = 0; i < 4; i++) {
  String p = String(AUD_DIR) + "/" + name + exts[i];
  if (SD_MMC.exists(p)) return p;
  }
  return "";
}

static void stopPlayback(bool restoreVolume = true) {
  if (playFile_) playFile_.close();
  playing_ = false;
  playingName_[0] = 0;
  // The clip had its own volume: give the codec back to the face.
  if (restoreVolume && codec_) codec_->setVolume(readSettings().volume);
}

static bool startPlayback(const String &name) {
  stopPlayback(false);  // the caller has already set the clip volume
  String p = resolveClip(name);
  if (!p.length()) return false;
  playFile_ = SD_MMC.open(p, "r");
  if (!playFile_) return false;
  playing_ = true;
  strncpy(playingName_, name.c_str(), sizeof(playingName_) - 1);
  Metrics::log("play", name.c_str());
  Serial.printf("playback: %s\n", p.c_str());
  return true;
}

// Convert a PCM16 WAV to raw s16le 16 kHz mono. Supports mono/stereo and any rate
// (linear resample). Falls back to a direct copy for the fast path.
static float decodeSample(const uint8_t *p, uint16_t bits) {
  switch (bits) {
    case 8:  return ((int)p[0] - 128) / 128.0f;
    case 16: { int16_t v = (int16_t)(p[0] | (p[1] << 8)); return v / 32768.0f; }
    case 24: { int32_t v = (int32_t)((uint32_t)p[0] | ((uint32_t)p[1] << 8) | ((uint32_t)p[2] << 16)); if (v & 0x800000) v |= ~0xFFFFFF; return v / 8388608.0f; }
    case 32: { int32_t v = (int32_t)((uint32_t)p[0] | ((uint32_t)p[1] << 8) | ((uint32_t)p[2] << 16) | ((uint32_t)p[3] << 24)); return v / 2147483648.0f; }
    default: return 0.0f;
  }
}

static bool convertWavToVok(const String &in, const String &out) {
  File fi = SD_MMC.open(in, "r");
  if (!fi) return false;
  uint8_t h[12];
  if (fi.read(h, 12) != 12 || memcmp(h, "RIFF", 4) || memcmp(h + 8, "WAVE", 4)) {
    fi.close();
    return false;
  }
  uint16_t fmt = 0, ch = 0, bits = 0;
  uint32_t rate = 0, dataOff = 0, dataLen = 0;
  while (fi.position() + 8 <= fi.size()) {
    uint8_t ck[8];
    if (fi.read(ck, 8) != 8) break;
    uint32_t sz = (uint32_t)ck[4] | ((uint32_t)ck[5] << 8) | ((uint32_t)ck[6] << 16) | ((uint32_t)ck[7] << 24);
    uint32_t pos = fi.position();
    if (!memcmp(ck, "fmt ", 4)) {
      uint8_t f[40];
      uint32_t rd = sz < 40 ? sz : 40;
      if (fi.read(f, rd) != rd) break;
      fmt = (uint16_t)f[0] | ((uint16_t)f[1] << 8);
      ch = (uint16_t)f[2] | ((uint16_t)f[3] << 8);
      rate = (uint32_t)f[4] | ((uint32_t)f[5] << 8) | ((uint32_t)f[6] << 16) | ((uint32_t)f[7] << 24);
      bits = (uint16_t)f[14] | ((uint16_t)f[15] << 8);
      // WAVE_FORMAT_EXTENSIBLE: the real format is the first 2 bytes of the SubFormat GUID.
      if (fmt == 0xFFFE && rd >= 26) fmt = (uint16_t)f[24] | ((uint16_t)f[25] << 8);
    } else if (!memcmp(ck, "data", 4)) {
      dataOff = pos;
      dataLen = sz;
      break;
    }
    fi.seek(pos + sz + (sz & 1));
  }
  fi.close();
  if (!dataOff || !rate || !ch || bits == 0 || fmt != 1) return false;
  uint16_t bytes = bits / 8;
  if (bytes < 1) return false;

  fi = SD_MMC.open(in, "r");
  fi.seek(dataOff);
  uint32_t avail = fi.size() - dataOff;
  uint32_t len = dataLen < avail ? dataLen : avail;
  if (len < 2 || len > 4u * 1024 * 1024) {
    fi.close();
    return false;
  }
  uint8_t *raw = (uint8_t *)malloc(len);
  if (!raw) {
    fi.close();
    return false;
  }
  size_t rd = fi.read(raw, len);
  fi.close();
  if (rd != len) {
    free(raw);
    return false;
  }
  uint32_t frames = len / ((uint32_t)bytes * ch);
  File fo = SD_MMC.open(out, "w");
  if (!fo) {
    free(raw);
    return false;
  }
  if (rate == 16000 && ch == 1 && bits == 16) {
    fo.write(raw, len);  // already 16 kHz mono 16-bit
    fo.close();
    free(raw);
    return true;
  }
  if (frames < 2) {
    fo.close();
    free(raw);
    return false;
  }
  {
    float *mono = (float *)malloc(sizeof(float) * frames);
    if (!mono) {
      fo.close();
      free(raw);
      return false;
    }
    for (uint32_t i = 0; i < frames; i++) {
      if (ch == 1) {
        mono[i] = decodeSample(raw + i * bytes, bits);
      } else {
        float s = 0;
        for (uint16_t c = 0; c < ch; c++) s += decodeSample(raw + (i * ch + c) * bytes, bits);
        mono[i] = s / ch;
      }
    }
    double ratio = (double)rate / 16000.0;
    uint32_t outFrames = (uint32_t)((double)frames / ratio);
    if (outFrames == 0) outFrames = 1;
    const int CHUNK = 512;
    int16_t outBuf[CHUNK];
    for (uint32_t j = 0; j < outFrames; j += CHUNK) {
      uint32_t n = (outFrames - j) < CHUNK ? (outFrames - j) : CHUNK;
      for (uint32_t k = 0; k < n; k++) {
        double sp = (double)(j + k) * ratio;
        uint32_t i0 = (uint32_t)sp;
        float frac = (float)(sp - i0);
        if (i0 + 1 >= frames) i0 = frames - 2;
        float v = mono[i0] * (1.0f - frac) + mono[i0 + 1] * frac;
        int iv = (int)(v * 32767.0f);
        if (iv > 32767) iv = 32767;
        if (iv < -32768) iv = -32768;
        outBuf[k] = (int16_t)iv;
      }
      fo.write((uint8_t *)outBuf, n * sizeof(int16_t));
    }
    free(mono);
  }
  fo.close();
  free(raw);
  return true;
}

// Decode an MP3 to 16 kHz mono s16le, and save the ID3v2 APIC cover next to it.
static bool convertMp3ToVok(const String &in, const String &out, const String &coverBase) {
  File fi = SD_MMC.open(in, "r");
  if (!fi) return false;
  uint32_t n = fi.size();
  if (n < 16 || n > 4u * 1024 * 1024) {
    fi.close();
    return false;
  }
  uint8_t *data = (uint8_t *)heap_caps_malloc(n, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
  if (!data) data = (uint8_t *)malloc(n);
  if (!data) {
    fi.close();
    return false;
  }
  if (fi.read(data, n) != n) {
    free(data);
    fi.close();
    return false;
  }
  fi.close();

  uint32_t audioOff = 0;
  if (n > 10 && data[0] == 'I' && data[1] == 'D' && data[2] == '3') {
    uint32_t tagSize = ((data[6] & 0x7f) << 21) | ((data[7] & 0x7f) << 14) | ((data[8] & 0x7f) << 7) | (data[9] & 0x7f);
    uint32_t tagEnd = 10 + tagSize;
    if (tagEnd > n) tagEnd = n;
    uint32_t p = 10;
    while (p + 10 <= tagEnd) {
      uint32_t fsz;
      if (data[3] == 4)  // ID3v2.4: frame sizes are synchsafe
        fsz = ((data[p + 4] & 0x7f) << 21) | ((data[p + 5] & 0x7f) << 14) | ((data[p + 6] & 0x7f) << 7) | (data[p + 7] & 0x7f);
      else
        fsz = ((uint32_t)data[p + 4] << 24) | ((uint32_t)data[p + 5] << 16) | ((uint32_t)data[p + 6] << 8) | data[p + 7];
      if (fsz == 0 || p + 10 + fsz > tagEnd) break;
      if (!memcmp(data + p, "APIC", 4)) {
        uint32_t q = p + 10 + 1;  // skip text encoding
        char mime[32] = {0};
        uint32_t m = 0;
        while (q < p + 10 + fsz && data[q] && m < sizeof(mime) - 1) mime[m++] = data[q++];
        q++;     // null
        q += 1;  // picture type
        while (q < p + 10 + fsz && data[q]) q++;  // description (latin1)
        q++;
        if (q > p + 10 + fsz) q = p + 10 + fsz;
        uint32_t imgLen = (p + 10 + fsz) - q;
        if (imgLen > 0 && q + imgLen <= n) {
          String cp = coverBase + (strstr(mime, "png") ? ".png" : ".jpg");
          File cf = SD_MMC.open(cp, "w");
          if (cf) {
            cf.write(data + q, imgLen);
            cf.close();
            Serial.printf("mp3: cover %u bytes -> %s\n", (unsigned)imgLen, cp.c_str());
          }
        }
        break;
      }
      p += 10 + fsz;
    }
    audioOff = tagEnd;
  }

  mp3dec_t dec;
  mp3dec_init(&dec);
  const uint8_t *buf = data + audioOff;
  uint32_t bytes = (audioOff < n) ? (n - audioOff) : 0;
  File fo = SD_MMC.open(out, "w");
  if (!fo) {
    free(data);
    return false;
  }
  int16_t pcm[MINIMP3_MAX_SAMPLES_PER_FRAME];
  // 5.6 KB of scratch for a one-shot conversion: in the PSRAM, allocated once and kept
  // (the internal heap is what the decoder stack and the TLS need).
  static int16_t *outBuf = nullptr;
  static float *mono = nullptr;
  if (!outBuf) outBuf = (int16_t *)heap_caps_malloc(sizeof(int16_t) * 512, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
  if (!mono) mono = (float *)heap_caps_malloc(sizeof(float) * 1152, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
  if (!outBuf || !mono) {
    free(data);
    return false;
  }
  uint32_t outN = 0;
  mp3dec_frame_info_t info;
  uint64_t base = 0, k = 0;
  double step = 1.0;
  int guard = 0;
  Serial.printf("mp3: %u bytes, audioOff %u\n", (unsigned)n, (unsigned)audioOff);
  while (bytes > 0 && guard++ < 200000) {
    int samples = mp3dec_decode_frame(&dec, buf, bytes, pcm, &info);
    if ((guard % 50) == 0) Serial.printf("mp3: g%d bytes=%u samples=%d hz=%u fb=%d\n", guard, (unsigned)bytes, samples, info.hz, info.frame_bytes);
    if (samples <= 0 || info.frame_bytes <= 0 || (uint32_t)info.frame_bytes > bytes) {
      buf++;
      bytes--;
      continue;  // resync
    }
    if (info.hz < 8000) {  // invalid header: skip this frame (avoid step == 0)
      buf += info.frame_bytes;
      bytes -= info.frame_bytes;
      continue;
    }
    step = (double)info.hz / 16000.0;
    uint16_t ch = info.channels ? info.channels : 1;
    for (int i = 0; i < samples && i < 1152; i++) {
      mono[i] = (ch == 1) ? pcm[i] / 32768.0f : (pcm[2 * i] + pcm[2 * i + 1]) / 65536.0f;
    }
    while ((double)k * step < (double)(base + samples)) {
      double idx = (double)k * step - (double)base;
      if (idx < 0) idx = 0;
      uint32_t i0 = (uint32_t)idx;
      float frac = (float)(idx - i0);
      if (i0 >= (uint32_t)samples) i0 = samples - 1;
      float s0 = mono[i0];
      float s1 = (i0 + 1 < (uint32_t)samples) ? mono[i0 + 1] : mono[samples - 1];
      float v = s0 * (1.0f - frac) + s1 * frac;
      int iv = (int)(v * 32767.0f);
      if (iv > 32767) iv = 32767;
      if (iv < -32768) iv = -32768;
      outBuf[outN++] = (int16_t)iv;
      if (outN == 512) {
        fo.write((uint8_t *)outBuf, sizeof(outBuf));
        outN = 0;
      }
      k++;
    }
    base += samples;
    buf += info.frame_bytes;
    bytes -= info.frame_bytes;
  }
  if (outN) fo.write((uint8_t *)outBuf, outN * sizeof(int16_t));
  Serial.printf("mp3: done %llu samples\n", (unsigned long long)k);
  fo.close();
  free(data);
  return k > 0;
}

// minimp3 uses a ~16 KB stack scratch; run the decode on a big-stack task so the
// main loop task never overflows.
static volatile bool gConvDone = false;
static volatile bool gConvOk = false;
static char gConvIn[40], gConvOut[48], gConvCover[48];

static void mp3ConvTask(void *arg) {
  (void)arg;
  gConvOk = convertMp3ToVok(gConvIn, gConvOut, gConvCover);
  gConvDone = true;
  vTaskDelete(nullptr);
}

// Called once the upload is complete: convert (if WAV) and store as /audio/<name>.vok.
static void finalizeUpload(String name) {
  name = cleanName(name);
  gConvState = 1;
  gConvPct = 0;
  strncpy(gConvName, name.c_str(), sizeof(gConvName) - 1);
  gConvName[sizeof(gConvName) - 1] = 0;
  String tmp = String(AUD_DIR) + "/_upload.tmp";
  if (!SD_MMC.exists(tmp)) {
    sendJson(500, "{\"ok\":false,\"error\":\"no upload data\"}");
    return;
  }
  uint8_t h[4] = {0};
  File fi = SD_MMC.open(tmp, "r");
  if (fi) {
    fi.read(h, 4);
    fi.close();
  }
  bool riff = !memcmp(h, "RIFF", 4);
  bool mp3 = (h[0] == 'I' && h[1] == 'D' && h[2] == '3') || (h[0] == 0xFF && (h[1] & 0xE0) == 0xE0);
  String out = String(AUD_DIR) + "/" + name + ".vok";
  if (SD_MMC.exists(out)) SD_MMC.remove(out);
  bool ok = false;
  if (riff) {
    ok = convertWavToVok(tmp, out);
  } else if (mp3) {
    strncpy(gConvIn, tmp.c_str(), sizeof(gConvIn) - 1);
    gConvIn[sizeof(gConvIn) - 1] = 0;
    strncpy(gConvOut, out.c_str(), sizeof(gConvOut) - 1);
    gConvOut[sizeof(gConvOut) - 1] = 0;
    String cover = String(AUD_DIR) + "/" + name;
    strncpy(gConvCover, cover.c_str(), sizeof(gConvCover) - 1);
    gConvCover[sizeof(gConvCover) - 1] = 0;
    gConvDone = false;
    gConvOk = false;
    // The conversion keeps its own decoder context (6.7 KB) and minimp3's 15 KB scratch on
    // the stack: 22 KB used, so 32 KB leaves a margin. It was 64 KB, more than half of the
    // free internal heap; when that allocation failed the task silently never started.
    // The task lives only for the conversion and is deleted at the end.
    TaskHandle_t conv = nullptr;
    if (xTaskCreatePinnedToCore(mp3ConvTask, "mp3conv", 32768, nullptr, 3, &conv, 1) != pdPASS) {
      Serial.printf("mp3: cannot create the conversion task (heap %u, largest %u)\n",
                    (unsigned)esp_get_free_heap_size(),
                    (unsigned)heap_caps_get_largest_free_block(MALLOC_CAP_INTERNAL));
      delay(10);
    }
    uint32_t t0 = millis();
    while (!gConvDone && (millis() - t0) < 20000) delay(10);
    ok = gConvOk;
  } else {
    ok = SD_MMC.rename(tmp, out);  // raw s16le 16 kHz mono
  }
  if (!ok) {
    // A WAV that could not be converted must be rejected: storing it raw would
    // make it play at 16 kHz (slow, distorted, header noise).
    if (SD_MMC.exists(tmp)) SD_MMC.remove(tmp);
    gConvState = 3;
    sendJson(415, "{\"ok\":false,\"error\":\"unsupported wav format (use PCM 8/16/24/32-bit)\"}");
    return;
  }
  if (SD_MMC.exists(tmp) && ok) SD_MMC.remove(tmp);
  if (ok) {
    Serial.printf("audio: stored %s (%s)\n", out.c_str(), riff ? "wav->pcm" : (mp3 ? "mp3->pcm" : "raw"));
    gConvState = 2;
    gConvPct = 100;
    sendJson(200, String("{\"ok\":true,\"name\":\"") + name + "\"}");
  } else {
    gConvState = 3;
    sendJson(500, "{\"ok\":false,\"error\":\"store failed\"}");
  }
}

// ---- HTTP handlers -------------------------------------------------------------------
static void handleRoot() {
  NetActivity::wifi();

  if (!server) return;
  server->client().setNoDelay(true);  // 33 KB of HTML: no Nagle, no 60 ms per packet
  server->sendHeader("Access-Control-Allow-Origin", "*");
  server->sendHeader("Connection", "close");  // one socket per request, no keep-alive
  server->send_P(200, "text/html", kHtmlPage);
}


// /faces: every expression of the firmware, with the geometry the glass uses. The page is
// generated from the table (the same numbers), so the preview is not a re-drawing.
static void handleFacesPage() {
  if (!server) return;
  NetActivity::wifi();
  server->client().setNoDelay(true);
  server->sendHeader("Cache-Control", "no-store");
  server->sendHeader("Connection", "close");
  server->send_P(200, "text/html", kFacesPage);
}

// /control: the remote control page (preview + buttons). It lives in PROGMEM like the
// main page, so it is always there, also on a device whose SD card is empty.
static void handleControlPage() {
  if (!server) return;
  NetActivity::wifi();
  server->client().setNoDelay(true);
  server->sendHeader("Access-Control-Allow-Origin", "*");
  server->sendHeader("Cache-Control", "no-store");
  server->sendHeader("Connection", "close");
  server->send_P(200, "text/html", kControlPage);
}

static void handleChartJs() {
  if (!server) return;
  server->client().setNoDelay(true);
  server->sendHeader("Access-Control-Allow-Origin", "*");
  server->sendHeader("Connection", "close");
  server->send_P(200, "text/javascript", kChartJs);
}

// The performance report, without the serial: the serial is the only way to see it today,
// and attaching the monitor is exactly what slows the board down. This is the measurement
// instrument for every optimisation (fps, per-stage averages, heap, largest block).
static void handleApiPerf() {
  NetActivity::wifi();
  char line[224];
  Perf::report(line, sizeof(line));
  JsonDocument doc;
  doc["ok"] = true;
  doc["perf"] = line;
  doc["heap"] = (uint32_t)ESP.getFreeHeap();
  doc["heapMin"] = (uint32_t)ESP.getMinFreeHeap();
  doc["largest"] = (uint32_t)heap_caps_get_largest_free_block(MALLOC_CAP_INTERNAL);
  doc["psram"] = (uint32_t)heap_caps_get_free_size(MALLOC_CAP_SPIRAM);
  doc["psramLargest"] = (uint32_t)heap_caps_get_largest_free_block(MALLOC_CAP_SPIRAM);
  String out;
  serializeJson(doc, out);
  sendJson(200, out);
}

static void handleApiInfo() {
  NetActivity::wifi();

  if (!sensors_) {
    sendJson(503, "{\"error\":\"no sensors\"}");
    return;
  }
  const SensorState &s = sensors_->state();
  JsonDocument doc;
  doc["device"] = "voki-esp32s3";
  doc["fw"] = "1.0.0";
  doc["uptime"] = (uint32_t)(millis() / 1000);
  // Bytes are useless on a page: the heap goes out in KB and the card in MB,
  // which is what the labels say (the old fields divided by 1024 but were labelled
  // "B", and the SD was in KB labelled "MB").
  doc["heapKb"] = (uint32_t)(ESP.getFreeHeap() / 1024);
  doc["heapMinKb"] = (uint32_t)(ESP.getMinFreeHeap() / 1024);
  doc["psramKb"] = (uint32_t)(ESP.getFreePsram() / 1024);
  doc["rtcValid"] = s.rtcValid;
  doc["time"] = String((int)s.clock.hour) + ":" + (s.clock.minute < 10 ? "0" : "") + String((int)s.clock.minute);
  doc["netOk"] = WiFi.status() == WL_CONNECTED;
  doc["ip"] = WiFi.localIP().toString();
  doc["rssi"] = (WiFi.status() == WL_CONNECTED) ? WiFi.RSSI() : 0;
  doc["ssid"] = WiFi.SSID();
  doc["sdTotalMb"] = (uint32_t)(SD_MMC.totalBytes() / (1024ULL * 1024ULL));
  doc["sdUsedMb"] = (uint32_t)(SD_MMC.usedBytes() / (1024ULL * 1024ULL));
  doc["screenOn"] = gScreenOn;
  // Power management, as the glass sees it: the CPU frequency changes in low power.
  doc["lowPower"] = gLowPower;
  doc["cpuMhz"] = (uint32_t)getCpuFrequencyMhz();
  // Battery: the PMU reports volts, amps and the state of charge every second. The
  // remaining time is an estimate (percent of the pack / the current draw): the PMU has
  // no capacity register, so the number comes from BATTERY_CAPACITY_MAH.
  const BatteryState &bat = s.battery;
  doc["battValid"] = bat.valid;
  doc["battPct"] = bat.valid ? (int)bat.percent : -1;
  doc["battMv"] = (int)bat.millivolts;
  doc["battMa"] = (int)bat.milliamps;
  doc["battCharging"] = bat.charging;
  doc["battUsb"] = bat.usbPresent;
  int etaMin = -1;
  if (bat.valid && !bat.charging) {
    // The PMU reports the current when its ADC does: with 0 mA (this board) the estimate
    // uses the average draw of Config.h, and the page marks it with a "~".
    int ma = bat.milliamps < -20 ? -bat.milliamps : BATTERY_AVG_MA;
    etaMin = (int)((BATTERY_CAPACITY_MAH * (bat.percent / 100.0f)) / ma * 60.0f);
  }
  doc["battEtaMin"] = etaMin;
  doc["batteryValid"] = s.battery.valid;
  doc["batteryPct"] = s.battery.percent;
  doc["batteryMv"] = s.battery.millivolts;
  doc["charging"] = s.battery.charging;
  doc["imuValid"] = s.imuValid;
  doc["micLevel"] = s.audioLevel;
  String out;
  serializeJson(doc, out);
  sendJson(200, out);
}

static void handleApiStats() {
  NetActivity::wifi();
  NetActivity::cpu();
  // ?hours=N: the aggregates of the window (24 h by default). Without it the old
  // session JSON is returned, which the dashboard still uses for the live ring.
  if (server->hasArg("hours")) {
    sendJson(200, Metrics::statsRangeJson((uint32_t)server->arg("hours").toInt()));
    return;
  }
  sendJson(200, Metrics::statsJson());
}

static void handleApiStatsExport() {
  NetActivity::wifi();
  if (!server) return;
  String csv = Metrics::historyCsv();
  server->sendHeader("Content-Disposition", "attachment; filename=\"metrics.csv\"");
  server->send(200, "text/csv", csv);
}

// The AXP2101 registers, raw: the battery readings were based on a wrong register map,
// and the only way to fix a map is to look at what the chip really answers.
static void handleApiPmu() {
  NetActivity::wifi();
  if (!server) return;
  JsonDocument doc;
  char hex[3 * 64 + 1];
  int o = 0;
  for (int r = 0x00; r < 0x40; r++) {
    Wire.beginTransmission(PMU_ADDR);
    Wire.write((uint8_t)r);
    uint8_t v = 0;
    if (Wire.endTransmission(false) == 0 && Wire.requestFrom(PMU_ADDR, (uint8_t)1) == 1) v = Wire.read();
    o += snprintf(hex + o, sizeof(hex) - o, "%02X%s", v, (r == 0x3F) ? "" : " ");
  }
  doc["regs"] = hex;
  String out;
  serializeJson(doc, out);
  sendJson(200, out);
}

// The power history: battery %, mA, USB and charging, oldest first (20 minutes).
static void handleApiPower() {
  NetActivity::wifi();
  if (!server) return;
  sendJson(200, Metrics::powerJson());
}

// ---- the configuration export ----------------------------------------------------------
// GET /api/config is a read-only compatibility export. It never contains passwords.
// The writable APIs are scoped and typed: /api/settings, /api/wifi/*, /api/streams/* and
// /api/news/sources. The old whole-document POST is intentionally disabled: it allowed a
// stale browser tab to overwrite newer changes.
static void handleApiConfigGet() {
  NetActivity::wifi();
  const Settings &s = readSettings();
  // The three lists are loaded only for this answer and freed before it is sent.
  NetworkStore *wifi = (NetworkStore *)Config::allocStore(sizeof(NetworkStore));
  FeedStore *feeds = (FeedStore *)Config::allocStore(sizeof(FeedStore));
  StreamStore *streams = (StreamStore *)Config::allocStore(sizeof(StreamStore));
  if (wifi) Config::loadWifi(*wifi);
  if (feeds) Config::loadFeeds(*feeds);
  if (streams) Config::loadStreams(*streams);
  JsonDocument doc;
  Config::toJson(s, wifi, feeds, streams, doc.to<JsonObject>(), false);
  String out;
  serializeJson(doc, out);
  free(wifi);
  free(feeds);
  free(streams);
  sendJson(200, out);
}

static void handleApiConfigPost() {
  NetActivity::wifi();
  sendJson(410, "{\"ok\":false,\"error\":\"whole-document config writes are disabled\"}");
}

// ---- streams ----------------------------------------------------------------------------
// The stream list has its own small API. Passwords never leave the device.
static void handleApiStreamsGet() {
  NetActivity::wifi();
  StreamStore *st = (StreamStore *)Config::allocStore(sizeof(StreamStore));
  if (!st) {
    sendJson(500, "{\"ok\":false,\"error\":\"out of memory\"}");
    return;
  }
  Config::loadStreams(*st);
  JsonDocument doc;
  JsonArray arr = doc["streams"].to<JsonArray>();
  int count = st->streamCount > STREAM_MAX ? STREAM_MAX : st->streamCount;
  for (int i = 0; i < count; i++) {
    JsonObject o = arr.add<JsonObject>();
    o["name"] = st->streams[i].name;
    o["url"] = st->streams[i].url;
    o["user"] = st->streams[i].user;
    o["hasPassword"] = st->streams[i].pass[0] != 0;
  }
  String out;
  serializeJson(doc, out);
  free(st);
  sendJson(200, out);
}

static void handleApiStreamsSave() {
  NetActivity::wifi();
  String body = server->arg("plain");
  JsonDocument doc;
  if (deserializeJson(doc, body) || doc.overflowed() || !doc["url"].is<const char *>()) {
    sendJson(400, "{\"ok\":false,\"error\":\"bad json\"}");
    return;
  }
  int index = doc["index"].is<int>() ? doc["index"].as<int>() : -1;
  StreamStore *st = (StreamStore *)Config::allocStore(sizeof(StreamStore));
  if (!st) {
    sendJson(500, "{\"ok\":false,\"error\":\"out of memory\"}");
    return;
  }
  Config::loadStreams(*st);
  int count = st->streamCount > STREAM_MAX ? STREAM_MAX : st->streamCount;
  if (index < 0) {
    if (count >= STREAM_MAX) {
      free(st);
      sendJson(409, "{\"ok\":false,\"error\":\"stream list is full\"}");
      return;
    }
    index = count++;
  } else if (index >= count) {
    free(st);
    sendJson(404, "{\"ok\":false,\"error\":\"stream not found\"}");
    return;
  }
  StreamSrc &x = st->streams[index];
  String name = doc["name"] | "camera";
  String url = doc["url"].as<String>();
  String user = doc["user"] | "";
  bool passPresent = doc["pass"].is<const char *>();
  String pass = passPresent ? String(doc["pass"].as<const char *>()) : String();
  bool keepPassword = !passPresent || doc["keepPassword"].as<bool>();
  if (!url.length() || url.length() >= sizeof(x.url) || name.length() >= sizeof(x.name) ||
      user.length() >= sizeof(x.user) || pass.length() >= sizeof(x.pass)) {
    free(st);
    sendJson(400, "{\"ok\":false,\"error\":\"invalid stream fields\"}");
    return;
  }
  snprintf(x.name, sizeof(x.name), "%s", name.c_str());
  snprintf(x.url, sizeof(x.url), "%s", url.c_str());
  snprintf(x.user, sizeof(x.user), "%s", user.c_str());
  if (!keepPassword) snprintf(x.pass, sizeof(x.pass), "%s", pass.c_str());
  st->streamCount = (uint8_t)count;
  bool stored = Config::saveStreams(*st);
  free(st);
  if (!stored) {
    sendJson(500, "{\"ok\":false,\"error\":\"storage failed\"}");
    return;
  }
  if (apply_) apply_(readSettings());
  sendJson(200, "{\"ok\":true,\"index\":" + String(index) + "}");
}

static void handleApiStreamsDelete() {
  NetActivity::wifi();
  String body = server->arg("plain");
  JsonDocument doc;
  if (deserializeJson(doc, body) || doc.overflowed() || !doc["index"].is<int>()) {
    sendJson(400, "{\"ok\":false,\"error\":\"bad json\"}");
    return;
  }
  int index = doc["index"].as<int>();
  StreamStore *st = (StreamStore *)Config::allocStore(sizeof(StreamStore));
  if (!st) {
    sendJson(500, "{\"ok\":false,\"error\":\"out of memory\"}");
    return;
  }
  Config::loadStreams(*st);
  int count = st->streamCount > STREAM_MAX ? STREAM_MAX : st->streamCount;
  if (index < 0 || index >= count) {
    free(st);
    sendJson(404, "{\"ok\":false,\"error\":\"stream not found\"}");
    return;
  }
  memmove(&st->streams[index], &st->streams[index + 1], (count - index - 1) * sizeof(StreamSrc));
  st->streamCount = (uint8_t)(count - 1);
  bool stored = Config::saveStreams(*st);
  free(st);
  if (!stored) {
    sendJson(500, "{\"ok\":false,\"error\":\"storage failed\"}");
    return;
  }
  if (apply_) apply_(readSettings());
  sendJson(200, "{\"ok\":true}");
}

// ---- news sources ------------------------------------------------------------------------
static void handleApiNewsSourcesGet() {
  NetActivity::wifi();
  FeedStore *f = (FeedStore *)Config::allocStore(sizeof(FeedStore));
  if (!f) {
    sendJson(500, "{\"ok\":false,\"error\":\"out of memory\"}");
    return;
  }
  Config::loadFeeds(*f);
  JsonDocument doc;
  JsonArray arr = doc["feeds"].to<JsonArray>();
  int count = f->feedCount > FEED_MAX ? FEED_MAX : f->feedCount;
  for (int i = 0; i < count; i++) {
    JsonObject o = arr.add<JsonObject>();
    o["name"] = f->feeds[i].name;
    o["url"] = f->feeds[i].url;
  }
  String out;
  serializeJson(doc, out);
  free(f);
  sendJson(200, out);
}

static void handleApiNewsSourcesPost() {
  NetActivity::wifi();
  String body = server->arg("plain");
  JsonDocument doc;
  if (deserializeJson(doc, body) || doc.overflowed() || !doc["feeds"].is<JsonArray>()) {
    sendJson(400, "{\"ok\":false,\"error\":\"bad json\"}");
    return;
  }
  // First pass: validate every entry. The file is written only when the whole list is
  // good, so a bad entry cannot leave half a list on the card.
  char names[FEED_MAX][20];
  char urls[FEED_MAX][100];
  uint8_t count = 0;
  for (JsonObject e : doc["feeds"].as<JsonArray>()) {
    if (count >= FEED_MAX) break;
    String url = e["url"] | "";
    String name = e["name"] | "news";
    if (!url.length() || url.length() >= sizeof(urls[0]) || name.length() >= sizeof(names[0])) {
      sendJson(400, "{\"ok\":false,\"error\":\"invalid feed fields\"}");
      return;
    }
    snprintf(names[count], sizeof(names[count]), "%s", name.c_str());
    snprintf(urls[count], sizeof(urls[count]), "%s", url.c_str());
    count++;
  }
  FeedStore *f = (FeedStore *)Config::allocStore(sizeof(FeedStore));
  if (!f) {
    sendJson(500, "{\"ok\":false,\"error\":\"out of memory\"}");
    return;
  }
  Config::loadFeeds(*f);
  for (int i = 0; i < count; i++) {
    snprintf(f->feeds[i].name, sizeof(f->feeds[i].name), "%s", names[i]);
    snprintf(f->feeds[i].url, sizeof(f->feeds[i].url), "%s", urls[i]);
  }
  f->feedCount = count;
  bool stored = Config::saveFeeds(*f);
  free(f);
  if (!stored) {
    sendJson(500, "{\"ok\":false,\"error\":\"storage failed\"}");
    return;
  }
  if (apply_) apply_(readSettings());
  sendJson(200, "{\"ok\":true,\"count\":" + String(count) + "}");
}

// POST /api/stream/play?i=N: opens the Camera page on the glass and starts that stream.
// The web page is the manager; the picture belongs to the robot.
static void handleApiStreamPlay() {
  NetActivity::wifi();
  int i = server->arg("i").toInt();
  if (i < 0) i = 0;
  // A stream started from the page must be visible: wake the glass first.
  WebService::setScreen(true);
  streamScreen.select(i);
  if (gOpenAppById) gOpenAppById((uint8_t)APP_STREAM);
  streamScreen.play();
  sendJson(200, String("{\"ok\":true,\"i\":") + i + ", \"status\":\"" +
                  CameraStream::status() + "\"}");
}

// The news page, for the web UI and for verifying a feed without the glass.
static void handleApiNews() {
  NetActivity::wifi();
  if (server->method() == HTTP_POST && server->arg("cmd") == "refresh") {
    newsScreen.requestRefresh();
    sendJson(200, "{\"ok\":true,\"refresh\":true}");
    return;
  }
  JsonDocument doc;
  doc["ok"] = true;
  // The fetch task writes the list from the other core: the lock keeps the two apart.
  newsScreen.lockState();
  doc["loading"] = newsScreen.loading();
  doc["count"] = newsScreen.itemCount();
  doc["error"] = newsScreen.error();
  JsonArray arr = doc["items"].to<JsonArray>();
  for (int i = 0; i < newsScreen.itemCount(); i++) {
    JsonObject o = arr.add<JsonObject>();
    o["t"] = newsScreen.itemTitle(i);
    o["s"] = newsScreen.itemSource(i);
  }
  newsScreen.unlockState();
  Serial.printf("news api: count=%d items=%p\n", newsScreen.itemCount(), (void *)&newsScreen);
  String out;
  serializeJson(doc, out);
  sendJson(200, out);
}

// The network state, as the badge sees it: the four states plus the retry counter.
static void handleApiNet() {
  NetActivity::wifi();
  JsonDocument doc;
  const char *st = Net::state() == NetState::CONNECTED   ? "connected"
                   : Net::state() == NetState::CONNECTING ? "connecting"
                   : Net::state() == NetState::SCANNING   ? "searching"
                   : Net::state() == NetState::FAILED     ? "failed"
                                                          : "idle";
  doc["state"] = st;
  doc["connected"] = Net::connected();
  doc["ssid"] = Net::ssid();
  doc["ip"] = Net::ip();
  doc["rssi"] = (int)Net::rssi();
  doc["attempts"] = Net::attempts();
  doc["maxAttempts"] = Net::maxAttempts();
  doc["reason"] = Net::reason();
  String out;
  serializeJson(doc, out);
  sendJson(200, out);
}

static void handleApiNetRetry() {
  NetActivity::wifi();
  Net::retry();
  sendJson(200, "{\"ok\":true}");
}

static void handleApiNetForget() {
  NetActivity::wifi();
  Net::clearCredentials();
  sendJson(200, "{\"ok\":true}");
}

// ---- Wi-Fi: scan and the saved list (the connectivity page) -----------------------------
// The scan is the one of the Net service: the page asks, then polls. The results are
// copied out of the service (it owns the radio), so the page never touches WiFi.
static void handleApiWifiScan() {
  NetActivity::wifi();
  if (server->method() == HTTP_POST) {
    Net::requestScan();
    sendJson(200, "{\"ok\":true}");
    return;
  }
  NetAp nets[24];
  int n = Net::scanResult(nets, 24);
  JsonDocument doc;
  doc["done"] = Net::scanDone();
  doc["busy"] = Net::scanBusy();
  JsonArray arr = doc["nets"].to<JsonArray>();
  for (int i = 0; i < n; i++) {
    JsonObject o = arr.add<JsonObject>();
    o["ssid"] = nets[i].ssid;
    o["rssi"] = (int)nets[i].rssi;
    o["open"] = nets[i].open;
  }
  String out;
  serializeJson(doc, out);
  sendJson(200, out);
}

// Adds or edits a saved network without interrupting the current link.
static void handleApiWifiSave() {
  NetActivity::wifi();
  String body = server->arg("plain");
  JsonDocument doc;
  if (deserializeJson(doc, body) || doc.overflowed() || !doc["ssid"].is<const char *>()) {
    sendJson(400, "{\"ok\":false,\"error\":\"bad json\"}");
    return;
  }
  String ssid = doc["ssid"].as<String>();
  String oldSsid = doc["oldSsid"].is<const char *>() ? String(doc["oldSsid"].as<const char *>()) : String();
  bool passPresent = doc["pass"].is<const char *>();
  String pass = passPresent ? String(doc["pass"].as<const char *>()) : String();
  bool keepPassword = !passPresent || doc["keepPassword"].as<bool>();
  if (!ssid.length() || ssid.length() >= sizeof(SavedNet{}.ssid) ||
      pass.length() >= sizeof(SavedNet{}.pass)) {
    sendJson(400, "{\"ok\":false,\"error\":\"invalid ssid or password\"}");
    return;
  }
  bool created = Net::savedIndex(ssid.c_str()) < 0;
  // A rename is an update, not a new network: the old SSID is the one that existed.
  if (created && oldSsid.length()) created = Net::savedIndex(oldSsid.c_str()) < 0;
  NetworkSaveResult result = Net::saveNetwork(ssid.c_str(), pass.c_str(), keepPassword,
                                               oldSsid.length() ? oldSsid.c_str() : nullptr);
  if (result == NetworkSaveResult::Invalid) {
    sendJson(400, "{\"ok\":false,\"error\":\"invalid ssid or password\"}");
    return;
  }
  if (result == NetworkSaveResult::Full) {
    sendJson(409, "{\"ok\":false,\"error\":\"saved network list is full\"}");
    return;
  }
  if (result == NetworkSaveResult::StorageFailed) {
    sendJson(500, "{\"ok\":false,\"error\":\"storage failed\"}");
    return;
  }
  // The SSID is user data: it can contain quotes or backslashes, so it goes through
  // ArduinoJson instead of being pasted into the JSON by hand.
  JsonDocument out;
  out["ok"] = true;
  out["created"] = created;
  out["ssid"] = ssid;
  String json;
  serializeJson(out, json);
  sendJson(200, json);
}

// Saves a network and starts connecting to it.
static void handleApiWifiConnect() {
  NetActivity::wifi();
  String body = server->arg("plain");
  JsonDocument doc;
  if (deserializeJson(doc, body) || doc.overflowed() || !doc["ssid"].is<const char *>()) {
    sendJson(400, "{\"ok\":false,\"error\":\"bad json\"}");
    return;
  }
  String ssid = doc["ssid"].as<String>();
  String pass = doc["pass"] | "";
  if (!ssid.length() || ssid.length() >= sizeof(SavedNet{}.ssid) ||
      pass.length() >= sizeof(SavedNet{}.pass)) {
    sendJson(400, "{\"ok\":false,\"error\":\"invalid ssid or password\"}");
    return;
  }
  NetworkSaveResult result = Net::setCredentials(ssid.c_str(), pass.c_str());
  if (result == NetworkSaveResult::Invalid) {
    sendJson(400, "{\"ok\":false,\"error\":\"invalid ssid or password\"}");
    return;
  }
  if (result == NetworkSaveResult::Full) {
    sendJson(409, "{\"ok\":false,\"error\":\"saved network list is full\"}");
    return;
  }
  if (result == NetworkSaveResult::StorageFailed) {
    sendJson(500, "{\"ok\":false,\"error\":\"storage failed\"}");
    return;
  }
  sendJson(200, "{\"ok\":true}");
}

static void handleApiWifiSaved() {
  NetActivity::wifi();
  JsonDocument doc;
  JsonArray arr = doc["list"].to<JsonArray>();
  int n = Net::savedCount();
  const char *current = Net::ssid();
  for (int i = 0; i < n; i++) {
    const NetSaved *e = Net::savedAt(i);
    if (!e) continue;
    JsonObject o = arr.add<JsonObject>();
    o["ssid"] = e->ssid;
    o["active"] = current[0] && !strcmp(current, e->ssid);
    o["connected"] = Net::connected();
    o["hasPassword"] = e->pass[0] != 0;
  }
  String out;
  serializeJson(doc, out);
  sendJson(200, out);
}

// Deletes by stable SSID. The old index form is accepted for compatibility, but the UI
// always sends the SSID.
static void handleApiWifiForget() {
  NetActivity::wifi();
  String ssid = server->arg("ssid");
  if (!ssid.length() && server->hasArg("i")) {
    int i = server->arg("i").toInt();
    const NetSaved *e = Net::savedAt(i);
    if (e) ssid = e->ssid;
  }
  if (!ssid.length()) {
    String body = server->arg("plain");
    JsonDocument doc;
    if (!deserializeJson(doc, body) && doc["ssid"].is<const char *>()) ssid = doc["ssid"].as<String>();
  }
  if (!ssid.length()) {
    sendJson(400, "{\"ok\":false,\"error\":\"ssid required\"}");
    return;
  }
  NetworkForgetResult result = Net::forgetSaved(ssid.c_str());
  if (result == NetworkForgetResult::NotFound) {
    sendJson(404, "{\"ok\":false,\"error\":\"network not found\"}");
    return;
  }
  if (result == NetworkForgetResult::Invalid) {
    sendJson(400, "{\"ok\":false,\"error\":\"invalid ssid\"}");
    return;
  }
  if (result == NetworkForgetResult::StorageFailed) {
    sendJson(500, "{\"ok\":false,\"error\":\"storage failed\"}");
    return;
  }
  JsonDocument out;
  out["ok"] = true;
  out["removed"] = true;
  out["ssid"] = ssid;
  String json;
  serializeJson(out, json);
  sendJson(200, json);
}

// ---- the glass, remotely: screenshot and input ---------------------------------------
// The framebuffer is in PSRAM and is 368x448 RGB565: a 24-bit BMP of it is 494 KB.
// It is streamed (the header first, then the rows), so it never sits in RAM as a
// whole: the browser gets an image it can show as it is, and the device keeps its
// 100 KB of internal heap.
static void handleApiScreenBmp() {
  NetActivity::wifi();
  if (!canvas.ready()) {
    sendJson(503, "{\"ok\":false,\"error\":\"no framebuffer\"}");
    return;
  }
  const int W = SCREEN_W, H = SCREEN_H;
  const size_t row = (size_t)W * 3;
  const size_t pixels = row * H;
  const size_t total = 54 + pixels;
  // The BMP header (BITMAPFILEHEADER + BITMAPINFOHEADER), little endian.
  uint8_t hdr[54] = {0};
  hdr[0] = 'B';
  hdr[1] = 'M';
  auto w32 = [&](int off, uint32_t v) {
    hdr[off] = (uint8_t)v;
    hdr[off + 1] = (uint8_t)(v >> 8);
    hdr[off + 2] = (uint8_t)(v >> 16);
    hdr[off + 3] = (uint8_t)(v >> 24);
  };
  auto w16 = [&](int off, uint16_t v) {
    hdr[off] = (uint8_t)v;
    hdr[off + 1] = (uint8_t)(v >> 8);
  };
  w32(2, (uint32_t)total);   // file size
  w32(10, 54);               // offset of the pixels
  w32(14, 40);               // size of the info header
  w32(18, (uint32_t)W);
  w32(22, (uint32_t)H);      // positive = bottom-up
  w16(26, 1);                // planes
  w16(28, 24);               // bits per pixel
  w32(34, (uint32_t)pixels); // image size

  server->setContentLength((size_t)total);
  server->send(200, "image/bmp", "");
  server->sendContent((const char *)hdr, sizeof(hdr));

  // One row at a time, bottom-up (the BMP order), converted from RGB565 to BGR888.
  uint8_t *rowBuf = (uint8_t *)ps_malloc(row);
  if (!rowBuf) {
    server->client().println();
    return;
  }
  const uint16_t *fb = canvas.pixels();
  for (int y = H - 1; y >= 0; y--) {
    const uint16_t *src = fb + (size_t)y * W;
    for (int x = 0; x < W; x++) {
      uint16_t p = src[x];
      uint8_t r = (uint8_t)(((p >> 11) & 0x1F) << 3);
      uint8_t g = (uint8_t)(((p >> 5) & 0x3F) << 2);
      uint8_t b = (uint8_t)((p & 0x1F) << 3);
      rowBuf[x * 3 + 0] = b;  // BMP is BGR
      rowBuf[x * 3 + 1] = g;
      rowBuf[x * 3 + 2] = r;
    }
    server->sendContent((const char *)rowBuf, row);
    // Yield every 32 rows: the TCP buffer drains and the loop task does not starve
    // the rest of the system (the display push, the audio).
    if ((y & 31) == 0) delay(1);
  }
  free(rowBuf);
  server->client().println();
}

// ---- a very small frame for the remote-control page --------------------------------
// The full BMP is 494 KB; the control page asks for one frame a second and must not
// compete with the glass. This returns the same picture sampled every `step` pixels
// (default 4 -> 92x112, ~31 KB), so the cost is a tenth of the full grab and the page can
// hold 1 fps over Wi-Fi without slowing the device.
static void handleApiScreenVlq() {
  NetActivity::wifi();
  if (!canvas.ready()) {
    sendJson(503, "{\"ok\":false,\"error\":\"no framebuffer\"}");
    return;
  }
  int step = server->arg("step").toInt();
  if (step < 2) step = 4;
  if (step > 8) step = 8;
  const int W = SCREEN_W / step;
  const int H = SCREEN_H / step;
  const size_t row = (size_t)W * 3;
  const size_t pad = (4 - (row & 3)) & 3;
  const size_t pitch = row + pad;
  const size_t pixels = pitch * H;
  const size_t total = 54 + pixels;

  uint8_t hdr[54] = {0};
  hdr[0] = 'B';
  hdr[1] = 'M';
  auto w32 = [&](int off, uint32_t v) {
    hdr[off] = (uint8_t)v;
    hdr[off + 1] = (uint8_t)(v >> 8);
    hdr[off + 2] = (uint8_t)(v >> 16);
    hdr[off + 3] = (uint8_t)(v >> 24);
  };
  auto w16 = [&](int off, uint16_t v) {
    hdr[off] = (uint8_t)v;
    hdr[off + 1] = (uint8_t)(v >> 8);
  };
  w32(2, (uint32_t)total);
  w32(10, 54);
  w32(14, 40);
  w32(18, (uint32_t)W);
  w32(22, (uint32_t)H);
  w16(26, 1);
  w16(28, 24);
  w32(34, (uint32_t)pixels);

  server->setContentLength((size_t)total);
  server->send(200, "image/bmp", "");
  // The whole frame is built in PSRAM and sent in one go: 112 small sendContent() calls
  // cost a TCP packet each and turned a 31 KB frame into 1.5 s on the wire.
  uint8_t *frame = (uint8_t *)ps_malloc(total);
  if (!frame) {
    server->sendContent((const char *)hdr, sizeof(hdr));
    server->client().println();
    return;
  }
  memcpy(frame, hdr, sizeof(hdr));
  uint8_t *out = frame + sizeof(hdr);
  const uint16_t *fb = canvas.pixels();
  for (int y = H - 1; y >= 0; y--) {
    const uint16_t *src = fb + (size_t)(y * step) * SCREEN_W;
    for (int x = 0; x < W; x++) {
      uint16_t p = src[x * step];
      out[x * 3 + 0] = (uint8_t)((p & 0x1F) << 3);          // B
      out[x * 3 + 1] = (uint8_t)(((p >> 5) & 0x3F) << 2);   // G
      out[x * 3 + 2] = (uint8_t)(((p >> 11) & 0x1F) << 3);  // R
    }
    for (size_t k = row; k < pitch; k++) out[k] = 0;
    out += pitch;
  }
  server->sendContent((const char *)frame, total);
  free(frame);
  server->client().println();
}

// A tap injected by the web. The coordinates are FACE UNITS, the same space the apps
// hit-test in: y runs from Canvas::fromPxY(0) (-44.9, the top of the panel) to
// fromPxY(448) (111). The old code validated against the pixel size and cast y to int,
// so a tap on the upper half of the glass could not be injected at all.
static void handleApiInputTap() {
  NetActivity::wifi();
  bool have = false;
  float fx = 0.0f, fy = 0.0f;
  if (server->hasArg("x") || server->hasArg("y")) {
    fx = server->arg("x").toFloat();
    fy = server->arg("y").toFloat();
    have = true;
  } else {
    JsonDocument doc;
    if (!deserializeJson(doc, server->arg("plain")) && doc["x"].is<float>() && doc["y"].is<float>()) {
      fx = doc["x"].as<float>();
      fy = doc["y"].as<float>();
      have = true;
    }
  }
  const float minX = Canvas::fromPxX(0.0f), maxX = Canvas::fromPxX((float)SCREEN_W);
  const float minY = Canvas::fromPxY(0.0f), maxY = Canvas::fromPxY((float)SCREEN_H);
  if (!have || fx < minX || fx > maxX || fy < minY || fy > maxY) {
    sendJson(400, String("{\"ok\":false,\"error\":\"out of screen\"}"));
    return;
  }
  WebService::injectTap((int)fx, (int)fy);
  sendJson(200, String("{\"ok\":true,\"x\":") + (int)fx + ",\"y\":" + (int)fy + "}");
}

// A side button injected by the web: "boot"/"pwr" and "short"/"long".
static void handleApiInputButton() {
  NetActivity::wifi();
  String which = server->arg("btn");
  if (!which.length()) which = server->arg("button");
  String kind = server->arg("kind");
  bool boot = which.startsWith("boot");
  bool longPress = kind.startsWith("long");
  WebService::injectSideButton(boot, longPress);
  sendJson(200, String("{\"ok\":true,\"btn\":\"") + (boot ? "boot" : "pwr") + "\",\"kind\":\"" +
                     (longPress ? "long" : "short") + "\"}");
}

// ---- BLE ------------------------------------------------------------------------------
static void handleApiBle() {
  NetActivity::wifi();
  JsonDocument doc;
  doc["started"] = Ble::started();
  doc["state"] = Ble::stateName();
  doc["connected"] = Ble::connected();
  doc["address"] = Ble::address();
  doc["heapBefore"] = Ble::heapBeforeInit();
  doc["heapAfter"] = Ble::heapAfterInit();
  doc["free"] = (uint32_t)heap_caps_get_free_size(MALLOC_CAP_INTERNAL);
  doc["largest"] = (uint32_t)heap_caps_get_largest_free_block(MALLOC_CAP_INTERNAL);
  doc["scanCount"] = Ble::scanCount();
  doc["scanBusy"] = Ble::scanBusy();
  // The scan results, in the same document: the page polls one endpoint.
  JsonArray nets = doc["nets"].to<JsonArray>();
  Ble::ScanResult found[16];
  int n = Ble::scanResults(found, 16);
  for (int i = 0; i < n; i++) {
    JsonObject o = nets.add<JsonObject>();
    o["addr"] = found[i].addr;
    o["name"] = found[i].name;
    o["rssi"] = found[i].rssi;
    o["uuid"] = found[i].uuid;
    o["connectable"] = found[i].connectable;
  }
  String out;
  serializeJson(doc, out);
  sendJson(200, out);
}

// Turns the BLE stack on/off. The stack costs ~64 KB of internal RAM. With the web server
// running the free heap is ~128 KB (largest ~86 KB) after the buffers moved to the PSRAM,
// so the radio usually fits at runtime: the page stays reachable and there is no restart.
// When there is not enough room the radio is NOT started: the answer says so, the flag is
// rolled back (so a later boot does not come up in BLE mode behind the user's back) and the
// device is NOT restarted.
static void handleApiBleToggle() {
  NetActivity::wifi();
  Settings &s = readSettings();
  s.bleEnabled = !s.bleEnabled;
  if (s.bleEnabled) {
    if (Ble::begin()) {
      if (!persistSettings()) {
        sendJson(500, "{\"ok\":false,\"error\":\"storage failed\"}");
        return;
      }
      sendJson(200, "{\"ok\":true,\"on\":true,\"started\":true,\"rebooting\":false,"
                   "\"note\":\"BLE attivo: il web resta raggiungibile\"}");
      return;
    }
    // Not enough room: report it, leave the radio off and undo the flag.
    s.bleEnabled = false;
    persistSettings();
    JsonDocument out;
    out["ok"] = false;
    out["on"] = false;
    out["started"] = false;
    out["rebooting"] = false;
    char msg[160];
    snprintf(msg, sizeof(msg),
             "memoria insufficiente: il blocco libero e di %u KB, ne servono 60 (riavvia per recuperare la RAM)",
             (unsigned)(heap_caps_get_largest_free_block(MALLOC_CAP_INTERNAL) / 1024));
    out["error"] = msg;
    String json;
    serializeJson(out, json);
    sendJson(200, json);
  } else {
    if (!persistSettings()) {
      sendJson(500, "{\"ok\":false,\"error\":\"storage failed\"}");
      return;
    }
    Ble::end();
    sendJson(200, "{\"ok\":true,\"on\":false}");
  }
}

static void handleApiBleScan() {
  NetActivity::wifi();
  if (!Ble::started()) {
    sendJson(400, "{\"ok\":false,\"error\":\"ble is off\"}");
    return;
  }
  int dur = server->arg("ms").toInt();
  if (dur <= 0) dur = 5000;
  bool ok = Ble::scanStart((uint32_t)dur);
  sendJson(ok ? 200 : 500, ok ? "{\"ok\":true}" : "{\"ok\":false,\"error\":\"scan busy\"}");
}

static void handleApiBleInspect() {
  NetActivity::wifi();
  if (!Ble::started()) {
    sendJson(400, "{\"ok\":false,\"error\":\"ble is off\"}");
    return;
  }
  String addr = server->arg("addr");
  if (!addr.length()) {
    JsonDocument in;
    if (!deserializeJson(in, server->arg("plain"))) addr = in["addr"] | "";
  }
  if (!addr.length()) {
    sendJson(400, "{\"ok\":false,\"error\":\"addr required\"}");
    return;
  }
  char *txt = Ble::inspect(addr.c_str());
  String out = txt ? String(txt) : String("timeout");
  free(txt);
  JsonDocument doc;
  doc["ok"] = true;
  doc["addr"] = addr;
  doc["services"] = out;
  String body;
  serializeJson(doc, body);
  sendJson(200, body);
}

// ---- the video stream -----------------------------------------------------------------
// The stream is a *surface*: it is started by a client (VLC/ffmpeg/OBS) or by the
// page, and it is the glass while it runs. The status is a normal JSON (the page
// polls it), the socket is handled by the stream module itself.
static void handleApiStream() {
  NetActivity::wifi();
  JsonDocument doc;
  doc["state"] = VideoStream::stateName();
  doc["url"] = VideoStream::url();
  doc["reason"] = VideoStream::reason();
  doc["frames"] = VideoStream::frames();
  doc["bytes"] = VideoStream::bytes();
  doc["fps"] = VideoStream::fps();
  doc["w"] = VideoStream::width();
  doc["h"] = VideoStream::height();
  doc["push"] = "http://" + WiFi.localIP().toString() + ":8080/mjpe";
  doc["audio"] = VideoStream::audioActive();
  doc["audioBytes"] = VideoStream::audioBytes();
  String out;
  serializeJson(doc, out);
  sendJson(200, out);
}

static void handleApiStreamOpen() {
  NetActivity::wifi();
  String url = server->arg("url");
  if (!url.length()) {
    JsonDocument in;
    if (!deserializeJson(in, server->arg("plain"))) url = in["url"] | "";
  }
  if (!url.length()) {
    sendJson(400, "{\"ok\":false,\"error\":\"url required\"}");
    return;
  }
  bool ok = VideoStream::open(url.c_str());
  sendJson(ok ? 200 : 500, ok ? "{\"ok\":true}" : "{\"ok\":false,\"error\":\"connect failed\"}");
}

static void handleApiStreamClose() {
  NetActivity::wifi();
  VideoStream::close();
  VideoStream::audioClose();
  sendJson(200, "{\"ok\":true}");
}

static void handleApiStreamAudio() {
  NetActivity::wifi();
  String url = server->arg("url");
  if (!url.length()) {
    JsonDocument in;
    if (!deserializeJson(in, server->arg("plain"))) url = in["url"] | "";
  }
  if (url == "-") {
    VideoStream::audioClose();
    sendJson(200, "{\"ok\":true,\"audio\":false}");
    return;
  }
  bool ok = VideoStream::audioOpen(url.length() ? url.c_str() : nullptr);
  sendJson(ok ? 200 : 500, ok ? "{\"ok\":true}" : "{\"ok\":false}");
}

// ---- one API per app -----------------------------------------------------------------
// The uniform schema (the same for every app, so the web never needs a special case):
//   GET  /api/app           -> [ {id,title,api,hidden,active,state}, ... ]
//   GET  /api/app/<id>      -> {ok,id,title,api,active,state, ...the app's own fields }
//   POST /api/app/<id>      -> {ok,app,action,used,state}
//                              body: {"action"|"cmd"|"key": "...", "arg": n}
// "state" is the one word every app answers (the host's appJson): "closed" when it is
// not on the glass, then whatever the page is doing ("playing", "slideshow", ...).
// A command is a key or a shell action: the app decides what the key means, exactly as
// it does for the glass.
static void handleApiApps() {
  NetActivity::wifi();
  JsonDocument doc;
  JsonArray arr = doc.to<JsonArray>();
  int n = 0;
  const App *apps = AppRegistry::all(n);
  for (int i = 0; i < n; i++) {
    JsonObject o = arr.add<JsonObject>();
    o["id"] = apps[i].id;
    o["title"] = apps[i].title;
    o["api"] = apps[i].apiPath;
    o["hidden"] = apps[i].hidden;
    o["active"] = apps[i].isActive();
    // The state comes from the app (the host's hook): this list is a picture of the
    // glass, not only the catalogue.
    JsonDocument one;
    JsonObject oo = one.to<JsonObject>();
    if (appJson_) appJson_(apps[i], oo);
    o["state"] = oo["state"] | "closed";
  }
  String out;
  serializeJson(doc, out);
  sendJson(200, out);
}

static const App *appFromPath(const String &path) {
  // "/api/app/music" -> "music"
  int s = path.lastIndexOf('/');
  if (s < 0) return nullptr;
  return AppRegistry::find(path.substring(s + 1).c_str());
}

// The state of one app: the envelope (ok, id, title, api, active) then the app's own
// fields and the state word, added by the host through the hook.
static void handleApiAppState() {
  NetActivity::wifi();
  if (!server) return;
  const App *app = appFromPath(server->uri());
  if (!app) {
    sendJson(404, "{\"ok\":false,\"error\":\"no such app\"}");
    return;
  }
  JsonDocument doc;
  JsonObject o = doc.to<JsonObject>();
  o["ok"] = true;
  o["id"] = app->id;
  o["title"] = app->title;
  o["api"] = app->apiPath;
  o["active"] = app->isActive();
  // The app-specific fields (the song, the photo, the assistant state) are added by
  // the app itself through the WebService::appJson hook.
  if (appJson_) appJson_(*app, o);
  if (!o["state"].is<const char *>()) o["state"] = app->isActive() ? "open" : "closed";
  String out;
  serializeJson(doc, out);
  sendJson(200, out);
}

// POST /api/app/<id>: {"action"|"cmd"|"key": "...", "arg": steps}
//   open | close | back | home | left | prev | right | next | up | down | ok | play |
//   pause | toggle | confirm | less | more | vol- | vol+ | inc | dec
// The synonyms are the ones of InputMap (app/InputMap.h): the console, the glass and
// this API read the same table. "arg" is how many steps of a PREV/NEXT command (the
// volume, a cursor jump): 1 by default.
static void handleApiAppCommand() {
  NetActivity::wifi();
  if (!server) return;
  const App *app = appFromPath(server->uri());
  if (!app) {
    sendJson(404, "{\"ok\":false,\"error\":\"no such app\"}");
    return;
  }
  // Three spellings of the same thing, because the page and the curl examples use
  // different ones: "action" (the first name), "cmd" and "key".
  //
  // The QUERY STRING is the fast path, and it is checked first: the WebServer of this
  // build waits for its body timeout when the answer asks for arg("plain") on a POST
  // with a JSON body (~10 s, the same reason /api/chat takes its text in the query),
  // while the arguments of the URL are parsed as soon as the headers arrive. So
  //   POST /api/app/music?cmd=next&arg=2     -> immediate
  //   POST /api/app/music  {"cmd":"next"}    -> works, slowly
  String verb = server->arg("action");
  if (!verb.length()) verb = server->arg("cmd");
  if (!verb.length()) verb = server->arg("key");
  int steps = server->arg("arg").toInt();
  if (!verb.length()) {
    String body = server->arg("plain");
    JsonDocument in;
    if (body.length() && deserializeJson(in, body)) {
      sendJson(400, "{\"ok\":false,\"error\":\"bad json\"}");
      return;
    }
    verb = (const char *)(in["action"] | "");
    if (!verb.length()) verb = (const char *)(in["cmd"] | "");
    if (!verb.length()) verb = (const char *)(in["key"] | "");
    if (steps <= 0) steps = (int)(in["arg"] | 0);
  }
  // No body (or nothing in it): the default is "open", so a bare POST to /api/app/<id>
  // is the shortest way to bring an app to the glass.
  if (!verb.length()) verb = "open";
  if (steps < 1) steps = 1;
  if (steps > 20) steps = 20;

  // "open" and "close" belong to the shell: it owns which app is in front. "back" is
  // the long press, the same shell action, so the web cannot leave the glass on a page
  // the glass itself could not leave.
  if (verb == "open") {
    if (appOpen_) appOpen_(app->id);
    sendJson(200, "{\"ok\":true,\"action\":\"open\"}");
    return;
  }
  if (verb == "close" || verb == "back" || verb == "home") {
    if (appClose_) appClose_();
    sendJson(200, "{\"ok\":true,\"action\":\"close\"}");
    return;
  }

  AppKey k = InputMap::fromName(verb.c_str());
  if (k == KEY_NONE) {
    sendJson(400, "{\"ok\":false,\"error\":\"unknown action\"}");
    return;
  }
  // An app that is not in front cannot be driven: the web opens it first, so the API
  // is a remote control, never a shortcut that leaves the glass on another page.
  if (!app->isActive() && appOpen_) appOpen_(app->id);
  const App *now = AppRegistry::active();
  bool used = false;
  if (now && now->id == app->id && now->onKey) {
    // A PREV/NEXT repeats: that is how "volume 30" or "three photos on" is said with
    // one verb. CONFIRM does not repeat (it would undo itself).
    bool axis = (InputMap::meaning(k) == InputMap::Meaning::PREV || InputMap::meaning(k) == InputMap::Meaning::NEXT);
    int times = axis ? steps : 1;
    for (int i = 0; i < times; i++)
      if (now->onKey(k)) used = true;
  }
  // The answer carries the state after the command, so one POST is a whole round trip:
  // "did it work?" and "where is the glass now?".
  JsonDocument doc;
  JsonObject o = doc.to<JsonObject>();
  o["ok"] = true;
  o["app"] = app->apiPath;
  o["action"] = verb;
  o["used"] = used;
  if (appJson_) appJson_(*app, o);
  if (!o["state"].is<const char *>()) o["state"] = (now && now->id == app->id) ? "open" : "closed";
  String out;
  serializeJson(doc, out);
  sendJson(200, out);
}

// ---- SD file manager -----------------------------------------------------------------
static String gFsDir;
static String gFsName;

// Translate a browser path ("/", "/music") to an SD path. SD_MMC is mounted
// with base "/sdcard", so the FS API prepends it automatically.
static String fsPath(const String &p) {
  if (p.length() == 0 || p == "/") return "/";
  if (p.indexOf("..") >= 0) return "";
  if (p[0] != '/') return "";
  return p;
}

static const char *contentTypeFor(const String &name) {
  String n = name;
  n.toLowerCase();
  if (n.endsWith(".mp3")) return "audio/mpeg";
  if (n.endsWith(".wav")) return "audio/wav";
  if (n.endsWith(".vok")) return "audio/L16";
  if (n.endsWith(".txt") || n.endsWith(".csv") || n.endsWith(".log")) return "text/plain";
  if (n.endsWith(".json")) return "application/json";
  if (n.endsWith(".jpg") || n.endsWith(".jpeg")) return "image/jpeg";
  if (n.endsWith(".png")) return "image/png";
  return "application/octet-stream";
}

static void handleFsList() {
  NetActivity::wifi();
  NetActivity::cpu();

  String sp = fsPath(server->arg("path"));
  if (!sp.length()) {
    sendJson(400, "{\"error\":\"bad path\"}");
    return;
  }
  // Report a missing card instead of a generic "not found": otherwise an absent
  // SD and an empty folder look the same from the UI.
  if (!SD_MMC.cardSize()) {
    sendJson(503, "{\"error\":\"SD card not mounted\"}");
    return;
  }
  File dir = SD_MMC.open(sp);
  if (!dir || !dir.isDirectory()) {
    if (dir) dir.close();
    sendJson(404, "{\"error\":\"not found\"}");
    return;
  }
  String out = "[";
  bool first = true;
  for (File f = dir.openNextFile(); f; f = dir.openNextFile()) {
    String name = f.name();
    int slash = name.lastIndexOf('/');
    String base = slash >= 0 ? name.substring(slash + 1) : name;
    if (base == "_upload.tmp") continue;
    String lower = base;
    lower.toLowerCase();
    if (lower.endsWith(".jpg") || lower.endsWith(".png")) continue;  // cover art
    if (!first) out += ",";
    out += "{\"name\":\"" + base + "\",\"dir\":" + (f.isDirectory() ? "true" : "false") +
           ",\"size\":" + String((unsigned long)f.size()) + "}";
    first = false;
  }
  dir.close();
  out += "]";
  sendJson(200, out);
}

static void handleFsUploadChunk() {
  HTTPUpload &up = server->upload();
  if (up.status == UPLOAD_FILE_START) {
    gFsDir = server->arg("path");
    gFsName = up.filename;
    int slash = gFsName.lastIndexOf('/');
    if (slash >= 0) gFsName = gFsName.substring(slash + 1);
    // sanitize
    String clean;
    for (size_t i = 0; i < gFsName.length() && clean.length() < 64; i++) {
      char c = gFsName[i];
      if (isalnum((unsigned char)c) || c == '-' || c == '_' || c == '.') clean += c;
    }
    if (!clean.length()) clean = "upload.bin";
    gFsName = clean;
    String dir = fsPath(gFsDir);
    if (!dir.length() || !SD_MMC.exists(dir)) SD_MMC.mkdir(dir);
    String tmp = dir + "/_upload.tmp";
    if (SD_MMC.exists(tmp)) SD_MMC.remove(tmp);
    File f = SD_MMC.open(tmp, FILE_WRITE);
    if (f) f.close();
  } else if (up.status == UPLOAD_FILE_WRITE) {
    String tmp = fsPath(gFsDir) + "/_upload.tmp";
    File f = SD_MMC.open(tmp, FILE_APPEND);
    if (f) {
      f.write(up.buf, up.currentSize);
      f.close();
    }
  }
}

static void handleFsUploadDone() {
  String dir = fsPath(gFsDir);
  String tmp = dir + "/_upload.tmp";
  String dst = dir + "/" + gFsName;
  if (!SD_MMC.exists(tmp)) {
    sendJson(500, "{\"ok\":false,\"error\":\"no data\"}");
    return;
  }
  if (SD_MMC.exists(dst)) SD_MMC.remove(dst);
  bool ok = SD_MMC.rename(tmp, dst);
  if (ok) {
    Serial.printf("fs: stored %s\n", dst.c_str());
    sendJson(200, "{\"ok\":true,\"path\":\"" + gFsDir + "/" + gFsName + "\"}");
  } else {
    sendJson(500, "{\"ok\":false,\"error\":\"rename failed\"}");
  }
}

static void handleFsDownload() {
  String sp = fsPath(server->arg("path"));
  if (!sp.length()) {
    sendJson(400, "{\"error\":\"bad path\"}");
    return;
  }
  File f = SD_MMC.open(sp);
  if (!f || f.isDirectory()) {
    if (f) f.close();
    sendJson(404, "{\"error\":\"not found\"}");
    return;
  }
  server->chunkResponseBegin(contentTypeFor(sp));
  server->client().setNoDelay(true);  // no Nagle: 512 bytes would cost one RTT each
  // 4 KB at a time, with a yield every few chunks: the SD is one-bit and slow, and
  // the robot must keep breathing (audio and touch) while a photo goes over the air.
  uint8_t buf[4096];
  uint32_t mark = millis();
  while (f.available()) {
    size_t n = f.read(buf, sizeof(buf));
    if (!n) break;
    server->chunkWrite((const char *)buf, n);
    if ((uint32_t)(millis() - mark) >= 8) {
      mark = millis();
      yield();
    }
  }
  f.close();
  server->chunkResponseEnd();
}

static void handleFsDelete() {
  JsonDocument doc;
  if (deserializeJson(doc, server->arg("plain")) || !doc["path"].is<const char *>()) {
    sendJson(400, "{\"ok\":false,\"error\":\"path required\"}");
    return;
  }
  String sp = fsPath(String(doc["path"].as<const char *>()));
  if (!sp.length() || sp == "/") {
    sendJson(400, "{\"ok\":false,\"error\":\"bad path\"}");
    return;
  }
  bool ok;
  File f = SD_MMC.open(sp);
  if (f && f.isDirectory()) {
    f.close();
    ok = SD_MMC.rmdir(sp);
  } else {
    if (f) f.close();
    ok = SD_MMC.remove(sp);
  }
  sendJson(ok ? 200 : 404, ok ? "{\"ok\":true}" : "{\"ok\":false,\"error\":\"not found\"}");
}

static void handleFsMkdir() {
  JsonDocument doc;
  if (deserializeJson(doc, server->arg("plain")) || !doc["path"].is<const char *>()) {
    sendJson(400, "{\"ok\":false,\"error\":\"path required\"}");
    return;
  }
  String sp = fsPath(String(doc["path"].as<const char *>()));
  if (!sp.length() || sp == "/") {
    sendJson(400, "{\"ok\":false,\"error\":\"bad path\"}");
    return;
  }
  bool ok = SD_MMC.mkdir(sp);
  sendJson(ok ? 200 : 500, ok ? "{\"ok\":true}" : "{\"ok\":false,\"error\":\"mkdir failed\"}");
}

// Rename or move a file/folder: `newPath` may be in another directory.
static void handleFsRename() {
  JsonDocument doc;
  if (deserializeJson(doc, server->arg("plain")) || !doc["path"].is<const char *>() ||
      !doc["newPath"].is<const char *>()) {
    sendJson(400, "{\"ok\":false,\"error\":\"path and newPath required\"}");
    return;
  }
  String from = fsPath(String(doc["path"].as<const char *>()));
  String to = fsPath(String(doc["newPath"].as<const char *>()));
  if (!from.length() || !to.length() || from == "/" || to == "/") {
    sendJson(400, "{\"ok\":false,\"error\":\"bad path\"}");
    return;
  }
  if (SD_MMC.exists(to)) {
    File f = SD_MMC.open(to);
    if (f && f.isDirectory()) {
      f.close();
      SD_MMC.rmdir(to);
    } else {
      if (f) f.close();
      SD_MMC.remove(to);
    }
  }
  bool ok = SD_MMC.rename(from, to);
  sendJson(ok ? 200 : 500, ok ? "{\"ok\":true}" : "{\"ok\":false,\"error\":\"rename failed\"}");
}

static String settingsJson() {
  const Settings &s = readSettings();
  JsonDocument doc;
  doc["volume"] = s.volume;
  doc["brightness"] = s.brightness;
  doc["voice"] = s.voiceName();
  doc["wakeWord"] = s.wakeWord;
  doc["sounds"] = s.sounds;
  doc["autonomous"] = s.autonomous;
  doc["talkEnd"] = (int)s.talkEnd;
  doc["imuEnabled"] = s.imuEnabled;
  doc["audioEnabled"] = s.audioEnabled;
  doc["mp3Volume"] = s.mp3Volume;
  doc["csvLog"] = s.csvLog;
  doc["bleEnabled"] = s.bleEnabled;
  doc["idleDim"] = (int)s.idleDim;
  doc["idleOff"] = (int)s.idleOff;
  doc["eco"] = s.eco;
  doc["wifiSleep"] = s.wifiSleep;
  doc["statusBattery"] = s.statusBattery;
  doc["statusNet"] = s.statusNet;
  doc["statusActivity"] = s.statusActivity;
  doc["statusPower"] = s.statusPower;
  doc["micAlways"] = s.micAlways;
  String out;
  serializeJson(doc, out);
  return out;
}

static void handleApiSettingsGet() {
  NetActivity::wifi();

  sendJson(200, settingsJson());
}

static void handleApiSettingsPost() {
  // Only the scalar settings belong to this endpoint. Networks, feeds and streams have
  // their own typed actions, so a stale settings form cannot overwrite them.
  String body = server->arg("plain");
  JsonDocument doc;
  if (deserializeJson(doc, body) || doc.overflowed() || !doc.is<JsonObject>()) {
    sendJson(400, "{\"ok\":false,\"error\":\"bad json\"}");
    return;
  }
  Settings &s = readSettings();
  if (!Config::applySystemJson(doc.as<JsonObject>(), s)) {
    // The document was refused: put the stored values back into RAM.
    settings.load();
    sendJson(400, "{\"ok\":false,\"error\":\"bad document\"}");
    return;
  }
  if (!persistSettings()) {
    sendJson(500, "{\"ok\":false,\"error\":\"storage failed\"}");
    return;
  }
  if (apply_) apply_(s);
  sendJson(200, "{\"ok\":true}");
}

// Fast path for the levels only (face volume, brightness, MP3 volume): the values are
// applied to the running firmware immediately, then persisted once through Config
// (NVS + /config.json), without reading and re-applying everything.
// The sliders of the top bar use this on every change (the page debounces).
static void handleApiLevels() {
  NetActivity::wifi();
  JsonDocument doc;
  if (deserializeJson(doc, server->arg("plain"))) {
    sendJson(400, "{\"ok\":false,\"error\":\"bad json\"}");
    return;
  }
  bool any = false;
  Settings &s = readSettings();
  if (doc["volume"].is<int>()) {
    s.volume = (uint8_t)constrain(doc["volume"].as<int>(), 0, 100);
    any = true;
  }
  if (doc["brightness"].is<int>()) {
    s.brightness = (uint8_t)constrain(doc["brightness"].as<int>(), 20, 100);
    any = true;
  }
  if (doc["mp3Volume"].is<int>()) {
    s.mp3Volume = (uint8_t)constrain(doc["mp3Volume"].as<int>(), 0, 100);
    any = true;
  }
  if (!any) {
    sendJson(400, "{\"ok\":false}");
    return;
  }
  // Apply first (the glass must react on this frame), then persist: the SD write can
  // take a few ms and must not delay the volume the user is dragging.
  if (levelsApply_) levelsApply_(s);
  Config::saveSystem(s);
  sendJson(200, "{\"ok\":true}");
}

static void handleApiAudioList() {
  String out = "[";
  File root = SD_MMC.open(AUD_DIR);
  if (root) {
    bool first = true;
    for (File f = root.openNextFile(); f; f = root.openNextFile()) {
      String n = f.name();
      int slash = n.lastIndexOf('/');
      if (slash >= 0) n = n.substring(slash + 1);
      if (n == "_upload.tmp") continue;
      String lower = n;
      lower.toLowerCase();
      if (lower.endsWith(".jpg") || lower.endsWith(".png")) continue;  // cover art
      if (!first) out += ",";
      out += "\"" + n + "\"";
      first = false;
    }
  }
  out += "]";
  sendJson(200, out);
}

static void handleApiAudioPlay() {
  JsonDocument doc;
  if (deserializeJson(doc, server->arg("plain")) || !doc["name"].is<const char *>()) {
    sendJson(400, "{\"ok\":false,\"error\":\"name required\"}");
    return;
  }
  String name(doc["name"].as<const char *>());
  // Resolve first: a missing clip must not leave the codec at the clip volume.
  if (!resolveClip(name).length()) {
    sendJson(404, "{\"ok\":false,\"error\":\"not found\"}");
    return;
  }
  // The clip has its own level: 50% when the request does not say, otherwise what
  // the request says (it is not the face volume).
  int v = doc["volume"].is<int>() ? constrain(doc["volume"].as<int>(), 0, 100) : 50;
  if (codec_) codec_->setVolume((uint8_t)v);
  Metrics::log("play", "volume", (float)v);
  bool ok = startPlayback(name);
  sendJson(ok ? 200 : 404, ok ? "{\"ok\":true}" : "{\"ok\":false,\"error\":\"not found\"}");
}

static void handleApiAudioDelete() {
  JsonDocument doc;
  if (deserializeJson(doc, server->arg("plain")) || !doc["name"].is<const char *>()) {
    sendJson(400, "{\"ok\":false,\"error\":\"name required\"}");
    return;
  }
  String name = cleanName(doc["name"].as<const char *>());
  if (playing_ && !strcmp(playingName_, name.c_str())) stopPlayback();
  String base = name;
  int dot = base.lastIndexOf('.');
  if (dot > 0) base = base.substring(0, dot);  // allow "clip.vok" or "clip"
  bool removed = false;
  const char *exts[] = {".vok", ".pcm", ".wav", ""};
  for (int i = 0; i < 4; i++) {
    String p = String(AUD_DIR) + "/" + base + exts[i];
    if (SD_MMC.exists(p)) {
      SD_MMC.remove(p);
      removed = true;
    }
  }
  String exact = String(AUD_DIR) + "/" + name;
  if (SD_MMC.exists(exact)) {
    SD_MMC.remove(exact);
    removed = true;
  }
  sendJson(removed ? 200 : 404, removed ? "{\"ok\":true}" : "{\"ok\":false,\"error\":\"not found\"}");
}

static void handleApiAudioCover() {
  String name = cleanName(server->arg("name"));
  String jpg = String(AUD_DIR) + "/" + name + ".jpg";
  String png = String(AUD_DIR) + "/" + name + ".png";
  String path = SD_MMC.exists(jpg) ? jpg : (SD_MMC.exists(png) ? png : "");
  if (!path.length()) {
    sendJson(404, "{\"error\":\"no cover\"}");
    return;
  }
  File f = SD_MMC.open(path);
  if (!f) {
    sendJson(404, "{\"error\":\"no cover\"}");
    return;
  }
  server->chunkResponseBegin(contentTypeFor(path));
  uint8_t buf[512];
  while (f.available()) {
    size_t n = f.read(buf, sizeof(buf));
    if (!n) break;
    server->chunkWrite((const char *)buf, n);
  }
  f.close();
  server->chunkResponseEnd();
}

static void handleAudioStatus() {
  JsonDocument doc;
  doc["state"] = gConvState;  // 0 idle, 1 converting, 2 done, 3 error
  doc["pct"] = gConvPct;
  doc["name"] = gConvName;
  String out;
  serializeJson(doc, out);
  sendJson(200, out);
}

// ---- SD MP3 player: stream decode on a big-stack task -> Player queue --------------
static volatile bool gMusicPlaying = false;
static volatile bool gMusicPaused = false;
static volatile bool gMusicEnded = false;
static volatile bool gMusicNew = false;   // a track is waiting to be decoded
static volatile uint32_t gMusicPosSec = 0;  // decoded so far
static volatile uint32_t gMusicDurSec = 0;  // estimate from the first frame / Xing header
static char gMusicPath[80] = {0};
static char gMusicName[40] = {0};
static char gMusicTitle[64] = {0};  // ID3v2 TIT2, "" when the file has none
static TaskHandle_t gMusicTask = nullptr;
// The decoder task is created once, at boot, when the heap is still whole: a
// 32 KB stack overflows (minimp3 scratch + the resampler) and creating a 40 KB
// task after a few play/stop cycles failed because the heap had no block left.
// ESP-IDF takes the stack size in BYTES (not in words like vanilla FreeRTOS):
// 16384 was 16 KB and minimp3 (15 KB of scratch + the call chain) overflowed it.
// 44 KB leaves the decoder comfortable and still fits the largest free block,
// which hovers around 49 KB once the face and the display have taken their share.
// 45 KB did not fit the free heap any more (the task never started: no play, no
// cover, no duration). minimp3 + the 512-sample buffer + the I2S push need ~30 KB.
// 28 KB is the measured figure: with 34 KB and the stack canary the task reported
// 9468 B left, i.e. 25348 B used, and 34 KB no longer fits the fragmented heap (30 KB in
// one block). With mp3dec_t moved to a static the usage drops by 6.7 KB, so 22528 kept a 3.4 KB
// margin and the task fits in the fragmented heap (30 KB in one block).
//
// Now both the mp3dec_t context and the 15 KB minimp3 scratch live in the PSRAM (see the
// decoder setup below), so what is left on the stack is the call chain plus the I2S push:
// ~4 KB. 8 KB keeps a 2x margin and, more importantly, the 8 KB taken from the heap and
// freed at the stop no longer split the free space: with 22 KB the largest block after a
// song was ~31 KB and a news refresh could fail with "memoria bassa".
static const uint32_t MUSIC_STACK = 8192;

static void musicTask(void *arg);
static void musicTaskStart();
// The decoder stops for the assistant (the TLS needs its room) and comes back on the next
// play: the song is lost, the music is not (the phone ducks the music, the robot stops it).
static void musicReleaseTask() {
  if (!gMusicTask) return;
  gMusicPlaying = false;
  gMusicPaused = false;  // stopped, not paused: the UI must not offer "resume" for a dead task
  // The task clears gMusicName itself, after the last push and the file close: that is the
  // safe point to free its stack. Before the first frame it can be reading a large cover,
  // so give it time (extractCover aborts as soon as the stop arrives).
  for (int i = 0; i < 150 && gMusicName[0]; i++) delay(10);  // up to 1.5 s
  if (gMusicName[0]) {
    Serial.println("music: release skipped (the decoder is busy)");
    return;
  }
  TaskHandle_t t = gMusicTask;
  gMusicTask = nullptr;
  gMusicName[0] = 0;
  // The high-water mark of the decoder task: the 8 KB stack is sized from this number.
  Serial.printf("music: stack left %u of %u bytes\n", (unsigned)uxTaskGetStackHighWaterMark(t),
                (unsigned)MUSIC_STACK);
  if (player_) player_->clear();  // nothing must keep playing over the assistant
  vTaskDelete(t);                 // the 8 KB of stack go back to the heap
  Serial.println("music: decoder released (8 KB back to the heap)");
}
// The decoder buffers live in PSRAM: 16 KB back to the internal heap. The decoder is
// resident from the boot (see musicTask), and with these buffers internal the heap fell to
// 33 KB with 17 KB in one block, so the TLS of the assistant could not start at all.
static uint8_t *gInBuf = nullptr;
static int16_t *gPcm = nullptr;
static float *gMono = nullptr;
static int16_t *gOutBuf = nullptr;
static bool musicBufs() {
  if (gInBuf) return true;
  gInBuf = (uint8_t *)ps_malloc(8192);
  gPcm = (int16_t *)ps_malloc(sizeof(int16_t) * MINIMP3_MAX_SAMPLES_PER_FRAME);
  gMono = (float *)ps_malloc(sizeof(float) * 1152);
  gOutBuf = (int16_t *)ps_malloc(sizeof(int16_t) * 512);
  if (!gInBuf || !gPcm || !gMono || !gOutBuf) {
    Serial.printf("music: no room for the decoder buffers (%p %p %p %p)\n", (void *)gInBuf, (void *)gPcm,
                  (void *)gMono, (void *)gOutBuf);
    return false;
  }
  Serial.println("music: decoder buffers in psram (16 KB back to the heap)");
  return true;
}
static String gMusicCover;  // path of the extracted album cover ("" = none)

// ---- the library: the MP3s of the SD card, shared by the web UI and the player ---
static const int MUS_MAX = 64;
static String gMusNames[MUS_MAX];
static String gMusPaths[MUS_MAX];
static int gMusCount = 0;
static uint32_t gMusStamp = 0;

static bool isMp3Name(const String &n) {
  String l = n;
  l.toLowerCase();
  return l.endsWith(".mp3");
}

// /voki/music is the canonical folder; /musics is the legacy one and is only
// consulted when the new one has nothing in it.
static void musScan() {
  gMusCount = 0;
  const char *dirs[2] = {MUS_DIR, "/musics"};
  for (int d = 0; d < 2; d++) {
    File dir = SD_MMC.open(dirs[d]);
    if (dir) {
      for (File f = dir.openNextFile(); f; f = dir.openNextFile()) {
        if (f.isDirectory()) continue;
        String n = f.name();
        int cut = n.lastIndexOf('/');
        if (cut >= 0) n = n.substring(cut + 1);
        if (!isMp3Name(n)) continue;
        bool dup = false;
        for (int i = 0; i < gMusCount; i++)
          if (gMusNames[i] == n) { dup = true; break; }
        if (dup) continue;
        gMusNames[gMusCount] = n;
        gMusPaths[gMusCount] = String(dirs[d]) + "/" + n;
        gMusCount++;
        if (gMusCount >= MUS_MAX) break;
      }
      dir.close();
    }
    if (gMusCount) break;
  }
  gMusStamp = millis();
}

static void stopMusicTask() {
  gMusicPlaying = false;
  gMusicCover = "";
  // The task notices the stop at the next iteration and clears gMusicName only after the
  // last push and the file close: that is the safe point to free its stack.
  for (int i = 0; i < 100 && gMusicName[0]; i++) delay(10);  // up to 1 s
  // The status page must not keep showing the stopped track (the title, the position and
  // the cover belong to the song that is playing, and now there is none).
  gMusicTitle[0] = 0;
  gMusicPosSec = 0;
  // The decoder may already have queued up to ~1.5 s in the player: drop it, otherwise
  // "Stop" seems to do nothing for a second and a half.
  if (player_) player_->clear();
  // The MP3 had its own volume: the face gets the codec back.
  if (codec_) codec_->setVolume(readSettings().volume);
  // Nothing plays now: the decoder's 22 KB of stack are not needed any more, and the TLS
  // of the news needs that room (with the task resident a refresh failed with
  // "memoria bassa"). The next play creates it again.
  if (!gMusicName[0]) musicReleaseTask();
}

// Extract the ID3v2 APIC cover from an SD MP3 to <base>.jpg.
static bool extractCover(const String &mp3Path, const String &jpgPath) {
  File fi = SD_MMC.open(mp3Path, "r");
  if (!fi) return false;
  uint8_t hdr[10];
  if (fi.read(hdr, 10) != 10 || memcmp(hdr, "ID3", 3)) {
    fi.close();
    return false;
  }
  uint32_t tagSize = ((hdr[6] & 0x7f) << 21) | ((hdr[7] & 0x7f) << 14) | ((hdr[8] & 0x7f) << 7) | (hdr[9] & 0x7f);
  // The 10-byte ID3 header was already consumed, so `tag` holds the frames only.
  // 512 KB covers the tags found on real albums (200-400 KB with a full-size
  // cover); the earlier 200 KB cap truncated this one and silently lost the art.
  uint32_t tagEnd = tagSize;
  uint32_t fszAll = fi.size();
  if (tagEnd > fszAll) tagEnd = fszAll;
  if (tagEnd > 512u * 1024) tagEnd = 512u * 1024;
  uint8_t *tag = (uint8_t *)ps_malloc(tagEnd);  // PSRAM: the tag can be ~400 KB
  if (!tag) {
    fi.close();
    return false;
  }
  size_t rd = 0;
  uint32_t mark = millis();
  while (rd < tagEnd) {
    if (!gMusicPlaying) {  // Stop pressed: no cover for a song that is no longer playing
      fi.close();
      free(tag);
      return false;
    }
    size_t want = tagEnd - rd;
    if (want > 8192) want = 8192;  // slices: the decoder keeps playing while we read
    size_t n = fi.read(tag + rd, want);
    if (n == 0) break;
    rd += n;
    if ((uint32_t)(millis() - mark) >= 6) {
      mark = millis();
      yield();
    }
  }
  fi.close();
  if (rd < tagEnd) tagEnd = rd;
  Serial.printf("cover: tag %u ver %d\n", (unsigned)tagEnd, hdr[3]);
  bool ok = false;
  uint32_t p = 0;
  while (p + 10 <= tagEnd) {
    uint32_t fsz = (hdr[3] == 4)
                       ? (((tag[p + 4] & 0x7f) << 21) | ((tag[p + 5] & 0x7f) << 14) | ((tag[p + 6] & 0x7f) << 7) | (tag[p + 7] & 0x7f))
                       : (((uint32_t)tag[p + 4] << 24) | ((uint32_t)tag[p + 5] << 16) | ((uint32_t)tag[p + 6] << 8) | tag[p + 7]);
    if (fsz == 0 || p + 10 + fsz > tagEnd) break;
    if (!memcmp(tag + p, "APIC", 4)) {
      uint32_t q = p + 10 + 1;
      while (q < p + 10 + fsz && tag[q]) q++;
      q++;  // null
      q++;  // picture type
      while (q < p + 10 + fsz && tag[q]) q++;  // description (latin1)
      q++;
      if (q > p + 10 + fsz) q = p + 10 + fsz;
      uint32_t imgLen = (p + 10 + fsz) - q;
      if (imgLen > 0 && q + imgLen <= tagEnd) {
        File cf = SD_MMC.open(jpgPath, "w");
        if (cf) {
          cf.write(tag + q, imgLen);
          cf.close();
          ok = true;
        }
      }
      break;
    }
    p += 10 + fsz;
  }
  free(tag);
  return ok;
}

// Title of an MP3 (ID3v2 TIT2/TT2), "" when the tag has none. Only the first 8 KB
// of the tag are read: the text frames sit at the start and the SD is one-bit.
// Text is reduced to printable ASCII (the glass font has nothing else).
static void readId3Title(const String &path, char *out, size_t outN) {
  out[0] = 0;
  File f = SD_MMC.open(path);
  if (!f) return;
  uint8_t hdr[10];
  if (f.read(hdr, 10) != 10 || memcmp(hdr, "ID3", 3)) {
    f.close();
    return;
  }
  uint32_t tag = ((hdr[6] & 0x7f) << 21) | ((hdr[7] & 0x7f) << 14) | ((hdr[8] & 0x7f) << 7) | (hdr[9] & 0x7f);
  uint32_t want = tag < 8192 ? tag : 8192;
  uint8_t *buf = (uint8_t *)ps_malloc(want);  // PSRAM: 8 KB of internal RAM, allocated and
  if (!buf) buf = (uint8_t *)malloc(want);  // freed for every song, would split the heap
  if (!buf) {
    f.close();
    return;
  }
  size_t rd = f.read(buf, want);
  f.close();
  bool v22 = (hdr[3] == 2);
  uint32_t p = 0;
  while (p + (v22 ? 6u : 10u) <= rd) {
    uint32_t fsz, hlen;
    const char *id = (const char *)(buf + p);
    if (v22) {
      fsz = ((uint32_t)buf[p + 3] << 16) | ((uint32_t)buf[p + 4] << 8) | buf[p + 5];
      hlen = 6;
    } else {
      fsz = (hdr[3] == 4) ? (((buf[p + 4] & 0x7f) << 21) | ((buf[p + 5] & 0x7f) << 14) |
                           ((buf[p + 6] & 0x7f) << 7) | (buf[p + 7] & 0x7f))
                          : (((uint32_t)buf[p + 4] << 24) | ((uint32_t)buf[p + 5] << 16) |
                             ((uint32_t)buf[p + 6] << 8) | buf[p + 7]);
      hlen = 10;
    }
    if (fsz == 0 || p + hlen + fsz > rd) break;
    bool title = v22 ? !memcmp(id, "TT2", 3) : !memcmp(id, "TIT2", 4);
    if (title) {
      uint8_t enc = buf[p + hlen];
      const uint8_t *t = buf + p + hlen + 1;
      uint32_t n = fsz - 1;
      uint32_t i = 0;
      bool le = true;
      if (enc == 1 && n >= 2) {
        if (t[0] == 0xFF && t[1] == 0xFE) { le = true; i = 2; }
        else if (t[0] == 0xFE && t[1] == 0xFF) { le = false; i = 2; }
      } else if (enc == 2) {
        le = false;
      }
      uint32_t o = 0;
      if (enc == 1 || enc == 2) {
        for (; i + 1 < n && o + 1 < outN; i += 2) {
          uint8_t lo = le ? t[i] : t[i + 1];
          if (lo == 0) break;
          out[o++] = (lo >= 32 && lo < 127) ? (char)lo : ' ';
        }
      } else {
        for (; i < n && o + 1 < outN; i++) {
          uint8_t c = t[i];
          if (c == 0) break;
          out[o++] = (c >= 32 && c < 127) ? (char)c : ' ';
        }
      }
      while (o > 0 && out[o - 1] == ' ') o--;
      out[o] = 0;
      break;
    }
    p += hlen + fsz;
  }
  free(buf);
}

// Duration of an MP3 from its first frame header: the Xing/Info frame count when
// present, otherwise bitrate * size. Only used to draw a progress bar, so an
// estimate is fine.
// Size announced by an MPEG audio frame header. minimp3 copies the whole frame
// into a 1951-byte scratch (maindata): a frame that claims more than that makes
// the memcpy write past the scratch, hit the stack canary and reboot the device.
// Returns -1 for an unusable header.
static int frameSizeAt(const uint8_t *b, int avail) {
  if (avail < 4 || b[0] != 0xFF || (b[1] & 0xE0) != 0xE0) return -1;
  int ver = (b[1] >> 3) & 3;    // 3 = MPEG1, 2 = MPEG2, 0 = MPEG2.5
  int layer = (b[1] >> 1) & 3;  // 3 = I, 2 = II, 1 = III
  int brIdx = (b[2] >> 4) & 0xF;
  int srIdx = (b[2] >> 2) & 3;
  int pad = (b[2] >> 1) & 1;
  if (ver == 1 || layer == 0 || brIdx == 0 || brIdx == 15 || srIdx == 3) return -1;
  static const int br1[15] = {0, 32, 40, 48, 56, 64, 80, 96, 112, 128, 160, 192, 224, 256, 320};
  static const int br2[15] = {0, 8, 16, 24, 32, 40, 48, 56, 64, 80, 96, 112, 128, 144, 160};
  static const int sr1[3] = {44100, 48000, 32000};
  static const int sr2[3] = {22050, 24000, 16000};
  static const int sr25[3] = {11025, 12000, 8000};
  int br = (ver == 3) ? br1[brIdx] : br2[brIdx];
  int sr = (ver == 3) ? sr1[srIdx] : (ver == 2 ? sr2[srIdx] : sr25[srIdx]);
  if (br <= 0 || sr <= 0) return -1;
  if (layer == 3) return (12 * br * 1000 / sr + pad) * 4;  // Layer I
  if (layer == 2) return 144 * br * 1000 / sr + pad;       // Layer II
  if (ver == 3) return 144 * br * 1000 / sr + pad;         // MPEG1 Layer III
  return 72 * br * 1000 / sr + pad;                        // MPEG2/2.5 Layer III
}

static uint32_t mp3DurationSec(const String &path) {
  File f = SD_MMC.open(path);
  if (!f) return 0;
  uint32_t pos = 0;
  uint8_t h[10];
  if (f.read(h, 10) == 10 && !memcmp(h, "ID3", 3)) {
    uint32_t tag = ((h[6] & 0x7f) << 21) | ((h[7] & 0x7f) << 14) | ((h[8] & 0x7f) << 7) | (h[9] & 0x7f);
    pos = 10 + tag;
  }
  f.seek(pos);
  uint8_t fh[4];
  if (f.read(fh, 4) != 4 || fh[0] != 0xFF || (fh[1] & 0xE0) != 0xE0) {
    f.close();
    return 0;
  }
  int ver = (fh[1] >> 3) & 3;  // 3 = MPEG1, 2 = MPEG2, 0 = MPEG2.5
  int brIdx = (fh[2] >> 4) & 0xF;
  int srIdx = (fh[2] >> 2) & 3;
  int chan = (fh[3] >> 6) & 3;
  if (brIdx == 0 || brIdx == 15 || srIdx == 3) {
    f.close();
    return 0;
  }
  static const int br1[15] = {0, 32, 40, 48, 56, 64, 80, 96, 112, 128, 160, 192, 224, 256, 320};
  static const int br2[15] = {0, 8, 16, 24, 32, 40, 48, 56, 64, 80, 96, 112, 128, 144, 160};
  static const int sr1[3] = {44100, 48000, 32000};
  static const int sr2[3] = {22050, 24000, 16000};
  static const int sr25[3] = {11025, 12000, 8000};
  int br = (ver == 3) ? br1[brIdx] : br2[brIdx];
  int sr = (ver == 3) ? sr1[srIdx] : (ver == 2 ? sr2[srIdx] : sr25[srIdx]);
  int mono = (chan == 3);
  int side = (ver == 3) ? (mono ? 17 : 32) : (mono ? 9 : 17);
  uint32_t fsz = f.size();
  uint32_t est = 0;
  if (br > 0 && fsz > pos) est = (uint32_t)((uint64_t)(fsz - pos) * 8 / ((uint32_t)br * 1000));
  if (f.seek(pos + 4 + side)) {
    uint8_t x[8];
    if (f.read(x, 8) == 8 && (!memcmp(x, "Xing", 4) || !memcmp(x, "Info", 4))) {
      uint8_t fb[4];
      if (f.read(fb, 4) == 4) {
        uint32_t flags = ((uint32_t)fb[0] << 24) | ((uint32_t)fb[1] << 16) | ((uint32_t)fb[2] << 8) | fb[3];
        if ((flags & 1) && f.read(fb, 4) == 4) {
          uint32_t frames = ((uint32_t)fb[0] << 24) | ((uint32_t)fb[1] << 16) | ((uint32_t)fb[2] << 8) | fb[3];
          int spf = (ver == 3) ? 1152 : 576;
          if (frames && sr) {
            uint32_t xing = (uint32_t)((uint64_t)frames * spf / (uint32_t)sr);
            // Some encoders write a wrong frame count: trust it only when it is
            // in the same ballpark as the bitrate estimate.
            bool sane = (est == 0) || (xing > est / 2 && xing < est * 2);
            f.close();
            if (sane) return xing;
            return est;
          }
        }
      }
    }
  }
  f.close();
  return est;
}

static void musicTaskStart() {
  if (gMusicTask) return;
  // Priority 1, like the loop: at 0 the UI starved the decoder and the audio stuttered. It has 1.5 s of ring to
  // absorb a busy UI, and reading a 275 KB ID3 tag at priority 1 froze the screen
  // for two or three seconds right after "play" from the web.
  if (xTaskCreatePinnedToCore(musicTask, "music", MUSIC_STACK, nullptr, 1, &gMusicTask, 1) != pdPASS) {
    gMusicTask = nullptr;
    Serial.printf("music: task create failed (heap %u, largest %u)\n", (unsigned)esp_get_free_heap_size(),
                  (unsigned)heap_caps_get_largest_free_block(MALLOC_CAP_INTERNAL));
  } else {
    Serial.println("music: decoder task ready");
  }
}

static void musicTask(void *arg) {
  (void)arg;
  // ONE task for every song, created in setup while the heap is still in one piece: after
  // the web server has run, the board has 68 KB free but the largest block is 30 KB, and
  // the 34 KB stack of the decoder does not fit any more (the player silently did not
  // start: "music: task create failed"). Here it waits for a song and costs nothing.
  for (;;) {
    if (!gMusicPlaying || !gMusicPath[0] || !player_) {
      vTaskDelay(pdMS_TO_TICKS(30));
      continue;
    }
    if (!musicBufs()) {  // the decoder buffers, in PSRAM: 16 KB back to the heap
      gMusicPlaying = false;
      continue;
    }
    gMusicPosSec = 0;
    gMusicDurSec = mp3DurationSec(gMusicPath);  // before opening: one handle at a time
    gMusicTitle[0] = 0;
    readId3Title(gMusicPath, gMusicTitle, sizeof(gMusicTitle));  // 8 KB, one time per song
    File f = SD_MMC.open(gMusicPath);
    if (!f || !player_) {
      Serial.printf("music: cannot open %s\n", gMusicPath);
      gMusicPlaying = false;
      gMusicName[0] = 0;
      continue;
    }
  // Album art: extracted here, off the HTTP handler. Reading a large ID3 tag
  // takes seconds on the one-bit SD bus, and it used to block the "Play"
  // request (and the face) for that whole time.
  {
    int dot = String(gMusicPath).lastIndexOf('.');
    String cover = (dot > 0 ? String(gMusicPath).substring(0, dot) : String(gMusicPath)) + ".jpg";
    if (!SD_MMC.exists(cover)) extractCover(gMusicPath, cover);
    if (SD_MMC.exists(cover)) {
      gMusicCover = cover;
      // the cover thumbnail is built by the screen (not here: the decoder must not read it)  // off the UI loop: the screen will only read 6 KB
      Serial.printf("music: cover %s\n", cover.c_str());
    }
  }
  Serial.printf("music: duration ~%u s\n", (unsigned)gMusicDurSec);
  // The decoder context is 6.7 KB (mdct_overlap + qmf_state): in the PSRAM, so the
  // internal heap keeps it (the TLS of the news needs ~36 KB contiguous). It is accessed
  // once per frame, so the PSRAM costs nothing in real time.
  static mp3dec_t *dec = nullptr;
  // The 15 KB scratch of minimp3 is the other half of the decoder: in the PSRAM too, so the
  // task stack can be small (8 KB) and freeing it after a song does not split the heap.
  // No static fallback on purpose: 21 KB of internal RAM would defeat the whole point.
  static mp3dec_scratch_t *scratch = nullptr;
  if (!dec || !scratch) {
    if (!dec) dec = (mp3dec_t *)heap_caps_malloc(sizeof(mp3dec_t), MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
    if (!scratch) scratch = (mp3dec_scratch_t *)heap_caps_malloc(sizeof(mp3dec_scratch_t), MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
    if (!dec || !scratch) {
      Serial.printf("music: no room for the decoder (dec %p scratch %p, psram free %u)\n", (void *)dec,
                    (void *)scratch, (unsigned)ESP.getFreePsram());
      gMusicPlaying = false;
      gMusicName[0] = 0;
      return;
    }
  }
  mp3dec_init(dec);
  // Skip an ID3v2 tag at the start (the low-level decoder expects raw frames).
  {
    uint8_t hdr[10];
    uint32_t hp = (uint32_t)f.position();
    if (f.read(hdr, 10) == 10 && !memcmp(hdr, "ID3", 3)) {
      uint32_t tagSize = ((hdr[6] & 0x7f) << 21) | ((hdr[7] & 0x7f) << 14) | ((hdr[8] & 0x7f) << 7) | (hdr[9] & 0x7f);
      Serial.printf("music: ID3v2.%d tag %u, seek %u\n", hdr[3], (unsigned)tagSize, (unsigned)(hp + 10 + tagSize));
      f.seek(hp + 10 + tagSize);
    } else {
      f.seek(hp);
    }
  }
  // 8 KB: bigger buffers (16-32 KB) push the decoder task over the largest free
  // internal block, and then the song does not start at all. They are allocated once, in
  // PSRAM (musicBufs), so the 16 KB they cost are not taken from the internal heap.
  uint8_t *inBuf = gInBuf;
  int16_t *pcm = gPcm;
  float *mono = gMono;
  const size_t inBufSize = 8192;
  size_t bufLen = 0, bufPos = 0;
  uint64_t base = 0, k = 0;
  double step = 1.0;
  int16_t *outBuf = gOutBuf;
  uint32_t outN = 0;
  bool firstRead = true;
  uint32_t frames = 0, resync = 0;
  // The SD is shared with the screens: reading a 6 KB cover thumbnail (or saving the
  // settings) from the UI invalidates this handle, and an invalid handle reports size 0,
  // so the song "ended" after four seconds while the glass showed the cover. The size is
  // cached here, and a handle that stops reading is reopened at the byte already reached.
  const uint32_t totalSize = (uint32_t)f.size();
  uint32_t filePos = (uint32_t)f.position();
  auto readFile = [&](uint8_t *dst, size_t want) -> size_t {
    size_t n = f.read(dst, want);
    if (n == 0 && filePos < totalSize) {
      uint32_t pos = filePos;
      f.close();
      f = SD_MMC.open(gMusicPath);
      if (f && f.seek(pos)) {
        n = f.read(dst, want);
        if (n) Serial.printf("music: sd handle reopened at %u\n", (unsigned)pos);
      }
    }
    filePos += (uint32_t)n;
    return n;
  };
  while (gMusicPlaying) {
    if (gMusicPaused) {
      vTaskDelay(pdMS_TO_TICKS(20));  // paused: the ring was cleared, nothing to do
      continue;
    }
    if (filePos >= totalSize) break;
    if (player_->queuedSeconds() > 1.5f) {
      vTaskDelay(pdMS_TO_TICKS(20));  // let the player drain
      continue;
    }
    if (bufPos >= bufLen) {
      uint32_t _ts = micros();
      bufLen = readFile(inBuf, inBufSize);
      Perf::add(Perf::S_SDREAD, micros() - _ts);
      bufPos = 0;
      if (bufLen == 0) break;
      if (firstRead) {
        firstRead = false;
        Serial.printf("music: size %llu, read %u, first %02X %02X %02X %02X\n", (unsigned long long)f.size(),
                      (unsigned)bufLen, inBuf[0], inBuf[1], inBuf[2], inBuf[3]);
      }
    }
    // Validate the header BEFORE the decoder sees it. A bogus frame size is what
    // overflowed the decoder scratch; skipping the byte is the safe answer.
    int fsz = frameSizeAt(inBuf + bufPos, (int)(bufLen - bufPos));
    if (fsz <= 0 || fsz > 1440) {
      bufPos++;
      resync++;
      if ((bufPos & 0x3ff) == 0) vTaskDelay(1);
      continue;
    }
    if ((size_t)fsz > bufLen - bufPos) {
      // the frame spans the read boundary: keep the tail and read more
      memmove(inBuf, inBuf + bufPos, bufLen - bufPos);
      bufLen -= bufPos;
      bufPos = 0;
      size_t n = readFile(inBuf + bufLen, inBufSize - bufLen);
      if (n == 0) break;
      bufLen += n;
      continue;
    }

    mp3dec_frame_info_t info;
    uint32_t _td = micros();
    int samples = mp3dec_decode_frame_ex(dec, inBuf + bufPos, (int)(bufLen - bufPos), pcm, &info, scratch);
    Perf::add(Perf::S_DECODE, micros() - _td);
    // A frame can be consumed with zero samples: the Xing/Info header frame, a
    // broken frame, or a partial frame at the end of the buffer. The whole frame
    // must still be skipped, otherwise the next call re-reads its bytes one at a
    // time and the stream desyncs for hundreds of kilobytes.
    bool whole = info.frame_bytes > 0 && (uint32_t)info.frame_bytes <= (bufLen - bufPos);
    if (whole) {
      bufPos += info.frame_bytes;
      if (samples > 0) frames++;
    } else if (info.frame_bytes > 0 && (uint32_t)info.frame_bytes > (bufLen - bufPos)) {
      // frame spans the read boundary: keep the tail and read more
      memmove(inBuf, inBuf + bufPos, bufLen - bufPos);
      bufLen -= bufPos;
      bufPos = 0;
      size_t n = readFile(inBuf + bufLen, inBufSize - bufLen);
      if (n == 0) break;
      bufLen += n;
    } else {
      bufPos++;                       // no frame at all: resync by skipping a byte
      resync++;
      // One line every ~16 KB skipped: enough to see a broken stream, quiet
      // enough not to flood the console (a normal file resyncs a few bytes
      // per frame).
      if ((resync & 0x3fff) == 0)
        Serial.printf("music: resynced %u bytes, %u frames decoded\n", (unsigned)resync, (unsigned)frames);
      if ((bufPos & 0x3ff) == 0) vTaskDelay(1);  // yield every ~1 KB
    }
    if (samples <= 0) continue;
    if (info.hz < 8000) continue;
    step = (double)info.hz / 16000.0;
    uint16_t ch = info.channels ? info.channels : 1;
    for (int i = 0; i < samples && i < 1152; i++)
      mono[i] = (ch == 1) ? pcm[i] / 32768.0f : (pcm[2 * i] + pcm[2 * i + 1]) / 65536.0f;
    while ((double)k * step < (double)(base + samples)) {
      double idx = (double)k * step - (double)base;
      if (idx < 0) idx = 0;
      uint32_t i0 = (uint32_t)idx;
      float frac = (float)(idx - i0);
      if (i0 >= (uint32_t)samples) i0 = samples - 1;
      float s1 = mono[i0 + 1 < (uint32_t)samples ? i0 + 1 : i0];
      float v = mono[i0] * (1.0f - frac) + s1 * frac;
      int iv = (int)(v * 32767.0f);
      if (iv > 32767) iv = 32767;
      if (iv < -32768) iv = -32768;
      outBuf[outN++] = (int16_t)iv;
      if (outN == 512) {
        player_->push16k(outBuf, 512);
        Spectrum::push(outBuf, 512);  // the glass draws what you hear
        outN = 0;
      }
      k++;
    }
    base += samples;
    if ((frames & 0x1f) == 0) gMusicPosSec = (uint32_t)(k / 16000);
    if ((bufPos & 0xfff) == 0) vTaskDelay(1);  // yield so the UI/face stay smooth
  }
  if (outN) player_->push16k(outBuf, outN);
  f.close();
  gMusicPosSec = (uint32_t)(k / 16000);
  Serial.printf("music: end (%u frames, %u resync, %llu samples)\n", (unsigned)frames, (unsigned)resync,
                (unsigned long long)k);
  // gMusicPlaying is still true only when the file ran out: a stop() clears it
  // first, so this is how the player tells "track over" from "user stopped".
  Serial.printf("music: stack left %u of %u bytes\n", (unsigned)uxTaskGetStackHighWaterMark(nullptr),
                (unsigned)MUSIC_STACK);
  bool ended = gMusicPlaying;
  gMusicPlaying = false;
  if (ended) gMusicEnded = true;
  gMusicName[0] = 0;
  // The task stays alive and waits for the next song: deleting it would make the next play
  // depend on the heap again.
  }
}

static bool musicPlay(const String &path, int vol) {
  if (!SD_MMC.exists(path)) return false;
  stopPlayback();  // stop any clip playback
  if (player_) player_->clear();
  stopMusicTask();
  strncpy(gMusicPath, path.c_str(), sizeof(gMusicPath) - 1);
  gMusicPath[sizeof(gMusicPath) - 1] = 0;
  int s = path.lastIndexOf('/');
  strncpy(gMusicName, path.c_str() + (s >= 0 ? s + 1 : 0), sizeof(gMusicName) - 1);
  gMusicName[sizeof(gMusicName) - 1] = 0;
  gMusicTitle[0] = 0;
  // The MP3 volume is its own: it is stored (so the web page and the glass agree)
  // and it never touches the face volume.
  Settings &cfg = readSettings();
  if (vol >= 0) {
    cfg.mp3Volume = (uint8_t)constrain(vol, 0, 100);
    Config::saveSystem(cfg);
  }
  if (codec_) codec_->setVolume(cfg.mp3Volume);
  // The album art is extracted inside the music task, not here: reading a
  // ~200 KB ID3 tag over the one-bit SD bus takes seconds, and doing it in the
  // HTTP handler made "Play" look like a hang. gMusicCover starts empty and
  // the face falls back to the now-playing screen until it is ready.
  gMusicCover = "";
  gMusicPaused = false;
  gMusicEnded = false;
  gMusicPosSec = 0;
  gMusicPlaying = true;
  if (!gMusicTask) musicTaskStart();  // created on the first play, while the heap can give 64 KB
  if (!gMusicTask) {
    gMusicPlaying = false;
    return false;
  }
  gMusicNew = true;  // wake the decoder
  Serial.printf("music: play %s\n", path.c_str());
  return true;
}

static void handleMusicList() {
  NetActivity::wifi();
  NetActivity::cpu();

  String path = server->arg("path");
  if (!path.length()) path = MUS_DIR;
  String out = "[";
  File dir = SD_MMC.open(path);
  if (dir) {
    bool first = true;
    for (File f = dir.openNextFile(); f; f = dir.openNextFile()) {
      if (f.isDirectory()) continue;
      String n = f.name();
      int s = n.lastIndexOf('/');
      if (s >= 0) n = n.substring(s + 1);
      String lower = n;
      lower.toLowerCase();
      if (!(lower.endsWith(".mp3") || lower.endsWith(".wav") || lower.endsWith(".vok") || lower.endsWith(".m4a")))
        continue;
      if (!first) out += ",";
      out += "{\"name\":\"" + n + "\",\"size\":" + String((unsigned long)f.size()) + "}";
      first = false;
    }
    dir.close();
  }
  out += "]";
  sendJson(200, out);
}

static void handleMusicPlay() {
  JsonDocument doc;
  if (deserializeJson(doc, server->arg("plain")) || !doc["path"].is<const char *>()) {
    sendJson(400, "{\"ok\":false,\"error\":\"path required\"}");
    return;
  }
  int vol = doc["volume"].is<int>() ? constrain(doc["volume"].as<int>(), 0, 100) : -1;
  bool ok = musicPlay(String(doc["path"].as<const char *>()), vol);
  sendJson(ok ? 200 : 404, ok ? "{\"ok\":true}" : "{\"ok\":false,\"error\":\"not found\"}");
}


static void handleMusicStop() {
  stopMusicTask();
  sendJson(200, "{\"ok\":true}");
}

// The MP3 volume: stored, and applied to the codec right away when a song is
// playing (the web slider must be heard while it moves).
static void handleMusicVolume() {
  NetActivity::wifi();
  JsonDocument doc;
  if (deserializeJson(doc, server->arg("plain")) || !doc["volume"].is<int>()) {
    sendJson(400, "{\"ok\":false,\"error\":\"volume required\"}");
    return;
  }
  int v = constrain(doc["volume"].as<int>(), 0, 100);
  WebService::setMusicVolume((uint8_t)v);
  sendJson(200, "{\"ok\":true,\"volume\":" + String(v) + "}");
}

// ---- photos: the same idea as the music library, for the gallery -------------------
// The gallery scans these folders, in this order, and stops at the first one with
// pictures (see GalleryScreen::scan): the API must agree with the glass.
static const char *const PHOTO_DIRS[] = {"/voki/photos", "/voki", "/photos", "/DCIM", "/Pictures"};
static const int PHOTO_DIR_N = 5;

static bool isPhotoName(const char *n) {
  size_t len = strlen(n);
  if (len < 5) return false;
  const char *dot = strrchr(n, '.');
  if (!dot) return false;
  char e[8] = {0};
  for (int i = 0; i < 5 && dot[i]; i++) e[i] = (char)(dot[i] | 0x20);
  return !strcmp(e, ".jpg") || !strcmp(e, ".jpeg") || !strcmp(e, ".png");
}

// List of the pictures the glass would show, with the path the API wants.
static void handleApiPhotos() {
  NetActivity::wifi();
  NetActivity::cpu();
  String out = "[";
  bool first = true;
  for (int d = 0; d < PHOTO_DIR_N && first; d++) {
    File dir = SD_MMC.open(PHOTO_DIRS[d]);
    if (!dir) continue;
    for (File f = dir.openNextFile(); f; f = dir.openNextFile()) {
      if (f.isDirectory()) continue;
      String n = f.name();
      int cut = n.lastIndexOf('/');
      if (cut >= 0) n = n.substring(cut + 1);
      if (!isPhotoName(n.c_str())) continue;
      String p = String(PHOTO_DIRS[d]) + "/" + n;
      if (!first) out += ",";
      out += "{\"path\":\"" + p + "\",\"name\":\"" + n + "\"}";
      first = false;
    }
    dir.close();
  }
  out += "]";
  sendJson(200, out);
}

// Open the gallery on one picture, full screen: POST /api/photos/show {path}
static void handleApiPhotoShow() {
  NetActivity::wifi();
  String path = server->arg("path");
  if (server->arg("plain").length()) {
    JsonDocument doc;
    if (!deserializeJson(doc, server->arg("plain")) && doc["path"].is<const char *>())
      path = doc["path"].as<const char *>();
  }
  if (!path.length()) {
    sendJson(400, "{\"ok\":false,\"error\":\"path required\"}");
    return;
  }
  if (path.indexOf("..") >= 0) {
    sendJson(400, "{\"ok\":false,\"error\":\"bad path\"}");
    return;
  }
  bool ok = false;
  for (int d = 0; d < PHOTO_DIR_N; d++) {
    String pre = String(PHOTO_DIRS[d]) + "/";
    if (path.startsWith(pre) && isPhotoName(path.c_str())) ok = true;
  }
  if (!ok) {
    sendJson(400, "{\"ok\":false,\"error\":\"not a photo in the gallery folders\"}");
    return;
  }
  WebService::showPhoto(path);
  sendJson(200, "{\"ok\":true,\"path\":\"" + path + "\"}");
}

// Screen off/on from the web (the glass has the same switch on the buttons).
static void handleApiScreen() {
  NetActivity::wifi();
  JsonDocument doc;
  if (deserializeJson(doc, server->arg("plain")) || !doc["on"].is<bool>()) {
    sendJson(400, "{\"ok\":false,\"error\":\"on required\"}");
    return;
  }
  WebService::setScreen(doc["on"].as<bool>());
  sendJson(200, "{\"ok\":true,\"on\":" + String(gScreenOn ? "true" : "false") + "}");
}

// Restart the robot: the answer leaves before the stack goes down.
static void handleApiReboot() {
  NetActivity::wifi();
  sendJson(200, "{\"ok\":true,\"rebooting\":true}");
  delay(250);
  ESP.restart();
}

static void handleMusicStatus() {
  NetActivity::wifi();

  JsonDocument doc;
  doc["playing"] = gMusicPlaying;
  doc["paused"] = gMusicPaused;
  doc["pos"] = (uint32_t)gMusicPosSec;
  doc["dur"] = (uint32_t)gMusicDurSec;
  doc["cover"] = gMusicCover;
  doc["music"] = gMusicName;
  doc["volume"] = readSettings().mp3Volume;  // the stored MP3 volume
  doc["title"] = gMusicTitle;                // ID3 title, "" when there is none
  // Free stack of the decoder task (bytes): the 8 KB stack is sized from this number.
  doc["stackFree"] = gMusicTask ? (uint32_t)uxTaskGetStackHighWaterMark(gMusicTask) : 0;
  String out;
  serializeJson(doc, out);
  sendJson(200, out);
}

// Audio diagnostics: PA state, codec volume, what is queued.
static void handleAudioDiag() {
  NetActivity::wifi();

  JsonDocument doc;
  doc["pa"] = codec_ ? codec_->paOn() : false;
  doc["vol"] = codec_ ? (int)codec_->volume() : 0;
  doc["volReg"] = codec_ ? (int)codec_->readVolume() : -1;
  doc["volWrote"] = codec_ ? (int)codec_->volumeReg() : -1;  // what was actually written
  doc["dacPower"] = codec_ ? codec_->readReg(0x12) : -1;  // bit0: DAC power
  doc["mute"] = codec_ ? codec_->readReg(0x31) : -1;      // 0x60 = muted
  doc["dout"] = codec_ ? codec_->readReg(0x13) : -1;      // DAC output routing
  doc["clipPlaying"] = playing_;
  doc["musicPlaying"] = gMusicPlaying;
  doc["queuedSec"] = player_ ? player_->queuedSeconds() : 0;
  // The state of the player's ring: if pOk is false the ring was never allocated and
  // NOTHING can play (neither the voice nor the music).
  doc["pOk"] = player_ ? player_->ok() : false;
  doc["pCap"] = player_ ? (int)player_->capacity() : 0;
  doc["pQueued"] = player_ ? (int)player_->queuedSamples() : 0;
  doc["pPushed"] = player_ ? (int)player_->pushedStat() : 0;
  doc["pHead"] = player_ ? (int)player_->head() : 0;
  doc["pTail"] = player_ ? (int)player_->tail() : 0;
  // The calls of the voice chain: how many, with how many frames, at what rate.
  doc["paCalls"] = (int)gPaCalls;
  doc["paFrames"] = (int)gPaFrames;
  doc["paRate"] = (int)gPaRate;
  doc["paCh"] = (int)gPaCh;
  doc["paRet"] = (int)gPaRet;
  doc["i2sWritten"] = AudioIo::writtenFrames();
  doc["i2sTimeouts"] = AudioIo::writeTimeouts();
  doc["i2sReads"] = AudioIo::readFrames();
  doc["rxPeak"] = (int)AudioIo::peakSample();
  doc["rxLast"] = (int)AudioIo::lastSample();
  doc["codecOk"] = codec_ ? codec_->ok() : false;
  doc["clip"] = playingName_;
  doc["music"] = gMusicName;
  String out;
  serializeJson(doc, out);
  sendJson(200, out);
}

// Multipart upload: stream the file to a temp path. The handler is void(); the
// current chunk is read from server->upload().
static void handleAudioUpload() {
  HTTPUpload &up = server->upload();
  String tmp = String(AUD_DIR) + "/_upload.tmp";
  if (up.status == UPLOAD_FILE_START) {
    if (!SD_MMC.exists(AUD_DIR)) SD_MMC.mkdir(AUD_DIR);
    File f = SD_MMC.open(tmp, "w");
    if (f) f.close();
  } else if (up.status == UPLOAD_FILE_WRITE) {
    File f = SD_MMC.open(tmp, "a");
    if (f) {
      f.write(up.buf, up.currentSize);
      f.close();
    }
  }
}

static void handleAudioUploadDone() {
  finalizeUpload(queryName());
}

// ---- Assistant / profiles ------------------------------------------------------------
static String nvsGet(const char *ns, const char *key, const char *def = "") {
  Preferences p;
  if (!p.begin(ns, true)) return def;
  String s = p.getString(key, def);
  p.end();
  return s;
}
static void nvsSet(const char *ns, const char *key, const String &v) {
  Preferences p;
  if (!p.begin(ns, false)) return;
  p.putString(key, v);
  p.end();
}

// Minimal HTTPS GET returning the body (after the header block) and status code.
// The URL may carry an explicit port ("http://host:1234/v1"): it is honoured,
// otherwise a local LM Studio / Ollama style server is silently unreachable.
static bool httpGetJson(const String &url, const String &path, const String &key, String &body, int &code,
                        bool keyInQuery = false) {
  int p = url.indexOf("://");
  if (p < 0) return false;
  bool https = url.substring(0, p) == "https";
  String rest = url.substring(p + 3);
  String host = rest, base = "";
  int port = https ? 443 : 80;
  int sl = rest.indexOf('/');
  if (sl >= 0) {
    host = rest.substring(0, sl);
    base = rest.substring(sl);
  }
  int colon = host.indexOf(':');
  if (colon >= 0) {
    int pp = host.substring(colon + 1).toInt();
    host = host.substring(0, colon);
    if (pp > 0 && pp <= 65535) port = pp;
  }
  while (base.endsWith("/")) base.remove(base.length() - 1);
  String full = base + path;
  if (keyInQuery && key.length()) {
    String sep = full.indexOf('?') >= 0 ? "&" : "?";
    full += sep + "key=" + key;
  }
  // A plain http:// URL (LM Studio, Ollama, a local gateway) must not go through
  // TLS: NetworkClientSecure always starts a handshake, which is why those servers
  // answered "code 0" even though the port was open.
  WiFiClient plain;
  WiFiClientSecure secure;
  Client *wc;
  if (https) {
    secure.setInsecure();
    wc = &secure;
  } else {
    wc = &plain;
  }
  wc->setTimeout(8000);
  NetActivity::wifi();
  if (!wc->connect(host.c_str(), port)) {
    code = 0;
    return false;
  }
  if (keyInQuery)
    wc->printf(
        "GET %s HTTP/1.1\r\nHost: %s\r\nUser-Agent: voki\r\nAccept: application/json\r\nConnection: "
        "close\r\n\r\n",
        full.c_str(), host.c_str());
  else
    wc->printf(
        "GET %s HTTP/1.1\r\nHost: %s\r\nUser-Agent: voki\r\nAuthorization: Bearer %s\r\nAccept: "
        "application/json\r\nConnection: close\r\n\r\n",
        full.c_str(), host.c_str(), key.c_str());
  unsigned long t0 = millis();
  while (!wc->available() && millis() - t0 < 20000) delay(5);
  // Read until the peer closes. readString() alone stops on the socket timeout,
  // which truncates a ~25 KB TLS body and leaves unparseable JSON.
  String resp;
  uint8_t buf[512];
  while (millis() - t0 < 30000) {
    int n = wc->readBytes(buf, sizeof(buf));
    if (n > 0) {
      resp.concat((const char *)buf, n);
      continue;
    }
    if (!wc->connected()) break;
    delay(2);
  }
  int sp = resp.indexOf(' ');
  code = sp >= 0 ? resp.substring(sp + 1).toInt() : 0;
  int hdr = resp.indexOf("\r\n\r\n");
  String raw = hdr >= 0 ? resp.substring(hdr + 4) : resp;
  // Google answers the model list with "Transfer-Encoding: chunked": every chunk
  // is prefixed by its size in hex, so the raw body is not valid JSON and
  // deserializeJson fails silently (an empty list came back). Undo the framing.
  NetActivity::cpu();
  if (hdr >= 0 && resp.substring(0, hdr).indexOf("chunked") >= 0) {
    String dec;
    int i = 0;
    while (i < (int)raw.length()) {
      int e = raw.indexOf("\r\n", i);
      if (e < 0) break;
      long n = strtol(raw.substring(i, e).c_str(), nullptr, 16);
      if (n <= 0) break;
      int s = e + 2;
      if (s + n > (int)raw.length()) n = raw.length() - s;
      dec += raw.substring(s, s + n);
      i = s + n + 2;
    }
    if (dec.length()) raw = dec;
  }
  body = raw;
  return code == 200;
}

// ---- text chat: the same assistant, without the voice -------------------------------
// The device calls the active profile's chat endpoint (Gemini REST or any
// OpenAI-compatible /chat/completions) inside its own task: a TLS handshake and a
// 2-10 s answer must not stop the glass, the decoder or the audio. The web page
// starts the request and polls /api/chat/status until the reply is there.
struct ChatProfile {
  String url, key, model;
  String ttsUrl, ttsModel, sttUrl, sttModel;
  bool google = false;
  bool ok = false;
};

static ChatProfile activeChatProfile() {
  ChatProfile p;
  String active = nvsGet("assist", "active", "gemini");
  if (active.length() == 0 || active == "gemini") {
    p.key = nvsGet("assist", "gkey");
    if (!p.key.length()) p.key = GEMINI_API_KEY;  // the compiled-in key (Secrets.h)
    if (p.key.length()) {
      p.url = "https://generativelanguage.googleapis.com/v1beta";
      p.model = "gemini-2.0-flash";
      p.google = true;
      p.ok = true;
    }
    return p;
  }
  JsonDocument d;
  if (deserializeJson(d, nvsGet("assist", "prof", "[]"))) return p;
  JsonArray arr = d.as<JsonArray>();
  JsonObject found;
  bool have = false;
  for (JsonObject o : arr) {
    if (have) break;
    if (String(o["id"] | "") == active) {
      found = o;
      have = true;
    }
  }
  // The active id can point to a profile that was deleted or renamed: fall back to
  // the first one instead of refusing every chat ("nessun profilo chat attivo").
  if (!have && arr.size() > 0) {
    found = arr[0];
    have = true;
  }
  if (!have) {
    Serial.printf("chat: no profile (active '%s', 0 profiles)\n", active.c_str());
    return p;
  }
  p.url = String(found["chatUrl"] | "");
  p.key = String(found["chatKey"] | "");
  p.model = String(found["model"] | "");
  p.ttsUrl = String(found["ttsUrl"] | "");
  p.ttsModel = String(found["ttsModel"] | "");
  p.google = p.url.indexOf("googleapis") >= 0;
  p.ok = p.url.length() > 0;
  Serial.printf("chat: profile '%s' -> %s\n", active.c_str(), p.url.c_str());
  return p;
}

struct ChatState {
  volatile bool busy = false;
  volatile uint32_t seq = 0;
  char text[700] = {0};
  char err[80] = {0};
  char ask[500] = {0};
  bool ok = false;
};
static ChatState gChat;
static TaskHandle_t gChatTask = nullptr;
static void chatTask(void *);       // defined below, started on the first request
static void voiceTtsTask(void *);   // defined below, started on the first request
static void chatTaskStart();        // defined below: creates the task on demand
static void voiceTaskStart();       // defined below: creates the task on demand

// POST a JSON body and return the response body (the chunked framing is undone,
// like in httpGetJson: the Google endpoint answers with "Transfer-Encoding: chunked").
static bool httpPostJson(const ChatProfile &p, const String &path, const String &payload, String &respBody,
                         int &code) {
  int i = p.url.indexOf("://");
  if (i < 0) return false;
  bool https = p.url.substring(0, i) == "https";
  String rest = p.url.substring(i + 3);
  String host = rest, base = "";
  int port = https ? 443 : 80;
  int sl = rest.indexOf('/');
  if (sl >= 0) {
    host = rest.substring(0, sl);
    base = rest.substring(sl);
  }
  int colon = host.indexOf(':');
  if (colon >= 0) {
    int pp = host.substring(colon + 1).toInt();
    host = host.substring(0, colon);
    if (pp > 0 && pp <= 65535) port = pp;
  }
  while (base.endsWith("/")) base.remove(base.length() - 1);
  String full = base + path;
  WiFiClient plain;
  WiFiClientSecure secure;
  Client *wc;
  if (https) {
    secure.setInsecure();
    wc = &secure;
  } else {
    wc = &plain;
  }
  wc->setTimeout(15000);
  NetActivity::wifi();
  if (!wc->connect(host.c_str(), port)) {
    code = 0;
    return false;
  }
  if (p.google)
    wc->printf("POST %s HTTP/1.1\r\nHost: %s\r\nUser-Agent: voki\r\nContent-Type: application/json\r\n"
               "Accept: application/json\r\nConnection: close\r\nContent-Length: %u\r\n\r\n%s",
               full.c_str(), host.c_str(), (unsigned)payload.length(), payload.c_str());
  else
    wc->printf("POST %s HTTP/1.1\r\nHost: %s\r\nUser-Agent: voki\r\nContent-Type: application/json\r\n"
               "Accept: application/json\r\nAuthorization: Bearer %s\r\nConnection: close\r\n"
               "Content-Length: %u\r\n\r\n%s",
               full.c_str(), host.c_str(), p.key.c_str(), (unsigned)payload.length(), payload.c_str());
  unsigned long t0 = millis();
  while (!wc->available() && millis() - t0 < 25000) delay(5);
  String resp;
  resp.reserve(8192);
  t0 = millis();
  while (millis() - t0 < 90000 && wc->connected()) {
    while (wc->available()) {
      int c = wc->read();
      if (c < 0) break;
      resp += (char)c;
    }
    if (!wc->available() && !wc->connected()) break;
    delay(5);
  }
  wc->stop();
  int sp = resp.indexOf(' ');
  code = sp >= 0 ? resp.substring(sp + 1).toInt() : 0;
  int hdr = resp.indexOf("\r\n\r\n");
  String raw = hdr >= 0 ? resp.substring(hdr + 4) : resp;
  if (hdr >= 0 && resp.substring(0, hdr).indexOf("chunked") >= 0) {
    String dec;
    int q = 0;
    while (q < (int)raw.length()) {
      int e = raw.indexOf("\r\n", q);
      if (e < 0) break;
      long n = strtol(raw.substring(q, e).c_str(), nullptr, 16);
      if (n <= 0) break;
      int s = e + 2;
      if (s + n > (int)raw.length()) n = raw.length() - s;
      dec += raw.substring(s, s + n);
      q = s + n + 2;
    }
    if (dec.length()) raw = dec;
  }
  respBody = raw;
  return code == 200;
}

static void chatTask(void *) {
  for (;;) {
    if (!gChat.busy) {
      vTaskDelay(pdMS_TO_TICKS(120));
      continue;
    }
    gChat.busy = true;
    // 1) The live session: the words come back as the output transcription. This
    // works with the ephemeral token, which the REST endpoint refuses.
    if (gemini_ && gemini_->active() && gemini_->connected()) {
      String reply;
      bool ok = gemini_->sendText(gChat.ask) && gemini_->takeText(reply, 25000);
      if (!ok) snprintf(gChat.err, sizeof(gChat.err), "nessuna risposta dalla sessione");
      gChat.ok = ok;
      gChat.text[0] = 0;
      if (ok) {
        strncpy(gChat.text, reply.c_str(), sizeof(gChat.text) - 1);
        gChat.text[sizeof(gChat.text) - 1] = 0;
      }
      Serial.printf("chat: live ok=%d reply=%u\n", (int)ok, (unsigned)reply.length());
      gChat.busy = false;
      continue;
    }
    ChatProfile p = activeChatProfile();
    if (!p.ok) {
      snprintf(gChat.err, sizeof(gChat.err), "nessun profilo chat attivo");
      gChat.ok = false;
      gChat.busy = false;
      continue;
    }
    JsonDocument req;
    String path;
    if (p.google) {
      req["contents"][0]["role"] = "user";
      req["contents"][0]["parts"][0]["text"] = String(gChat.ask);
      req["systemInstruction"]["parts"][0]["text"] =
          "Sei l'assistente del robot ESP32: rispondi in italiano, in modo breve e diretto.";
      path = "/models/" + p.model + ":generateContent";
    } else {
      req["model"] = p.model.length() ? p.model : "local-llm";
      req["messages"][0]["role"] = "system";
      req["messages"][0]["content"] =
          "Sei l'assistente del robot ESP32: rispondi in italiano, in modo breve e diretto.";
      req["messages"][1]["role"] = "user";
      req["messages"][1]["content"] = String(gChat.ask);
      // The chat URL is the base (e.g. http://host:1234/v1): the endpoint is
      // /chat/completions, otherwise the server answers "unexpected endpoint".
      path = "/chat/completions";
    }
    String payload;
    serializeJson(req, payload);
    String body;
    int code = 0;
    bool ok = httpPostJson(p, path, payload, body, code);
    String reply;
    if (ok) {
      JsonDocument d;
      if (deserializeJson(d, body)) {
        snprintf(gChat.err, sizeof(gChat.err), "risposta non valida (http %d)", code);
        ok = false;
      } else if (p.google) {
        JsonArray parts = d["candidates"][0]["content"]["parts"];
        for (JsonObject o : parts) reply += String(o["text"] | "");
      } else {
        reply = String(d["choices"][0]["message"]["content"] | "");
        if (!reply.length()) reply = String(d["choices"][0]["text"] | "");
      }
      if (!ok || !reply.length()) {
        if (reply.length() == 0 && ok) {
          snprintf(gChat.err, sizeof(gChat.err), "risposta vuota");
          ok = false;
        }
      }
    } else {
      snprintf(gChat.err, sizeof(gChat.err), "http %d", code);
    }
    Serial.printf("chat: done ok=%d code=%d reply=%u err=%s", (int)ok, code, (unsigned)reply.length(), gChat.err);
    gChat.ok = ok;
    gChat.text[0] = 0;
    if (ok) {
      strncpy(gChat.text, reply.c_str(), sizeof(gChat.text) - 1);
      gChat.text[sizeof(gChat.text) - 1] = 0;
    }
    gChat.busy = false;
    vTaskDelay(1);
  }
}

static void handleApiChatSend() {
  NetActivity::wifi();
  // The text arrives in the query string (POST /api/chat?text=...): the JSON body
  // path of the WebServer stalls on this build (a POST with a body waits for the
  // body timeout), while the query arguments are always parsed. The browser sends
  // it that way, so the request is a header and nothing else.
  String text = server->arg("text");
  if (!text.length()) {
    JsonDocument doc;
    if (!deserializeJson(doc, server->arg("plain")) || !doc["text"].is<const char *>()) {
      sendJson(400, "{\"ok\":false,\"error\":\"text required\"}");
      return;
    }
    text = doc["text"].as<const char *>();
  }
  if (text.length() == 0) {
    sendJson(400, "{\"ok\":false,\"error\":\"empty\"}");
    return;
  }
  if (text.length() > sizeof(gChat.ask) - 1) text = text.substring(0, sizeof(gChat.ask) - 1);
  strncpy(gChat.ask, text.c_str(), sizeof(gChat.ask) - 1);
  gChat.ask[sizeof(gChat.ask) - 1] = 0;
  gChat.seq++;
  gChat.text[0] = 0;
  gChat.err[0] = 0;
  gChat.ok = false;
  gChat.busy = true;
  chatTaskStart();  // lazy: the stack is taken now that the assistant is really used
  Serial.printf("chat: request seq %u (%u chars)\n", (unsigned)gChat.seq, (unsigned)text.length());
  sendJson(200, "{\"ok\":true,\"seq\":" + String(gChat.seq) + "}");
}

static void handleApiChatStatus() {
  NetActivity::wifi();
  JsonDocument doc;
  doc["busy"] = gChat.busy;
  doc["seq"] = gChat.seq;
  doc["ok"] = gChat.ok;
  doc["reply"] = String(gChat.text);
  doc["error"] = String(gChat.err);
  doc["assistant"] = nvsGet("assist", "active", "gemini");
  String out;
  serializeJson(doc, out);
  sendJson(200, out);
}

// ---- voice test: TTS through the Voicebox profile --------------------------------
// The voicebox server (profile ttsUrl) answers POST /speak with {id}, then the
// audio is ready at /audio/{id}. The generation is asynchronous and the model can
// take a while to load, so the task polls the history and only then fetches the
// WAV (24 kHz mono) and hands it to the Player, which resamples to 16 kHz.
struct VoiceState {
  volatile bool busy = false;
  volatile bool ok = false;
  uint32_t seq = 0;
  char text[300] = {0};
  char err[90] = {0};
  char heard[120] = {0};  // the last transcription
  volatile bool stt = false;    // 1 = record and transcribe, 0 = speak
  volatile bool chain = false;  // 1 = the push-to-talk chain (stt -> chat -> tts)
  volatile bool playing = false;  // 1 = the audio of the answer is on the glass
  uint32_t audioMs = 0;           // how long the answer lasts (from the WAV header)
  volatile uint32_t audioStartMs = 0;  // when the first sample of the answer was played
  // Where the SPEECH begins and ends inside the answer: the engines add silence at the
  // start and at the end, and the balloon must follow the voice, not the file.
  volatile uint32_t speechStartMs = 0;  // 0 = not found yet
  volatile uint32_t speechEndMs = 0;
  char json[700] = {0};     // the small JSON answer of /generate (the old server / an error)
  char chatId[48] = {0};    // the voice-chat conversation (the server keeps the history)
};
static VoiceState gVoice;
static TaskHandle_t gVoiceTask = nullptr;
static Listener *listener_ = nullptr;
extern Brain brain;  // the brain of the robot (main.cpp owns it): the web page reads it
// The answer can be interrupted (a touch on the glass): the flag tells the task that
// is reading the answer to stop reading it, so no more audio arrives after the stop.
static volatile bool gVoiceAbort = false;

// The player is wired early (setup) and the MP3 decoder task is created right there, while
// the heap is still in one piece: see musicTask() for why this cannot wait for the first play.
void WebService::attach(Player *p, Listener *l) {
  player_ = p;
  listener_ = l;
}

void WebService::musicWarm() {
  musicTaskStart();
}

// The decoder is a resource of the player: the app releases it when it closes, so the
// 22 KB of stack go back to the heap for whoever needs them next (the TLS, the photos).
void WebService::musicRelease() {
  musicReleaseTask();
}


// The voice and the chat run in their own task, but only when they are used: the two
// stacks are 44 KB of internal RAM, and Gemini Live cannot get its 30 KB contiguous
// block while they are resident. Created on the first request and released by the loop
// after a minute of inactivity (see WebService::poll): a conversation is short, and the
// stack goes back to the heap.
const uint32_t IDLE_EXIT_MS = 60000UL;
static uint32_t gVoiceIdleSince = 0;  // when the voice task last had nothing to do
static uint32_t gChatIdleSince = 0;

// The loop is the only owner of the two handles: it deletes an idle task, the task
// never deletes itself (a task that removes itself while a request is arriving loses
// the request: the producer would find a stale handle and the work would never run).
static void reapIdleTasks(uint32_t now) {
  if (gVoiceTask && !gVoice.busy) {
    if (!gVoiceIdleSince) gVoiceIdleSince = now;
    else if (now - gVoiceIdleSince >= IDLE_EXIT_MS) {
      Serial.println("voice: idle, task released");
      vTaskDelete(gVoiceTask);
      gVoiceTask = nullptr;
      gVoiceIdleSince = 0;
    }
  } else {
    gVoiceIdleSince = 0;
  }
  if (gChatTask && !gChat.busy) {
    if (!gChatIdleSince) gChatIdleSince = now;
    else if (now - gChatIdleSince >= IDLE_EXIT_MS) {
      Serial.println("chat: idle, task released");
      vTaskDelete(gChatTask);
      gChatTask = nullptr;
      gChatIdleSince = 0;
    }
  } else {
    gChatIdleSince = 0;
  }
}

static void voiceTaskStart() {
  if (gVoiceTask) return;
  // The assistant needs the room the decoder holds: 22 KB of stack here and ~25 KB for the
  // TLS do not fit in what is left (57 KB free, 30 KB in one block). The music stops for
  // the conversation — like a telephone ducking the music — and the decoder is recreated on
  // the next play (the stack is sized so that it fits in the fragmented heap too).
  musicReleaseTask();
  if (xTaskCreatePinnedToCore(voiceTtsTask, "voice", 24576, nullptr, 1, &gVoiceTask, 1) != pdPASS) {
    gVoiceTask = nullptr;
    Serial.println("voice: task create failed");
  } else {
    Serial.println("voice: task ready");
  }
}
static void chatTaskStart() {
  if (gChatTask) return;
  musicReleaseTask();  // same reason as voiceTaskStart: the TLS needs the decoder's room
  if (xTaskCreatePinnedToCore(chatTask, "chat", 24576, nullptr, 1, &gChatTask, 1) != pdPASS) {
    gChatTask = nullptr;
    Serial.printf("chat: task create failed (heap %u)\n", (unsigned)esp_get_free_heap_size());
  } else {
    Serial.println("chat: task ready");
  }
}

// ---- the recording: 4 s of the microphone, 16 kHz mono, into PSRAM ------------
constexpr size_t REC_SAMPLES = 16000u * 4u;
static uint8_t *gRec = nullptr;  // the WAV: 44 bytes of header + the PCM
static volatile size_t gRecN = 0;
static volatile bool gRecOn = false;
static uint32_t gRecT0 = 0;

static bool vbHttpGet(const String &base, const String &path, String &body);  // defined below

static void recSink(void *, const int16_t *pcm, size_t n) {
  if (!gRecOn || !gRec) return;
  if (gRecN + n > REC_SAMPLES) n = (size_t)(REC_SAMPLES - gRecN);
  memcpy(gRec + 44 + gRecN * 2, pcm, n * 2);
  gRecN += n;
}

// The canonical 44-byte WAV header of what was recorded (16 kHz, mono, 16 bit).
static void writeWavHeader(uint32_t samples) {
  if (!gRec) return;
  uint32_t dataLen = samples * 2u;
  auto w16 = [](uint8_t *p, uint16_t v) {
    p[0] = v & 0xff;
    p[1] = v >> 8;
  };
  auto w32 = [](uint8_t *p, uint32_t v) {
    p[0] = v & 0xff;
    p[1] = (v >> 8) & 0xff;
    p[2] = (v >> 16) & 0xff;
    p[3] = (v >> 24) & 0xff;
  };
  uint8_t *h = gRec;
  memcpy(h, "RIFF", 4);
  w32(h + 4, 36 + dataLen);
  memcpy(h + 8, "WAVE", 4);
  memcpy(h + 12, "fmt ", 4);
  w32(h + 16, 16);
  w16(h + 20, 1);
  w16(h + 22, 1);
  w32(h + 24, 16000);
  w32(h + 28, 32000);
  w16(h + 32, 2);
  w16(h + 34, 16);
  memcpy(h + 36, "data", 4);
  w32(h + 40, dataLen);
}

// A GET on an explicit base URL (the httpGetJson helper works on a base + path).
static bool httpGetUrl(const String &url, const String &path, String &body, int &code) {
  String base = url;
  while (base.endsWith("/")) base.remove(base.length() - 1);
  // httpGetJson splits the URL itself: pass the base as url and the path apart.
  return httpGetJson(base, path, "", body, code);
}

// The profile that carries the voicebox URL: the active one if it has it, otherwise
// the first profile that has one (the chat profile and the voice profile can be
// different: the NITRO5 profile has both, but the active one may be LM Studio).
static ChatProfile voiceProfile() {
  ChatProfile act = activeChatProfile();
  if (act.ttsUrl.length()) return act;
  JsonDocument d;
  if (deserializeJson(d, nvsGet("assist", "prof", "[]"))) return act;
  for (JsonObject o : d.as<JsonArray>()) {
    String u = String(o["ttsUrl"] | "");
    if (!u.length()) continue;
    act.ttsUrl = u;
    act.ttsModel = String(o["ttsModel"] | "");
    return act;
  }
  return act;
}

// POST a WAV as multipart/form-data (the voicebox /transcribe): the body is the
// model field plus the file, sent in one go with an exact Content-Length.
static bool httpPostWav(const String &url, const String &path, const uint8_t *wav, size_t wavLen,
                        const String &model, String &respBody, int &code) {
  int i = url.indexOf("://");
  if (i < 0) return false;
  bool https = url.substring(0, i) == "https";
  String rest = url.substring(i + 3);
  String host = rest;
  int port = https ? 443 : 80;
  int sl = rest.indexOf('/');
  if (sl >= 0) host = rest.substring(0, sl);
  int colon = host.indexOf(':');
  if (colon >= 0) {
    int pp = host.substring(colon + 1).toInt();
    host = host.substring(0, colon);
    if (pp > 0 && pp <= 65535) port = pp;
  }
  WiFiClient plain;
  WiFiClientSecure secure;
  Client *wc;
  if (https) {
    secure.setInsecure();
    wc = &secure;
  } else {
    wc = &plain;
  }
  wc->setTimeout(90000);
  NetActivity::wifi();
  if (!wc->connect(host.c_str(), port)) {
    code = 0;
    return false;
  }
  const char *B = "----vokiVoice";
  String pre = String("--") + B + "\r\nContent-Disposition: form-data; name=\"model\"\r\n\r\n" + model + "\r\n" +
               "--" + B + "\r\nContent-Disposition: form-data; name=\"file\"; filename=\"rec.wav\"\r\n"
               "Content-Type: audio/wav\r\n\r\n";
  String post = String("\r\n--") + B + "--\r\n";
  uint32_t len = pre.length() + wavLen + post.length();
  wc->printf("POST %s HTTP/1.1\r\nHost: %s\r\nContent-Type: multipart/form-data; boundary=%s\r\n"
             "Content-Length: %u\r\nConnection: close\r\n\r\n",
             path.c_str(), host.c_str(), B, (unsigned)len);
  wc->print(pre);
  size_t sent = 0;
  while (sent < wavLen) {
    size_t c = wavLen - sent;
    if (c > 4096) c = 4096;
    size_t w = wc->write(wav + sent, c);
    if (!w) break;
    sent += w;
  }
  wc->print(post);
  String resp;
  resp.reserve(8192);  // one allocation: the per-char += used to reallocate the heap
  uint32_t t0 = millis();
  while (millis() - t0 < 90000 && wc->connected()) {
    while (wc->available()) {
      int c = wc->read();
      if (c < 0) break;
      resp += (char)c;
    }
    if (!wc->available() && !wc->connected()) break;
    delay(5);
  }
  wc->stop();
  int sp = resp.indexOf(' ');
  code = sp >= 0 ? resp.substring(sp + 1).toInt() : 0;
  int hdr = resp.indexOf("\r\n\r\n");
  respBody = hdr >= 0 ? resp.substring(hdr + 4) : resp;
  return code == 200;
}

static bool chatOnce(const String &text, String &reply) {
  ChatProfile p = activeChatProfile();
  if (!p.ok) return false;
  JsonDocument req;
  String path;
  if (p.google) {
    req["contents"][0]["role"] = "user";
    req["contents"][0]["parts"][0]["text"] = text;
    req["systemInstruction"]["parts"][0]["text"] =
        "Sei l'assistente del robot ESP32: rispondi in italiano, in modo breve e diretto.";
    path = "/models/" + p.model + ":generateContent";
  } else {
    req["model"] = p.model.length() ? p.model : "local-llm";
    req["messages"][0]["role"] = "system";
    req["messages"][0]["content"] =
        "Sei l'assistente del robot ESP32: rispondi in italiano, in modo breve e diretto.";
    req["messages"][1]["role"] = "user";
    req["messages"][1]["content"] = text;
    // The OpenAI-compatible endpoint is /v1/chat/completions. A profile URL that already
    // ends with /v1 (LM Studio and friends) gets /chat/completions; otherwise the full
    // /v1/chat/completions (the Voicebox server at :17500).
    path = (p.url.indexOf("/v1") >= 0) ? "/chat/completions" : "/v1/chat/completions";
  }
  String payload;
  serializeJson(req, payload);
  String body;
  int code = 0;
  if (!httpPostJson(p, path, payload, body, code) || code != 200) return false;
  JsonDocument d;
  if (deserializeJson(d, body)) return false;
  if (p.google) {
    JsonArray parts = d["candidates"][0]["content"]["parts"];
    for (JsonObject o : parts) reply += String(o["text"] | "");
  } else {
    reply = String(d["choices"][0]["message"]["content"] | "");
  }
  return reply.length() > 0;
}

// The unified server: one URL for everything. A profile that still carries a trailing
// "/v1" (the old chat-only form) is normalised: the endpoints are added by the caller.
static String serverBase(const String &url) {
  String b = url;
  while (b.endsWith("/")) b.remove(b.length() - 1);
  if (b.endsWith("/v1")) b.remove(b.length() - 3);
  return b;
}

// One blocking /transcribe of what was recorded: 202 (model downloading) is
// retried, the answer is the transcript.
static bool sttBuffer(String &text) {
  ChatProfile vp = voiceProfile();
  String base = serverBase(vp.sttUrl.length() ? vp.sttUrl : (vp.ttsUrl.length() ? vp.ttsUrl : vp.url));
  while (base.endsWith("/")) base.remove(base.length() - 1);
  if (!base.length() || !gRec || gRecN < 4000) {
    snprintf(gVoice.err, sizeof(gVoice.err), "registrazione troppo corta");
    return false;
  }
  String model = vp.sttModel.length() ? vp.sttModel : String("parakeet-ultra");
  uint32_t wavLen = 44 + (uint32_t)gRecN * 2u;
  for (int tries = 0; tries < 45; tries++) {
    String body;
    int code = 0;
    if (httpPostWav(base, "/transcribe", gRec, wavLen, model, body, code)) {
      JsonDocument d;
      if (deserializeJson(d, body)) {
        snprintf(gVoice.err, sizeof(gVoice.err), "trascrizione non valida");
        return false;
      }
      text = String(d["text"] | "").c_str();
      strncpy(gVoice.heard, text.c_str(), sizeof(gVoice.heard) - 1);
      gVoice.heard[sizeof(gVoice.heard) - 1] = 0;
      if (!text.length()) {
        snprintf(gVoice.err, sizeof(gVoice.err), "niente da trascrivere");
        return false;
      }
      Serial.printf("voice: heard '%s'\n", gVoice.heard);
      return true;
    }
    if (code == 202) {
      Serial.printf("voice: whisper in download (%d)\n", tries + 1);
      vTaskDelay(pdMS_TO_TICKS(10000));
      continue;
    }
    snprintf(gVoice.err, sizeof(gVoice.err), "transcribe http %d", code);
    return false;
  }
  snprintf(gVoice.err, sizeof(gVoice.err), "modello STT non pronto");
  return false;
}

// One task, three blocking calls: transcribe what the button recorded, ask the
// assistant, speak the answer. No status polling, no state machine: each call
// waits for its answer and then the next one starts.

// The Voicebox /generate answers with the audio INLINE as base64 ({"success":true,
// "audioBase64":"..."}): a small decoder, no library. The result is a WAV in the PSRAM,
// because the internal heap is what the TLS and the decoder stack need.
static uint8_t *b64decode(const char *src, size_t len, size_t *outLen) {
  static signed char T[256];
  static bool ready = false;
  if (!ready) {
    memset(T, -1, sizeof(T));
    const char *A = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";
    for (int i = 0; i < 64; i++) T[(uint8_t)A[i]] = (signed char)i;
    ready = true;
  }
  uint8_t *out = (uint8_t *)heap_caps_malloc(len / 4 * 3 + 4, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
  if (!out) return nullptr;
  uint32_t acc = 0;
  int bits = 0;
  size_t n = 0;
  for (size_t i = 0; i < len; i++) {
    unsigned char c = (unsigned char)src[i];
    if (c == '=' || c == '\r' || c == '\n') continue;
    signed char v = (c < 128) ? (signed char)T[c] : -1;
    if (v < 0) continue;
    acc = (acc << 6) | (uint32_t)v;
    bits += 6;
    if (bits >= 8) {
      bits -= 8;
      out[n++] = (uint8_t)((acc >> bits) & 0xFF);
    }
  }
  *outLen = n;
  return out;
}

// The WAV of the answer (PCM 16 bit, mono or stereo, at the rate written in the header) ->
// the player. The server answers at 24 kHz, but the device reads the rate from the file: if a
// server ever answers at another rate, the voice is still at the right speed and the balloon
// still lasts as long as the audio.
static bool playWav(const uint8_t *b, size_t n) {
  uint32_t pos = 12, off = 0, len = 0, rate = 0;
  uint16_t ch = 1;
  while (pos + 8 <= n) {
    uint32_t csz = (uint32_t)b[pos + 4] | ((uint32_t)b[pos + 5] << 8) | ((uint32_t)b[pos + 6] << 16) |
                   ((uint32_t)b[pos + 7] << 24);
    if (!memcmp(b + pos, "fmt ", 4)) {
      if (pos + 24 > n) break;
      ch = (uint16_t)((uint16_t)b[pos + 10] | ((uint16_t)b[pos + 11] << 8));
      rate = (uint32_t)b[pos + 12] | ((uint32_t)b[pos + 13] << 8) | ((uint32_t)b[pos + 14] << 16) |
             ((uint32_t)b[pos + 15] << 24);
      if (ch == 0) ch = 1;
    } else if (!memcmp(b + pos, "data", 4)) {
      off = pos + 8;
      len = csz;
      break;
    }
    pos += 8 + csz + (csz & 1);
  }
  if (!off || off + 2 > n) {
    snprintf(gVoice.err, sizeof(gVoice.err), "wav senza dati");
    return false;
  }
  if (!rate) rate = 24000;  // no header: the rate the server promises
  size_t total = (len > n - off) ? (n - off) / 2 : len / 2;  // frames (samples per channel)
  Serial.printf("voice: wav %u frame @ %u Hz ch=%u (%.2f s)\n", (unsigned)total, rate, (unsigned)ch,
                total / (float)rate);
  if (player_) player_->clear();
  // A new answer: the speech offsets start from zero (the balloon follows the voice).
  gSrcFrames = 0;
  gVoice.speechStartMs = 0;
  gVoice.speechEndMs = 0;
  size_t doneS = 0;
  int16_t *mono = gDownmix;  // static: no stack cost
  while (doneS < total && !gVoiceAbort) {
    size_t chunk = total - doneS;
    if (chunk > 2048) chunk = 2048;
    const int16_t *src = (const int16_t *)(b + off + doneS * 2 * ch);
    const int16_t *pcm = src;
    if (ch >= 2) {
      for (size_t i = 0; i < chunk; i++) {
        int32_t acc = src[i * ch] + src[i * ch + 1];
        mono[i] = (int16_t)(acc / 2);
      }
      pcm = mono;
    }
    if (player_) player_->pushPcm(pcm, chunk, (int)rate);
    if (!gVoice.playing) {
      gVoice.playing = true;
      gVoice.audioStartMs = millis();
    }
    doneS += chunk;
    vTaskDelay(pdMS_TO_TICKS(180));
  }
  return true;
}


// The samples of the answer -> the player, at the rate written in the WAV header. The server
// sends mono 16 bit; a stereo WAV is downmixed instead of played at double speed. Returns the
// number of frames queued, so the caller can account for them.
static size_t pushAnswerPcm(const uint8_t *pcm, size_t nBytes, uint32_t rate, uint16_t ch) {
  if (!pcm || nBytes < 2) return 0;
  if (!rate) rate = 24000;
  if (ch < 1) ch = 1;
  int16_t *mono = gDownmix;  // static: no stack cost (the voice task is short of it)
  const int16_t *src = (const int16_t *)pcm;
  size_t frames = nBytes / 2;
  if (ch >= 2) {
    frames /= ch;
    if (frames > 2048) frames = 2048;
    for (size_t i = 0; i < frames; i++) {
      const int16_t *s = src + i * ch;
      int32_t acc = 0;
      for (uint16_t c = 0; c < ch; c++) acc += s[c];
      mono[i] = (int16_t)(acc / ch);
    }
    src = mono;
  }
  gPaCalls++;
  gPaFrames += (uint32_t)frames;
  gPaRate = rate;
  gPaCh = ch;
  // Where the voice really starts and ends: Supertonic adds silence at the beginning and
  // at the end of the WAV, and the balloon must follow the SPEECH, not the file. The
  // frames are counted from the beginning of the answer, so the offsets are exact.
  for (size_t i = 0; i < frames; i++) {
    int32_t v = src[i];
    if (v > 400 || v < -400) {
      uint32_t at = (uint32_t)(((uint64_t)(gSrcFrames + i) * 1000ULL) / rate);
      if (gVoice.speechStartMs == 0 || at < gVoice.speechStartMs) gVoice.speechStartMs = at;
      if (at > gVoice.speechEndMs) gVoice.speechEndMs = at;
    }
  }
  gSrcFrames += (uint32_t)frames;
  if (player_) {
    player_->pushPcm(src, frames, (int)rate);
    gPaRet = 1;
  } else {
    gPaRet = 2;  // no player: the samples are lost
  }
  if (!gVoice.playing) {
    gVoice.playing = true;           // the answer is on the glass: the text can start
    gVoice.audioStartMs = millis();  // the voice starts now: the letters follow it
  }
  return frames;
}

// The TTS audio is STREAMED, not buffered: a 5 s reply is ~290 KB of WAV (~390 KB as
// base64, measured on the server), far more than the internal heap. The body is consumed
// in 512-byte blocks, the base64 is decoded on the fly, the WAV header is parsed on the
// first bytes and the PCM is pushed to the player as it arrives: the memory stays
// constant whatever the length of the reply.
// Returns: 1 = played, 0 = a small JSON answer (the caller parses it), -1 = error.
// Extracts a string field from a (possibly truncated) JSON object: the voice-chat answer
// puts the chat id and the two texts before the audio, so the prefix can be read while the
// audio is still streaming. A \" escape is reduced to the character itself.
// Copies a JSON string value ("...") from src into out, decoding the escapes: \" \\ \/ \b \f
// \n \r \t and \uXXXX. The last one matters: the server (System.Text.Json) writes the
// emojis as surrogate pairs (the Italian accents are raw UTF-8, the emoji are not), so
// without this the balloon would show the literal "\uD83D\uDE0A". The pair becomes the
// four UTF-8 bytes of the character: the balloon then drops it (no glyph) instead of
// printing the escape.
static void jsonStr(const String &j, const char *key, char *out, size_t n) {
  if (!n) return;
  out[0] = 0;
  String pat = String("\"") + key + "\":\"";
  int p0 = j.indexOf(pat);
  if (p0 < 0) return;
  p0 += pat.length();
  size_t o = 0;
  uint32_t hi = 0;  // the high surrogate of a pair, 0 when there is none pending
  while (p0 < (int)j.length() && o + 1 < n) {
    char c = j[p0++];
    if (c == '\\' && p0 < (int)j.length()) {
      char e = j[p0++];
      if (e == 'n' || e == 't') c = ' ';
      else if (e == 'u' && p0 + 4 <= (int)j.length()) {
        // \uXXXX (the hex digits are read as they come, no String allocation)
        uint32_t cp = 0;
        bool ok = true;
        for (int k = 0; k < 4; k++) {
          char h = j[p0++];
          cp <<= 4;
          if (h >= '0' && h <= '9') cp |= (uint32_t)(h - '0');
          else if (h >= 'a' && h <= 'f') cp |= (uint32_t)(h - 'a' + 10);
          else if (h >= 'A' && h <= 'F') cp |= (uint32_t)(h - 'A' + 10);
          else { ok = false; break; }
        }
        if (!ok) continue;
        if (cp >= 0xD800 && cp <= 0xDBFF) { hi = cp; continue; }  // the first half of a pair
        if (cp >= 0xDC00 && cp <= 0xDFFF && hi) {                 // the second half
          cp = 0x10000 + ((hi - 0xD800) << 10) + (cp - 0xDC00);
          hi = 0;
        }
        // UTF-8, up to 4 bytes
        if (cp < 0x80) {
          if (o + 1 >= n) break;
          out[o++] = (char)cp;
        } else if (cp < 0x800) {
          if (o + 2 >= n) break;
          out[o++] = (char)(0xC0 | (cp >> 6));
          out[o++] = (char)(0x80 | (cp & 0x3F));
        } else if (cp < 0x10000) {
          if (o + 3 >= n) break;
          out[o++] = (char)(0xE0 | (cp >> 12));
          out[o++] = (char)(0x80 | ((cp >> 6) & 0x3F));
          out[o++] = (char)(0x80 | (cp & 0x3F));
        } else {
          if (o + 4 >= n) break;
          out[o++] = (char)(0xF0 | (cp >> 18));
          out[o++] = (char)(0x80 | ((cp >> 12) & 0x3F));
          out[o++] = (char)(0x80 | ((cp >> 6) & 0x3F));
          out[o++] = (char)(0x80 | (cp & 0x3F));
        }
        continue;
      } else c = e;
    }
    if (c == '"') break;
    out[o++] = c;
  }
  out[o] = 0;
}

static char gVoiceDiag[180] = {0};  // the last streaming attempt, for /api/voice/status

// The streaming core of the voice answers: the body is consumed in 512-byte blocks, the
// base64 is decoded on the fly, the WAV header is parsed on the first bytes and the PCM is
// pushed to the player as it arrives: the memory stays constant whatever the length of the
// answer (a 5 s reply is ~290 KB of WAV, ~390 KB as base64).
// Returns 1 = audio played, 0 = a small JSON (copied into jsonOut), -1 = error.
static int streamVoiceBody(Client *wc, bool b64, bool chunked, char *jsonOut, size_t jsonOutSize,
                           char *chatId, size_t chatIdSize, char *userText, size_t userTextSize,
                           char *asstText, size_t asstTextSize) {
  String pre;
  int state = 0;  // 0 = prefix (the JSON), 1 = base64, 2 = small JSON
  uint32_t acc = 0;
  int bits = 0;
  uint8_t wavHdr[256];
  size_t wavHdrLen = 0;
  uint32_t dataOff = 0, dataLen = 0, rate = 0;
  uint16_t wavCh = 1;  // NOT "ch": inside the loop below "ch" is the character being read
  bool pcm = false;
  size_t pushed = 0, total = 0;
  uint8_t *pcmBuf = gPcmBuf;  // static: see the note next to its declaration
  size_t pcmN = 0;
  uint8_t rbuf[512];
  // The chunked framing ([size]\r\n[data]\r\n...): Kestrel sends the audio this way and the
  // chunks split the JSON in the middle ("audioBase64": is cut in two by a chunk boundary),
// so the body is dechunked BEFORE looking for the marker.
  String sz;
  size_t need = 0, got = 0;
  int chState = 0;  // 0 = size line, 1 = data, 2 = the CR of the data, 3 = the LF of the size
  // A new answer: the speech offsets and the frame counter start from zero (the balloon
  // uses them to know where the voice is).
  gSrcFrames = 0;
  gVoice.speechStartMs = 0;
  gVoice.speechEndMs = 0;
  uint32_t tEnd = millis() + 240000;
  while (millis() < tEnd && state != 2 && !gVoiceAbort) {
    int n = wc->read(rbuf, sizeof(rbuf));
    if (n <= 0) {
      if (!wc->connected()) break;
      delay(2);
      continue;
    }
    for (int k = 0; k < n && !gVoiceAbort; k++) {
      char ch = (char)rbuf[k];
      if (chunked) {
        if (chState == 0) {
          if (ch == '\r') {
            chState = 3;
            continue;
          }
          if (sz.length() < 8) sz += ch;
          continue;
        }
        if (chState == 3) {
          if (ch != '\n') continue;
          need = (size_t)strtoul(sz.c_str(), nullptr, 16);
          sz = "";
          got = 0;
          if (need == 0) {  // the last chunk
            wc->stop();
            break;
          }
          chState = 1;
          continue;
        }
        if (chState == 1) {
          if (got >= need) {  // the data is complete: skip its CRLF
            chState = 2;
            continue;
          }
          got++;
          if (got > need) continue;
        } else if (chState == 2) {
          if (ch == '\n') {
            chState = 0;
            sz = "";
          }
          continue;
        }
      }
      if (state == 0) {
        pre += ch;
        if (strstr(pre.c_str(), "\"audioBase64\":\"") != nullptr) {
          // The JSON prefix holds the texts: keep them for the bubbles.
          if (chatId) jsonStr(pre, "chatId", chatId, chatIdSize);
          if (userText) jsonStr(pre, "userText", userText, userTextSize);
          if (asstText) jsonStr(pre, "assistantText", asstText, asstTextSize);
          state = b64 ? 1 : 2;
        } else if (pre.length() >= 4096) {
          // Too much JSON before the marker: this is not a voice answer. Stop reading
          // instead of waiting for the end of a body that could be huge.
          state = 2;
          wc->stop();
          break;
        }
        continue;
      }
      if (state == 2) {
        if (pre.length() + 1 < jsonOutSize) pre += ch;
        continue;
      }
      // state 1: the base64 of the WAV
      if (ch == '"') {
        state = 2;
        continue;
      }
      signed char v = (ch >= 'A' && ch <= 'Z') ? (signed char)(ch - 'A')
                  : (ch >= 'a' && ch <= 'z') ? (signed char)(ch - 'a' + 26)
                  : (ch >= '0' && ch <= '9') ? (signed char)(ch - '0' + 52)
                  : (ch == '+') ? 62 : (ch == '/') ? 63 : -1;
      if (v < 0) continue;
      acc = (acc << 6) | (uint32_t)v;
      bits += 6;
      if (bits < 8) continue;
      bits -= 8;
      uint8_t byte = (uint8_t)((acc >> bits) & 0xFF);
      if (!pcm) {
        if (wavHdrLen < sizeof(wavHdr)) wavHdr[wavHdrLen++] = byte;
        if (wavHdrLen >= 44) {
          // The chunks: "fmt " gives the rate and the channels, "data" the samples. The rate
          // is the one of the file, not the one assumed: the voice must last as long as the
          // audio, whatever the server sends.
          uint32_t pos = 12;
          dataOff = 0;
          dataLen = 0;
          while (pos + 8 <= wavHdrLen) {
            uint32_t csz = (uint32_t)wavHdr[pos + 4] | ((uint32_t)wavHdr[pos + 5] << 8) |
                           ((uint32_t)wavHdr[pos + 6] << 16) | ((uint32_t)wavHdr[pos + 7] << 24);
            if (!memcmp(wavHdr + pos, "fmt ", 4)) {
              if (pos + 24 <= wavHdrLen) {
                wavCh = (uint16_t)((uint16_t)wavHdr[pos + 10] | ((uint16_t)wavHdr[pos + 11] << 8));
                rate = (uint32_t)wavHdr[pos + 12] | ((uint32_t)wavHdr[pos + 13] << 8) |
                       ((uint32_t)wavHdr[pos + 14] << 16) | ((uint32_t)wavHdr[pos + 15] << 24);
                if (wavCh < 1) wavCh = 1;
              }
            } else if (!memcmp(wavHdr + pos, "data", 4)) {
              dataOff = pos + 8;
              dataLen = csz;
              break;
            }
            pos += 8 + csz + (csz & 1);
          }
            if (dataOff > 0 && dataOff < wavHdrLen) {
              pcm = true;
              if (!rate) rate = 24000;
              size_t have = wavHdrLen - dataOff;
              if (have > sizeof(gPcmBuf)) have = sizeof(gPcmBuf);  // NOT sizeof(pcmBuf): it is a pointer
              memcpy(pcmBuf, wavHdr + dataOff, have);
              pcmN = have;
              if (dataLen) {
                total = dataLen / 2 / (wavCh >= 2 ? wavCh : 1);
                // How long the answer lasts: the balloon uses it to follow the voice.
                gVoice.audioMs = (uint32_t)((uint64_t)total * 1000ULL / rate);
              }
              Serial.printf("voice: wav %u Hz ch=%u, %u frame (~%u ms)\n", rate, (unsigned)wavCh,
                            (unsigned)total, (unsigned)gVoice.audioMs);
            } else if (wavHdrLen >= sizeof(wavHdr)) {
            dataOff = wavHdrLen;
            pcm = true;
          }
        }
      } else {
        if (pcmN < sizeof(gPcmBuf)) pcmBuf[pcmN++] = byte;  // NOT sizeof(pcmBuf): it is a pointer
      }
      if (pcm && pcmN >= 8192) {
        pushed += pushAnswerPcm(pcmBuf, pcmN, rate, wavCh);
        pcmN = 0;
        // Pace on the QUEUE, not on a fixed delay: 150 ms of sleep for every ~170 ms of
        // audio starved the ring at the end of every answer (the speaker clicked between
        // the chunks). Now the next chunk goes in as soon as the queue is below ~400 ms:
        // the speaker always has something to play, and the ring cannot grow forever.
        uint32_t guard = millis() + 3000;
        while (!gVoiceAbort && player_ && player_->queuedSeconds() > 0.40f && millis() < guard)
          vTaskDelay(pdMS_TO_TICKS(10));
      }
    }
    if (chunked && need == 0 && chState == 3) break;  // the last chunk
  }
  if (pcm && pcmN >= 2) {
    pushed += pushAnswerPcm(pcmBuf, pcmN, rate, wavCh);
  }
  // NOTE: do NOT set pushed = total here: "pushed" is what really reached the player,
  // and the diagnostic must tell the truth when an answer is cancelled halfway.
  wc->stop();
  if (gVoiceAbort) return -2;  // the answer was cancelled: nothing to show
  // The diagnostic of the last answer (visible in /api/voice/status): the rate and the
  // channels read in the WAV, how many frames were queued and how long the audio is.
  snprintf(gVoiceDiag, sizeof(gVoiceDiag), "wav %u Hz ch=%u, %u/%u frame, audio %u ms", rate,
           (unsigned)wavCh, (unsigned)pushed, (unsigned)total, (unsigned)gVoice.audioMs);
  // The base64 ends with a quote: at the end of a NORMAL answer the state becomes 2 too.
  // What matters is whether the audio was played; only a small JSON that arrived before
  // any audio (an error, or the previous server's {"id":...}) is a no-audio answer.
  if (pushed > 0) return 1;
  if (state == 0) {
    // The body ended without the audio marker: it is a JSON answer (an error, or a
    // reply without audio). The texts are still useful: read them from the prefix.
    state = 2;
    if (chatId) jsonStr(pre, "chatId", chatId, chatIdSize);
    if (userText) jsonStr(pre, "userText", userText, userTextSize);
    if (asstText) jsonStr(pre, "assistantText", asstText, asstTextSize);
  }
  if (state == 2 && jsonOut && jsonOutSize) {
    strncpy(jsonOut, pre.c_str(), jsonOutSize - 1);
    jsonOut[jsonOutSize - 1] = 0;
    return 0;
  }
  return -1;
}

// Reads the status line and the headers (the body is left in the client).
static bool readHttpHead(Client *wc, String &hdr, int &code) {
  hdr = "";
  uint32_t t0 = millis();
  while (!hdr.endsWith("\r\n\r\n") && millis() - t0 < 30000) {
    if (!wc->connected()) break;
    int c = wc->read();
    if (c < 0) {
      delay(2);
      continue;
    }
    hdr += (char)c;
    if (hdr.length() > 2048) break;
  }
  int sp = hdr.indexOf(' ');
  code = sp >= 1 ? hdr.substring(sp + 1).toInt() : 0;
  return code > 0 && hdr.endsWith("\r\n\r\n");
}

// POST /generate {text, profileId, language, format} and stream the answer.
// Returns 1 = played, 0 = a small JSON (gVoice.json), -1 = error.
static int ttsStream(const String &base, const String &path, const String &payload, bool b64) {
  int i = base.indexOf("://");
  if (i < 0) return -1;
  bool https = base.substring(0, i) == "https";
  String rest = base.substring(i + 3), host = rest;
  int port = https ? 443 : 80;
  int sl = rest.indexOf('/');
  if (sl >= 0) host = rest.substring(0, sl);
  int colon = host.indexOf(':');
  if (colon >= 0) {
    int pp = host.substring(colon + 1).toInt();
    host = host.substring(0, colon);
    if (pp > 0 && pp <= 65535) port = pp;
  }
  WiFiClient plain;
  WiFiClientSecure secure;
  Client *wc;
  if (https) {
    secure.setInsecure();
    wc = &secure;
  } else
    wc = &plain;
  wc->setTimeout(30000);
  NetActivity::wifi();
  if (!wc->connect(host.c_str(), port)) {
    snprintf(gVoice.err, sizeof(gVoice.err), "tts: connessione");
    return -1;
  }
  wc->printf("POST %s HTTP/1.1\r\nHost: %s\r\nUser-Agent: voki\r\nContent-Type: application/json\r\n"
             "Accept: */*\r\nConnection: close\r\nContent-Length: %u\r\n\r\n%s",
             path.c_str(), host.c_str(), (unsigned)payload.length(), payload.c_str());
  String hdr;
  int code = 0;
  if (!readHttpHead(wc, hdr, code)) {
    wc->stop();
    if (!code) snprintf(gVoice.err, sizeof(gVoice.err), "tts: risposta");
    else snprintf(gVoice.err, sizeof(gVoice.err), "tts http %d", code);
    return -1;
  }
  Serial.printf("voice: http %d, %u byte di header, chunked %u, len %u\n", code, (unsigned)hdr.length(),
                (unsigned)(hdr.indexOf("chunked") >= 0), (unsigned)(hdr.indexOf("Content-Length") >= 0));
  if (code != 200) {
    wc->stop();
    snprintf(gVoice.err, sizeof(gVoice.err), "tts http %d", code);
    return -1;
  }
  gVoice.json[0] = 0;
  bool chunked = hdr.indexOf("chunked") >= 0;
  return streamVoiceBody(wc, b64, chunked, gVoice.json, sizeof(gVoice.json), nullptr, 0, nullptr, 0,
                         nullptr, 0);
}

// ---- the voice chat: audio -> STT -> LLM (with the history) -> TTS, in one call ---------
// POST /v1/voice/chat (multipart: file, chat_id, language, voice). The answer carries the
// chat id, the two texts (the bubbles) and the audio (base64 WAV), which is streamed.
// Returns 1 = played, 0 = a small JSON (gVoice.json), -1 = error.
static int voiceChatOnce(const String &base, const String &chatId, const uint8_t *wav, size_t wavLen,
                         const String &voice) {
  int i = base.indexOf("://");
  if (i < 0 || !wav || wavLen < 44) return -1;
  bool https = base.substring(0, i) == "https";
  String rest = base.substring(i + 3), host = rest;
  int port = https ? 443 : 80;
  int sl = rest.indexOf('/');
  if (sl >= 0) host = rest.substring(0, sl);
  int colon = host.indexOf(':');
  if (colon >= 0) {
    int pp = host.substring(colon + 1).toInt();
    host = host.substring(0, colon);
    if (pp > 0 && pp <= 65535) port = pp;
  }
  WiFiClient plain;
  WiFiClientSecure secure;
  Client *wc;
  if (https) {
    secure.setInsecure();
    wc = &secure;
  } else
    wc = &plain;
  wc->setTimeout(30000);
  NetActivity::wifi();
  if (!wc->connect(host.c_str(), port)) {
    snprintf(gVoice.err, sizeof(gVoice.err), "voice: connessione");
    return -1;
  }
  const char *B = "----vokiVoice";
  String pre = String("--") + B + "\r\nContent-Disposition: form-data; name=\"file\"; filename=\"rec.wav\"\r\n"
               "Content-Type: audio/wav\r\n\r\n";
  String mid = "\r\n--" + String(B) + "\r\nContent-Disposition: form-data; name=\"language\"\r\n\r\nauto\r\n--" +
               String(B) + "\r\nContent-Disposition: form-data; name=\"voice\"\r\n\r\n" + voice + "\r\n--" +
               String(B) + "\r\nContent-Disposition: form-data; name=\"chat_id\"\r\n\r\n" + chatId + "\r\n--" +
               String(B) + "--\r\n";
  uint32_t len = pre.length() + wavLen + mid.length();
  String hostHeader = host;
  if (port != 80 && port != 443) hostHeader += ":" + String(port);
  wc->printf("POST /v1/voice/chat HTTP/1.1\r\nHost: %s\r\nContent-Type: multipart/form-data; boundary=%s\r\n"
             "Content-Length: %u\r\nConnection: close\r\n\r\n",
             hostHeader.c_str(), B, (unsigned)len);
  wc->print(pre);
  size_t sent = 0;
  while (sent < wavLen) {
    size_t c = wavLen - sent;
    if (c > 4096) c = 4096;
    size_t w = wc->write(wav + sent, c);
    if (!w) break;
    sent += w;
  }
  wc->print(mid);
  String hdr;
  int code = 0;
  if (!readHttpHead(wc, hdr, code)) {
    wc->stop();
    if (!code) snprintf(gVoice.err, sizeof(gVoice.err), "voice: risposta");
    else snprintf(gVoice.err, sizeof(gVoice.err), "voice http %d", code);
    return -1;
  }
  if (code != 200) {
    // The server answered with an error (400 "no speech detected", 503, ...): read the
    // small JSON body so the message can be shown in the balloon instead of the code.
    String body;
    bool chunked = hdr.indexOf("chunked") >= 0;
    uint32_t t0 = millis();
    if (chunked) {
      char line[80];
      while (body.length() < 400 && wc->connected() && millis() - t0 < 5000) {
        int n = 0;
        while (n < (int)sizeof(line) - 1) {
          int c = wc->read();
          if (c < 0) {
            delay(2);
            continue;
          }
          if (c == '\n') break;
          line[n++] = (char)c;
        }
        line[n] = 0;
        if (!n) break;
        long sz = strtol(line, nullptr, 16);
        if (sz <= 0) break;
        for (long i = 0; i < sz && body.length() < 400; i++) {
          int c = wc->read();
          if (c < 0) {
            delay(2);
            continue;
          }
          body += (char)c;
        }
        wc->read();  // the CRLF after the chunk
      }
    } else {
      int len = 0;
      int cl = hdr.indexOf("Content-Length:");
      if (cl >= 0) len = hdr.substring(cl + 15).toInt();
      if (len <= 0 || len > 400) len = 400;
      while (body.length() < len && wc->connected() && millis() - t0 < 5000) {
        int c = wc->read();
        if (c < 0) {
          delay(2);
          continue;
        }
        body += (char)c;
      }
    }
    wc->stop();
    snprintf(gVoice.err, sizeof(gVoice.err), "voice http %d", code);
    if (body.length()) {
      strncpy(gVoice.json, body.c_str(), sizeof(gVoice.json) - 1);
      gVoice.json[sizeof(gVoice.json) - 1] = 0;
      return 0;  // a small JSON: the task reads the message and shows it
    }
    return -1;
  }
  gVoice.json[0] = 0;
  bool chunked = hdr.indexOf("chunked") >= 0;
  return streamVoiceBody(wc, true, chunked, gVoice.json, sizeof(gVoice.json), gVoice.chatId,
                         sizeof(gVoice.chatId), gVoice.heard, sizeof(gVoice.heard), gChat.text,
                         sizeof(gChat.text));
}

static void voiceTtsTask(void *) {
  for (;;) {
    if (!gVoice.busy) {
      vTaskDelay(pdMS_TO_TICKS(100));
      continue;
    }
    gVoice.busy = true;
    gVoice.ok = false;
    gVoice.err[0] = 0;
    gVoice.heard[0] = 0;

    String speak = gVoice.text;
    if (gVoice.stt) {
      // The web button "Registra 4s": record four seconds and send them to the SAME
      // unified voice chat (the server transcribes, answers and speaks), so there is
      // no second transcription on the server.
      gVoice.stt = false;
      if (!gRec) gRec = (uint8_t *)ps_malloc(44 + REC_SAMPLES * 2);
      if (!gRec || !listener_) {
        snprintf(gVoice.err, sizeof(gVoice.err), "microfono non pronto");
        gVoice.busy = false;
        continue;
      }
      gRecN = 0;
      gRecOn = true;
      listener_->setSink(recSink, nullptr);
      listener_->setSinkEnabled(true);
      Serial.println("voice: recording 4 s");
      uint32_t tRec = millis();
      while (gRecOn && (uint32_t)(millis() - tRec) < 4500) vTaskDelay(pdMS_TO_TICKS(50));
      gRecOn = false;
      listener_->setSinkEnabled(false);
      listener_->setSink(nullptr, nullptr);
      Serial.printf("voice: recorded %u samples\n", (unsigned)gRecN);
      if (gRecN < 4000) {
        snprintf(gVoice.err, sizeof(gVoice.err), "registrazione troppo corta");
        gVoice.busy = false;
        continue;
      }
      writeWavHeader((uint32_t)gRecN);
      gVoice.chain = true;  // the chain below sends it and speaks the answer
    }
    if (gVoice.chain) {
      gVoice.chain = false;
      gVoice.playing = false;  // the next answer starts from scratch
      gVoice.audioMs = 0;
      gVoice.audioStartMs = 0;
      gVoiceAbort = false;  // a new answer: no interruption is pending
      uint32_t t0 = millis();
      // The unified server: ONE call does STT + LLM (with the history) + TTS and returns
      // the two texts (for the bubbles) together with the audio, which is streamed. The
      // chat id keeps the conversation going (the server closes it after 2 min idle).
      if (!gVoice.chatId[0]) {
        String saved = nvsGet("assist", "chatid", "");
        snprintf(gVoice.chatId, sizeof(gVoice.chatId), "%s", saved.c_str());
      }
      ChatProfile vp = voiceProfile();
      String base = serverBase(vp.url);
      bool voiced = false;
      if (base.length() && gRec && gRecN >= 4000) {
        uint32_t wavLen = 44 + (uint32_t)gRecN * 2u;
        // The profile can carry a voice id (0..9) or the name of a Voicebox profile: the
        // server understands the id and "default", which means "the voice chosen in the web
        // page of the server". Anything else becomes "default".
        String voice = vp.ttsModel;
        if (voice.length() && voice != "default") {
          bool numeric = true;
          for (size_t k = 0; k < voice.length(); k++)
            if (voice[k] < '0' || voice[k] > '9') { numeric = false; break; }
          if (!numeric) voice = "default";
        }
        if (!voice.length()) voice = "default";
        gChat.text[0] = 0;  // no stale reply from a previous chat
        int vc = voiceChatOnce(base, String(gVoice.chatId), gRec, wavLen, voice);
        if (gVoiceAbort) {
          // The answer was interrupted on the glass: nothing to show, no error.
          gVoiceAbort = false;
          gVoice.playing = false;
          gVoice.busy = false;
          Serial.println("voice: the answer was cancelled");
          continue;
        }
        if (vc == 1) {
          // The audio was played by the streaming; the bubbles come from the answer.
          if (gVoice.chatId[0]) nvsSet("assist", "chatid", gVoice.chatId);
          gChat.ok = gChat.text[0] != 0;
          Serial.printf("voice: chat %lu ms (heard %u, reply %u)\n",
                        (unsigned long)(millis() - t0), (unsigned)strlen(gVoice.heard),
                        (unsigned)strlen(gChat.text));
          Serial.printf("voice: answer audio %u ms (the balloon follows the voice)\n", (unsigned)gVoice.audioMs);
          voiced = true;
        } else if (vc == 0) {
          // A small JSON instead of the audio: an error (400 "no speech detected", 503).
          // Show its message in the balloon (the server speaks English: the few known
          // cases are translated).
          Serial.printf("voice: chat answer: %.90s\n", gVoice.json);
          JsonDocument ed;
          if (!deserializeJson(ed, gVoice.json)) {
            String m = String(ed["detail"] | "");
            if (!m.length()) m = String(ed["error"] | "");
            if (!m.length()) m = String(ed["title"] | "");
            if (m == "no speech detected") snprintf(gVoice.err, sizeof(gVoice.err), "nessun parlato");
            else if (m == "file is required") snprintf(gVoice.err, sizeof(gVoice.err), "audio mancante");
            else if (m.length()) snprintf(gVoice.err, sizeof(gVoice.err), "chat: %.60s", m.c_str());
          }
        } else {
          Serial.printf("voice: chat failed (%s)\n", gVoice.err);
        }
      } else if (!gRec || gRecN < 4000) {
        snprintf(gVoice.err, sizeof(gVoice.err), "registrazione troppo corta");
      }
      if (voiced) {
        gVoice.ok = true;
        gVoice.busy = false;
        continue;
      }
      // No fallback: the voice chat IS the chain. It returns the audio and the two texts
  // (the user's and the assistant's), so a separate /transcribe would duplicate the
  // transcription on the server for nothing.
      gVoice.busy = false;
      continue;
    }

    // ---- speak it (the TTS call, blocking) ----
    uint32_t tTts = millis();
    ChatProfile p = voiceProfile();
    String base = serverBase(p.ttsUrl.length() ? p.ttsUrl : p.url);
    while (base.endsWith("/")) base.remove(base.length() - 1);
    if (!base.length()) {
      snprintf(gVoice.err, sizeof(gVoice.err), "nessun URL TTS nel profilo");
      gVoice.busy = false;
      continue;
    }
    JsonDocument req;
    // The Voicebox contract: POST /generate {text, profileId, language, format}. The
  // profile may still carry a voice NAME (the /profiles list is empty on the current
  // server): "default" is the documented fallback.
  String voice = p.ttsModel;
  if (voice.length() && voice.indexOf('-') < 0) {
    String body;
    if (vbHttpGet(base, "/profiles", body)) {
      JsonDocument vp;
      if (!deserializeJson(vp, body)) {
        for (JsonObject o : vp.as<JsonArray>()) {
          if (String(o["name"] | "") == voice) {
            voice = String(o["id"] | "");
            break;
          }
        }
      }
    }
  }
  if (!voice.length()) voice = String("default");
  req["text"] = speak;
  req["profileId"] = voice;
  req["language"] = "it";
  // No "format": the server (Kestrel) rejects the field with 400, the documented example
  // is {text, profileId, language} and the answer is a WAV anyway.
  String payload;
  serializeJson(req, payload);
  // The audio is STREAMED: the current server answers with ~390 KB of base64 for a 5 s
  // reply, which does not fit the internal heap. ttsStream() decodes and plays it chunk
  // by chunk; it returns 1 when the audio was played, 0 with gVoice.json when the answer
  // is a small JSON (the previous server's {id}, or an error), -1 on failure.
  gVoice.json[0] = 0;
    int sr = ttsStream(base, "/generate", payload, true);
    if (gVoiceAbort) {
      gVoiceAbort = false;
      gVoice.playing = false;
      gVoice.busy = false;
      Serial.println("voice: the answer was cancelled");
      continue;
    }
    if (sr == 1) {
    gVoice.ok = true;
    gVoice.busy = false;
    continue;
  }
  if (sr < 0) {  // ttsStream() already set the error
    gVoice.busy = false;
    continue;
  }
  JsonDocument d;
  if (deserializeJson(d, gVoice.json)) {
    snprintf(gVoice.err, sizeof(gVoice.err), "risposta non valida");
    gVoice.busy = false;
    continue;
  }
  String id = String(d["id"] | "");
  if (!id.length()) {
    String det = String(d["detail"]["message"] | "");
    if (!det.length()) det = String(d["detail"] | "");
    if (!det.length()) det = String(d["error"] | "");
    snprintf(gVoice.err, sizeof(gVoice.err), "%.70s", det.c_str());
    gVoice.busy = false;
    continue;
  }
  // The generation is async: wait for it (the first call can also fetch a model).
  bool done = false;
  for (int i = 0; i < 120; i++) {
    vTaskDelay(pdMS_TO_TICKS(1000));
    String hb;
    if (!vbHttpGet(base, "/history?limit=1", hb)) continue;
    JsonDocument hd;
    if (deserializeJson(hd, hb)) continue;
    String st = String(hd["items"][0]["status"] | "");
    if (String(hd["items"][0]["id"] | "") != id) continue;
    if (st == "completed") {
      done = true;
      break;
    }
    if (st == "failed") {
      snprintf(gVoice.err, sizeof(gVoice.err), "generazione fallita");
      break;
    }
  }
  if (!done) {
    if (!gVoice.err[0]) snprintf(gVoice.err, sizeof(gVoice.err), "timeout generazione");
    gVoice.busy = false;
    continue;
  }
  String wav;
  if (!vbHttpGet(base, "/audio/" + id, wav) || wav.length() < 64) {
    snprintf(gVoice.err, sizeof(gVoice.err), "audio non disponibile");
    gVoice.busy = false;
    continue;
  }
  playWav((const uint8_t *)wav.c_str(), wav.length());
  gVoice.ok = true;
  gVoice.busy = false;
  }
}

static void handleApiVoiceTts() {
  NetActivity::wifi();
  String text = server->arg("text");
  if (!text.length()) {
    JsonDocument doc;
    if (!deserializeJson(doc, server->arg("plain")) || !doc["text"].is<const char *>()) {
      sendJson(400, "{\"ok\":false,\"error\":\"text required\"}");
      return;
    }
    text = doc["text"].as<const char *>();
  }
  if (!text.length() || gVoice.busy) {
    sendJson(400, gVoice.busy ? "{\"ok\":false,\"error\":\"busy\"}" : "{\"ok\":false,\"error\":\"empty\"}");
    return;
  }
  if (text.length() > sizeof(gVoice.text) - 1) text = text.substring(0, sizeof(gVoice.text) - 1);
  strncpy(gVoice.text, text.c_str(), sizeof(gVoice.text) - 1);
  gVoice.text[sizeof(gVoice.text) - 1] = 0;
  gVoice.seq++;
  gVoice.busy = true;
  voiceTaskStart();  // lazy: the stack is taken now that the assistant is really used
  sendJson(200, "{\"ok\":true,\"seq\":" + String(gVoice.seq) + "}");
}

// Record 4 s from the microphone and send them to the unified voice chat: the
// server transcribes, answers and speaks, and it gives back both texts.
static void handleApiVoiceStt() {
  NetActivity::wifi();
  if (gVoice.busy) {
    sendJson(400, "{\"ok\":false,\"error\":\"busy\"}");
    return;
  }
  gVoice.seq++;
  gVoice.stt = true;
  gVoice.ok = false;
  gVoice.err[0] = 0;
  gVoice.heard[0] = 0;
  gVoice.busy = true;
  voiceTaskStart();  // lazy: the stack is taken now that the assistant is really used
  sendJson(200, "{\"ok\":true,\"seq\":" + String(gVoice.seq) + "}");
}


static void handleApiVoiceStatus() {
  NetActivity::wifi();
  JsonDocument doc;
  doc["busy"] = gVoice.busy;
  doc["ok"] = gVoice.ok;
  doc["error"] = String(gVoice.err);
  doc["seq"] = gVoice.seq;
  doc["stt"] = String(gVoice.heard);
  doc["diag"] = gVoiceDiag;  // the last streaming attempt (the marker, the prefix)
  String out;
  serializeJson(doc, out);
  sendJson(200, out);
}

// ---- the brain, for the web page ---------------------------------------------------
// What the robot is doing right now: the activity (idle, sleeping, show...), the mood,
// the act that is on the glass and why. It is the state of the real brain, not a
// simulation: the page reads it while the robot works.
static void handleApiFaceState() {
  JsonDocument doc;
  doc["activity"] = brain.activityName();
  doc["reason"] = String(brain.reason());
  const char *mood = "normal";
  switch (brain.mood()) {
    case MOOD_HAPPY: mood = "happy"; break;
    case MOOD_SAD: mood = "sad"; break;
    case MOOD_ANGRY: mood = "angry"; break;
    case MOOD_SLEEPY: mood = "sleepy"; break;
    default: mood = "normal"; break;
  }
  doc["mood"] = mood;
  const char *act = brain.actName();
  doc["act"] = act ? String(act) : String("-");
  doc["night"] = brain.night();
  doc["autonomous"] = brain.autonomous();
  doc["voiceBusy"] = brain.voiceBusy();
  doc["expr"] = String(brain.exprName() ? brain.exprName() : "-");
  String out;
  serializeJson(doc, out);
  sendJson(200, out);
}

// The catalogue of the acts: the page builds the grid from here, so it is always in sync
// with the firmware (a new act appears by itself).
static void handleApiFaceActs() {
  JsonDocument doc;
  JsonArray acts = doc["acts"].to<JsonArray>();
  for (int i = 0; i < Acts::count(); i++) {
    JsonObject a = acts.add<JsonObject>();
    a["i"] = i;
    a["name"] = Acts::get(i).name;
    a["seconds"] = Acts::get(i).duration;
  }
  String out;
  serializeJson(doc, out);
  sendJson(200, out);
}

// The expression of the robot, by name: the page uses it to ask for a different face
// (and the canvas draws the same one, because it reads the table below).
static void handleApiFaceExpr() {
  String name = server->arg("name");
  JsonDocument doc;
  if (!name.length() || name == "-") {
    doc["ok"] = false;
    doc["error"] = "name is required";
    String out;
    serializeJson(doc, out);
    sendJson(400, out);
    return;
  }
  uint8_t e = Expressions::find(name.c_str());
  if (e >= EX_COUNT) {
    doc["ok"] = false;
    doc["error"] = "no such expression";
    String out;
    serializeJson(doc, out);
    sendJson(404, out);
    return;
  }
  brain.force(e, 6000);  // the robot keeps that face for six seconds, then goes on
  NetActivity::wifi();
  doc["ok"] = true;
  doc["expr"] = name;
  String out;
  serializeJson(doc, out);
  sendJson(200, out);
}

// The expression table: the page draws the faces with these numbers (the same the robot
// uses), so the canvas shows the same face and not an approximation chosen by the browser.
static const char *faceEyeKindName(uint8_t k) {
  switch (k) {
    case EK_HEART: return "HEART";
    case EK_SPIRAL: return "SPIRAL";
    case EK_CROSS: return "CROSS";
    case EK_CHEVRON: return "CHEVRON";
    case EK_STAR: return "STAR";
    case EK_RING: return "RING";
    default: return "SHAPE";
  }
}

static const char *faceWobbleName(uint8_t k) {
  switch (k) {
    case WB_BREATHE: return "BREATHE";
    case WB_BOUNCE: return "BOUNCE";
    case WB_SHAKE: return "SHAKE";
    case WB_TREMBLE: return "TREMBLE";
    case WB_SWAY: return "SWAY";
    case WB_PULSE: return "PULSE";
    case WB_NOD: return "NOD";
    default: return "NONE";
  }
}

static void handleApiFaceExprs() {
  JsonDocument doc;
  JsonArray list = doc["exprs"].to<JsonArray>();
  for (int i = 0; i < EX_COUNT; i++) {
    const ExpressionDef &d = Expressions::get((uint8_t)i);
    if (!d.name || !*d.name) continue;
    JsonObject o = list.add<JsonObject>();
    o["i"] = i;
    o["name"] = d.name;
    o["mood"] = d.mood;
    o["ink"] = (uint32_t)d.ink;
    o["decor"] = (uint32_t)d.decor;  // the hearts, the tears, the anger... (the page draws them)
    // The life motion of the expression (the breathing, the sway): the page replays it.
    JsonArray wob = o["wobble"].to<JsonArray>();
    wob.add(faceWobbleName(d.wobble.kind));
    wob.add(d.wobble.amp);
    wob.add(d.wobble.hz);
    o["gazeRange"] = d.gazeRange;  // 0 = the eyes are locked to the front
    o["blinkRate"] = d.blinkRate;  // 0 = it never blinks
    JsonArray eyes = o["eyes"].to<JsonArray>();
    for (int k = 0; k < 2; k++) {
      const EyeParams &e = d.pose.eye[k];
      JsonObject eo = eyes.add<JsonObject>();
      eo["x"] = e.x; eo["y"] = e.y; eo["w"] = e.w; eo["h"] = e.h;
      eo["nTop"] = e.nTop; eo["nBot"] = e.nBot;
      eo["lidT"] = e.lidT; eo["lidTAng"] = e.lidTAng; eo["lidTBend"] = e.lidTBend;
      eo["lidB"] = e.lidB; eo["lidBAng"] = e.lidBAng; eo["lidBBend"] = e.lidBBend;
      eo["pupil"] = e.pupil; eo["pupilW"] = e.pupilW;
      eo["px"] = e.px; eo["py"] = e.py;
      eo["kind"] = faceEyeKindName(d.kind[k]);
    }
    JsonObject m = o["mouth"].to<JsonObject>();
    const MouthParams &mp = d.pose.mouth;
    m["w"] = mp.w; m["curve"] = mp.curve; m["open"] = mp.open;
    m["y"] = mp.y; m["tilt"] = mp.tilt;
  }
  String out;
  serializeJson(doc, out);
  sendJson(200, out);
}

// The frame that is on the glass right now: the composed eyes, the mouth, the colour
// and the decorations, with the blink, the gaze and the act already applied. The page
// draws this, so what the browser shows is what the robot shows - even during an act
// (the acts move the face by themselves, the browser cannot guess them).
static void handleApiFaceLive() {
  NetActivity::wifi();
  JsonDocument doc;
  const FaceEngine *fe = brain.face();
  if (!fe) {
    doc["ok"] = false;
    doc["error"] = "no face";
    String out;
    serializeJson(doc, out);
    sendJson(503, out);
    return;
  }
  FaceEngine::Snapshot s;
  fe->snapshot(s);

  doc["ok"] = true;
  doc["time"] = s.time;
  doc["ink"] = (uint32_t)s.ink;
  doc["gazeX"] = s.gazeX;
  doc["gazeY"] = s.gazeY;
  doc["expr"] = String(Expressions::name(s.current));
  doc["next"] = String(Expressions::name(s.next));
  doc["moving"] = s.moving;
  doc["blend"] = s.blend;
  doc["act"] = String(s.actName ? s.actName : "");
  doc["mouthX"] = s.mouthX;
  doc["mouthY"] = s.mouthY;
  JsonObject mo = doc["mouth"].to<JsonObject>();
  mo["w"] = s.mouth.w; mo["curve"] = s.mouth.curve; mo["open"] = s.mouth.open;
  mo["y"] = s.mouth.y; mo["tilt"] = s.mouth.tilt;
  JsonArray eyes = doc["eyes"].to<JsonArray>();
  for (int e = 0; e < 2; e++) {
    const EyeParams &p = s.eye[e];
    JsonObject eo = eyes.add<JsonObject>();
    eo["x"] = s.eyeX[e]; eo["y"] = s.eyeY[e];
    eo["w"] = p.w; eo["h"] = p.h;
    eo["nTop"] = p.nTop; eo["nBot"] = p.nBot;
    eo["lidT"] = p.lidT; eo["lidTAng"] = p.lidTAng; eo["lidTBend"] = p.lidTBend;
    eo["lidB"] = p.lidB; eo["lidBAng"] = p.lidBAng; eo["lidBBend"] = p.lidBBend;
    eo["pupil"] = p.pupil; eo["pupilW"] = p.pupilW;
    eo["px"] = p.px; eo["py"] = p.py;
    eo["kind"] = faceEyeKindName(s.kind[e]);
    eo["blink"] = s.blink[e];
  }
  JsonArray decor = doc["decor"].to<JsonArray>();
  for (int i = 0; i < DECOR_COUNT; i++) decor.add(s.decor[i]);
  String out;
  serializeJson(doc, out);
  sendJson(200, out);
}

// The expression graph: the nodes are the expressions, the edges the natural transitions
// (the same the engine walks to go from a face to another). The page draws it as a net of
// spheres and lines, with the current expression lit.
static void handleApiFaceGraph() {
  JsonDocument doc;
  JsonArray edges = doc["edges"].to<JsonArray>();
  for (int i = 0; i < ExpressionGraph::edgeCount(); i++) {
    const GraphEdge &e = ExpressionGraph::edge(i);
    JsonObject o = edges.add<JsonObject>();
    o["a"] = e.a;
    o["b"] = e.b;
    o["ms"] = e.ms;
  }
  String out;
  serializeJson(doc, out);
  sendJson(200, out);
}

// A click on the page: play that act NOW. It interrupts what the robot is doing on its
// own (forceAct), because a request from the user wins over the autonomous behaviour -
// otherwise the click would be silently ignored while an act is on the glass.
static void handleApiFaceAct() {
  String name = server->arg("name");
  if (!name.length()) {
    sendJson(400, "{\"error\":\"name is required\"}");
    return;
  }
  int i = Acts::find(name.c_str());
  JsonDocument doc;
  if (i < 0) {
    doc["ok"] = false;
    doc["error"] = "no such act";
    String out;
    serializeJson(doc, out);
    sendJson(404, out);
    return;
  }
  brain.forceAct(i);
  NetActivity::wifi();
  doc["ok"] = true;
  doc["act"] = name;
  String out;
  serializeJson(doc, out);
  sendJson(200, out);
}

// A GET that does not wait for the peer to close: uvicorn (the voicebox) keeps the
// connection alive, so waiting would take the full 20 s. It stops after 1.5 s of
// silence, which is when the body is complete.
static bool vbHttpGet(const String &base, const String &path, String &body) {
  int i = base.indexOf("://");
  if (i < 0) return false;
  bool https = base.substring(0, i) == "https";
  String rest = base.substring(i + 3);
  String host = rest;
  int port = https ? 443 : 80;
  int sl = rest.indexOf('/');
  if (sl >= 0) host = rest.substring(0, sl);
  int colon = host.indexOf(':');
  if (colon >= 0) {
    int pp = host.substring(colon + 1).toInt();
    host = host.substring(0, colon);
    if (pp > 0 && pp <= 65535) port = pp;
  }
  WiFiClient plain;
  WiFiClientSecure secure;
  Client *wc;
  if (https) {
    secure.setInsecure();
    wc = &secure;
  } else {
    wc = &plain;
  }
  wc->setTimeout(8000);
  NetActivity::wifi();
  if (!wc->connect(host.c_str(), port)) return false;
  wc->printf("GET %s HTTP/1.1\r\nHost: %s\r\nUser-Agent: voki\r\nAccept: application/json\r\n"
             "Connection: close\r\n\r\n",
             path.c_str(), host.c_str());
  String resp;
  resp.reserve(8192);
  uint32_t t0 = millis(), last = millis();
  while (millis() - t0 < 12000) {
    bool got = false;
    while (wc->available()) {
      int c = wc->read();
      if (c < 0) break;
      resp += (char)c;
      last = millis();
      got = true;
    }
    if (!got && millis() - last > 1500) break;
    if (!wc->available()) delay(2);
  }
  wc->stop();
  int sp = resp.indexOf(' ');
  int code = sp >= 0 ? resp.substring(sp + 1).toInt() : 0;
  int hdr = resp.indexOf("\r\n\r\n");
  body = hdr >= 0 ? resp.substring(hdr + 4) : resp;
  return code == 200 && body.length() > 0;
}

// The voicebox catalogues: GET <base>/profiles (the voices) and <base>/models
// (the Whisper models). The answer is passed through untouched, the page parses it.
static void handleAssistantVoicebox() {
  NetActivity::wifi();
  JsonDocument doc;
  if (deserializeJson(doc, server->arg("plain")) || !doc["base"].is<const char *>() || !doc["what"].is<const char *>()) {
    sendJson(400, "{\"ok\":false,\"error\":\"base and what required\"}");
    return;
  }
  String base(doc["base"].as<const char *>());
  String what(doc["what"].as<const char *>());
  if (what != "profiles" && what != "models") {
    sendJson(400, "{\"ok\":false,\"error\":\"what must be profiles or models\"}");
    return;
  }
  String b = base;
  while (b.endsWith("/")) b.remove(b.length() - 1);
  // The doc: the catalogue is /v1/models (local-llm, parakeet-ultra, kokoro-82m); the
  // old Voicebox had /models/status with the Whisper names.
  String path = what == "models" ? String("/v1/models") : (String("/") + what);
  String body;
  if (!vbHttpGet(b, path, body)) {
    sendJson(200, "[]");
    return;
  }
  server->sendHeader("Access-Control-Allow-Origin", "*");
  server->sendHeader("Connection", "close");
  server->send(200, "application/json", body);
}

static void handleApiChatProfile() {
  NetActivity::wifi();
  ChatProfile p = activeChatProfile();
  String active = nvsGet("assist", "active", "gemini");
  String prof = nvsGet("assist", "prof", "[]");
  JsonDocument doc;
  doc["active"] = active;
  doc["ok"] = p.ok;
  doc["url"] = p.url;
  doc["keyLen"] = (int)p.key.length();
  doc["model"] = p.model;
  doc["profLen"] = (int)prof.length();
  String out;
  serializeJson(doc, out);
  sendJson(200, out);
}

static void handleAssistantGet() {
  String gk = nvsGet("assist", "gkey");
  String profs = nvsGet("assist", "prof", "[]");
  String active = nvsGet("assist", "active", "gemini");
  String out = "{";
  out += "\"geminiConfigured\":" + String(gk.length() ? "true" : "false");
  out += ",\"geminiKey\":\"";
  out += (gk.length() ? "configured" : "");
  out += "\"";
  out += ",\"geminiActive\":" + String((gemini_ && gemini_->active()) ? "true" : "false");
  out += ",\"geminiConnected\":" + String((gemini_ && gemini_->connected()) ? "true" : "false");
  out += ",\"activeId\":\"" + active + "\"";
  out += ",\"profiles\":" + profs;
  out += "}";
  sendJson(200, out);
}

static void handleAssistantSave() {
  JsonDocument doc;
  if (deserializeJson(doc, server->arg("plain"))) {
    sendJson(400, "{\"ok\":false,\"error\":\"bad json\"}");
    return;
  }
  if (doc["geminiKey"].is<const char *>()) {
    String k = doc["geminiKey"].as<const char *>();
    if (k == "clear") {
      nvsSet("assist", "gkey", "");
      if (gemini_) gemini_->setApiKey("");
    } else if (k.length() && k != "configured") {
      nvsSet("assist", "gkey", k);
      if (gemini_) gemini_->setApiKey(k.c_str());
    }
  }
  if (doc["profiles"].is<JsonArray>()) {
    String pj;
    serializeJson(doc["profiles"], pj);
    nvsSet("assist", "prof", pj);
  }
  if (doc["activeId"].is<const char *>()) nvsSet("assist", "active", doc["activeId"].as<const char *>());
  sendJson(200, "{\"ok\":true}");
}

static void handleAssistantVerify() {
  JsonDocument doc;
  if (deserializeJson(doc, server->arg("plain"))) {
    sendJson(400, "{\"ok\":false}");
    return;
  }
  String url = doc["url"] | "";
  String key = doc["key"] | "";
  // The OpenAI-compatible catalogue is /v1/models; a URL that already ends with /v1
  // (LM Studio and friends) gets /models.
  String path = doc["path"] | ((url.indexOf("/v1") >= 0) ? "/models" : "/v1/models");
  if (!key.length() && url.indexOf("googleapis") >= 0) key = GEMINI_API_KEY;
  String body;
  int code = 0;
  bool ok = url.length() ? httpGetJson(url, path, key, body, code, url.indexOf("googleapis") >= 0) : false;
  sendJson(200, "{\"ok\":" + String(ok ? "true" : "false") + ",\"code\":" + String(code) + "}");
}

static void handleAssistantModels() {
  JsonDocument doc;
  if (deserializeJson(doc, server->arg("plain"))) {
    sendJson(400, "[]");
    return;
  }
  String url = doc["url"] | "";
  String key = doc["key"] | "";
  if (!key.length() && url.indexOf("googleapis") >= 0) key = GEMINI_API_KEY;
  String body;
  int code = 0;
  // Google wants the key in the query string (an Authorization header gives 401),
  // an OpenAI-compatible server wants it as a Bearer token.
  bool google = url.indexOf("googleapis") >= 0;
  const char *mpath = (url.indexOf("/v1") >= 0) ? "/models" : "/v1/models";
  if (!url.length() || !httpGetJson(url, mpath, key, body, code, google)) {
    Serial.printf("assistant models: request failed (code %d)\n", code);
    sendJson(200, "[]");
    return;
  }
  Serial.printf("assistant models: code %d, body %u bytes\n", code, (unsigned)body.length());
  JsonDocument d;
  if (deserializeJson(d, body)) {
    Serial.printf("assistant models: json parse failed: %.60s\n", body.c_str());
    sendJson(200, "[]");
    return;
  }
  String out = "[";
  bool first = true;
  // OpenAI-compatible servers return {"data":[{"id":...}]}, Google returns
  // {"models":[{"name":"models/gemini-...","supportedGenerationMethods":[...]}]}.
  JsonArray arr = d["data"].is<JsonArray>() ? d["data"].as<JsonArray>() : JsonArray();
  JsonArray garr = d["models"].is<JsonArray>() ? d["models"].as<JsonArray>() : JsonArray();
  auto addName = [&](const String &n) {
    if (!n.length()) return;
    if (!first) out += ",";
    out += "\"" + n + "\"";
    first = false;
  };
  for (JsonObject m : arr) addName(String(m["id"] | ""));
  for (JsonObject m : garr) {
    String n = String(m["name"] | "");
    // Google prefixes every id with "models/"; the UI shows bare names.
    if (n.startsWith("models/")) n = n.substring(7);
    addName(n);
  }
  out += "]";
  sendJson(200, out);
}

static void handleAssistantStart() {
  if (gemini_) gemini_->start();
  Metrics::log("assistant", "gemini start");
  sendJson(200, "{\"ok\":true}");
}
static void handleAssistantStop() {
  if (gemini_) gemini_->stop();
  Metrics::log("assistant", "gemini stop");
  sendJson(200, "{\"ok\":true}");
}

// NOTE: the blocking HTTPS POST (Gemini/OpenAI chat) is disabled: it stalls the
// loop on the ESP32. The Assistant config/verify/models/start/stop remain.
// The Chat tab is a placeholder for a future non-blocking streaming client.

// One-time migration: uploaded clips LittleFS -> SD /voki/audio, and the SD
// music library /musics -> /voki/music.
static void migrateToSd() {
  if (!SD_MMC.cardSize()) return;
  SD_MMC.mkdir("/voki");
  SD_MMC.mkdir(AUD_DIR);
  SD_MMC.mkdir(MUS_DIR);

  // Collect the names first: removing or renaming while the directory is open
  // leaves a file handle behind, and the FAT runs out of descriptors after a few
  // boots ("vfs_fat: open: no free file descriptors").
  String names[32];
  int n = 0;
  File dir = LittleFS.open("/audio");
  if (dir) {
    for (File f = dir.openNextFile(); f; f = dir.openNextFile()) {
      String nm = f.name();
      int s = nm.lastIndexOf('/');
      if (s >= 0) nm = nm.substring(s + 1);
      if (!nm.length() || nm == "_upload.tmp") continue;
      if (n < 32) names[n++] = nm;
    }
    dir.close();
  }
  for (int i = 0; i < n; i++) {
    String dst = String(AUD_DIR) + "/" + names[i];
    if (!SD_MMC.exists(dst)) {
      File src = LittleFS.open(String("/audio/") + names[i], "r");
      File out = SD_MMC.open(dst, "w");
      if (src && out) {
        uint8_t b[512];
        size_t r;
        while ((r = src.read(b, sizeof(b))) > 0) out.write(b, r);
      }
      if (src) src.close();
      if (out) out.close();
    }
    LittleFS.remove(String("/audio/") + names[i]);
  }

  String old[32];
  int m = 0;
  File md = SD_MMC.open("/musics");
  if (md) {
    for (File f = md.openNextFile(); f; f = md.openNextFile()) {
      if (f.isDirectory()) continue;
      String nm = f.name();
      int s = nm.lastIndexOf('/');
      if (s >= 0) nm = nm.substring(s + 1);
      if (m < 32) old[m++] = nm;
    }
    md.close();
  }
  for (int i = 0; i < m; i++) {
    String dst = String(MUS_DIR) + "/" + old[i];
    if (!SD_MMC.exists(dst)) SD_MMC.rename(String("/musics/") + old[i], dst);
  }

  Serial.printf("migrate: audio/music moved to %s / %s\n", AUD_DIR, MUS_DIR);
}

void WebService::begin(Sensors *sensors, SettingsApplyFn apply, GeminiLive *gemini, Codec *codec,
                       Player *player, LevelsApplyFn levels, ScreenPowerFn screen, Listener *listener,
                       AppJsonFn appJson) {
  sensors_ = sensors;
  apply_ = apply;
  levelsApply_ = levels;
  screenApply_ = screen;
  appJson_ = appJson;
  gemini_ = gemini;
  codec_ = codec;
  player_ = player;
  listener_ = listener;
  // The library serves one request at a time (a browser opens several sockets: the
  // others wait in the backlog, they are not refused). 'Connection: close' keeps the
  // sockets from staying idle between one request and the next.
  server = new WebServer(80);
  Spectrum::begin();  // the player's spectrogram has to be zero before the first song

  // The TTS and the chat tasks are NOT created here: they would hold 44 KB of
  // internal stack forever, and the TLS of Gemini Live cannot find 30 KB contiguous
  // because of them. They are created on the first request (voiceTaskStart /
  // chatTaskStart) and keep running while the assistant is used: the cost is paid
  // only by who uses the voice.

  if (!SD_MMC.exists(AUD_DIR)) SD_MMC.mkdir(AUD_DIR);
  migrateToSd();

  server->on("/", handleRoot);
  server->on("/control", handleControlPage);
  server->on("/faces", handleFacesPage);
  server->on("/app/chart.umd.min.js", handleChartJs);
  server->on("/api/info", handleApiInfo);
  server->on("/api/perf", handleApiPerf);
  server->on("/api/stats", handleApiStats);
  server->on("/api/power", handleApiPower);
  server->on("/api/pmu", handleApiPmu);
  server->on("/api/config", HTTP_GET, handleApiConfigGet);
  server->on("/api/config", HTTP_POST, handleApiConfigPost);
  server->on("/api/net", handleApiNet);
  server->on("/api/news", handleApiNews);
  server->on("/api/news/sources", HTTP_GET, handleApiNewsSourcesGet);
  server->on("/api/news/sources", HTTP_POST, handleApiNewsSourcesPost);
  server->on("/api/streams", HTTP_GET, handleApiStreamsGet);
  server->on("/api/streams/save", HTTP_POST, handleApiStreamsSave);
  server->on("/api/streams/delete", HTTP_POST, handleApiStreamsDelete);
  server->on("/api/stream/play", handleApiStreamPlay);
  server->on("/api/net/retry", HTTP_POST, handleApiNetRetry);
  server->on("/api/net/retry", HTTP_GET, handleApiNetRetry);
  server->on("/api/net/forget", HTTP_POST, handleApiNetForget);
  server->on("/api/net/forget", HTTP_GET, handleApiNetForget);
  // Wi-Fi: the scan and the saved list (the connectivity page).
  server->on("/api/wifi/scan", handleApiWifiScan);
  server->on("/api/wifi/connect", HTTP_POST, handleApiWifiConnect);
  server->on("/api/wifi/save", HTTP_POST, handleApiWifiSave);
  server->on("/api/wifi/saved", handleApiWifiSaved);
  server->on("/api/wifi/forget", HTTP_POST, handleApiWifiForget);
  // BLE: the stack on/off (the page's switch). POST only: a GET must never change
  // anything, otherwise a stray request (a probe, a prefetch, a reload) silently flips
  // the flag and the device reboots into BLE mode with the web server off.
  server->on("/api/ble/toggle", HTTP_POST, handleApiBleToggle);
  server->on("/api/stream", handleApiStream);
  server->on("/api/stream/open", HTTP_POST, handleApiStreamOpen);
  server->on("/api/stream/open", HTTP_GET, handleApiStreamOpen);
  server->on("/api/stream/close", HTTP_POST, handleApiStreamClose);
  server->on("/api/stream/close", HTTP_GET, handleApiStreamClose);
  server->on("/api/stream/audio", HTTP_POST, handleApiStreamAudio);
  server->on("/api/stream/audio", HTTP_GET, handleApiStreamAudio);
  server->on("/api/apps", handleApiApps);
  server->on("/api/app", handleApiApps);
  // The per-app routes: /api/app/<id>. The method is explicit: on(uri, fn) is
  // HTTP_ANY, so a bare registration would swallow the POST and the command would
  // never reach handleApiAppCommand. A glob (not a plain string) because WebServer
  // matches URIs exactly: "/api/app/" alone would only match the literal path.
  server->on(UriGlob("/api/app/*"), HTTP_GET, handleApiAppState);
  server->on(UriGlob("/api/app/*"), HTTP_POST, handleApiAppCommand);
  // The glass, remotely: a screenshot and the input injection (the debug/verification
  // door of the API: the page can see what the device shows and click on it).
  server->on("/api/screen.bmp", handleApiScreenBmp);
  server->on("/api/screen.vlq", handleApiScreenVlq);  // small frame for /control
  server->on("/api/input/tap", HTTP_POST, handleApiInputTap);
  server->on("/api/input/tap", HTTP_GET, handleApiInputTap);
  server->on("/api/input/button", HTTP_POST, handleApiInputButton);
  server->on("/api/input/button", HTTP_GET, handleApiInputButton);
  server->on("/api/ble", handleApiBle);
  server->on("/api/ble/scan", HTTP_POST, handleApiBleScan);
  server->on("/api/ble/scan", HTTP_GET, handleApiBleScan);
  server->on("/api/ble/inspect", HTTP_POST, handleApiBleInspect);
  server->on("/api/ble/inspect", HTTP_GET, handleApiBleInspect);
  server->on("/api/chat", HTTP_POST, handleApiChatSend);
  server->on("/api/chat", HTTP_GET, handleApiChatSend);
  server->on("/api/chat/status", handleApiChatStatus);
  server->on("/api/chat/profile", handleApiChatProfile);
  server->on("/api/voice/tts", HTTP_POST, handleApiVoiceTts);
  server->on("/api/voice/tts", HTTP_GET, handleApiVoiceTts);
  server->on("/api/voice/stt", HTTP_POST, handleApiVoiceStt);
  server->on("/api/voice/stt", HTTP_GET, handleApiVoiceStt);
  server->on("/api/voice/status", handleApiVoiceStatus);
  server->on("/api/face/state", handleApiFaceState);
  server->on("/api/face/acts", handleApiFaceActs);
  server->on("/api/face/exprs", handleApiFaceExprs);
  server->on("/api/face/live", handleApiFaceLive);
  server->on("/api/face/graph", handleApiFaceGraph);
  server->on("/api/face/expr", HTTP_POST, handleApiFaceExpr);
  server->on("/api/face/expr", HTTP_GET, handleApiFaceExpr);
  server->on("/api/face/act", HTTP_POST, handleApiFaceAct);
  server->on("/api/face/act", HTTP_GET, handleApiFaceAct);
  server->on("/api/stats/export", handleApiStatsExport);
  server->on("/api/fs/list", handleFsList);
  server->on("/api/fs/upload", HTTP_POST, handleFsUploadDone, handleFsUploadChunk);
  server->on("/api/fs/download", handleFsDownload);
  server->on("/api/fs/delete", HTTP_POST, handleFsDelete);
  server->on("/api/fs/mkdir", HTTP_POST, handleFsMkdir);
  server->on("/api/fs/rename", HTTP_POST, handleFsRename);
  server->on("/api/assistant", HTTP_GET, handleAssistantGet);
  server->on("/api/assistant", HTTP_POST, handleAssistantSave);
  server->on("/api/assistant/verify", HTTP_POST, handleAssistantVerify);
  server->on("/api/assistant/models", HTTP_POST, handleAssistantModels);
  server->on("/api/assistant/voicebox", HTTP_POST, handleAssistantVoicebox);
  server->on("/api/assistant/start", HTTP_POST, handleAssistantStart);
  server->on("/api/assistant/stop", HTTP_POST, handleAssistantStop);
  server->on("/api/settings", HTTP_GET, handleApiSettingsGet);
  server->on("/api/settings", HTTP_POST, handleApiSettingsPost);
  server->on("/api/levels", HTTP_POST, handleApiLevels);
  server->on("/api/audio/list", handleApiAudioList);
  server->on("/api/audio/play", HTTP_POST, handleApiAudioPlay);
  server->on("/api/audio/delete", HTTP_POST, handleApiAudioDelete);
  server->on("/api/audio/cover", handleApiAudioCover);
  server->on("/api/audio/status", handleAudioStatus);
  server->on("/api/music/list", handleMusicList);
  server->on("/api/music/play", HTTP_POST, handleMusicPlay);
  server->on("/api/music/stop", HTTP_POST, handleMusicStop);
  server->on("/api/music/volume", HTTP_POST, handleMusicVolume);
  server->on("/api/music/status", handleMusicStatus);
  server->on("/api/photos", handleApiPhotos);
  server->on("/api/photos/list", handleApiPhotos);
  server->on("/api/photos/show", HTTP_POST, handleApiPhotoShow);
  server->on("/api/photos/show", HTTP_GET, handleApiPhotoShow);
  server->on("/api/screen", HTTP_POST, handleApiScreen);
  server->on("/api/reboot", HTTP_POST, handleApiReboot);
  server->on("/api/diag", handleAudioDiag);
  server->on("/api/audio", HTTP_POST, handleAudioUploadDone, handleAudioUpload);
  server->onNotFound(handleRoot);
  server->begin();

  Serial.printf("web: ready at http://%s/\n", WiFi.localIP().toString().c_str());
}

void WebService::poll(Sensors *sensors, uint32_t nowMs) {
  (void)sensors;
  // The assistant tasks are released here, not by the tasks themselves: the loop is
  // the only owner of the handles, so a request arriving exactly while a task is
  // going away cannot find a stale handle and lose the work.
  reapIdleTasks(nowMs);
  if (server) server->handleClient();
}

void WebService::pollPlayback(Player &player) {
  if (!playing_) return;
  if (!playFile_) {
    playing_ = false;
    return;
  }
  // Queue at most ~1.5 s ahead so we never drop samples and never block the
  // main loop. The Player task drains the ring and enables the PA.
  if (player.queuedSeconds() > 1.5f) return;
  int16_t buf[512];
  size_t got = playFile_.read((uint8_t *)buf, sizeof(buf));
  size_t samples = got / sizeof(int16_t);
  if (samples == 0) {
    playing_ = false;
    playFile_.close();
    playingName_[0] = 0;
    if (codec_) codec_->setVolume(readSettings().volume);  // back to the face
    Serial.println("playback: done");
    return;
  }
  player.push16k(buf, samples);
}

// ---- the on-glass player: same library, same decoder, same speaker ------------
int WebService::musicCount() {
  if (millis() - gMusStamp > 10000) musScan();
  return gMusCount;
}
const char *WebService::musicNameAt(int i) {
  if (millis() - gMusStamp > 10000) musScan();
  return (i >= 0 && i < gMusCount) ? gMusNames[i].c_str() : "";
}
const char *WebService::musicCurrentName() { return gMusicName; }
const char *WebService::musicPathAt(int i) {
  if (millis() - gMusStamp > 10000) musScan();
  return (i >= 0 && i < gMusCount) ? gMusPaths[i].c_str() : "";
}
bool WebService::musicPlayIndex(int i, int vol) {
  if (millis() - gMusStamp > 10000) musScan();
  if (i < 0 || i >= gMusCount) return false;
  return musicPlay(gMusPaths[i], vol);
}
const char *WebService::musicTitle() { return gMusicTitle; }

// The push-to-talk: the record runs while the button is held (the loop owns it),
// on release the task sends what was held to the unified voice chat and speaks
// the answer.
void WebService::voiceRecordStart() {
  if (!gRec) gRec = (uint8_t *)ps_malloc(44 + REC_SAMPLES * 2);
  if (!gRec || !listener_ || gRecOn) return;
  gRecN = 0;
  gRecOn = true;
  gRecT0 = millis();
  listener_->setSink(recSink, nullptr);
  listener_->setSinkEnabled(true);
  Serial.println("voice: recording");
}

void WebService::voiceRecordStop() {
  if (!gRecOn) return;
  gRecOn = false;
  // NOTE: gVoiceAbort is NOT reset here. It is a "the answer on the glass was cancelled"
  // flag: the press that cancels the answer also starts a new recording (the touch is on
  // the glass button), and resetting it here let the OLD answer go on playing to the end.
  // It is reset when the new chain starts (see the voice task).
  if (listener_) {
    listener_->setSinkEnabled(false);
    listener_->setSink(nullptr, nullptr);
  }
  Serial.printf("voice: recorded %u samples\n", (unsigned)gRecN);
  if (gRecN < 4000) {
    // Shorter than 0.25 s: nothing to send. The error is shown in the balloon.
    snprintf(gVoice.err, sizeof(gVoice.err), "registrazione troppo corta");
    return;
  }
  writeWavHeader((uint32_t)gRecN);
  gVoice.seq++;
  gVoice.ok = false;
  gVoice.err[0] = 0;
  gVoice.heard[0] = 0;
  gVoice.stt = false;
  gVoice.chain = true;
  gVoice.busy = true;
  voiceTaskStart();  // lazy: the stack is taken now that the assistant is really used
}

void WebService::voiceTtsStart(const String &text) {
  if (gVoice.busy || !text.length()) return;
  String t = text;
  if (t.length() > (int)sizeof(gVoice.text) - 1) t = t.substring(0, sizeof(gVoice.text) - 1);
  strncpy(gVoice.text, t.c_str(), sizeof(gVoice.text) - 1);
  gVoice.text[sizeof(gVoice.text) - 1] = 0;
  gVoice.seq++;
  gVoice.ok = false;
  gVoice.err[0] = 0;
  gVoice.busy = true;
  voiceTaskStart();  // lazy: the stack is taken now that the assistant is really used
}
void WebService::chatAsk(const String &text) {
  if (gChat.busy || !text.length()) return;
  String t = text;
  if (t.length() > (int)sizeof(gChat.ask) - 1) t = t.substring(0, sizeof(gChat.ask) - 1);
  strncpy(gChat.ask, t.c_str(), sizeof(gChat.ask) - 1);
  gChat.ask[sizeof(gChat.ask) - 1] = 0;
  gChat.seq++;
  gChat.text[0] = 0;
  gChat.err[0] = 0;
  gChat.ok = false;
  gChat.busy = true;
  chatTaskStart();  // lazy: the stack is taken now that the assistant is really used
}
bool WebService::assistantIsGemini() { return activeChatProfile().google; }
bool WebService::voiceBusy() { return gVoice.busy; }
bool WebService::voiceRecording() { return gRecOn; }
bool WebService::voiceOk() { return gVoice.ok; }
const char *WebService::voiceHeard() { return gVoice.heard; }
const char *WebService::voiceError() { return gVoice.err; }
// 1 = the audio of the answer has just started: the balloon can follow the voice.
bool WebService::voicePlaying() { return gVoice.playing; }
// The answer is over: the flag is cleared, so the robot hears the room again.
void WebService::voiceAnswerDone() { gVoice.playing = false; }
// How long the answer lasts (ms), from the WAV header: 0 when there is no audio.
uint32_t WebService::voiceAudioMs() { return gVoice.audioMs; }
// When the voice of the answer started: the balloon uses it to write the letters
// where the voice already is (0 when there is no audio).
uint32_t WebService::voiceAudioStartMs() { return gVoice.audioStartMs; }
// Where the speech begins and ends inside the answer (ms): the engines add silence at
// the start and at the end, and the balloon follows the voice, not the file.
uint32_t WebService::voiceSpeechStartMs() { return gVoice.speechStartMs; }
uint32_t WebService::voiceSpeechEndMs() { return gVoice.speechEndMs; }
// The audio of the answer has really started (the first sample is out of the speaker).
uint32_t WebService::voicePlayedMs() { return player_ ? player_->firstSoundMs() : 0; }
// The answer is interrupted: the task that reads it stops, the audio that is queued
// is dropped and no more audio arrives.
void WebService::voiceAbort() {
  gVoiceAbort = true;
  gVoice.playing = false;
}
bool WebService::chatBusy() { return gChat.busy; }
bool WebService::chatOk() { return gChat.ok; }
const char *WebService::chatReply() { return gChat.text; }
void WebService::setMusicVolume(uint8_t v) {
  if (v > 100) v = 100;
  Settings &s = readSettings();
  s.mp3Volume = v;
  Config::saveSystem(s);
  if (gMusicPlaying && codec_) codec_->setVolume(v);
  Serial.printf("music: volume %u\n", (unsigned)v);
}
uint8_t WebService::musicVolume() { return readSettings().mp3Volume; }
// Screen on/off: the web button uses the same switch as the buttons (the loop owns
// the actual backlight).
void WebService::setScreen(bool on) {
  gScreenOn = on;
  if (screenApply_) screenApply_(on);
}
bool WebService::screenOn() { return gScreenOn; }
void WebService::setAppJson(AppJsonFn fn) { appJson_ = fn; }
void WebService::setAppControl(AppOpenFn open, AppCloseFn close) {
  appOpen_ = open;
  appClose_ = close;
  gOpenAppById = open;
}

// ---- the glass, remotely: the input injection -----------------------------------------
// The web does not touch the hardware: it writes into the shell's input latches (the
// same ones the loop reads for the glass), so an injected tap or button is
// indistinguishable from a real one for the app under test.
void WebService::injectTap(int px, int py) {
  if (!sensors_) return;
  sensors_->injectTap(px, py, millis());
  Serial.printf("input: tap %d,%d\n", px, py);
}

void WebService::injectSideButton(bool boot, bool longPress) {
  if (!sensors_) return;
  sensors_->injectSide(boot, longPress);
  Serial.printf("input: %s %s\n", boot ? "boot" : "pwr", longPress ? "long" : "short");
}

// A photo requested from the web waits a few seconds: the loop picks it up on the
// next frame, and a request that arrives while the device is busy is not lost.
static char gShowPhoto[96] = {0};
static uint32_t gShowPhotoMs = 0;
void WebService::showPhoto(const String &path) {
  strncpy(gShowPhoto, path.c_str(), sizeof(gShowPhoto) - 1);
  gShowPhoto[sizeof(gShowPhoto) - 1] = 0;
  gShowPhotoMs = millis();
  Serial.printf("photos: show %s\n", gShowPhoto);
}
bool WebService::pendingPhoto(char *out, int n) {
  if (!gShowPhoto[0] || !n) return false;
  if (gShowPhotoMs != 0 && (uint32_t)(millis() - gShowPhotoMs) > 5000) {
    gShowPhoto[0] = 0;
    return false;
  }
  snprintf(out, n, "%s", gShowPhoto);
  gShowPhoto[0] = 0;
  return true;
}
bool WebService::musicIsPlaying() { return gMusicPlaying; }
bool WebService::isMusic() { return gMusicPlaying; }
bool WebService::musicIsPaused() { return gMusicPaused; }
void WebService::musicPause(bool on) {
  if (on) {
    if (!gMusicPaused) {
      gMusicPaused = true;
      if (player_) player_->clear();  // silence now: the task stops decoding
    }
  } else {
    gMusicPaused = false;
  }
}
void WebService::musicStop() { stopMusicTask(); }
void WebService::musicProgress(uint32_t &posSec, uint32_t &durSec) {
  posSec = gMusicPosSec;
  durSec = gMusicDurSec;
}
bool WebService::musicEnded() {
  if (!gMusicEnded) return false;
  gMusicEnded = false;
  return true;
}

bool WebService::isPlaying() { return playing_ || gMusicPlaying; }
const char *WebService::nowPlaying() { return playing_ ? playingName_ : gMusicName; }
const char *WebService::coverPath() { return gMusicCover.c_str(); }
void WebService::stopAll() {
  ::stopPlayback();
  stopMusicTask();
}

// ---- HTML ----------------------------------------------------------------------------
const char kHtmlPage[] = R"rawliteral(
<!DOCTYPE html>
<html lang="en">
<head>
<meta charset="utf-8">
<meta name="viewport" content="width=device-width,initial-scale=1">
<title>Voki</title>
<style>
:root{color-scheme:dark}
*{box-sizing:border-box}
body{font-family:system-ui,-apple-system,Segoe UI,Roboto,sans-serif;background:#0f1115;color:#e8edf5;margin:0;padding:16px;line-height:1.5}
h1{font-size:22px;margin:0 0 8px}
h2{font-size:16px;margin:18px 0 8px;color:#9fd0ff}
nav{display:flex;gap:8px;margin:8px 0 16px;padding:8px 0;overflow-x:auto}
header{position:sticky;top:0;z-index:20;background:rgba(15,17,21,0.97);backdrop-filter:blur(6px);padding:8px 0 10px;display:flex;flex-wrap:wrap;align-items:center;gap:6px 14px}
header h1{margin:0;font-size:20px}.hrow{display:flex;align-items:center;gap:8px;flex:0 0 100%;flex-wrap:wrap}.ctl{display:flex;align-items:center;gap:6px;flex:1 1 30%;min-width:150px}.ctl span{font-size:12px;color:#9fb0c8;white-space:nowrap}.ctl input[type=range]{flex:1 1 auto;min-width:56px;width:auto}.ctl b{font-size:12px;color:#9fd0ff;min-width:36px;text-align:right;font-weight:600}#mp3BarNow{overflow:hidden;text-overflow:ellipsis;white-space:nowrap;max-width:46%}
.pill{font-size:12px;color:#9df0c0;background:#173a2a;border:1px solid #2e6b4f;padding:4px 10px;border-radius:999px;white-space:nowrap}
nav button{flex:0 0 auto}
button{cursor:pointer;border:none;border-radius:9px;padding:9px 14px;font-size:14px;background:#2a3242;color:#e8edf5}
button.active{background:#3a7bd5;color:#fff}
button:active{transform:translateY(1px)}
.card{background:#171b23;border:1px solid #232a36;border-radius:14px;padding:14px;max-width:520px}
.card.wide{max-width:980px}
.card.wide form{max-width:520px}
label{display:block;margin:12px 0 4px;font-size:13px;color:#9fb0c8}
input[type=range]{width:100%}
select,input[type=text]{width:100%;padding:8px;border-radius:8px;background:#0f131a;color:#e8edf5;border:1px solid #2a3242}
.row{display:flex;align-items:center;justify-content:space-between;gap:12px;padding:8px 0;border-bottom:1px solid #1e2530}
.row:last-child{border-bottom:none}
.switch{position:relative;width:46px;height:26px;flex:0 0 auto}
.switch input{opacity:0;width:0;height:0}
.slider{position:absolute;inset:0;background:#333b4a;border-radius:26px;transition:.15s}
.slider:before{content:"";position:absolute;width:20px;height:20px;left:3px;top:3px;background:#fff;border-radius:50%;transition:.15s}
input:checked+.slider{background:#3a7bd5}
input:checked+.slider:before{transform:translateX(20px)}
#saved{position:fixed;left:50%;transform:translateX(-50%);bottom:18px;background:#173a2a;border:1px solid #2e6b4f;color:#9df0c0;padding:8px 16px;border-radius:10px;opacity:0;transition:.2s;pointer-events:none}
#saved.show{opacity:1}
.item{display:flex;align-items:center;justify-content:space-between;gap:8px;padding:8px 0;border-bottom:1px solid #1e2530}
.item:last-child{border-bottom:none}
.item .nm{overflow:hidden;text-overflow:ellipsis;white-space:nowrap}
.item .btns{display:flex;gap:6px;flex:0 0 auto}
.item .btns button{padding:6px 10px;font-size:12px;background:#2a3242}
.item .btns button.play{background:#245a3a}
.item .btns button.del{background:#5a2430}
/* The MP3 library: as many columns as the screen fits, one line per song. */
#mp3List{display:grid;grid-template-columns:repeat(auto-fill,minmax(260px,1fr));gap:6px;margin-top:10px}
#mp3List .item{padding:5px 8px;border-bottom:1px solid #1e2530;background:#131720;border-radius:8px;gap:6px}
#mp3List .item .nm{font-size:13px}
#mp3List .item .btns button{padding:4px 9px;font-size:12px}
/* The quick control panel at the top: levels and power, always at hand. */
.live{margin-top:6px;background:#131720;border:1px solid #232a36;border-radius:12px;padding:8px 10px;display:flex;flex-direction:column;gap:6px}
.liveTitle{font-size:11px;color:#8fa0b8;text-transform:uppercase;letter-spacing:.05em}
.liveGrid{display:flex;gap:12px;flex-wrap:wrap}
.liveRow{display:flex;gap:8px;align-items:center;flex-wrap:wrap}
.live .ctl{flex:1 1 170px;min-width:140px}
.liveRow button{padding:6px 11px;font-size:13px}
/* The clips list: compact, as many columns as the screen fits. */
#list{display:grid;grid-template-columns:repeat(auto-fill,minmax(240px,1fr));gap:6px;margin-top:10px}
#list .item{padding:5px 8px;border-bottom:1px solid #1e2530;background:#131720;border-radius:8px;gap:6px}
#list .item .nm{font-size:13px}
#list .item .btns button{padding:4px 9px;font-size:12px}
/* Stats: a dashboard of KPI cards and panels, not a stack of boxes. */
.dash{display:grid;grid-template-columns:repeat(auto-fit,minmax(300px,1fr));gap:12px;align-items:start}
.dash .wide{grid-column:1/-1}
.kpis{display:grid;grid-template-columns:repeat(auto-fit,minmax(130px,1fr));gap:8px;grid-column:1/-1}
.kpi{background:#171b23;border:1px solid #232a36;border-radius:12px;padding:10px 12px;display:flex;flex-direction:column;gap:2px}
.kpi b{font-size:20px;color:#9fd0ff;white-space:nowrap;overflow:hidden;text-overflow:ellipsis}
.kpi span{font-size:11px;color:#8fa0b8;text-transform:uppercase;letter-spacing:.04em}
.panel{background:#171b23;border:1px solid #232a36;border-radius:14px;padding:12px;min-width:0}
.panel h2{margin:0 0 8px;font-size:14px;color:#9fd0ff}
#recent{max-height:300px;overflow:auto}
#recent .item{padding:5px 0}
/* The chat: a real transcript, the answer of the assistant in a bubble. */
.chatlog{height:330px;overflow:auto;display:flex;flex-direction:column;gap:8px;margin:10px 0;background:#0f131a;border:1px solid #232a36;border-radius:10px;padding:10px}
.chatlog .msg{padding:8px 10px;border-radius:10px;max-width:88%;font-size:14px;white-space:pre-wrap;overflow-wrap:anywhere;line-height:1.35}
.chatlog .me{align-self:flex-end;background:#1d3a5c}
.chatlog .bot{align-self:flex-start;background:#1b2334}
.chatlog .say{background:none;border:none;color:#9fd0ff;font-size:14px;cursor:pointer;padding:0 0 0 6px}
.chatbar{display:flex;gap:8px;align-items:flex-end}
.chatbar textarea{flex:1;min-width:0;background:#0f131a;color:#e8edf5;border:1px solid #232a36;border-radius:10px;padding:8px;font-size:14px;font-family:inherit;resize:vertical}
.muted{color:#8fa0b8;font-size:12px}
code{background:#0f131a;padding:2px 6px;border-radius:6px;font-size:12px;word-break:break-all}
.barRow{display:flex;align-items:center;gap:8px;margin:4px 0}
.barWrap{position:relative;flex:1;height:20px;background:#0f131a;border-radius:6px;overflow:hidden}
.bar{height:100%;background:linear-gradient(90deg,#245a3a,#3a7bd5)}
.barLbl{position:absolute;left:8px;top:2px;font-size:12px;color:#e8edf5}
.barVal{flex:0 0 42px;text-align:right;font-size:12px;color:#9fb0c8}
.chartBox{position:relative;height:220px;margin:8px 0}

</style>
</head>
<body>
<header>
  <div class="hrow"><h1>Voki</h1><span id="hdrStatus" class="pill">connecting...</span><button id="btnLink" onclick="setLinked(!gLinked)">Disconnetti</button></div>
  <div class="live">
    <div class="liveTitle">Controllo rapido</div>
    <div class="liveGrid">
      <div class="ctl"><span>Vol volto</span><input id="vol" type="range" min="0" max="100" step="5" value="60" oninput="levelsInput('volume',this.value)"><b id="volVal">60%</b></div>
      <div class="ctl"><span>Volume MP3</span><input id="mp3Vol" type="range" min="0" max="100" step="5" value="60" oninput="levelsInput('mp3Volume',this.value)"><b id="mp3VolVal">60%</b></div>
      <div class="ctl"><span>Luminosità</span><input id="b" type="range" min="20" max="100" step="5" value="100" oninput="levelsInput('brightness',this.value)"><b id="bVal">100%</b></div>
    </div>
    <div class="liveRow">
      <span id="mp3BarNow" class="muted">Nessun brano</span>
      <button onclick="mp3Stop()">Stop</button>
      <button id="btnScreen" onclick="screenToggle()">Schermo: on</button>
      <button class="del" onclick="rebootDevice()">Riavvia</button>
    </div>
  </div>
</header>
<nav>
  <button id="tab-info" class="active" onclick="showTab('info')">Info</button>
  <button id="tab-settings" onclick="showTab('settings')">Settings</button>
  <button id="tab-tools" onclick="showTab('tools')">Tools</button>
  <button id="tab-mp3" onclick="showTab('mp3')">MP3 Player</button>
  <button id="tab-stats" onclick="showTab('stats')">Stats</button>
  <button id="tab-files" onclick="showTab('files')">Files</button>
  <button id="tab-assistant" onclick="showTab('assistant')">Assistant</button>
  <button id="tab-api" onclick="showTab('api')">API</button>
  <button id="tab-chat" onclick="showTab('chat')">Chat</button>
  <button id="tab-conn" onclick="showTab('conn')">Connettività</button>
  <button id="tab-news" onclick="showTab('news')">News</button>
  <button id="tab-streams" onclick="showTab('streams')">Stream</button>
  <button id="tab-brain" onclick="showTab('brain')">Brain</button>
</nav>

<section id="settings" hidden>
  <div class="card">
    <label>Voice</label>
    <select id="voice"></select>
    <label>Conversation end after</label>
    <select id="talkEnd"></select>
    <div class="row"><span>Wake word (Hi ESP)</span><label class="switch"><input id="wake" type="checkbox"><span class="slider"></span></label></div>
    <div class="row"><span>Face sounds</span><label class="switch"><input id="sounds" type="checkbox"><span class="slider"></span></label></div>
    <div class="row"><span>Autonomous</span><label class="switch"><input id="auto" type="checkbox"><span class="slider"></span></label></div>
    <div class="row"><span>React to motion (IMU)</span><label class="switch"><input id="imu" type="checkbox"><span class="slider"></span></label></div>
    <div class="row"><span>React to sound</span><label class="switch"><input id="aud" type="checkbox"><span class="slider"></span></label></div>
    <div class="row"><span>Log CSV on SD (events)</span><label class="switch"><input id="csvLog" type="checkbox"><span class="slider"></span></label></div>

    <h2 style="margin-top:18px">Risparmio</h2>
    <label>Riposo (CPU 80 MHz, vetro piu scuro) dopo</label>
    <select id="idleDim">
      <option value="0">mai</option><option value="1">1 min</option><option value="2">2 min</option>
      <option value="3">5 min</option><option value="4">10 min</option><option value="5">15 min</option>
    </select>
    <label>Schermo spento dopo</label>
    <select id="idleOff">
      <option value="0">mai</option><option value="1">5 min</option><option value="2">10 min</option>
      <option value="3">30 min</option><option value="4">60 min</option>
    </select>
    <div class="row"><span>Modalita eco (15 fps invece di 30)</span><label class="switch"><input id="eco" type="checkbox"><span class="slider"></span></label></div>
    <div class="row"><span>Wi-Fi modem sleep (meno consumo, piu latenza)</span><label class="switch"><input id="wifiSleep" type="checkbox"><span class="slider"></span></label></div>

    <h2 style="margin-top:18px">Status bar</h2>
    <div class="row"><span>Pila (cella + percentuale)</span><label class="switch"><input id="statusBattery" type="checkbox"><span class="slider"></span></label></div>
    <div class="row"><span>Rete (icona Wi-Fi)</span><label class="switch"><input id="statusNet" type="checkbox"><span class="slider"></span></label></div>
    <div class="row"><span>Attivita (impulsi wifi/chip)</span><label class="switch"><input id="statusActivity" type="checkbox"><span class="slider"></span></label></div>
    <div class="row"><span>Risparmio (foglia in low power)</span><label class="switch"><input id="statusPower" type="checkbox"><span class="slider"></span></label></div>
    <div class="row"><span>Microfono sempre in home</span><label class="switch"><input id="micAlways" type="checkbox"><span class="slider"></span></label></div>

    <div style="margin-top:14px"><button onclick="save()">Save settings</button></div>
    <p class="muted">Le modifiche sono applicate subito e salvate nel formato binario interno del device.</p>
  </div>
</section>

<section id="streams" hidden>
  <div class="card wide">
    <div class="row" style="justify-content:space-between"><b>Stream salvati</b><span class="muted" id="streamCount"></span></div>
    <div id="streamList" style="margin-top:10px"></div>
    <h2 style="margin-top:18px" id="streamFormTitle">Nuovo stream</h2>
    <div class="row" style="gap:8px;flex-wrap:wrap">
      <input id="stName" type="text" placeholder="Nome" style="flex:1;min-width:120px">
      <input id="stUrl" type="text" placeholder="URL (http://host/stream.mjpg)" style="flex:2;min-width:230px">
      <input id="stUser" type="text" placeholder="utente (opz.)" style="flex:1;min-width:110px">
      <input id="stPass" type="password" placeholder="password (opz.)" style="flex:1;min-width:110px">
      <label class="muted"><input id="stKeepPass" type="checkbox"> Mantieni password</label>
    </div>
    <div class="row" style="margin-top:8px"><button onclick="streamSave()">Salva voce</button><button onclick="streamReset()">Nuova</button><span id="streamMsg" class="muted"></span></div>
    <p class="muted">Play avvia lo stream <b>sul vetro della device</b> (pagina Camera): aggiungi, modifica, cancella qui; sul device trovi solo l'elenco da far partire.</p>
  </div>
</section>

<section id="tools" hidden>
  <div class="card wide">
    <h2>Audio clips</h2>
    <form id="up" onsubmit="return upload(event)">
      <label>File (WAV 16-bit PCM, or MP3, or raw s16le 16 kHz mono)</label>
      <input id="file" name="file" type="file" accept="audio/*,.wav,.mp3,.pcm">
      <label>Name</label>
      <input id="name" type="text" placeholder="clip" maxlength="24">
      <label>Playback volume <span id="playVolVal">60%</span></label>
      <input id="playVol" type="range" min="0" max="100" step="5" value="60" style="width:100%" oninput="document.getElementById('playVolVal').textContent=this.value+'%'">
      <div style="margin-top:12px"><button type="submit">Upload &amp; play</button></div>
      <div id="upProg" style="display:none;margin-top:10px"><div class="barWrap" style="height:16px"><div id="upBar" class="bar" style="width:0%"></div></div><span id="upPct" class="muted">0%</span></div>
    </form>
    <div id="list"></div>
    <p class="muted">From the network (multipart, works with curl):</p>
    <p><code>curl -F "file=@clip.wav" "http://DEVICE/api/audio?name=clip"</code></p>
    <p><code>curl -X POST -d '{"name":"clip","volume":60}' "http://DEVICE/api/audio/play"</code></p>
  </div>
</section>

<section id="info">
  <div class="card">
    <h2>Device info</h2>
    <div id="infoBody"></div>
  </div>
</section>

<section id="stats" hidden>
  <div class="dash">
    <div class="kpis">
      <div class="kpi"><b id="kEvents">-</b><span>eventi nell'intervallo</span></div>
      <div class="kpi"><b id="kPerHour">-</b><span>eventi / ora</span></div>
      <div class="kpi"><b id="kBusy">-</b><span>fascia piu attiva</span></div>
      <div class="kpi"><b id="kTop2">-</b><span>dettaglio top</span></div>
      <div class="kpi"><b id="kUp">-</b><span>uptime</span></div>
      <div class="kpi"><b id="kHeap">-</b><span>heap libero / min</span></div>
      <div class="kpi"><b id="kRssi">-</b><span>wi-fi</span></div>
      <div class="kpi"><b id="kPwr">-</b><span>pila</span></div>
      <div class="kpi"><b id="kSd">-</b><span>storage</span></div>
    </div>
    <div class="panel wide">
      <div class="row" style="justify-content:space-between;align-items:center">
        <h2 style="margin:0">Volume nel tempo</h2>
        <span class="row" style="gap:8px;align-items:center">
          <span class="muted" id="rangeLbl"></span>
          <select id="stRange" onchange="loadStats(+this.value)">
            <option value="1">1 ora</option>
            <option value="6">6 ore</option>
            <option value="24" selected>24 ore</option>
            <option value="72">3 giorni</option>
            <option value="168">7 giorni</option>
            <option value="720">30 giorni</option>
          </select>
        </span>
      </div>
      <div class="chartBox"><canvas id="chTime"></canvas></div>
    </div>
    <div class="panel"><h2>Tipi di evento</h2><div class="chartBox"><canvas id="chTypes"></canvas></div></div>
    <div class="panel"><h2>Dettagli piu frequenti</h2><div class="chartBox"><canvas id="chTop"></canvas></div></div>
    <div class="panel wide">
      <h2>Ripartizione per tipo</h2>
      <table id="stTable" style="width:100%;border-collapse:collapse;font-size:13px"></table>
    </div>
    <div class="panel wide">
      <h2>Potenza (sessione)</h2>
      <div class="chartBox" style="height:220px"><canvas id="chPwr"></canvas></div>
    </div>
    <div class="panel wide">
      <h2>Ultimi eventi</h2>
      <div id="recent"></div>
      <div style="margin-top:12px"><a href="/api/stats/export"><button type="button">Scarica storico CSV</button></a></div>
    </div>
  </div>
</section>

<div id="saved">Saved</div>

<section id="files" hidden>
  <div class="card">
    <h2>SD card</h2>
    <div class="row"><span class="nm" id="fsPathLbl">/voki</span>
      <span class="btns"><button onclick="fsUp()">Up</button><button onclick="loadFs('/')">Root</button></span></div>
    <div id="fsList"></div>
    <h2>Upload</h2>
    <form id="fsUpForm" onsubmit="return fsUpload(event)">
      <input id="fsFile" type="file">
      <div style="margin-top:10px"><button type="submit">Upload here</button></div>
    </form>
    <div style="margin-top:10px"><button onclick="fsMkdir()">New folder</button></div>
    <p class="muted">Browses the microSD card (mounted at /sdcard). Paths are relative to the card root.</p>
  </div>
</section>

<section id="assistant" hidden>
  <div class="card">
    <h2>Google Gemini (built-in)</h2>
    <div class="row"><span>Status</span><span id="asGemStatus">-</span></div>
    <label>API key</label>
    <input id="asGemKey" type="password" placeholder="AIza... (leave blank to keep)">
    <div style="margin-top:10px;display:flex;gap:8px;flex-wrap:wrap">
      <button onclick="asSaveGem()">Save key</button>
      <button onclick="asVerifyGem()">Verify</button>
      <button onclick="asToggleGem('start')">Start</button>
      <button onclick="asToggleGem('stop')">Stop</button>
    </div>
    <p class="muted">Fixed default assistant. Used when it is the only one with a key.</p>
  </div>

  <div class="card">
    <h2>Custom profiles</h2>
    <div id="asProfiles"></div>
    <h2 id="asFormTitle">Add profile</h2>
    <label>Name</label><input id="asName" type="text" maxlength="24">
    <label>URL server (unificata: chat, TTS, STT e voce)</label><input id="asChatUrl" type="text" placeholder="http://192.168.100.68:17500">
    <label>Chiave API (opzionale)</label><input id="asChatKey" type="password">
    <div style="margin-top:8px"><button onclick="asLoadModels()">Load models</button></div>
    <label>Modello LLM</label><select id="asModel"></select>
    <label>Modello STT</label><select id="asSttModel"></select>
    <div style="margin-top:8px"><button onclick="asLoadSttModels()">Load STT models</button></div>
    <label>Voce TTS (profileId)</label><select id="asTtsModel"></select>
    <div style="margin-top:8px"><button onclick="asLoadVoices()">Load voices</button></div>
    <p class="muted">Un solo URL: il firmware usa /v1/chat/completions per la chat, /generate per
    la voce, /transcribe per lo STT e /v1/voice/chat per la chat vocale (audio → testo + audio).</p>
    <div style="margin-top:10px;display:flex;gap:8px;flex-wrap:wrap">
      <button onclick="asSaveProfile()">Save profile</button>
      <button onclick="asVerifyProfile()">Verify</button>
      <button onclick="asNewProfile()">Clear</button>
    </div>
    <p class="muted">Chat: OpenAI-compatible /models + /chat/completions. STT/TTS: voicebox URLs. One profile active at a time.</p>
  </div>
</section>

<section id="mp3" hidden>
  <div class="card">
    <h2>MP3 Player (SD card)</h2>
    <div class="row"><span>Folder</span><span class="btns"><input id="mp3Path" type="text" value="/Music" style="width:130px"><button onclick="loadMp3()">Load</button><button onclick="mp3Stop()">Stop</button></span></div>
    <div id="mp3List"></div>
    <p class="muted">Streams the MP3 from the SD card to the device speaker (decoded on-device, 16 kHz mono).</p>
  </div>
</section>

<section id="news" hidden>
  <div class="card">
    <div class="row"><b>Sorgenti news</b><span class="muted">una per riga, formato <code>Nome | URL</code> (RSS o Atom)</span></div>
    <textarea id="newsText" spellcheck="false" style="width:100%;height:150px;margin-top:8px;font-family:ui-monospace,Consolas,monospace;font-size:12px;background:#0f131a;color:#e8edf5;border:1px solid #232a36;border-radius:10px;padding:10px"></textarea>
    <div class="row" style="margin-top:8px">
      <button onclick="newsLoad()">Ricarica</button>
      <button onclick="newsSave()">Salva feed</button>
      <button onclick="newsPreview()">Anteprima titoli</button>
      <span id="newsMsg" class="muted"></span>
    </div>
    <p class="muted">Le sorgenti sono salvate dal device e sono le stesse che mostra la pagina News sul vetro.</p>
    <pre id="newsPreview" class="muted" style="white-space:pre-wrap;margin:10px 0 0;max-height:280px;overflow:auto"></pre>
  </div>
</section>

<section id="api" hidden>
  <div class="card">
    <h2>HTTP API</h2>
    <p class="muted">Base URL: <code>http://&lt;device-ip&gt;</code> — all endpoints return JSON except the UI, cover and CSV.</p>
    <div class="row"><span><code>GET /</code></span><span class="muted">Web UI (this page)</span></div>
    <div class="row"><span><code>GET /app/chart.umd.min.js</code></span><span class="muted">Embedded Chart.js</span></div>
    <div class="row"><span><code>GET /api/info</code></span><span class="muted">Device: uptime, heap, RSSI, IP, SD, IMU, battery</span></div>
    <div class="row"><span><code>GET /api/stats</code></span><span class="muted">Metrics summary + top faces + recent</span></div>
    <div class="row"><span><code>GET /api/stats/export</code></span><span class="muted">Full metrics CSV</span></div>
    <div class="row"><span><code>GET /api/settings</code></span><span class="muted">Current settings</span></div>
    <div class="row"><span><code>POST /api/settings</code></span><span class="muted">Save settings (JSON) and apply live</span></div>
    <div class="row"><span><code>POST /api/levels</code></span><span class="muted">Fast: volume, brightness, mp3Volume only (immediate)</span></div>
    <div class="row"><span><code>GET /api/audio/list</code></span><span class="muted">Uploaded clips</span></div>
    <div class="row"><span><code>POST /api/audio</code></span><span class="muted">Upload (multipart, ?name=)</span></div>
    <div class="row"><span><code>GET /api/audio/cover</code></span><span class="muted">Cover art (?name=)</span></div>
    <div class="row"><span><code>POST /api/audio/play</code></span><span class="muted">Play (JSON {name, volume?})</span></div>
    <div class="row"><span><code>POST /api/audio/delete</code></span><span class="muted">Delete (JSON {name})</span></div>
    <div class="row"><span><code>GET /api/fs/list</code></span><span class="muted">SD list (?path=)</span></div>
    <div class="row"><span><code>POST /api/fs/upload</code></span><span class="muted">SD upload (multipart, ?path=)</span></div>
    <div class="row"><span><code>GET /api/fs/download</code></span><span class="muted">SD download (?path=)</span></div>
    <div class="row"><span><code>POST /api/fs/delete</code></span><span class="muted">SD delete (JSON {path})</span></div>
    <div class="row"><span><code>POST /api/fs/mkdir</code></span><span class="muted">SD mkdir (JSON {path})</span></div>
    <div class="row"><span><code>POST /api/fs/rename</code></span><span class="muted">SD rename/move (JSON {path,newPath})</span></div>
    <div class="row"><span><code>GET /api/assistant</code></span><span class="muted">Assistant config</span></div>
    <div class="row"><span><code>POST /api/assistant</code></span><span class="muted">Save Gemini key / profiles (JSON)</span></div>
    <div class="row"><span><code>POST /api/assistant/verify</code></span><span class="muted">Verify endpoint (JSON {url,key,path?})</span></div>
    <div class="row"><span><code>POST /api/assistant/models</code></span><span class="muted">List models (JSON {url,key})</span></div>
    <div class="row"><span><code>POST /api/assistant/start</code></span><span class="muted">Start Gemini</span></div>
    <div class="row"><span><code>POST /api/assistant/stop</code></span><span class="muted">Stop Gemini</span></div>
  </div>
</section>

<section id="chat" hidden>
  <div class="card wide">
    <h2>Chat con l'assistente</h2>
    <div class="row"><span>Profilo attivo</span><span id="chatProfile" class="muted">-</span></div>
    <div id="chatLog" class="chatlog">
      <div class="msg bot">Ciao! Scrivi qualcosa e premi Invia: risponde l'assistente attivo (profilo Chat o Gemini). La chiamata parte dal robot, quindi il vetro non si ferma.</div>
    </div>
    <div class="chatbar">
      <textarea id="chatText" rows="2" placeholder="Scrivi un messaggio..."></textarea>
      <button onclick="chatSend()">Invia</button>
      <button class="del" onclick="chatClear()">Pulisci</button>
    </div>
    <div class="chatbar" style="margin-top:10px">
      <input id="ttsText" type="text" placeholder="Test TTS (voce Voicebox): scrivi e premi Ascolta" style="flex:1">
      <button onclick="ttsSpeak()">Ascolta</button>
      <button onclick="sttRecord()">Registra 4s</button><span id="ttsStatus" class="muted"></span>
    </div>
    <p class="muted">La risposta arriva in 2-10 s (TLS + modello). Il test TTS usa il profilo attivo (Voicebox): il robot parla davvero. Il microfono registra 4 s e le trascrive.</p>
  </div>
</section>

<section id="conn" hidden>
  <div class="card">
    <label>Reti Wi-Fi</label>
    <div class="barRow">
      <button onclick="wifiScan()">Scansiona</button>
      <span id="wifiState" class="pill">idle</span>
      <span id="wifiCount" class="muted"></span>
    </div>
    <div id="wifiList" class="list"></div>
    <h2 style="margin-top:18px">Aggiungi o modifica una rete salvata</h2>
    <div class="row" style="gap:8px;flex-wrap:wrap">
      <input id="wifiSsid" type="text" placeholder="SSID" style="flex:1;min-width:150px">
      <input id="wifiPass" type="password" placeholder="password" style="flex:1;min-width:130px">
      <label class="muted"><input id="wifiKeepPass" type="checkbox"> Mantieni password</label>
    </div>
    <div class="row" style="gap:8px;margin-top:8px">
      <button onclick="wifiSave(false)">Salva</button>
      <button onclick="wifiSave(true)">Salva e connetti</button>
      <button onclick="wifiEditReset()">Nuova</button>
      <span id="wifiMsg" class="muted"></span>
    </div>
    <p class="muted">Le password restano nel device. Le reti salvate sono persistenti anche senza SD; quella in uso è indicata nella lista.</p>
    <div id="savedList" class="list"></div>
  </div>

  <div class="card">
    <label>Bluetooth Low Energy</label>
    <div class="barRow">
      <button id="btnBle" onclick="bleToggle()">Attiva BLE</button>
      <button onclick="bleScan()">Scansiona</button>
      <span id="bleState" class="pill">off</span>
    </div>
    <div id="bleInfo" class="kpis"></div>
    <div id="bleList" class="list"></div>
    <p class="muted">Il BLE costa circa 64 KB di RAM interna: se accanto al web server non c'è un blocco
    libero di 60 KB la radio non parte e il pulsante lo segnala (il dispositivo <b>non</b> si
    riavvia). Se invece lo spazio c'è, la radio parte subito e la pagina resta aperta. Con la
    radio accesa il BLE si spegne dal tasto a sinistra o dall'icona microfono sul vetro.</p>
    <p class="muted">Servizio GATT: <code>0000FFE0-0000-1000-8000-00805F9B34FB</code> — caratteristica <code>FFE1</code> (read/write/notify). Nome: <code>Waveshare-S3-BLE</code>.</p>
  </div>

  <div class="card">
    <label>Streaming video (MJPEG) e audio (PCM)</label>
    <div class="barRow">
      <input id="streamUrl" type="text" placeholder="http://192.168.100.68:8080/" style="flex:1">
      <button onclick="streamOpen()">Apri</button>
      <button class="del" onclick="streamClose()">Chiudi</button>
    </div>
    <div class="barRow">
      <input id="audioUrl" type="text" placeholder="http://192.168.100.68:8080/pcm (vuoto = in attesa)" style="flex:1">
      <button onclick="streamAudio()">Audio on</button>
      <button onclick="streamAudioClose()">Audio off</button>
    </div>
    <div id="streamInfo" class="kpis"></div>
    <p class="muted">Il vetro diventa lo stream: <code>ffmpeg -i in.mp4 -f mpjpeg -q:v 6 -r 10 http://&lt;device&gt;:8080/mjpe</code>. In pull: <code>ffmpeg -re -i in.mp4 -f mpjpeg -q:v 6 http://&lt;device&gt;:8080/mjpe</code>, oppure VLC con uscita HTTP. Audio: <code>ffmpeg -i in.mp4 -f s16le -ar 16000 -ac 1 http://&lt;device&gt;:8081/pcm</code>.</p>
  </div>
</section>

<section id="brain" hidden>
  <div class="card wide">
    <h2>Brain</h2>
    <div style="display:flex;gap:14px;flex-wrap:wrap;align-items:flex-start">
      <div>
        <canvas id="brFace" width="368" height="448" style="background:#000;border-radius:14px;width:230px;max-width:100%;height:auto"></canvas>
        <div style="color:#9fb0c8;font-size:11px;margin-top:4px">Il viso del robot: occhi, bocca e decorazioni disegnati con i numeri del firmware</div>
      </div>
      <div style="flex:1 1 240px;min-width:210px">
        <div class="row"><span>Attività</span><b id="brActivity">—</b></div>
        <div class="row"><span>Motivo</span><b id="brReason" style="font-weight:400;color:#9fb0c8;text-align:right">—</b></div>
        <div class="row"><span>Espressione</span><b id="brMood" style="color:#9fd0ff">—</b></div>
        <div class="row"><span>Atto in scena</span><b id="brAct">—</b></div>
        <div class="row"><span>Stato</span><b id="brFlags" style="font-weight:400;color:#9fb0c8">—</b></div>
        <div style="margin-top:10px;color:#9fb0c8;font-size:12px">Espressioni (clicca: cambia sul robot e sul viso qui a fianco):</div>
        <div id="brExprs" style="display:flex;gap:5px;flex-wrap:wrap;margin-top:6px"></div>
      </div>
    </div>
    <h2>La rete delle espressioni</h2>
    <canvas id="brGraph" width="368" height="300" style="background:#0b0e13;border-radius:14px;width:420px;max-width:100%;height:auto"></canvas>
    <p style="color:#9fb0c8;font-size:12px">Le sfere sono le espressioni, le linee i passaggi naturali: quella accesa è l'espressione del robot adesso. Clicca una sfera per chiedere quella faccia.</p>
    <h2>Animazioni</h2>
    <div id="brActs" style="display:flex;flex-wrap:wrap;gap:6px"></div>
    <p style="color:#9fb0c8;font-size:12px">Clicca un atto: viene eseguito subito sul robot (lo stato qui sopra si aggiorna da solo).</p>
  </div>
</section>

<script src="/app/chart.umd.min.js"></script>
<script>
const VOICES=["Puck","Charon","Kore","Fenrir","Aoede","Leda","Orus","Zephyr"];
const TALKEND=[10,20,30,60];
function showTab(t){
  ['settings','info','tools','mp3','stats','files','assistant','api','chat','conn','news','streams','brain'].forEach(k=>{const e=document.getElementById(k); if(e) e.hidden=(k!==t);});
  ['settings','info','tools','mp3','stats','files','assistant','api','chat','conn','news','streams','brain'].forEach(k=>{const b=document.getElementById('tab-'+k); if(b) b.classList.toggle('active', k===t);});
  if(t==='conn') loadConn();
  if(t==='tools') loadList();
  if(t==='mp3'){ loadMp3(); mp3VolLoad(); }
  if(t==='chat') chatRefresh();
  if(t==='news'){ newsLoad(); newsPreview(); }
  if(t==='streams'){ streamsLoad(); }
  if(t==='stats'){ loadStats(); if(!window._st) window._st=setInterval(loadStats,5000); }
  else { if(window._st){ clearInterval(window._st); window._st=null; } }
  if(t==='files') loadFs(window._fsPath||'/voki');
  if(t==='info') loadInfo();
  if(t==='assistant') loadAssistant();
  if(t==='brain'){ brainRefresh(); brLoop(performance.now()); if(!window._br) window._br=setInterval(brainRefresh,1000); }
  else { if(window._br){ clearInterval(window._br); window._br=null; } }
}
// ---- the brain ------------------------------------------------------------------------
// The state of the real brain (the activity, the mood, the act on the glass) and the
// catalogue of the acts: a click executes one on the robot. It is the same information
// the face uses, not a simulation.
//
// The face is DRAWN here, in the browser, with the same eyes and the same mouth as the
// robot: the canvas below is vector (rectangles and arcs), it is not an image and it is
// not a static drawing - it follows the mood, the gaze and the blink of the device.
let _brActs = false;
let _brExprs = null;
let _brGraph = null;
let _brState = null;
let _brInk = '#dfe8f5';
let _brT0 = performance.now();
let _brPos = null;

// The face of the robot is 128 face units wide (FU_PX 2.875, the origin 129 px from the
// top): the canvas is the whole glass (368 x 448), so the mapping is the device one.
const BR_FU = 2.875, BR_OY = 129;
const brX = fu => fu * BR_FU;
const brY = fu => BR_OY + fu * BR_FU;

function brBuildExprs(){
  const box = document.getElementById('brExprs');
  if (!box || box.childElementCount || !_brExprs) return;
  for (const d of _brExprs) {
    const b = document.createElement('button');
    b.textContent = d.name;
    b.setAttribute('data-expr', d.name);
    b.style.cssText = 'padding:5px 9px;font-size:12px;flex:0 0 auto';
    b.onclick = () => brExpr(d.name);
    box.appendChild(b);
  }
}
function brMarkExpr(name){
  const box = document.getElementById('brExprs');
  if (box) [...box.children].forEach(b => b.classList.toggle('active', b.getAttribute('data-expr') === name));
}
async function brExpr(name){
  try { await fetch('/api/face/expr?name=' + encodeURIComponent(name)); await brainRefresh(); } catch(e) {}
}

// The outline of an eye: a superellipse (the same as the device), not an ellipse: the
// exponent is 2 for an oval, 4 for a rounded shape, 8 for almost a box - this is why the
// eyes of the robot look almost square.
function brEyePath(g, cx, cy, hw, hh, nTop, nBot){
  const N = 56;
  for (let i = 0; i <= N; i++) {
    const a = (i / N) * Math.PI * 2;
    const ca = Math.cos(a), sa = Math.sin(a);
    const n = (sa < 0) ? nTop : nBot;
    const x = Math.sign(ca) * Math.pow(Math.abs(ca), 2 / n) * hw;
    const y = Math.sign(sa) * Math.pow(Math.abs(sa), 2 / n) * hh;
    if (i === 0) g.moveTo(cx + x, cy + y); else g.lineTo(cx + x, cy + y);
  }
  g.closePath();
}

function brHeart(g, x, y, s){
  g.beginPath();
  g.moveTo(x, y + s * 0.35);
  g.bezierCurveTo(x, y, x - s * 0.5, y, x - s * 0.5, y + s * 0.35);
  g.bezierCurveTo(x - s * 0.5, y + s * 0.7, x, y + s * 0.85, x, y + s);
  g.bezierCurveTo(x, y + s * 0.85, x + s * 0.5, y + s * 0.7, x + s * 0.5, y + s * 0.35);
  g.bezierCurveTo(x + s * 0.5, y, x, y, x, y + s * 0.35);
  g.fill();
}
function brStar(g, x, y, s){
  g.beginPath();
  for (let i = 0; i < 10; i++) {
    const r = (i % 2 === 0) ? s : s * 0.45;
    const a = -Math.PI / 2 + i * Math.PI / 5;
    const px = x + Math.cos(a) * r, py = y + Math.sin(a) * r;
    if (i === 0) g.moveTo(px, py); else g.lineTo(px, py);
  }
  g.closePath(); g.fill();
}

// The decors of the expression (the same flags the device uses): hearts, tears, anger,
// sparkles, question, exclaim, blush, notes, zzz, sweat, thinking dots.
function brDecor(g, bits, t){
  if (!bits) return;
  g.save();
  if (bits & (1 << 4)) {
    g.fillStyle = '#ff6b81';
    for (let i = 0; i < 3; i++) brHeart(g, brX(26 + i * 38), brY(16 - ((t * 6 + i * 7) % 20)), 13);
  }
  if (bits & (1 << 1)) {
    g.fillStyle = '#8fb6ff';
    for (const s of [-1, 1]) {
      g.beginPath(); g.ellipse(brX(64 + s * 22), brY(44 + ((t * 9) % 10)), 3, 5, 0, 0, Math.PI * 2); g.fill();
    }
  }
  if (bits & (1 << 3)) {
    g.strokeStyle = '#ff6b6b'; g.lineWidth = 3;
    for (const s of [-1, 1]) {
      const x = brX(64 + s * 42), y = brY(20);
      g.beginPath(); g.moveTo(x - 5, y - 5); g.lineTo(x + 5, y + 5);
      g.moveTo(x + 5, y - 5); g.lineTo(x - 5, y + 5); g.stroke();
    }
  }
  if (bits & ((1 << 5) | (1 << 10))) {
    g.fillStyle = '#ffe27a';
    for (let i = 0; i < 3; i++) brStar(g, brX(16 + i * 48), brY(12 + (i % 2) * 6), 5 + (i % 2) * 2);
  }
  if (bits & (1 << 6)) {
    g.fillStyle = '#9fd0ff'; g.font = 'bold 40px system-ui'; g.textAlign = 'center';
    g.fillText('?', brX(108), brY(18));
  }
  if (bits & (1 << 7)) {
    g.fillStyle = '#ffe27a'; g.font = 'bold 40px system-ui'; g.textAlign = 'center';
    g.fillText('!', brX(108), brY(18));
  }
  if (bits & (1 << 8)) {
    g.fillStyle = 'rgba(255,120,140,0.55)';
    for (const s of [-1, 1]) { g.beginPath(); g.ellipse(brX(64 + s * 30), brY(52), 11, 5, 0, 0, Math.PI * 2); g.fill(); }
  }
  if (bits & (1 << 9)) {
    g.fillStyle = '#9df0c0'; g.font = '30px system-ui'; g.textAlign = 'center';
    g.fillText('♪', brX(106), brY(18)); g.fillText('♫', brX(18), brY(26));
  }
  if (bits & (1 << 0)) {
    g.fillStyle = '#9fb0c8'; g.textAlign = 'center';
    g.font = 'bold 24px system-ui'; g.fillText('z', brX(102), brY(14));
    g.font = 'bold 17px system-ui'; g.fillText('z', brX(110), brY(8));
  }
  if (bits & (1 << 2)) {
    g.fillStyle = '#8fb6ff';
    g.beginPath(); g.ellipse(brX(100), brY(30 + Math.sin(t * 2) * 3), 4, 6, 0, 0, Math.PI * 2); g.fill();
  }
  if (bits & (1 << 14)) {
    g.fillStyle = '#9fb0c8';
    for (let i = 0; i < 3; i++) {
      if ((t * 2) % 3 > i) { g.beginPath(); g.arc(brX(56 + i * 8), brY(60), 2.4, 0, Math.PI * 2); g.fill(); }
    }
  }
  g.restore();
}

function brDraw(ts){
  const c = document.getElementById('brFace');
  if (!c || !c.getContext) return;
  if (document.getElementById('brain').hidden) return;
  const g = c.getContext('2d');
  const W = c.width, H = c.height;
  const t = (ts - _brT0) / 1000;
  g.fillStyle = '#000'; g.fillRect(0, 0, W, H);
  const name = (_brState && _brState.expr) || 'Normal';
  const def = _brExprs ? _brExprs.find(d => d.name === name) : null;
  if (!def) {
    g.fillStyle = '#3a4557'; g.font = '16px system-ui'; g.textAlign = 'center';
    g.fillText('nessun dato dal robot', W/2, H/2);
    return;
  }
  _brInk = '#' + (def.ink & 0xFFFFFF).toString(16).padStart(6, '0');
  const blink = (t % 4.2) < 0.14;
  const anchors = [40, 88];
  for (let k = 0; k < 2; k++) {
    const e = def.eyes[k];
    const cx = brX(anchors[k] + e.x), cy = brY(32 + e.y);
    const hw = e.w * BR_FU / 2, hh = e.h * BR_FU / 2;
    const lidT = Math.min(1, e.lidT + (blink ? 1 : 0));
    const lidB = Math.min(1, e.lidB);
    const top = cy - hh + 2 * hh * lidT * 0.55;
    const bot = cy + hh - 2 * hh * lidB * 0.55;
    g.save();
    g.beginPath();
    brEyePath(g, cx, cy, hw, hh, e.nTop, e.nBot);
    g.clip();
    g.fillStyle = _brInk; g.fillRect(cx - hw - 2, cy - hh - 2, hw * 2 + 4, hh * 2 + 4);
    if (e.pupil > 0.01) {
      const r = Math.min(hw, hh) * e.pupil * 0.5;
      const px = cx + e.px * hw * 0.45 + Math.sin(t * 0.6 + k) * 3;
      const py = cy + e.py * hh * 0.45 + Math.cos(t * 0.43 + k) * 2;
      g.fillStyle = '#10151d';
      g.beginPath(); g.ellipse(px, py, Math.max(1.5, r * e.pupilW), Math.max(1.5, r), 0, 0, Math.PI * 2); g.fill();
    }
    g.fillStyle = '#000';
    if (lidT > 0.01) g.fillRect(cx - hw - 2, cy - hh - 2, hw * 2 + 4, top - (cy - hh) + 2);
    if (lidB > 0.01) g.fillRect(cx - hw - 2, bot, hw * 2 + 4, (cy + hh) - bot + 2);
    g.restore();
    g.beginPath(); brEyePath(g, cx, cy, hw, hh, e.nTop, e.nBot);
    g.strokeStyle = _brInk; g.lineWidth = 3; g.stroke();
  }
  const m = def.mouth;
  if (m && m.w >= 2) {
    const cx = brX(64), cy = brY(m.y), w = m.w * BR_FU;
    g.strokeStyle = _brInk; g.lineWidth = 4; g.lineCap = 'round';
    g.beginPath();
    if (m.open > 0.1) {
      g.ellipse(cx, cy, Math.max(5, w * 0.5), Math.max(4, m.open * 16), 0, 0, Math.PI * 2);
    } else {
      g.moveTo(cx - w * 0.5, cy);
      g.quadraticCurveTo(cx, cy - m.curve * 18, cx + w * 0.5, cy);
    }
    g.stroke();
  }
  brDecor(g, def.decor, t);
}

// ---- the net of the expressions -------------------------------------------------------
function brLayout(){
  const byMood = {};
  for (const d of _brExprs) { (byMood[d.mood] = byMood[d.mood] || []).push(d); }
  const moods = Object.keys(byMood).map(Number);
  const pos = new Array(_brExprs.length + 8);
  const cx = 184, cy = 150, R = 100;
  moods.forEach((m, mi) => {
    const a = (mi / Math.max(1, moods.length)) * Math.PI * 2 - Math.PI / 2;
    const hx = cx + Math.cos(a) * R, hy = cy + Math.sin(a) * R;
    const list = byMood[m];
    list.forEach((d, i) => {
      if (list.length === 1) { pos[d.i] = { x: hx, y: hy }; return; }
      const aa = (i / list.length) * Math.PI * 2 + a;
      const rr = 24 + (i % 2) * 10;
      pos[d.i] = { x: hx + Math.cos(aa) * rr, y: hy + Math.sin(aa) * rr };
    });
  });
  _brPos = pos;
}

function brGraph(ts){
  const c = document.getElementById('brGraph');
  if (!c || !c.getContext || !_brGraph || !_brPos) return;
  if (document.getElementById('brain').hidden) return;
  const g = c.getContext('2d');
  const W = c.width, H = c.height;
  g.fillStyle = '#0b0e13'; g.fillRect(0, 0, W, H);
  const cur = (_brState && _brState.expr) || 'Normal';
  g.lineWidth = 1;
  for (const e of _brGraph.edges) {
    const a = _brPos[e.a], b = _brPos[e.b];
    if (!a || !b) continue;
    g.strokeStyle = 'rgba(120,150,190,0.30)';
    g.beginPath(); g.moveTo(a.x, a.y); g.lineTo(b.x, b.y); g.stroke();
  }
  for (const d of _brExprs) {
    const p = _brPos[d.i];
    if (!p) continue;
    const on = d.name === cur;
    g.beginPath();
    g.arc(p.x, p.y, on ? 9 : 6, 0, Math.PI * 2);
    if (on) {
      g.fillStyle = '#' + (d.ink & 0xFFFFFF).toString(16).padStart(6, '0');
      g.shadowColor = g.fillStyle; g.shadowBlur = 12;
    } else {
      g.fillStyle = 'rgba(150,175,205,0.55)'; g.shadowBlur = 0;
    }
    g.fill();
    g.shadowBlur = 0;
    if (on) {
      g.fillStyle = '#0b0e13'; g.font = '11px system-ui'; g.textAlign = 'center';
      const tw = g.measureText(d.name).width;
      g.fillText(d.name, Math.max(tw/2 + 2, Math.min(W - tw/2 - 2, p.x)), p.y - 14);
    }
  }
}

function brLoop(ts){ brDraw(ts); brGraph(ts); if (!document.getElementById('brain').hidden) requestAnimationFrame(brLoop); }

async function brainRefresh(){
  try {
    const s = await (await fetch('/api/face/state', {cache:'no-store'})).json();
    _brState = s;
    document.getElementById('brActivity').textContent = s.activity || '—';
    document.getElementById('brReason').textContent = s.reason || '';
    document.getElementById('brMood').textContent = s.expr || '—';
    const on = (s.act && s.act !== '-') ? s.act : null;
    document.getElementById('brAct').textContent = on || '—';
    const flags = [];
    if (s.night) flags.push('notte');
    if (s.voiceBusy) flags.push('sta parlando');
    if (!s.autonomous) flags.push('manuale');
    document.getElementById('brFlags').textContent = flags.length ? flags.join(', ') : 'normale';
    if (!_brActs) {
      const a = await (await fetch('/api/face/acts', {cache:'no-store'})).json();
      _brActs = true;
      const box = document.getElementById('brActs');
      box.innerHTML = '';
      for (const it of (a.acts || [])) {
        const b = document.createElement('button');
        b.textContent = it.name;
        b.style.cssText = 'padding:6px 10px;font-size:12px;flex:0 0 auto';
        b.setAttribute('data-act', it.name);
        b.onclick = () => brainAct(it.name);
        box.appendChild(b);
      }
    }
    [...document.getElementById('brActs').children].forEach(b => b.classList.toggle('active', b.getAttribute('data-act') === on));
    if (!_brExprs) {
      const e = await (await fetch('/api/face/exprs', {cache:'no-store'})).json();
      _brExprs = (e.exprs || []).map((d, i) => Object.assign({ i }, d));
      brBuildExprs();
      brLayout();
    }
    if (!_brGraph) {
      const gr = await (await fetch('/api/face/graph', {cache:'no-store'})).json();
      _brGraph = gr;
    }
    brMarkExpr(s.expr);
    brDraw(performance.now());
    brGraph(performance.now());
  } catch(e) {
    document.getElementById('brActivity').textContent = 'errore: ' + e.message;
  }
}
async function brainAct(name){
  try { await fetch('/api/face/act?name=' + encodeURIComponent(name)); await brainRefresh(); } catch(e) {}
}
function flash(){const e=document.getElementById('saved');e.classList.add('show');setTimeout(()=>e.classList.remove('show'),1200);}
// ---- the camera streams --------------------------------------------------------------
var stEdit=-1, stList=[];
async function streamsLoad(){
  const el=document.getElementById('streamList'); if(!el) return;
  try{
    const d=await (await fetch('/api/streams',{cache:'no-store'})).json();
    stList=d.streams||[];
    document.getElementById('streamCount').textContent=stList.length+' salvati';
    el.innerHTML='';
    if(!stList.length){ const p=document.createElement('p'); p.className='muted'; p.textContent='nessuno stream: aggiungine uno qui sotto'; el.appendChild(p); return; }
    stList.forEach(function(x,i){
      const row=document.createElement('div'); row.className='item'; row.style.display='flex'; row.style.gap='8px'; row.style.alignItems='center'; row.style.padding='6px 8px';
      const label=document.createElement('span'); label.style.flex='1'; label.style.minWidth='0';
      const name=document.createElement('b'); name.textContent=x.name||'camera'; label.appendChild(name);
      const host=document.createElement('span'); host.className='muted'; host.textContent=' '+(x.url||'').replace(/^https?:\/\//,'').split('/')[0]; label.appendChild(host);
      const btns=document.createElement('span'); btns.className='btns';
      const play=document.createElement('button'); play.textContent='Play'; play.onclick=function(){streamPlay(i);};
      const edit=document.createElement('button'); edit.textContent='Modifica'; edit.onclick=function(){streamEdit(i);};
      const del=document.createElement('button'); del.className='del'; del.textContent='Elimina'; del.onclick=function(){streamDel(i);};
      btns.appendChild(play); btns.appendChild(edit); btns.appendChild(del);
      row.appendChild(label); row.appendChild(btns); el.appendChild(row);
    });
  }catch(e){ el.innerHTML='<p class="muted">errore di rete</p>'; }
}
async function streamEdit(i){
  const x=stList[i]; if(!x) return;
  stEdit=i;
  document.getElementById('stName').value=x.name||'';
  document.getElementById('stUrl').value=x.url||'';
  document.getElementById('stUser').value=x.user||'';
  document.getElementById('stPass').value='';
  document.getElementById('stKeepPass').checked=!!x.hasPassword;
  document.getElementById('streamFormTitle').textContent='Modifica stream';
}
function streamReset(){
  stEdit=-1;
  ['stName','stUrl','stUser','stPass'].forEach(function(id){ const e=document.getElementById(id); if(e) e.value=''; });
  const keep=document.getElementById('stKeepPass'); if(keep) keep.checked=false;
  document.getElementById('streamFormTitle').textContent='Nuovo stream';
}
async function streamSave(){
  const msg=document.getElementById('streamMsg');
  const name=document.getElementById('stName').value.trim();
  const url=document.getElementById('stUrl').value.trim();
  const pass=document.getElementById('stPass').value;
  const keep=document.getElementById('stKeepPass').checked;
  if(!url){ msg.textContent='serve un URL'; return; }
  msg.textContent='salvo...';
  try{
    const r=await fetch('/api/streams/save',{method:'POST',headers:{'Content-Type':'application/json'},body:JSON.stringify({index:stEdit,name:name||'camera',url:url,user:document.getElementById('stUser').value.trim(),pass:pass,keepPassword:keep})});
    const j=await r.json();
    msg.textContent=j.ok?'salvato':('errore: '+(j.error||'?'));
    if(j.ok){ streamReset(); streamsLoad(); }
  }catch(e){ msg.textContent='errore di rete'; }
}
async function streamDel(i){
  if(!confirm('Eliminare questo stream?')) return;
  try{
    const r=await fetch('/api/streams/delete',{method:'POST',headers:{'Content-Type':'application/json'},body:JSON.stringify({index:i})});
    const j=await r.json();
    if(j.ok){ if(stEdit===i) streamReset(); streamsLoad(); }
  }catch(e){}
}
async function streamPlay(i){
  try{ await (await fetch('/api/stream/play?i='+i,{method:'POST'})).json(); flash(); }catch(e){}
}

// ---- news sources -------------------------------------------------------------------
async function newsLoad(){
  try{
    const d=await (await fetch('/api/news/sources',{cache:'no-store'})).json();
    const lines=(d.feeds||[]).map(f=>(f.name||'')+' | '+(f.url||'')).join('\n');
    document.getElementById('newsText').value=lines;
  }catch(e){}
}
async function newsSave(){
  const msg=document.getElementById('newsMsg');
  const lines=document.getElementById('newsText').value.split('\n').map(s=>s.trim()).filter(Boolean);
  const feeds=lines.map(l=>{ const i=l.indexOf('|'); return i<0?{name:l,url:''}:{name:l.slice(0,i).trim(),url:l.slice(i+1).trim()}; }).filter(f=>f.url);
  msg.textContent='salvo...';
  try{
    const r=await fetch('/api/news/sources',{method:'POST',headers:{'Content-Type':'application/json'},body:JSON.stringify({feeds:feeds})});
    const d=await r.json();
    msg.textContent=d.ok?('salvato: '+feeds.length+' sorgenti'):('errore: '+(d.error||'?'));
    if(d.ok){ newsPreview(); }
  }catch(e){ msg.textContent='errore di rete'; }
}
async function newsPreview(){
  const el=document.getElementById('newsPreview');
  el.textContent='carico...';
  try{
    let d=await (await fetch('/api/news',{cache:'no-store'})).json();
    if(d.loading){ await new Promise(r=>setTimeout(r,2500)); d=await (await fetch('/api/news',{cache:'no-store'})).json(); }
    if(d.loading){ el.textContent='ancora in caricamento...'; return; }
    const items=d.items||[];
    el.textContent=(d.error?('errore: '+d.error+'\n'):'')+(items.length?items.map((x,i)=>(i+1)+'. ['+x.s+'] '+x.t).join('\n'):'nessun titolo');
  }catch(e){ el.textContent='errore di rete'; }
}
async function load(){
  try{
    const r=await fetch('/api/settings'); const d=await r.json();
    document.getElementById('vol').value=d.volume; document.getElementById('volVal').textContent=d.volume+'%';
    document.getElementById('b').value=d.brightness; document.getElementById('bVal').textContent=d.brightness+'%';
    const vs=document.getElementById('voice'); vs.innerHTML='';
    VOICES.forEach(v=>{const o=document.createElement('option');o.value=v;o.textContent=v;vs.appendChild(o);});
    vs.value=d.voice;
    const te=document.getElementById('talkEnd'); te.innerHTML='';
    TALKEND.forEach((s,i)=>{const o=document.createElement('option');o.value=i;o.textContent=s+' s';te.appendChild(o);});
    te.value=d.talkEnd;
    document.getElementById('wake').checked=!!d.wakeWord;
    document.getElementById('sounds').checked=!!d.sounds;
    document.getElementById('auto').checked=!!d.autonomous;
    document.getElementById('imu').checked=!!d.imuEnabled;
    document.getElementById('aud').checked=!!d.audioEnabled;
    document.getElementById('csvLog').checked=!!d.csvLog;
    const sel=(id,v)=>{const e=document.getElementById(id); if(e&&v!==undefined) e.value=String(v);};
    const chk=(id,v)=>{const e=document.getElementById(id); if(e) e.checked=!!v;};
    sel('idleDim', d.idleDim); sel('idleOff', d.idleOff);
    chk('eco', d.eco); chk('wifiSleep', d.wifiSleep);
    chk('statusBattery', d.statusBattery); chk('statusNet', d.statusNet);
    chk('statusActivity', d.statusActivity); chk('statusPower', d.statusPower);
    chk('micAlways', d.micAlways);
  }catch(e){console.log(e);}
}
// The three levels of the top bar: one small request, applied at once on the
// device (no full settings round trip). A short debounce keeps the flash from
// being written on every pixel of the slider.
const _lv={};
function levelsInput(k,v){
  const lb=document.getElementById(k==='volume'?'volVal':(k==='brightness'?'bVal':'mp3VolVal'));
  if(lb) lb.textContent=v+'%';
  clearTimeout(_lv[k]);
  _lv[k]=setTimeout(async()=>{ const b={}; b[k]=+v;
    try{ await fetch('/api/levels',{method:'POST',headers:{'Content-Type':'application/json'},body:JSON.stringify(b)}); }catch(e){} },120);
}
// The player line: the track that is playing and the stored MP3 volume. The
// slider is not touched while the user is dragging it.
async function refreshPlayer(){ if(!gLinked) return; try{ const d=await (await fetch('/api/music/status')).json();
  const now=document.getElementById('mp3BarNow'); if(now) now.textContent=(d&&d.music)?d.music:'No track';
  const el=document.getElementById('mp3Vol');
  if(d&&typeof d.volume==='number'&&el&&document.activeElement!==el){ el.value=d.volume;
    const lb=document.getElementById('mp3VolVal'); if(lb) lb.textContent=d.volume+'%'; }
}catch(e){} }

async function save(){
  const body={
    voice:document.getElementById('voice').value,
    wakeWord:document.getElementById('wake').checked,
    sounds:document.getElementById('sounds').checked,
    autonomous:document.getElementById('auto').checked,
    talkEnd:+document.getElementById('talkEnd').value,
    imuEnabled:document.getElementById('imu').checked,
    audioEnabled:document.getElementById('aud').checked,
    csvLog:document.getElementById('csvLog').checked,
    idleDim:+document.getElementById('idleDim').value,
    idleOff:+document.getElementById('idleOff').value,
    eco:document.getElementById('eco').checked,
    wifiSleep:document.getElementById('wifiSleep').checked,
    statusBattery:document.getElementById('statusBattery').checked,
    statusNet:document.getElementById('statusNet').checked,
    statusActivity:document.getElementById('statusActivity').checked,
    statusPower:document.getElementById('statusPower').checked,
    micAlways:document.getElementById('micAlways').checked
  };
  try{await fetch('/api/settings',{method:'POST',headers:{'Content-Type':'application/json'},body:JSON.stringify(body)});flash();}catch(e){}
}
async function loadList(){
  const el=document.getElementById('list'); el.innerHTML='<p class="muted">loading…</p>';
  try{
    const r=await fetch('/api/audio/list'); const d=await r.json();
    if(!d.length){el.innerHTML='<p class="muted">No clips yet.</p>';return;}
    el.innerHTML='';
    d.forEach(n=>{
      const row=document.createElement('div');row.className='item';
      row.innerHTML='<span class="nm">'+n+'</span>'+
        '<span class="btns"><button class="play" onclick="play(\''+n+'\')">Play</button>'+
        '<button class="del" onclick="del(\''+n+'\')">Delete</button></span>';
      el.appendChild(row);
    });
  }catch(e){el.innerHTML='<p class="muted">error</p>';}
}
async function play(n){const v=+((document.getElementById('playVol')||{}).value||60);try{await fetch('/api/audio/play',{method:'POST',headers:{'Content-Type':'application/json'},body:JSON.stringify({name:n,volume:v})});flash();}catch(e){}}
async function del(n){const base=n.replace(/\.[^.]+$/,'');if(!confirm('Delete '+n+'?'))return;try{await fetch('/api/audio/delete',{method:'POST',headers:{'Content-Type':'application/json'},body:JSON.stringify({name:base})});loadList();}catch(e){}}
let chFaces=null, chBar=null;
function fmtUp(s){ s=+s||0; if(s>=3600) return Math.floor(s/3600)+'h '+String(Math.floor(s%3600/60)).padStart(2,'0')+'m'; if(s>=60) return Math.floor(s/60)+'m '+String(s%60).padStart(2,'0')+'s'; return s+'s'; }
var stHours=24;
var chTime=null, chTypes=null, chTop=null, chPwr=null;
async function loadStats(h){
  if(h) stHours=+h;
  const hours=stHours;
  const sel=document.getElementById('stRange'); if(sel && +sel.value!==hours) sel.value=String(hours);
  const g=id=>document.getElementById(id);
  const set=(id,v)=>{const e=g(id); if(e) e.textContent=v;};
  const lbl=g('rangeLbl'); if(lbl) lbl.textContent='ultime '+hours+' ore';
  let d=null, inf=null, pd=null;
  try{ d=await (await fetch('/api/stats?hours='+hours,{cache:'no-store'})).json(); }catch(e){}
  try{ inf=await (await fetch('/api/info',{cache:'no-store'})).json(); }catch(e){}
  try{ pd=await (await fetch('/api/power',{cache:'no-store'})).json(); }catch(e){}

  // ---- the cards: the window, the live device, the battery ------------------------
  const total = d ? (d.total||0) : 0;
  set('kEvents', String(total));
  set('kPerHour', d ? String(d.perHour||0) : '-');
  const sec = d && d.bucketSec ? d.bucketSec : 3600;
  const fmtSlot = i => {
    if(!d || !d.clock) return 'fascia '+(i+1);
    const t0 = (Date.now()/1000) - hours*3600 + i*sec;
    const t = new Date(t0*1000);
    if(sec>=86400) return String(t.getDate()).padStart(2,'0')+'/'+String(t.getMonth()+1).padStart(2,'0');
    return String(t.getHours()).padStart(2,'0')+':'+String(t.getMinutes()).padStart(2,'0');
  };
  if(d && d.busiest) set('kBusy', fmtSlot(d.busiestIdx)+' · '+d.busiest);
  const top0 = d && d.top && d.top.length ? d.top[0] : null;
  set('kTop2', top0 ? (top0.name+' · '+top0.count) : '-');
  if(inf){
    set('kUp', fmtUp(inf.uptime||0));
    set('kHeap', (inf.heapKb!==undefined?inf.heapKb:'?')+' / '+(inf.heapMinKb!==undefined?inf.heapMinKb:'?')+' KB');
    set('kRssi', (inf.ssid||'-')+' '+(inf.rssi||0)+' dBm');
    const p = inf.battValid ? (inf.battPct+'%'+(inf.battCharging?' chg':(inf.battUsb?' usb':' batt'))) : 'n/a';
    set('kPwr', p);
    set('kSd', inf.sdTotalMb ? (inf.sdUsedMb+' / '+inf.sdTotalMb+' MB') : '-');
  }

  // ---- volume nel tempo -----------------------------------------------------------
  const labels = (d && d.buckets ? d.buckets : []).map((_,i)=>fmtSlot(i));
  const data = d && d.buckets ? d.buckets : [];
  if(window.Chart){
    const opt={plugins:{legend:{display:false}},scales:{x:{ticks:{color:'#9fb0c8',maxTicksLimit:12},grid:{display:false}},y:{ticks:{color:'#9fb0c8'},grid:{color:'#232a36'},beginAtZero:true}},maintainAspectRatio:false};
    if(chTime) chTime.destroy();
    chTime=new Chart(g('chTime'),{type:'bar',data:{labels,datasets:[{data,backgroundColor:'#3a7bd5',borderRadius:4}]},options:opt});
  }

  // ---- tipi e dettagli ------------------------------------------------------------
  const types = (d && d.types ? d.types : []).slice().sort((a,b)=>b.count-a.count);
  const top = (d && d.top ? d.top : []).slice().sort((a,b)=>b.count-a.count).slice(0,8);
  const palette=['#3a7bd5','#3ab5a0','#d58a3a','#b5483a','#7a5ad5','#3a5ad5','#d5c33a','#8a3a3a','#3ad5c3','#d53a8a'];
  if(window.Chart){
    if(chTypes) chTypes.destroy();
    chTypes=new Chart(g('chTypes'),{type:'doughnut',data:{labels:types.map(t=>t.type),datasets:[{data:types.map(t=>t.count),backgroundColor:palette,borderWidth:0}]},options:{plugins:{legend:{position:'right',labels:{color:'#e8edf5',boxWidth:10}}},maintainAspectRatio:false}});
    if(chTop) chTop.destroy();
    chTop=new Chart(g('chTop'),{type:'bar',data:{labels:top.map(t=>t.name),datasets:[{data:top.map(t=>t.count),backgroundColor:'#3ab5a0',borderRadius:4}]},options:{indexAxis:'y',plugins:{legend:{display:false}},scales:{x:{ticks:{color:'#9fb0c8'},grid:{color:'#232a36'}},y:{ticks:{color:'#e8edf5'},grid:{display:false}}},maintainAspectRatio:false}});
  }

  // ---- la tabella della ripartizione ---------------------------------------------
  const tbl=g('stTable');
  if(tbl){
    const sum = types.reduce((a,t)=>a+t.count,0) || 1;
    tbl.innerHTML='<tr style="text-align:left;color:#9fb0c8"><th style="padding:4px 6px">Tipo</th><th style="text-align:right;padding:4px 6px">Eventi</th><th style="text-align:right;padding:4px 6px">Quota</th><th style="padding:4px 6px">Barra</th></tr>'+
      types.map(t=>{
        const pct=(t.count*100/sum);
        return '<tr><td style="padding:4px 6px;color:#e8edf5">'+t.type+'</td>'+
          '<td style="text-align:right;padding:4px 6px">'+t.count+'</td>'+
          '<td style="text-align:right;padding:4px 6px">'+pct.toFixed(1)+'%</td>'+
          '<td style="padding:4px 6px;width:45%"><div style="height:6px;border-radius:3px;background:#0f131a"><div style="height:6px;border-radius:3px;width:'+pct.toFixed(1)+'%;background:#3a7bd5"></div></div></td></tr>';
      }).join('') || '<tr><td class="muted" style="padding:6px">nessun evento nell\'intervallo</td></tr>';
  }

  // ---- la potenza della sessione --------------------------------------------------
  const P=(pd&&pd.power)||[];
  if(g('kPwr') && P.length && !(inf&&inf.battValid)) set('kPwr', P[P.length-1].pct+'%');
  if(window.Chart && P.length){
    if(chPwr) chPwr.destroy();
    chPwr=new Chart(g('chPwr'),{data:{labels:P.map(p=>fmtUp(p.up)),datasets:[
      {type:'line',label:'batteria %',data:P.map(p=>p.pct),borderColor:'#3ab5a0',backgroundColor:'#3ab5a0',yAxisID:'y',tension:0.3,pointRadius:0},
      {type:'bar',label:'mA',data:P.map(p=>p.ma),backgroundColor:'#3a7bd5',yAxisID:'y1'}
    ]},options:{plugins:{legend:{labels:{color:'#e8edf5'}}},scales:{x:{ticks:{color:'#9fb0c8',maxTicksLimit:8},grid:{display:false}},y:{position:'left',ticks:{color:'#3ab5a0'},grid:{color:'#232a36'}},y1:{position:'right',ticks:{color:'#9fb0c8'},grid:{display:false}}},maintainAspectRatio:false}});
  }

  // ---- gli ultimi eventi (dalla sessione) ------------------------------------------
  const rc=g('recent');
  if(rc){
    let ss=null;
    try{ ss=await (await fetch('/api/stats',{cache:'no-store'})).json(); }catch(e){}
    rc.innerHTML='';
    ((ss&&ss.recent)||[]).forEach(e=>{ const row=document.createElement('div'); row.className='item'; row.innerHTML='<span class="nm"><b>'+e.up+'s</b> '+e.type+' '+e.detail+'</span><span>'+(+e.value).toFixed(2)+'</span>'; rc.appendChild(row); });
  }
}
async function loadInfo(){
  const el=document.getElementById('infoBody'); if(!el) return;
  try{
    const d=await (await fetch('/api/info')).json();
    let events='-'; try { const s=await (await fetch('/api/stats')).json(); events=s.lines; } catch(e){}
    const kb=v=>v>=1024?(v/1024).toFixed(1)+' MB':v+' KB';
    // The battery: percentage, volts, current and the estimated time left (the PMU has
    // no capacity register: the robot uses BATTERY_CAPACITY_MAH in Config.h).
    const batt = (() => {
      if (!d.battValid) return 'n/a' + (d.battUsb ? ' (USB, nessuna pila letta)' : '');
      const etaTxt = d.battEtaMin > 0
        ? ' · ~' + Math.floor(d.battEtaMin / 60) + 'h' + String(d.battEtaMin % 60).padStart(2, '0') + ' rimaste'
        : '';
      const state = d.battCharging ? ' · in carica' : (d.battUsb ? ' · USB' : ' · a batteria');
      return d.battPct + '% · ' + (d.battMv / 1000).toFixed(2) + ' V · ' + d.battMa + ' mA' + state + etaTxt;
    })();
    const rows=[
      ['Uptime', fmtUp(d.uptime)],
      ['Events logged', events],
      ['Free heap', kb(d.heapKb)],
      ['Min free heap', kb(d.heapMinKb)],
      ['PSRAM free', kb(d.psramKb)],
      ['Wi-Fi', (d.ssid||'-')+' '+(d.rssi||0)+' dBm'],
      ['IP', d.ip||'-'],
      ['Time', (d.rtcValid?d.time:'--:--')],
      ['Battery', batt],
      ['SD card', d.sdTotalMb? (d.sdTotalMb+' MB total, '+d.sdUsedMb+' MB used') : 'not mounted'],
      ['IMU', d.imuValid?'ok':'n/a'],
      ['Mic level', (d.micLevel||0).toFixed(3)]
    ];
    el.innerHTML=rows.map(r=>'<div class="row"><span>'+r[0]+'</span><span>'+r[1]+'</span></div>').join('');
  }catch(e){ el.innerHTML='<p class="muted">error</p>'; }
}
async function upload(ev){
  ev.preventDefault();
  const f=document.getElementById('file').files[0]; if(!f){alert('Pick a file');return false;}
  const fd=new FormData(); fd.append('file',f);
  const name=document.getElementById('name').value.trim();
  const url='/api/audio'+(name?('?name='+encodeURIComponent(name)):'');
  const prog=document.getElementById('upProg'), bar=document.getElementById('upBar'), pct=document.getElementById('upPct');
  prog.style.display='block'; bar.style.width='0%'; pct.textContent='0%';
  await new Promise((resolve)=>{
    const xhr=new XMLHttpRequest(); xhr.open('POST', url);
    xhr.upload.onprogress=e=>{ if(e.lengthComputable){ const p=Math.round(e.loaded*100/e.total); bar.style.width=p+'%'; pct.textContent=p+'%'; } };
    xhr.onload=async ()=>{
      try{ const d=JSON.parse(xhr.responseText); if(!d.ok){ alert('Upload failed: '+(d.error||'?')); prog.style.display='none'; resolve(); return; } }catch(e){}
      pct.textContent='converting...';
      const iv=setInterval(async ()=>{
        try{ const s=await (await fetch('/api/audio/status')).json();
          if(s.state===1){ bar.style.width=(s.pct||0)+'%'; pct.textContent='converting '+(s.pct||0)+'%'; }
          else { clearInterval(iv); bar.style.width='100%'; pct.textContent='done'; flash(); if(name) play(name); loadList(); setTimeout(()=>{prog.style.display='none';},1200); resolve(); }
        }catch(e){ clearInterval(iv); resolve(); }
      },400);
      setTimeout(()=>{ clearInterval(iv); resolve(); },25000);
    };
    xhr.onerror=()=>{ alert('Upload error'); prog.style.display='none'; resolve(); };
    xhr.send(fd);
  });
  return false;
}
async function loadMp3(){
  let path=(document.getElementById('mp3Path')||{}).value||'/voki/music';
  const el=document.getElementById('mp3List'); if(!el) return;
  el.innerHTML='<p class="muted">loading...</p>';
  try{
    let d=await (await fetch('/api/music/list?path='+encodeURIComponent(path))).json();
    if(!Array.isArray(d)||!d.length){ path = (path==='/musics'||path==='/voki/music')?'/musics':'/voki/music'; d=await (await fetch('/api/music/list?path='+encodeURIComponent(path))).json(); }
    window._mp3Path = path;  // the folder that actually worked
    if(!Array.isArray(d)||!d.length){ el.innerHTML='<p class="muted">no tracks</p>'; return; }
    el.innerHTML='';
    d.forEach(t=>{ const row=document.createElement('div'); row.className='item';
      row.innerHTML='<span class="nm">'+t.name+'</span><span class="btns"><button class="play" onclick="mp3Play(\''+path.replace(/'/g,"")+'/'+t.name.replace(/'/g,"")+'\')">Play</button></span>';
      el.appendChild(row); });
  }catch(e){ el.innerHTML='<p class="muted">error</p>'; }
}
async function mp3Play(p){ const v=+((document.getElementById('mp3Vol')||{}).value||60); try{ await fetch('/api/music/play',{method:'POST',headers:{'Content-Type':'application/json'},body:JSON.stringify({path:p,volume:v})}); const el=document.getElementById('mp3BarNow'); if(el) el.textContent=p.split('/').pop(); }catch(e){} }
// The Stop button of the player (and of the Files page): the same endpoint the glass uses.
// The label is reset locally, the next refresh of the player reads the real state anyway.
async function mp3Stop(){ try{ await fetch('/api/music/stop',{method:'POST'}); const el=document.getElementById('mp3BarNow'); if(el) el.textContent='Nessun brano'; }catch(e){} }
// The MP3 volume lives on the device: the slider shows what is stored and every
// change is sent there, so the glass and the web page always agree.
async function mp3VolLoad(){ await refreshPlayer(); }
async function loadFs(path){
  window._fsPath = path || '/';
  const lbl=document.getElementById('fsPathLbl'); if(lbl) lbl.textContent=window._fsPath;
  const el=document.getElementById('fsList'); if(!el) return;
  el.innerHTML='<p class="muted">loading...</p>';
  try{
    const d=await (await fetch('/api/fs/list?path='+encodeURIComponent(window._fsPath))).json();
    if(!Array.isArray(d)){ el.innerHTML='<p class="muted">'+((d&&d.error)||'error')+'</p>'; return; }
    if(!d.length){ el.innerHTML='<p class="muted">empty</p>'; return; }
    el.innerHTML='';
    d.forEach(e=>{
      const row=document.createElement('div'); row.className='item';
      const p = window._fsPath + (window._fsPath==='/'?'':'/') + e.name;
      const left = e.dir ? '<a href="#" onclick="loadFs(\''+p+'\');return false">[dir] '+e.name+'</a>'
                         : '<a href="/api/fs/download?path='+encodeURIComponent(p)+'">'+e.name+'</a>';
      row.setAttribute('draggable','true');
      row.ondragstart=(ev)=>{ ev.dataTransfer.setData('text/plain', p); };
      if(e.dir){
        row.ondragover=(ev)=>{ ev.preventDefault(); };
        row.ondrop=(ev)=>{ ev.preventDefault(); const src=ev.dataTransfer.getData('text/plain'); if(!src||src===p) return; const nm=src.split('/').pop(); const np=p+'/'+nm; fetch('/api/fs/rename',{method:'POST',headers:{'Content-Type':'application/json'},body:JSON.stringify({path:src,newPath:np})}).then(()=>loadFs(window._fsPath)); };
      }
      row.innerHTML='<span class="nm">'+left+'</span><span class="btns"><span class="muted">'+(e.dir?'':e.size)+'</span><button onclick="fsMove(\''+p+'\')">Move</button><button onclick="fsRename(\''+p+'\')">Rename</button><button class="del" onclick="fsDel(\''+p+'\')">Del</button></span>';
      el.appendChild(row);
    });
  }catch(e){ el.innerHTML='<p class="muted">error</p>'; }
}
function fsUp(){ const p=window._fsPath||'/'; if(p==='/') return; const parts=p.split('/'); parts.pop(); loadFs(parts.join('/')||'/'); }
async function fsMove(p){ const name=p.split('/').pop(); const dest=prompt('Move "'+name+'" into folder (e.g. /music):', window._fsPath||'/'); if(!dest) return; const np=(dest.replace(/\/$/,''))+'/'+name; const r=await (await fetch('/api/fs/rename',{method:'POST',headers:{'Content-Type':'application/json'},body:JSON.stringify({path:p,newPath:np})})).json(); if(!r.ok) alert('Move failed'); loadFs(window._fsPath); }
async function fsRename(p){ const np=prompt('Rename / move to (full path):', p); if(!np||np===p) return; const r=await (await fetch('/api/fs/rename',{method:'POST',headers:{'Content-Type':'application/json'},body:JSON.stringify({path:p,newPath:np})})).json(); if(!r.ok) alert('Rename failed'); loadFs(window._fsPath); }
async function fsDel(p){ if(!confirm('Delete '+p+'?')) return; try{ await fetch('/api/fs/delete',{method:'POST',headers:{'Content-Type':'application/json'},body:JSON.stringify({path:p})}); loadFs(window._fsPath); }catch(e){} }
async function fsMkdir(){ const n=prompt('Folder name'); if(!n) return; const p=(window._fsPath||'/')+(window._fsPath==='/'?'':'/')+n; try{ await fetch('/api/fs/mkdir',{method:'POST',headers:{'Content-Type':'application/json'},body:JSON.stringify({path:p})}); loadFs(window._fsPath); }catch(e){} }
async function fsUpload(ev){ ev.preventDefault(); const f=document.getElementById('fsFile').files[0]; if(!f){alert('Pick a file');return false;} const fd=new FormData(); fd.append('file',f); try{ const r=await fetch('/api/fs/upload?path='+encodeURIComponent(window._fsPath||'/'),{method:'POST',body:fd}); const d=await r.json(); if(!d.ok){alert('Upload failed');return false;} flash(); loadFs(window._fsPath); }catch(e){alert('Upload error');} return false; }
async function asLoad(){
  try{
    const d=await (await fetch('/api/assistant')).json();
    window._as=d;
    const st=document.getElementById('asGemStatus');
    if(st) st.textContent = d.geminiConnected?'connected':(d.geminiActive?'active':'idle');
    const el=document.getElementById('asProfiles'); if(!el) return;
    el.innerHTML='';
    const all=[{id:'gemini',name:'Google Gemini',active:(!d.activeId||d.activeId==='gemini')}].concat(d.profiles||[]);
    all.forEach((p,i)=>{
      const row=document.createElement('div'); row.className='item';
      row.innerHTML='<span class="nm">'+p.name+(p.active?' (active)':'')+'</span><span class="btns">'+
        (p.id!=='gemini'?'<button onclick="asEdit('+(i-1)+')">Edit</button><button class="del" onclick="asDel(\''+p.id+'\')">Del</button>':'')+
        '<button onclick="asAct(\''+p.id+'\')">Use</button></span>';
      el.appendChild(row);
    });
  }catch(e){}
}
async function loadAssistant(){ await asLoad(); }
async function asSaveGem(){ const k=document.getElementById('asGemKey').value; if(!k) return; await fetch('/api/assistant',{method:'POST',headers:{'Content-Type':'application/json'},body:JSON.stringify({geminiKey:k})}); document.getElementById('asGemKey').value=''; flash(); }
async function asVerifyGem(){ const k=document.getElementById('asGemKey').value; const r=await (await fetch('/api/assistant/verify',{method:'POST',headers:{'Content-Type':'application/json'},body:JSON.stringify({url:'https://generativelanguage.googleapis.com/v1beta',key:k||((window._as&&window._as.geminiKey)||'')})})).json(); alert('Gemini verify: '+(r.ok?'OK':'FAIL')+' (HTTP '+r.code+')'); }
async function asToggleGem(a){ await fetch('/api/assistant/'+a,{method:'POST'}); flash(); asLoad(); }
// Load the voicebox catalogues: the voices (TTS) and the Whisper models (STT).
async function vbGet(base,what){ const b=(base||'').trim(); if(!b){ alert('URL voicebox mancante'); return null; }
  try{ const r=await (await fetch('/api/assistant/voicebox',{method:'POST',headers:{'Content-Type':'application/json'},body:JSON.stringify({base:b,what:what})})).json(); return r; }catch(e){ alert('Errore: '+e); return null; } }
async function asLoadVoices(){ const r=await vbGet(document.getElementById('asChatUrl').value,'profiles'); const s=document.getElementById('asTtsModel'); if(!s) return; const cur=s.dataset.cur||''; s.innerHTML='';
  let list=(r&&Array.isArray(r))?r:[];
  // The server may have no Voicebox profile: the OpenAI TTS takes the voice "default"
  // or the Kokoro ids 0..10.
  if(!list.length) list=['default','0','1','2','3','4','5','6','7','8','9','10'].map(v=>({id:v,name:v}));
  list.forEach(v=>{ const o=document.createElement('option'); o.value=v.id||v.name; o.textContent=(v.name||v.id)+(v.language?' ('+v.language+')':''); if(o.value===cur) o.selected=true; s.appendChild(o); }); }
async function asLoadSttModels(){ const base=document.getElementById('asChatUrl').value; const r=await vbGet(base,'models'); const s=document.getElementById('asSttModel'); if(!s) return; const cur=s.dataset.cur||''; s.innerHTML='';
  // /v1/models: {"object":"list","data":[{"id":"parakeet-ultra",...}]}
  const arr=(r&&Array.isArray(r.data))?r.data:((Array.isArray(r))?r:[]);
  arr.forEach(m=>{ const v=String(m.id||m.name||''); if(!v) return; const o=document.createElement('option'); o.value=v; o.textContent=(m.name||v); if(o.value===cur) o.selected=true; s.appendChild(o); });
  if(!arr.length) alert('Nessun modello'); }async function asLoadModels(){ const url=document.getElementById('asChatUrl').value; const key=document.getElementById('asChatKey').value; if(!url){alert('Chat URL first');return;} const r=await (await fetch('/api/assistant/models',{method:'POST',headers:{'Content-Type':'application/json'},body:JSON.stringify({url,key})})).json(); const s=document.getElementById('asModel'); s.innerHTML=''; (r||[]).forEach(m=>{const o=document.createElement('option');o.value=m;o.textContent=m;s.appendChild(o);}); if(!r||!r.length) alert('No models returned'); }
function asFormProfile(){ const id=window._asEdit||('p'+Date.now()); return {id,name:document.getElementById('asName').value,chatUrl:document.getElementById('asChatUrl').value,chatKey:document.getElementById('asChatKey').value,model:document.getElementById('asModel').value,sttUrl:'',sttModel:document.getElementById('asSttModel').value,ttsUrl:'',ttsModel:document.getElementById('asTtsModel').value}; }
async function asSaveProfile(){ const p=asFormProfile(); const list=(window._as&&window._as.profiles)||[]; const i=list.findIndex(x=>x.id===p.id); if(i>=0) list[i]=p; else list.push(p); await fetch('/api/assistant',{method:'POST',headers:{'Content-Type':'application/json'},body:JSON.stringify({profiles:list})}); window._asEdit=null; flash(); asLoad(); }
async function asDel(id){ const list=((window._as&&window._as.profiles)||[]).filter(x=>x.id!==id); await fetch('/api/assistant',{method:'POST',headers:{'Content-Type':'application/json'},body:JSON.stringify({profiles:list})}); asLoad(); }
async function asAct(id){ await fetch('/api/assistant',{method:'POST',headers:{'Content-Type':'application/json'},body:JSON.stringify({activeId:id})}); asLoad(); }
function asSetSel(id,val){ const s=document.getElementById(id); if(!s) return; s.innerHTML=''; const o=document.createElement('option'); o.value=val||''; o.textContent=val||'(nessuno)'; s.appendChild(o); s.dataset.cur=val||''; }
function asNewProfile(){ window._asEdit=null; ['asName','asChatUrl','asChatKey'].forEach(i=>{const e=document.getElementById(i); if(e) e.value='';}); asSetSel('asSttModel',''); asSetSel('asTtsModel',''); const m=document.getElementById('asModel'); if(m) m.innerHTML=''; }
function asEdit(i){ const p=((window._as&&window._as.profiles)||[])[i]; if(!p) return; window._asEdit=p.id; document.getElementById('asName').value=p.name||''; document.getElementById('asChatUrl').value=p.chatUrl||''; document.getElementById('asChatKey').value=p.chatKey||''; asSetSel('asSttModel',p.sttModel||''); asSetSel('asTtsModel',p.ttsModel||''); const m=document.getElementById('asModel'); m.innerHTML='<option>'+(p.model||'')+'</option>'; }
async function asVerifyProfile(){ const p=asFormProfile(); const r=await (await fetch('/api/assistant/verify',{method:'POST',headers:{'Content-Type':'application/json'},body:JSON.stringify({url:p.chatUrl,key:p.chatKey})})).json(); alert('Chat verify: '+(r.ok?'OK':'FAIL')+' (HTTP '+r.code+')'); }
async function refreshHdr(){ if(!gLinked) return; try{ const d=await (await fetch('/api/info')).json(); const el=document.getElementById('hdrStatus'); if(el) el.textContent=(d.ip||'-')+'  '+(d.time||'--:--'); if(typeof d.screenOn==='boolean'){ _screenOn=d.screenOn; const b=document.getElementById('btnScreen'); if(b) b.textContent='Schermo: '+(_screenOn?'on':'off'); } }catch(e){} }
let _screenOn=true;

// ---- the link to the device ---------------------------------------------------------
// "Disconnetti" stops every poll: the page asks nothing and the robot is left alone.
// "Riconnetti" (same button) starts again. One page, one switch.
var gLinked = true;
var gLinkTimers = [];
function linkTimers(){
  for (var i=0;i<gLinkTimers.length;i++) clearInterval(gLinkTimers[i]);
  gLinkTimers = [];
  if (!gLinked) return;
  gLinkTimers.push(setInterval(refreshHdr, 5000));
  gLinkTimers.push(setInterval(refreshPlayer, 2000));
}
function setLinked(on){
  gLinked = !!on;
  var b = document.getElementById('btnLink');
  if (b) b.textContent = gLinked ? 'Disconnetti' : 'Riconnetti';
  if (window._st){ clearInterval(window._st); window._st = null; }
  linkTimers();
  var st = document.getElementById('hdrStatus');
  if (!gLinked && st) st.textContent = 'disconnesso';
  if (gLinked){ refreshHdr(); refreshPlayer(); loadInfo(); }
}
linkTimers(); refreshHdr();
// The screen switch: the glass has the same one on the buttons.
function screenToggle(){ const n=!_screenOn; fetch('/api/screen',{method:'POST',headers:{'Content-Type':'application/json'},body:JSON.stringify({on:n})}).then(r=>r.json()).then(d=>{ _screenOn=!!d.on; const b=document.getElementById('btnScreen'); if(b) b.textContent='Schermo: '+(_screenOn?'on':'off'); }).catch(()=>{}); }

// =====================================================================================
// Connettivita': Wi-Fi (informativo + reti salvate) e BLE (scansione, servizi).
// =====================================================================================
const BLE_SVC='0000FFE0-0000-1000-8000-00805F9B34FB';
const BLE_CHR='0000FFE1-0000-1000-8000-00805F9B34FB';
function row(k,v){ return '<div class="row"><span>'+k+'</span><span>'+(v==null?'-':v)+'</span></div>'; }
async function loadConn(){
  await loadBle();
  await loadStream();
  const s=await (await fetch('/api/net')).json();
  const el=document.getElementById('wifiState'); if(el) el.textContent=s.state||'idle';
  document.getElementById('wifiCount').textContent=(s.ssid?('ssid '+(s.ssid||'-')+'  '+(s.ip||'no ip')+'  '+(s.rssi||0)+' dBm'):'nessuna rete configurata');
  loadSaved();
}
let wifiEditOld='';
function wifiEditReset(){
  wifiEditOld='';
  ['wifiSsid','wifiPass'].forEach(function(id){ const e=document.getElementById(id); if(e) e.value=''; });
  const keep=document.getElementById('wifiKeepPass'); if(keep) keep.checked=false;
  const msg=document.getElementById('wifiMsg'); if(msg) msg.textContent='';
}
function wifiPick(ssid,open){
  wifiEditOld='';
  document.getElementById('wifiSsid').value=ssid||'';
  document.getElementById('wifiPass').value='';
  document.getElementById('wifiKeepPass').checked=false;
  const msg=document.getElementById('wifiMsg');
  if(open) wifiSave(true); else if(msg) msg.textContent='Inserisci la password e premi Salva e connetti';
}
function wifiEdit(ssid,hasPassword){
  wifiEditOld=ssid||'';
  document.getElementById('wifiSsid').value=ssid||'';
  document.getElementById('wifiPass').value='';
  document.getElementById('wifiKeepPass').checked=!!hasPassword;
  const msg=document.getElementById('wifiMsg'); if(msg) msg.textContent='Modifica: '+ssid;
}
async function wifiSave(connect){
  const msg=document.getElementById('wifiMsg');
  const ssid=document.getElementById('wifiSsid').value.trim();
  const pass=document.getElementById('wifiPass').value;
  const keep=document.getElementById('wifiKeepPass').checked;
  if(!ssid){ if(msg) msg.textContent='serve un SSID'; return; }
  msg.textContent='salvo...';
  try{
    const body={ssid:ssid,oldSsid:wifiEditOld,pass:pass,keepPassword:keep};
    let r;
    if(connect && !(keep && !pass)){
      r=await fetch('/api/wifi/connect',{method:'POST',headers:{'Content-Type':'application/json'},body:JSON.stringify({ssid:ssid,pass:pass})});
    }else{
      r=await fetch('/api/wifi/save',{method:'POST',headers:{'Content-Type':'application/json'},body:JSON.stringify(body)});
    }
    const j=await r.json();
    if(!j.ok){ msg.textContent='errore: '+(j.error||'?'); return; }
    wifiEditReset(); msg.textContent=connect?'salvata e connessione avviata':'salvata';
    loadConn();
  }catch(e){ msg.textContent='errore di rete'; }
}
async function wifiScan(){
  const el=document.getElementById('wifiList'); el.innerHTML='<p class="muted">scansione...</p>';
  await fetch('/api/wifi/scan',{method:'POST'});
  let tries=0;
  const iv=setInterval(async()=>{
    tries++;
    const r=await (await fetch('/api/wifi/scan')).json();
    if(r.done||tries>25){
      clearInterval(iv);
      const list=r.nets||[];
      el.innerHTML='';
      if(!list.length){ const p=document.createElement('p'); p.className='muted'; p.textContent='nessuna rete trovata'; el.appendChild(p); return; }
      list.forEach(function(n){
        const row=document.createElement('div'); row.className='row'; row.style.cursor='pointer';
        const name=document.createElement('span'); name.textContent=n.ssid||'';
        const signal=document.createElement('span'); signal.textContent=(n.rssi||0)+' dBm'+(n.open?'':' 🔒');
        row.appendChild(name); row.appendChild(signal);
        row.onclick=function(){wifiPick(n.ssid||'',!!n.open);};
        el.appendChild(row);
      });
    } else el.innerHTML='<p class="muted">scansione... ('+tries+')</p>';
  },1000);
}
async function loadSaved(){
  const r=await (await fetch('/api/wifi/saved')).json();
  const el=document.getElementById('savedList');
  const list=r.list||[];
  el.innerHTML='';
  const title=document.createElement('label'); title.textContent='Reti salvate'; el.appendChild(title);
  if(!list.length){ const p=document.createElement('p'); p.className='muted'; p.textContent='nessuna rete salvata'; el.appendChild(p); return; }
  list.forEach(function(n){
    const row=document.createElement('div'); row.className='row';
    const name=document.createElement('span'); name.textContent=(n.ssid||'?')+(n.active?' (in uso)':'')+(n.hasPassword?'':' (aperta)');
    const btns=document.createElement('span');
    const edit=document.createElement('button'); edit.textContent='Modifica'; edit.onclick=function(){wifiEdit(n.ssid||'',!!n.hasPassword);};
    const del=document.createElement('button'); del.className='del'; del.textContent='Elimina'; del.onclick=function(){wifiForget(n.ssid||'');};
    btns.appendChild(edit); btns.appendChild(del); row.appendChild(name); row.appendChild(btns); el.appendChild(row);
  });
}
async function wifiForget(ssid){
  if(!ssid || !confirm('Eliminare la rete salvata '+ssid+'?')) return;
  const msg=document.getElementById('wifiMsg');
  try{
    const r=await fetch('/api/wifi/forget?ssid='+encodeURIComponent(ssid),{method:'POST'});
    const j=await r.json();
    if(!j.ok){ if(msg) msg.textContent='errore: '+(j.error||'?'); return; }
    if(wifiEditOld===ssid) wifiEditReset();
    loadConn();
  }catch(e){ if(msg) msg.textContent='errore di rete'; }
}
async function bleToggle(){
  let r={};
  try { r=await (await fetch('/api/ble/toggle',{method:'POST'})).json(); } catch(e){ alert('BLE: dispositivo non raggiungibile'); return; }
  if(r.started){ flash('BLE attivo'); }
  else if(r.error){ alert('BLE: '+r.error+'. Nessun riavvio eseguito.'); }
  else if(!r.ok){ alert('BLE: '+(r.error||'non disponibile')); }
  try { await loadBle(); } catch(e){}
}
async function loadBle(){
  const d=await (await fetch('/api/ble')).json();
  document.getElementById('bleState').textContent=d.state||'off';
  const b=document.getElementById('btnBle');
  if(b) b.textContent=d.started?'Disattiva BLE':'Attiva BLE';
  document.getElementById('bleInfo').innerHTML=
    '<div class="kpi"><span>MAC</span><b style="font-size:13px">'+(d.mac||'-')+'</b></div>'+
    '<div class="kpi"><span>Heap libero</span><b style="font-size:13px">'+((d.heap||0)/1024).toFixed(1)+' KB</b></div>'+
    '<div class="kpi"><span>Dopo init</span><b style="font-size:13px">'+((d.heapAfter||0)/1024).toFixed(1)+' KB</b></div>';
}
async function bleScan(){
  const el=document.getElementById('bleList'); el.innerHTML='<p class="muted">scansione... (5 s)</p>';
  let sr={};
  try { sr=await (await fetch('/api/ble/scan',{method:'POST'})).json(); } catch(e){ el.innerHTML='<p class="muted">errore di rete</p>'; return; }
  if(!sr.ok){ el.innerHTML='<p class="muted">'+((sr&&sr.error)||'BLE non disponibile')+'</p>'; return; }
  let tries=0;
  const iv=setInterval(async()=>{
    tries++;
    const d=await (await fetch('/api/ble')).json();
    if(d.scanBusy&&tries<20) return;
    clearInterval(iv);
    const list=d.nets||[];
    el.innerHTML=list.length?list.map(n=>'<div class="row"><span>'+bleEsc(n.name||'?')+'<br><span class="muted">'+bleEsc(n.addr)+(n.uuid?' · 0x'+n.uuid.toString(16).padStart(4,'0'):'')+'</span></span><span>'+(n.rssi||0)+' dBm '+(n.connectable?'<button onclick="bleInspect(\''+bleEsc(n.addr)+'\')">servizi</button>':'<span class="muted" title="questa periferica non accetta connessioni">n/c</span>')+'</span></div>').join(''):'<p class="muted">nessun dispositivo</p>';
  },1000);
}
function bleEsc(s){ return String(s==null?'':s).replace(/[&<>"']/g, c=>({'&':'&amp;','<':'&lt;','>':'&gt;','"':'&quot;',"'":'&#39;'}[c])); }
async function bleInspect(addr){
  try {
    const r=await (await fetch('/api/ble/inspect',{method:'POST',headers:{'Content-Type':'application/json'},body:JSON.stringify({addr:addr})})).json();
    alert('Servizi di '+addr+':\n\n'+(r.services||r.error||'?'));
  } catch(e) { alert('Servizi di '+addr+': risposta non valida'); }
}
async function loadStream(){
  const d=await (await fetch('/api/stream')).json();
  document.getElementById('streamInfo').innerHTML=
    '<div class="kpi"><span>Stato</span><b style="font-size:13px">'+d.state+'</b></div>'+
    '<div class="kpi"><span>FPS</span><b style="font-size:13px">'+(d.fps||0)+'</b></div>'+
    '<div class="kpi"><span>Risoluzione</span><b style="font-size:13px">'+(d.w||0)+'x'+(d.h||0)+'</b></div>'+
    '<div class="kpi"><span>Frame</span><b style="font-size:13px">'+(d.frames||0)+'</b></div>'+
    '<div class="kpi"><span>MB</span><b style="font-size:13px">'+((d.bytes||0)/1048576).toFixed(1)+'</b></div>'+
    '<div class="kpi"><span>Audio</span><b style="font-size:13px">'+(d.audio?'on':'off')+'</b></div>';
}
async function streamOpen(){ const u=document.getElementById('streamUrl').value; if(!u) return; const r=await (await fetch('/api/stream/open',{method:'POST',headers:{'Content-Type':'application/json'},body:JSON.stringify({url:u})})).json(); if(!r.ok) alert('Stream: '+(r.error||'errore')); loadStream(); }
async function streamClose(){ await fetch('/api/stream/close',{method:'POST'}); loadStream(); }
async function streamAudio(){ const u=document.getElementById('audioUrl').value; await fetch('/api/stream/audio',{method:'POST',headers:{'Content-Type':'application/json'},body:JSON.stringify({url:u})}); loadStream(); }
async function streamAudioClose(){ await fetch('/api/stream/audio',{method:'POST',headers:{'Content-Type':'application/json'},body:JSON.stringify({url:'-'})}); loadStream(); }
// ---- the text chat: the reply comes from the device, in the background ----------
function chatAdd(who,text,sayable){ const el=document.getElementById('chatLog'); if(!el) return; const d=document.createElement('div'); d.className='msg '+(who==='me'?'me':'bot'); d.textContent=text; if(sayable){ const b=document.createElement('button'); b.className='say'; b.title='Ascolta questa risposta'; b.textContent='🔊'; b.onclick=()=>ttsSay(text); d.appendChild(b); } el.appendChild(d); el.scrollTop=el.scrollHeight; }
// Reads one answer out loud with the Voicebox voice (the icon on the bubble).
async function ttsSay(t){ const st=document.getElementById('ttsStatus'); if(st) st.textContent='genero la voce...'; try{ const r=await (await fetch('/api/voice/tts?text='+encodeURIComponent(t))).json(); if(!r||!r.ok){ if(st) st.textContent='errore: '+((r&&r.error)||'?'); return; } for(let i=0;i<130;i++){ await new Promise(res=>setTimeout(res,1000)); const s=await (await fetch('/api/voice/status')).json(); if(!s.busy){ if(st) st.textContent = s.ok ? 'in riproduzione' : ('errore: '+(s.error||'?')); return; } if(i%6===0&&st) st.textContent='attendo il modello...'; } if(st) st.textContent='timeout'; }catch(e){ if(st) st.textContent='errore di rete'; } }
// Records 4 s and transcribes them: the heard text goes into the composer.
async function sttRecord(){ const st=document.getElementById('ttsStatus'); if(st) st.textContent='registro 4 s...'; try{ const r=await (await fetch('/api/voice/stt')).json(); if(!r||!r.ok){ if(st) st.textContent='errore: '+((r&&r.error)||'?'); return; } for(let i=0;i<20;i++){ await new Promise(res=>setTimeout(res,700)); const s=await (await fetch('/api/voice/status')).json(); if(!s.busy){ if(s.ok&&s.stt){ if(st) st.textContent='trascrizione pronta'; chatAdd('me',s.stt); const ci=document.getElementById('chatText'); if(ci){ ci.value=s.stt; ci.focus(); } } else { if(st) st.textContent='errore: '+(s.error||'?'); } return; } if(st) st.textContent='registrazione '+(i+1)+'/12...'; } if(st) st.textContent='timeout'; }catch(e){ if(st) st.textContent='errore di rete'; } }
async function chatRefresh(){ try{ const s=await (await fetch('/api/chat/status')).json(); const p=document.getElementById('chatProfile'); if(p) p.textContent=s.assistant||'-'; }catch(e){} }
async function chatSend(){
  const t=document.getElementById('chatText').value.trim(); if(!t) return;
  chatAdd('me',t); document.getElementById('chatText').value='';
  chatAdd('bot','...');
  const log=document.getElementById('chatLog'); const pending=log.lastChild;
  try{
    const r=await (await fetch('/api/chat?text='+encodeURIComponent(t))).json();
    if(!r||!r.ok){ pending.textContent='errore: '+((r&&r.error)||'invio rifiutato'); return; }
    for(let i=0;i<150;i++){
      await new Promise(res=>setTimeout(res,700));
      const s=await (await fetch('/api/chat/status')).json();
      if(!s.busy){ pending.textContent = s.ok ? (s.reply||'(vuota)') : ('errore: '+(s.error||'?')); if(s.ok&&s.reply){ const b=document.createElement('button'); b.className='say'; b.title='Ascolta questa risposta'; b.textContent='🔊'; b.onclick=()=>ttsSay(s.reply); pending.appendChild(b); } return; }
    }
    pending.textContent='timeout: nessun risposta';
  }catch(e){ pending.textContent='errore di rete'; }
}
// TTS test: the device speaks the text with the Voicebox voice of the active profile.
async function ttsSpeak(){
  const t=(document.getElementById('ttsText').value||'Ciao, sono il robot ESP32').trim();
  const st=document.getElementById('ttsStatus'); if(st) st.textContent='...';
  try{
    const r=await (await fetch('/api/voice/tts?text='+encodeURIComponent(t))).json();
    if(!r||!r.ok){ if(st) st.textContent='errore: '+((r&&r.error)||'invio'); return; }
    for(let i=0;i<130;i++){
      await new Promise(res=>setTimeout(res,1000));
      const s=await (await fetch('/api/voice/status')).json();
      if(!s.busy){ if(st) st.textContent = s.ok ? 'in riproduzione' : ('errore: '+(s.error||'?')); return; }
      if(i%6===0 && st) st.textContent='attendo il modello...';
    }
    if(st) st.textContent='timeout';
  }catch(e){ if(st) st.textContent='errore di rete'; }
}function chatClear(){ const el=document.getElementById('chatLog'); if(el) el.innerHTML=''; }function rebootDevice(){
  if(!confirm('Riavviare il robot?')) return;
  setLinked(false);
  const st = document.getElementById('hdrStatus');
  if (st) st.textContent = 'riavvio...';
  fetch('/api/reboot',{method:'POST'}).catch(()=>{});
  // Reconnect by itself: every 5 s the page asks /api/info until the robot answers
  // again (2 minutes at most), then it reconnects and reloads the data.
  let tries = 0;
  const t = setInterval(async () => {
    tries++;
    try {
      const r = await fetch('/api/info', { cache: 'no-store' });
      if (r.ok) {
        clearInterval(t);
        if (st) st.textContent = 'riconnesso';
        setLinked(true);
        load(); loadInfo();
        const act = document.querySelector('nav button.active');
        if (act) showTab(act.id.replace('tab-',''));
      }
    } catch (e) {}
    if (tries > 36) { clearInterval(t); if (st) st.textContent = 'offline: premi Riconnetti'; }
  }, 5000);
}
mp3VolLoad();
load();
if(location.search.indexOf('tools')>=0) showTab('tools');
else showTab('info');
</script>
</body>
</html>
)rawliteral";
// -------------------------------------------------------------------------------------
// /control: the remote control page. A live (1 fps) preview of the glass, the three
// on-glass keys, the two physical side buttons and a tap that goes to the device as a
// real touch. It starts DISCONNECTED: nothing is polled until Start, and Stop freezes
// the preview, so the device is not loaded while the page is left open.
const char kControlPage[] = R"CTRLPAGE_7f3(
<!doctype html>
<html lang="it">
<head>
<meta charset="utf-8">
<meta name="viewport" content="width=device-width,initial-scale=1">
<title>Voki &mdash; controllo remoto</title>
<link rel="icon" href="data:,">
<style>
:root{--bg:#0b0f14;--card:#121924;--line:#1e2b3a;--ink:#e8f1ff;--muted:#7d8fa6;--cyan:#41e6c3;--amber:#ffb84d}
*{box-sizing:border-box}
body{margin:0;font:14px/1.45 system-ui,"Segoe UI",Roboto,sans-serif;background:radial-gradient(1200px 600px at 70% -10%,#132033,#0b0f14 60%);color:var(--ink);min-height:100vh}
header{display:flex;flex-wrap:wrap;gap:10px;align-items:center;padding:14px 18px;border-bottom:1px solid var(--line);background:#0d131ccc;position:sticky;top:0;z-index:5}
h1{font-size:15px;letter-spacing:.12em;text-transform:uppercase;margin:0;color:var(--cyan);font-weight:700}
.pill{padding:4px 10px;border-radius:999px;font-size:12px;border:1px solid var(--line);color:var(--muted)}
.pill.on{color:#062018;background:var(--cyan);border-color:var(--cyan);font-weight:600}
.pill.err{color:#2b0b0b;background:var(--amber);border-color:var(--amber);font-weight:600}
button{font:inherit;cursor:pointer;border-radius:10px;border:1px solid var(--line);background:#16202d;color:var(--ink);padding:8px 14px;transition:border-color .15s,transform .05s}
button:hover:enabled{border-color:#2b4a63}
button:active:enabled{transform:translateY(1px)}
button:disabled{opacity:.4;cursor:not-allowed}
#start{background:var(--cyan);color:#05221c;border-color:var(--cyan);font-weight:700}
#stop{background:#2a1620;border-color:#43202f}
select{font:inherit;background:#16202d;color:var(--ink);border:1px solid var(--line);border-radius:8px;padding:5px 8px}
main{display:grid;grid-template-columns:auto 1fr;gap:22px;padding:20px;align-items:start}
.stage{display:flex;gap:14px;align-items:flex-start}
.frame{padding:10px;border-radius:22px;background:linear-gradient(160deg,#1a2736,#0d131c);border:1px solid var(--line);box-shadow:0 18px 50px #0008}
canvas{display:block;width:276px;height:336px;border-radius:14px;background:#000;image-rendering:pixelated;cursor:crosshair;touch-action:manipulation}
.side{display:flex;flex-direction:column;gap:8px;min-width:126px}
.side b{font-size:11px;color:var(--muted);letter-spacing:.08em;text-transform:uppercase;margin:6px 0 2px}
.glass{display:flex;gap:8px}
.glass button{flex:1;height:46px;font-size:17px;padding:0}
.panel{background:var(--card);border:1px solid var(--line);border-radius:16px;padding:14px 16px;max-width:520px}
.panel h2{margin:0 0 8px;font-size:12px;letter-spacing:.1em;text-transform:uppercase;color:var(--muted)}
dl{display:grid;grid-template-columns:auto 1fr;gap:4px 14px;margin:0;font-variant-numeric:tabular-nums}
dt{color:var(--muted)}
dd{margin:0;text-align:right}
small{color:var(--muted)}
@media (max-width:760px){main{grid-template-columns:1fr}.stage{flex-direction:column;align-items:center}.side{flex-direction:row;flex-wrap:wrap;min-width:0}.panel{max-width:none}}
</style>
</head>
<body>
<header>
  <h1>Controllo remoto</h1>
  <span id="link" class="pill">disconnesso</span>
  <button id="start">Start</button>
  <button id="stop" disabled>Stop</button>
  <span style="margin-left:auto;display:flex;gap:8px;align-items:center">
    <small>qualit&agrave;</small>
    <select id="q">
      <option value="6">minima &middot; 61 px</option>
      <option value="4" selected>bassa &middot; 92 px</option>
      <option value="3">media &middot; 122 px</option>
      <option value="2">alta &middot; 184 px</option>
    </select>
    <span id="fps" class="pill">&mdash;</span>
  </span>
</header>
<main>
  <section class="stage">
    <div class="frame"><canvas id="screen" width="368" height="448"></canvas></div>
    <div class="side">
      <b>Tasti fisici</b>
      <button data-side="boot" data-kind="short">BOOT</button>
      <button data-side="boot" data-kind="long">BOOT lungo</button>
      <button data-side="pwr" data-kind="short">PWR</button>
      <button data-side="pwr" data-kind="long">PWR lungo</button>
      <b>Tasti touch</b>
      <div class="glass">
        <button data-key="left" title="precedente">&#9664;</button>
        <button data-key="ok" title="conferma">OK</button>
        <button data-key="right" title="successivo">&#9654;</button>
      </div>
    </div>
  </section>
  <section class="panel">
    <h2>Dispositivo</h2>
    <dl>
      <dt>Stato</dt><dd id="i-state">&mdash;</dd>
      <dt>Uptime</dt><dd id="i-up">&mdash;</dd>
      <dt>Heap</dt><dd id="i-heap">&mdash;</dd>
      <dt>Rete</dt><dd id="i-net">&mdash;</dd>
      <dt>Ora</dt><dd id="i-time">&mdash;</dd>
      <dt>Ultimo frame</dt><dd id="i-frame">&mdash;</dd>
    </dl>
    <p><small>Il tap sullo schermo diventa un tocco reale (face units). I tasti touch sono i tre tasti di vetro; quelli fisici sono BOOT e PWR, brevi o lunghi.</small></p>
  </section>
</main>
<script>
(function(){
  var cv=document.getElementById('screen'), ctx=cv.getContext('2d');
  var linkEl=document.getElementById('link'), fpsEl=document.getElementById('fps');
  var bStart=document.getElementById('start'), bStop=document.getElementById('stop');
  var qSel=document.getElementById('q'), frameEl=document.getElementById('i-frame');
  var CW=368, CH=448, FUPX=2.875, FUY=129;
  var running=false, timer=0, busy=false, frames=0, fpsT0=0, errs=0;
  var tmp=document.createElement('canvas');
  var ctrls=document.querySelectorAll('button[data-side],button[data-key]');

  function setLink(cls,txt){ linkEl.className='pill '+(cls||''); linkEl.textContent=txt; }
  function ui(on){
    running=on;
    bStart.disabled=on; bStop.disabled=!on; qSel.disabled=on;
    for(var i=0;i<ctrls.length;i++) ctrls[i].disabled=!on;
    if(!on){ clearTimeout(timer); timer=0; setLink('','disconnesso'); fpsEl.innerHTML='&mdash;'; }
  }
  function api(url,opt){
    return fetch(url,Object.assign({cache:'no-store'},opt||{}))
      .then(function(r){ return r.json(); }).catch(function(){ return null; });
  }
  function tap(fx,fy){
    return api('/api/input/tap?x='+fx.toFixed(1)+'&y='+fy.toFixed(1),{method:'POST'});
  }

  function grabFrame(){
    var t0=performance.now();
    return fetch('/api/screen.vlq?step='+qSel.value+'&t='+Date.now(),{cache:'no-store'})
      .then(function(r){ if(!r.ok) throw new Error('http '+r.status); return r.arrayBuffer(); })
      .then(function(buf){
        var b=new Uint8Array(buf), dv=new DataView(buf);
        var off=dv.getUint32(10,true), w=dv.getInt32(18,true), h=dv.getInt32(22,true);
        var pitch=(w*3+3)&~3;
        tmp.width=w; tmp.height=h;
        var tctx=tmp.getContext('2d');
        var img=tctx.createImageData(w,h), d=img.data;
        for(var y=0;y<h;y++){
          var s0=off+(h-1-y)*pitch;
          for(var x=0;x<w;x++){
            var s=s0+x*3, o=(y*w+x)*4;
            d[o]=b[s+2]; d[o+1]=b[s+1]; d[o+2]=b[s]; d[o+3]=255;
          }
        }
        tctx.putImageData(img,0,0);
        ctx.imageSmoothingEnabled=false;
        ctx.drawImage(tmp,0,0,CW,CH);
        frames++; errs=0;
        frameEl.textContent=Math.round(performance.now()-t0)+' ms · '+w+'×'+h;
        if(running){
          setLink('on','connesso');
          var now=performance.now();
          if(!fpsT0) fpsT0=now;
          if(now-fpsT0>=2000){ fpsEl.textContent=(frames*1000/(now-fpsT0)).toFixed(1)+' fps'; frames=0; fpsT0=now; }
        }
      });
  }

  function infoOnce(){
    return fetch('/api/info',{cache:'no-store'}).then(function(r){ return r.json(); }).then(function(d){
      if(!running||!d) return;
      var g=function(id){ return document.getElementById(id); };
      g('i-state').textContent='attivo';
      var up=d.uptime||0;
      g('i-up').textContent=Math.floor(up/60)+'m '+String(up%60).padStart(2,'0')+'s';
      g('i-heap').textContent=(d.heapKb!==undefined?d.heapKb:'?')+' KB / min '+(d.heapMinKb!==undefined?d.heapMinKb:'?');
      g('i-net').textContent=(d.netOk?'':'no ')+(d.ssid||'?')+' '+(d.rssi||0)+' dBm';
      g('i-time').textContent=(d.rtcValid?'':'~')+(d.time||'--:--');
    }).catch(function(){});
  }

  // One request at a time: the device serves a single socket, and two parallel polls
  // (frame + info) were enough to make one of them time out.
  var tick=0;
  function loop(){
    if(!running||busy) return;
    busy=true;
    grabFrame().then(function(){
      tick++;
      if(tick%6===0) return infoOnce();
    }).catch(function(){
      errs++;
      if(running) setLink('err', errs>2?'rete assente':'errore');
    }).then(function(){
      busy=false;
      if(running) timer=setTimeout(loop, errs>2?1500:150);
    });
  }
  bStart.onclick=function(){ ui(true); frames=0; fpsT0=0; errs=0; busy=false; tick=0; loop(); };
  bStop.onclick=function(){ ui(false); };

  cv.addEventListener('pointerdown',function(e){
    if(!running) return;
    var r=cv.getBoundingClientRect();
    var px=(e.clientX-r.left)*(CW/r.width);
    var py=(e.clientY-r.top)*(CH/r.height);
    tap(px/FUPX,(py-FUY)/FUPX);
  });

  for(var i=0;i<ctrls.length;i++){
    (function(b){
      if(b.dataset.key){
        var k=b.dataset.key;
        var fx=k==='left'?61:(k==='right'?307:184);
        b.onclick=function(){ tap(fx/FUPX,(417-FUY)/FUPX); };
      }else{
        b.onclick=function(){
          api('/api/input/button?btn='+b.dataset.side+'&kind='+b.dataset.kind,{method:'POST'});
        };
      }
    })(ctrls[i]);
  }

  ui(false);
})();
</script>
</body>
</html>
)CTRLPAGE_7f3";

// -------------------------------------------------------------------------------------
// /faces: the expression table rendered in the browser. The data is baked here from
// Expressions.cpp (the ids, the eye parameters, the lids, the mouth, the decorations):
// one source of truth, and no heap on the device to serve it.
const char kFacesPage[] = R"FACESPAGE_9a2(
<!doctype html>
<html lang="it">
<head>
<meta charset="utf-8">
<meta name="viewport" content="width=device-width,initial-scale=1">
<title>Voki &mdash; volti</title>
<link rel="icon" href="data:,">
<style>
:root{--bg:#0b0f14;--card:#121924;--line:#1e2b3a;--ink:#e8f1ff;--muted:#7d8fa6;--cyan:#41e6c3}
*{box-sizing:border-box}
body{margin:0;font:14px/1.45 system-ui,"Segoe UI",Roboto,sans-serif;background:radial-gradient(1200px 600px at 70% -10%,#132033,#0b0f14 60%);color:var(--ink);min-height:100vh}
header{display:flex;gap:10px;align-items:center;padding:14px 18px;border-bottom:1px solid var(--line);background:#0d131ccc;position:sticky;top:0;z-index:5}
h1{font-size:15px;letter-spacing:.12em;text-transform:uppercase;margin:0;color:var(--cyan)}
a{color:var(--cyan);text-decoration:none;font-size:13px}
main{display:grid;grid-template-columns:320px 1fr;gap:20px;padding:18px}
.list{background:var(--card);border:1px solid var(--line);border-radius:16px;padding:8px;max-height:calc(100vh - 110px);overflow:auto}
.grp{font-size:11px;letter-spacing:.1em;text-transform:uppercase;color:var(--muted);margin:10px 8px 4px}
.item{padding:7px 10px;border-radius:9px;cursor:pointer;display:flex;justify-content:space-between;gap:8px}
.item:hover{background:#1a2434}
.item.on{background:#1d3a5c;color:#fff}
.item small{color:var(--muted)}
.stage{display:flex;flex-direction:column;gap:12px;align-items:flex-start}
.frame{padding:10px;border-radius:22px;background:linear-gradient(160deg,#1a2736,#0d131c);border:1px solid var(--line);box-shadow:0 18px 50px #0008}
canvas{display:block;border-radius:14px;background:#04070a}
.meta{background:var(--card);border:1px solid var(--line);border-radius:16px;padding:12px 16px;max-width:520px}
.meta b{color:var(--cyan)}
.row{display:flex;gap:10px;align-items:center;flex-wrap:wrap}
button{font:inherit;cursor:pointer;border-radius:9px;border:1px solid var(--line);background:#16202d;color:var(--ink);padding:7px 12px}
button:hover{border-color:#2b4a63}
select{font:inherit;background:#16202d;color:var(--ink);border:1px solid var(--line);border-radius:8px;padding:5px 8px}
@media (max-width:860px){main{grid-template-columns:1fr}.list{max-height:260px}canvas{width:100%!important;height:auto!important}}
</style>
</head>
<body>
<header><h1>Volti</h1><span class="muted" id="count"></span><span style="margin-left:auto"><a href="/">&larr; pannello</a></span></header>
<main>
  <div class="list" id="list"></div>
  <div class="stage">
    <div class="frame"><canvas id="cv" width="368" height="448"></canvas></div>
    <div class="meta">
      <div class="row"><b id="fName">-</b><span class="muted" id="fMood"></span>
        <span style="margin-left:auto" class="row">
          <select id="speed"><option value="1">1x</option><option value="0.5">0.5x</option><option value="2">2x</option></select>
          <button id="btnPlay">Pausa</button>
          <button id="btnBlink">Batti</button>
        </span>
      </div>
      <div class="muted" id="fInfo" style="margin-top:6px"></div>
    </div>
  </div>
</main>
<script>
var FACES=[{"id":"EX_NORMAL","n":"Normal","m":"NORMAL","e":[[0,0,34,36,4,4,0,0,0,0,0,0,0,1,0,0],[0,0,34,36,4,4,0,0,0,0,0,0,0,1,0,0]],"mo":[0,0,0,0,0],"k":["SHAPE","SHAPE"],"d":[],"w":["BREATHE",0.035,0.25]},{"id":"EX_CURIOUS","n":"Curious","m":"NORMAL","e":[[0.0,-3.0,36.0,40.0,3.6,3.6,0.0,0.0,0.0,0.0,0.0,0.0,0,1,0,0],[-1.0,2.0,30.0,30.0,3.6,3.6,0.1,-6.0,0.0,0.05,0.0,0.0,0,1,0,0]],"mo":[0,0,0,0,0],"k":["SHAPE","SHAPE"],"d":[],"w":["BREATHE",0.03,0.4]},{"id":"EX_FOCUSED","n":"Focused","m":"NORMAL","e":[[-1.0,1.0,36.0,26.0,5.0,5.0,0.16,7.0,0.0,0.12,0.0,0.0,0,1,0,0],[-1.0,1.0,36.0,26.0,5.0,5.0,0.16,7.0,0.0,0.12,0.0,0.0,0,1,0,0]],"mo":[0,0,0,0,0],"k":["SHAPE","SHAPE"],"d":[],"w":["NONE",0.0,0.0]},{"id":"EX_SKEPTIC","n":"Skeptic","m":"NORMAL","e":[[0.0,3.0,34.0,26.0,4.5,4.0,0.38,4.0,0.0,0.05,0.0,0.0,0,1,0,0],[0.0,-4.0,34.0,38.0,4.0,4.0,0.0,0.0,0.0,0.08,0.0,0.0,0,1,0,0]],"mo":[0,0,0,0,0],"k":["SHAPE","SHAPE"],"d":[],"w":["NONE",0.0,0.0]},{"id":"EX_SUSPICIOUS","n":"Suspicious","m":"NORMAL","e":[[0.0,0.0,36.0,16.0,6.0,6.0,0.2,5.0,0.0,0.18,0.0,0.0,0,1,0,0],[0.0,0.0,36.0,20.0,6.0,6.0,0.22,5.0,0.0,0.18,0.0,0.0,0,1,0,0]],"mo":[0,0,0,0,0],"k":["SHAPE","SHAPE"],"d":[],"w":["SWAY",5.0,0.35]},{"id":"EX_SQUINT","n":"Squint","m":"NORMAL","e":[[0.0,0.0,38.0,14.0,7.0,7.0,0.12,0.0,0.0,0.12,0.0,0.0,0,1,0,0],[0.0,0.0,38.0,14.0,7.0,7.0,0.12,0.0,0.0,0.12,0.0,0.0,0,1,0,0]],"mo":[0,0,0,0,0],"k":["SHAPE","SHAPE"],"d":[],"w":["NONE",0.0,0.0]},{"id":"EX_UNIMPRESSED","n":"Unimpressed","m":"NORMAL","e":[[0.0,-4.0,34.0,32.0,4.0,4.0,0.48,0.0,0.0,0.0,0.0,0.0,0,1,0,0],[0.0,-4.0,34.0,32.0,4.0,4.0,0.48,0.0,0.0,0.0,0.0,0.0,0,1,0,0]],"mo":[0,0,0,0,0],"k":["SHAPE","SHAPE"],"d":[],"w":["NONE",0.0,0.0]},{"id":"EX_BORED","n":"Bored","m":"NORMAL","e":[[0.0,-2.0,34.0,32.0,4.0,3.2,0.55,-3.0,0.05,0.0,0.0,0.0,0,1,0,0],[0.0,-2.0,34.0,32.0,4.0,3.2,0.55,-3.0,0.05,0.0,0.0,0.0,0,1,0,0]],"mo":[0,0,0,0,0],"k":["SHAPE","SHAPE"],"d":[],"w":["SWAY",3.0,0.12]},{"id":"EX_CONFUSED","n":"Confused","m":"NORMAL","e":[[0.0,-2.0,30.0,36.0,3.4,3.4,0.05,0.0,0.0,0.0,0.0,0.0,0,1,0,0],[0.0,3.0,34.0,24.0,4.0,4.0,0.22,-10.0,0.0,0.06,0.0,0.0,0,1,0,0]],"mo":[0,0,0,0,0],"k":["SHAPE","SHAPE"],"d":["QUESTION"],"w":["SWAY",2.0,0.5]},{"id":"EX_ATTENTIVE","n":"Attentive","m":"NORMAL","e":[[0.0,-2.0,32.0,40.0,3.6,3.6,0.0,0.0,0.0,0.0,0.0,0.0,0,1,0,0],[0.0,-2.0,32.0,40.0,3.6,3.6,0.0,0.0,0.0,0.0,0.0,0.0,0,1,0,0]],"mo":[10.0,0.0,0.0,22.0,3.0],"k":["SHAPE","SHAPE"],"d":["DOTS"],"w":["NONE",0.0,0.0]},{"id":"EX_LISTENING","n":"Listening","m":"NORMAL","e":[[0.0,-3.0,34.0,38.0,3.8,3.8,0.0,0.0,0.0,0.05,0.0,0.0,0,1,0,0],[0.0,0.0,34.0,34.0,3.8,3.8,0.05,0.0,0.0,0.05,0.0,0.0,0,1,0,0]],"mo":[0,0,0,0,0],"k":["SHAPE","SHAPE"],"d":["WAVES"],"w":["NONE",0.0,0.0]},{"id":"EX_DETERMINED","n":"Determined","m":"NORMAL","e":[[0.0,1.0,36.0,28.0,5.0,5.0,0.28,12.0,0.0,0.14,0.0,0.1,0,1,0,0],[0.0,1.0,36.0,28.0,5.0,5.0,0.28,12.0,0.0,0.14,0.0,0.1,0,1,0,0]],"mo":[14.0,-1.0,0.0,22.0,0],"k":["SHAPE","SHAPE"],"d":[],"w":["NONE",0.0,0.0]},{"id":"EX_HAPPY","n":"Happy","m":"HAPPY","e":[[0.0,-3.0,36.0,30.0,4.0,4.0,0.0,0.0,0.0,0.42,0.0,0.42,0,1,0,0],[0.0,-3.0,36.0,30.0,4.0,4.0,0.0,0.0,0.0,0.42,0.0,0.42,0,1,0,0]],"mo":[0,0,0,0,0],"k":["SHAPE","SHAPE"],"d":[],"w":["BOUNCE",1.0,0.9]},{"id":"EX_GLEE","n":"Glee","m":"HAPPY","e":[[0,-2.0,36.0,18,9,9,0.22,0,-0.75,0.58,0,0.75,0,1,0,0],[0,-2.0,36.0,18,9,9,0.22,0,-0.75,0.58,0,0.75,0,1,0,0]],"mo":[16.0,4.0,0.0,22.0,0],"k":["SHAPE","SHAPE"],"d":[],"w":["BOUNCE",2.2,2.4]},{"id":"EX_EXCITED","n":"Excited","m":"HAPPY","e":[[0.0,-3.0,38.0,40.0,3.4,5.0,0.0,0.0,0.0,0.2,0.0,0.16,0,1,0,0],[0.0,-3.0,38.0,40.0,3.4,5.0,0.0,0.0,0.0,0.2,0.0,0.16,0,1,0,0]],"mo":[12.0,3.0,0.5,25.0,0],"k":["SHAPE","SHAPE"],"d":["SPARKLE"],"w":["BOUNCE",2.6,3.0]},{"id":"EX_AWE","n":"Awe","m":"HAPPY","e":[[0.0,-1.0,38.0,44.0,3.0,3.0,0.0,0.0,0.0,0.0,0.0,0.0,0,1,0,0],[0.0,-1.0,38.0,44.0,3.0,3.0,0.0,0.0,0.0,0.0,0.0,0.0,0,1,0,0]],"mo":[0,0,0,0,0],"k":["SHAPE","SHAPE"],"d":["GLINT","SPARKLE"],"w":["PULSE",0.03,0.8]},{"id":"EX_LOVE","n":"Love","m":"HAPPY","e":[[0.0,-1.0,36.0,34.0,2.0,2.0,0.0,0.0,0.0,0.0,0.0,0.0,0,1,0,0],[0.0,-1.0,36.0,34.0,2.0,2.0,0.0,0.0,0.0,0.0,0.0,0.0,0,1,0,0]],"mo":[0,0,0,0,0],"k":["HEART","HEART"],"d":["HEARTS"],"w":["PULSE",0.1,1.3]},{"id":"EX_WINK","n":"Wink","m":"HAPPY","e":[[0.0,-3.0,36.0,32.0,4.0,4.0,0.0,0.0,0.0,0.3,0.0,0.35,0,1,0,0],[0,0.0,36.0,18,9,9,0.22,0,-0.75,0.58,0,0.75,0,1,0,0]],"mo":[14.0,3.0,0.0,22.0,0],"k":["SHAPE","SHAPE"],"d":[],"w":["NONE",0.0,0.0]},{"id":"EX_PROUD","n":"Proud","m":"HAPPY","e":[[0.0,-6.0,36.0,22.0,5.0,5.0,0.1,0.0,0.0,0.45,0.0,0.35,0,1,0,0],[0.0,-6.0,36.0,22.0,5.0,5.0,0.1,0.0,0.0,0.45,0.0,0.35,0,1,0,0]],"mo":[18.0,3.0,0.0,18.0,0],"k":["SHAPE","SHAPE"],"d":[],"w":["BREATHE",0.04,0.3]},{"id":"EX_SHY","n":"Shy","m":"HAPPY","e":[[-2.0,0.0,26.0,26.0,3.4,3.4,0.18,-4.0,0.0,0.1,0.0,0.2,0,1,0,0],[-2.0,0.0,26.0,26.0,3.4,3.4,0.18,-4.0,0.0,0.1,0.0,0.2,0,1,0,0]],"mo":[0,0,0,0,0],"k":["SHAPE","SHAPE"],"d":["BLUSH"],"w":["SWAY",2.0,0.4]},{"id":"EX_LAUGH","n":"Laugh","m":"HAPPY","e":[[0.0,-5.0,30.0,24.0,2.0,2.0,0.0,0.0,0.0,0.0,0.0,0.0,0,1,0,0],[0.0,-5.0,30.0,24.0,2.0,2.0,0.0,0.0,0.0,0.0,0.0,0.0,0,1,0,0]],"mo":[24.0,5.0,0.75,21.0,0],"k":["CHEVRON","CHEVRON"],"d":[],"w":["BOUNCE",3.0,4.5]},{"id":"EX_SINGING","n":"Singing","m":"HAPPY","e":[[0,-4.0,34.0,18,9,9,0.22,0,-0.75,0.58,0,0.75,0,1,0,0],[0,-4.0,34.0,18,9,9,0.22,0,-0.75,0.58,0,0.75,0,1,0,0]],"mo":[11.0,0.0,1.0,19.0,0],"k":["SHAPE","SHAPE"],"d":["NOTES"],"w":["SWAY",4.0,0.8]},{"id":"EX_SMUG","n":"Smug","m":"HAPPY","e":[[0.0,2.0,36.0,24.0,5.0,4.0,0.42,0.0,0.0,0.12,0.0,0.25,0,1,0,0],[0.0,-2.0,36.0,28.0,5.0,4.0,0.3,-7.0,0.0,0.12,0.0,0.25,0,1,0,0]],"mo":[18.0,3.0,0.0,21.0,5.0],"k":["SHAPE","SHAPE"],"d":[],"w":["NONE",0.0,0.0]},{"id":"EX_STARSTRUCK","n":"Starstruck","m":"HAPPY","e":[[0.0,-3.0,38.0,38.0,2.0,2.0,0.0,0.0,0.0,0.0,0.0,0.0,0,1,0,0],[0.0,-3.0,38.0,38.0,2.0,2.0,0.0,0.0,0.0,0.0,0.0,0.0,0,1,0,0]],"mo":[12.0,3.0,0.6,25.0,0],"k":["STAR","STAR"],"d":["SPARKLE"],"w":["PULSE",0.08,1.4]},{"id":"EX_CHEEKY","n":"Cheeky","m":"HAPPY","e":[[0.0,-5.0,36.0,30.0,4.0,4.0,0.0,0.0,0.0,0.3,0.0,0.35,0,1,0,0],[0,-3.0,36.0,18,9,9,0.22,0,-0.75,0.58,0,0.75,0,1,0,0]],"mo":[18.0,4.0,0.0,16.0,0],"k":["SHAPE","SHAPE"],"d":["TONGUE"],"w":["BOUNCE",1.2,1.6]},{"id":"EX_RELIEVED","n":"Relieved","m":"HAPPY","e":[[0,0.0,34.0,16,9,9,0.55,0,0.7,0.22,0,-0.7,0,1,0,0],[0,0.0,34.0,16,9,9,0.55,0,0.7,0.22,0,-0.7,0,1,0,0]],"mo":[10.0,2.0,0.5,22.0,0],"k":["SHAPE","SHAPE"],"d":[],"w":["BREATHE",0.06,0.4]},{"id":"EX_SAD","n":"Sad","m":"SAD","e":[[0.0,5.0,34.0,28.0,5.0,3.0,0.32,-20.0,0.0,0.0,0.0,0.0,0,1,0,0],[0.0,5.0,34.0,28.0,5.0,3.0,0.32,-20.0,0.0,0.0,0.0,0.0,0,1,0,0]],"mo":[0,0,0,0,0],"k":["SHAPE","SHAPE"],"d":[],"w":["BREATHE",0.03,0.18]},{"id":"EX_WORRIED","n":"Worried","m":"SAD","e":[[0.0,1.0,32.0,34.0,4.0,3.6,0.2,-13.0,0.0,0.0,0.0,0.0,0,1,0,0],[0.0,1.0,32.0,32.0,4.0,3.6,0.24,-13.0,0.0,0.0,0.0,0.0,0,1,0,0]],"mo":[0,0,0,0,0],"k":["SHAPE","SHAPE"],"d":[],"w":["TREMBLE",0.6,9.0]},{"id":"EX_PLEADING","n":"Pleading","m":"SAD","e":[[0.0,1.0,38.0,42.0,3.0,3.0,0.1,-12.0,0.0,0.0,0.0,0.0,0,1,0,0],[0.0,1.0,38.0,42.0,3.0,3.0,0.1,-12.0,0.0,0.0,0.0,0.0,0,1,0,0]],"mo":[0,0,0,0,0],"k":["SHAPE","SHAPE"],"d":["GLINT"],"w":["TREMBLE",0.5,7.0]},{"id":"EX_CRYING","n":"Crying","m":"SAD","e":[[0.0,-2.0,36.0,22.0,6.0,4.0,0.34,-16.0,0.0,0.18,0.0,0.25,0,1,0,0],[0.0,-2.0,36.0,22.0,6.0,4.0,0.34,-16.0,0.0,0.18,0.0,0.25,0,1,0,0]],"mo":[16.0,-4.0,0.35,24.0,0],"k":["SHAPE","SHAPE"],"d":["TEARS"],"w":["TREMBLE",0.8,6.0]},{"id":"EX_LONELY","n":"Lonely","m":"SAD","e":[[0.0,7.0,32.0,26.0,5.0,3.2,0.46,-9.0,0.0,0.0,0.0,0.0,0,1,0,0],[0.0,7.0,32.0,26.0,5.0,3.2,0.46,-9.0,0.0,0.0,0.0,0.0,0,1,0,0]],"mo":[0,0,0,0,0],"k":["SHAPE","SHAPE"],"d":[],"w":["SWAY",2.0,0.1]},{"id":"EX_GUILTY","n":"Guilty","m":"SAD","e":[[0.0,7.0,34.0,26.0,4.0,3.0,0.5,0.0,0.5,0.0,0.0,0.0,0,1,0,0],[0.0,7.0,34.0,26.0,4.0,3.0,0.5,0.0,0.5,0.0,0.0,0.0,0,1,0,0]],"mo":[0,0,0,0,0],"k":["SHAPE","SHAPE"],"d":[],"w":["NONE",0.0,0.0]},{"id":"EX_DESPAIR","n":"Despair","m":"SAD","e":[[0.0,6.0,36.0,26.0,6.0,3.0,0.4,-27.0,0.0,0.0,0.0,0.0,0,1,0,0],[0.0,6.0,36.0,26.0,6.0,3.0,0.4,-27.0,0.0,0.0,0.0,0.0,0,1,0,0]],"mo":[18.0,-5.0,0.25,25.0,0],"k":["SHAPE","SHAPE"],"d":["BLUSH","SWEAT"],"w":["TREMBLE",0.7,5.0]},{"id":"EX_ANNOYED","n":"Annoyed","m":"ANGRY","e":[[0.0,1.0,36.0,24.0,5.0,5.0,0.36,9.0,0.0,0.08,0.0,0.0,0,1,0,0],[0.0,3.0,36.0,18.0,5.0,5.0,0.4,11.0,0.0,0.1,0.0,0.0,0,1,0,0]],"mo":[0,0,0,0,0],"k":["SHAPE","SHAPE"],"d":[],"w":["NONE",0.0,0.0]},{"id":"EX_FRUSTRATED","n":"Frustrated","m":"ANGRY","e":[[0.0,3.0,36.0,20.0,6.0,6.0,0.34,5.0,0.0,0.22,0.0,0.0,0,1,0,0],[0.0,3.0,36.0,20.0,6.0,6.0,0.34,5.0,0.0,0.22,0.0,0.0,0,1,0,0]],"mo":[16.0,-2.0,0.0,22.0,0],"k":["SHAPE","SHAPE"],"d":[],"w":["TREMBLE",0.5,8.0]},{"id":"EX_ANGRY","n":"Angry","m":"ANGRY","e":[[0.0,3.0,36.0,32.0,4.0,4.0,0.34,21.0,0.0,0.06,0.0,0.0,0,1,0,0],[0.0,3.0,36.0,32.0,4.0,4.0,0.34,21.0,0.0,0.06,0.0,0.0,0,1,0,0]],"mo":[0,0,0,0,0],"k":["SHAPE","SHAPE"],"d":[],"w":["TREMBLE",0.5,10.0]},{"id":"EX_FURIOUS","n":"Furious","m":"ANGRY","e":[[1.0,3.0,38.0,34.0,4.0,5.0,0.38,28.0,0.0,0.14,-6.0,0.0,0,1,0,0],[1.0,3.0,38.0,34.0,4.0,5.0,0.38,28.0,0.0,0.14,-6.0,0.0,0,1,0,0]],"mo":[0,0,0,0,0],"k":["SHAPE","SHAPE"],"d":["ANGER"],"w":["SHAKE",1.6,11.0]},{"id":"EX_DISGUST","n":"Disgust","m":"ANGRY","e":[[0.0,3.0,36.0,18.0,5.0,5.0,0.36,15.0,0.0,0.22,0.0,0.0,0,1,0,0],[0.0,0.0,36.0,28.0,5.0,5.0,0.3,7.0,0.0,0.1,0.0,0.0,0,1,0,0]],"mo":[16.0,-3.0,0.0,22.0,-4.0],"k":["SHAPE","SHAPE"],"d":["FANGS"],"w":["NONE",0.0,0.0]},{"id":"EX_SURPRISED","n":"Surprised","m":"ALERT","e":[[1.0,-7.0,36.0,42.0,3.2,3.2,0.0,0.0,0.0,0.0,0.0,0.0,0,1,0,0],[1.0,-7.0,36.0,42.0,3.2,3.2,0.0,0.0,0.0,0.0,0.0,0.0,0,1,0,0]],"mo":[9.0,0.0,1.0,24.0,0],"k":["SHAPE","SHAPE"],"d":["EXCLAIM"],"w":["NONE",0.0,0.0]},{"id":"EX_SCARED","n":"Scared","m":"ALERT","e":[[-1.0,-5.0,30.0,38.0,3.4,3.4,0.12,-14.0,0.0,0.0,0.0,0.0,0,1,0,0],[-1.0,-5.0,30.0,38.0,3.4,3.4,0.12,-14.0,0.0,0.0,0.0,0.0,0,1,0,0]],"mo":[14.0,-3.0,0.25,24.0,0],"k":["SHAPE","SHAPE"],"d":["SWEAT"],"w":["TREMBLE",1.3,14.0]},{"id":"EX_DIZZY","n":"Dizzy","m":"ALERT","e":[[0.0,0.0,32.0,32.0,2.0,2.0,0.0,0.0,0.0,0.0,0.0,0.0,0,1,0,0],[0.0,0.0,32.0,32.0,2.0,2.0,0.0,0.0,0.0,0.0,0.0,0.0,0,1,0,0]],"mo":[16.0,-1.0,0.0,24.0,0],"k":["SPIRAL","SPIRAL"],"d":["STARS"],"w":["SWAY",4.0,0.7]},{"id":"EX_KO","n":"KO","m":"ALERT","e":[[0.0,0.0,26.0,26.0,2.0,2.0,0.0,0.0,0.0,0.0,0.0,0.0,0,1,0,0],[0.0,0.0,26.0,26.0,2.0,2.0,0.0,0.0,0.0,0.0,0.0,0.0,0,1,0,0]],"mo":[14.0,-2.0,0.0,24.0,0],"k":["CROSS","CROSS"],"d":["STARS"],"w":["NONE",0.0,0.0]},{"id":"EX_HORRIFIED","n":"Horrified","m":"ALERT","e":[[0.0,-6.0,32.0,42.0,3.0,3.0,0.08,-16.0,0.0,0.0,0.0,0.0,0.3,1.0,0.0,0.0],[0.0,-6.0,32.0,42.0,3.0,3.0,0.08,-16.0,0.0,0.0,0.0,0.0,0.3,1.0,0.0,0.0]],"mo":[12.0,0.0,1.0,25.0,0],"k":["SHAPE","SHAPE"],"d":[],"w":["TREMBLE",1.0,16.0]},{"id":"EX_CROSSEYED","n":"Crosseyed","m":"ALERT","e":[[0.0,-3.0,34.0,36.0,3.4,3.4,0.0,0.0,0.0,0.0,0.0,0.0,0.46,1.0,0.9,0.1],[0.0,-3.0,34.0,36.0,3.4,3.4,0.0,0.0,0.0,0.0,0.0,0.0,0.46,1.0,0.9,0.1]],"mo":[8.0,0.0,0.8,24.0,0],"k":["SHAPE","SHAPE"],"d":[],"w":["SWAY",1.5,0.6]},{"id":"EX_HYPNO","n":"Hypno","m":"ALERT","e":[[0.0,-2.0,36.0,36.0,2.0,2.0,0.0,0.0,0.0,0.0,0.0,0.0,0,1,0,0],[0.0,-2.0,36.0,36.0,2.0,2.0,0.0,0.0,0.0,0.0,0.0,0.0,0,1,0,0]],"mo":[8.0,0.0,0.7,25.0,0],"k":["RING","RING"],"d":[],"w":["SWAY",3.0,0.5]},{"id":"EX_SLEEPY","n":"Sleepy","m":"SLEEPY","e":[[0.0,-3.0,34.0,30.0,4.0,3.4,0.5,-2.0,0.08,0.0,0.0,0.0,0,1,0,0],[0.0,-3.0,34.0,30.0,4.0,3.4,0.56,-2.0,0.08,0.0,0.0,0.0,0,1,0,0]],"mo":[0,0,0,0,0],"k":["SHAPE","SHAPE"],"d":[],"w":["NOD",5.0,0.22]},{"id":"EX_YAWN","n":"Yawn","m":"SLEEPY","e":[[0,-8.0,32.0,16,9,9,0.55,0,0.7,0.22,0,-0.7,0,1,0,0],[0,-8.0,32.0,16,9,9,0.55,0,0.7,0.22,0,-0.7,0,1,0,0]],"mo":[20.0,0.0,1.0,16.0,0],"k":["SHAPE","SHAPE"],"d":[],"w":["BREATHE",0.05,0.5]},{"id":"EX_ASLEEP","n":"Asleep","m":"SLEEPY","e":[[0,6.0,34.0,16,9,9,0.55,0,0.7,0.22,0,-0.7,0,1,0,0],[0,6.0,34.0,16,9,9,0.55,0,0.7,0.22,0,-0.7,0,1,0,0]],"mo":[0,0,0,0,0],"k":["SHAPE","SHAPE"],"d":["ZZZ"],"w":["BREATHE",0.1,0.22]},{"id":"EX_TIRED","n":"Tired","m":"SLEEPY","e":[[0.0,3.0,36.0,12.0,6.0,6.0,0.3,-12.0,0.0,0.0,0.0,0.0,0,1,0,0],[0.0,3.0,36.0,12.0,6.0,6.0,0.3,-12.0,0.0,0.0,0.0,0.0,0,1,0,0]],"mo":[0,0,0,0,0],"k":["SHAPE","SHAPE"],"d":[],"w":["NOD",3.0,0.18]},{"id":"EX_HOT","n":"Hot","m":"NORMAL","e":[[0.0,0.0,34.0,28.0,4.0,3.4,0.42,-7.0,0.05,0.0,0.0,0.0,0,1,0,0],[0.0,0.0,34.0,28.0,4.0,3.4,0.42,-7.0,0.05,0.0,0.0,0.0,0,1,0,0]],"mo":[14.0,-1.0,0.6,24.0,0],"k":["SHAPE","SHAPE"],"d":["SWEAT","STEAM"],"w":["BREATHE",0.06,0.7]},{"id":"EX_COLD","n":"Cold","m":"NORMAL","e":[[-2.0,0.0,30.0,20.0,5.0,5.0,0.22,-6.0,0.0,0.18,0.0,0.0,0,1,0,0],[-2.0,0.0,30.0,20.0,5.0,5.0,0.22,-6.0,0.0,0.18,0.0,0.0,0,1,0,0]],"mo":[18.0,0.0,0.0,22.0,0],"k":["SHAPE","SHAPE"],"d":["SHIVER"],"w":["SHAKE",1.0,15.0]}];
var cv=document.getElementById('cv'), ctx=cv.getContext('2d');
var cur=0, playing=true, speed=1, t0=performance.now(), blinkT=0;
var MOODS={NORMAL:'calmo',HAPPY:'felice',SAD:'triste',ANGRY:'arrabbiato',SURPRISED:'sorpreso',SLEEPY:'assonnato',LOVE:'affettuoso'};

// ---- the geometry, straight from the firmware ---------------------------------------
// stage 128 wide, eye anchors 40/88 at y 32, ink cyan on a near-black glass.
var SC=368/128, AXL=40, AXR=88, AY=32, INK='#41e6c3', BG='#04070a';

function eyePath(cx,cy,w,h,nt,nb){
  ctx.beginPath();
  var a=w/2,b=h/2,N=54;
  for(var i=0;i<=N;i++){
    var t=i/N*Math.PI*2, co=Math.cos(t), si=Math.sin(t);
    var n=(si<0)?nt:nb;
    var x=Math.sign(co)*Math.pow(Math.abs(co),2/n);
    var y=Math.sign(si)*Math.pow(Math.abs(si),2/n);
    if(i===0) ctx.moveTo(cx+x*a,cy+y*b); else ctx.lineTo(cx+x*a,cy+y*b);
  }
  ctx.closePath();
}
// The lids are painted with the background: the glass has nothing behind the eyes, and a
// mask is simpler (and cheaper) than a boolean path operation.
function lidMask(cx,cy,w,h,close,angDeg,bend,upper){
  if(close<=0.001) return;
  var a=w/2, b=h/2;
  var base = upper ? (cy-b+close*h) : (cy+b-close*h);
  var slope = Math.tan(angDeg*Math.PI/180)*(upper?1:-1);
  ctx.fillStyle=BG;
  ctx.beginPath();
  var N=24;
  for(var i=0;i<=N;i++){
    var x=cx-a+2*a*i/N, u=(x-cx)/a;
    var y=base+slope*u*a*0.35+(bend*0.45*b)*(1-Math.pow(u,2))*(upper?1:-1);
    if(i===0) ctx.moveTo(x,y); else ctx.lineTo(x,y);
  }
  ctx.lineTo(cx+a, upper?cy-b-2:cy+b+2);
  ctx.lineTo(cx-a, upper?cy-b-2:cy+b+2);
  ctx.closePath(); ctx.fill();
}
function drawEye(p,cx,cy,k){
  var w=p[2],h=p[3];
  ctx.fillStyle=INK;
  if(k==='HEART'){
    ctx.beginPath();
    var s=w/2.2;
    ctx.moveTo(cx,cy+s*0.75);
    ctx.bezierCurveTo(cx-s*1.4,cy-s*0.35,cx-s*0.45,cy-s*1.05,cx,cy-s*0.35);
    ctx.bezierCurveTo(cx+s*0.45,cy-s*1.05,cx+s*1.4,cy-s*0.35,cx,cy+s*0.75);
    ctx.fill(); return;
  }
  if(k==='CROSS'){
    ctx.strokeStyle=INK; ctx.lineWidth=Math.max(2,h*0.16); ctx.lineCap='round';
    ctx.beginPath(); ctx.moveTo(cx-w*0.35,cy-h*0.35); ctx.lineTo(cx+w*0.35,cy+h*0.35);
    ctx.moveTo(cx+w*0.35,cy-h*0.35); ctx.lineTo(cx-w*0.35,cy+h*0.35); ctx.stroke(); return;
  }
  if(k==='CHEVRON'){
    ctx.strokeStyle=INK; ctx.lineWidth=Math.max(2,h*0.18); ctx.lineCap='round';
    var dir=(cx<AXL*SC)?1:-1;
    ctx.beginPath(); ctx.moveTo(cx+dir*w*0.25,cy-h*0.4); ctx.lineTo(cx-dir*w*0.25,cy); ctx.lineTo(cx+dir*w*0.25,cy+h*0.4); ctx.stroke(); return;
  }
  if(k==='RING'){
    ctx.strokeStyle=INK; ctx.lineWidth=Math.max(1.5,h*0.10);
    for(var r=1;r<=3;r++){ ctx.beginPath(); ctx.arc(cx,cy,h*0.16*r,0,Math.PI*2); ctx.stroke(); }
    return;
  }
  if(k==='STAR'){
    ctx.beginPath();
    var R=w/2, r=R*0.45;
    for(var i=0;i<10;i++){ var an=-Math.PI/2+i*Math.PI/5; var rr=(i%2)?r:R;
      var x=cx+Math.cos(an)*rr, y=cy+Math.sin(an)*rr; if(i)ctx.lineTo(x,y); else ctx.moveTo(x,y); }
    ctx.closePath(); ctx.fill(); return;
  }
  // EK_SHAPE: superellipse body, pupil carved, then the lids
  eyePath(cx,cy,w,h,p[4],p[5]); ctx.fill();
  if(p[12]>0){
    var pr=Math.min(w,h)*p[12]*0.5;
    var px=cx - p[14]*w*0.22, py=cy + p[15]*h*0.22;
    ctx.fillStyle=BG; ctx.beginPath();
    ctx.ellipse(px,py,pr*p[13],pr,0,0,Math.PI*2); ctx.fill();
  }
  lidMask(cx,cy,w,h,p[6],p[7],p[8],true);
  lidMask(cx,cy,w,h,p[9],p[10],p[11],false);
}
function drawMouth(m){
  if(!m||m[0]<2) return;
  var w=m[0], curve=m[1], open=m[2], y=m[3], tilt=m[4];
  var cx=AXL*SC+((AXR-AXL)*SC)/2, cy=AY*SC+y*SC;
  ctx.strokeStyle=INK; ctx.lineWidth=Math.max(2,2.2*SC*0.35); ctx.lineCap='round';
  ctx.beginPath();
  ctx.moveTo(cx-w*SC/2, cy - tilt*SC*0.15);
  ctx.quadraticCurveTo(cx, cy + curve*SC, cx+w*SC/2, cy + tilt*SC*0.15);
  ctx.stroke();
  if(open>0.05){
    ctx.fillStyle=INK;
    ctx.beginPath();
    ctx.moveTo(cx-w*SC/2, cy);
    ctx.quadraticCurveTo(cx, cy+curve*SC+open*h0(), cx+w*SC/2, cy);
    ctx.quadraticCurveTo(cx, cy+curve*SC-open*4, cx-w*SC/2, cy);
    ctx.fill();
  }
}
function h0(){ return 10; }

function drawDecor(list, t){
  ctx.save();
  ctx.font=(11*SC)+'px system-ui';
  ctx.fillStyle=INK; ctx.textAlign='center';
  var topY=AY*SC-34*SC, midX=(AXL+AXR)/2*SC;
  for(var i=0;i<list.length;i++){
    var d=list[i];
    if(d==='ZZZ'){ ctx.globalAlpha=0.55+0.4*Math.abs(Math.sin(t)); ctx.fillText('z', AXR*SC+16, AY*SC-20 - ((t*14)%16)); }
    else if(d==='HEARTS'){ ctx.globalAlpha=0.8; ctx.fillText('\u2665', AXL*SC-16, topY+8*Math.abs(Math.sin(t*1.4))); }
    else if(d==='ANGER'){ ctx.globalAlpha=0.9; ctx.fillText('\u2666', AXR*SC+14, topY+6); }
    else if(d==='QUESTION'){ ctx.fillText('?', AXR*SC+12, topY); }
    else if(d==='EXCLAIM'){ ctx.fillText('!', AXR*SC+12, topY); }
    else if(d==='DOTS'){ ctx.globalAlpha=0.7; ctx.fillText('...', midX, AY*SC+26*SC); }
    else if(d==='NOTES'){ ctx.fillText('\u266a', AXR*SC+16, AY*SC-12); }
    else if(d==='STARS'){ ctx.fillText('\u2726', AXL*SC-14, topY+12); }
    else if(d==='TEARS'){ ctx.globalAlpha=0.8; ctx.fillText('\u25bc', AXL*SC, AY*SC+20+((t*10)%8)); }
    else if(d==='SWEAT'){ ctx.globalAlpha=0.8; ctx.fillText('\u25cf', AXR*SC+14, AY*SC-8+((t*8)%6)); }
    else if(d==='BLUSH'){ ctx.globalAlpha=0.28; ctx.fillRect(AXL*SC-18, AY*SC+10*SC, 14*SC, 4*SC); ctx.fillRect(AXR*SC+4, AY*SC+10*SC, 14*SC, 4*SC); }
  }
  ctx.restore();
}

function wobble(kind, amp, hz, t){
  var v={dx:0,dy:0,s:1};
  if(kind==='BREATHE') v.s=1+amp*Math.sin(t*hz*6.283);
  else if(kind==='BOUNCE') v.dy=-Math.abs(Math.sin(t*hz*3.14))*amp*14;
  else if(kind==='SHAKE') v.dx=Math.sin(t*hz*40)*amp*8;
  else if(kind==='TREMBLE') v.dx=Math.sin(t*37)*amp*3;
  else if(kind==='SWAY') v.dx=Math.sin(t*hz*3)*amp*2;
  else if(kind==='PULSE') v.s=1+amp*0.5*Math.sin(t*hz*6.283);
  else if(kind==='NOD'){ var k=(Math.sin(t*hz*1.5)+1)/2; v.dy=(1-k)*amp*8; }
  return v;
}

function frame(now){
  var t=(now-t0)/1000*speed;
  var f=FACES[cur];
  var wb=wobble(f.w[0], f.w[1], f.w[2], t);
  // blink: a short closure every ~4.5 s, plus the manual one
  var b=0;
  var ph=t%4.5;
  if(ph<0.14) b=Math.sin(ph/0.14*Math.PI);
  if(blinkT>0){ b=Math.max(b, Math.sin(Math.min(1,blinkT)*Math.PI)); }

  ctx.setTransform(1,0,0,1,0,0);
  ctx.fillStyle=BG; ctx.fillRect(0,0,cv.width,cv.height);
  ctx.save();
  ctx.translate(wb.dx, wb.dy);
  ctx.scale(wb.s, wb.s);
  for(var e=0;e<2;e++){
    var p=f.e[e].slice();
    // the blink closes both lids of the shape eyes
    if(f.k[e]==='SHAPE' && b>0.02){ p[6]=Math.max(p[6],b*0.92); p[9]=Math.max(p[9],b*0.92); }
    var cx=(e===0?AXL:AXR)*SC;
    drawEye(p, cx, AY*SC, f.k[e]==='SHAPE'?'SHAPE':f.k[e]);
  }
  drawMouth(f.mo);
  ctx.restore();
  drawDecor(f.d||[], t);
  if(playing) requestAnimationFrame(frame);
}

function select(i){
  cur=i;
  var items=document.querySelectorAll('.item');
  for(var k=0;k<items.length;k++) items[k].classList.toggle('on', k===i);
  var f=FACES[i];
  document.getElementById('fName').textContent=f.n;
  document.getElementById('fMood').textContent='· '+(MOODS[f.m]||f.m.toLowerCase());
  document.getElementById('fInfo').textContent='occhi: '+f.e[0][2].toFixed(0)+'x'+f.e[0][3].toFixed(0)
    +'  ·  pupilla: '+(f.e[0][12]>0?f.e[0][12].toFixed(2):'no')
    +'  ·  bocca: '+(f.mo[0]>=2?'si':'no')
    +'  ·  decorazioni: '+((f.d&&f.d.length)?f.d.join(', '):'nessuna')
    +'  ·  movimento: '+f.w[0].toLowerCase();
  t0=performance.now();
  if(!playing) frame(performance.now());
}

function buildList(){
  var list=document.getElementById('list'), last='';
  FACES.forEach(function(f,i){
    if(f.m!==last){ last=f.m; var g=document.createElement('div'); g.className='grp'; g.textContent=MOODS[f.m]||f.m; list.appendChild(g); }
    var d=document.createElement('div'); d.className='item'; d.dataset.i=i;
    d.innerHTML='<span>'+f.n+'</span><small>'+f.id.replace('EX_','').toLowerCase()+'</small>';
    d.onclick=function(){ select(+this.dataset.i); };
    list.appendChild(d);
  });
  document.getElementById('count').textContent=FACES.length+' espressioni';
}

document.getElementById('btnPlay').onclick=function(){
  playing=!playing; this.textContent=playing?'Pausa':'Riprendi';
  if(playing) requestAnimationFrame(frame);
};
document.getElementById('btnBlink').onclick=function(){ blinkT=0.001; };
document.getElementById('speed').onchange=function(){ speed=+this.value; };
setInterval(function(){ if(blinkT>0){ blinkT+=0.05; if(blinkT>1) blinkT=0; } },50);
buildList(); select(0); requestAnimationFrame(frame);
</script>
</body>
</html>

)FACESPAGE_9a2";
