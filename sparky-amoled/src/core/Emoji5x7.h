// The emoji of the dot font (5x7, one byte per column, LSB on top).
//
// The font of the balloon is the classic 5x7 ASCII: it has no glyph for an emoji, so the
// balloon FOLDS every emoji to a marker (0x80 + its index) and the text stays one byte per
// character - the layout, the width and the pages keep working unchanged. This is the art of
// each marker: 7 rows of 5 dots, "#" = on.
//
// An emoji that is not here is dropped by the balloon (better a sentence without it than a
// hole of "?" in the middle), and the voice is never touched: the server keeps the original
// text and the model speaks it.
#ifndef CORE_EMOJI5X7_H
#define CORE_EMOJI5X7_H

#include <stdint.h>

// The markers of the emoji: the balloon writes 0x80 + the index, so the text stays one
// byte per character. They must stay out of the ASCII range of the font.
#define EMOJI_MARKER_BASE 0x80

struct EmojiDef {
  uint32_t cp;         // the codepoint (without the variation selector)
  const char *rows[7];  // the art
};

#define EMOJI(...) { __VA_ARGS__ }

static const EmojiDef EMOJI5X7[] = {
  // 0x80 - a slight smile (also the happy faces of the models)
  { 0x1F642, EMOJI(".###.", "#...#", "#.#.#", "#...#", "#...#", ".#.#.", ".###.") },
  // 0x81 - a big smile, the eyes closed
  { 0x1F60A, EMOJI(".###.", "#...#", "##.##", "#...#", ".###.", ".###.", ".....") },
  // 0x82 - tears of joy
  { 0x1F602, EMOJI(".###.", "#...#", "#.#.#", "#...#", ".#.#.", "#.#.#", ".###.") },
  // 0x83 - heart eyes
  { 0x1F60D, EMOJI(".###.", "#.#.#", "#.#.#", "#...#", "#...#", ".#.#.", ".###.") },
  // 0x84 - sunglasses
  { 0x1F60E, EMOJI(".###.", "#...#", "#####", "#...#", "#...#", ".#.#.", ".###.") },
  // 0x85 - thinking
  { 0x1F914, EMOJI(".###.", "#...#", "#.#.#", "#...#", "#..#.", ".##..", ".....") },
  // 0x86 - sad (also the crying face)
  { 0x1F622, EMOJI(".###.", "#...#", "#.#.#", "#...#", ".#.#.", "#...#", ".###.") },
  // 0x87 - surprised
  { 0x1F62E, EMOJI(".###.", "#...#", "#.#.#", "#...#", ".###.", ".#.#.", ".###.") },
  // 0x88 - angry
  { 0x1F621, EMOJI(".###.", "##.##", "#.#.#", "#...#", "#...#", ".#.#.", ".###.") },
  // 0x89 - thumbs up
  { 0x1F44D, EMOJI(".#...", "##...", "###..", ".##..", ".##..", ".##..", ".##..") },
  // 0x8A - heart (all the colours share it)
  { 0x2764, EMOJI(".....", ".#.#.", "#####", "#####", ".###.", "..#..", ".....") },
  // 0x8B - fire
  { 0x1F525, EMOJI("..#..", ".##..", ".###.", "#####", "#####", ".###.", "..#..") },
  // 0x8C - star
  { 0x2B50, EMOJI("..#..", ".#.#.", "#####", ".###.", ".#.#.", "#...#", ".....") },
  // 0x8D - sparkle
  { 0x2728, EMOJI("..#..", "..#..", "#####", "..#..", "..#..", ".....", ".....") },
  // 0x8E - party
  { 0x1F389, EMOJI("..#..", "...#.", ".#.#.", "..#..", ".###.", "#####", ".....") },
  // 0x8F - check
  { 0x2705, EMOJI("....#", "...#.", ".#.#.", ".#...", "#....", ".....", ".....") },
  // 0x90 - cross
  { 0x274C, EMOJI("#...#", ".#.#.", "..#..", ".#.#.", "#...#", ".....", ".....") },
  // 0x91 - coffee
  { 0x2615, EMOJI(".....", "#####", "#...#", "#...#", ".###.", "..#..", ".....") },
  // 0x92 - music note
  { 0x1F3B5, EMOJI("...##", "...#.", "...#.", "...#.", ".##..", "##...", ".....") },
  // 0x93 - wink
  { 0x1F609, EMOJI(".###.", "#...#", "#.###", "#...#", "#...#", ".#.#.", ".###.") },
  // 0x94 - sleeping
  { 0x1F634, EMOJI(".###.", "#...#", "#####", "#...#", "#...#", ".#.#.", ".###.") },
  // 0x95 - thanks / praying hands
  { 0x1F64F, EMOJI(".#.#.", ".#.#.", ".#.#.", ".#.#.", ".###.", "..#..", ".....") },
  // 0x96 - ok hand
  { 0x1F44C, EMOJI(".....", "..#..", ".#...", ".#.#.", "..#..", ".....", ".....") },
  // 0x97 - muscle
  { 0x1F4AA, EMOJI(".#...", ".#.#.", ".#.#.", ".###.", ".###.", "..#..", ".....") },
  // 0x98 - shrug
  { 0x1F937, EMOJI(".....", "#...#", ".#.#.", "..#..", ".#.#.", "#...#", ".....") },
};

// The number of emoji: the markers are 0x80 + the index.
static const int EMOJI5X7_COUNT = (int)(sizeof(EMOJI5X7) / sizeof(EMOJI5X7[0]));

#endif