/*
 * effects.c - faithful port of WS2812_DIS_1 ... WS2812_DIS_5.
 *
 * Differences from the C51 original are only implementation details:
 *  - one framebuffer fill + one DMA WS2812_Show() replaces per-LED bit-bang;
 *  - HAL_Delay() replaces the 24 MHz calibrated software delay;
 *  - color order / brightness (10) / timings (1000/50/50/100/100 ms) and
 *    all static counters and their update order are kept identical.
 */
#include "effects.h"
#include "ws2812.h"
#include "key.h"
#include "main.h"
#include <math.h>

/* Effect 1: all LEDs share one of 7 basic colors, 1 s per color. */
static void WS2812_DIS_1(void)
{
    static uint8_t j = 1;
    uint8_t r, g, b;
    uint16_t i;

    if (j & 0x01u) { r = 10; } else { r = 0; }  /* bit0 -> R */
    if (j & 0x02u) { g = 10; } else { g = 0; }  /* bit1 -> G */
    if (j & 0x04u) { b = 10; } else { b = 0; }  /* bit2 -> B */

    j %= 7u;
    j++;

    for (i = 0; i < WS2812_LED_NUM; i++) {
        WS2812_SetPixel(i, r, g, b);
    }
    WS2812_Show();
    HAL_Delay(1000);
}

/* Effect 2: red LEDs light one by one. */
static void WS2812_DIS_2(void)
{
    static uint16_t j = 0;
    uint16_t i;

    j %= WS2812_LED_NUM;
    j++;

    for (i = 0; i < WS2812_LED_NUM; i++) {
        if (i < j) {
            WS2812_SetPixel(i, 10, 0, 0);
        } else {
            WS2812_SetPixel(i, 0, 0, 0);
        }
    }
    WS2812_Show();
    HAL_Delay(50);
}

/* Effect 3: a 10-LED green window flows forward. */
static void WS2812_DIS_3(void)
{
    static uint16_t j = 0;
    uint16_t i;

    j %= WS2812_LED_NUM;
    j++;

    for (i = 0; i < WS2812_LED_NUM; i++) {
        if ((i > j) && (i < (uint16_t)(j + 10u))) {
            WS2812_SetPixel(i, 0, 10, 0);
        } else {
            WS2812_SetPixel(i, 0, 0, 0);
        }
    }
    WS2812_Show();
    HAL_Delay(50);
}

/* Effect 4: blue breathing, 0..49 fade in, 50..99 fade out. */
static void WS2812_DIS_4(void)
{
    static uint8_t j = 1;
    uint8_t blue;
    uint16_t i;

    j %= 100u;

    if (j < 50u) {
        blue = j;
    } else {
        blue = (uint8_t)(100u - j);
    }
    j++;

    for (i = 0; i < WS2812_LED_NUM; i++) {
        WS2812_SetPixel(i, 0, 0, blue);
    }
    WS2812_Show();
    HAL_Delay(100);
}

/* Effect 5: red flows in from the left, blue from the right. */
static void WS2812_DIS_5(void)
{
    static uint16_t j = 0;
    uint16_t i;

    j %= (uint16_t)(WS2812_LED_NUM / 2u);
    j++;

    for (i = 0; i < WS2812_LED_NUM; i++) {
        if (i < j) {
            WS2812_SetPixel(i, 10, 0, 0);
        } else if (i > (uint16_t)(WS2812_LED_NUM - j)) {
            WS2812_SetPixel(i, 0, 0, 10);
        } else {
            WS2812_SetPixel(i, 0, 0, 0);
        }
    }
    WS2812_Show();
    HAL_Delay(100);
}

/* ==========================================================================
 * Effect 6: beating heart on the WS2812-P6-217 "8-layer disc"
 *
 * Panel model (see ws2812.h): 1 centre LED + rings r=1..8 with 6r LEDs,
 * i.e. 1+6+12+...+48 = 217. The factory silkscreen carries 1-based reference
 * numbers and the official numbered drawing/board photos (received 2026-12-23)
 * confirm the chain mapping:
 *   silk #1 = centre; silk first number of ring r = 2 + 3*r*(r-1)
 *   (r=1..8 -> 2, 8, 20, 38, 62, 92, 128, 170; last is #217),
 *   all ring-start LEDs lie on the 3 o'clock radial line and the numbers
 *   increase CLOCKWISE (ring1: 2 right, 3 lower-right, 4 lower-left, 5 left,
 *   6 upper-left, 7 upper-right). Firmware index = silk number - 1, so the
 *   angular origin below is +90 degrees from 12 o'clock.
 *
 * Geometry convention used by the heart mask:
 *   ring r radius = r/8 (outer ring = 1)
 *   angle 0 = 12 o'clock, positive clockwise
 *   x = radius*sin(angle), y = radius*cos(angle)   (y points up)
 * Heart implicit curve F(X,Y) = (X^2+Y^2-1)^3 - X^2*Y^3, F <= 0 inside.
 * Panel coords map into heart coords with X=(x-OX)/S/beat etc.; the constants
 * S/OX/OY were fitted in a PC simulation so the heart fills ~75% of the disc.
 *
 * If a future batch is rotated / mirrored / scrambled, only the tuning block
 * below (or the per-ring phase table) needs to change - no effect logic.
 * ========================================================================== */

