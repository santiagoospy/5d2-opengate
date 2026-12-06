/*
 * photolook: green shadow lift and film grain on a packed 14-bit raw frame
 * (5D Mark II full resolution). Pure C so it can be tested on a PC.
 *
 * 8 pixels are stored in 7 little-endian 16-bit words, MSB first
 * (same layout as struct raw_pixblock in raw.h).
 */
#ifndef _photolook_h_
#define _photolook_h_

#include <stdint.h>

/* optional per-phase timing, for performance work only */
#ifdef PL_PROFILE
enum { PL_P_NOISE, PL_P_IN, PL_P_PX, PL_P_OUT, PL_P_N };
static uint32_t pl_prof[PL_P_N];
#define PL_TIC()    uint32_t pl_t = PL_NOW()
#define PL_TOC(i)   do { uint32_t pl_n = PL_NOW(); pl_prof[i] += pl_n - pl_t; pl_t = pl_n; } while (0)
#else
#define PL_TIC()
#define PL_TOC(i)
#endif

#define PL_BLACK     1024
#define PL_FLAT      400                    /* full lift up to here above black */
#define PL_FADE_END  1200                   /* no lift from here above black */
#define PL_LUT_SIZE  (PL_BLACK + PL_FADE_END)

/*
 * lut[v] for raw values v < PL_LUT_SIZE; brighter pixels are left alone.
 * gain: digital gain Canon applies after the point where we edit the raw
 * (amount and thresholds are given after that gain).
 */
static void pl_build_lut(uint16_t * lut, int amount, int gain)
{
    const int span = PL_FADE_END - PL_FLAT;
    for (int v = 0; v < PL_LUT_SIZE; v++)
    {
        int x = (v - PL_BLACK) * gain - PL_FLAT;    /* position inside the fade */
        int lift = amount;
        if (x >= span)
        {
            lift = 0;
        }
        else if (x > 0)
        {
            int t = x * 1024 / span;                        /* 0..1024 */
            int s = (t * t / 1024) * (3072 - 2 * t) / 1024; /* smoothstep */
            lift = amount * (1024 - s) / 1024;
        }
        lut[v] = v + lift / gain;
    }
}

/*
 * Find the green diagonal from the data: on a Bayer sensor the two green
 * positions of the 2x2 cell read (almost) the same, red and blue do not.
 * Fills mean[0..3] for (y&1, x&1) above black; returns the parity of x+y.
 */
static int pl_find_green(const uint8_t * raw, int pitch, int y0, int y1, int x0, int x1, int * mean)
{
    int sum[4] = {0, 0, 0, 0};
    int count = 0;
    for (int y = y0; y + 1 < y1; y += 64)
    {
        for (int x = x0; x < x1; x += 8)
        {
            for (int dy = 0; dy < 2; dy++)
            {
                const volatile uint16_t * w = (const volatile uint16_t *)(raw + (y + dy) * pitch + x * 14);
                int a = w[0] >> 2;
                int b = ((w[0] & 0x0003) << 12) | (w[1] >> 4);
                sum[((y + dy) & 1) * 2 + 0] += a - PL_BLACK;
                sum[((y + dy) & 1) * 2 + 1] += b - PL_BLACK;
            }
            count++;
        }
    }
    for (int i = 0; i < 4; i++) mean[i] = count ? sum[i] / count : 0;

    /* diagonal (0,0)+(1,1) has even x+y; (0,1)+(1,0) has odd x+y */
    int diff_even = mean[0] > mean[3] ? mean[0] - mean[3] : mean[3] - mean[0];
    int diff_odd  = mean[1] > mean[2] ? mean[1] - mean[2] : mean[2] - mean[1];
    return diff_even <= diff_odd ? 0 : 1;
}

