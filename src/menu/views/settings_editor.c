/**
 * @file settings_editor.c
 * @brief The Menu pane of the Settings tab.
 * @ingroup view
 *
 * Edits the values in @ref settings_t. This is a settings pane rather than a
 * standalone view; the Settings tab in settings_tab.c arranges it.
 */

#include <stdbool.h>
#include <stddef.h>
#include <stdio.h>
#include <string.h>

#include "../sound.h"
#include "../localization.h"
#include "../settings.h"
#include "../ui_components/constants.h"
#include "../../utils/utils.h"
#include "views.h"

/** @brief Marks a setting that is not a simple boolean toggle. */
#define NO_BOOL_OFFSET  ((size_t) -1)

/** @brief Declare a boolean setting bound to a field of @ref settings_t. */
#define BOOL_SETTING(label, field, flags) \
    { (label), NULL, offsetof(settings_t, field), (flags) }

/** @brief Side effects a setting has beyond writing its own value. */
enum {
    SETTING_RELOAD_BROWSER  = (1 << 0),  /**< Browser contents depend on this setting. */
    SETTING_UPDATE_SFX      = (1 << 1),  /**< Apply to the sound effect mixer. */
    SETTING_UPDATE_BGM      = (1 << 2),  /**< Apply to the background music mixer. */
    SETTING_CONFIRM_PAL60   = (1 << 3),  /**< Needs the PAL60 warning before applying. */
    SETTING_CONFIRM_RESET   = (1 << 4),  /**< Needs the reset confirmation before applying. */
    SETTING_CLEAR_BACKGROUND = (1 << 5), /**< Acts on press rather than toggling. */
    SETTING_CLEAR_AUTOLOAD  = (1 << 6), /**< Disable autoload and clear its target. */
    SETTING_CLEAR_GRID_CACHE = (1 << 7), /**< Delete the Grid index. */
    SETTING_GRID            = (1 << 8), /**< Hidden when Grid is disabled. */
    SETTING_LANGUAGE        = (1 << 9), /**< Cycles available language files. */
};

typedef const char *(*setting_value_fn)(menu_t *menu);

typedef struct {
    const char *label;
    /** @brief Formats the value column, or NULL for a boolean setting. */
    setting_value_fn value;
    /** @brief Offset of the bool inside @ref settings_t, or @ref NO_BOOL_OFFSET. */
    size_t bool_offset;
    unsigned flags;
} setting_descriptor_t;

static int selected_row;
static bool show_reset_confirm_message;
static bool show_reset_complete_message;
static bool show_pal60_confirm_message;
static bool pal60_target;


static const char *format_switch (bool state) {
    return localization_get(state ? "settings.on" : "settings.off");
}

static const char *format_clear_action (menu_t *menu) {
    (void) menu;
    return localization_get("settings.action_clear");
}

static const char *format_boot_view (menu_t *menu) {
    return localization_get(menu->settings.boot_into_grid ? "settings.grid" : "settings.files");
}

static const char *format_reset_action (menu_t *menu) {
    (void) menu;
    return localization_get("settings.action_reset");
}

static const char *format_language (menu_t *menu) {
    (void) menu;
    return localization_language_name();
}

/** @brief Read only: set from the Files context menu. */
static const char *format_grid_directory (menu_t *menu) {
    return menu->settings.grid_directory;
}

/** @brief Read only: the default directory is configured in menu/config.ini. */
static const char *format_default_directory (menu_t *menu) {
    return menu->settings.default_directory;
}

#ifdef FEATURE_AUTOLOAD_ROM_ENABLED
/** @brief Show the active ROM target; the value column truncates it with ellipses. */
static const char *format_autoload (menu_t *menu) {
    static char target[1024];
    const char *directory = menu->settings.rom_autoload_path;
    const char *filename = menu->settings.rom_autoload_filename;

    if (!menu->settings.rom_autoload_enabled || !filename || !filename[0]) {
        return localization_get("settings.none");
    }
    if (!directory) {
        directory = "";
    }
    size_t length = strlen(directory);
    snprintf(target, sizeof(target), "%s%s%s", directory,
             length && directory[length - 1] == '/' ? "" : "/", filename);
    return target;
}
#endif

