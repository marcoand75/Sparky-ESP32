#include "InfoScreen.h"

#include <stdio.h>
#include <string.h>

#include "../core/I18n.h"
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
  float x = UiTheme::W - UiTheme::MARGIN - vw;
  // A long value (a 32 character SSID, a full address) used to start before the end of
  // the label and print on top of it. It keeps the tail and marks the cut with "..".
  const float labelRight = UiTheme::MARGIN + Canvas::textWidth(label, UiTheme::TEXT_MD) + 3.0f;
  char fit[32];
  if (x < labelRight) {
    float avail = UiTheme::W - UiTheme::MARGIN - labelRight;
    snprintf(fit, sizeof(fit), "%s", value);
    size_t n = strlen(fit);
    while (n > 1) {
      char t[32];
      snprintf(t, sizeof(t), "..%s", fit + (strlen(fit) - (n - 1)));
      if (Canvas::textWidth(t, UiTheme::TEXT_MD) <= avail) {
        snprintf(fit, sizeof(fit), "%s", t);
        break;
      }
      n--;
    }
    vw = Canvas::textWidth(fit, UiTheme::TEXT_MD);
    x = UiTheme::W - UiTheme::MARGIN - vw;
    value = fit;
  }
  c.text(x, y, value, UiTheme::TEXT_MD, Paint(color));
}

}  // namespace

namespace InfoScreen {

void draw(Canvas &c, const SensorState &s, float time, const InfoData &d) {
  float appear = clamp01(time * 3.0f);
  UiKit::beginPage(c);
  // The build hash was in the header as the right-hand text, but "INFORMAZIONI" plus
  // seven hex digits does not fit on the glass: the title was cut to "INFO..". The hash
  // is already a row of the verification page, so the header keeps the full name.
  UiKit::header(c, T(Str::TITLE_INFO));

  const float headerEnd = UiTheme::TOP + UiTheme::HEADER_H;  // -26

  // ---- the clock -------------------------------------------------------------------
  // Text size: TEXT_LG is 40 px tall (~14 FU). The header occupies roughly y = -42..-26,
  // so the clock must start below that range. We use headerEnd + 18 to leave a clear
  // gap between the header accent line and the clock face.
  char txt[8];
  if (s.rtcValid) {
    snprintf(txt, sizeof(txt), "%02d:%02d", s.clock.hour, s.clock.minute);
    c.textCentered(CX, headerEnd + 18.0f, txt, UiTheme::TEXT_LG, Paint(UiTheme::TEXT, appear));
    char sec[4];
    snprintf(sec, sizeof(sec), "%02d", s.clock.second);
    c.text(CX + 31.0f, headerEnd + 21.5f, sec, UiTheme::TEXT_MD, Paint(UiTheme::MUTED, appear));
    char date[20];
    snprintf(date, sizeof(date), "%02d/%02d/%04d", s.clock.day, s.clock.month, s.clock.year);
    c.textCentered(CX, headerEnd + 35.0f, date, UiTheme::TEXT_MD, Paint(UiTheme::MUTED, appear));
  } else {
    c.textCentered(CX, headerEnd + 19.0f, "--:--", UiTheme::TEXT_LG, Paint(UiTheme::MUTED, appear));
    c.textCentered(CX, headerEnd + 35.0f, "no clock", UiTheme::TEXT_MD, Paint(UiTheme::MUTED, appear));
  }

  // ---- battery (bar under the clock) -------------------------------------------------
  const float by = headerEnd + 44.0f;  // below the clock and date
  const float bw = 88.0f, bh = 4.0f;
  const float bx = CX - bw * 0.5f;
  if (s.battery.valid) {
    Rgb bc = chargeColor((float)s.battery.percent);
    UiKit::bar(c, bx, by, bw, bh, s.battery.percent / 100.0f, bc, appear);
    char v[24];
    snprintf(v, sizeof(v), "%u%%  %umV", (unsigned)s.battery.percent, (unsigned)s.battery.millivolts);
    line(c, by + bh + 1.5f, s.battery.charging ? T(Str::INFO_CHARGING) : T(Str::INFO_BATTERY), v, bc);
  } else {
    UiKit::bar(c, bx, by, bw, bh, 0.0f, UiTheme::MUTED, appear);
    line(c, by + bh + 1.5f, T(Str::INFO_BATTERY), s.battery.usbPresent ? "usb" : T(Str::NO), UiTheme::MUTED);
  }

  // ---- state (6 rows, above the footer) ----------------------------------------------
  // The rows are 7 FU tall: at 7.4 FU of pitch the seventh row landed on the footer
  // ("Acceso da" and "hold: home" were drawn on top of each other). Six rows at 7.8 FU
  // end at 77, clear of LIST_BOTTOM (78); the free flash figure lives in Diagnostics,
  // where the developer looks for it.
  const float y0 = 31.0f;
  const float pitch = 7.8f;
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
    line(c, y0 + pitch * 2, "SD card", T(Str::ABSENT), UiTheme::WARN);
  }

  snprintf(v, sizeof(v), "%u KB", (unsigned)d.freeKb);
  line(c, y0 + pitch * 3, T(Str::INFO_FREE_RAM), v, UiTheme::OK);

  if (s.climateValid) {
    snprintf(v, sizeof(v), "%.1f C", s.tempC);
    line(c, y0 + pitch * 4, "Temp", v, UiTheme::OK);
  } else {
    line(c, y0 + pitch * 4, "Temp", "n/d", UiTheme::MUTED);
  }

  snprintf(v, sizeof(v), "%um %02us", (unsigned)(d.uptimeS / 60), (unsigned)(d.uptimeS % 60));
  line(c, y0 + pitch * 5, T(Str::INFO_UPTIME), v, UiTheme::MUTED);

  UiKit::footer(c, "");
}

}  // namespace InfoScreen