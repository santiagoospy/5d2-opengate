/*
 * opengate: full-sensor (3:2) H.264 on Canon EOS 5D Mark II, fw 2.1.2.
 *
 * In 1080p movie mode the 5D2 sensor is already read at 1872x1240 (3x3
 * line skipping over the full 5616x3744 area). Canon's "IntermediatePass"
 * for H264_1080 then crops rows 94..1146 (1872x1053, 16:9) and upscales
 * vertically 39:40 to 1080 lines before the H.264 encoder.
 *
 * This patches that ENGIO table (in ROM, via the cache patch mechanism)
 * so the crop keeps all 1240 rows and the vertical resizer downscales
 * 31:27 to 1080 lines instead. The recorded file is still 1920x1080,
 * holding the full 3:2 frame squeezed vertically: stretch the height by
 * 1240/1053 = 1.1776 in post, i.e. 1920x1272 (3:2 is 1920x1280).
 *
 * Resizer ratio/param encoding (derived from all resizer tables in ROM):
 *   ratio  = (min(in,out), max(in,out)) reduced by gcd, mode 1 = upscale
 *   param  = (k, round(2^(k+10) / D)), D = output part of the ratio,
 *            k = ceil(log2(D)) - 1
 *
 * Built into the core (5D2 2.1.2 only) and enabled by default: the patch
 * is applied at boot, before LiveView is started. Toggling it from the
 * menu takes effect the next time Canon sets up the movie LiveView path
 * (leave and re-enter LiveView).
 *
 * LiveView 3:2 frame: in movie mode the LCD already shows the whole
 * sensor (SetIntermediatePass_x1 at FFCAB548 keeps all 1872x1240), shown
 * in rows 0..424 of the screen (720x425; rows 425..479 hold Canon's info
 * line on black). Canon marks the 16:9 recording area with a mask on the
 * BMP overlay over image rows 0..32 and 391..424 (measured on the camera:
 * 94 / 1240 sensor rows = 32 screen rows). With open gate that mask hides
 * part of the recorded frame, so it is cleared and the corners of the
 * 3:2 frame (the whole image area) are marked instead.
 */

#include <dryos.h>
#include <menu.h>
#include <config.h>
#include <patch.h>
#include <bmp.h>
#include <propvalues.h>
#include <version.h>
#include <zebra.h>
#include <gui.h>
#include "opengate.h"

#ifndef CONFIG_5D2_212
#error "opengate: only for 5D Mark II firmware 2.1.2"
#endif

/* SetIntermediatePassH264_1080 ENGIO table at 0xFFCAB7C8 (5D2 2.1.2) */
static struct patch og_patches[] =
{
    {   /* C0F11250: crop start (row 94, col 0) -> row 0 */
        .addr = (uint8_t *)0xFFCAB7EC, .old_value = 0x005E0000, .new_value = 0x00000000,
        .size = 4, .description = "opengate: H264 crop start", .is_instruction = 0,
    },
    {   /* C0F11254: crop end (row 1146, col 1871) -> row 1239 */
        .addr = (uint8_t *)0xFFCAB7F4, .old_value = 0x047A074F, .new_value = 0x04D7074F,
        .size = 4, .description = "opengate: H264 crop end", .is_instruction = 0,
    },
    {   /* C0F11548: vertical resizer mode, upscale -> downscale */
        .addr = (uint8_t *)0xFFCAB834, .old_value = 0x00000001, .new_value = 0x00000000,
        .size = 4, .description = "opengate: V resize mode", .is_instruction = 0,
    },
    {   /* C0F1154C: vertical ratio 39:40 (1053->1080) -> 27:31 (1240->1080) */
        .addr = (uint8_t *)0xFFCAB83C, .old_value = 0x00270028, .new_value = 0x001B001F,
        .size = 4, .description = "opengate: V resize ratio", .is_instruction = 0,
    },
    {   /* C0F11550: vertical step param (5,819) -> (4, 16384/27 = 607) */
        .addr = (uint8_t *)0xFFCAB844, .old_value = 0x00050333, .new_value = 0x0004025F,
        .size = 4, .description = "opengate: V resize param", .is_instruction = 0,
    },
    {   /* C0F1155C: vertical resizer input size 1872x1053 -> 1872x1240 */
        .addr = (uint8_t *)0xFFCAB85C, .old_value = 0x041C074F, .new_value = 0x04D7074F,
        .size = 4, .description = "opengate: V resize input", .is_instruction = 0,
    },
};

