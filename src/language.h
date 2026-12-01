#ifndef LANGUAGE_H
#define LANGUAGE_H

#include <stddef.h>
#include <wchar.h>

typedef enum {
    UI_LANGUAGE_CHINESE = 0,
    UI_LANGUAGE_ENGLISH
} UiLanguage;

void ui_set_language(UiLanguage language);
UiLanguage ui_get_language(void);
const wchar_t *ui_text(const wchar_t *chinese, const wchar_t *english);

/* Provider snapshots keep their original labels so an active language change
   can redraw the current data without waiting for a new fetch. */
const wchar_t *ui_provider_text(const wchar_t *text, wchar_t *buffer, size_t cap);

#endif
