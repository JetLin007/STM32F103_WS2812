/*
 * main.c - WS2812 controller, STM32F103C8T6 + HAL (ported from the C51 project)
 *
 * Clock: HSE 8 MHz x PLL9 = 72 MHz; APB1 = 36 MHz, APB2 = 72 MHz;
 *        USB clock = PLL / 1.5 = 48 MHz.
 * Peripherals (正点原子 M48Z-M3 STM32F103 board):
 *   TIM3_CH1 (PA6) 800 kHz PWM + DMA1 Channel6 -> WS2812 DIN panel 1
 *   TIM1_CH1N (PA7 via partial remap) same waveform + DMA1 Channel2 -> panel 2
 *   USB FS (PA11 DM / PA12 DP) -> CDC virtual COM, command line
 *   USART1 (PA9 TX / PA10 RX) 115200 8N1 -> same command line (USB-TTL)
 *   PB0/PB1 input pull-up -> optional external K1/K2 (active low)
 *   PA8 onboard LED0 -> 500 ms heartbeat
 *   SysTick 1 ms -> 10 ms key scanner
 *   Last flash page 0x0800FC00 -> saved menu number
 */
#include "main.h"
#include <string.h>
#include <stdio.h>
#include "ws2812.h"
#include "key.h"
#include "effects.h"
#include "menu_store.h"
#include "usb_device.h"
#include "usbd_cdc_if.h"

TIM_HandleTypeDef htim3;
UART_HandleTypeDef huart1;

/* ---- Transport-independent line receiver ----
 * Bytes are fed by both HAL_UART_RxCpltCallback (USART1 ISR) and
 * CDC_Itf_Receive (USB ISR). A completed line is parsed in main loop. */
#define CLI_LINE_MAX  32u
static uint8_t s_uart_rx_byte;
static char    s_cli_line[CLI_LINE_MAX];
static uint8_t s_cli_line_len;
static volatile uint8_t s_cli_line_ready;

static const char *const s_effect_names[WS2812_MENU_LEN] = {
    "M1 7-color cycle",
    "M2 red fill one by one",
    "M3 green flowing window",
    "M4 blue breathing",
    "M5 red/blue converge",
    "M6 beating heart",
    "M7 static CNY yen mark (marked dots off)",
    "M8 blinking cartoon eye",
    "M9 roaming yellow/green cartoon eye"
};

void SystemClock_Config(void);
static void MX_GPIO_Init(void);
static void MX_DMA_Init(void);
static void MX_TIM3_Init(void);
static void MX_USART1_UART_Init(void);
static void CLI_Puts(const char *s);
static void CLI_ShowCurrent(void);
static void CLI_ProcessLine(const char *line);

int main(void)
{
    HAL_Init();
    SystemClock_Config();

    MX_GPIO_Init();
    MX_DMA_Init();
    MX_TIM3_Init();
    MX_USART1_UART_Init();

    WS2812_Init(&htim3, TIM_CHANNEL_1);

    /* Load the saved menu before enabling key scanning. */
    menu_store_init();
    KEY_StartScan();

    /* Start with a clean, latched all-off frame. */
    WS2812_Clear();
    WS2812_Show();

    /* Command channel 1: USART1 PA9/PA10 through a USB-TTL adapter. */
    (void)HAL_UART_Receive_IT(&huart1, &s_uart_rx_byte, 1u);

    /* Command channel 2: native USB CDC virtual COM on PA11/PA12.
     * Requires the 48 MHz USB clock configured in SystemClock_Config(). */
    MX_USB_DEVICE_Init();

    CLI_PrintHelp();

    for (;;) {
        if (s_cli_line_ready) {
            char line[CLI_LINE_MAX];

            /* Snapshot the ISR buffer atomically, then parse outside the
             * critical section so output never blocks interrupts. */
            __disable_irq();
            (void)memcpy(line, (const void *)s_cli_line, CLI_LINE_MAX);
            s_cli_line_ready = 0u;
            s_cli_line_len   = 0u;
            __enable_irq();

            line[CLI_LINE_MAX - 1u] = '\0';
            CLI_ProcessLine(line);
        }

        /* A terminal opening the CDC port (DTR rising edge) missed the
         * power-up banner: reprint the help once. */
        if (CDC_TakeOpenEvent() != 0u) {
            CLI_PrintHelp();
        }

        WS2812_main();

        if (key_save_request) {
            key_save_request = 0;
            menu_store_save(WS2812_menu);
        }
    }
}

