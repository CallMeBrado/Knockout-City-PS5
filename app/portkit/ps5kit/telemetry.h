/* SPDX-License-Identifier: GPL-3.0-or-later */
/* Anonymous reports to the callmebrado-logs server (its README has the API): whether the game is
 * running, the port version, the run's log and a small screenshot now and then. From the Pokopia
 * port (gfx-bridge/telemetry.c, 1.3.7), with the project name, version, data folder and the
 * "is it on" switch supplied by the port. See docs/TELEMETRY.md. */
#ifndef PS5KIT_TELEMETRY_H
#define PS5KIT_TELEMETRY_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

typedef struct {
    const char *project;  /* the server's project name: a-z, 0-9, -, up to 40 ("waw-ps5") */
    const char *version;  /* the port's version ("0.1.0") */
    const char *data_dir; /* the port's folder on the console ("/data/waw"): install-id.txt and an
                           * optional telemetry-server.txt (host[:port]) for testing on the LAN */
    const char *host;     /* NULL: logs.callmebrado.xyz (port 80, plain HTTP) */
    /* Whether the player has reports on ("Send anonymous logs"); asked once a second, so switching
     * it off stops everything, live view included. NULL: always on. */
    bool (*enabled)(void);
    /* Optional: false pauses live view (during online play, say). Reports go on. NULL: always. */
    bool (*live_allowed)(void);
    /* Optional: the status line while in game ("58 fps, 720p"). NULL: the FPS. */
    void (*detail)(char *out, size_t size);
} Ps5kitTelemetryConfig;

/* Call once at start-up, before anything else here. The config's strings must stay valid. */
void ps5kit_telemetry_configure(const Ps5kitTelemetryConfig *config);

/* Remember this run's log file. Starts nothing: start-up stays as it is. */
void ps5kit_telemetry_set_log(const char *log_path);

/* Called by the present loop for every frame shown; the reporting thread starts once frames
 * have been shown for 30 seconds, well after the game's start-up burst of thread creation. */
void ps5kit_telemetry_frame(void);

/* Frames shown so far and the last one-second FPS sample (set by the present loop). */
extern volatile uint64_t ps5kit_telemetry_frames;
extern volatile double ps5kit_telemetry_fps;
extern volatile double ps5kit_telemetry_fg_fps; /* frames shown with frame generation, 0 when off */

/* The GPU the graphics driver reports: sent with the console model. */
void ps5kit_telemetry_set_gpu(const char *name, uint32_t vendor_id, uint32_t device_id);

/* The newest notice from the server (ASCII); ps5kit_notice_seq changes when a new one should show. */
extern char ps5kit_notice_text[128];
extern volatile unsigned ps5kit_notice_seq;
/* Copies a notice that has not been taken yet and returns true, once per notice. Call it only while a
 * notice may show ("Notifications" on, not in an online match): one that arrives meanwhile waits, and a
 * newer one replaces it. Show it for about eight seconds (ps5kit_notice_draw, osk.h). */
bool ps5kit_notice_take(char *out, size_t size);

/* Port settings > Updates: the newest release on GitHub (the server answers from its GITHUB_REPOS
 * entry for the project). The text is valid once the state is CURRENT or AVAILABLE;
 * ps5kit_update_seq changes whenever the state does. */
enum { PS5KIT_UPDATE_CHECKING, PS5KIT_UPDATE_CURRENT, PS5KIT_UPDATE_AVAILABLE, PS5KIT_UPDATE_FAILED,
       PS5KIT_UPDATE_OFF };
extern char ps5kit_update_latest[24];
extern char ps5kit_update_notes[2600];
extern volatile unsigned ps5kit_update_state;
extern volatile unsigned ps5kit_update_seq;
/* Check now instead of at the next 30-minute check; at most once every ten seconds. The menu calls it
 * when the Updates page opens. */
void ps5kit_telemetry_check_update(void);

/* Silent thumbnails: the reporting thread sets `requested`; the port's present thread copies the
 * next game frame, shrinks it into `rgb` (at most 480 x 360) once that frame's fence has signalled,
 * and sets `ready`. Nothing is drawn or waited for, so the game shows no sign of it.
 * Live view: with want_raw set, the present thread only hands over the copied frame (raw, raw_w x
 * raw_h, 4 bytes a pixel, BGRA when raw_bgra) and the reporting thread shrinks it; valid until the
 * next request. A port that never fills it just sends no screenshots. */
enum { PS5KIT_THUMB_MAX_W = 480, PS5KIT_THUMB_MAX_H = 360 };
typedef struct {
    volatile int requested, ready;
    uint32_t width, height;
    unsigned char rgb[PS5KIT_THUMB_MAX_W * PS5KIT_THUMB_MAX_H * 3];
    volatile int want_raw;
    const unsigned char *raw;
    uint32_t raw_w, raw_h;
    int raw_bgra;
} Ps5kitThumbnail;
extern Ps5kitThumbnail ps5kit_thumbnail;

/* The game stopped on purpose (an unhandled call, say): reported as "stopped" with the reason. */
void ps5kit_telemetry_stopped(const char *reason);

/* From the fatal signal handler, just before the process ends: one last report, with the end
 * of the log, if reporting is on. Uses no locks or allocation. closing: the player closed the
 * game (SIGTERM) rather than a crash. */
void ps5kit_telemetry_final(int closing);

#ifdef __cplusplus
}
#endif
#endif
