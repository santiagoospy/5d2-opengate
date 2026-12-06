/*
 * photolook: in-camera film look for stills on the 5D Mark II (fw 2.1.2).
 *
 * Canon's SDSf3 state object runs
 *   (0) -- 3 sdsMem1ToRawCompression --> (1)      builds the CR2
 *   (1) -- 3 sdsMem1ToJpegDevelop    --> (1)      builds the JPEG, ~175 ms later
 * Between the two the 14-bit raw sits in RAM. We edit it right before the JPEG
 * develop: the JPEG (and the preview embedded in the CR2) get the look, the
 * CR2 raw data stays untouched.
 *
 * The look: green lift in the shadows plus soft monochrome film grain, see
 * photolook.h. At ISO 6400 and up the raw in memory is a fraction of what ends
 * up in the CR2 (Canon applies digital gain later), so amounts and thresholds
 * are divided by that gain.
 */

/* performance measurement build: logs timings to ML/LOGS/PHOTOLOOK-PERF.TXT */
//#define PL_PROFILE
#ifdef PL_PROFILE
#define PL_NOW() ((uint32_t) get_us_clock())
#endif

#include <dryos.h>
#include <lens.h>
#include <fio-ml.h>
#include <bmp.h>
#include <config.h>
#include <menu.h>
#include <platform/state-object.h>
#include "state-object.h"
#include "edmac.h"
#include "photolook.h"

#define PL_EDMAC 0xc0f04208     /* raw photo EDMAC channel, see raw.c */

/* full-res 14-bit raw */
#define PL_HEIGHT_REG 0x0edb    /* 3804 rows - 1 */
#define PL_PITCH_REG  0x2798    /* 10136 bytes per row */
#define PL_PITCH      10136
/* active area: optical black borders are left untouched */
#define PL_Y0 52
#define PL_Y1 3804
#define PL_X0 20                /* in 8-pixel blocks: pixel 160 */
#define PL_X1 724               /* pixel 5792 */

#define PL_AMOUNT 100           /* green lift, raw units */
#define PL_GRAIN  100           /* grain strength, relative noise in 1/1000 */
#define PL_ISO_3200 112         /* raw_iso units: 8 per stop */

/* 1: look applied to every photo; saved in the config file */
CONFIG_INT("photolook.enabled", pl_enabled, 1);

static uint16_t pl_lut[4][PL_LUT_SIZE];     /* digital gain 1, 2, 4, 8 */
static int32_t pl_gs[4][PL_GS_SIZE];
/* working memory, allocated once; cacheable on purpose */
static struct pl_grain * pl_noise = 0;
static uint32_t * pl_row = 0;

static int (*pl_original)(void *, int, int, int, int) = 0;

#ifdef PL_PROFILE
#define PL_BENCH_ROWS 100
static struct
{
    uint32_t prof[PL_P_N];
    uint32_t total_ms, green_us, cpu_us, bench[8], sync_us[2];
    int iso, gain;
} pl_perf;
static char pl_log[4096];
static int pl_log_len = 0;
static volatile int pl_perf_ready = 0;

