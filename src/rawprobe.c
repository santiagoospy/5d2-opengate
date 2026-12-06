/*
 * rawprobe: EXPERIMENT for still capture on the 5D Mark II (2.1.2). Test build only.
 *
 * Confirmed on camera: Canon's SDSf3 state object runs
 *   (0) -- 3 sdsMem1ToRawCompression --> (1)      builds the CR2
 *   (1) -- 3 sdsMem1ToJpegDevelop    --> (1)      builds the JPEG, ~175 ms later
 * and a change made to the raw buffer in between shows in the JPEG only.
 *
 * Test 3: lift the green photosites in the shadows of the whole frame right
 * before the JPEG develop (green shadows). Calibrated on camera with 30, 60
 * and 100 raw units against the target look at ISO 1600. At ISO 6400 the
 * raw in memory is half of what ends up in the CR2 (Canon applies 2x digital
 * gain later), so amount and thresholds are divided by that gain.
 *
 * Film-like grain goes on all pixels. 200 was too much on camera; the
 * strength now cycles 70, 100, 140 on successive photos. Time and detected Bayer layout
 * are logged to ML/LOGS/RAWPROBE.TXT.
 */

#include <dryos.h>
#include <bmp.h>
#include <lens.h>
#include <fio-ml.h>
#include <platform/state-object.h>
#include "state-object.h"
#include "edmac.h"
#include "rawlift.h"

#define RP_EDMAC 0xc0f04208     /* raw photo EDMAC channel, see raw.c */
#define RP_MAX_EVENTS 256

/* full-res 14-bit raw as seen in test 1 */
#define RP_HEIGHT_REG 0x0edb    /* 3804 rows - 1 */
#define RP_PITCH_REG  0x2798    /* 10136 bytes per row */
#define RP_PITCH      10136
/* active area: optical black borders are left untouched */
#define RP_Y0 52
#define RP_Y1 3804
#define RP_X0 20                /* in 8-pixel blocks: pixel 160 */
#define RP_X1 724               /* pixel 5792 */

#define RP_AMOUNT 100
#define RP_ISO_3200 112             /* raw_iso units: 8 per stop */
static uint16_t rp_lut[4][RL_LUT_SIZE];     /* gain 1, 2, 4, 8 */

static const int rp_grains[] = { 70, 100, 140 };   /* relative grain in 1/1000 */
static int rp_shots = 0;
static int rp_last_grain = 0;
static int32_t rp_gs[RL_GS_SIZE];
/* working memory, allocated once; cacheable on purpose */
static struct rl_grain * rp_noise = 0;
static uint32_t * rp_row = 0;

struct rp_event
{
    int ms;
    uint8_t input, old_state, new_state, jobstate;
    uint32_t addr, size_n, size_b;
    int amount;                 /* 0: nothing done */
    int lift_ms;
    int green;
    int mean[4];
    int iso, gain, grain;
};

static struct rp_event rp_events[RP_MAX_EVENTS];
static volatile int rp_count = 0;
static int (*rp_original)(void *, int, int, int, int) = 0;

/* process only if the channel looks exactly like the full-res raw frame */
static void rp_lift(struct rp_event * e)
{
    uint32_t addr = shamem_read(RP_EDMAC);
    if (shamem_read(RP_EDMAC + 4) != RP_HEIGHT_REG) return;
    if (shamem_read(RP_EDMAC + 8) != RP_PITCH_REG) return;
    /* cacheable RAM address, whole frame inside the 256 MB of the 5D2 */
    if (addr < 0x00100000 || addr > 0x10000000 - RP_Y1 * RP_PITCH) return;

    /* measured: no digital gain at ISO 1600, 2x at ISO 6400.
     * 3200 assumed analog; 12800 and 25600 extrapolated */
    int iso = lens_info.raw_iso ? lens_info.raw_iso : lens_info.raw_iso_auto;
    int i = COERCE((iso - RP_ISO_3200 + 4) / 8, 0, 3);
    uint8_t * raw = UNCACHEABLE(addr);
    int mean[4];
    int grain = rp_grains[rp_shots++ % COUNT(rp_grains)];
    rp_last_grain = grain;
    int t0 = get_ms_clock();
    uint32_t seed = (uint32_t) get_us_clock() * 0x9E3779B1u;
    rl_build_grain(rp_gs, grain, 1 << i);
    rl_grain_start(rp_noise, seed);
    int green = rl_find_green(raw, RP_PITCH, RP_Y0, RP_Y1, RP_X0, RP_X1, mean);
    /* get_ms_clock() is fed by a timer that wraps every 1.05 s: keep reading
     * it while we hold Canon's task, or the elapsed time comes out short */
    for (int y = RP_Y0; y < RP_Y1; y += 128)
    {
        rl_process_grain(raw, RP_PITCH, y, MIN(y + 128, RP_Y1), RP_X0, RP_X1, green, rp_lut[i],
                         rp_gs, rp_noise, rp_row);
        get_ms_clock();
    }
    if (e)
    {
        e->amount = RP_AMOUNT;
        e->iso = iso;
        e->gain = 1 << i;
        e->grain = grain;
        e->lift_ms = get_ms_clock() - t0;
        e->green = green;
        for (int k = 0; k < 4; k++) e->mean[k] = mean[k];
    }
}