/* ---- wiring calibration (verified against the factory numbering drawing) - */
#define HEART_CENTER_AT_START   1u   /* index 0 = silk #1 centre */
#define HEART_INNER_FIRST       1u   /* rings 1->8 in chain order */
#define HEART_DIR_CW            1u   /* silk numbers increase clockwise */
#define HEART_PHASE_DEG         90.0f /* k=0 LED (silk 2/8/.../170) at 3 o'clock */
#define HEART_MIRROR_X          0u   /* 1: mirror left/right */
#define HEART_FLIP_Y            0u   /* 1: flip top/bottom */

/* Per-ring start-angle trim in degrees (for serpentine / offset PCB traces).
 * Index 0 unused; all zero = every ring starts at HEART_PHASE_DEG. */
static const float heart_ring_phase_adj[9] = {
    0.0f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f
};

/* ---- heart shape fitting + animation ------------------------------------ */
#define HEART_STEPS             48u  /* frames per heartbeat period */
#define HEART_FRAME_MS          40u  /* ~1.9 s period */
#define HEART_INV_S             1.5151515f  /* 1/0.66 */
#define HEART_OX                0.0f
#define HEART_OY                (-0.0776f)
#define HEART_EDGE_SAMPLE       0.09f       /* contour test step (norm) */

/* beat scale in 1/32 fixed point (32 = 1.00 .. 36 = 1.12) and the matching
 * brightness envelope 0..255; double "lub-dub" pulse, generated offline. */
static const uint8_t heart_scale_q[HEART_STEPS] = {
    32,32,33,33,34,36,36,35,34,33,32,32,
    33,33,34,34,34,34,34,33,33,32,32,32,
    32,32,32,32,32,32,32,32,32,32,32,32,
    32,32,32,32,32,32,32,32,32,32,32,32
};
static const uint8_t heart_glow[HEART_STEPS] = {
    91, 96,111,145,196,242,254,222,171,129,110,110,
    124,147,172,191,197,186,164,139,118,103, 95, 91,
     90, 89, 89, 89, 89, 89, 89, 89, 89, 89, 89, 89,
     89, 89, 89, 89, 89, 89, 89, 89, 89, 89, 89, 89
};

/* LED physical coordinates are fixed, so compute them once into RAM. */
static float s_heart_x[WS2812_LED_NUM];
static float s_heart_y[WS2812_LED_NUM];
static uint8_t s_heart_geom_ready;

static uint8_t heart_ring_of(uint16_t j, uint16_t *k)
{
    uint16_t acc = 0u;
    int r;

#if HEART_INNER_FIRST
    for (r = 1; r <= 8; r++) {
        uint16_t n = (uint16_t)(6u * (unsigned)r);
        if (j < (uint16_t)(acc + n)) {
            *k = (uint16_t)(j - acc);
            return (uint8_t)r;
        }
        acc = (uint16_t)(acc + n);
    }
#else
    for (r = 8; r >= 1; r--) {
        uint16_t n = (uint16_t)(6u * (unsigned)r);
        if (j < (uint16_t)(acc + n)) {
            *k = (uint16_t)(j - acc);
            return (uint8_t)r;
        }
        acc = (uint16_t)(acc + n);
    }
#endif
    *k = 0u;
    return 0u;
}