/* same data, different ways to touch the raw buffer; rows are written back unchanged */
static void pl_bench(uint8_t * raw_unc, uint8_t * raw_c)
{
    const int bytes = (PL_X1 - PL_X0) * 14;
    const int words = bytes / 4;
    uint32_t t;

    /* CPU speed: 2M iterations of a short dependent chain */
    uint32_t a = 1;
    t = PL_NOW();
    for (uint32_t i = 0; i < 2000000; i++) { a = a * 3 + i; asm volatile("" : "+r"(a)); }
    pl_perf.cpu_us = PL_NOW() - t;

    for (int pass = 0; pass < 3; pass++)
    {
        int y0 = 1000 + pass * PL_BENCH_ROWS;
        uint32_t rd = 0, wr = 0;
        if (pass == 2)
        {
            t = PL_NOW();
            sync_caches();
            pl_perf.sync_us[0] = PL_NOW() - t;
        }
        for (int y = y0; y < y0 + PL_BENCH_ROWS; y++)
        {
            uint32_t off = y * PL_PITCH + PL_X0 * 14;
            t = PL_NOW();
            if (pass == 0)
            {
                memcpy(pl_row, raw_unc + off, bytes);                    /* A: memcpy, uncacheable */
            }
            else if (pass == 1)
            {
                volatile uint32_t * src = (volatile uint32_t *)(raw_unc + off);
                for (int i = 0; i < words; i++) pl_row[i] = src[i];      /* B: word loop, uncacheable */
            }
            else
            {
                memcpy(pl_row, raw_c + off, bytes);                      /* C: memcpy, cacheable */
            }
            uint32_t t1 = PL_NOW();
            rd += t1 - t;
            if (pass == 0)
            {
                memcpy(raw_unc + off, pl_row, bytes);
            }
            else if (pass == 1)
            {
                volatile uint32_t * dst = (volatile uint32_t *)(raw_unc + off);
                for (int i = 0; i < words; i++) dst[i] = pl_row[i];
            }
            else
            {
                memcpy(raw_c + off, pl_row, bytes);                      /* writes stay in the cache */
            }
            wr += PL_NOW() - t1;
        }
        pl_perf.bench[pass * 2] = rd;
        pl_perf.bench[pass * 2 + 1] = wr;
    }
    t = PL_NOW();
    sync_caches();                                                       /* flush the cacheable writes */
    pl_perf.sync_us[1] = PL_NOW() - t;
}
#endif

/* process only if the channel looks exactly like the full-res raw frame */
static void pl_apply(void)
{
    uint32_t addr = shamem_read(PL_EDMAC);
    if (shamem_read(PL_EDMAC + 4) != PL_HEIGHT_REG) return;
    if (shamem_read(PL_EDMAC + 8) != PL_PITCH_REG) return;
    /* cacheable RAM address, whole frame inside the 256 MB of the 5D2 */
    if (addr < 0x00100000 || addr > 0x10000000 - PL_Y1 * PL_PITCH) return;

    /* measured: no digital gain at ISO 1600, 2x at ISO 6400.
     * 3200 assumed analog; 12800 and 25600 extrapolated */
    int iso = lens_info.raw_iso ? lens_info.raw_iso : lens_info.raw_iso_auto;
    int i = COERCE((iso - PL_ISO_3200 + 4) / 8, 0, 3);
    uint8_t * raw = UNCACHEABLE(addr);
    int mean[4];

#ifdef PL_PROFILE
    memset(&pl_perf, 0, sizeof(pl_perf));
    memset(pl_prof, 0, sizeof(pl_prof));
    int t_start = get_ms_clock();
    uint32_t t_green = PL_NOW();
#endif
    pl_grain_start(pl_noise, (uint32_t) get_us_clock() * 0x9E3779B1u);
    int green = pl_find_green(raw, PL_PITCH, PL_Y0, PL_Y1, PL_X0, PL_X1, mean);
#ifdef PL_PROFILE
    pl_perf.green_us = PL_NOW() - t_green;
#endif
    /* get_ms_clock() is fed by a timer that wraps every 1.05 s: keep reading
     * it while we hold Canon's task, or the time base goes wrong */
    for (int y = PL_Y0; y < PL_Y1; y += 128)
    {
        pl_process_grain(raw, PL_PITCH, y, MIN(y + 128, PL_Y1), PL_X0, PL_X1, green,
                         pl_lut[i], pl_gs[i], pl_noise, pl_row);
        get_ms_clock();
    }
#ifdef PL_PROFILE
    pl_perf.total_ms = get_ms_clock() - t_start;
    memcpy(pl_perf.prof, pl_prof, sizeof(pl_prof));
    pl_perf.iso = iso;
    pl_perf.gain = 1 << i;
    pl_bench(raw, (uint8_t *) CACHEABLE(addr));
    pl_perf_ready = 1;
#endif
}

/* runs inside Canon's task: no I/O */
static int pl_spy(struct state_object * self, int x, int input, int z, int t)
{
    /* (1) -- 3 --> sdsMem1ToJpegDevelop */
    if (pl_enabled && self->current_state == 1 && input == 3 && pl_noise && pl_row)
    {
        pl_apply();
    }
    return pl_original(self, x, input, z, t);
}

