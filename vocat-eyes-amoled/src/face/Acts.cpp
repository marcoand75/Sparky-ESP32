#include "Acts.h"

#include <ctype.h>
#include <string.h>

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

void setText(const char *text) {
  size_t n = strlen(text);
  if (n > sizeof(sayText) - 1) n = sizeof(sayText) - 1;
  memcpy(sayText, text, n);
  sayText[n] = 0;
}

const char *text() { return sayText; }

void setSayTiming(float charsPerSec, float durationSec, float preSec) {
  gSayCps = charsPerSec > 0.0f ? charsPerSec : (1.0f / SAY_CHAR_SEC);
  gSayTotal = durationSec;
  gSayPre = preSec >= 0.0f ? preSec : 0.15f;
}

void setSaySync(float seconds) { gSaySync = seconds > 0.0f ? seconds : 0.0f; }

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