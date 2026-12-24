/*
 * ws2812.c - WS2812 GRB framebuffer + TIM PWM DMA sender
 *
 * Two identical data lines are driven from the same encoded buffer:
 *   PA6 = TIM3_CH1  + DMA1 Channel6 (HAL managed, frame completion source)
 *   PA7 = TIM1_CH1N + DMA1 Channel2 (register-level mirror for panel 2)
 * Both panels therefore receive the exact same bit stream and show the
 * same frame; only one framebuffer and one DMA buffer are needed.
 *
 * PA7 cannot use TIM3_CH2: on STM32F103 its DMA request is not connected
 * to any DMA1 channel (verified against the RM0008 mapping table and on
 * silicon). PA7's other timer function, TIM1_CH1N (complementary CH1
 * output of the advanced timer TIM1), does have a DMA path: the TIM1_CH1
 * capture/compare 1 request is fixed-mapped to DMA1 Channel2.
 * IMPORTANT: after reset TIM1_CH1N is routed to PB13; PA7 gets it only
 * after enabling the TIM1 PARTIAL remap (AFIO_MAPR TIM1_REMAP = 01).
 * Verified on silicon: without the remap the DMA completes but the PA7
 * pad stays low; with it PA7 outputs the identical waveform.
 * Partial remap also maps BKIN->PA6 and CH2N/CH3N->PB0/PB1, but those
 * functions stay disabled (BKE=0, CC2NE=CC3NE=0), so panel 1 on PA6 and
 * the PB0/PB1 buttons are unaffected. Only CH1N is enabled, so
 * PA8/TIM1_CH1 (heartbeat GPIO) is never switched to the timer.
 * TIM1 is clocked at the same 72 MHz, so PSC=0 / ARR=89 produces the
 * identical 1.25 us bit timing.
 */
#include "ws2812.h"
#include "main.h"
#include <string.h>

/* One CCR half-word per bit; plus one leading slot and the low reset slots. */
#define WS2812_SLOT_COUNT  (1u + (WS2812_LED_NUM * 24u) + WS2812_RESET_SLOTS)

/* STM32F103 fixed DMA request map: TIM1_CH1 (drives OC1REF, hence both
 * CH1 on PA8 and CH1N on PA7) -> DMA1 Channel2. */
#define WS2812_MIRROR_TIM  TIM1
#define WS2812_MIRROR_DMA  DMA1_Channel2

static TIM_HandleTypeDef *s_htim;
static uint32_t           s_channel;

/* Framebuffer stored in WIRE order: [0]=G, [1]=R, [2]=B (same as RGB_One). */
static uint8_t  s_fb[WS2812_LED_NUM][3];
static uint16_t s_dma[WS2812_SLOT_COUNT];

/* Shadow of the last frame actually transmitted, for WS2812_ShowIfChanged().
 * WS2812 LEDs hold their latched frame with no refresh, so an unchanged
 * frame never needs re-sending -- and every extra transmission is another
 * chance for a marginal 3.3 V link / supply to latch a wrong color. */
static uint8_t  s_sent_fb[WS2812_LED_NUM][3];
static uint8_t  s_sent_valid = 0u;

static volatile uint8_t s_busy = 0;

/* Configure PA7 / TIM1_CH1N as the second WS2812 data line. TIM1 is an
 * advanced timer on APB2; with APB2 prescaler = 1 its timer clock is the
 * same 72 MHz as TIM3, so ARR=89 / PSC=0 gives identical 1.25 us slots.
 * CCR1 is fed by DMA1 Channel2 (fixed TIM1_CH1 request mapping); OC1REF
 * then reaches the PA7 pad through the complementary CH1N output, which
 * needs the TIM1 partial remap (default CH1N pin is PB13). */
