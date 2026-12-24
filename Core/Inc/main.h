/*
 * main.h - WS2812 controller port: STM32F103C8T6 + HAL
 *
 * Pin map for the 正点原子 M48Z-M3 STM32F103C8T6 board (change + rebuild):
 *   PA6  -> WS2812 DIN panel 1 (TIM3_CH1 PWM + DMA1 Channel6)
 *   PA7  -> WS2812 DIN panel 2 (TIM1_CH1N PWM + DMA1 Channel2; mirrors the
 *                               exact same framebuffer stream as PA6.
 *                               PA7/TIM3_CH2 itself has no DMA request on
 *                               STM32F103, so the TIM1 complementary output
 *                               path is used; TIM1 partial remap maps
 *                               CH1N to PA7 (default CH1N is on PB13))
 *   PB0  -> K1 button    (external button to GND, internal pull-up; orig P36)
 *   PB1  -> K2 button    (external button to GND, internal pull-up; orig P37)
 *   PA8  -> onboard LED0 heartbeat (500 ms toggle)
 *   PA13 -> SWDIO, PA14 -> SWCLK (on-board 4P SWD socket)
 * Note: PA0 is occupied by the onboard KEY_UP button, PC13 by KEY0/BOOT0,
 *       so neither is used for WS2812/heartbeat on this board.
 */
#ifndef __MAIN_H
#define __MAIN_H

#ifdef __cplusplus
extern "C" {
#endif

#include "stm32f1xx_hal.h"

#define WS2812_DIN_Pin        GPIO_PIN_6
#define WS2812_DIN_GPIO_Port  GPIOA

/* Second identical panel mirrored on TIM1_CH1N (PA7) / DMA1 Channel2. */
#define WS2812_DIN2_Pin       GPIO_PIN_7
#define WS2812_DIN2_GPIO_Port GPIOA

#define KEY1_Pin              GPIO_PIN_0
#define KEY1_GPIO_Port        GPIOB
#define KEY2_Pin              GPIO_PIN_1
#define KEY2_GPIO_Port        GPIOB

/* Heartbeat LED: on the 正点原子 M48Z-M3 STM32F103 board LED0 is on PA8
 * (active-low wiring; toggling works regardless of polarity).
 * On a generic Blue Pill change these to PIN_13 / GPIOC. */
#define HEARTBEAT_Pin         GPIO_PIN_8
#define HEARTBEAT_GPIO_Port   GPIOA

void Error_Handler(void);

/* Defined in main.c, used by USART1_IRQHandler() in stm32f1xx_it.c */
extern UART_HandleTypeDef huart1;

/* Transport-independent command line in main.c:
 * CLI_FeedByte() is called from USART1 and USB CDC receive paths. */
void CLI_FeedByte(uint8_t b);
void CLI_PrintHelp(void);

/* Defined in stm32f1xx_hal_msp.c, called from MX_TIM3_Init() in main.c */
void HAL_TIM_MspPostInit(TIM_HandleTypeDef *htim);

#ifdef __cplusplus
}
#endif

#endif /* __MAIN_H */
