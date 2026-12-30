/* SPDX-License-Identifier: GPL-3.0-or-later */
/* The kit's pad-driven UI, drawn into plain pixel buffers the port composites over the game:
 * the on-screen keyboard and the drawing helpers from the Pokopia port (gfx-bridge/osk.c), and a
 * settings menu driven by the port's own setting list (settings.h). */
#include "ps5kit/osk.h"
#include "ps5kit/menu.h"
#include "ps5kit/pad.h"
#include "osk_font.h"

#include <stdio.h>
#include <string.h>

/* ------------------------------------------------------------------ layout */

typedef enum { KEY_CHAR, KEY_DELETE, KEY_SHIFT, KEY_SPACE, KEY_OK } KeyKind;
typedef struct {
    KeyKind kind;
    char normal, shifted;
    float weight;
} Key;

static const char *const char_rows[4][2] = {
    {"1234567890-", "!@#$%^&*()_"},
    {"qwertyuiop/", "QWERTYUIOP\\"},
    {"asdfghjkl:'", "ASDFGHJKL;\""},
    {"zxcvbnm,.?!", "ZXCVBNM<>=+"},
};
enum { ROWS = 5, MAX_KEYS = 12 };

static unsigned row_keys(unsigned row, Key *keys)
{
    if (row < 4) {
        unsigned count = 0;
        for (const char *c = char_rows[row][0], *s = char_rows[row][1]; *c; ++c, ++s)
            keys[count++] = (Key){KEY_CHAR, *c, *s, 1.0f};
        if (row == 0)
            keys[count++] = (Key){KEY_DELETE, 0, 0, 1.6f};
        return count;
    }
    keys[0] = (Key){KEY_SHIFT, 0, 0, 2.0f};
    keys[1] = (Key){KEY_SPACE, ' ', ' ', 6.5f};
    keys[2] = (Key){KEY_OK, 0, 0, 2.5f};
    return 3;
}

/* Key rectangles in panel coordinates. */
typedef struct {
    int x, y, w, h;
} Rect;

typedef struct {
    float scale;
    int margin, top, key_h, gap;
} Metrics;

static Metrics metrics(unsigned width)
{
    const float s = (float)width / 3840.0f;
    return (Metrics){s, (int)(150 * s), (int)(70 * s), (int)(150 * s), (int)(18 * s)};
}

static Rect key_rect(const Metrics *m, unsigned width, unsigned row, unsigned index)
{
    Key keys[MAX_KEYS];
    const unsigned count = row_keys(row, keys);
    float total = 0;
    for (unsigned i = 0; i < count; ++i)
        total += keys[i].weight;
    const float span = (float)(width - 2 * m->margin - (int)(count - 1) * m->gap);
    float x = (float)m->margin;
    for (unsigned i = 0; i < index; ++i)
        x += span * keys[i].weight / total + (float)m->gap;
    return (Rect){(int)x, m->top + (int)row * (m->key_h + m->gap), (int)(span * keys[index].weight / total),
                  m->key_h};
}

/* ------------------------------------------------------------------- input */

void ps5kit_osk_init(Ps5kitOsk *osk, const char *title, unsigned max_length, unsigned min_length, bool confirm_cross)
{
    memset(osk, 0, sizeof *osk);
    osk->confirm_cross = confirm_cross;
    osk->max_length = max_length && max_length <= PS5KIT_OSK_TEXT ? max_length : 16;
    osk->min_length = min_length <= osk->max_length ? min_length : 0;
    strncpy(osk->title, title && *title ? title : "Enter text", PS5KIT_OSK_TITLE);
    osk->row = 1;
}

static void move(Ps5kitOsk *osk, int dx, int dy)
{
    Key keys[MAX_KEYS];
    if (dx) {
        const unsigned count = row_keys(osk->row, keys);
        osk->key = (osk->key + count + (unsigned)dx) % count;
    }
    if (dy) {
        const Metrics m = metrics(3840);
        const Rect from = key_rect(&m, 3840, osk->row, osk->key);
        const int center = from.x + from.w / 2;
        osk->row = (osk->row + ROWS + (unsigned)dy) % ROWS;
        const unsigned count = row_keys(osk->row, keys);
        unsigned best = 0;
        int best_distance = 1 << 30;
        for (unsigned i = 0; i < count; ++i) {
            const Rect r = key_rect(&m, 3840, osk->row, i);
            const int d = r.x + r.w / 2 - center;
            if ((d < 0 ? -d : d) < best_distance) {
                best_distance = d < 0 ? -d : d;
                best = i;
            }
        }
        osk->key = best;
    }
}

static void type_char(Ps5kitOsk *osk, char c)
{
    if (osk->length < osk->max_length) {
        osk->text[osk->length++] = c;
        osk->text[osk->length] = 0;
    }
}

static void backspace(Ps5kitOsk *osk)
{
    if (osk->length)
        osk->text[--osk->length] = 0;
}

