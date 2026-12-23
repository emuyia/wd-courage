#pragma once

enum { LANG_KO, LANG_EN, LANG_JA, LANG_ZH_HANS, LANG_ZH_HANT, LANG_COUNT };

extern const char *const language_names[LANG_COUNT];

extern int text_language;

int language_from_name(const char *name);
int voice_language(void);

void language_pin_text(void);
void language_init(void);

void language_update(int new_level);