/* ------------------------------------------------------------------------
 * Film-like grain: monochrome and soft. Noise is made at half resolution
 * (one value per 2x2 Bayer cell), smoothed, and interpolated back, so the
 * four colours of a cell move together and Canon's demosaic does not turn it
 * into a maze. It is generated on the fly: nothing repeats.
 * Relative strength is about constant, softer towards the highlights.
 */
#include <string.h>

#define PL_GS_SIZE   1024                   /* indexed by raw value >> 4 */
#define PL_MAX_W     5792
#define PL_HALF      (PL_MAX_W / 2)

struct pl_grain
{
    uint32_t rnd;
    int next;                       /* ring position of the next noise row */
    int ready;                      /* coarse row index held in smooth[1] */
    int16_t ring[3][PL_HALF];       /* horizontally smoothed white noise */
    int16_t smooth[3][PL_HALF];     /* coarse rows k-1, k, k+1 */
    int8_t line[PL_MAX_W];          /* noise for the current photo row */
};

/* gs[v>>4]: noise scale for raw value v; strength: relative noise in 1/1000 */
static void pl_build_grain(int32_t * gs, int strength, int gain)
{
    for (int i = 0; i < PL_GS_SIZE; i++)
    {
        int s = i * 16 + 8 - PL_BLACK;
        if (s < 0) s = 0;
        int sg = s * gain;                      /* brightness after Canon's gain */
        /* full in the shadows, 55% from 2000, 35% from 5000 up (measured on
         * camera: constant relative noise shows far too much in the lights) */
        int taper = 1000;
        if (sg > 5000)      taper = 350;
        else if (sg > 2000) taper = 550 - (sg - 2000) * 200 / 3000;
        else if (sg > 600)  taper = 1000 - (sg - 600) * 450 / 1400;
        /* delta = gs * noise >> 10, noise sd 32, so gs = 32 * relative * value */
        gs[i] = (s + 32 / gain) * (strength * taper / 1000) * 32 / 1000;
    }
}

/* one more row of white noise, smoothed horizontally with 1 6 1 */
static void pl_noise_row(struct pl_grain * g)
{
    int16_t * out = g->ring[g->next];
    uint32_t r = g->rnd;
    int a = 0, b = 0, c = 0;
    for (int i = 0; i < PL_HALF; i++)
    {
        r ^= r << 13; r ^= r >> 17; r ^= r << 5;
        a = b; b = c;
        c = (int)(r & 255) + (int)((r >> 8) & 255) - 255;   /* triangular */
        out[i] = (a + 6 * b + c) / 8;
    }
    g->rnd = r;
    g->next = (g->next + 1) % 3;
}

/* next coarse row: vertical 1 6 1 over the last three noise rows */
static void pl_coarse_row(struct pl_grain * g, int16_t * out)
{
    pl_noise_row(g);
    const int16_t * n0 = g->ring[g->next];              /* oldest */
    const int16_t * n1 = g->ring[(g->next + 1) % 3];
    const int16_t * n2 = g->ring[(g->next + 2) % 3];
    for (int i = 0; i < PL_HALF; i++) out[i] = (n0[i] + 6 * n1[i] + n2[i]) / 8;
}

static void pl_grain_start(struct pl_grain * g, uint32_t seed)
{
    g->rnd = seed | 1;
    g->next = 0;
    g->ready = -1;
    pl_noise_row(g);
    pl_noise_row(g);
    for (int k = 0; k < 3; k++) pl_coarse_row(g, g->smooth[k]);
}

