/*
 * ws2812.h - WS2812 GRB driver for STM32F103
 *            Panel 1: TIM3_CH1 (PA6) PWM + DMA1 Ch6
 *            Panel 2: TIM1_CH1N (PA7, TIM1 partial remap) PWM + DMA1 Ch2,
 *                     same buffer mirrored
 *            (PA7/TIM3_CH2 has no DMA request channel on STM32F103;
 *             without the partial remap TIM1_CH1N stays on PB13)
 *
 * Timing @72 MHz timer clock, PSC = 0, ARR = 89 -> 90 counts = 1.25 us/bit:
 *   code 0 high time: CCR = 30 -> 0.42 us
 *   code 1 high time: CCR = 60 -> 0.83 us
 *   latch/reset:      50 extra 0-slots = 62.5 us low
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
#define WS2812_T0H_CCR        30u
#define WS2812_T1H_CCR        60u
#define WS2812_RESET_SLOTS    50u

/* Global linear brightness applied in WS2812_SetPixel() to every effect and
 * BOTH panels: 255 = untouched. Human perception is ~gamma 2.2, so even 128
 * (50% duty) still looks bright; 36 (~14% duty) is a soft indoor level.
 * Adjust to taste. M6/M7 already use gamma-2 envelopes, so this final scale
 * preserves hue. */
#define WS2812_MASTER_BRIGHTNESS  36u

void WS2812_Init(TIM_HandleTypeDef *htim, uint32_t channel);

/* r/g/b are logical RGB values; the wire order is converted to GRB. */
void WS2812_SetPixel(uint16_t index, uint8_t r, uint8_t g, uint8_t b);
void WS2812_Clear(void);

/* Encode the whole framebuffer, send it with one DMA transfer and block
 * until the frame + reset/latch slots have been sent. */
void WS2812_Show(void);

#ifdef __cplusplus
}
#endif

#endif /* __WS2812_H */
