/* SPDX-License-Identifier: GPL-3.0-or-later */
/* Data-driven port settings; the file format is Pokopia's port-settings.ini ("key = value"). */
#include "ps5kit/settings.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

void ps5kit_settings_init(Ps5kitSettings *settings, const Ps5kitSettingDef *defs, unsigned count)
{
    memset(settings, 0, sizeof *settings);
    settings->defs = defs;
    settings->count = count < PS5KIT_MAX_SETTINGS ? count : PS5KIT_MAX_SETTINGS;
    for (unsigned i = 0; i < settings->count; ++i)
        settings->values[i] = defs[i].def;
}

int ps5kit_settings_index(const Ps5kitSettings *settings, const char *key)
{
    for (unsigned i = 0; key && i < settings->count; ++i)
        if (!strcmp(settings->defs[i].key, key))
            return (int)i;
    return -1;
}

int ps5kit_settings_get(const Ps5kitSettings *settings, const char *key)
{
    const int i = ps5kit_settings_index(settings, key);
    return i < 0 ? 0 : settings->values[i];
}

bool ps5kit_settings_valid(const Ps5kitSettingDef *def, int value)
{
    switch (def->kind) {
    case PS5KIT_SETTING_TOGGLE:
        return value == 0 || value == 1;
    case PS5KIT_SETTING_CHOICE:
        for (unsigned i = 0; i < def->count; ++i)
            if (def->values[i] == value)
                return true;
        return false;
    case PS5KIT_SETTING_RANGE:
        return value >= def->min && value <= def->max && (def->step <= 1 || (value - def->min) % def->step == 0);
    case PS5KIT_SETTING_ACTION:
        return value == 0;
    }
    return false;
}

bool ps5kit_settings_set(Ps5kitSettings *settings, const char *key, int value)
{
    const int i = ps5kit_settings_index(settings, key);
    if (i < 0 || !ps5kit_settings_valid(&settings->defs[i], value))
        return false;
    settings->values[i] = value;
    return true;
}

void ps5kit_settings_load(Ps5kitSettings *settings, const char *path)
{
    for (unsigned i = 0; i < settings->count; ++i)
        settings->values[i] = settings->defs[i].def;
    FILE *file = fopen(path, "r");
    if (!file)
        return;
    char line[160];
    while (fgets(line, sizeof line, file)) {
        char key[48];
        int value;
        if (sscanf(line, " %47[a-z0-9_] = %d", key, &value) == 2)
            (void)ps5kit_settings_set(settings, key, value);
    }
    fclose(file);
}

bool ps5kit_settings_save(const Ps5kitSettings *settings, const char *path, const char *header)
{
    char temp[512];
    snprintf(temp, sizeof temp, "%s.tmp", path);
    FILE *file = fopen(temp, "w");
    if (!file)
        return false;
    if (header)
        fprintf(file, "# %s\n", header);
    for (unsigned i = 0; i < settings->count; ++i) {
        const Ps5kitSettingDef *def = &settings->defs[i];
        if (def->kind == PS5KIT_SETTING_ACTION)
            continue;
        if (def->kind == PS5KIT_SETTING_CHOICE) {
            fprintf(file, "# %s:", def->label);
            for (unsigned j = 0; j < def->count; ++j)
                fprintf(file, "%s %d %s", j ? "," : "", def->values[j], def->names[j]);
            fputc('\n', file);
        } else if (def->kind == PS5KIT_SETTING_RANGE) {
            fprintf(file, "# %s: %d to %d\n", def->label, def->min, def->max);
        }
        fprintf(file, "%s = %d\n", def->key, settings->values[i]);
    }
    const bool ok = fclose(file) == 0;
    if (!ok)
        return false;
#ifdef _WIN32
    remove(path); /* rename does not replace on Windows */
#endif
    return rename(temp, path) == 0;
}

bool ps5kit_settings_inactive(const Ps5kitSettings *settings, unsigned index)
{
    if (index >= settings->count || !settings->defs[index].depends_on)
        return false;
    const int other = ps5kit_settings_index(settings, settings->defs[index].depends_on);
    return other >= 0 && settings->values[other] != settings->defs[index].depends_value;
}

/* --- the common entries -------------------------------------------------------------------------- */