/* runs inside Canon's task: no I/O */
static int rp_spy(struct state_object * self, int x, int input, int z, int t)
{
    int old_state = self->current_state;
    int i = rp_count;
    struct rp_event * e = (i < RP_MAX_EVENTS) ? &rp_events[i] : 0;

    if (e)
    {
        e->ms = get_ms_clock();
        e->input = input;
        e->old_state = old_state;
        e->jobstate = lens_info.job_state;
        e->addr = shamem_read(RP_EDMAC);
        e->size_n = shamem_read(RP_EDMAC + 4);
        e->size_b = shamem_read(RP_EDMAC + 8);
        e->amount = 0;
    }

    /* (1) -- 3 --> sdsMem1ToJpegDevelop */
    if (old_state == 1 && input == 3 && rp_noise && rp_row) rp_lift(e);

    int ans = rp_original(self, x, input, z, t);

    if (e)
    {
        e->new_state = self->current_state;
        rp_count = i + 1;
    }
    return ans;
}

static int rp_install(void)
{
    struct state_object * obj = SDS_FRONT3_STATE;
    if (!obj || !obj->type || !streq(obj->type, "StateObject"))
    {
        return 0;
    }
    rp_original = (void *) obj->StateTransition_maybe;
    obj->StateTransition_maybe = (void *) rp_spy;
    return 1;
}

static void rp_save(int count)
{
    const int size = 160 + count * 128;
    char * buf = fio_malloc(size);
    if (!buf) return;

    int len = snprintf(buf, size, "rawprobe 3, %d events\nms input old new job addr size_n size_b amount lift_ms green mean00 mean01 mean10 mean11 iso gain grain\n", count);
    int last_ms = 0;
    for (int i = 0; i < count; i++)
    {
        struct rp_event * e = &rp_events[i];
        len += snprintf(buf + len, size - len, "%d %d %d %d %d %08x %08x %08x",
            e->ms, e->input, e->old_state, e->new_state, e->jobstate,
            e->addr, e->size_n, e->size_b);
        if (e->amount)
        {
            len += snprintf(buf + len, size - len, " %d %d %d %d %d %d %d %d %d %d",
                e->amount, e->lift_ms, e->green, e->mean[0], e->mean[1], e->mean[2], e->mean[3], e->iso, e->gain, e->grain);
            last_ms = e->lift_ms;
        }
        len += snprintf(buf + len, size - len, "\n");
    }

    FIO_CreateDirectory("ML/LOGS");
    FILE * f = FIO_CreateFile("ML/LOGS/RAWPROBE.TXT");
    int ok = 0;
    if (f)
    {
        ok = FIO_WriteFile(f, buf, len) == len;
        FIO_CloseFile(f);
    }
    fio_free(buf);
    bmp_printf(FONT_MED, 10, 40, "grano %d: %d ms, log %s", rp_last_grain, last_ms, ok ? "guardado" : "ERROR");
}

static void rp_task(void * unused)
{
    int installed = 0;
    int saved = 0;

    for (int i = 0; i < COUNT(rp_lut); i++)
    {
        rl_build_lut(rp_lut[i], RP_AMOUNT, 1 << i);
    }
    rp_noise = malloc(sizeof(struct rl_grain));
    rp_row = malloc(RP_PITCH);
    qprintf("rawprobe: noise %x row %x\n", rp_noise, rp_row);

    TASK_LOOP
    {
        if (!installed)
        {
            installed = rp_install();
            qprintf("rawprobe: SDSf3 %x installed=%d\n", SDS_FRONT3_STATE, installed);
        }

        int n = rp_count;
        if (n > saved && !lens_info.job_state &&
            get_ms_clock() - rp_events[n-1].ms > 3000)
        {
            rp_save(n);
            saved = n;
        }
        msleep(500);
    }
}

TASK_CREATE("rawprobe_task", rp_task, 0, 0x1e, 0x2000);