static void ws2812_mirror_init(void)
{
    GPIO_InitTypeDef gpio = {0};

    __HAL_RCC_GPIOA_CLK_ENABLE();
    __HAL_RCC_AFIO_CLK_ENABLE();
    __HAL_RCC_DMA1_CLK_ENABLE();
    __HAL_RCC_TIM1_CLK_ENABLE();

    /* TIM1 partial remap: CH1N -> PA7 (also BKIN -> PA6, CH2N/CH3N ->
     * PB0/PB1, all left disabled). Read-modify-write preserves SWJ_CFG. */
    __HAL_AFIO_REMAP_TIM1_PARTIAL();

    gpio.Pin   = WS2812_DIN2_Pin;       /* PA7 = TIM1_CH1N after remap */
    gpio.Mode  = GPIO_MODE_AF_PP;
    /* Fast edges are needed: datasheet T0H typ is only 0.30 us. Ringing on
     * the jumper wire is damped by the external 240 ohm series resistor. */
    gpio.Speed = GPIO_SPEED_FREQ_HIGH;
    HAL_GPIO_Init(WS2812_DIN2_GPIO_Port, &gpio);

    WS2812_MIRROR_TIM->PSC   = 0;
    WS2812_MIRROR_TIM->ARR   = WS2812_TIM_PERIOD;
    WS2812_MIRROR_TIM->CR1   = TIM_CR1_ARPE;
    WS2812_MIRROR_TIM->CCMR1 = TIM_CCMR1_OC1PE |
                                TIM_CCMR1_OC1M_1 | TIM_CCMR1_OC1M_2; /* PWM1 */
    /* Complementary CH1N output on PA7 only. CC1E is deliberately left 0
     * so CH1/PA8 (the heartbeat LED GPIO) is not taken over by the timer. */
    WS2812_MIRROR_TIM->CCER  = TIM_CCER_CC1NE;
    WS2812_MIRROR_TIM->CCR1  = 0;
    /* Advanced timers require the main output enable (MOE) for outputs. */
    WS2812_MIRROR_TIM->BDTR  = TIM_BDTR_MOE;

    /* DMA1 Channel2 (TIM1_CH1 request fixed mapping):
     * memory -> TIM1->CCR1 (OC1REF -> CH1N/PA7), 16-bit both sides,
     * memory increment, high priority.
     * CMAR/CNDTR are reprogrammed for every frame in WS2812_Show(). */
    WS2812_MIRROR_DMA->CCR  = 0;
    WS2812_MIRROR_DMA->CPAR = (uint32_t)&WS2812_MIRROR_TIM->CCR1;
    WS2812_MIRROR_DMA->CCR  = DMA_CCR_MINC | DMA_CCR_PSIZE_0 |
                              DMA_CCR_MSIZE_0 | DMA_CCR_DIR |
                              DMA_CCR_PL_1;
}

void WS2812_Init(TIM_HandleTypeDef *htim, uint32_t channel)
{
    s_htim = htim;
    s_channel = channel;
    ws2812_mirror_init();
    WS2812_Clear();
}