static const setting_descriptor_t settings[] = {
    { "settings.language", format_language, NO_BOOL_OFFSET, SETTING_LANGUAGE },
    { "settings.boot_into", format_boot_view, offsetof(settings_t, boot_into_grid), SETTING_GRID },
    { "settings.default_directory", format_default_directory, NO_BOOL_OFFSET, 0 },
    { "settings.grid_library", format_grid_directory, NO_BOOL_OFFSET, SETTING_GRID },
    BOOL_SETTING("settings.show_hidden_files", show_protected_entries, SETTING_RELOAD_BROWSER),
    BOOL_SETTING("settings.sound_effects", soundfx_enabled, SETTING_UPDATE_SFX),
    BOOL_SETTING("settings.background_music", bgm_enabled, SETTING_UPDATE_BGM),
    BOOL_SETTING("settings.use_saves_folder", use_saves_folder, 0),
    BOOL_SETTING("settings.show_saves_folder", show_saves_folder, SETTING_RELOAD_BROWSER),
    BOOL_SETTING("settings.show_save_files", show_save_files, SETTING_RELOAD_BROWSER),
    BOOL_SETTING("settings.show_cheat_files", show_cheat_files, SETTING_RELOAD_BROWSER),
    BOOL_SETTING("settings.pal60_mode", pal60_enabled, SETTING_CONFIRM_PAL60),
    BOOL_SETTING("settings.wrap_file_list", wrap_file_list_scrolling, 0),
#ifdef FEATURE_AUTOLOAD_ROM_ENABLED
    { "settings.autoload_rom", format_autoload, NO_BOOL_OFFSET, SETTING_CLEAR_AUTOLOAD },
    BOOL_SETTING("settings.rom_loading_bar", loading_progress_bar_enabled, 0),
#else
    BOOL_SETTING("settings.fast_reboot_rom", rom_fast_reboot_enabled, 0),
#endif
#ifdef BETA_SETTINGS
    BOOL_SETTING("settings.hide_rom_extensions", show_browser_file_extensions, SETTING_RELOAD_BROWSER),
    BOOL_SETTING("settings.hide_rom_tags", show_browser_rom_tags, 0),
    BOOL_SETTING("settings.rumble_feedback", rumble_enabled, 0),
#endif
    { "settings.grid_cache", view_grid_cache_summary, NO_BOOL_OFFSET, SETTING_CLEAR_GRID_CACHE | SETTING_GRID },
    { "settings.remove_background", format_clear_action, NO_BOOL_OFFSET, SETTING_CLEAR_BACKGROUND },
    { "settings.reset_to_defaults", format_reset_action, NO_BOOL_OFFSET, SETTING_CONFIRM_RESET },
};

#define SETTING_COUNT ((int) (sizeof(settings) / sizeof(settings[0])))

static bool setting_visible (menu_t *menu, int row) {
    return menu->grid_enabled || !(settings[row].flags & SETTING_GRID);
}

/** @brief The nearest visible row from @p row in direction @p step, or -1. */
static int visible_row_from (menu_t *menu, int row, int step) {
    for (; row >= 0 && row < SETTING_COUNT; row += step) {
        if (setting_visible(menu, row)) {
            return row;
        }
    }
    return -1;
}

/**
 * @brief Resolve the boolean a setting is bound to.
 */
static bool *setting_value_ptr (menu_t *menu, const setting_descriptor_t *setting) {
    return (bool *) ((char *) &menu->settings + setting->bool_offset);
}

static const char *setting_value (menu_t *menu, const setting_descriptor_t *setting) {
    if (setting->value) {
        return setting->value(menu);
    }
    return format_switch(*setting_value_ptr(menu, setting));
}

/**
 * @brief Apply PAL60 to the video timing, then persist it.
 *
 * PAL60 only exists on PAL consoles, so the setting is forced off elsewhere.
 * Switching between PAL60 (60Hz) and PAL (50Hz) takes effect without a reboot.
 */
