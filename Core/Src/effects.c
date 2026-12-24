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

/* ---- Effect 8: blinking cartoon eye ------------------------------------- */
/* One blink cycle is EYE_CYCLE_STEPS frames * EYE_FRAME_MS (40 ms) ~= 2.84 s:
 * the eye stays fully open for 60 frames, closes over 3 frames, holds the
 * closed U-shaped lid line for 4 frames (~160 ms), then reopens symmetrically.
 *
 * Geometry is the same normalized disk as the other effects. The open eye is
 * an almond ellipse centred on the disk middle: dim grey sclera, blue iris,
 * black pupil and one white catch-light. The closed eye is an explicit
 * symmetric index table (eye_lid_idx[]) forming a shallow "U" / smile arc,
 * because at lid scale 0 the discrete LED lattice would otherwise collapse
 * into unrelated dots. */
#define EYE_CYCLE_STEPS   71u
#define EYE_HOLD_STEPS    60u
#define EYE_FRAME_MS      40u

#define EYE_W             0.94f    /* almond half width  (normalized disk) */
#define EYE_H             0.60f    /* almond half height when fully open   */
#define EYE_IRIS_R        0.39f
#define EYE_PUPIL_R       0.205f
#define EYE_GLINT_X       (-0.0625f)  /* exactly ring-1 k=4 LED (firmware idx 5) */
#define EYE_GLINT_Y       (0.1083f)
#define EYE_GLINT_D2      (0.05f * 0.05f)

/* Closed lid arc matching the enlarged eye: ring 3 full lower arc
 * idx 20..27 (from (0.352,-0.128) down to (+-0.065,-0.369) and back)
 * plus ring 4 outer ends idx 38/48 at (+-0.483,-0.129): 10 LEDs. */
static const uint16_t eye_lid_idx[] = {
    20u, 21u, 22u, 23u, 24u, 25u, 26u, 27u, 38u, 48u
};

/* Vertical eyelid scale for a cycle step; *closed is set for the held
 * closed-lid frames 63..66. */
static float eye_lid_scale(uint8_t step, uint8_t *closed)
{
    *closed = 0u;

    if (step < EYE_HOLD_STEPS) {
        return 1.0f;
    }

    switch (step) {
        case 60u: return 0.72f;
        case 61u: return 0.42f;
        case 62u: return 0.16f;
        case 63u:
        case 64u:
        case 65u:
        case 66u:
            *closed = 1u;
            return 0.0f;
        case 67u: return 0.16f;
        case 68u: return 0.42f;
        case 69u: return 0.72f;
        default:  return 1.0f;   /* step 70 */
    }
}

static void eye_render(uint8_t step)
{
    uint16_t i;
    uint16_t e;
    uint8_t  closed;
    uint8_t  is_lid;
    float    lid;
    float    half_h;
    float    x;
    float    y;
    float    d2;
    float    gx;
    float    gy;

    if (s_heart_geom_ready == 0u) {
        heart_build_geometry();
    }

    lid = eye_lid_scale(step, &closed);
    half_h = EYE_H * lid;

    for (i = 0u; i < WS2812_LED_NUM; i++) {
        x = s_heart_x[i];
        y = s_heart_y[i];

        if (closed != 0u) {
            is_lid = 0u;
            for (e = 0u; e < (uint16_t)(sizeof(eye_lid_idx) /
                                        sizeof(eye_lid_idx[0])); e++) {
                if (eye_lid_idx[e] == i) {
                    is_lid = 1u;
                    break;
                }
            }
            if (is_lid != 0u) {
                /* Warm amber closed eyelid line. */
                WS2812_SetPixel(i, 255u, 170u, 60u);
            } else {
                WS2812_SetPixel(i, 0u, 0u, 0u);
            }
            continue;
        }

        /* Open almond eye: ellipse membership. */
        if (((x / EYE_W) * (x / EYE_W) +
             (y / half_h) * (y / half_h)) > 1.0f) {
            WS2812_SetPixel(i, 0u, 0u, 0u);
            continue;
        }

        /* Catch-light has top priority (it sits inside the pupil). */
        gx = x - EYE_GLINT_X;
        gy = y - EYE_GLINT_Y;
        if ((gx * gx + gy * gy) < EYE_GLINT_D2) {
            WS2812_SetPixel(i, 255u, 255u, 255u);
            continue;
        }

        d2 = x * x + y * y;
        if (d2 <= (EYE_PUPIL_R * EYE_PUPIL_R)) {
            WS2812_SetPixel(i, 0u, 0u, 0u);        /* black pupil */
        } else if (d2 <= (EYE_IRIS_R * EYE_IRIS_R)) {
            WS2812_SetPixel(i, 30u, 150u, 255u);    /* blue iris */
        } else {
            WS2812_SetPixel(i, 128u, 128u, 128u);   /* dim white sclera */
        }
    }
}

