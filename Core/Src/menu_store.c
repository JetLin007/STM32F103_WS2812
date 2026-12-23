/*
 * menu_store.c - flash-backend replacement for EEPROM.c
 *
 * Stored layout (half-word programming on STM32F1):
 *   0x0800FC00: '1','2'  (half-word 0x3231)
 *   0x0800FC02: '3','4'  (half-word 0x3433)
 *   0x0800FC04: menu number (0..WS2812_MENU_LEN-1, currently 0..6)
 */
#include "menu_store.h"
#include "key.h"
#include "stm32f1xx_hal.h"

#define MENU_MAGIC_0  0x3231u   /* "12" in little-endian half-word */
#define MENU_MAGIC_1  0x3433u   /* "34" */

void menu_store_init(void)
{
    uint16_t magic0 = *(__IO uint16_t *)MENU_PAGE_ADDR;
    uint16_t magic1 = *(__IO uint16_t *)(MENU_PAGE_ADDR + 2u);

    if ((magic0 == MENU_MAGIC_0) && (magic1 == MENU_MAGIC_1)) {
        uint8_t menu = (uint8_t)(*(__IO uint16_t *)(MENU_PAGE_ADDR + 4u));
        WS2812_menu = (menu < WS2812_MENU_LEN) ? menu : 0u;
    } else {
        WS2812_menu = 0;
        menu_store_save(0);
    }
}

void menu_store_save(uint8_t menu)
{
    FLASH_EraseInitTypeDef erase;
    uint32_t page_error = 0;

    HAL_FLASH_Unlock();

    erase.TypeErase   = FLASH_TYPEERASE_PAGES;
    erase.Banks       = FLASH_BANK_1;
    erase.PageAddress = MENU_PAGE_ADDR;
    erase.NbPages     = 1;

    if (HAL_FLASHEx_Erase(&erase, &page_error) == HAL_OK) {
        HAL_FLASH_Program(FLASH_TYPEPROGRAM_HALFWORD, MENU_PAGE_ADDR,      MENU_MAGIC_0);
        HAL_FLASH_Program(FLASH_TYPEPROGRAM_HALFWORD, MENU_PAGE_ADDR + 2u, MENU_MAGIC_1);
        HAL_FLASH_Program(FLASH_TYPEPROGRAM_HALFWORD, MENU_PAGE_ADDR + 4u, (uint16_t)menu);
    }

    HAL_FLASH_Lock();
}