Ps5kitOskState ps5kit_osk_input(Ps5kitOsk *osk, uint64_t buttons, uint64_t previous, int lx, int ly,
                                  uint64_t now_ms, bool *changed)
{
    const uint64_t pressed = buttons & ~previous;
    const uint64_t A = osk->confirm_cross ? PS5KIT_PAD_CROSS : PS5KIT_PAD_CIRCLE;
    const uint64_t B = osk->confirm_cross ? PS5KIT_PAD_CIRCLE : PS5KIT_PAD_CROSS;
    *changed = false;
    /* Direction from the d-pad or the left stick, repeating while held. */
    int dx = 0, dy = 0;
    if ((buttons & PS5KIT_PAD_LEFT) || lx < -16000)
        dx = -1;
    else if ((buttons & PS5KIT_PAD_RIGHT) || lx > 16000)
        dx = 1;
    if ((buttons & PS5KIT_PAD_UP) || ly > 16000)
        dy = -1;
    else if ((buttons & PS5KIT_PAD_DOWN) || ly < -16000)
        dy = 1;
    if (dx || dy) {
        const bool fresh = dx != osk->held_dx || dy != osk->held_dy;
        if (fresh || now_ms >= osk->next_repeat_ms) {
            move(osk, dx, dy);
            osk->next_repeat_ms = now_ms + (fresh ? 380 : 90);
            *changed = true;
        }
    }
    osk->held_dx = dx;
    osk->held_dy = dy;

    if (pressed & A) {
        Key keys[MAX_KEYS];
        row_keys(osk->row, keys);
        const Key *key = &keys[osk->key];
        switch (key->kind) {
        case KEY_CHAR:
        case KEY_SPACE:
            type_char(osk, osk->shift ? key->shifted : key->normal);
            break;
        case KEY_DELETE:
            backspace(osk);
            break;
        case KEY_SHIFT:
            osk->shift = !osk->shift;
            break;
        case KEY_OK:
            if (osk->length >= osk->min_length)
                return PS5KIT_OSK_DONE;
            break;
        }
        *changed = true;
    }
    if (pressed & B) {
        backspace(osk);
        *changed = true;
    }
    if (pressed & PS5KIT_PAD_TRIANGLE) {
        osk->shift = !osk->shift;
        *changed = true;
    }
    if (pressed & PS5KIT_PAD_SQUARE) {
        type_char(osk, ' ');
        *changed = true;
    }
    if ((pressed & PS5KIT_PAD_OPTIONS) && osk->length >= osk->min_length)
        return PS5KIT_OSK_DONE;
    if (pressed & PS5KIT_PAD_TOUCH_PAD)
        return PS5KIT_OSK_CANCELLED;
    return PS5KIT_OSK_OPEN;
}

/* ----------------------------------------------------------------- drawing */

typedef struct {
    uint8_t *pixels;
    unsigned width, height;
    bool bgra;
} Canvas;

typedef struct {
    uint8_t r, g, b;
} Color;

static void put(const Canvas *c, int x, int y, Color color, unsigned alpha)
{
    if (x < 0 || y < 0 || (unsigned)x >= c->width || (unsigned)y >= c->height || !alpha)
        return;
    uint8_t *p = c->pixels + ((size_t)y * c->width + (size_t)x) * 4;
    const uint8_t r = c->bgra ? p[2] : p[0], b = c->bgra ? p[0] : p[2];
    const unsigned a = alpha > 255 ? 255 : alpha, ia = 255 - a;
    const uint8_t nr = (uint8_t)((color.r * a + r * ia + 127) / 255);
    const uint8_t ng = (uint8_t)((color.g * a + p[1] * ia + 127) / 255);
    const uint8_t nb = (uint8_t)((color.b * a + b * ia + 127) / 255);
    p[c->bgra ? 2 : 0] = nr;
    p[1] = ng;
    p[c->bgra ? 0 : 2] = nb;
    p[3] = 255;
}

static void fill(const Canvas *c, int x, int y, int w, int h, Color color)
{
    for (int j = y < 0 ? 0 : y; j < y + h && (unsigned)j < c->height; ++j) {
        uint8_t *row = c->pixels + (size_t)j * c->width * 4;
        for (int i = x < 0 ? 0 : x; i < x + w && (unsigned)i < c->width; ++i) {
            uint8_t *p = row + (size_t)i * 4;
            p[c->bgra ? 2 : 0] = color.r;
            p[1] = color.g;
            p[c->bgra ? 0 : 2] = color.b;
            p[3] = 255;
        }
    }
}

/* Rounded rectangle with antialiased corners. */
static void round_rect(const Canvas *c, int x, int y, int w, int h, int radius, Color color)
{
    for (int j = 0; j < h; ++j) {
        for (int i = 0; i < w; ++i) {
            const int cx = i < radius ? radius - i : i >= w - radius ? i - (w - radius - 1) : 0;
            const int cy = j < radius ? radius - j : j >= h - radius ? j - (h - radius - 1) : 0;
            unsigned alpha = 255;
            if (cx && cy) {
                const float d = (float)(cx * cx + cy * cy);
                const float r2 = (float)(radius * radius);
                if (d > r2 + radius)
                    continue;
                if (d > r2 - radius)
                    alpha = (unsigned)(255.0f * (r2 + radius - d) / (2.0f * radius));
            }
            put(c, x + i, y + j, color, alpha);
        }
    }
}

static int text_width(const char *text, float scale)
{
    float w = 0;
    for (const char *t = text; *t; ++t)
        if (*t >= 32 && *t < 127)
            w += osk_glyphs[*t - 32].advance * scale;
    return (int)w;
}

