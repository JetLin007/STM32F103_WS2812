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

/*
 * Legacy C51 effects encode colors at level 10. WS2812_SetPixel() applies the
 * global WS2812_MASTER_BRIGHTNESS dimming, so a raw 10 truncates to 0
 * (10*25/255 = 0). Encode 102 so the wire level is exactly the original 10:
 * 102 * WS2812_MASTER_BRIGHTNESS / 255 = 10 for MASTER_BRIGHTNESS = 25.
 */
#define EFFECT_LEGACY_LV 102u

/* Effect 1: all LEDs share one of 7 basic colors, 1 s per color. */
static void WS2812_DIS_1(void)
{
    static uint8_t j = 1;
    uint8_t r, g, b;
    uint16_t i;

    if (j & 0x01u) { r = (uint8_t)EFFECT_LEGACY_LV; } else { r = 0; }  /* bit0 -> R */
    if (j & 0x02u) { g = (uint8_t)EFFECT_LEGACY_LV; } else { g = 0; }  /* bit1 -> G */
    if (j & 0x04u) { b = (uint8_t)EFFECT_LEGACY_LV; } else { b = 0; }  /* bit2 -> B */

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
            WS2812_SetPixel(i, (uint8_t)EFFECT_LEGACY_LV, 0, 0);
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
            WS2812_SetPixel(i, 0, (uint8_t)EFFECT_LEGACY_LV, 0);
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

    /* Map the legacy 0..50 envelope up to EFFECT_LEGACY_LV so the breath
       stays visible after global dimming (peak wire level is 10). */
    if (j < 50u) {
        blue = (uint8_t)(((uint16_t)j * EFFECT_LEGACY_LV) / 50u);
    } else {
        blue = (uint8_t)(((uint16_t)(100u - j) * EFFECT_LEGACY_LV) / 50u);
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
            WS2812_SetPixel(i, (uint8_t)EFFECT_LEGACY_LV, 0, 0);
        } else if (i > (uint16_t)(WS2812_LED_NUM - j)) {
            WS2812_SetPixel(i, 0, 0, (uint8_t)EFFECT_LEGACY_LV);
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

/* ==========================================================================
 * Effect 7: breathing CNY "¥" mark on the 217-LED disc
 *
 * The ¥ strokes are distance tests against five short segments, fitted in a
 * PC simulation to the discrete ring grid (stroke half-width ~0.088 norm ≈
 * 1.2 LED pitch), plus a hand-tuned index table (yen_extra_idx[]) for dots
 * the user added on annotated previews. A second index table
 * (yen_off_idx[]) lists user-circled dots that are forced dark. Every visible
 * mark LED shares one gamma-2 raised-cosine breathing envelope; the rest of
 * the disc stays dark.
 * ========================================================================== */
#define COIN_STROKE_HW      0.088f
#define COIN_BAR_HH         0.068f

static float coin_seg_dist(float px, float py,
                           float ax, float ay, float bx, float by)
{
    float vx = bx - ax;
    float vy = by - ay;
    float wx = px - ax;
    float wy = py - ay;
    float len2 = vx * vx + vy * vy;
    float t = (wx * vx + wy * vy) / len2;
    float dx, dy;

    if (t < 0.0f) {
        t = 0.0f;
    } else if (t > 1.0f) {
        t = 1.0f;
    }

    dx = px - (ax + t * vx);
    dy = py - (ay + t * vy);
    return sqrtf(dx * dx + dy * dy);
}

static uint8_t coin_is_yen(float x, float y)
{
    /* vertical stem */
    if (coin_seg_dist(x, y, 0.0f, -0.80f, 0.0f,  0.14f) <= COIN_STROKE_HW) {
        return 1u;
    }
    /* two upper arms of the Y. The outer ends sit on the same ray as the
     * original (±0.36, 0.70) ends, extended 4/3 to (±0.48, 0.90): on the
     * 217-grid this adds exactly two LEDs per arm (ring 7 idx 155/162 and
     * ring 8 idx 201/209) without changing any mid-stroke membership. */
    if (coin_seg_dist(x, y, 0.0f,  0.10f, -0.48f, 0.90f) <= COIN_STROKE_HW) {
        return 1u;
    }
    if (coin_seg_dist(x, y, 0.0f,  0.10f,  0.48f, 0.90f) <= COIN_STROKE_HW) {
        return 1u;
    }
    /* the two CNY horizontal bars */
    if (coin_seg_dist(x, y, -0.36f,  0.06f, 0.36f,  0.06f) <= COIN_BAR_HH) {
        return 1u;
    }
    if (coin_seg_dist(x, y, -0.36f, -0.16f, 0.36f, -0.16f) <= COIN_BAR_HH) {
        return 1u;
    }
    return 0u;
}

/* Hand-marked extra LEDs from the annotated previews (2026-12-24): inner
 * parallel dots of the upper arms, the horizontal-bar end caps and the lower
 * stem flanking pairs. Explicit flash-resident index table = no extra RAM and
 * an exact grid result. */
static const uint16_t yen_extra_idx[] = {
    /* inner parallel dots of the upper arms (annotation #1) */
    82u, 116u, 156u, 202u,   /* left inner row  */
    85u, 120u, 161u, 208u,   /* right inner row */
    /* horizontal bar end caps, one extra per bar side (annotation #2) */
    49u, 48u,                 /* left: upper bar end / lower bar end  */
    37u, 38u,                 /* right: upper bar end / lower bar end */
    /* lower stem flanking pairs marked by the same annotation */
    25u, 44u,                 /* left outer pair  (ring 3 / ring 4) */
    22u, 42u                  /* right outer pair (ring 3 / ring 4) */
};

/* Dots the user circled in the annotated preview (2026-12-24) that must
 * stay DARK: the two outermost ring-8 tip dots of each upper arm
 * (201/202 left, 208/209 right), the four flanking dots around the lower
 * stem (25/44 left, 22/42 right), and the two ring-2 dots sitting just above
 * the outer ends of the upper horizontal bar (14 left / 18 right, the two
 * dots marked with white strokes in the 2026-12-24 preview). Checked before
 * every other membership. */
static const uint16_t yen_off_idx[] = {
    201u, 202u, 208u, 209u,
    25u,  44u,  22u,  42u,
    14u,  18u
};
/* Constant pre-scale yellow level of the static mark. 102 *
 * WS2812_MASTER_BRIGHTNESS (25) / 255 = wire level 10: the same stable yellow
 * as the M1 all-on phase checked on hardware. Raise toward 255 for the old
 * breathing peak brightness (wire level 25). */
#define YEN_FIXED_LEVEL  102u

/* Render the static CNY "¥" mark into the framebuffer. Every visible mark LED
 * shares one constant yellow level; the dots in yen_off_idx[] are forced dark.
 * WS2812_MASTER_BRIGHTNESS scales the result. */
static void yen_render_static(void)
{
    uint16_t i;
    uint16_t e;
    uint8_t  extra;
    uint8_t  suppressed;

    for (i = 0u; i < WS2812_LED_NUM; i++) {
        suppressed = 0u;
        for (e = 0u; e < (uint16_t)(sizeof(yen_off_idx) /
                                    sizeof(yen_off_idx[0])); e++) {
            if (yen_off_idx[e] == i) {
                suppressed = 1u;
                break;
            }
        }

        if (suppressed != 0u) {
            /* User-marked dots never light. */
            WS2812_SetPixel(i, 0u, 0u, 0u);
            continue;
        }

        extra = 0u;
        for (e = 0u; e < (uint16_t)(sizeof(yen_extra_idx) /
                                    sizeof(yen_extra_idx[0])); e++) {
            if (yen_extra_idx[e] == i) {
                extra = 1u;
                break;
            }
        }

        if ((coin_is_yen(s_heart_x[i], s_heart_y[i]) != 0u) ||
            (extra != 0u)) {
            /* Entire visible ¥ is held at one constant yellow level. */
            WS2812_SetPixel(i, (uint8_t)YEN_FIXED_LEVEL,
                              (uint8_t)YEN_FIXED_LEVEL, 0u);
        } else {
            WS2812_SetPixel(i, 0u, 0u, 0u);
        }
    }
}

/* Effect 7: static CNY "¥" mark, mirrored on both panels. The frame is
 * rendered and sent exactly once each time M7 is entered; the WS2812 LEDs
 * hold that latched frame by themselves, so idle calls only pace the
 * scheduler. Do NOT periodically re-send the same frame: every extra
 * transmission is another chance for a marginal physical link (3.3 V data
 * level / ground bounce at peak current) to latch a wrong color. */
static void WS2812_DIS_7(uint8_t enter)
{
    if (s_heart_geom_ready == 0u) {
        heart_build_geometry();
    }

    if (enter != 0u) {
        yen_render_static();
        WS2812_Show();
    } else {
        HAL_Delay(50);
    }
}

void WS2812_main(void)
{
    /* Detect a mode entry so M7 can send its static frame only once. */
    static uint8_t s_last_menu = 0xFFu;
    uint8_t enter = (WS2812_menu != s_last_menu) ? 1u : 0u;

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
        case 6:
            WS2812_DIS_7(enter);
            break;
        default:
            WS2812_menu = 0;
            break;
    }

    s_last_menu = WS2812_menu;
}
