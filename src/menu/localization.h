#ifndef LOCALIZATION_H__
#define LOCALIZATION_H__

#include <stdbool.h>

bool localization_init(const char *storage_prefix, const char *language);
bool localization_select_language(const char *language);
const char *localization_get(const char *key);
int localization_language_count(void);
int localization_language_index(const char *language);
const char *localization_language_code(int index);
const char *localization_language_name(void);

#endif