extern int pl_enabled;          /* photolook.c: in-camera look for stills */

static CONFIG_INT("opengate.enabled", og_enabled, 1);
#ifdef CONFIG_OPENGATE_UI
static int og_lv_frame = 1;     /* no button for it: always on, ignore old config values */
#else
static CONFIG_INT("opengate.lv_frame", og_lv_frame, 1);
#endif

static int og_applied = 0;
static int og_last_error = 0;

/* patch state when the current LiveView session started (what is being recorded) */
static int og_lv_active = 0;

static void og_apply(void)
{
    if (og_applied) return;
    og_last_error = apply_patches(og_patches, COUNT(og_patches));
    og_applied = (og_last_error == E_PATCH_OK);
}

static void og_remove(void)
{
    if (!og_applied) return;
    for (int i = 0; i < COUNT(og_patches); i++)
    {
        unpatch_memory((uintptr_t)og_patches[i].addr);
    }
    og_applied = 0;
}

static const char * og_status(void)
{
    if (og_enabled && !og_applied) return "Open Gate: ERROR";
    return og_enabled ? "Open Gate ON  -  3:2" : "Open Gate OFF  -  16:9";
}

static MENU_SELECT_FUNC(og_toggle)
{
    og_enabled = !og_enabled;
    if (og_enabled) og_apply(); else og_remove();
}

static MENU_UPDATE_FUNC(og_update)
{
    if (og_enabled && !og_applied)
    {
        MENU_SET_VALUE("ERROR");
        MENU_SET_WARNING(MENU_WARN_NOT_WORKING, "Patch failed (error 0x%x).", og_last_error);
        return;
    }

    MENU_SET_VALUE(og_enabled ? "ON, 3:2" : "OFF, 16:9");
    if (lv)
    {
        MENU_SET_WARNING(MENU_WARN_INFO, "Changes apply after leaving and re-entering LiveView.");
    }
    else if (og_enabled)
    {
        MENU_SET_WARNING(MENU_WARN_INFO, "File is 1920x1080 squeezed: stretch height x1.178 in post.");
    }
}

static MENU_UPDATE_FUNC(og_frame_update)
{
    if (!og_lv_frame) return;

    if (!og_enabled)
    {
        MENU_SET_WARNING(MENU_WARN_NOT_WORKING, "Only while Open Gate is ON.");
    }
    else if (lv && og_lv_active != og_applied)
    {
        MENU_SET_WARNING(MENU_WARN_INFO, "Changes apply after leaving and re-entering LiveView.");
    }
}

#ifdef CONFIG_OPENGATE_UI
/* ---- menu screen: two big buttons --------------------------------------- */

#define OG_BTN_W    250
#define OG_BTN_H    170
#define OG_BTN_GAP  60
#define OG_BTN_X0   ((720 - 2 * OG_BTN_W - OG_BTN_GAP) / 2)
#define OG_BTN_Y    90

enum { OG_SEL_GATE, OG_SEL_LOOK };
static int og_sel = OG_SEL_GATE;

static void og_ui_text(int font, int fg, int bg, int cx, int y, const char * text)
{
    int fnt = FONT(font, fg, bg);
    bmp_printf(fnt, cx - bmp_string_width(fnt, text) / 2, y, "%s", text);
}

