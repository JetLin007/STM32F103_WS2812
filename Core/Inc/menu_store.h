/*
 * menu_store.h - STM32 flash emulation of the original STC EEPROM menu byte.
 *
 * STM32F103C8T6 has no EEPROM; the last 1 KB flash page is reserved for the
 * menu value (linker FLASH length is shortened from 64 K to 63 K).
 * For 128 KB devices change MENU_PAGE_ADDR to 0x0801FC00 and the linker
 * FLASH length to 127 K.
 */
#ifndef __MENU_STORE_H
#define __MENU_STORE_H

#ifdef __cplusplus
extern "C" {
#endif

#include <stdint.h>

#define MENU_PAGE_ADDR  0x0800FC00u   /* 64 KB device: last 1 KB page */

/* Load WS2812_menu from flash; on bad/missing magic, format the page. */
void menu_store_init(void);

/* Erase the reserved page and write magic "1234" + menu number. */
void menu_store_save(uint8_t menu);

#ifdef __cplusplus
}
#endif

#endif /* __MENU_STORE_H */