/* HSE 8 MHz -> PLL x9 -> SYSCLK 72 MHz; USB = 72/1.5 = 48 MHz */
void SystemClock_Config(void)
{
    RCC_OscInitTypeDef RCC_OscInitStruct = {0};
    RCC_ClkInitTypeDef RCC_ClkInitStruct = {0};
    RCC_PeriphCLKInitTypeDef PeriphClkInitStruct = {0};

    RCC_OscInitStruct.OscillatorType = RCC_OSCILLATORTYPE_HSE;
    RCC_OscInitStruct.HSEState       = RCC_HSE_ON;
    RCC_OscInitStruct.HSEPredivValue = RCC_HSE_PREDIV_DIV1;
    RCC_OscInitStruct.HSIState       = RCC_HSI_ON;
    RCC_OscInitStruct.PLL.PLLState   = RCC_PLL_ON;
    RCC_OscInitStruct.PLL.PLLSource  = RCC_PLLSOURCE_HSE;
    RCC_OscInitStruct.PLL.PLLMUL     = RCC_PLL_MUL9;
    if (HAL_RCC_OscConfig(&RCC_OscInitStruct) != HAL_OK) {
        Error_Handler();
    }

    RCC_ClkInitStruct.ClockType = RCC_CLOCKTYPE_HCLK |
                                  RCC_CLOCKTYPE_SYSCLK |
                                  RCC_CLOCKTYPE_PCLK1 |
                                  RCC_CLOCKTYPE_PCLK2;
    RCC_ClkInitStruct.SYSCLKSource   = RCC_SYSCLKSOURCE_PLLCLK;
    RCC_ClkInitStruct.AHBCLKDivider  = RCC_SYSCLK_DIV1;
    RCC_ClkInitStruct.APB1CLKDivider = RCC_HCLK_DIV2;
    RCC_ClkInitStruct.APB2CLKDivider = RCC_HCLK_DIV1;
    if (HAL_RCC_ClockConfig(&RCC_ClkInitStruct, FLASH_LATENCY_2) != HAL_OK) {
        Error_Handler();
    }

    /* USB FS needs an exact 48 MHz clock: PLL 72 MHz / 1.5. */
    PeriphClkInitStruct.PeriphClockSelection = RCC_PERIPHCLK_USB;
    PeriphClkInitStruct.UsbClockSelection    = RCC_USBCLKSOURCE_PLL_DIV1_5;
    if (HAL_RCCEx_PeriphCLKConfig(&PeriphClkInitStruct) != HAL_OK) {
        Error_Handler();
    }
}

static void MX_GPIO_Init(void)
{
    GPIO_InitTypeDef GPIO_InitStruct = {0};

    __HAL_RCC_GPIOA_CLK_ENABLE();
    __HAL_RCC_GPIOB_CLK_ENABLE();

    /* K1/K2: internal pull-up, active low (same logic as the C51 board). */
    HAL_GPIO_WritePin(GPIOB, KEY1_Pin | KEY2_Pin, GPIO_PIN_SET);
    GPIO_InitStruct.Pin  = KEY1_Pin | KEY2_Pin;
    GPIO_InitStruct.Mode = GPIO_MODE_INPUT;
    GPIO_InitStruct.Pull = GPIO_PULLUP;
    HAL_GPIO_Init(GPIOB, &GPIO_InitStruct);

    /* PA8 onboard LED0: push-pull output (toggled by SysTick heartbeat). */
    HAL_GPIO_WritePin(HEARTBEAT_GPIO_Port, HEARTBEAT_Pin, GPIO_PIN_SET);
    GPIO_InitStruct.Pin   = HEARTBEAT_Pin;
    GPIO_InitStruct.Mode  = GPIO_MODE_OUTPUT_PP;
    GPIO_InitStruct.Speed = GPIO_SPEED_FREQ_LOW;
    HAL_GPIO_Init(HEARTBEAT_GPIO_Port, &GPIO_InitStruct);
}