/* Text with its baseline at y (scaled from the atlas by sampling). */
static void draw_text(const Canvas *c, int x, int y, const char *text, float scale, Color color)
{
    float pen = (float)x;
    for (const char *t = text; *t; ++t) {
        if (*t < 32 || *t >= 127)
            continue;
        const unsigned g = (unsigned)(*t - 32);
        const int cell_w = (int)(osk_glyphs[g].width * scale), cell_h = (int)(OSK_FONT_CELL * scale);
        const int left = (int)(pen - osk_glyphs[g].origin * scale);
        const int top = y - (int)(OSK_FONT_BASELINE * scale);
        for (int j = 0; j < cell_h; ++j) {
            const unsigned sy = (unsigned)((float)j / scale);
            for (int i = 0; i < cell_w; ++i) {
                const unsigned sx = (unsigned)((float)i / scale);
                if (sx >= osk_glyphs[g].width || sy >= OSK_FONT_CELL)
                    continue;
                put(c, left + i, top + j, color,
                    osk_font_atlas[sy * OSK_FONT_ATLAS_WIDTH + osk_glyphs[g].x + sx]);
            }
        }
        pen += osk_glyphs[g].advance * scale;
    }
}

/* A small dark disc with a white PlayStation symbol, for the button legend. */
static void button_icon(const Canvas *c, int cx, int cy, int r, char symbol)
{
    const Color dark = {60, 62, 72}, white = {255, 255, 255};
    for (int j = -r - 1; j <= r + 1; ++j)
        for (int i = -r - 1; i <= r + 1; ++i) {
            const float d = (float)(i * i + j * j);
            if (d <= (float)(r * r))
                put(c, cx + i, cy + j, dark, 255);
            else if (d <= (float)((r + 1) * (r + 1)))
                put(c, cx + i, cy + j, dark, 128);
        }
    const int k = r / 2, w = r / 6 > 2 ? r / 6 : 2;
    for (int t = -k; t <= k; ++t)
        for (int s = -w / 2; s <= w / 2; ++s) {
            switch (symbol) {
            case 'x':
                put(c, cx + t + s, cy + t, white, 255);
                put(c, cx + t + s, cy - t, white, 255);
                break;
            case 's':
                put(c, cx + t, cy - k + s, white, 255);
                put(c, cx + t, cy + k + s, white, 255);
                put(c, cx - k + s, cy + t, white, 255);
                put(c, cx + k + s, cy + t, white, 255);
                break;
            default:
                break;
            }
        }
    if (symbol == 'o') {
        for (int j = -k - w; j <= k + w; ++j)
            for (int i = -k - w; i <= k + w; ++i) {
                const float d = (float)(i * i + j * j);
                if (d <= (float)((k + w / 2) * (k + w / 2)) && d >= (float)((k - w / 2) * (k - w / 2)))
                    put(c, cx + i, cy + j, white, 255);
            }
    }
    if (symbol == 't') {
        const int top = cy - k, base = cy + k * 3 / 4;
        for (int y = top; y <= base; ++y) {
            const int half = (y - top) * k / (base - top > 0 ? base - top : 1);
            for (int s = -w / 2; s <= w / 2; ++s) {
                put(c, cx - half + s, y, white, 255);
                put(c, cx + half + s, y, white, 255);
            }
        }
        for (int x = -k; x <= k; ++x)
            for (int s = -w / 2; s <= w / 2; ++s)
                put(c, cx + x, base + s, white, 255);
    }
}