/* Effect 8: periodic blink. Every step produces a new frame so continuous
 * re-sending is intrinsic to the animation (unlike static M7). */
static void WS2812_DIS_8(uint8_t enter)
{
    static uint8_t s_step = 0u;

    if (enter != 0u) {
        s_step = 0u;
    }

    eye_render(s_step);
    WS2812_Show();
    HAL_Delay(EYE_FRAME_MS);

    s_step++;
    if (s_step >= EYE_CYCLE_STEPS) {
        s_step = 0u;
    }
}

/* ---- Effect 9: roaming cartoon eye (reference picture style) ------------ */
/* One big round yellow eye fills most of the disk: bright yellow sclera with
 * a darker golden outer ring (the ring-7 LEDs), a large deep-green iris with
 * an almost-black green rim, and two catch-lights (one big white, one small
 * dimmer dot) that travel with the iris.
 *
 * The iris roams on a 192-step centre/right/centre/left trajectory with
 * smoothstep ease and held end positions; the blink runs on the same 71-step
 * schedule as M8, independently.
 *
 * The two channels use decoupled paces. Gaze advances one step per second
 * (EYE9_GAZE_MS = 1000), while the blink phases tick at M8's 40 ms
 * (EYE9_TICK_MS): a full close/open takes ~0.44 s, so blinks stay quick and
 * natural instead of turning into slow motion. Every tick re-renders, but
 * WS2812_ShowIfChanged() transmits only when the frame actually differs, so
 * the long centre/hold and open-eye stretches still put nothing on the wire.
 * Every WS2812_Show() is another chance for the marginal 3.3 V data link /
 * supply to latch a wrong color, and the LEDs hold the latched frame without
 * refresh; the slow gaze plus change-only sends keep transmissions rare
 * without making blinks sluggish. On the mirrored second panel the identical
 * frame drives a second eye, so both panels blink and look together. */
#define EYE9_SCLERA_R     0.92f
#define EYE9_RIM_R        0.80f   /* beyond this radius: golden rim color   */
#define EYE9_IRIS_R       0.58f
#define EYE9_IRIS_EDGE    0.515f  /* iris ring from EDGE..R is dark outline */
#define EYE9_GAZE_AMP     0.18f
#define EYE9_GAZE_STEPS   192u
#define EYE9_GAZE_MS      1000u  /* one gaze step per second               */
#define EYE9_TICK_MS      EYE_FRAME_MS /* blink tick: same 40 ms as M8      */
#define EYE9_GAZE_DIV     (EYE9_GAZE_MS / EYE9_TICK_MS) /* 25 ticks = 1 s  */

/* Catch-light offsets relative to the iris centre and max snap distance to
 * the nearest LED. */
#define EYE9_G1_DX        (-0.15f)
#define EYE9_G1_DY        (0.19f)
#define EYE9_G1_MAXD2     (0.13f * 0.13f)
#define EYE9_G2_DX        (-0.27f)
#define EYE9_G2_DY        (0.07f)
#define EYE9_G2_MAXD2     (0.11f * 0.11f)

static float eye9_smooth(float t)
{
    return t * t * (3.0f - 2.0f * t);
}

/* Horizontal iris centre offset for gaze step g (0..191). */
static float eye9_gaze_cx(uint8_t g)
{
    if (g < 40u) {
        return 0.0f;
    }
    if (g < 64u) {
        return EYE9_GAZE_AMP * eye9_smooth((float)(g - 40u) / 24.0f);
    }
    if (g < 104u) {
        return EYE9_GAZE_AMP;
    }
    if (g < 128u) {
        return EYE9_GAZE_AMP * (1.0f - eye9_smooth((float)(g - 104u) / 24.0f));
    }
    if (g < 152u) {
        return -EYE9_GAZE_AMP * eye9_smooth((float)(g - 128u) / 24.0f);
    }
    if (g < 176u) {
        return -EYE9_GAZE_AMP;
    }
    return -EYE9_GAZE_AMP * (1.0f - eye9_smooth((float)(g - 176u) / 16.0f));
}

/* Find the nearest LED that lies inside the iris; returns its index and the
 * squared distance. */
static void eye9_nearest_in_iris(float tx, float ty, float cx,
                                 uint16_t *idx, float *best_d2)
{
    uint16_t i;
    float dx;
    float dy;
    float d2;

    *idx = 0u;
    *best_d2 = 1.0e9f;

    for (i = 0u; i < WS2812_LED_NUM; i++) {
        dx = s_heart_x[i] - cx;
        dy = s_heart_y[i];
        if ((dx * dx + dy * dy) > (EYE9_IRIS_R * EYE9_IRIS_R)) {
            continue;
        }
        dx = s_heart_x[i] - tx;
        dy = s_heart_y[i] - ty;
        d2 = dx * dx + dy * dy;
        if (d2 < *best_d2) {
            *best_d2 = d2;
            *idx = i;
        }
    }
}