static void og_ui_button(int index, int selected, int bg, const char * title, const char * state, const char * detail)
{
    const int x = OG_BTN_X0 + index * (OG_BTN_W + OG_BTN_GAP);
    const int cx = x + OG_BTN_W / 2;

    bmp_fill(bg, x, OG_BTN_Y, OG_BTN_W, OG_BTN_H);
    for (int i = 1; i <= 5; i++)
    {
        bmp_draw_rect(selected ? COLOR_YELLOW : COLOR_BLACK, x - i, OG_BTN_Y - i, OG_BTN_W + 2*i - 1, OG_BTN_H + 2*i - 1);
    }
    og_ui_text(FONT_LARGE, COLOR_WHITE, bg, cx, OG_BTN_Y + 15,  title);
    og_ui_text(FONT_CANON, COLOR_WHITE, bg, cx, OG_BTN_Y + 65,  state);
    og_ui_text(FONT_MED,   COLOR_WHITE, bg, cx, OG_BTN_Y + 130, detail);
}

void og_ui_draw(void)
{
    const int error = og_enabled && !og_applied;
    const int pending = lv && og_lv_active != og_applied;

    bmp_fill(COLOR_BLACK, 0, 0, 720, 480);
    og_ui_text(FONT_LARGE, COLOR_WHITE, COLOR_BLACK, 360, 30, ML_BRAND_NAME);

    og_ui_button(OG_SEL_GATE, og_sel == OG_SEL_GATE,
                 error ? COLOR_RED : og_enabled ? COLOR_BLUE : COLOR_GRAY(20),
                 "OPEN GATE", error ? "ERROR" : og_enabled ? "ON" : "OFF",
                 og_enabled ? "3:2 full sensor" : "16:9 Canon");
    og_ui_button(OG_SEL_LOOK, og_sel == OG_SEL_LOOK,
                 pl_enabled ? COLOR_BLUE : COLOR_GRAY(20),
                 "PHOTO LOOK", pl_enabled ? "ON" : "OFF",
                 pl_enabled ? "green shadows + grain" : "Canon JPEG as is");

    /* one status line for the selected button: the most important thing first */
    const char * status = "";
    int status_color = COLOR_GRAY(60);
    if (og_sel == OG_SEL_LOOK)
    {
        if (pl_enabled)
        {
            status = "Each photo takes longer to save";
        }
    }
    else if (error)
    {
        status = "Patch failed, recording is normal 16:9";
        status_color = COLOR_RED;
    }
    else if (RECORDING_H264)
    {
        status = "Stop recording to change Open Gate";
        status_color = COLOR_YELLOW;
    }
    else if (pending)
    {
        status = "Leave and re-enter LiveView to apply";
        status_color = COLOR_YELLOW;
    }
    else if (og_enabled)
    {
        status = "In post: stretch height x1.178";
    }
    og_ui_text(FONT_MED_LARGE, status_color, COLOR_BLACK, 360, 300, status);

    og_ui_text(FONT_MED, COLOR_GRAY(60), COLOR_BLACK, 360, 365, "Bitrate: CBR 1.5x (fixed)");
    og_ui_text(FONT_MED, COLOR_GRAY(40), COLOR_BLACK, 360, 440, "Left/Right: choose    SET: on / off    TRASH: exit");
}

int og_ui_key(int button_code)
{
    switch (button_code)
    {
        case BGMT_PRESS_SET:
#ifdef BGMT_JOY_CENTER
        case BGMT_JOY_CENTER:
#endif
            if (og_sel == OG_SEL_LOOK)
            {
                pl_enabled = !pl_enabled;
            }
            else if (!RECORDING_H264)
            {
                og_toggle(0, 1);
            }
            return OG_UI_HANDLED;

        case BGMT_PRESS_LEFT:
        case BGMT_PRESS_RIGHT:
        case BGMT_WHEEL_LEFT:
        case BGMT_WHEEL_RIGHT:
        case BGMT_WHEEL_UP:
        case BGMT_WHEEL_DOWN:
            og_sel = (og_sel == OG_SEL_GATE) ? OG_SEL_LOOK : OG_SEL_GATE;
            return OG_UI_HANDLED;

        case BGMT_MENU:
            return OG_UI_CLOSE;

        case BGMT_PRESS_HALFSHUTTER:
            return OG_UI_CLOSE_PASS;

        /* nothing else to navigate, but keep Canon from reacting underneath */
        case BGMT_UNPRESS_SET:
        case BGMT_PRESS_UP:
        case BGMT_PRESS_DOWN:
        case BGMT_PRESS_UP_LEFT:
        case BGMT_PRESS_UP_RIGHT:
        case BGMT_PRESS_DOWN_LEFT:
        case BGMT_PRESS_DOWN_RIGHT:
        case BGMT_INFO:
        case BGMT_PLAY:
        case BGMT_LV:
        case BGMT_PRESS_ZOOM_IN:
            return OG_UI_HANDLED;

        default:
            return OG_UI_IGNORED;
    }
}
#endif /* CONFIG_OPENGATE_UI */