static void apply_pal60 (menu_t *menu, bool enabled) {
    if (get_tv_type() == TV_PAL) {
        // FIXME: Confirm the picture is visible after enabling PAL60; on timeout,
        // restore PAL 50Hz before saving. The warning before switching does not
        // establish that the display supports the new timing.
        vi_set_timing_preset(enabled ? &VI_TIMING_PAL60 : &VI_TIMING_PAL);
        menu->settings.pal60_enabled = enabled;
    } else {
        menu->settings.pal60_enabled = false;
    }
    settings_save(&menu->settings);
}

/**
 * @brief Act on the selected setting.
 *
 * Settings that need confirmation only raise their dialog here; they are
 * applied once the dialog is accepted.
 */
static void setting_activate (menu_t *menu) {
    const setting_descriptor_t *setting = &settings[selected_row];
    bool *value;

    if (setting->flags & SETTING_LANGUAGE) {
        int count = localization_language_count();
        int index = localization_language_index(menu->settings.language);
        int direction = menu->actions.go_left ? -1 : 1;
        if (count < 2) {
            return;
        }
        index = (index + direction + count) % count;
        const char *code = localization_language_code(index);
        char *language = strdup(code);
        if (!language) {
            debugf("[SETTINGS] Failed to allocate selected language\n");
            return;
        }
        if (localization_select_language(code)) {
            free(menu->settings.language);
            menu->settings.language = language;
            settings_save(&menu->settings);
        } else {
            free(language);
        }
        return;
    }

    if (setting->flags & SETTING_CONFIRM_RESET) {
        show_reset_confirm_message = true;
        return;
    }

    if (setting->flags & SETTING_CLEAR_BACKGROUND) {
        ui_components_background_clear();
        theme_custom_clear_background_image();
        settings_save(&menu->settings);
        return;
    }

    if (setting->flags & SETTING_CLEAR_GRID_CACHE) {
        view_grid_clear_cache(menu);
        return;
    }

#ifdef FEATURE_AUTOLOAD_ROM_ENABLED
    if (setting->flags & SETTING_CLEAR_AUTOLOAD) {
        menu->settings.rom_autoload_enabled = false;
        /* Keep the allocated strings; an already-empty target needs no write. */
        if (menu->settings.rom_autoload_path && menu->settings.rom_autoload_path[0]) {
            menu->settings.rom_autoload_path[0] = '\0';
        }
        if (menu->settings.rom_autoload_filename && menu->settings.rom_autoload_filename[0]) {
            menu->settings.rom_autoload_filename[0] = '\0';
        }
        settings_save(&menu->settings);
        return;
    }
#endif

    /* Read only rows have nothing to toggle. */
    if (setting->bool_offset == NO_BOOL_OFFSET) {
        return;
    }

    value = setting_value_ptr(menu, setting);

    if (setting->flags & SETTING_CONFIRM_PAL60) {
        pal60_target = !*value;
        show_pal60_confirm_message = true;
        return;
    }

    *value = !*value;

    if (setting->flags & SETTING_RELOAD_BROWSER) {
        menu->browser.reload = true;
    }
    if (setting->flags & SETTING_UPDATE_SFX) {
        sound_use_sfx(*value);
    }
    if (setting->flags & SETTING_UPDATE_BGM) {
        sound_use_bgm(*value);
    }

    settings_save(&menu->settings);
}

/**
 * @brief Whether the selected setting responds to Left / Right as well as A.
 *
 * Toggles are adjustable in place; actions such as "Reset to Defaults" are not,
 * so that scrolling past them cannot trigger them by accident.
 */
static bool setting_is_toggle (void) {
    return settings[selected_row].bool_offset != NO_BOOL_OFFSET
        || (settings[selected_row].flags & SETTING_LANGUAGE);
}

static void pane_enter (menu_t *menu) {
    selected_row = visible_row_from(menu, 0, 1);
    show_reset_confirm_message = false;
    show_reset_complete_message = false;
    show_pal60_confirm_message = false;
}