void WS2812_SetPixel(uint16_t index, uint8_t r, uint8_t g, uint8_t b)
{
    if (index < WS2812_LED_NUM) {
        /* Single global dimming point; wire order is G, R, B. */
        s_fb[index][0] = (uint8_t)(((uint16_t)g * WS2812_MASTER_BRIGHTNESS) / 255u);
        s_fb[index][1] = (uint8_t)(((uint16_t)r * WS2812_MASTER_BRIGHTNESS) / 255u);
        s_fb[index][2] = (uint8_t)(((uint16_t)b * WS2812_MASTER_BRIGHTNESS) / 255u);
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
    uint32_t total_units = 0u;
    uint8_t  scale_frame = 0u;

    if (s_htim == 0) {
        return;
    }

    /* Software current budget: sum the encoded (already brightness-scaled)
     * duty bytes of the whole frame and, when over budget, scale every byte
     * proportionally during encoding below. */
    for (i = 0u; i < WS2812_LED_NUM; i++) {
        total_units += (uint32_t)s_fb[i][0] +
                       (uint32_t)s_fb[i][1] +
                       (uint32_t)s_fb[i][2];
    }
#if (WS2812_FRAME_BUDGET > 0u)
    if (total_units > (uint32_t)WS2812_FRAME_BUDGET) {
        scale_frame = 1u;
    }
#endif

    /* Leading low slot: lets the first CC DMA request land before bits start. */
    s_dma[n++] = 0;

    for (i = 0; i < WS2812_LED_NUM; i++) {
        for (c = 0; c < 3; c++) {
            uint8_t value = s_fb[i][c];   /* G, R, B */
            if (scale_frame != 0u) {
                value = (uint8_t)(((uint32_t)value *
                                   (uint32_t)WS2812_FRAME_BUDGET) /
                                  total_units);
            }
            for (bit = 7; bit >= 0; bit--) {
                if (value & (uint8_t)(1u << bit)) {
                    s_dma[n++] = WS2812_T1H_CCR;
                } else {
                    s_dma[n++] = WS2812_T0H_CCR;
                }
            }
        }
    }

    /* Keep the line low for 200 slots x 1.25 us = 250 us to latch. */
    for (i = 0; i < WS2812_RESET_SLOTS; i++) {
        s_dma[n++] = 0;
    }

    /* Restart both timebases from CNT = 0 and clear stale flags, so the two
     * streams (TIM3_CH1/DMA1_CH6 and TIM1_CH1N/DMA1_CH2) start clean. */
    __HAL_TIM_DISABLE(s_htim);
    __HAL_TIM_SET_COUNTER(s_htim, 0);
    s_htim->Instance->SR = 0;

    WS2812_MIRROR_TIM->CR1 &= ~TIM_CR1_CEN;
    WS2812_MIRROR_TIM->CNT  = 0;
    WS2812_MIRROR_TIM->SR   = 0;

    /* Arm the mirrored TIM1_CH1N stream from the very same s_dma buffer. */
    WS2812_MIRROR_DMA->CCR  &= ~DMA_CCR_EN;
    WS2812_MIRROR_DMA->CMAR  = (uint32_t)s_dma;
    WS2812_MIRROR_DMA->CNDTR = n;
    WS2812_MIRROR_TIM->CCR1  = 0;
    WS2812_MIRROR_DMA->CCR  |= DMA_CCR_EN;
    WS2812_MIRROR_TIM->DIER |= TIM_DIER_CC1DE;
    WS2812_MIRROR_TIM->CR1  |= TIM_CR1_CEN;

    s_busy = 1;
    if (HAL_TIM_PWM_Start_DMA(s_htim, s_channel, (uint32_t *)s_dma, n) != HAL_OK) {
        WS2812_MIRROR_DMA->CCR &= ~DMA_CCR_EN;
        WS2812_MIRROR_TIM->DIER &= ~TIM_DIER_CC1DE;
        WS2812_MIRROR_TIM->CR1 &= ~TIM_CR1_CEN;
        s_busy = 0;
        return;
    }

    /* A full 217-LED frame takes about 6.5 ms; allow a generous timeout.
     * Completion is signalled by the CH1 DMA TC IRQ; the CH1N stream has the
     * same length and timebase and finishes in the same timer cycles. */
    tickstart = HAL_GetTick();
    while (s_busy && ((HAL_GetTick() - tickstart) < 100u)) {
        /* wait for DMA TC callback */
    }

    if (s_busy) {
        /* DMA did not finish: recover the timer/DMA state on both channels. */
        HAL_TIM_PWM_Stop_DMA(s_htim, s_channel);
        WS2812_MIRROR_DMA->CCR &= ~DMA_CCR_EN;
        WS2812_MIRROR_TIM->DIER &= ~TIM_DIER_CC1DE;
        WS2812_MIRROR_TIM->CR1 &= ~TIM_CR1_CEN;
        s_busy = 0;
    }

    /* Extra latch margin (reset slots above already provide 250 us). */
    HAL_Delay(1);
}

void WS2812_ShowIfChanged(uint8_t force)
{
    if ((force == 0u) && (s_sent_valid != 0u) &&
        (memcmp(s_fb, s_sent_fb, sizeof(s_fb)) == 0)) {
        return;
    }

    WS2812_Show();
    memcpy(s_sent_fb, s_fb, sizeof(s_sent_fb));
    s_sent_valid = 1u;
}