static void eye9_render(uint8_t gaze, uint8_t blink)
{
    uint16_t i;
    float    cx;
    float    lid;
    float    half_h;
    uint8_t  closed;
    uint16_t g1;
    uint16_t g2;
    float    g1d2;
    float    g2d2;

    if (s_heart_geom_ready == 0u) {
        heart_build_geometry();
    }

    cx = eye9_gaze_cx(gaze);
    lid = eye_lid_scale(blink, &closed);
    half_h = EYE9_SCLERA_R * lid;

    for (i = 0u; i < WS2812_LED_NUM; i++) {
        float x = s_heart_x[i];
        float y = s_heart_y[i];

        if (closed != 0u) {
            uint16_t e;
            uint8_t is_lid = 0u;
            for (e = 0u; e < (uint16_t)(sizeof(eye_lid_idx) /
                                        sizeof(eye_lid_idx[0])); e++) {
                if (eye_lid_idx[e] == i) {
                    is_lid = 1u;
                    break;
                }
            }
            WS2812_SetPixel(i, is_lid ? 255u : 0u,
                              is_lid ? 190u : 0u,
                              is_lid ? 70u  : 0u);
            continue;
        }

        /* Whole-eye almond/round clip, vertically squashed while blinking. */
        if (((x / EYE9_SCLERA_R) * (x / EYE9_SCLERA_R) +
             (y / half_h) * (y / half_h)) > 1.0f) {
            WS2812_SetPixel(i, 0u, 0u, 0u);
            continue;
        }

        {
            float ix = x - cx;
            float di2 = ix * ix + y * y;
            if (di2 <= (EYE9_IRIS_R * EYE9_IRIS_R)) {
                if (di2 >= (EYE9_IRIS_EDGE * EYE9_IRIS_EDGE)) {
                    WS2812_SetPixel(i, 4u, 42u, 16u);   /* dark green rim   */
                } else {
                    WS2812_SetPixel(i, 16u, 132u, 46u); /* deep green iris  */
                }
            } else {
                float d2 = x * x + y * y;
                if (d2 > (EYE9_RIM_R * EYE9_RIM_R)) {
                    WS2812_SetPixel(i, 255u, 178u, 44u); /* golden rim      */
                } else {
                    WS2812_SetPixel(i, 255u, 226u, 82u); /* yellow sclera   */
                }
            }
        }
    }

    /* Two catch-lights snap to one iris LED each, travelling with the iris.
     * Never draw them on a closed-lid frame (the amber arc is the whole
     * picture then). */
    if (closed == 0u) {
        eye9_nearest_in_iris(cx + EYE9_G1_DX, EYE9_G1_DY, cx, &g1, &g1d2);
        eye9_nearest_in_iris(cx + EYE9_G2_DX, EYE9_G2_DY, cx, &g2, &g2d2);
        if (g1d2 < EYE9_G1_MAXD2) {
            WS2812_SetPixel(g1, 255u, 255u, 255u);
        }
        if ((g2d2 < EYE9_G2_MAXD2) && (g2 != g1)) {
            WS2812_SetPixel(g2, 150u, 190u, 165u);
        }
    }
}

/* Effect 9: roaming eye at 1 gaze step/second with a separate snappy blink
 * tick (40 ms, same phase table as M8). The rendered frame is only
 * transmitted when it actually differs from the last sent one. */
static void WS2812_DIS_9(uint8_t enter)
{
    static uint8_t s_gaze = 0u;
    static uint8_t s_blink = 0u;
    static uint8_t s_gaze_div = 0u;

    if (enter != 0u) {
        s_gaze = 0u;
        s_blink = 0u;
        s_gaze_div = 0u;
    }

    eye9_render(s_gaze, s_blink);
    WS2812_ShowIfChanged(enter);
    HAL_Delay(EYE9_TICK_MS);

    /* Blink phase advances every 40 ms tick (close+open ~0.44 s). */
    s_blink++;
    if (s_blink >= EYE_CYCLE_STEPS) {
        s_blink = 0u;
    }

    /* Gaze advances only once every EYE9_GAZE_DIV ticks (~1 s). */
    s_gaze_div++;
    if (s_gaze_div >= EYE9_GAZE_DIV) {
        s_gaze_div = 0u;
        s_gaze++;
        if (s_gaze >= EYE9_GAZE_STEPS) {
            s_gaze = 0u;
        }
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
        case 7:
            WS2812_DIS_8(enter);
            break;
        case 8:
            WS2812_DIS_9(enter);
            break;
        default:
            WS2812_menu = 0;
            break;
    }

    s_last_menu = WS2812_menu;
}
