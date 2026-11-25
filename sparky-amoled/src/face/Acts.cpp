#include "Acts.h"

#include <ctype.h>
#include <string.h>

#include <Arduino.h>  // Serial: the folded text of the balloon on the log

#include "ActList.h"

#define ACT(name, seconds, base, moods) \
  { #name, seconds, base, (uint8_t)(moods), act##name##Pose, act##name##Draw }

#define CALM IN_MOOD(MOOD_NORMAL)
#define GLAD IN_MOOD(MOOD_HAPPY)
#define BLUE IN_MOOD(MOOD_SAD)
#define MAD IN_MOOD(MOOD_ANGRY)
#define DOZE IN_MOOD(MOOD_SLEEPY)
// Never chosen by the robot on its own, only on request.
#define ON_REQUEST 0

namespace Acts {
const ActDef TABLE[] = {
  // body language
  ACT(Yes, 1.9f, EX_NONE, ON_REQUEST),
  ACT(No, 1.9f, EX_NONE, ON_REQUEST),
  ACT(EyeRoll, 2.2f, EX_UNIMPRESSED, CALM | MAD),
  ACT(Peek, 4.6f, EX_NORMAL, CALM | GLAD),
  ACT(Dash, 2.2f, EX_NORMAL, CALM | GLAD),
  ACT(Exclaim, 2.0f, EX_NORMAL, ON_REQUEST),
  ACT(Thinking, 3.4f, EX_NORMAL, CALM),
  ACT(Read, 4.4f, EX_FOCUSED, CALM),
  ACT(Sneeze, 3.4f, EX_NORMAL, CALM | GLAD | BLUE),
  // screen effects
  ACT(Glitch, 1.8f, EX_NONE, CALM | MAD),
  ACT(PowerOn, 1.8f, EX_NORMAL, ON_REQUEST),
  ACT(Reboot, 2.7f, EX_NONE, ON_REQUEST),
  ACT(Scanner, 2.4f, EX_NONE, CALM),
  ACT(Matrix, 6.5f, EX_NORMAL, CALM),
  // props
  ACT(Notify, 2.8f, EX_NORMAL, ON_REQUEST),
  ACT(Orbit, 3.6f, EX_NORMAL, CALM | GLAD),
  ACT(Swirl, 1.5f, EX_NONE, GLAD),
  ACT(Burst, 2.8f, EX_NORMAL, CALM | GLAD),
  ACT(Heartbeat, 3.6f, EX_HAPPY, GLAD),
  ACT(Rain, 5.0f, EX_SAD, BLUE),
  ACT(ShootingStar, 3.2f, EX_NORMAL, CALM | GLAD | BLUE),
  ACT(Fireworks, 4.4f, EX_HAPPY, GLAD),
  ACT(Snore, 5.0f, EX_ASLEEP, DOZE),
  ACT(Loading, 3.6f, EX_NORMAL, CALM),
  ACT(Bubbles, 4.6f, EX_HAPPY, GLAD),
  ACT(Say, 3.4f, EX_HAPPY, ON_REQUEST),
  // The assistant is listening: a balloon with a level meter of dots, until the finger is
  // lifted and the answer is prepared. 60 s because a long sentence can take a while.
  ACT(Listen, 60.0f, EX_NORMAL, CALM),
  // The assistant is thinking: a balloon with an ASCII spinner, until the answer arrives.
  // 60 s because the chain (STT + LLM + TTS) can be slow, and the face must not give up
  // while the server is working.
  ACT(Wait, 60.0f, EX_NORMAL, CALM),
  ACT(Fly, 5.5f, EX_NORMAL, CALM | GLAD),
  ACT(Ball, 4.5f, EX_NORMAL, CALM | GLAD),
  ACT(Hula, 4.4f, EX_HAPPY, GLAD),
  ACT(Dance, 5.0f, EX_HAPPY, GLAD),
  ACT(Plant, 5.2f, EX_NORMAL, CALM | GLAD),
  ACT(Drink, 5.4f, EX_HAPPY, GLAD),
  // everyday things
  ACT(Book, 6.2f, EX_NORMAL, CALM),
  ACT(Headphones, 6.0f, EX_HAPPY, GLAD | CALM),
  ACT(Butterfly, 7.0f, EX_NORMAL, CALM | GLAD),
  ACT(Coffee, 5.6f, EX_NORMAL, CALM),
  ACT(Sunglasses, 4.2f, EX_NORMAL, CALM | GLAD),
  ACT(Rocket, 5.6f, EX_NORMAL, CALM | GLAD),
  ACT(Snow, 6.0f, EX_NORMAL, CALM | BLUE),
  ACT(Search, 5.2f, EX_CURIOUS, CALM),
  ACT(Photo, 4.2f, EX_HAPPY, GLAD),
  // games
  ACT(Pacman, 5.6f, EX_NORMAL, CALM | GLAD),
  ACT(Pong, 5.8f, EX_NORMAL, CALM | GLAD),
  // made for the round color screen
  ACT(Rainbow, 4.6f, EX_HAPPY, GLAD | CALM),
  ACT(Radar, 5.0f, EX_NORMAL, CALM),
  ACT(Aquarium, 7.0f, EX_NORMAL, CALM | GLAD),
  ACT(Spin, 5.4f, EX_NORMAL, CALM | GLAD),
};

static char sayText[SAY_TEXT_MAX + 1] = "HOLA!";
// The timing of the balloon: how fast the letters come out and how long the whole
// show lasts. The voice chat replaces them with the real timing of the audio, so the
// text follows the voice.
static float gSayCps = 1.0f / SAY_CHAR_SEC;
static float gSayTotal = -1.0f;
static int gSayIndex = -1;
// The silence before the first letter and how much of the audio has already been
// played when the balloon appears: with a voice the letters start where it is.
static float gSayPre = 0.15f;
static float gSaySync = 0.0f;

// How many characters fit on a row with the given dot size (the 5x7 font takes six
// dots per character).
static int charsPerDot(int dot) {
  float pxWidth = 112.0f * FU_PX;  // the width of the text in the face
  return (int)((pxWidth / (float)dot + 1.0f) / 6.0f);
}

// Splits the text into rows, broken at the blanks (a word longer than the row is
// split). Returns the number of rows.
static int wrapText(const char *txt, char rows[SAY_MAX_ROWS][SAY_LINE_MAX], int maxc) {
  int count = 0;
  const char *p = txt;
  while (*p && count < SAY_MAX_ROWS) {
    int take = 0;
    while (p[take] && take < maxc) take++;
    int cut = take;
    if (p[take]) {
      // There is more text: break at the last blank of the window.
      int b = take;
      while (b > 0 && p[b] != ' ') b--;
      if (b > 0) cut = b;  // the blank itself is dropped
    }
    memcpy(rows[count], p, cut);
    rows[count][cut] = 0;
    count++;
    p += cut;
    while (*p == ' ') p++;
  }
  return count;
}

int count() { return (int)(sizeof(TABLE) / sizeof(TABLE[0])); }

const ActDef &get(int i) { return TABLE[i]; }

int find(const char *name) {
  for (int i = 0; i < count(); i++) {
    const char *a = TABLE[i].name, *b = name;
    while (*a && *b && tolower((unsigned char)*a) == tolower((unsigned char)*b)) {
      a++;
      b++;
    }
    if (!*a && !*b) return i;
  }
  return -1;
}

// The balloon is drawn with a 5x7 dot font that has the ASCII set only: a letter with
// an accent has no glyph and would be drawn as "?". So the text is FOLDED to plain ASCII
// (à -> a, ç -> c, ' -> ') while the voice is left alone: the server keeps the original
// text and speaks the accents. Both UTF-8 and the old Latin-1 (one byte per letter) are
// accepted, so an answer in either encoding still shows the right letter.
static uint32_t nextChar(const uint8_t *p, size_t avail, size_t &len) {
  len = 1;
  if (avail == 0) { len = 0; return 0; }
  uint8_t c = p[0];
  if (c < 0x80) return c;
  if ((c & 0xE0) == 0xC0 && avail >= 2 && (p[1] & 0xC0) == 0x80) {
    len = 2;
    return ((uint32_t)(c & 0x1F) << 6) | (uint32_t)(p[1] & 0x3F);
  }
  if ((c & 0xF0) == 0xE0 && avail >= 3 && (p[1] & 0xC0) == 0x80 && (p[2] & 0xC0) == 0x80) {
    len = 3;
    return ((uint32_t)(c & 0x0F) << 12) | ((uint32_t)(p[1] & 0x3F) << 6) | (uint32_t)(p[2] & 0x3F);
  }
  if ((c & 0xF8) == 0xF0 && avail >= 4 && (p[1] & 0xC0) == 0x80 && (p[2] & 0xC0) == 0x80 &&
      (p[3] & 0xC0) == 0x80) {
    len = 4;
    return ((uint32_t)(c & 0x07) << 18) | ((uint32_t)(p[1] & 0x3F) << 12) |
           ((uint32_t)(p[2] & 0x3F) << 6) | (uint32_t)(p[3] & 0x3F);
  }
  // Not valid UTF-8: it is a Latin-1 letter (one byte), the old encoding of the servers
  // that never moved to UTF-8. The byte IS the codepoint.
  return c;
}

static char foldChar(uint32_t c) {
  if (c < 0x80) return (char)c;  // ASCII: as it is
  if (c >= 0x00C0 && c <= 0x00C5) return 'A';  // À Á Â Ã Ä Å
  if (c >= 0x00E0 && c <= 0x00E5) return 'a';  // à á â ã ä å
  if (c == 0x00C7) return 'C';                 // Ç
  if (c == 0x00E7) return 'c';                 // ç
  if (c >= 0x00C8 && c <= 0x00CB) return 'E';  // È É Ê Ë
  if (c >= 0x00E8 && c <= 0x00EB) return 'e';  // è é ê ë
  if (c >= 0x00CC && c <= 0x00CF) return 'I';  // Ì Í Î Ï
  if (c >= 0x00EC && c <= 0x00EF) return 'i';  // ì í î ï
  if (c == 0x00D1) return 'N';                 // Ñ
  if (c == 0x00F1) return 'n';                 // ñ
  if ((c >= 0x00D2 && c <= 0x00D6) || c == 0x00D8) return 'O';  // Ò Ó Ô Õ Ö Ø
  if ((c >= 0x00F2 && c <= 0x00F6) || c == 0x00F8) return 'o';  // ò ó ô õ ö ø
  if (c >= 0x00D9 && c <= 0x00DC) return 'U';  // Ù Ú Û Ü
  if (c >= 0x00F9 && c <= 0x00FC) return 'u';  // ù ú û ü
  if (c == 0x00DD) return 'Y';                 // Ý
  if (c == 0x00FD || c == 0x00FF) return 'y';  // ý ÿ
  if (c == 0x00DF) return 's';                 // ß
  if (c == 0x00C6) return 'A';                 // Æ
  if (c == 0x00E6) return 'a';                 // æ
  if (c == 0x0152) return 'O';                 // Œ
  if (c == 0x0153) return 'o';                 // œ
  if (c == 0x0160) return 'S';                 // Š
  if (c == 0x0161) return 's';                 // š
  if (c == 0x017D) return 'Z';                 // Ž
  if (c == 0x017E) return 'z';                 // ž
  if (c == 0x00A0) return ' ';                 // no-break space
  if (c == 0x00AB || c == 0x00BB) return '"';  // « »
  if (c == 0x00A1) return '!';                 // ¡
  if (c == 0x00BF) return '?';                 // ¿
  if (c == 0x2018 || c == 0x2019 || c == 0x201A || c == 0x201B) return '\'';  // ' ' ‚ ‛
  if (c == 0x201C || c == 0x201D || c == 0x201E || c == 0x201F) return '"';  // " " „ ‟
  if (c >= 0x2013 && c <= 0x2015) return '-';  // – — ―
  if (c == 0x2026) return '.';                 // …
  if (c == 0x2022 || c == 0x00B7) return '.';  // • ·
  if (c == 0x20AC) return 'E';                 // €
  if (c == 0x00B0) return 'o';                 // °
  if (c == 0x00AD) return 0;                   // soft hyphen: drop it
  if (c < 0x0100) return '?';                  // Latin-1 without a glyph: a question mark is honest
  // The emoji: the font has a small art for them (Emoji5x7.h), so they are folded to a
  // marker (0x80 + index) and drawn in the balloon instead of being dropped.
  int m = Canvas::emojiMarker(c);
  if (m >= 0) return (char)m;
  return 0;                                    // emoji, CJK, symbols with no art: drop them
}

void setText(const char *text) {
  // Fold to the ASCII of the dot font (see foldChar): the balloon shows "perche" and not
  // "perch??", and the voice still says "perche" with the accent (the server has the
  // original text and the model handles the accents).
  const uint8_t *p = (const uint8_t *)(text ? text : "");
  size_t avail = text ? strlen(text) : 0;
  size_t o = 0;
  while (avail > 0 && o + 1 < sizeof(sayText)) {
    size_t len = 0;
    uint32_t c = nextChar(p, avail, len);
    if (len == 0) break;
    char f = foldChar(c);
    if (f) sayText[o++] = f;
    p += len;
    avail -= len;
  }
  sayText[o] = 0;
  // The folded text, on the serial: it is what the balloon really shows (the accents are
  // gone by design, the font has no glyph for them).
  Serial.printf("say: %s\n", sayText);
}

const char *text() { return sayText; }

void setSayTiming(float charsPerSec, float durationSec, float preSec) {
  gSayCps = charsPerSec > 0.0f ? charsPerSec : (1.0f / SAY_CHAR_SEC);
  gSayTotal = durationSec;
  gSayPre = preSec >= 0.0f ? preSec : 0.15f;
}

void setSaySync(float seconds) { gSaySync = seconds > 0.0f ? seconds : 0.0f; }

// ---- the interactive balloon (yes / no) --------------------------------------------
// The response bar sits at the very bottom of the glass, below the balloon: two big
// buttons, yes on the left (green) and no on the right (red). Drawing and hit-testing
// share these rectangles, so a tap always lands where the button is.
static bool gSayInteractive = false;
static constexpr float kRespY0 = 50.0f, kRespY1 = 62.0f;
static constexpr float kYesX0 = 8.0f, kYesX1 = 60.0f;
static constexpr float kNoX0 = 68.0f, kNoX1 = 120.0f;

void setSayInteractive(bool on) { gSayInteractive = on; }
bool sayInteractive() { return gSayInteractive; }
SayButton sayYesButton() { return {kYesX0, kRespY0, kYesX1, kRespY1}; }
SayButton sayNoButton() { return {kNoX0, kRespY0, kNoX1, kRespY1}; }
int sayHit(float x, float y) {
  if (!gSayInteractive) return 0;
  if (y < kRespY0 || y > kRespY1) return 0;
  if (x >= kYesX0 && x <= kYesX1) return 1;
  if (x >= kNoX0 && x <= kNoX1) return 2;
  return 0;
}

SayLayout sayLayout(char (*rows)[SAY_LINE_MAX]) {
  SayLayout L;
  if (gSayIndex < 0) gSayIndex = find("Say");
  const char *txt = text();
  int n = (int)strlen(txt);
  L.chars = n;
  if (n <= 0) return L;
  // A short text is written with big letters (6 px dots, two rows on a page): they
  // stay big even when the answer needs two pages. A long one goes to smaller but
  // still readable letters (3 px dots, three rows on a page) that scroll by
  // themselves: one page at a time.
  L.dot = 6;
  L.pageRows = 2;
  int maxc = charsPerDot(6);
  static char tmp[SAY_MAX_ROWS][SAY_LINE_MAX];
  int count = wrapText(txt, tmp, maxc);
  if ((count + L.pageRows - 1) / L.pageRows > 2) {
    // More than two pages with the big letters: the small ones fit more text.
    L.dot = 3;
    L.pageRows = 3;
    maxc = charsPerDot(3);
    count = wrapText(txt, tmp, maxc);
  }
  L.rows = count;
  L.pages = (count + L.pageRows - 1) / L.pageRows;
  L.charsPerSec = gSayCps;
  L.pre = gSayPre;
  L.sync = gSaySync;
  // The show lasts as long as the letters take, plus a pause to read the last page.
  // When the voice is already playing (the sync), the letters that it has already
  // said are not written again: only the rest of the text is left.
  float done = gSaySync * gSayCps;
  if (done > (float)n) done = (float)n;
  float d = gSayPre + ((float)n - done) / L.charsPerSec + 0.8f;
  if (gSayTotal > 0.0f) {
    // The audio lasts gSayTotal: the balloon stays until the voice is over.
    float rem = gSayTotal - gSaySync;
    if (rem < 0.0f) rem = 0.0f;
    if (rem + 0.6f > d) d = rem + 0.6f;
  }
  if (gSayIndex >= 0 && TABLE[gSayIndex].duration > d) d = TABLE[gSayIndex].duration;
  L.duration = d;
  if (rows) memcpy(rows, tmp, sizeof(tmp));
  return L;
}

// The "Say" act lasts as long as its text needs: the letters come out one by one
// (SAY_CHAR_SEC each, or the speed of the voice when the answer has audio) and then
// the balloon stays a second to be read.
float duration(int i) {
  if (i < 0 || i >= count()) return 0.0f;
  if (gSayIndex < 0) gSayIndex = find("Say");
  if (i != gSayIndex) return TABLE[i].duration;
  return sayLayout(nullptr).duration;
}

}  // namespace Acts