static struct menu_entry og_menu[] =
{
    {
        .name       = "Open Gate H.264",
        .priv       = &og_enabled,
        .max        = 1,
        .select     = og_toggle,
        .update     = og_update,
        .help       = "Record the full 3:2 sensor area in Canon H.264 (1080p).",
        .help2      = "File stays 1920x1080, squeezed vertically (1872x1240 -> 1080 lines).",
    },
    {
        .name       = "LiveView 3:2 frame",
        .priv       = &og_lv_frame,
        .max        = 1,
        .update     = og_frame_update,
        .help       = "With Open Gate on, show the whole recorded 3:2 area in LiveView:",
        .help2      = "hides Canon's 16:9 mask and marks the corners of the 3:2 frame.",
    },
};

static void og_init(void * unused)
{
    menu_add("Movie", og_menu, COUNT(og_menu));
}

INIT_FUNC("opengate", og_init);

/* Startup screen: brand name + open gate status, for a couple of seconds. */
static void og_splash(void)
{
    const int duration_ms = 2500;
    const int step_ms = 100;

    char status[64];
    snprintf(status, sizeof(status), "%s", og_status());

    int font_title = FONT(FONT_CANON, COLOR_WHITE, COLOR_BLACK);
    int font_status = FONT(FONT_MED_LARGE, og_enabled && og_applied ? COLOR_GREEN1 : COLOR_WHITE, COLOR_BLACK);
    int font_small = FONT(FONT_MED, COLOR_GRAY(60), COLOR_BLACK);
#ifdef CONFIG_OPENGATE_UI
    const char * look = pl_enabled ? "Photo look ON" : "Photo look OFF";
    int font_look = FONT(FONT_MED_LARGE, pl_enabled ? COLOR_GREEN1 : COLOR_WHITE, COLOR_BLACK);
#endif

    int box_w = 480;
    int box_h = 180;
    int x0 = (720 - box_w) / 2;
    int y0 = (480 - box_h) / 2;

    for (int t = 0; t < duration_ms; t += step_ms)
    {
        /* stop early if the user opens a menu, starts LiveView or the display goes off */
        if (gui_menu_shown() || lv || !display_is_on()) break;

        bmp_fill(COLOR_BLACK, x0, y0, box_w, box_h);
        bmp_draw_rect(COLOR_GRAY(40), x0, y0, box_w - 1, box_h - 1);

        bmp_printf(font_title,  360 - bmp_string_width(font_title,  ML_BRAND_NAME) / 2, y0 + 20,  ML_BRAND_NAME);
        bmp_printf(font_status, 360 - bmp_string_width(font_status, status) / 2,        y0 + 66,  status);
#ifdef CONFIG_OPENGATE_UI
        bmp_printf(font_look,   360 - bmp_string_width(font_look,   look) / 2,          y0 + 98,  look);
#endif
        bmp_printf(font_small,  360 - bmp_string_width(font_small,  build_version) / 2, y0 + 138, build_version);

        msleep(step_ms);
    }

    if (!gui_menu_shown())
    {
        bmp_fill(COLOR_EMPTY, x0, y0, box_w, box_h);
        redraw();
    }
}

/* ---- LiveView 3:2 frame ------------------------------------------------- */

/* 5D2 LCD in movie LiveView (measured on the camera, see header): image in
 * rows 0..424, Canon's 16:9 mask over rows 0..32 and 391..424.
 * Only valid on the built-in LCD (no external monitor). */