static void heart_index_to_xy(uint16_t idx, float *x, float *y)
{
    const uint16_t center_idx = HEART_CENTER_AT_START ? 0u
                                                      : (uint16_t)(WS2812_LED_NUM - 1u);
    uint16_t j;
    uint16_t k = 0u;
    uint8_t r;
    float deg;
    float rad;
    float rr;

    if (idx == center_idx) {
        *x = 0.0f;
        *y = 0.0f;
        return;
    }

    j = HEART_CENTER_AT_START ? (uint16_t)(idx - 1u) : idx;
    r = heart_ring_of(j, &k);

    deg = HEART_PHASE_DEG + heart_ring_phase_adj[r]
          + (HEART_DIR_CW ? 1.0f : -1.0f)
            * (float)k * (360.0f / (6.0f * (float)r));
    rad = deg * (3.14159265358979f / 180.0f);
    rr = (float)r / 8.0f;

    *x = rr * sinf(rad);
    *y = rr * cosf(rad);   /* 0 deg -> top (12 o'clock) */

#if HEART_MIRROR_X
    *x = -*x;
#endif
#if HEART_FLIP_Y
    *y = -*y;
#endif
}

static void heart_build_geometry(void)
{
    uint16_t i;

    for (i = 0u; i < WS2812_LED_NUM; i++) {
        heart_index_to_xy(i, &s_heart_x[i], &s_heart_y[i]);
    }
    s_heart_geom_ready = 1u;
}

static uint8_t heart_inside(float x, float y, float beat)
{
    float hx = ((x - HEART_OX) * HEART_INV_S) / beat;
    float hy = ((y - HEART_OY) * HEART_INV_S) / beat;
    float q = hx * hx + hy * hy - 1.0f;
    float f = q * q * q - hx * hx * hy * hy * hy;

    return (f <= 0.0f) ? 1u : 0u;
}

/* A lit LED is on the contour if a short step in any compass direction
 * leaves the heart; such LEDs are painted bright pink-red. */
static uint8_t heart_is_edge(float x, float y, float beat)
{
    static const float dx[8] = { 1.0f,  0.7071f,  0.0f, -0.7071f,
                                -1.0f, -0.7071f,  0.0f,  0.7071f };
    static const float dy[8] = { 0.0f,  0.7071f,  1.0f,  0.7071f,
                                 0.0f, -0.7071f, -1.0f, -0.7071f };
    uint8_t d;

    for (d = 0u; d < 8u; d++) {
        if (heart_inside(x + dx[d] * HEART_EDGE_SAMPLE,
                         y + dy[d] * HEART_EDGE_SAMPLE, beat) == 0u) {
            return 1u;
        }
    }
    return 0u;
}

/* Effect 6: red beating heart, bright contour + dark-red fill. */
static void WS2812_DIS_6(void)
{
    static uint8_t step = 0u;
    const uint16_t center_idx = HEART_CENTER_AT_START ? 0u
                                                      : (uint16_t)(WS2812_LED_NUM - 1u);
    float beat = (float)heart_scale_q[step] / 32.0f;
    uint8_t glow = heart_glow[step];
    uint16_t i;

    if (s_heart_geom_ready == 0u) {
        heart_build_geometry();
    }

    for (i = 0u; i < WS2812_LED_NUM; i++) {
        float x = s_heart_x[i];
        float y = s_heart_y[i];
        uint8_t edge;
        uint8_t base_r, base_g, base_b;
        uint16_t vr, vg, vb;

        if (heart_inside(x, y, beat) == 0u) {
            WS2812_SetPixel(i, 0u, 0u, 0u);
            continue;
        }

        edge = ((i == center_idx) || (heart_is_edge(x, y, beat) != 0u)) ? 1u : 0u;
        if (edge != 0u) {
            base_r = 255u; base_g = 70u;  base_b = 95u;   /* bright pink-red */
        } else {
            base_r = 150u; base_g = 0u;   base_b = 25u;   /* deep red fill */
        }

        /* linear envelope followed by gamma-2 to keep average current low */
        vr = (uint16_t)(((uint16_t)base_r * glow) / 255u);
        vg = (uint16_t)(((uint16_t)base_g * glow) / 255u);
        vb = (uint16_t)(((uint16_t)base_b * glow) / 255u);
        WS2812_SetPixel(i,
                        (uint8_t)((vr * vr) / 255u),
                        (uint8_t)((vg * vg) / 255u),
                        (uint8_t)((vb * vb) / 255u));
    }

    WS2812_Show();
    HAL_Delay(HEART_FRAME_MS);

    step++;
    if (step >= HEART_STEPS) {
        step = 0u;
    }
}

void WS2812_main(void)
{
    switch (WS2812_menu) {
        case 0:
            WS2812_DIS_1();
            break;
        case 1:
            WS2812_DIS_2();
            break;
        case 2:
            WS2812_DIS_3();
            break;
        case 3:
            WS2812_DIS_4();
            break;
        case 4:
            WS2812_DIS_5();
            break;
        case 5:
            WS2812_DIS_6();
            break;
        default:
            WS2812_menu = 0;
            break;
    }
}