void ps5kit_osk_draw(const Ps5kitOsk *osk, uint8_t *pixels, unsigned width, unsigned top, unsigned bottom,
                      bool bgra, uint64_t now_ms)
{
    const Metrics m = metrics(width);
    const float s = m.scale;
    const Color band = {38, 52, 128}, white = {255, 255, 255}, panel = {214, 217, 224}, key_bg = {247, 248, 250},
                special_bg = {196, 200, 210}, ink = {52, 54, 64}, select = {0, 168, 255}, ok_bg = {48, 112, 232},
                muted = {150, 154, 164};

    /* Title band: the prompt, the text field and its count. */
    const Canvas head = {pixels, width, top, bgra};
    fill(&head, 0, 0, (int)width, (int)top, band);
    draw_text(&head, (int)(140 * s), (int)(110 * s), osk->title, 0.8f * s, white);
    const int field_x = (int)(width / 2 - 900 * s), field_w = (int)(1800 * s), field_y = (int)(260 * s);
    draw_text(&head, field_x + (int)(20 * s), field_y - (int)(20 * s), osk->text, 1.0f * s, white);
    if ((now_ms / 500) % 2 == 0) {
        const int cursor_x = field_x + (int)(20 * s) + text_width(osk->text, s) + (int)(6 * s);
        fill(&head, cursor_x, field_y - (int)(80 * s), (int)(5 * s) + 1, (int)(90 * s), white);
    }
    fill(&head, field_x, field_y + (int)(10 * s), field_w, (int)(5 * s) + 1, white);
    char count[24];
    unsigned n = osk->length, digits[8], d = 0;
    do {
        digits[d++] = n % 10;
        n /= 10;
    } while (n && d < 8);
    unsigned at = 0;
    while (d)
        count[at++] = (char)('0' + digits[--d]);
    count[at++] = '/';
    n = osk->max_length;
    do {
        digits[d++] = n % 10;
        n /= 10;
    } while (n && d < 8);
    while (d)
        count[at++] = (char)('0' + digits[--d]);
    count[at] = 0;
    draw_text(&head, field_x + field_w - text_width(count, 0.6f * s), field_y + (int)(70 * s), count, 0.6f * s, white);

    /* Keyboard panel. */
    const Canvas kb = {pixels + (size_t)width * top * 4, width, bottom, bgra};
    fill(&kb, 0, 0, (int)width, (int)bottom, panel);
    const int radius = (int)(18 * s);
    for (unsigned row = 0; row < ROWS; ++row) {
        Key keys[MAX_KEYS];
        const unsigned count_keys = row_keys(row, keys);
        for (unsigned i = 0; i < count_keys; ++i) {
            const Rect r = key_rect(&m, width, row, i);
            const bool selected = row == osk->row && i == osk->key;
            const bool ok_enabled = osk->length >= osk->min_length;
            Color bg = keys[i].kind == KEY_CHAR || keys[i].kind == KEY_SPACE ? key_bg : special_bg;
            Color fg = ink;
            if (keys[i].kind == KEY_OK) {
                bg = ok_enabled ? ok_bg : special_bg;
                fg = ok_enabled ? white : muted;
            }
            if (keys[i].kind == KEY_SHIFT && osk->shift)
                bg = (Color){150, 190, 255};
            if (selected) {
                round_rect(&kb, r.x - (int)(8 * s), r.y - (int)(8 * s), r.w + (int)(16 * s), r.h + (int)(16 * s),
                           radius + (int)(8 * s), select);
            }
            round_rect(&kb, r.x, r.y, r.w, r.h, radius, bg);
            char label[8] = {0};
            const char *text = label;
            switch (keys[i].kind) {
            case KEY_CHAR:
                label[0] = osk->shift ? keys[i].shifted : keys[i].normal;
                break;
            case KEY_DELETE:
                text = "Del";
                break;
            case KEY_SHIFT:
                text = "Shift";
                break;
            case KEY_SPACE:
                text = "Space";
                break;
            case KEY_OK:
                text = "OK";
                break;
            }
            const float ts = (keys[i].kind == KEY_CHAR ? 0.95f : 0.75f) * s;
            draw_text(&kb, r.x + (r.w - text_width(text, ts)) / 2, r.y + r.h / 2 + (int)(24 * s), text, ts, fg);
        }
    }

    /* Button legend along the bottom. */
    const int legend_y = (int)bottom - (int)(95 * s), icon_r = (int)(30 * s);
    /* R92: the button acting as A (Circle, or Cross when swapped) selects. */
    const bool cross = osk->confirm_cross;
    const struct {
        char symbol;
        const char *label;
    } legend[] = {{cross ? 'x' : 'o', "Select"}, {cross ? 'o' : 'x', "Delete"}, {'t', "Shift"}, {'s', "Space"},
                  {0, "OPTIONS  OK"}, {0, "Touch pad  Cancel"}};
    int x = m.margin;
    for (unsigned i = 0; i < sizeof legend / sizeof legend[0]; ++i) {
        if (legend[i].symbol) {
            button_icon(&kb, x + icon_r, legend_y, icon_r, legend[i].symbol);
            x += 2 * icon_r + (int)(16 * s);
        }
        draw_text(&kb, x, legend_y + (int)(20 * s), legend[i].label, 0.6f * s, ink);
        x += text_width(legend[i].label, 0.6f * s) + (int)(80 * s);
    }
}

/* ------------------------------------------------------------------- port menu */
/* Pokopia's R92 port menu, listing a port's own settings (settings.h). Rows: the settings, then
 * Updates (when shown), then Close. */

#include "ps5kit/telemetry.h"

static unsigned menu_rows(const Ps5kitMenu *menu)
{
    return menu->values.count + (menu->show_updates ? 1u : 0u) + 1u;
}

/* Weak: a test or port that stands in for telemetry.c need not have it. */
extern void ps5kit_telemetry_check_update(void) __attribute__((weak));

static void menu_open_updates(Ps5kitMenu *menu)
{
    menu->updates = true;
    menu->scroll = 0;
    if (ps5kit_telemetry_check_update)
        ps5kit_telemetry_check_update();
}

static bool menu_is_updates(const Ps5kitMenu *menu, unsigned row)
{
    return menu->show_updates && row == menu->values.count;
}

static bool menu_is_close(const Ps5kitMenu *menu, unsigned row)
{
    return row + 1 == menu_rows(menu);
}

void ps5kit_menu_init(Ps5kitMenu *menu, const Ps5kitSettings *settings, const char *title, bool confirm_cross)
{
    *menu = (Ps5kitMenu){.values = *settings, .title = title ? title : "Port settings",
                         .confirm_cross = confirm_cross, .action = -1};
}

/* Moves a value by step (-1/+1). A toggle flips either way; a choice cycles; a range stops at its
 * ends with Left/Right (wrap: A wraps round from the top). */
static void menu_change(Ps5kitMenu *menu, int step, bool wrap)
{
    if (menu->row >= menu->values.count)
        return;
    const Ps5kitSettingDef *def = &menu->values.defs[menu->row];
    int *value = &menu->values.values[menu->row];
    switch (def->kind) {
    case PS5KIT_SETTING_TOGGLE:
        *value = !*value;
        break;
    case PS5KIT_SETTING_CHOICE: {
        unsigned at = 0;
        for (unsigned i = 0; i < def->count; ++i)
            if (def->values[i] == *value)
                at = i;
        at = (at + def->count + (unsigned)(step + (int)def->count)) % def->count;
        *value = def->values[at];
        break;
    }
    case PS5KIT_SETTING_RANGE: {
        const int s = def->step > 0 ? def->step : 1;
        int next = *value + step * s;
        if (next > def->max)
            next = wrap ? def->min : def->max;
        if (next < def->min)
            next = def->min;
        *value = next;
        break;
    }
    case PS5KIT_SETTING_ACTION:
        menu->action = (int)menu->row;
        break;
    }
}