#define OG_LCD_W        720
#define OG_IMG_H        425
#define OG_BAND_H       38                      /* rows handled per mask: 33-34 measured + margin */
#define OG_TOP_Y        0
#define OG_BOTTOM_Y     (OG_IMG_H - OG_BAND_H)  /* 387 */

#define OG_CORNER_LEN   28      /* arm length of the corner marks */
#define OG_CORNER_W     2       /* arm thickness (white), plus a 1px black outline */
#define OG_CORNER_INSET 2       /* distance from the edge of the image */

/* Canon redraws its overlay often (exposure changes, recording start...):
 * poll fast with a cheap check, and do a full pass only when needed */
#define OG_FRAME_PERIOD_MS  30
#define OG_FULL_PASS_EVERY  10  /* cycles: full clear (catches partial redraws) */
#define OG_LEARN_EVERY      10  /* cycles: re-learn the mask colors */

/* Canon's mask colors in each band (top, bottom), learned during the current
 * LiveView session rather than hardcoded: any color that spans a large part
 * of a whole row (measured: 0x03, transparent black). */
static uint8_t og_is_mask[2][256];
static int og_frame_count = 0;

static int og_frame_can_draw(void)
{
    return lv
        && is_movie_mode()
        && video_mode_resolution == 0   /* 1920x1080: the only path open gate patches */
        && lv_dispsize == 1             /* not in 5x / 10x zoom */
        && !EXT_MONITOR_CONNECTED
        && !gui_menu_shown()
        && liveview_display_idle();     /* Canon's plain LiveView screen, no dialogs on top */
}

static void og_learn_mask_colors(uint8_t * bvram, int band, int y0)
{
    static uint16_t count[256];

    for (int y = y0; y < y0 + OG_BAND_H; y++)
    {
        memset(count, 0, sizeof(count));
        uint8_t * row = bvram + y * BMPPITCH;
        for (int x = 0; x < OG_LCD_W; x++)
        {
            count[row[x]]++;
        }

        /* only a bar spans the row: icons and text never cover a third of it */
        for (int c = 0; c < 256; c++)
        {
            if (c == COLOR_EMPTY || c == COLOR_WHITE) continue;
            if (count[c] >= OG_LCD_W / 3) og_is_mask[band][c] = 1;
        }
    }
}

/* cheap check: is any of Canon's mask back on screen? (sparse sample) */
static int og_mask_visible(uint8_t * bvram, int band, int y0)
{
    const uint8_t * is_mask = og_is_mask[band];
    for (int y = y0 + 2; y < y0 + OG_BAND_H; y += 7)
    {
        uint8_t * row = bvram + y * BMPPITCH;
        for (int x = 4; x < OG_LCD_W; x += 24)
        {
            if (is_mask[row[x]]) return 1;
        }
    }
    return 0;
}

static void og_clear_mask(uint8_t * bvram, int band, int y0)
{
    const uint8_t * is_mask = og_is_mask[band];

    if ((uintptr_t)bvram & 3)
    {
        /* not word aligned (unexpected): plain byte loop */
        for (int y = y0; y < y0 + OG_BAND_H; y++)
        {
            uint8_t * row = bvram + y * BMPPITCH;
            for (int x = 0; x < OG_LCD_W; x++)
            {
                if (is_mask[row[x]]) row[x] = COLOR_EMPTY;
            }
        }
        return;
    }

    for (int y = y0; y < y0 + OG_BAND_H; y++)
    {
        uint32_t * row = (uint32_t *)(bvram + y * BMPPITCH);
        for (int i = 0; i < OG_LCD_W / 4; i++)
        {
            uint32_t w = row[i];
            if (!w) continue;   /* 4 transparent pixels, the common case once cleared */

            uint32_t out = w;
            for (int b = 0; b < 32; b += 8)
            {
                if (is_mask[(w >> b) & 0xFF]) out &= ~(0xFFu << b);
            }
            if (out != w) row[i] = out;
        }
    }
}

