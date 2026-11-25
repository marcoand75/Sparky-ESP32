// Acts: short animations where the face does something (plays pong, sneezes,
// follows a fly...). They tell a small story, and they are computed, not
// stored: each act is a pure function of time that moves the eyes and draws
// its props.
//
// An act starts and ends on its base face, so it hangs from the emotion graph
// like any other node: the engine walks to the base face, plays the act and
// carries on.
#ifndef FACE_ACTS_H
#define FACE_ACTS_H

#include "FaceCommon.h"
#include "FaceRenderer.h"

// ActDef, ActFrame, ActLayer, ActPoseFn, ActDrawFn, MOODS_ANY, IN_MOOD
// are all defined in FaceCommon.h

namespace Acts {
// How long a character takes to appear in the Say balloon (seconds).
constexpr float SAY_CHAR_SEC = 0.06f;
// The balloon is full at this point: the text is copied, up to 512 characters (the
// notifier pages a long message, the chat does the same).
constexpr int SAY_TEXT_MAX = 512;
// The longest row of the balloon (the font is at most 3 px dots) and the rows of the
// longest text.
constexpr int SAY_LINE_MAX = 24;
constexpr int SAY_MAX_ROWS = 24;
int count();
const ActDef &get(int i);
inline const ActDef &get(uint8_t i) { return get((int)i); }
// -1 when not found (case insensitive)
int find(const char *name);
// Text shown by the act "Say" (copied, up to 200 characters).
void setText(const char *text);
const char *text();
// The layout of the speech balloon: the size of the dots of the font, the rows of the
// whole text and the pages. The balloon shows one page at a time and goes on by
// itself, so a long answer stays readable instead of turning into tiny letters.
struct SayLayout {
  int dot = 3;             // the size of the dots of the font (3 or 6)
  int chars = 0;           // the characters of the text
  int rows = 0;            // the rows of the whole text
  int pageRows = 3;        // the rows on one page
  int pages = 0;           // the number of pages
  float charsPerSec = 16.0f;  // how fast the letters come out
  float duration = 0.0f;      // the seconds of the whole show
  float pre = 0.15f;          // the silence before the first letter
  float sync = 0.0f;          // the audio already played when the balloon appears
};
// Fills `rows` (when it is not null) with the rows of the text, broken at the blanks,
// and returns the layout of the balloon.
SayLayout sayLayout(char (*rows)[SAY_LINE_MAX]);
// The timing of the balloon: the voice chat sets it from the real audio, so the
// letters follow the voice. With charsPerSec <= 0 the default speed is used and
// with durationSec <= 0 the duration comes from the text. preSec is the silence
// before the first letter (it is almost zero when the voice is already playing).
void setSayTiming(float charsPerSec, float durationSec, float preSec = 0.15f);
// How much of the audio has already been played when the balloon appears: the
// letters then start where the voice is, instead of a letter late.
void setSaySync(float seconds);
// Interactive balloon: when true the "Say" act draws a green check and a red cross at
// the bottom of the glass, and sayHit() maps a touch (in face units) to 1 = yes,
// 2 = no, 0 = none. The same geometry draws and hit-tests, so they cannot drift.
void setSayInteractive(bool on);
bool sayInteractive();
int sayHit(float x, float y);
// The two response buttons, in face units (x0,y0 top-left, x1,y1 bottom-right).
struct SayButton { float x0, y0, x1, y1; };
SayButton sayYesButton();
SayButton sayNoButton();
// The duration of an act: the "Say" one grows with the text, so the balloon stays
// on the glass long enough to read it.
float duration(int i);
}  // namespace Acts

#endif