/* --- the Updates page's release notes, word-wrapped. Laid out in the 1600-wide panel's units at
 * NOTES_SCALE and drawn scaled, so input (scrolling) and drawing agree on the lines. */
enum { NOTES_MAX_LINES = 160, NOTES_VISIBLE = 13 };
#define NOTES_SCALE 0.52f
#define NOTES_ROOM 1300

typedef struct {
    const char *start;
    unsigned length;
    bool indent; /* a list item's second and later lines */
} NotesLine;

static int span_width(const char *text, size_t length, float scale)
{
    float w = 0;
    for (size_t i = 0; i < length; ++i)
        if (text[i] >= 32 && text[i] < 127)
            w += osk_glyphs[text[i] - 32].advance * scale;
    return (int)w;
}

static unsigned notes_lines(NotesLine *lines)
{
    const char *notes = ps5kit_update_notes;
    const int indent = span_width("- ", 2, NOTES_SCALE);
    unsigned count = 0;
    while (*notes && count < NOTES_MAX_LINES) {
        const char *end = strchr(notes, '\n');
        if (!end)
            end = notes + strlen(notes);
        if (end == notes) /* a blank line between paragraphs */
            lines[count++] = (NotesLine){notes, 0, false};
        const char *at = notes;
        bool first = true;
        while (at < end && count < NOTES_MAX_LINES) {
            const bool hanging = !first && notes[0] == '-' && notes[1] == ' ';
            const int room = NOTES_ROOM - (hanging ? indent : 0);
            const char *cut = at, *p = at;
            while (p < end) { /* take whole words while they fit */
                const char *word_end = p;
                while (word_end < end && *word_end != ' ')
                    ++word_end;
                if (span_width(at, (size_t)(word_end - at), NOTES_SCALE) > room && cut > at)
                    break;
                cut = word_end;
                p = word_end;
                while (p < end && *p == ' ')
                    ++p;
                if (span_width(at, (size_t)(cut - at), NOTES_SCALE) > room)
                    break; /* one word longer than the line: it gets the line to itself */
            }
            lines[count++] = (NotesLine){at, (unsigned)(cut - at), hanging};
            at = cut;
            while (at < end && *at == ' ')
                ++at;
            first = false;
        }
        notes = *end ? end + 1 : end;
    }
    return count;
}

static unsigned notes_last_scroll(void)
{
    if (__atomic_load_n(&ps5kit_update_state, __ATOMIC_ACQUIRE) != PS5KIT_UPDATE_AVAILABLE)
        return 0;
    static NotesLine lines[NOTES_MAX_LINES];
    const unsigned count = notes_lines(lines);
    return count > NOTES_VISIBLE ? count - NOTES_VISIBLE : 0;
}

/* A thick stroke from (x0, y0) to (x1, y1): discs along the line. */
static void stroke(const Canvas *c, int x0, int y0, int x1, int y1, int r, Color color)
{
    const int dx = x1 - x0, dy = y1 - y0;
    const int steps = (dx < 0 ? -dx : dx) > (dy < 0 ? -dy : dy) ? (dx < 0 ? -dx : dx) : (dy < 0 ? -dy : dy);
    for (int t = 0; t <= steps; ++t) {
        const int cx = x0 + (steps ? dx * t / steps : 0), cy = y0 + (steps ? dy * t / steps : 0);
        for (int j = -r; j <= r; ++j)
            for (int i = -r; i <= r; ++i)
                if (i * i + j * j <= r * r)
                    put(c, cx + i, cy + j, color, 255);
    }
}

static void disc(const Canvas *c, int cx, int cy, int r, Color color)
{
    for (int j = -r - 1; j <= r + 1; ++j)
        for (int i = -r - 1; i <= r + 1; ++i) {
            const float d = (float)(i * i + j * j);
            if (d <= (float)(r * r))
                put(c, cx + i, cy + j, color, 255);
            else if (d <= (float)((r + 1) * (r + 1)))
                put(c, cx + i, cy + j, color, 128);
        }
}

