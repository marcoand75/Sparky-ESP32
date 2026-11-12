#include "InfoScreen.h"

#include <stdio.h>

#include "../core/MathUtil.h"
#include "../ui/UiKit.h"
#include "../ui/UiTheme.h"

namespace {

const float CX = DISC_CX;

// Colour of the charge: green when full, orange, red when almost empty.
Rgb chargeColor(float pct) {
  if (pct < 20.0f) return mixRgb(0xFF4030, 0xFFB020, clamp01(pct / 20.0f));
  if (pct < 50.0f) return mixRgb(0xFFB020, 0x5BE36A, clamp01((pct - 20.0f) / 30.0f));
  return 0x5BE36A;
}

// One line "label ......... value" with the same look as the launcher rows.
void line(Canvas &c, float y, const char *label, const char *value, Rgb color) {
  c.text(UiTheme::MARGIN, y, label, UiTheme::TEXT_MD, Paint(UiTheme::MUTED));
  float vw = Canvas::textWidth(value, UiTheme::TEXT_MD);
  c.text(UiTheme::W - UiTheme::MARGIN - vw, y, value, UiTheme::TEXT_MD, Paint(color));
}

}  // namespace

namespace InfoScreen {

void draw(Canvas &c, const SensorState &s, float time, const InfoData &d) {
  float appear = clamp01(time * 3.0f);
  UiKit::beginPage(c);
  UiKit::header(c, "INFORMAZIONI");

  const float headerEnd = UiTheme::TOP + UiTheme::HEADER_H;  // -26

  // ---- the clock: the biggest thing on the page ------------------------------------
  char txt[8];
  if (s.rtcValid) {
    snprintf(txt, sizeof(txt), "%02d:%02d", s.clock.hour, s.clock.minute);
    c.textCentered(CX, headerEnd + 1.0f, txt, UiTheme::TEXT_LG, Paint(UiTheme::TEXT, appear));
    char sec[4];
    snprintf(sec, sizeof(sec), "%02d", s.clock.second);
    c.text(CX + 31.0f, headerEnd + 5.0f, sec, UiTheme::TEXT_MD, Paint(UiTheme::MUTED, appear));
    char date[20];
    snprintf(date, sizeof(date), "%02d/%02d/%04d", s.clock.day, s.clock.month, s.clock.year);
    c.textCentered(CX, headerEnd + 16.0f, date, UiTheme::TEXT_MD, Paint(UiTheme::MUTED, appear));
  } else {
    c.textCentered(CX, headerEnd + 2.0f, "--:--", UiTheme::TEXT_LG, Paint(UiTheme::MUTED, appear));
    c.textCentered(CX, headerEnd + 16.0f, "no clock", UiTheme::TEXT_MD, Paint(UiTheme::MUTED, appear));
  }

  // ---- battery ---------------------------------------------------------------------
  const float by = headerEnd + 26.0f;
  const float bw = 88.0f, bh = 5.0f;
  const float bx = CX - bw * 0.5f;
  if (s.battery.valid) {
    Rgb bc = chargeColor((float)s.battery.percent);
    UiKit::bar(c, bx, by, bw, bh, s.battery.percent / 100.0f, bc, appear);
    char v[24];
    snprintf(v, sizeof(v), "%u%%  %umV", (unsigned)s.battery.percent, (unsigned)s.battery.millivolts);
    line(c, by + bh + 1.5f, s.battery.charging ? "in carica" : "batteria", v, bc);
  } else {
    UiKit::bar(c, bx, by, bw, bh, 0.0f, UiTheme::MUTED, appear);
    line(c, by + bh + 1.5f, "batteria", s.battery.usbPresent ? "usb" : "no", UiTheme::MUTED);
  }

  // ---- state -----------------------------------------------------------------------
  const float y0 = headerEnd + 41.0f;  // -26 + 41 = 15
  const float pitch = 8.6f;
  char v[24];

  if (d.netOk) {
    line(c, y0, "Wi-Fi", d.net && d.net[0] ? d.net : "ok", UiTheme::OK);
    line(c, y0 + pitch, "IP", d.ip && d.ip[0] ? d.ip : "-", UiTheme::OK);
  } else {
    line(c, y0, "Wi-Fi", d.net && d.net[0] ? d.net : "no", UiTheme::WARN);
    line(c, y0 + pitch, "IP", "-", UiTheme::MUTED);
  }

  if (d.sdMounted) {
    snprintf(v, sizeof(v), "%u MB", (unsigned)d.sdMb);
    line(c, y0 + pitch * 2, "SD card", v, UiTheme::OK);
  } else {
    line(c, y0 + pitch * 2, "SD card", "assente", UiTheme::WARN);
  }

  if (d.fsMounted) {
    snprintf(v, sizeof(v), "%u KB lib", (unsigned)d.fsFreeKb);
    line(c, y0 + pitch * 3, "Flash", v, UiTheme::OK);
  } else {
    line(c, y0 + pitch * 3, "Flash", "no", UiTheme::WARN);
  }

  snprintf(v, sizeof(v), "%u KB", (unsigned)d.freeKb);
  line(c, y0 + pitch * 4, "RAM libera", v, UiTheme::OK);

  if (s.climateValid) {
    snprintf(v, sizeof(v), "%.1f C", s.tempC);
    line(c, y0 + pitch * 5, "Temp", v, UiTheme::OK);
  } else {
    line(c, y0 + pitch * 5, "Temp", "n/d", UiTheme::MUTED);
  }

  snprintf(v, sizeof(v), "%um %02us", (unsigned)(d.uptimeS / 60), (unsigned)(d.uptimeS % 60));
  line(c, y0 + pitch * 6, "Acceso da", v, UiTheme::MUTED);

  line(c, y0 + pitch * 7, "Assistente", d.assistant ? "live" : "idle", d.assistant ? UiTheme::OK : UiTheme::MUTED);
  line(c, y0 + pitch * 8, "Firmware", d.build && d.build[0] ? d.build : "-", UiTheme::MUTED);

  UiKit::footer(c, "hold: home");
}

}  // namespace InfoScreen