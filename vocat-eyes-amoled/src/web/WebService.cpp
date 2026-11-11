#include "WebService.h"

#include <Arduino.h>
#include <WebServer.h>
#include <WebSocketsServer.h>
#include <WiFi.h>
#include <SD_MMC.h>
#include <ArduinoJson.h>
#include <Preferences.h>
#include <freertos/FreeRTOS.h>
#include <freertos/task.h>
#include <string.h>

#include "../brain/Sensors.h"
#include "../BuildVersion.h"

// =============================================================================
// Static HTML served entirely from flash — no SD / PSRAM allocation needed for page content
// =============================================================================
static const char kHtmlPage[] PROGMEM = R"~(<!DOCTYPE html><html lang="it">
<head><meta charset="utf-8"><title>Vocat Eyes</title>
<style>
body{font-family:sans-serif;background:#1a1a2e;color:#e0e0e0;margin:0;padding:16px}
h1{color:#5be36a;font-size:1.4em;margin:0 0 12px}
h2{color:#5be36a;font-size:1em;margin:18px 0 8px;border-bottom:1px solid #2a2a4a;padding-bottom:4px}
label.row{display:flex;align-items:center;justify-content:space-between;gap:10px;
          padding:7px 0;font-size:.92em;border-bottom:1px solid #222}
label.row span.val{color:#5be36a;font-weight:bold;min-width:36px;text-align:right}
input[type=range]{width:130px;accent-color:#5be36a}
select,input[type=text],input[type=password]{background:#1e2534;color:#e0e0e0;
  border:1px solid #333;padding:5px 8px;border-radius:4px;font-size:.88em;width:160px}
button{background:#5be36a;color:#000;border:none;padding:9px 22px;border-radius:6px;
       font-weight:bold;cursor:pointer;margin-top:14px;font-size:.95em}
button:hover{background:#4cc75a}
#status{margin-top:10px;font-size:.82em;color:#888;min-height:1.2em}
table td,table th{text-align:left;padding:5px 10px;border-bottom:1px solid #222;font-size:.88em}
table th{color:#666;width:140px}
</style></head>
<body>
<h1>&#x1F916; Vocat Eyes — Web Settings</h1>
<div id="status">caricamento...</div>

<h2>Impostazioni</h2>
<form id="settingsForm">
<div class="row"><label>Volume<span class="val" id="v_vol"></span>
  <input type=range name=volume min=0 max=100 step=5 id=f_volume></label></div>
<div class="row"><label>Luci<span class="val" id="v_bright"></span>
  <input type=range name=brightness min=20 max=100 step=5 id=f_brightness></label></div>
<div class="row"><label>Voice Gemini<select name=voice id=f_voice></select></label></div>
<div class="row"><label>Hi ESP (wake word)<select name=wakeWord id=f_wake><option value=1>Sì</option><option value=0>No</option></select></label></div>
<div class="row"><label>Suoni faccia<select name=sounds id=f_sounds><option value=1>Sì</option><option value=0>No</option></select></label></div>
<div class="row"><label>Autonomo<select name=autonomous id=f_aut><option value=1>Sì</option><option value=0>No</option></select></label></div>
<div class="row"><label>Risposta IMU<select name=imuEnabled id=f_imu><option value=1>Sì</option><option value=0>No</option></select></label></div>
<div class="row"><label>Reagisci ai suoni<select name=audioEnabled id=f_audio><option value=1>Sì</option><option value=0>No</option></select></label></div>
<div class="row"><label>Finisci speech dopo<select name=talkEnd id=f_talkend></select></label></div>

<h2>Wi-Fi</h2>
<div class="row"><label>SSID attuale<input type=text id=f_ssid readonly style="opacity:.6;width:200px"></label></div>
<div class="row"><label>Password attuale<input type=password id=f_pass size=22></label></div>
<div class="row"><label>Nuovo SSID (vuoto = stesso)<input type=text id=f_newssid size=22 placeholder=""></label></div>
<div class="row"><label>Nuova password<input type=password id=f_newpass size=22 placeholder="(lascia vuoto = stessa)"></label></div>

<h2>Info dispositivo</h2>
<table>
<tr><th>ID dispositivo</th><td id="i_mac">-</td></tr>
<tr><th>Indirizzo IP</th><td id="i_ip">-</td></tr>
<tr><th>Batteria</th><td id="i_batt">-</td></tr>
<tr><th>SD Card</th><td id="i_sd">-</td></tr>
<tr><th>Firmware</th><td id="i_fw">-</td></tr>
<tr><th>Uptime</th><td id="i_uptime">-</td></tr>
<tr><th>Temperatura</th><td id="i_temp">-</td></tr>
</table>

<button type=submit>Salva impostazioni</button>
<button type=button onclick="load()">Aggiorna</button>
</form>

<script>
var VOICES=['Puck','Charon','Kore','Fenrir','Aoede','Leda','Orus','Zephyr'];
var TALK_END=[10,20,30,60];

function populate(){
  var v=document.getElementById('f_voice');v.innerHTML='';
  VOICES.forEach(function(n,i){var o=document.createElement('option');o.value=i;o.textContent=n;if(!i)o.selected=true;v.appendChild(o)});
  var t=document.getElementById('f_talkend');t.innerHTML='';
  TALK_END.forEach(function(s,i){var o=document.createElement('option');o.value=i;o.textContent=s+'s';if(i===1)o.selected=true;t.appendChild(o)});
}

async function load(){
  try{
    var r=await fetch('/api/settings');
    var d=await r.json();
    document.getElementById('f_volume').value=d.volume;document.getElementById('v_vol').textContent=d.volume+'%';
    document.getElementById('f_brightness').value=d.brightness;document.getElementById('v_bright').textContent=d.brightness+'%';
    document.getElementById('f_voice').value=d.voice;
    document.getElementById('f_wake').value=d.wakeWord?'1':'0';
    document.getElementById('f_sounds').value=d.sounds?'1':'0';
    document.getElementById('f_aut').value=d.autonomous?'1':'0';
    document.getElementById('f_imu').value=(d.imuEnabled!==undefined?d.imuEnabled:'false')==true?'1':'0';
    document.getElementById('f_audio').value=(d.audioEnabled!==undefined?d.audioEnabled:'true')==true?'1':'0';
    document.getElementById('f_talkend').value=d.talkEnd;
    document.getElementById('f_ssid').value=d.ssid||'(nessuno)';
    try{
      var ir=await fetch('/api/info');var id=await ir.json();
      document.getElementById('i_mac').textContent=id.mac||'-';
      document.getElementById('i_ip').textContent=id.ip||(id.ssid?d.ssid:'--');
      document.getElementById('i_batt').textContent=
        (id.batPercent!=null?id.batPercent+'% ':'')+
        (id.batCharging?'&#9889; carica':'');
      document.getElementById('i_sd').textContent=
        id.sdMounted?'OK ('+Math.round(id.sdSize/(1024*1024))+' MB)':
        (id.sdError==='not_mounted'?'non presente':'err:'+id.sdError);
      document.getElementById('i_fw').textContent=id.fwVersion||'-';
      document.getElementById('i_uptime').textContent=formatUptime(id.uptimeMs);
      if(id.tempC!=null && id.tempC>=-50)
        document.getElementById('i_temp').textContent=Number(id.tempC).toFixed(1)+'°C';
    }catch(e2){}
    document.getElementById('status').textContent='aggiornato '+new Date().toLocaleTimeString('it-IT');
  }catch(e){document.getElementById('status').textContent='errore connessione: '+e.message;}
}

document.getElementById('settingsForm').addEventListener('submit',async function(e){
  e.preventDefault();var fd=new FormData(this);var obj={};fd.forEach(function(v,k){obj[k]=v});
  // Convert string booleans
  ['wakeWord','sounds','autonomous','imuEnabled','audioEnabled'].forEach(function(k){obj[k]=(obj[k]==='1'||obj[k]===true)});
  // Numeric
  ['volume','brightness','voice','talkEnd'].forEach(function(k){obj[k]=parseInt(obj[k])});
  // Wi-Fi creds (only send new values)
  var newSsid=document.getElementById('f_newssid').value.trim();
  var newPass=document.getElementById('f_newpass').value.trim();
  if(newSsid)obj.new_ssid=newSsid;
  if(newPass)obj.new_pass=newPass;
  try{
    var r=await fetch('/api/settings',{method:'POST',headers:{'Content-Type':'application/json'},body:JSON.stringify(obj)});
    if(r.ok){alert('impostazioni salvate!');load();}
    else alert('errore '+r.status+': '+await r.text());
  }catch(ex){alert(ex.message);}
});

function formatUptime(ms){var s=Math.floor(ms/1000),m=Math.floor(s/60),h=Math.floor(m/60),d=Math.floor(h/24);
  if(d>0)return d+'g '+h%24+'h';if(h>0)return h+'h '+m%60+'m';if(m>0)return m+'m '+s%60+'s';return s+'s';}

populate();load();setInterval(load,12000);
</script>
</body></html>)~";

// =============================================================================
// Helpers
// =============================================================================

static void readNvs(Settings &out) {
  out = Settings{};
  Preferences p;
  if (!p.begin("cfg", true)) return;
  out.volume        = p.getUChar("vol",         out.volume);
  out.brightness    = p.getUChar("bright",      out.brightness);
  out.voice         = p.getUChar("voice",       out.voice) % Settings::VOICE_COUNT;
  out.wakeWord      = p.getBool("wake",         out.wakeWord);
  out.sounds        = p.getBool("sounds",       out.sounds);
  out.autonomous    = p.getBool("auto",         out.autonomous);
  out.talkEnd       = p.getUChar("talkend",     out.talkEnd) % Settings::TALK_END_COUNT;
  out.imuEnabled    = p.getBool("imu",          out.imuEnabled);
  out.audioEnabled  = p.getBool("aud",          out.audioEnabled);
  p.end();
}

static bool writeNvs(const Settings &in) {
  Preferences p;
  if (!p.begin("cfg", false)) return false;
  p.putUChar("vol",      in.volume);
  p.putUChar("bright",   in.brightness);
  p.putUChar("voice",    in.voice % Settings::VOICE_COUNT);
  p.putBool("wake",      in.wakeWord);
  p.putBool("sounds",    in.sounds);
  p.putBool("auto",      in.autonomous);
  p.putUChar("talkend",  in.talkEnd % Settings::TALK_END_COUNT);
  p.putBool("imu",       in.imuEnabled);
  p.putBool("aud",       in.audioEnabled);
  p.end();
  return true;
}

static String ipToStr() {
  IPAddress ip = WiFi.localIP();
  return (ip[0] ? String(ip[0])+"."+String(ip[1])+"."+String(ip[2])+"."+String(ip[3]) : String("0.0.0.0"));
}

// =============================================================================
// HTTP handlers
// =============================================================================

// Forward-declared globals populated in begin().
static WebServer      *gSrv    = nullptr;
static WebSocketsServer *gWs   = nullptr;
static Sensors        *gSensors = nullptr;

static void handleRoot() {
  gSrv->send_P(200, "text/html; charset=utf-8", kHtmlPage);
}

static void handleApiSettingsGet() {
  Settings s{};
  readNvs(s);
  DynamicJsonDocument doc(512);
  doc["volume"]        = s.volume;
  doc["brightness"]    = s.brightness;
  doc["voice"]         = (int)s.voice;
  doc["wakeWord"]      = s.wakeWord;
  doc["sounds"]        = s.sounds;
  doc["autonomous"]    = s.autonomous;
  doc["imuEnabled"]    = s.imuEnabled;
  doc["audioEnabled"]  = s.audioEnabled;
  doc["talkEnd"]       = (int)s.talkEnd;
  doc["ssid"]          = String(WiFi.SSID().c_str());
  doc["ip"]            = ipToStr();
  doc["mac"]           = String(WiFi.macAddress().c_str());
  String out;
  serializeJson(doc, out);
  gSrv->send(200, "application/json", out);
}

static void handleApiSettingsPost() {
  if (!gSrv->hasArg("plain")) { gSrv->send(400, "text/plain", "no body"); return; }
  String body = gSrv->arg("plain");
  DynamicJsonDocument doc(512);
  DeserializationError err = deserializeJson(doc, body);
  if (err) { gSrv->send(400, "text/plain", "bad json"); return; }

  Settings cur{};
  readNvs(cur);
  if (doc.containsKey("volume"))        cur.volume        = constrain(doc["volume"].as<uint8_t>(),  0, 100);
  if (doc.containsKey("brightness"))    cur.brightness    = constrain(doc["brightness"].as<uint8_t>(), 20, 100);
  if (doc.containsKey("voice"))         cur.voice         = constrain(doc["voice"].as<uint8_t>(),  0, Settings::VOICE_COUNT - 1);
  if (doc.containsKey("wakeWord"))      cur.wakeWord      = doc["wakeWord"].as<bool>();
  if (doc.containsKey("sounds"))        cur.sounds        = doc["sounds"].as<bool>();
  if (doc.containsKey("autonomous"))    cur.autonomous    = doc["autonomous"].as<bool>();
  if (doc.containsKey("imuEnabled"))    cur.imuEnabled    = doc["imuEnabled"].as<bool>();
  if (doc.containsKey("audioEnabled"))  cur.audioEnabled  = doc["audioEnabled"].as<bool>();
  if (doc.containsKey("talkEnd"))       cur.talkEnd       = constrain(doc["talkEnd"].as<uint8_t>(), 0, Settings::TALK_END_COUNT - 1);

  // Persist Wi-Fi credentials if provided (stored in separate "wifi" NVS namespace).
  if (doc.containsKey("new_ssid") && doc["new_ssid"].as<const char*>()[0]) {
    const char *ns = doc["new_ssid"].as<const char*>();
    const char *np = doc.containsKey("new_pass") ? doc["new_pass"].as<const char*>() : "";
    Preferences wp;
    if (wp.begin("wifi", false)) {
      wp.putString("ssid", ns);
      wp.putString("pass", np);
      wp.end();
    }
    Serial.printf("web: wifi creds updated -> ssid=%s\n", ns);
  }

  if (!writeNvs(cur)) { gSrv->send(500, "text/plain", "NVS write failed"); return; }
  // Notify all WS clients about settings change
  if (gWs) gWs->broadcastTXT("{\"type\":\"settings_updated\"}");
  gSrv->send(200, "application/json", "{\"ok\":true}");
}

static void handleApiInfo() {
  DynamicJsonDocument doc(512);
  if (gSensors) {
    const auto &st = gSensors->state();
    doc["batPercent"] = st.battery.valid ? (int)st.battery.percent : -1;
    doc["batCharging"] = st.battery.charging;
    doc["rtcValid"]   = st.rtcValid;
    if (st.rtcValid) {
      doc["clockHour"]   = (int)st.clock.hour;
      doc["clockMinute"] = (int)st.clock.minute;
    }
    doc["imuValid"] = st.imuValid;
    doc["tempC"]    = st.climateValid ? st.tempC : -99.0f;
  }
  uint64_t sdSize = SD_MMC.cardSize();
  if (sdSize > 0) {
    doc["sdMounted"] = true;
    doc["sdSize"]    = sdSize;
  } else {
    doc["sdMounted"] = false;
    doc["sdError"]   = "not_mounted";
  }
  doc["ip"]     = ipToStr();
  doc["mac"]    = String(WiFi.macAddress().c_str());
  doc["ssid"]   = String(WiFi.SSID().c_str());
  doc["fwVersion"] = BUILD_VERSION;
  doc["uptimeMs"]  = millis();
  String out;
  serializeJson(doc, out);
  gSrv->send(200, "application/json", out);
}

// =============================================================================
// WebSocket events + broadcast
// =============================================================================

static void onWsEvent(uint8_t num, WStype_t type, uint8_t *payload, size_t len) {
  (void)len;
  switch (type) {
    case WStype_CONNECTED:
      Serial.printf("[WS] client #%u connected from %s\n", num,
                    gWs->remoteIP(num).toString().c_str());
      break;
    case WStype_DISCONNECTED:
      Serial.printf("[WS] client #%u disconnected\n", num);
      break;
    case WStype_TEXT: {
      String msg((char *)payload);
      Serial.printf("[WS] client #%u text: %s\n", num, msg.c_str());
      break;
    }
    default: break;
  }
}

// Broadcast sensor state to all connected WS clients every 2 seconds.
// Runs on core 1 so it does not steal cycles from the render loop.
static void broadcastTask(void *arg) {
  (void)arg;
  while (true) {
    vTaskDelay(pdMS_TO_TICKS(2000));
    if (!gWs || gWs->connectedClients() == 0) continue;
    if (!gSensors) continue;
    const auto &st = gSensors->state();
    // Compact JSON per-frame snapshot.
    char buf[200];
    snprintf(buf, sizeof(buf),
      "{\"bat\":%d,\"chg\":%d,\"soc\":%d,"
       "\"temp\":%.1f,\"imu\":%d,"
       "\"touch\":%d,\"ang\":%.1f}",
       st.battery.valid ? (int)st.battery.percent : -1,
       st.battery.charging ? 1 : 0,
       st.battery.valid ? (int)st.battery.percent : -1,
       st.climateValid ? st.tempC : -99.0f,
       st.imuValid ? 1 : 0,
       st.touching ? 1 : 0,
       st.soundDir);
     gWs->broadcastTXT(buf);
  }
}

// =============================================================================
// Public API
// =============================================================================

namespace WebService {

void begin(Sensors *sensors) {
  gSensors = sensors;
  gSrv    = new WebServer(80);
  gWs     = new WebSocketsServer(80);
  gWs->onEvent(onWsEvent);

  gSrv->on("/",              handleRoot);
  gSrv->on("/api/settings",  HTTP_GET,  handleApiSettingsGet);
  gSrv->on("/api/settings",  HTTP_POST, handleApiSettingsPost);
  gSrv->on("/api/info",      handleApiInfo);
  gSrv->begin();
  gWs->begin();

  xTaskCreatePinnedToCore(broadcastTask, "ws_bcast", 4096, nullptr, 2, nullptr, 1);
  Serial.println("web service started on http://<device-ip>:80");
}

bool poll(const Sensors &, uint32_t) {
  if (!gSrv) return false;
  gSrv->handleClient();
  return gWs ? gWs->connectedClients() > 0 : false;
}

void readSettings(Settings &out) { readNvs(out); }
void writeSettings(const Settings &in) { writeNvs(in); }

}  // namespace WebService
