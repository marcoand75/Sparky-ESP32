// Renders one expression of the firmware on the host, with the firmware's own
// renderer, and writes a BMP: the ground truth to check the browser port against.
//
// It is not part of the firmware: it is a measuring instrument, built by hand with
// Visual Studio (see build.ps1 next to it).
//
//    host_face <expression index or name> <out.bmp> [time ms]

#include <cstdio>
#include <cstdlib>
#include <cstring>

#include "core/Canvas.h"
#include "core/Color.h"
#include "face/Acts.h"
#include "face/Expressions.h"
#include "face/FaceEngine.h"

// The acts are not needed to draw a still face, and their code needs the Arduino
// shim: this harness only links the drawing side of the firmware.
namespace Acts {
int count() { return 0; }
const ActDef &get(int) { static ActDef d{}; return d; }
int find(const char *) { return -1; }
float duration(int) { return 0.0f; }
}  // namespace Acts

static void writeBmp(const char *path, const uint16_t *px, int w, int h) {
  const int rowBytes = (w * 3 + 3) & ~3;
  const int imgSize = rowBytes * h;
  const int fileSize = 54 + imgSize;
  unsigned char header[54];
  memset(header, 0, sizeof(header));
  header[0] = 'B';
  header[1] = 'M';
  memcpy(&header[2], &fileSize, 4);
  int off = 54;
  memcpy(&header[10], &off, 4);
  int hs = 40;
  memcpy(&header[14], &hs, 4);
  memcpy(&header[18], &w, 4);
  memcpy(&header[22], &h, 4);
  short planes = 1;
  memcpy(&header[26], &planes, 2);
  short bpp = 24;
  memcpy(&header[28], &bpp, 2);
  memcpy(&header[34], &imgSize, 4);
  memcpy(&header[38], &w, 4);  // 2835 px/m
  memcpy(&header[42], &h, 4);

  FILE *f = fopen(path, "wb");
  if (!f) {
    fprintf(stderr, "cannot write %s\n", path);
    return;
  }
  fwrite(header, 1, 54, f);
  unsigned char *row = (unsigned char *)calloc(rowBytes, 1);
  for (int y = h - 1; y >= 0; y--) {  // a BMP is stored bottom-up
    for (int x = 0; x < w; x++) {
      Rgb c = from565(px[y * w + x]);
      row[x * 3 + 0] = (unsigned char)blueOf(c);
      row[x * 3 + 1] = (unsigned char)greenOf(c);
      row[x * 3 + 2] = (unsigned char)redOf(c);
    }
    fwrite(row, 1, rowBytes, f);
  }
  free(row);
  fclose(f);
}

// ---- dump: the expression table as the device serves it (/api/face/exprs) ----
static const char *kindName(uint8_t k) {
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

static const char *wobName(uint8_t k) {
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

static void dumpJson(const char *path) {
  FILE *f = fopen(path, "wb");
  if (!f) {
    fprintf(stderr, "cannot write %s\n", path);
    return;
  }
  fprintf(f, "{\"exprs\":[");
  bool first = true;
  for (int i = 0; i < EX_COUNT; i++) {
    const ExpressionDef &d = Expressions::get((uint8_t)i);
    if (!d.name || !*d.name) continue;
    if (!first) fprintf(f, ",");
    first = false;
    fprintf(f, "{\"i\":%d,\"name\":\"%s\",\"mood\":%u,\"ink\":%u,\"decor\":%u,", i, d.name,
            (unsigned)d.mood, (unsigned)d.ink, (unsigned)d.decor);
    fprintf(f, "\"wobble\":[\"%s\",%.6f,%.6f],", wobName(d.wobble.kind), d.wobble.amp, d.wobble.hz);
    fprintf(f, "\"gazeRange\":%.4f,\"blinkRate\":%.4f,\"eyes\":[", d.gazeRange, d.blinkRate);
    for (int k = 0; k < 2; k++) {
      const EyeParams &e = d.pose.eye[k];
      if (k) fprintf(f, ",");
      fprintf(f,
              "{\"x\":%.4f,\"y\":%.4f,\"w\":%.4f,\"h\":%.4f,\"nTop\":%.4f,\"nBot\":%.4f,"
              "\"lidT\":%.4f,\"lidTAng\":%.4f,\"lidTBend\":%.4f,\"lidB\":%.4f,\"lidBAng\":%.4f,"
              "\"lidBBend\":%.4f,\"pupil\":%.4f,\"pupilW\":%.4f,\"px\":%.4f,\"py\":%.4f,\"kind\":\"%s\"}",
              e.x, e.y, e.w, e.h, e.nTop, e.nBot, e.lidT, e.lidTAng, e.lidTBend, e.lidB, e.lidBAng,
              e.lidBBend, e.pupil, e.pupilW, e.px, e.py, kindName(d.kind[k]));
    }
    const MouthParams &m = d.pose.mouth;
    fprintf(f, "],\"mouth\":{\"w\":%.4f,\"curve\":%.4f,\"open\":%.4f,\"y\":%.4f,\"tilt\":%.4f}}",
            m.w, m.curve, m.open, m.y, m.tilt);
  }
  fprintf(f, "]}\n");
  fclose(f);
  printf("wrote %s\n", path);
}
int main(int argc, char **argv) {
  if (argc >= 3 && strcmp(argv[1], "dump") == 0) {
    dumpJson(argv[2]);
    return 0;
  }
  if (argc < 3) {
    fprintf(stderr, "usage: host_face <expression|index> <out.bmp> [time ms]\n          host_face dump <exprs.json>\n");
    return 2;
  }
  int idx = 0;
  char *end = nullptr;
  long v = strtol(argv[1], &end, 10);
  if (end && *end == 0) {
    idx = (int)v;
  } else {
    idx = (int)Expressions::find(argv[1]);
    if (idx >= EX_COUNT) {
      fprintf(stderr, "no such expression: %s\n", argv[1]);
      return 3;
    }
  }
  if (idx < 0 || idx >= EX_COUNT) {
    fprintf(stderr, "expression out of range\n");
    return 3;
  }
  uint32_t ms = argc > 3 ? (uint32_t)atol(argv[3]) : 0;

  Canvas c;
  if (!c.begin() || !c.ready()) {
    fprintf(stderr, "no framebuffer\n");
    return 4;
  }
  c.clear();

  FaceEngine fe;
  fe.begin(1u, (uint8_t)idx);
  fe.setAutoBlink(false);
  fe.setAutoGaze(false);
  fe.snapTo((uint8_t)idx);  // no transition: the face of that expression, now
  fe.update(ms);
  fe.render(c);

  FaceEngine::Snapshot s;
  fe.snapshot(s);
  writeBmp(argv[2], c.pixels(), SCREEN_W, SCREEN_H);
  fprintf(stderr, "snapshot: time=%.4f gaze=(%.3f,%.3f) expr=%u next=%u moving=%d blink=(%.3f,%.3f)\n",
          s.time, s.gazeX, s.gazeY, (unsigned)s.current, (unsigned)s.next, (int)s.moving, s.blink[0], s.blink[1]);
  printf("%s: expr %d (%s), t=%ums -> %s\n", argv[0], idx, Expressions::name((uint8_t)idx), ms, argv[2]);
  return 0;
}