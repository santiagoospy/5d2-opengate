/*
 * opengate: full-sensor (3:2) H.264 on Canon EOS 5D Mark II, fw 2.1.2.
 *
 * In 1080p movie mode the 5D2 sensor is already read at 1872x1240 (3x3
 * line skipping over the full 5616x3744 area). Canon's "IntermediatePass"
 * for H264_1080 then crops rows 94..1146 (1872x1053, 16:9) and upscales
 * vertically 39:40 to 1080 lines before the H.264 encoder.
 *
 * This module patches that ENGIO table (in ROM, via the cache patch
 * mechanism) so the crop keeps all 1240 rows and the vertical resizer
 * downscales 31:27 to 1080 lines instead. The recorded file is still
 * 1920x1080, holding the full 3:2 frame squeezed vertically:
 * stretch the height by 1240/1053 = 1.1776 in post, i.e. 1920x1272
 * (3:2 is 1920x1280).
 *
 * Resizer ratio/param encoding (derived from all resizer tables in ROM):
 *   ratio  = (min(in,out), max(in,out)) reduced by gcd, mode 1 = upscale
 *   param  = (k, round(2^(k+10) / D)), D = output part of the ratio,
 *            k = ceil(log2(D)) - 1
 *
 * Changes take effect the next time Canon sets up the movie LiveView path
 * (leave and re-enter LiveView / movie mode).
 */

#include <module.h>
#include <dryos.h>
#include <menu.h>
#include <config.h>
#include <patch.h>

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

static CONFIG_INT("opengate.enabled", og_enabled, 0);

static int og_supported = 0;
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

static MENU_SELECT_FUNC(og_toggle)
{
    if (!og_supported) return;
    og_enabled = !og_enabled;
    if (og_enabled) og_apply(); else og_remove();
}

static MENU_UPDATE_FUNC(og_update)
{
    if (!og_supported)
    {
        MENU_SET_VALUE("N/A");
        MENU_SET_WARNING(MENU_WARN_NOT_WORKING, "Only for 5D Mark II, firmware 2.1.2.");
        return;
    }

    if (og_enabled && !og_applied)
    {
        MENU_SET_VALUE("ERROR");
        MENU_SET_WARNING(MENU_WARN_NOT_WORKING, "Patch failed (error 0x%x).", og_last_error);
        return;
    }

    MENU_SET_VALUE(og_enabled ? "ON, 3:2" : "OFF, 16:9");
    if (og_enabled)
    {
        MENU_SET_WARNING(MENU_WARN_INFO,
            "Re-enter LiveView to apply. Stretch height x1.178 in post.");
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

static unsigned int og_init(void)
{
    og_supported = is_camera("5D2", "2.1.2");
    if (og_supported && og_enabled)
    {
        og_apply();
    }
    menu_add("Movie", og_menu, COUNT(og_menu));
    return 0;
}

static unsigned int og_deinit(void)
{
    og_remove();
    return 0;
}

MODULE_INFO_START()
    MODULE_INIT(og_init)
    MODULE_DEINIT(og_deinit)
MODULE_INFO_END()

MODULE_CONFIGS_START()
    MODULE_CONFIG(og_enabled)
MODULE_CONFIGS_END()
