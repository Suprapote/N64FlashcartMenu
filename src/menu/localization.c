#include <errno.h>
#include <stdbool.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include <dir.h>
#include <libdragon.h>

#include "ini_parser.h"
#include "localization.h"
#include "path.h"
#include "utils/fs.h"

#define LANGUAGE_DIRECTORY "/menu/languages"
#define LANGUAGE_CODE_MAX 31
#define LANGUAGE_COUNT_MAX 32
#define TRANSLATED_TEXT_MAX 256

typedef struct {
    const char *key;
    const char *value;
} english_string_t;

static const english_string_t english_strings[] = {
    { "language.name", "English" },
    { "pane.menu", "Menu" },
    { "settings.language", "Language" },
    { "settings.boot_into", "Boot Into" },
    { "settings.default_directory", "Default Directory" },
    { "settings.grid_library", "Grid Library" },
    { "settings.show_hidden_files", "Show Hidden Files" },
    { "settings.sound_effects", "Sound Effects" },
    { "settings.background_music", "Background Music" },
    { "settings.use_saves_folder", "Use Saves Folder" },
    { "settings.show_saves_folder", "Show Saves Folder" },
    { "settings.show_save_files", "Show Save Files" },
    { "settings.show_cheat_files", "Show Cheat Files" },
    { "settings.pal60_mode", "PAL60 Mode" },
    { "settings.wrap_file_list", "Wrap File List" },
    { "settings.autoload_rom", "Autoload ROM" },
    { "settings.rom_loading_bar", "ROM Loading Bar" },
    { "settings.fast_reboot_rom", "Fast Reboot ROM" },
    { "settings.hide_rom_extensions", "Hide ROM Extensions" },
    { "settings.hide_rom_tags", "Hide ROM Tags" },
    { "settings.rumble_feedback", "Rumble Feedback" },
    { "settings.grid_cache", "Grid Cache" },
    { "settings.remove_background", "Remove Background" },
    { "settings.reset_to_defaults", "Reset to Defaults" },
    { "settings.on", "On" },
    { "settings.off", "Off" },
    { "settings.grid", "Grid" },
    { "settings.files", "Files" },
    { "settings.action_clear", "A: Clear" },
    { "settings.action_reset", "A: Reset" },
    { "settings.none", "None" },
    { "settings.pal60_warning",
      "PAL60 MODE WARNING\n\n"
      "* NOTE: This setting may cause the display to go dark. If you get it wrong, "
      "you must manually edit the menu/config.ini on the SD card to re-disable it.\n\n"
      "A: Apply        B: Cancel" },
    { "settings.reset_confirmation", "Reset settings?\n\nA: Yes, B: Back" },
    { "settings.reset_complete", "Reboot N64 to take effect!\n\nA or B: Close" },
    { "settings.hint_clear", "A: Clear\nB: Categories" },
    { "settings.hint_choose", "D-Pad: Choose\n◀L Tab R▶" },
    { "settings.hint_change", "A: Change\nB: Categories" },
    { "settings.hint_adjust", "D-Pad: Adjust\n◀L Tab R▶" },
};

static char language_codes[LANGUAGE_COUNT_MAX][LANGUAGE_CODE_MAX + 1];
static int language_count;
static char *language_directory;
static char current_language[LANGUAGE_CODE_MAX + 1] = "en";
static ini_t *current_ini;
static char translated_text[4][TRANSLATED_TEXT_MAX];
static unsigned translated_text_index;

static bool language_code_valid(const char *code) {
    if (!code || !code[0] || strlen(code) > LANGUAGE_CODE_MAX) {
        return false;
    }

    for (const char *ch = code; *ch; ch++) {
        if ((*ch < 'a' || *ch > 'z') &&
            (*ch < 'A' || *ch > 'Z') &&
            (*ch < '0' || *ch > '9') &&
            *ch != '_' && *ch != '-') {
            return false;
        }
    }
    return true;
}

static void add_language(const char *code) {
    for (int i = 0; i < language_count; i++) {
        if (strcmp(language_codes[i], code) == 0) {
            return;
        }
    }
    if (language_count == LANGUAGE_COUNT_MAX) {
        debugf("[LANGUAGE] Ignoring language; limit of %d reached\n", LANGUAGE_COUNT_MAX);
        return;
    }
    snprintf(language_codes[language_count++], LANGUAGE_CODE_MAX + 1, "%s", code);
}