/* fill g->line for photo row y; rows must be asked for in increasing order */
static void pl_grain_line(struct pl_grain * g, int y)
{
    int k = y >> 1;
    if (g->ready < 0) g->ready = k;
    while (g->ready < k)
    {
        memcpy(g->smooth[0], g->smooth[1], sizeof(g->smooth[0]));
        memcpy(g->smooth[1], g->smooth[2], sizeof(g->smooth[1]));
        pl_coarse_row(g, g->smooth[2]);
        g->ready++;
    }

    /* 2x upscale with 3/4 + 1/4 weights, so every phase has the same variance */
    const int16_t * here = g->smooth[1];
    const int16_t * there = g->smooth[(y & 1) ? 2 : 0];
    int prev = (3 * here[0] + there[0] + 2) >> 2;
    int cur = prev;
    for (int i = 0; i < PL_HALF; i++)
    {
        int next = (i + 1 < PL_HALF) ? (3 * here[i+1] + there[i+1] + 2) >> 2 : cur;
        /* *45/64 brings the standard deviation to ~32 */
        int left = (((3 * cur + prev + 2) >> 2) * 45 + 32) >> 6;
        int right = (((3 * cur + next + 2) >> 2) * 45 + 32) >> 6;
        g->line[2*i]   = left > 127 ? 127 : left < -127 ? -127 : left;
        g->line[2*i+1] = right > 127 ? 127 : right < -127 ? -127 : right;
        prev = cur;
        cur = next;
    }
}

/*
 * Green shadow lift plus grain over every pixel of rows y0..y1-1, blocks
 * x0..x1-1 (x0 and x1 even). Rows are copied to rowbuf (cacheable, pitch
 * bytes, word aligned), processed there and copied back.
 */
static void pl_process_grain(uint8_t * raw, int pitch, int y0, int y1, int x0, int x1,
                             int green, const uint16_t * lut, const int32_t * gs,
                             struct pl_grain * g, uint32_t * rowbuf)
{
    const int bytes = (x1 - x0) * 14;
    for (int y = y0; y < y1; y++)
    {
        int phase = (y ^ green) & 1;
        PL_TIC();
        pl_grain_line(g, y);
        PL_TOC(PL_P_NOISE);
        uint8_t * row = raw + y * pitch + x0 * 14;
        memcpy(rowbuf, row, bytes);
        PL_TOC(PL_P_IN);

        uint16_t * w = (uint16_t *) rowbuf;
        const int8_t * noise = g->line + x0 * 8;
        for (int x = x0; x < x1; x++, w += 7, noise += 8)
        {
            int v[8];
            v[0] = w[0] >> 2;
            v[1] = ((w[0] & 0x0003) << 12) | (w[1] >> 4);
            v[2] = ((w[1] & 0x000F) << 10) | (w[2] >> 6);
            v[3] = ((w[2] & 0x003F) << 8)  | (w[3] >> 8);
            v[4] = ((w[3] & 0x00FF) << 6)  | (w[4] >> 10);
            v[5] = ((w[4] & 0x03FF) << 4)  | (w[5] >> 12);
            v[6] = ((w[5] & 0x0FFF) << 2)  | (w[6] >> 14);
            v[7] = w[6] & 0x3FFF;

            for (int k = 0; k < 8; k++)
            {
                int n = v[k];
                if (n >= 15000) continue;           /* leave clipped pixels clipped */
                int d = (gs[n >> 4] * noise[k]) >> 10;
                if ((k & 1) == phase && n < PL_LUT_SIZE) n = lut[n];
                n += d;
                if (n < 0) n = 0;
                if (n > 16383) n = 16383;
                v[k] = n;
            }

            w[0] = (v[0] << 2) | (v[1] >> 12);
            w[1] = ((v[1] & 0x0FFF) << 4) | (v[2] >> 10);
            w[2] = ((v[2] & 0x03FF) << 6) | (v[3] >> 8);
            w[3] = ((v[3] & 0x00FF) << 8) | (v[4] >> 6);
            w[4] = ((v[4] & 0x003F) << 10) | (v[5] >> 4);
            w[5] = ((v[5] & 0x000F) << 12) | (v[6] >> 2);
            w[6] = ((v[6] & 0x0003) << 14) | v[7];
        }

        PL_TOC(PL_P_PX);
        memcpy(row, rowbuf, bytes);
        PL_TOC(PL_P_OUT);
    }
}

#endif