Ps5kitMenuState ps5kit_menu_input(Ps5kitMenu *menu, uint64_t buttons, uint64_t previous, int lx, int ly,
                                  uint64_t now_ms, bool *changed)
{
    const uint64_t pressed = buttons & ~previous;
    const uint64_t A = menu->confirm_cross ? PS5KIT_PAD_CROSS : PS5KIT_PAD_CIRCLE;
    const uint64_t B = menu->confirm_cross ? PS5KIT_PAD_CIRCLE : PS5KIT_PAD_CROSS;
    *changed = false;
    int dx = 0, dy = 0;
    if ((buttons & PS5KIT_PAD_LEFT) || lx < -16000)
        dx = -1;
    else if ((buttons & PS5KIT_PAD_RIGHT) || lx > 16000)
        dx = 1;
    if ((buttons & PS5KIT_PAD_UP) || ly > 16000)
        dy = -1;
    else if ((buttons & PS5KIT_PAD_DOWN) || ly < -16000)
        dy = 1;
    const bool fresh = dx != menu->held_dx || dy != menu->held_dy;
    const bool step = (dx || dy) && (fresh || now_ms >= menu->next_repeat_ms);
    menu->held_dx = dx;
    menu->held_dy = dy;

    if (menu->updates) { /* the Updates page: back returns to the list, Up/Down scroll the notes */
        if (pressed & (A | B)) {
            menu->updates = false;
            *changed = true;
            return PS5KIT_MENU_OPEN;
        }
        if (pressed & (PS5KIT_PAD_OPTIONS | PS5KIT_PAD_TOUCH_PAD))
            return PS5KIT_MENU_CLOSED;
        if (step && dy) {
            const unsigned last = notes_last_scroll();
            const unsigned next = dy < 0 ? (menu->scroll ? menu->scroll - 1 : 0) : (menu->scroll < last ? menu->scroll + 1 : last);
            *changed = next != menu->scroll;
            menu->scroll = next;
            menu->next_repeat_ms = now_ms + (fresh ? 380 : 120);
        }
        return PS5KIT_MENU_OPEN;
    }

    if (pressed & (B | PS5KIT_PAD_OPTIONS | PS5KIT_PAD_TOUCH_PAD))
        return PS5KIT_MENU_CLOSED;
    const unsigned rows = menu_rows(menu);
    if (step) {
        if (dy) {
            menu->row = (menu->row + rows + (unsigned)(dy + (int)rows)) % rows;
        } else if (menu->row < menu->values.count && !ps5kit_settings_inactive(&menu->values, menu->row) &&
                   menu->values.defs[menu->row].kind != PS5KIT_SETTING_ACTION) {
            menu_change(menu, dx, false);
        } else if (dx > 0 && menu_is_updates(menu, menu->row)) {
            menu_open_updates(menu);
        }
        menu->next_repeat_ms = now_ms + (fresh ? 380 : (dy ? 120 : 250));
        *changed = true;
    }
    if (pressed & A) {
        if (menu_is_close(menu, menu->row))
            return PS5KIT_MENU_CLOSED;
        if (menu_is_updates(menu, menu->row)) {
            menu_open_updates(menu);
        } else if (!ps5kit_settings_inactive(&menu->values, menu->row)) {
            menu_change(menu, 1, true);
        }
        *changed = true;
    }
    return PS5KIT_MENU_OPEN;
}

static const char *menu_value(const Ps5kitMenu *menu, unsigned row, char *buffer, size_t size)
{
    if (menu_is_updates(menu, row)) {
        switch (__atomic_load_n(&ps5kit_update_state, __ATOMIC_ACQUIRE)) {
        case PS5KIT_UPDATE_CURRENT: return "Up to date";
        case PS5KIT_UPDATE_AVAILABLE:
            snprintf(buffer, size, "%s available", ps5kit_update_latest);
            return buffer;
        case PS5KIT_UPDATE_FAILED: return "Couldn't check";
        case PS5KIT_UPDATE_OFF: return "Off";
        default: return "Checking...";
        }
    }
    if (row >= menu->values.count)
        return "";
    const Ps5kitSettingDef *def = &menu->values.defs[row];
    const int value = menu->values.values[row];
    switch (def->kind) {
    case PS5KIT_SETTING_TOGGLE:
        return def->names ? def->names[value != 0] : value ? "On" : "Off";
    case PS5KIT_SETTING_CHOICE:
        for (unsigned i = 0; i < def->count; ++i)
            if (def->values[i] == value)
                return def->names[i];
        return "?";
    case PS5KIT_SETTING_RANGE:
        snprintf(buffer, size, "%d%s", value, def->unit ? def->unit : "");
        return buffer;
    case PS5KIT_SETTING_ACTION:
        return def->names ? def->names[0] : "Go";
    }
    return "";
}

/* Port settings > Updates: a check mark when this is the newest version, else the new version and
 * its release notes (scrolled with Up/Down). Drawn below the header band, panel already filled. */