static void scan_languages(void) {
    language_count = 0;
    add_language("en");

    path_t *path = path_create(language_directory);
    if (!path || !directory_exists(path_get(path))) {
        path_free(path);
        return;
    }

    dir_t entry;
    int result = dir_findfirst(path_get(path), &entry);
    while (result == 0) {
        size_t length = strlen(entry.d_name);
        if (entry.d_type == DT_REG && length > 4 &&
            strcmp(entry.d_name + length - 4, ".ini") == 0) {
            char code[LANGUAGE_CODE_MAX + 1];
            size_t code_length = length - 4;
            if (code_length <= LANGUAGE_CODE_MAX) {
                memcpy(code, entry.d_name, code_length);
                code[code_length] = '\0';
                if (language_code_valid(code)) {
                    add_language(code);
                }
            }
        }
        result = dir_findnext(path_get(path), &entry);
    }

    if (result < -1) {
        debugf("[LANGUAGE] Failed to scan %s (error %d)\n", path_get(path), errno);
    }
    path_free(path);
}

bool localization_select_language(const char *language) {
    if (!language_code_valid(language)) {
        return false;
    }

    int index = localization_language_index(language);
    if (index < 0) {
        return false;
    }

    ini_t *ini = NULL;
    if (strcmp(language, "en") != 0) {
        path_t *path = path_create(language_directory);
        if (!path) {
            debugf("[LANGUAGE] Failed to create language file path\n");
            return false;
        }
        char filename[LANGUAGE_CODE_MAX + 5];
        snprintf(filename, sizeof(filename), "%s.ini", language);
        path_push(path, filename);
        ini = ini_load(path_get(path));
        if (!ini) {
            debugf("[LANGUAGE] Failed to load %s\n", path_get(path));
            path_free(path);
            return false;
        }
        path_free(path);
    }

    ini_free(current_ini);
    current_ini = ini;
    snprintf(current_language, sizeof(current_language), "%s", language);
    return true;
}

bool localization_init(const char *storage_prefix, const char *language) {
    free(language_directory);
    path_t *path = path_init(storage_prefix, LANGUAGE_DIRECTORY);
    if (!path) {
        debugf("[LANGUAGE] Failed to create language directory path\n");
        language_directory = NULL;
        return false;
    }
    language_directory = strdup(path_get(path));
    path_free(path);
    if (!language_directory) {
        debugf("[LANGUAGE] Failed to allocate language directory path\n");
        return false;
    }

    scan_languages();
    if (localization_select_language(language)) {
        return true;
    }

    debugf("[LANGUAGE] Language '%s' unavailable; using English\n", language ? language : "");
    localization_select_language("en");
    return false;
}

const char *localization_get(const char *key) {
    const char *fallback = key;
    for (size_t i = 0; i < sizeof(english_strings) / sizeof(english_strings[0]); i++) {
        if (strcmp(english_strings[i].key, key) == 0) {
            fallback = english_strings[i].value;
            break;
        }
    }

    const char *value = current_ini
        ? ini_get_string(current_ini, "strings", key, fallback)
        : fallback;
    if (!current_ini || !strstr(value, "\\n")) {
        return value;
    }

    char *decoded = translated_text[translated_text_index++ % 4];
    size_t output = 0;
    while (*value && output < sizeof(translated_text[0]) - 1) {
        if (value[0] == '\\' && value[1] == 'n') {
            decoded[output++] = '\n';
            value += 2;
        } else {
            decoded[output++] = *value++;
        }
    }
    decoded[output] = '\0';
    return decoded;
}

int localization_language_count(void) {
    return language_count;
}

int localization_language_index(const char *language) {
    if (!language) {
        return -1;
    }
    for (int i = 0; i < language_count; i++) {
        if (strcmp(language_codes[i], language) == 0) {
            return i;
        }
    }
    return -1;
}

const char *localization_language_code(int index) {
    if (index < 0 || index >= language_count) {
        return "en";
    }
    return language_codes[index];
}

const char *localization_language_name(void) {
    const char *fallback = strcmp(current_language, "en") == 0 ? "English" : current_language;
    return current_ini
        ? ini_get_string(current_ini, "language", "name", fallback)
        : fallback;
}
