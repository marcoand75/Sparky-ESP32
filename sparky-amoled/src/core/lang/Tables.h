// The tables, one per language, each in its own translation unit.
//
// Every language lives in src/core/lang/<code>.cpp: that file holds every label of the
// firmware in one list, in the order of `Str` (core/I18n.h). A translator opens one
// file, sees all the words at once, and cannot break the code: the strings are data.
// Adding a language = one new file + one `extern` here + one entry in Lang (I18n.h).
#ifndef CORE_LANG_TABLES_H
#define CORE_LANG_TABLES_H

extern const char *const kLanIT[];
extern const char *const kLanEN[];

#endif
