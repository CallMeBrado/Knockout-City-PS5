#include "koc_picture.h"
#include <fcntl.h>
#include <stdio.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>

#define HOME "prefixes/knockout-city/drive_c/users/prospero/AppData/Local/KnockoutCity"

/* As the game writes its save/local.save itself; the numbers are the video settings. */
static const char SETTINGS[] =
    "{\n"
    "\t\"$debug_type_name\": \"_vmarshal_image_t\",\n"
    "\t\"vtable\": \"00000000-00000000-62b93ebb-b5ebc0e9\",\n"
    "\t\"version\": \"vjson-1\",\n"
    "\t\"imports\": [\n"
    "\t\t\"00000001-00000000-c110a825-f62426ff\",\n"
    "\t\t\"00000001-00000000-0b4c27a7-c6c4628d\",\n"
    "\t\t\"6a0d1b1c-3e540a08-187eeff0-01d5e76a\",\n"
    "\t\t\"6a0d1b1c-36e80a08-95d2a939-01d5e77b\",\n"
    "\t\t\"6a0d1b1c-3e0c0a08-69f8baa5-01d67a45\"\n"
    "\t],\n"
    "\t\"exports\": [\n"
    "\t\t\"5e723fff-ffffc5be-d90c3647-01dd9814\"\n"
    "\t],\n"
    "\t\"segments\": [\n"
    "\t\t{\n"
    "\t\t\t\"$debug_type_name\": \"_vmarshal_segment_t\",\n"
    "\t\t\t\"name\": \"default\",\n"
    "\t\t\t\"size\": 1108,\n"
    "\t\t\t\"alignment\": 8,\n"
    "\t\t\t\"exported_objects\": [\n"
    "\t\t\t\t{\n"
    "\t\t\t\t\t\"$debug_type_name\": \"_vlevel_t\",\n"
    "\t\t\t\t\t\"$guid\": \"5e723fff-ffffc5be-d90c3647-01dd9814\",\n"
    "\t\t\t\t\t\"vtable\": \"00000001-00000000-c110a825-f62426ff\",\n"
    "\t\t\t\t\t\"path\": \"/out/save/local.save\",\n"
    "\t\t\t\t\t\"entities\": [\n"
    "\t\t\t\t\t\t{\n"
    "\t\t\t\t\t\t\t\"$debug_type_name\": \"_ventity_data_t\",\n"
    "\t\t\t\t\t\t\t\"vtable\": \"00000001-00000000-0b4c27a7-c6c4628d\",\n"
    "\t\t\t\t\t\t\t\"name\": \"global\",\n"
    "\t\t\t\t\t\t\t\"guid\": \"6a0d1b1c-3e540a08-e83d0c58-01d5e769\",\n"
    "\t\t\t\t\t\t\t\"components\": [\n"
    "\t\t\t\t\t\t\t\t{\n"
    "\t\t\t\t\t\t\t\t\t\"$debug_type_name\": \"global_save_data.vscript\",\n"
    "\t\t\t\t\t\t\t\t\t\"vtable\": \"6a0d1b1c-3e540a08-187eeff0-01d5e76a\",\n"
    "\t\t\t\t\t\t\t\t\t\"$guid\": \"6a0d1b1c-3e540a08-f0116a35-01d5e769\",\n"
    "\t\t\t\t\t\t\t\t\t\"version\": 12\n"
    "\t\t\t\t\t\t\t\t},\n"
    "\t\t\t\t\t\t\t\t{\n"
    "\t\t\t\t\t\t\t\t\t\"$debug_type_name\": \"graphics_user_settings_data.vscript\",\n"
    "\t\t\t\t\t\t\t\t\t\"vtable\": \"6a0d1b1c-36e80a08-95d2a939-01d5e77b\",\n"
    "\t\t\t\t\t\t\t\t\t\"$guid\": \"6a0d1b1c-36e80a08-95fe9212-01d5e77b\",\n"
    "\t\t\t\t\t\t\t\t\t\"antialiasing_mode\": %d,\n"
    "\t\t\t\t\t\t\t\t\t\t\"ssao_enabled_toggle\": %d,\n"
    "\t\t\t\t\t\t\t\t\t\t\"vsync_enabled_level\": %d,\n"
    "\t\t\t\t\t\t\t\t\t\t\"dynamic_resolution_enabled_toggle\": %d,\n"
    "\t\t\t\t\t\t\t\t\t\t\"lighting_quality_level\": %d,\n"
    "\t\t\t\t\t\t\t\t\t\t\"shadow_quality_level\": %d,\n"
    "\t\t\t\t\t\t\t\t\t\t\"dof_enabled_toggle\": %d,\n"
    "\t\t\t\t\t\t\t\t\t\t\"aniso_quality_level\": %d,\n"
    "\t\t\t\t\t\t\t\t\t\t\"initialized\": true\n"
    "\t\t\t\t\t\t\t\t},\n"
    "\t\t\t\t\t\t\t\t{\n"
    "\t\t\t\t\t\t\t\t\t\"$debug_type_name\": \"local_user_settings_data.vscript\",\n"
    "\t\t\t\t\t\t\t\t\t\"vtable\": \"6a0d1b1c-3e0c0a08-69f8baa5-01d67a45\",\n"
    "\t\t\t\t\t\t\t\t\t\"$guid\": \"6a0d1b1c-3e0c0a08-2fdd027b-01d67a4e\",\n"
    "\t\t\t\t\t\t\t\t\t\"mouse_cam_sensitivity\": 250,\n"
    "\t\t\t\t\t\t\t\t\t\"mouse_flick_sensitivity\": 35,\n"
    "\t\t\t\t\t\t\t\t\t\"voip_devices_initialized\": 1,\n"
    "\t\t\t\t\t\t\t\t\t\"initialized\": 1\n"
    "\t\t\t\t\t\t\t\t}\n"
    "\t\t\t\t\t\t\t],\n"
    "\t\t\t\t\t\t\t\"is_local_only\": true\n"
    "\t\t\t\t\t\t}\n"
    "\t\t\t\t\t]\n"
    "\t\t\t\t}\n"
    "\t\t\t]\n"
    "\t\t}\n"
    "\t]\n"
    "}";

