#include "InfoScreen.h"

#include <stdio.h>

#include "../core/MathUtil.h"
#include "../ui/UiKit.h"
#include "../ui/UiTheme.h"

namespace {

const float CX = DISC_CX;

Rgb chargeColor(float pct) {
  if (pct < 20.0f) return mixRgb(0xFF4030, 0xFFB020, clamp01(pct / 20.0f));
  if (pct < 50.0f) return mixRgb(0xFFB020, 0x5BE36A, clamp01((pct - 20.0f) / 30.0f));
  return 0x5BE36A;
}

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
  UiKit::header(c, "INFORMAZIONI", d.build && d.build[0] ? d.build : nullptr);

  const float headerEnd = UiTheme::TOP + UiTheme::HEADER_H;  // -26

  // ---- the clock -------------------------------------------------------------------
  char txt[8];
  if (s.rtcValid) {
    snprintf(txt, sizeof(txt), "%02d:%02d", s.clock.hour, s.clock.minute);
    c.textCentered(CX, headerEnd + 1.0f, txt, UiTheme::TEXT_LG, Paint(UiTheme::TEXT, appear));
    char sec[4];
    snprintf(sec, sizeof(sec), "%02d", s.clock.second);
    c.text(CX + 31.0f, headerEnd + 4.5f, sec, UiTheme::TEXT_MD, Paint(UiTheme::MUTED, appear));
    char date[20];
    snprintf(date, sizeof(date), "%02d/%02d/%04d", s.clock.day, s.clock.month, s.clock.year);
    c.textCentered(CX, headerEnd + 15.0f, date, UiTheme::TEXT_MD, Paint(UiTheme::MUTED, appear));
  } else {
    c.textCentered(CX, headerEnd + 2.0f, "--:--", UiTheme::TEXT_LG, Paint(UiTheme::MUTED, appear));
    c.textCentered(CX, headerEnd + 15.0f, "no clock", UiTheme::TEXT_MD, Paint(UiTheme::MUTED, appear));
  }

  // ---- battery (bar under the clock) -------------------------------------------------
  const float by = headerEnd + 24.0f;  // -2
  const float bw = 88.0f, bh = 4.0f;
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

  // ---- state (7 rows, above the button bar) -------------------------------------------
  const float y0 = 12.0f;
  const float pitch = 7.4f;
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

  UiKit::footer(c, "hold: home");
}

}  // namespace InfoScreen