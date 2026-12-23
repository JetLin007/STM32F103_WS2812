/*
 * ws2812.c - WS2812 GRB framebuffer + TIM PWM DMA sender
 */
#include "ws2812.h"
#include <string.h>

/* One CCR half-word per bit; plus one leading slot and the low reset slots. */
#define WS2812_SLOT_COUNT  (1u + (WS2812_LED_NUM * 24u) + WS2812_RESET_SLOTS)

static TIM_HandleTypeDef *s_htim;
static uint32_t           s_channel;

/* Framebuffer stored in WIRE order: [0]=G, [1]=R, [2]=B (same as RGB_One). */
static uint8_t  s_fb[WS2812_LED_NUM][3];
static uint16_t s_dma[WS2812_SLOT_COUNT];

static volatile uint8_t s_busy = 0;

void WS2812_Init(TIM_HandleTypeDef *htim, uint32_t channel)
{
    s_htim = htim;
    s_channel = channel;
    WS2812_Clear();
}

void WS2812_SetPixel(uint16_t index, uint8_t r, uint8_t g, uint8_t b)
{
    if (index < WS2812_LED_NUM) {
        s_fb[index][0] = g;
        s_fb[index][1] = r;
        s_fb[index][2] = b;
    }
}

void WS2812_Clear(void)
{
    memset(s_fb, 0, sizeof(s_fb));
}

void HAL_TIM_PWM_PulseFinishedCallback(TIM_HandleTypeDef *htim)
{
    if (htim->Instance == TIM3) {
        s_busy = 0;
    }
}

void WS2812_Show(void)
{
    uint16_t n = 0;
    uint16_t i;
    uint8_t  c;
    int8_t   bit;
    uint32_t tickstart;

    if (s_htim == 0) {
        return;
    }

    /* Leading low slot: lets the first CC DMA request land before bits start. */
    s_dma[n++] = 0;

    for (i = 0; i < WS2812_LED_NUM; i++) {
        for (c = 0; c < 3; c++) {
            uint8_t value = s_fb[i][c];   /* G, R, B */
            for (bit = 7; bit >= 0; bit--) {
                if (value & (uint8_t)(1u << bit)) {
                    s_dma[n++] = WS2812_T1H_CCR;
                } else {
                    s_dma[n++] = WS2812_T0H_CCR;
                }
            }
        }
    }

    /* Keep the line low for > 50 us to latch the frame. */
    for (i = 0; i < WS2812_RESET_SLOTS; i++) {
        s_dma[n++] = 0;
    }

    s_busy = 1;
    if (HAL_TIM_PWM_Start_DMA(s_htim, s_channel, (uint32_t *)s_dma, n) != HAL_OK) {
        s_busy = 0;
        return;
    }

    /* A full 225-LED frame takes about 6.8 ms; allow a generous timeout. */
    tickstart = HAL_GetTick();
    while (s_busy && ((HAL_GetTick() - tickstart) < 100u)) {
        /* wait for DMA TC callback */
    }

    if (s_busy) {
        /* DMA did not finish: recover the timer/DMA state. */
        HAL_TIM_PWM_Stop_DMA(s_htim, s_channel);
        s_busy = 0;
    }

    /* Extra latch margin (reset slots above already provide 62.5 us). */
    HAL_Delay(1);
}