static void updates_page_draw(const Ps5kitMenu *menu, const Canvas *c, float s, int border, int head)
{
    const Color white = {255, 255, 255}, ink = {52, 54, 64}, muted = {110, 114, 126}, box = {247, 248, 250},
                green = {38, 166, 91}, accent = {0, 140, 230}, band = {38, 52, 128};
    const int width = (int)c->width, height = (int)c->height;
    const int top = border + head, x = (int)(60 * s), w = width - 2 * x;
    const unsigned state = __atomic_load_n(&ps5kit_update_state, __ATOMIC_ACQUIRE);
    const char *version = menu->version ? menu->version : "dev";
    char line[200];
    if (state == PS5KIT_UPDATE_AVAILABLE) {
        snprintf(line, sizeof line, "Version %s is available", ps5kit_update_latest);
        draw_text(c, x, top + (int)(110 * s), line, 0.85f * s, band);
        snprintf(line, sizeof line, "You have %s. %s", version, menu->update_how ? menu->update_how : "");
        draw_text(c, x, top + (int)(180 * s), line, 0.55f * s, ink);
        const int bx = x, by = top + (int)(230 * s), bw = w, bh = height - by - (int)(140 * s);
        round_rect(c, bx, by, bw, bh, (int)(16 * s), box);
        draw_text(c, bx + (int)(40 * s), by + (int)(70 * s), "What's new", 0.62f * s, accent);
        static NotesLine lines[NOTES_MAX_LINES];
        const unsigned count = notes_lines(lines);
        const unsigned last = count > NOTES_VISIBLE ? count - NOTES_VISIBLE : 0;
        const unsigned first = menu->scroll < last ? menu->scroll : last;
        const int line_h = (int)(66 * s), indent = (int)((float)span_width("- ", 2, NOTES_SCALE) * s);
        int y = by + (int)(150 * s);
        for (unsigned i = first; i < count && i < first + NOTES_VISIBLE; ++i, y += line_h) {
            const unsigned n = lines[i].length < sizeof line - 1 ? lines[i].length : (unsigned)sizeof line - 1;
            memcpy(line, lines[i].start, n);
            line[n] = '\0';
            draw_text(c, bx + (int)(40 * s) + (lines[i].indent ? indent : 0), y, line, NOTES_SCALE * s, ink);
        }
        if (!count)
            draw_text(c, bx + (int)(40 * s), y, "No notes for this version.", NOTES_SCALE * s, muted);
        if (first > 0)
            draw_text(c, bx + bw - (int)(40 * s) - text_width("More above", 0.45f * s), by + (int)(66 * s),
                      "More above", 0.45f * s, muted);
        if (first < last)
            draw_text(c, bx + bw - (int)(40 * s) - text_width("More below", 0.45f * s), by + bh - (int)(24 * s),
                      "More below", 0.45f * s, muted);
    } else {
        const int cy = top + (height - top) / 2 - (int)(150 * s), cx = width / 2;
        if (state == PS5KIT_UPDATE_CURRENT) {
            const int r = (int)(110 * s);
            disc(c, cx, cy, r, green);
            const int t = (int)(13 * s) + 1;
            stroke(c, cx - r * 45 / 100, cy + r * 2 / 100, cx - r * 12 / 100, cy + r * 36 / 100, t, white);
            stroke(c, cx - r * 12 / 100, cy + r * 36 / 100, cx + r * 50 / 100, cy - r * 32 / 100, t, white);
        }
        const char *title = state == PS5KIT_UPDATE_CURRENT  ? "You're up to date"
                            : state == PS5KIT_UPDATE_FAILED ? "Couldn't check for updates"
                            : state == PS5KIT_UPDATE_OFF    ? "Update checks are off"
                                                            : "Checking for updates...";
        if (state == PS5KIT_UPDATE_OFF)
            snprintf(line, sizeof line, "Turn on Send anonymous logs to check. You have version %s.", version);
        else if (state == PS5KIT_UPDATE_CURRENT)
            snprintf(line, sizeof line, "Version %s is the newest version.", version);
        else if (state == PS5KIT_UPDATE_FAILED)
            snprintf(line, sizeof line, "The game tries again in a few minutes. You have version %s.", version);
        else
            snprintf(line, sizeof line, "You have version %s.", version);
        const int ty = cy + (int)(210 * s);
        draw_text(c, cx - text_width(title, 0.85f * s) / 2, ty, title, 0.85f * s, ink);
        draw_text(c, cx - text_width(line, 0.55f * s) / 2, ty + (int)(80 * s), line, 0.55f * s, muted);
    }

    /* Legend: either button goes back. */
    const bool cross = menu->confirm_cross;
    const int legend_y = height - border - (int)(60 * s), icon_r = (int)(26 * s);
    int lx = x;
    button_icon(c, lx + icon_r, legend_y, icon_r, cross ? 'o' : 'x');
    lx += 2 * icon_r + (int)(14 * s);
    draw_text(c, lx, legend_y + (int)(18 * s), "Back", 0.55f * s, ink);
    lx += text_width("Back", 0.55f * s) + (int)(60 * s);
    if (notes_last_scroll() > 0) /* only when the notes are longer than the box */
        draw_text(c, lx, legend_y + (int)(18 * s), "Up/Down  Scroll", 0.55f * s, ink);
}

