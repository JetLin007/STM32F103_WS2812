/*
 * ws2812.h - WS2812 GRB driver for STM32F103
 *            Panel 1: TIM3_CH1 (PA6) PWM + DMA1 Ch6
 *            Panel 2: TIM1_CH1N (PA7, TIM1 partial remap) PWM + DMA1 Ch2,
 *                     same buffer mirrored
 *            (PA7/TIM3_CH2 has no DMA request channel on STM32F103;
 *             without the partial remap TIM1_CH1N stays on PB13)
 *
 * Timing @72 MHz timer clock, PSC = 0, ARR = 89 -> 90 counts = 1.25 us/bit.
 * Values below follow the BQ-1209GRB (integrated HK13S-family IC) datasheet
 * switching table, whose tested limits are:
 *   T  bit period 1.2..20 us; T0H 0.2/0.3/0.4 us; T0L 0.8/0.9/20 us;
 *   T1H 0.7/0.9/1.0 us;      T1L 0.2/0.3/20 us;  Trst low >= 200 us.
 * We target the typical column (tick = 13.89 ns):
 *   code 0: CCR = 22 -> T0H 0.306 us, T0L 0.944 us
 *   code 1: CCR = 65 -> T1H 0.903 us, T1L 0.347 us
 *   reset:  200 zero slots x 1.25 us = 250 us low (>= 200 us, +25% margin)
 * (The earlier CCR=30 gave T0H=0.417 us, OVER the datasheet 0.4 us max, and
 *  50 slots gave only 62.5 us reset, under the 200 us specified minimum.)
 */
#ifndef __WS2812_H
#define __WS2812_H

#ifdef __cplusplus
extern "C" {
#endif

#include <stdint.h>
#include "stm32f1xx_hal.h"

/* Physical panel in the uploaded photos:
 *   WS2812-P6-217灯-3227-8层盘
 *   silkscreen: 1+6+12+18+24+30+36+42+48 = 217 LEDs (1 centre + 8 rings).
 * The original C51 project used WS2812_NUM = 225 for another panel;
 * set this macro to match the panel actually wired to the controller.
 * The STM32F103C8 has enough RAM for up to roughly 400 LEDs. */
#define WS2812_LED_NUM        217u

#define WS2812_TIM_PERIOD     89u
#define WS2812_T0H_CCR        22u   /* 0.306 us, datasheet typ 0.3 us        */
#define WS2812_T1H_CCR        65u   /* 0.903 us, datasheet typ 0.9 us        */
#define WS2812_RESET_SLOTS    200u  /* 250 us low, datasheet Trst >= 200 us  */

/* Global linear brightness applied in WS2812_SetPixel() to every effect and
 * BOTH panels: 255 = untouched. Human perception is ~gamma 2.2, so even 128
 * (50% duty) still looks bright; 25 (~10% duty) is a soft indoor level.
 * Adjust to taste. M6/M7 already use gamma-2 envelopes, so this final scale
 * preserves hue.
 * History: 36 -> 25, another ~30% lower peak (36*0.7 = 25.2), to reduce the
 * peak-current ground bounce that caused pink glitches at max breath. */
#define WS2812_MASTER_BRIGHTNESS  25u

/* Per-frame software current budget: sum of all transmitted G/R/B byte
 * values across ONE panel. A fully-on channel contributes 255, and WS2812
 * class LEDs draw roughly 12-20 mA per fully-on channel, so the cap bounds
 * the average current of each panel to about
 * WS2812_FRAME_BUDGET / 255 * (12..20 mA).
 * Frames at or under the budget are sent untouched; a brighter frame is
 * scaled proportionally at encode time (hue preserved). This is a safety
 * net for weak USB supplies / thin wiring -- it cannot replace a proper
 * 5 V supply and power wiring. Set to 0 to disable the limiter.
 * Reference sums at MASTER_BRIGHTNESS=25: M9 open eye ~6688 (~0.3-0.5 A),
 * M9 closed lid ~490, M8 open eye ~3825. */
#define WS2812_FRAME_BUDGET       3000u

void WS2812_Init(TIM_HandleTypeDef *htim, uint32_t channel);

/* r/g/b are logical RGB values; the wire order is converted to GRB. */
void WS2812_SetPixel(uint16_t index, uint8_t r, uint8_t g, uint8_t b);
void WS2812_Clear(void);

/* Encode the whole framebuffer, send it with one DMA transfer and block
 * until the frame + reset/latch slots have been sent. */
void WS2812_Show(void);

/* Send only when the framebuffer differs from the last transmitted frame.
 * force != 0 sends unconditionally (use on mode entry). */
void WS2812_ShowIfChanged(uint8_t force);

#ifdef __cplusplus
}
#endif

#endif /* __WS2812_H */
