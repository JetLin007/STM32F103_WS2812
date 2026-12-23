/*
 * key.h - K1/K2 single/double/triple click scanner (ported from KEY.c)
 * The scan state machine is unchanged; only the GPIO access changed.
 */
#ifndef __KEY_H
#define __KEY_H

#ifdef __cplusplus
extern "C" {
#endif

#include <stdint.h>

#define WS2812_MENU_LEN 6u

extern uint8_t WS2812_menu;

/* Set by the scanner when a click changes the menu; main loop stores it. */
extern volatile uint8_t key_save_request;

/* Called from SysTick_Handler every 1 ms; divides to the original 10 ms. */
void KEY_Tick(void);

/* Start scanning after GPIO/menu storage init so floating reset-state pins
 * cannot produce phantom clicks. */
void KEY_StartScan(void);

void KEY1_Scan(void);
void KEY2_Scan(void);

#ifdef __cplusplus
}
#endif

#endif /* __KEY_H */