void ps5kit_menu_draw(const Ps5kitMenu *menu, uint8_t *pixels, unsigned width, unsigned height, bool bgra)
{
    /* Laid out for a 1600-pixel-wide panel and scaled. */
    const float s = (float)width / 1600.0f;
    const Color band = {38, 52, 128}, white = {255, 255, 255}, panel = {214, 217, 224}, row_bg = {247, 248, 250},
                ink = {52, 54, 64}, select = {0, 168, 255}, muted = {150, 154, 164}, value_bg = {228, 231, 238},
                close_bg = {48, 112, 232}, frame = {24, 32, 80};
    const Canvas c = {pixels, width, height, bgra};
    fill(&c, 0, 0, (int)width, (int)height, frame);
    const int border = (int)(6 * s) + 1, head = (int)(150 * s);
    fill(&c, border, border, (int)width - 2 * border, head, band);
    draw_text(&c, (int)(60 * s), (int)(100 * s), menu->updates ? "Updates" : menu->title, 0.9f * s, white);
    /* A setting read at boot: say a change applies after a restart while the selected one is such. */
    const bool restart = !menu->updates && menu->row < menu->values.count && menu->values.defs[menu->row].restart;
    const char *const note = !menu->updates && menu->row < menu->values.count ? menu->values.defs[menu->row].note : NULL;
    char version_hint[64];
    snprintf(version_hint, sizeof version_hint, "Version %s", menu->version ? menu->version : "dev");
    const char *const hint = menu->updates ? version_hint
                             : restart     ? "This one applies after restarting the game"
                             : note        ? note
                             : menu->hint  ? menu->hint
                                           : "PS5 port only - the game's own settings are unchanged";
    draw_text(&c, (int)width - (int)(60 * s) - text_width(hint, 0.45f * s), (int)(98 * s), hint, 0.45f * s,
              restart ? (Color){255, 214, 120} : (Color){190, 200, 240});
    fill(&c, border, border + head, (int)width - 2 * border, (int)height - 2 * border - head, panel);
    if (menu->updates) {
        updates_page_draw(menu, &c, s, border, head);
        return;
    }

    /* Rows: as many as fit above the legend, scrolled so the selected one shows. */
    const unsigned rows = menu_rows(menu);
    const int row_h = (int)(104 * s), gap = (int)(14 * s), x = (int)(60 * s), w = (int)width - 2 * x;
    const int list_top = border + head + (int)(40 * s), list_bottom = (int)height - border - (int)(130 * s);
    unsigned visible = (unsigned)((list_bottom - list_top - (int)(16 * s)) / (row_h + gap));
    if (visible < 1)
        visible = 1;
    const unsigned first = rows <= visible || menu->row < visible ? 0 : menu->row - visible + 1;
    int y = list_top;
    const int radius = (int)(16 * s);
    for (unsigned row = first; row < rows && row < first + visible; ++row) {
        const bool selected = row == menu->row;
        const bool closing = menu_is_close(menu, row);
        const bool inactive = ps5kit_settings_inactive(&menu->values, row);
        const char *label = closing ? "Close" : menu_is_updates(menu, row) ? "Updates" : menu->values.defs[row].label;
        if (closing)
            y += (int)(16 * s);
        if (selected)
            round_rect(&c, x - (int)(8 * s), y - (int)(8 * s), w + (int)(16 * s), row_h + (int)(16 * s),
                       radius + (int)(8 * s), select);
        if (closing) {
            const int cw = (int)(360 * s), cx = x + (w - cw) / 2;
            round_rect(&c, cx, y, cw, row_h, radius, close_bg);
            draw_text(&c, cx + (cw - text_width(label, 0.7f * s)) / 2, y + row_h / 2 + (int)(22 * s), label, 0.7f * s,
                      white);
            y += row_h + gap;
            continue;
        }
        round_rect(&c, x, y, w, row_h, radius, row_bg);
        draw_text(&c, x + (int)(36 * s), y + row_h / 2 + (int)(22 * s), label, 0.7f * s, inactive ? muted : ink);
        char buffer[48];
        const char *value = menu_value(menu, row, buffer, sizeof buffer);
        const int vw = (int)(420 * s), vx = x + w - vw - (int)(24 * s), vy = y + (int)(14 * s), vh = row_h - (int)(28 * s);
        round_rect(&c, vx, vy, vw, vh, (int)(12 * s), value_bg);
        const Color value_ink = inactive ? muted : ink;
        draw_text(&c, vx + (vw - text_width(value, 0.65f * s)) / 2, vy + vh / 2 + (int)(20 * s), value, 0.65f * s,
                  value_ink);
        if (selected) {
            const bool opens = menu_is_updates(menu, row) || menu->values.defs[row].kind == PS5KIT_SETTING_ACTION;
            if (!opens) /* these only open or run */
                draw_text(&c, vx + (int)(18 * s), vy + vh / 2 + (int)(20 * s), "<", 0.65f * s, value_ink);
            draw_text(&c, vx + vw - (int)(18 * s) - text_width(">", 0.65f * s), vy + vh / 2 + (int)(20 * s), ">",
                      0.65f * s, value_ink);
        }
        y += row_h + gap;
    }
    if (first > 0)
        draw_text(&c, (int)width - x - text_width("More above", 0.45f * s), list_top - (int)(8 * s), "More above",
                  0.45f * s, muted);
    if (first + visible < rows)
        draw_text(&c, (int)width - x - text_width("More below", 0.45f * s), list_bottom + (int)(20 * s), "More below",
                  0.45f * s, muted);

    /* Legend: the confirm button changes, the other one closes. */
    const bool cross = menu->confirm_cross;
    const int legend_y = (int)height - border - (int)(60 * s), icon_r = (int)(26 * s);
    int lx = x;
    button_icon(&c, lx + icon_r, legend_y, icon_r, cross ? 'x' : 'o');
    lx += 2 * icon_r + (int)(14 * s);
    draw_text(&c, lx, legend_y + (int)(18 * s), "Change", 0.55f * s, ink);
    lx += text_width("Change", 0.55f * s) + (int)(60 * s);
    button_icon(&c, lx + icon_r, legend_y, icon_r, cross ? 'o' : 'x');
    lx += 2 * icon_r + (int)(14 * s);
    draw_text(&c, lx, legend_y + (int)(18 * s), "Close", 0.55f * s, ink);
    lx += text_width("Close", 0.55f * s) + (int)(60 * s);
    draw_text(&c, lx, legend_y + (int)(18 * s), "Left/Right  Change    Up/Down  Select", 0.55f * s, ink);
}

/* ------------------------------------------------------------------- notice band */

void ps5kit_notice_draw(const char *caption, const char *text, uint8_t *pixels, unsigned width, unsigned height,
                        bool bgra)
{
    const float s = (float)width / 1600.0f;
    const Color frame = {24, 32, 80}, band = {38, 52, 128}, accent = {0, 168, 255}, white = {255, 255, 255},
                soft = {190, 200, 240};
    const Canvas c = {pixels, width, height, bgra};
    fill(&c, 0, 0, (int)width, (int)height, frame);
    const int border = (int)(4 * s) + 1;
    fill(&c, border, border, (int)width - 2 * border, (int)height - 2 * border, band);
    fill(&c, border, border, (int)(14 * s) + 1, (int)height - 2 * border, accent);
    const int x = (int)(50 * s);
    draw_text(&c, x, (int)(52 * s), caption ? caption : "", 0.45f * s, soft);
    float scale = 0.72f * s;
    const int room = (int)width - x - (int)(40 * s);
    const int w = text_width(text, scale);
    if (w > room && w > 0)
        scale = scale * (float)room / (float)w;
    draw_text(&c, x, (int)height - (int)(40 * s), text, scale, white);
}