static const char *const on_off[] = {"Off", "On"};
const Ps5kitSettingDef ps5kit_setting_fps_counter = {
    .key = "fps_counter", .label = "FPS counter", .kind = PS5KIT_SETTING_TOGGLE, .def = 1, .names = on_off};
const Ps5kitSettingDef ps5kit_setting_debug_info = {
    .key = "debug_info", .label = "Debug info", .kind = PS5KIT_SETTING_TOGGLE, .def = 0, .names = on_off};

/* Pokopia R96: 60 -> Uncapped -> 30 in menu order. 0 is uncapped: up to the display's refresh,
 * 120 Hz where the title declares high frame rate and the TV runs at 120. */
static const int cap_values[] = {60, 0, 30};
static const char *const cap_names[] = {"60 fps", "Uncapped", "30 fps"};
const Ps5kitSettingDef ps5kit_setting_frame_cap = {.key = "frame_cap", .label = "Frame rate cap",
    .kind = PS5KIT_SETTING_CHOICE, .def = 60, .values = cap_values, .names = cap_names, .count = 3};

static const int upscaler_values[] = {PS5KIT_UPSCALER_FSR, PS5KIT_UPSCALER_BILINEAR};
static const char *const upscaler_names[] = {"FSR 1", "Bilinear"};
const Ps5kitSettingDef ps5kit_setting_upscaler = {.key = "upscaler", .label = "Upscaler",
    .kind = PS5KIT_SETTING_CHOICE, .def = PS5KIT_UPSCALER_FSR, .values = upscaler_values, .names = upscaler_names,
    .count = 2};

static const int sharpness_values[] = {0, 1, 2, 3, 4};
static const char *const sharpness_names[] = {"Soft", "Low", "Medium", "High", "Max"};
const Ps5kitSettingDef ps5kit_setting_sharpness = {.key = "sharpness", .label = "FSR sharpness",
    .kind = PS5KIT_SETTING_CHOICE, .def = 3, .values = sharpness_values, .names = sharpness_names, .count = 5,
    .depends_on = "upscaler", .depends_value = PS5KIT_UPSCALER_FSR};

const Ps5kitSettingDef ps5kit_setting_anonymous_logs = {.key = "anonymous_logs", .label = "Send anonymous logs",
    .kind = PS5KIT_SETTING_TOGGLE, .def = 1, .names = on_off, .note = "Shares game data"};
/* The server's messages on screen; they arrive with the reports, so they need them on. */
const Ps5kitSettingDef ps5kit_setting_notifications = {.key = "notifications", .label = "Notifications",
    .kind = PS5KIT_SETTING_TOGGLE, .def = 1, .names = on_off, .depends_on = "anonymous_logs", .depends_value = 1};

static const int prompt_values[] = {PS5KIT_PROMPTS_PLAYSTATION, PS5KIT_PROMPTS_ORIGINAL};
Ps5kitSettingDef ps5kit_setting_prompts(const char *original_name)
{
    /* the names array must outlive the call: one per process is enough (ports call this once) */
    static const char *names[2] = {"PlayStation", "Original"};
    if (original_name)
        names[1] = original_name;
    return (Ps5kitSettingDef){.key = "prompts", .label = "Button prompts", .kind = PS5KIT_SETTING_CHOICE,
                              .def = PS5KIT_PROMPTS_PLAYSTATION, .values = prompt_values, .names = names, .count = 2};
}

static const int confirm_values[] = {PS5KIT_CONFIRM_CIRCLE, PS5KIT_CONFIRM_CROSS};
static const char *const confirm_names[] = {"Circle", "Cross"};
Ps5kitSettingDef ps5kit_setting_confirm(int def)
{
    return (Ps5kitSettingDef){.key = "confirm", .label = "Confirm button", .kind = PS5KIT_SETTING_CHOICE,
                              .def = def, .values = confirm_values, .names = confirm_names, .count = 2};
}

float ps5kit_settings_rcas_stops(unsigned level)
{
    static const float stops[PS5KIT_SHARPNESS_LEVELS] = {2.0f, 1.0f, 0.5f, 0.25f, 0.0f};
    return stops[level < PS5KIT_SHARPNESS_LEVELS ? level : 3];
}