static bool pane_process (menu_t *menu) {
    if (show_pal60_confirm_message) {
        if (menu->actions.enter) {
            apply_pal60(menu, pal60_target);
            show_pal60_confirm_message = false;
            sound_play_effect(SFX_SETTING);
        } else if (menu->actions.back) {
            show_pal60_confirm_message = false;
            sound_play_effect(SFX_EXIT);
        }
        return true;
    }

    if (show_reset_confirm_message) {
        if (menu->actions.enter) {
            settings_reset_to_defaults();
            show_reset_confirm_message = false;
            show_reset_complete_message = true;
            sound_play_effect(SFX_ENTER);
        } else if (menu->actions.back) {
            show_reset_confirm_message = false;
            sound_play_effect(SFX_EXIT);
        }
        return true;
    }

    if (show_reset_complete_message) {
        if (menu->actions.enter || menu->actions.back) {
            show_reset_complete_message = false;
            sound_play_effect(SFX_EXIT);
        }
        return true;
    }

    int previous_row = visible_row_from(menu, selected_row - 1, -1);
    int next_row = visible_row_from(menu, selected_row + 1, 1);

    if (menu->actions.back) {
        return false;
    } else if (menu->actions.go_up && previous_row >= 0) {
        selected_row = previous_row;
        sound_play_effect(SFX_CURSOR);
    } else if (menu->actions.go_down && next_row >= 0) {
        selected_row = next_row;
        sound_play_effect(SFX_CURSOR);
    } else if (menu->actions.enter || ((menu->actions.go_left || menu->actions.go_right) && setting_is_toggle())) {
        setting_activate(menu);
        sound_play_effect(SFX_SETTING);
    }

    return true;
}

static void pane_draw (menu_t *menu, bool focused) {
    int rows[SETTING_COUNT];
    int row_count = 0;
    int selected = 0;

    for (int i = 0; i < SETTING_COUNT; i++) {
        if (setting_visible(menu, i)) {
            if (i == selected_row) {
                selected = row_count;
            }
            rows[row_count++] = i;
        }
    }

    int first = MIN(MAX(selected - (SETTINGS_ROWS / 2), 0), MAX(row_count - SETTINGS_ROWS, 0));
    int y = SETTINGS_PANE_Y0 + 4;

    for (int i = first; (i < row_count) && (i < first + SETTINGS_ROWS); i++) {
        const setting_descriptor_t *setting = &settings[rows[i]];
        ui_components_settings_row_draw(
            y, localization_get(setting->label), setting_value(menu, setting),
            focused && (selected_row == rows[i])
        );
        y += SETTINGS_ROW_HEIGHT;
    }
}

static void pane_overlay (menu_t *menu) {
    if (show_pal60_confirm_message) {
        ui_components_messagebox_draw(
            "%s", localization_get("settings.pal60_warning")
        );
    } else if (show_reset_confirm_message) {
        ui_components_messagebox_draw("%s", localization_get("settings.reset_confirmation"));
    } else if (show_reset_complete_message) {
        ui_components_messagebox_draw("%s", localization_get("settings.reset_complete"));
    }
}

static bool pane_blocks_tabs (menu_t *menu) {
    (void) menu;
    return show_pal60_confirm_message || show_reset_confirm_message || show_reset_complete_message;
}

static const char *pane_hint (menu_t *menu, settings_hint_t slot) {
    if (settings[selected_row].flags & (SETTING_CLEAR_AUTOLOAD | SETTING_CLEAR_GRID_CACHE)) {
        switch (slot) {
            case SETTINGS_HINT_LEFT: return localization_get("settings.hint_clear");
            case SETTINGS_HINT_CENTER: return localization_get("settings.hint_choose");
            default: return NULL;
        }
    }
    switch (slot) {
        case SETTINGS_HINT_LEFT: return localization_get("settings.hint_change");
        case SETTINGS_HINT_CENTER: return localization_get("settings.hint_adjust");
        default: return NULL;
    }
}

const settings_pane_t settings_pane_menu = {
    .label = "Menu",
    .enter = pane_enter,
    .process = pane_process,
    .draw = pane_draw,
    .overlay = pane_overlay,
    .blocks_tabs = pane_blocks_tabs,
    .hint = pane_hint,
};
