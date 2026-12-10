// Shared design tokens for every on-glass screen: launcher, information, settings,
// assistant and diagnostics.
//
// Having one place for colours, type sizes, spacing, minimum touch targets and
// animation times is what makes the screens read as one product instead of five
// different sketches. Add a screen -> use these tokens, do not invent new ones.
//
// Coordinates are FACE UNITS (128 across, 2.875 px each). The panel shows
// y = -44.9 (top) .. +111.0 (bottom), so a page is 128 x 155.8 FU.
#ifndef UI_UITHEME_H
#define UI_UITHEME_H

#include "../core/Canvas.h"

namespace UiTheme {

// ---- colour ------------------------------------------------------------------------
constexpr Rgb BG = 0x06080E;       // deep AMOLED background
constexpr Rgb SURFACE = 0x101726;  // header / dock surface
constexpr Rgb ROW = 0x151E30;      // list card at rest
constexpr Rgb ROW_SEL = 0x1B3B56;  // list card under the cursor / finger
constexpr Rgb LINE = 0x26344E;     // subtle borders & separators
constexpr Rgb TEXT = 0xFFFFFF;
constexpr Rgb MUTED = 0x8E9BB0;
constexpr Rgb ACCENT = 0x38E2FF;
constexpr Rgb OK = 0x4ADE80;
constexpr Rgb WARN = 0xFBBF24;
constexpr Rgb ERR = 0xF87171;

// ---- page geometry (face units) -----------------------------------------------------
// BOTTOM is where the on-glass button bar starts (BTN_Y 100.5 - BTN_BAR_HEIGHT/2 10.6 =
// 89.9), minus a hair: the pages may use every pixel above it. It used to be 66, which
// left a dead band 23 FU tall at the bottom of every screen.
constexpr float W = 128.0f;
constexpr float TOP = -42.0f;    // first usable row of pixels
constexpr float BOTTOM = 86.0f;   // last usable row: the button bar starts below
constexpr float MARGIN = 6.0f;
constexpr float HEADER_H = 16.0f;
constexpr float FOOTER_Y = 82.0f;
// A list may use every row above the footer: the footer is drawn after the page, so a
// row that reaches it would be read as if it were part of the hint. (BOTTOM is the bar,
// which is lower: it is for the page background, not for the rows.)
constexpr float LIST_BOTTOM = FOOTER_Y - 4.0f;  // 78
// The network badge lives in the top-right corner of every page (pushFrame draws it last):
// the header reserves this much room on the right, so the badge never covers the counter.
// Space the header must leave on the right for the whole status bar cluster (network
// fan + activity pulses + the low-power leaf): the page counter used to sit under them.
constexpr float STATUS_RESERVE = 34.0f;
constexpr float BADGE_W = 13.0f;

// ---- list rows ----------------------------------------------------------------------
// ROW_H is the smallest comfortable target: 15.5 FU = 44.6 px. ROW_H_LG is used by
// the launcher, where there are few entries and the finger needs room.
constexpr float ROW_H = 15.5f;
constexpr float ROW_H_LG = 19.0f;
constexpr float ROW_GAP = 1.5f;
constexpr float ROW_R = 4.0f;

// ---- type scale ---------------------------------------------------------------------
constexpr int TEXT_XL = 3;  // clock, big numbers
constexpr int TEXT_LG = 2;  // page titles, a few characters only
constexpr int TEXT_MD = 1;  // every label and value

// ---- motion -------------------------------------------------------------------------
constexpr uint32_t ANIM_MS = 160;      // selection fade
constexpr uint32_t SWIPE_COOLDOWN_MS = 250;  // one step per swipe, not per frame

// ---- small helpers -------------------------------------------------------------------
inline float clamp01(float v) { return v < 0.0f ? 0.0f : (v > 1.0f ? 1.0f : v); }
inline float easeOut(float t) { t = clamp01(t); return 1.0f - (1.0f - t) * (1.0f - t); }
inline float lerpf(float a, float b, float t) { return a + (b - a) * clamp01(t); }

}  // namespace UiTheme

#endif