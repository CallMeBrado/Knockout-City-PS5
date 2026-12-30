/* SPDX-License-Identifier: GPL-3.0-or-later */
/* The port's own settings (not the game's): a list the port declares, kept in an ini file and
 * changed in the port menu (menu.h). From the Pokopia port's port_settings.c, made data-driven so
 * each port lists its own options; the common ones are below as ready-made entries. */
#ifndef PS5KIT_SETTINGS_H
#define PS5KIT_SETTINGS_H

#include <stdbool.h>

#ifdef __cplusplus
extern "C" {
#endif

typedef enum {
    PS5KIT_SETTING_TOGGLE, /* 0 or 1, shown Off/On (or names[0]/names[1]) */
    PS5KIT_SETTING_CHOICE, /* one of values[0..count-1], shown as names[i]; A and Right step forward */
    PS5KIT_SETTING_RANGE,  /* min..max in steps of step, shown as the number and unit */
    PS5KIT_SETTING_ACTION, /* no value: A tells the port (Ps5kitMenu.action); names[0] is shown */
} Ps5kitSettingKind;

typedef struct {
    const char *key;   /* ini key: a-z, 0-9, _ */
    const char *label; /* menu label */
    Ps5kitSettingKind kind;
    int def;
    int min, max, step;       /* RANGE */
    const int *values;        /* CHOICE: the stored values, in menu order */
    const char *const *names; /* CHOICE: one per value; TOGGLE: optional {off, on}; ACTION: {shown} */
    unsigned count;           /* CHOICE: entries in values and names */
    const char *unit;         /* RANGE: shown after the number ("%", " deg") */
    const char *depends_on;   /* greyed out unless that setting's value is depends_value */
    int depends_value;
    bool restart;             /* read at boot: the menu says a change applies after a restart */
    const char *note;         /* optional: a short line shown at the top while this one is selected */
} Ps5kitSettingDef;

enum { PS5KIT_MAX_SETTINGS = 32 };

typedef struct {
    const Ps5kitSettingDef *defs;
    unsigned count;
    int values[PS5KIT_MAX_SETTINGS];
} Ps5kitSettings;

/* defs must stay valid; at most PS5KIT_MAX_SETTINGS are used. Values start at their defaults. */
void ps5kit_settings_init(Ps5kitSettings *settings, const Ps5kitSettingDef *defs, unsigned count);
int ps5kit_settings_index(const Ps5kitSettings *settings, const char *key); /* -1 when unknown */
int ps5kit_settings_get(const Ps5kitSettings *settings, const char *key);   /* 0 when unknown */
bool ps5kit_settings_valid(const Ps5kitSettingDef *def, int value);
bool ps5kit_settings_set(Ps5kitSettings *settings, const char *key, int value); /* false: rejected */
/* Missing or unreadable file: defaults. Unknown keys and bad values are ignored. */
void ps5kit_settings_load(Ps5kitSettings *settings, const char *path);
/* Written to path.tmp, then renamed over path. header: a comment line, or NULL. */
bool ps5kit_settings_save(const Ps5kitSettings *settings, const char *path, const char *header);
/* Whether a setting is greyed out by its depends_on. */
bool ps5kit_settings_inactive(const Ps5kitSettings *settings, unsigned index);

/* --- the common entries, as in Pokopia's Port settings ------------------------------------- */
enum { PS5KIT_PROMPTS_PLAYSTATION, PS5KIT_PROMPTS_ORIGINAL };
enum { PS5KIT_CONFIRM_CIRCLE, PS5KIT_CONFIRM_CROSS };
enum { PS5KIT_UPSCALER_FSR, PS5KIT_UPSCALER_BILINEAR };
enum { PS5KIT_SHARPNESS_LEVELS = 5 };
extern const Ps5kitSettingDef ps5kit_setting_fps_counter;    /* "fps_counter", on */
extern const Ps5kitSettingDef ps5kit_setting_debug_info;     /* "debug_info", off */
extern const Ps5kitSettingDef ps5kit_setting_frame_cap;      /* "frame_cap": 60, 0 (uncapped), 30 */
extern const Ps5kitSettingDef ps5kit_setting_upscaler;       /* "upscaler": FSR 1, bilinear */
extern const Ps5kitSettingDef ps5kit_setting_sharpness;      /* "sharpness": 0..4, with FSR only */
extern const Ps5kitSettingDef ps5kit_setting_anonymous_logs; /* "anonymous_logs", on (telemetry.h) */
extern const Ps5kitSettingDef ps5kit_setting_notifications;  /* "notifications", on; needs anonymous_logs */
/* Button prompts: PlayStation or the game's own; original_name is "Xbox", "Nintendo"... Confirm
 * button: Circle or Cross. Made by the port, since the defaults differ per game. */
Ps5kitSettingDef ps5kit_setting_prompts(const char *original_name);
Ps5kitSettingDef ps5kit_setting_confirm(int def);
/* FSR RCAS sharpness in stops below the maximum for a level. */
float ps5kit_settings_rcas_stops(unsigned level);

#ifdef __cplusplus
}
#endif
#endif