static void MX_DMA_Init(void)
{
    __HAL_RCC_DMA1_CLK_ENABLE();

    /* TIM3_CH1 DMA request is wired to DMA1 Channel6 on STM32F103. */
    HAL_NVIC_SetPriority(DMA1_Channel6_IRQn, 1, 0);
    HAL_NVIC_EnableIRQ(DMA1_Channel6_IRQn);
}

static void MX_TIM3_Init(void)
{
    TIM_OC_InitTypeDef sConfigOC = {0};

    htim3.Instance               = TIM3;
    htim3.Init.Prescaler         = 0;
    htim3.Init.CounterMode       = TIM_COUNTERMODE_UP;
    htim3.Init.Period            = WS2812_TIM_PERIOD;   /* 90 ticks = 1.25 us */
    htim3.Init.ClockDivision     = TIM_CLOCKDIVISION_DIV1;
    htim3.Init.AutoReloadPreload = TIM_AUTORELOAD_PRELOAD_ENABLE;
    if (HAL_TIM_PWM_Init(&htim3) != HAL_OK) {
        Error_Handler();
    }

    sConfigOC.OCMode     = TIM_OCMODE_PWM1;
    sConfigOC.Pulse      = 0;
    sConfigOC.OCPolarity = TIM_OCPOLARITY_HIGH;
    sConfigOC.OCFastMode = TIM_OCFAST_DISABLE;
    if (HAL_TIM_PWM_ConfigChannel(&htim3, &sConfigOC, TIM_CHANNEL_1) != HAL_OK) {
        Error_Handler();
    }

    /* MspPostInit switches PA6 to alternate-function push-pull. */
    HAL_TIM_MspPostInit(&htim3);
}

static void MX_USART1_UART_Init(void)
{
    huart1.Instance          = USART1;
    huart1.Init.BaudRate     = 115200u;
    huart1.Init.WordLength   = UART_WORDLENGTH_8B;
    huart1.Init.StopBits     = UART_STOPBITS_1;
    huart1.Init.Parity       = UART_PARITY_NONE;
    huart1.Init.Mode         = UART_MODE_TX_RX;
    huart1.Init.HwFlowCtl    = UART_HWCONTROL_NONE;
    huart1.Init.OverSampling = UART_OVERSAMPLING_16;
    if (HAL_UART_Init(&huart1) != HAL_OK) {
        Error_Handler();
    }
}

/* Output to both command channels. CDC_Write is a no-op until the host
 * has enumerated and configured the virtual COM port. */
static void CLI_Puts(const char *s)
{
    uint16_t n = (uint16_t)strlen(s);

    (void)HAL_UART_Transmit(&huart1, (uint8_t *)(void *)s, n, 100u);
    (void)CDC_Write((const uint8_t *)(const void *)s, n);
}

static void CLI_ShowCurrent(void)
{
    CLI_Puts("OK -> ");
    CLI_Puts(s_effect_names[WS2812_menu]);
    CLI_Puts("\r\n");
}

void CLI_PrintHelp(void)
{
    CLI_Puts("\r\n=== WS2812 controller (STM32F103, USB CDC or USART1 115200 8N1) ===\r\n");
    CLI_Puts("USB: connect the board USB Slave socket to the PC and open the new COM port.\r\n");
    char help_buf[48];

    CLI_Puts("End each command with CR/LF (tick \"send new line\").\r\n");
    (void)snprintf(help_buf, sizeof(help_buf),
                   "  1..%u or M1..M%u : select effect\r\n",
                   (unsigned)WS2812_MENU_LEN, (unsigned)WS2812_MENU_LEN);
    CLI_Puts(help_buf);
    CLI_Puts("  + / N / next   : next effect\r\n");
    CLI_Puts("  - / P / prev   : previous effect\r\n");
    CLI_Puts("  ? / H / help   : this help\r\n");
    CLI_ShowCurrent();
}