/* fill only transparent pixels, so Canon's icons and text stay on top */
static void og_fill_empty(uint8_t * bvram, int color, int x, int y, int w, int h)
{
    for (int yy = y; yy < y + h; yy++)
    {
        uint8_t * row = bvram + yy * BMPPITCH;
        for (int xx = x; xx < x + w; xx++)
        {
            if (row[xx] == COLOR_EMPTY) row[xx] = color;
        }
    }
}

/* L-shaped mark with its outer corner at (x, y), arms going towards dx / dy */
static void og_draw_corner(uint8_t * bvram, int x, int y, int dx, int dy)
{
    const int len = OG_CORNER_LEN, t = OG_CORNER_W;
    int hx = dx > 0 ? x : x - len + 1;      /* horizontal arm */
    int hy = dy > 0 ? y : y - t + 1;
    int vx = dx > 0 ? x : x - t + 1;        /* vertical arm */
    int vy = dy > 0 ? y : y - len + 1;

    og_fill_empty(bvram, COLOR_WHITE, hx, hy, len, t);
    og_fill_empty(bvram, COLOR_WHITE, vx, vy, t, len);
    og_fill_empty(bvram, COLOR_BLACK, hx - 1, hy - 1, len + 2, t + 2);
    og_fill_empty(bvram, COLOR_BLACK, vx - 1, vy - 1, t + 2, len + 2);
}

static void og_frame_draw(void)
{
    uint8_t * bvram = bmp_vram();
    if (!bvram) return;

    /* learning scans every pixel of both bands: first cycles, then now and then */
    if (og_frame_count < 3 || og_frame_count % OG_LEARN_EVERY == 0)
    {
        og_learn_mask_colors(bvram, 0, OG_TOP_Y);
        og_learn_mask_colors(bvram, 1, OG_BOTTOM_Y);
    }

    if (og_frame_count % OG_FULL_PASS_EVERY == 0 ||
        og_mask_visible(bvram, 0, OG_TOP_Y) ||
        og_mask_visible(bvram, 1, OG_BOTTOM_Y))
    {
        og_clear_mask(bvram, 0, OG_TOP_Y);
        og_clear_mask(bvram, 1, OG_BOTTOM_Y);
    }
    og_frame_count++;

    /* corners of the whole image area (= the recorded 3:2 frame) */
    const int l = OG_CORNER_INSET, r = OG_LCD_W - 1 - OG_CORNER_INSET;
    const int t = OG_TOP_Y + OG_CORNER_INSET, b = OG_IMG_H - 1 - OG_CORNER_INSET;
    og_draw_corner(bvram, l, t, +1, +1);
    og_draw_corner(bvram, r, t, -1, +1);
    og_draw_corner(bvram, l, b, +1, -1);
    og_draw_corner(bvram, r, b, -1, -1);
}

static void og_frame_step(void)
{
    /* the patch is picked up when Canon sets up LiveView: latch it there */
    static int prev_lv = 0;
    if (lv && !prev_lv)
    {
        og_lv_active = og_applied;
        memset(og_is_mask, 0, sizeof(og_is_mask));
        og_frame_count = 0;
    }
    prev_lv = lv;

    int active = og_lv_frame && og_lv_active && og_frame_can_draw();

    /* when inactive nothing is restored on purpose: Canon redraws its own
     * screen on zoom, dialogs and menus, and that brings its mask back */
    if (active)
    {
        BMP_LOCK( og_frame_draw(); )
    }
}

/* Runs after the config file is loaded (TASK_CREATE tasks start after config_load). */
static void og_task(void * unused)
{
    if (og_enabled)
    {
        og_apply();
    }

    /* wait for the display to come on (camera may boot with it off) */
    for (int i = 0; i < 100 && !display_is_on(); i++)
    {
        msleep(100);
    }

    if (display_is_on())
    {
        /* let Canon's GUI draw its screen first, then draw on top of it */
        msleep(500);
        og_splash();
    }

    TASK_LOOP
    {
        og_frame_step();
        msleep(OG_FRAME_PERIOD_MS);
    }
}

TASK_CREATE("opengate_task", og_task, 0, 0x1e, 0x1000);