/* fullscreen_behavior_flags: 4 is the game's Fullscreen, 12 its Borderless. The size counts per display: the TV with
 * 120 Hz, without it, and what the game finds when it can't tell. */
#define DISPLAY(key) "\t\t\t\t\t{\n\t\t\t\t\t\t\"display_key\": \"" key "\",\n\t\t\t\t\t\t\"last_used_time\": 0,\n" \
    "\t\t\t\t\t\t\"fullscreen_exclusive_width\": %d,\n\t\t\t\t\t\t\"fullscreen_exclusive_height\": %d,\n" \
    "\t\t\t\t\t\t\"fullscreen_exclusive_hz\": %d,\n\t\t\t\t\t\t\"fps_cap_level\": 0\n\t\t\t\t\t}"
static const char WINDOW[] =
    "{\n\t\"entries\": [\n\t\t{\n\t\t\t\"app_type\": \"game\",\n\t\t\t\"window_index\": 0,\n\t\t\t\"window_prefs\": {\n"
    "\t\t\t\t\"window_state_flags\": 4,\n\t\t\t\t\"fullscreen_behavior_flags\": 4,\n"
    "\t\t\t\t\"windowed_x\": 0,\n\t\t\t\t\"windowed_y\": 0,\n\t\t\t\t\"windowed_width\": %d,\n\t\t\t\t\"windowed_height\": %d,\n"
    "\t\t\t\t\"per_display_prefs\": [\n" DISPLAY("3840x2160@120Hz") ",\n" DISPLAY("3840x2160@60Hz") ",\n" DISPLAY("1920x1080@60Hz")
    "\n\t\t\t\t]\n\t\t\t}\n\t\t}\n\t]\n}\n";

/* Shadows: 0 low to 3 very high. Lighting: 0 or 1. Smoothing of edges: 1 is the cheap kind (FXAA). */
static const struct { int width, height, effects, lighting, shadows, aniso; } PICTURES[KOC_PICTURES] = {
    [KOC_PICTURE_FPS]         = { 1920, 1080, 0, 0, 0, 0 },
    [KOC_PICTURE_PERFORMANCE] = { 2560, 1440, 0, 0, 0, 0 },
    [KOC_PICTURE_QUALITY]     = { 3840, 2160, 1, 1, 2, 4 },
};

int koc_picture_there(const char *folder)
{
    char path[512];
    snprintf(path, sizeof(path), "%s/" HOME "/save/local.save", folder);
    return !access(path, F_OK);
}

/* Whole beside the old one, then in its place. */
static int put(const char *folder, const char *name, const char *text)
{
    char path[512], fresh[520]; size_t left = strlen(text); int file, bad;
    snprintf(path, sizeof(path), "%s/" HOME "/%s", folder, name);
    for (char *at = path + strlen(folder) + 1; (at = strchr(at, '/')); at++) { *at = 0; (void)mkdir(path, 0777); *at = '/'; }
    snprintf(fresh, sizeof(fresh), "%s.new", path); (void)unlink(fresh);
    if ((file = open(fresh, O_WRONLY | O_CREAT | O_EXCL, 0666)) < 0) return -1;
    while (left) { long wrote = (long)write(file, text, left); if (wrote <= 0) break; text += wrote; left -= (size_t)wrote; }
    bad = left != 0; bad |= close(file) != 0;
    if (bad || rename(fresh, path)) { (void)unlink(fresh); return -1; }
    return 0;
}

int koc_picture_set(const char *folder, KocPicture picture)
{
    static char text[4096];
    const int w = PICTURES[picture].width, h = PICTURES[picture].height, on = PICTURES[picture].effects;
    int n = snprintf(text, sizeof(text), WINDOW, w, h, w, h, 120, w, h, 60, w > 1920 ? 1920 : w, h > 1080 ? 1080 : h, 60);
    if (n < 0 || n >= (int)sizeof(text) || put(folder, "window-layout.json", text)) return -1;
    n = snprintf(text, sizeof(text), SETTINGS, 1, on, 0, 0, PICTURES[picture].lighting, PICTURES[picture].shadows, on, PICTURES[picture].aniso);
    return n < 0 || n >= (int)sizeof(text) || put(folder, "save/local.save", text) ? -1 : 0;
}
