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
 */

#include <dryos.h>
#include <menu.h>
#include <config.h>
#include <patch.h>
#include <bmp.h>
#include <propvalues.h>
#include <version.h>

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

static CONFIG_INT("opengate.enabled", og_enabled, 1);

static int og_applied = 0;
static int og_last_error = 0;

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
        bmp_printf(font_status, 360 - bmp_string_width(font_status, status) / 2,        y0 + 82,  status);
        bmp_printf(font_small,  360 - bmp_string_width(font_small,  build_version) / 2, y0 + 132, build_version);

        msleep(step_ms);
    }

    if (!gui_menu_shown())
    {
        bmp_fill(COLOR_EMPTY, x0, y0, box_w, box_h);
        redraw();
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

    if (!display_is_on())
    {
        return;
    }

    /* let Canon's GUI draw its screen first, then draw on top of it */
    msleep(500);
    og_splash();
}

TASK_CREATE("opengate_task", og_task, 0, 0x1e, 0x1000);