static int pl_install(void)
{
    struct state_object * obj = SDS_FRONT3_STATE;
    if (!obj || !obj->type || !streq(obj->type, "StateObject"))
    {
        return 0;
    }
    pl_original = (void *) obj->StateTransition_maybe;
    obj->StateTransition_maybe = (void *) pl_spy;
    return 1;
}

static MENU_UPDATE_FUNC(pl_update)
{
    MENU_SET_VALUE(pl_enabled ? "ON" : "OFF");
    if (pl_enabled)
    {
        MENU_SET_WARNING(MENU_WARN_INFO, "Each photo takes several seconds longer to save.");
    }
}

static struct menu_entry pl_menu[] =
{
    {
        .name       = "Photo look",
        .priv       = &pl_enabled,
        .max        = 1,
        .update     = pl_update,
        .help       = "Green shadows and film grain on the JPEG (the CR2 raw is untouched).",
    },
};

static void pl_init(void * unused)
{
    menu_add("Shoot", pl_menu, COUNT(pl_menu));
}

INIT_FUNC("photolook", pl_init);

/* Runs after the config file is loaded (TASK_CREATE tasks start after config_load). */
static void pl_task(void * unused)
{
    for (int i = 0; i < COUNT(pl_lut); i++)
    {
        pl_build_lut(pl_lut[i], PL_AMOUNT, 1 << i);
        pl_build_grain(pl_gs[i], PL_GRAIN, 1 << i);
    }
    pl_noise = malloc(sizeof(struct pl_grain));
    pl_row = malloc(PL_PITCH);

    /* Canon's state object may not exist yet at boot */
    while (!pl_install())
    {
        msleep(500);
    }
    qprintf("photolook: SDSf3 hook installed (%x), look %s\n", SDS_FRONT3_STATE, pl_enabled ? "on" : "off");

#ifdef PL_PROFILE
    int shots = 0;
    TASK_LOOP
    {
        if (pl_perf_ready && !lens_info.job_state)
        {
            msleep(2000);
            pl_perf_ready = 0;
            shots++;
            if (pl_log_len == 0)
            {
                pl_log_len = snprintf(pl_log, sizeof(pl_log),
                    "photolook perf. All times in us unless noted.\n"
                    "shot iso gain total_ms green noise in px out cpu2M | A_rd A_wr B_rd B_wr C_rd C_wr (100 rows each) syncA syncB\n");
            }
            pl_log_len += snprintf(pl_log + pl_log_len, sizeof(pl_log) - pl_log_len,
                "%d %d %d %d %d %d %d %d %d %d | %d %d %d %d %d %d %d %d\n", shots, pl_perf.iso, pl_perf.gain,
                pl_perf.total_ms, pl_perf.green_us,
                pl_perf.prof[PL_P_NOISE], pl_perf.prof[PL_P_IN], pl_perf.prof[PL_P_PX], pl_perf.prof[PL_P_OUT],
                pl_perf.cpu_us, pl_perf.bench[0], pl_perf.bench[1], pl_perf.bench[2], pl_perf.bench[3],
                pl_perf.bench[4], pl_perf.bench[5], pl_perf.sync_us[0], pl_perf.sync_us[1]);
            if (pl_log_len > (int) sizeof(pl_log) - 300) pl_log_len = 0;
            char * buf = fio_malloc(pl_log_len + 1);
            if (buf)
            {
                memcpy(buf, pl_log, pl_log_len);
                FIO_CreateDirectory("ML/LOGS");
                FILE * f = FIO_CreateFile("ML/LOGS/PHOTOLOOK-PERF.TXT");
                if (f)
                {
                    FIO_WriteFile(f, buf, pl_log_len);
                    FIO_CloseFile(f);
                    bmp_printf(FONT_MED, 10, 40, "perf log saved: %d ms", pl_perf.total_ms);
                }
                fio_free(buf);
            }
        }
        msleep(500);
    }
#endif
}

TASK_CREATE("photolook_task", pl_task, 0, 0x1e, 0x2000);
