/*
 * key.c - exact port of the original KEY1_Scan/KEY2_Scan state machine.
 *
 * Timing macros (one tick == 10 ms), same values as KEY.h:
 *   K_Dou_Time  2   debounce 20 ms
 *   K_Long_Time 100 long press 1 s (ignored)
 *   K_Lian_Time 50  multi-click release window 500 ms
 */
#include "key.h"
#include "main.h"

#define K_Dou_Time   2u
#define K_Long_Time  100u
#define K_Lian_Time  50u

uint8_t WS2812_menu = 0;
volatile uint8_t key_save_request = 0;

static volatile uint8_t s_scan_enabled = 0;

void KEY_StartScan(void)
{
    s_scan_enabled = 1;
}

void KEY_Tick(void)
{
    static uint8_t tick_div = 0;

    if (!s_scan_enabled) {
        return;
    }

    if (++tick_div >= 10u) {
        tick_div = 0;
        KEY1_Scan();
        KEY2_Scan();
    }
}

void KEY1_Scan(void)
{
    static uint8_t cnt = 0;    /* press duration counter */
    static uint8_t Fcnt = 0;   /* multi-click window countdown */
    static uint8_t KEY_cnt = 0;/* number of presses */

    if (HAL_GPIO_ReadPin(KEY1_GPIO_Port, KEY1_Pin) == GPIO_PIN_RESET) {
        cnt++;
    } else {
        if (cnt > K_Long_Time) {
            /* long press: no action */
        } else if (cnt > K_Dou_Time) {
            KEY_cnt++;
            Fcnt = K_Lian_Time;
        }
        cnt = 0;

        if (Fcnt) {
            Fcnt--;
            if (Fcnt == 0) {
                if (KEY_cnt == 1) {            /* K1 single: +1 */
                    WS2812_menu++;
                    WS2812_menu %= WS2812_MENU_LEN;
                    key_save_request = 1;
                }
                if (KEY_cnt == 2) {            /* K1 double: +2 */
                    WS2812_menu += 2u;
                    WS2812_menu %= WS2812_MENU_LEN;
                    key_save_request = 1;
                }
                if (KEY_cnt == 3) {            /* K1 triple: reset MCU */
                    NVIC_SystemReset();
                }
                KEY_cnt = 0;
            }
        }
    }
}

void KEY2_Scan(void)
{
    static uint8_t cnt = 0;
    static uint8_t Fcnt = 0;
    static uint8_t KEY_cnt = 0;

    if (HAL_GPIO_ReadPin(KEY2_GPIO_Port, KEY2_Pin) == GPIO_PIN_RESET) {
        cnt++;
    } else {
        if (cnt > K_Long_Time) {
            /* long press: no action */
        } else if (cnt > K_Dou_Time) {
            KEY_cnt++;
            Fcnt = K_Lian_Time;
        }
        cnt = 0;

        if (Fcnt) {
            Fcnt--;
            if (Fcnt == 0) {
                if (KEY_cnt == 1) {            /* K2 single: -1 */
                    WS2812_menu += 4u;
                    WS2812_menu %= WS2812_MENU_LEN;
                    key_save_request = 1;
                }
                if (KEY_cnt == 2) {            /* K2 double: -2 */
                    WS2812_menu += 3u;
                    WS2812_menu %= WS2812_MENU_LEN;
                    key_save_request = 1;
                }
                if (KEY_cnt == 3) {            /* K2 triple: reset MCU */
                    NVIC_SystemReset();
                }
                KEY_cnt = 0;
            }
        }
    }
}