/* Feed one received byte (from USART1 or USB CDC) into the line editor.
 * Runs in interrupt context, so it must stay short and non-blocking. */
void CLI_FeedByte(uint8_t b)
{
    char c = (char)b;

    if ((c == '\r') || (c == '\n')) {
        if (s_cli_line_len > 0u) {
            s_cli_line[s_cli_line_len] = '\0';
            s_cli_line_ready = 1u;
            s_cli_line_len = 0u;
        }
    } else if (s_cli_line_ready == 0u) {
        if (s_cli_line_len < (CLI_LINE_MAX - 1u)) {
            s_cli_line[s_cli_line_len++] = c;
        } else {
            s_cli_line_len = 0u;   /* overlong line: discard and restart */
        }
    }
}

static void CLI_ProcessLine(const char *line)
{
    char work[CLI_LINE_MAX];
    char *p = work;
    char *q;
    uint8_t new_menu = WS2812_menu;
    uint8_t known = 1u;

    (void)strncpy(work, line, CLI_LINE_MAX - 1u);
    work[CLI_LINE_MAX - 1u] = '\0';

    while ((*p == ' ') || (*p == '\t')) {
        p++;
    }
    for (q = p; *q != '\0'; q++) {
        if ((*q >= 'a') && (*q <= 'z')) {
            *q = (char)(*q - ('a' - 'A'));
        }
    }

    if ((p[0] >= '1') && (p[0] <= '9') && (p[1] == '\0')
        && ((uint8_t)(p[0] - '1') < WS2812_MENU_LEN)) {
        new_menu = (uint8_t)(p[0] - '1');
    } else if ((p[0] == 'M') && (p[1] >= '1') && (p[1] <= '9') && (p[2] == '\0')
               && ((uint8_t)(p[1] - '1') < WS2812_MENU_LEN)) {
        new_menu = (uint8_t)(p[1] - '1');
    } else if ((strcmp(p, "+") == 0) || (strcmp(p, "N") == 0) || (strcmp(p, "NEXT") == 0)) {
        new_menu = (uint8_t)((WS2812_menu + 1u) % WS2812_MENU_LEN);
    } else if ((strcmp(p, "-") == 0) || (strcmp(p, "P") == 0) || (strcmp(p, "PREV") == 0)) {
        new_menu = (uint8_t)((WS2812_menu + WS2812_MENU_LEN - 1u) % WS2812_MENU_LEN);
    } else if ((strcmp(p, "?") == 0) || (strcmp(p, "H") == 0) || (strcmp(p, "HELP") == 0)) {
        CLI_PrintHelp();
        return;
    } else {
        known = 0u;
    }

    if (!known) {
        CLI_Puts("ERR unknown command, send ? for help.\r\n");
        return;
    }

    if (new_menu != WS2812_menu) {
        WS2812_menu = new_menu;
        key_save_request = 1u;   /* main loop persists the new menu to flash */
    }
    CLI_ShowCurrent();
}

/* HAL UART callbacks ------------------------------------------------------ */

void HAL_UART_RxCpltCallback(UART_HandleTypeDef *huart)
{
    if (huart->Instance == USART1) {
        CLI_FeedByte(s_uart_rx_byte);
        (void)HAL_UART_Receive_IT(&huart1, &s_uart_rx_byte, 1u);
    }
}

void HAL_UART_ErrorCallback(UART_HandleTypeDef *huart)
{
    if (huart->Instance == USART1) {
        /* Recover from ORE/framing noise (adapter unplugged, baud mismatch). */
        (void)HAL_UART_Receive_IT(&huart1, &s_uart_rx_byte, 1u);
    }
}

void Error_Handler(void)
{
    __disable_irq();
    while (1) {
    }
}

#ifdef USE_FULL_ASSERT
void assert_failed(uint8_t *file, uint32_t line)
{
    (void)file;
    (void)line;
    Error_Handler();
}
#endif
