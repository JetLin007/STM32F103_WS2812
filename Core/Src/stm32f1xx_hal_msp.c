/*
 * stm32f1xx_hal_msp.c - HAL MSP init: TIM3_CH1 PWM DMA on PA6
 */
#include "main.h"

DMA_HandleTypeDef hdma_tim3_ch1;

void HAL_MspInit(void)
{
    __HAL_RCC_AFIO_CLK_ENABLE();
    __HAL_RCC_PWR_CLK_ENABLE();

    HAL_NVIC_SetPriorityGrouping(NVIC_PRIORITYGROUP_4);

    /* Use PA13/PA14 as SWD only, free PA15/PB3/PB4 (like CubeMX "SWD"). */
    __HAL_AFIO_REMAP_SWJ_NOJTAG();
}

void HAL_TIM_PWM_MspInit(TIM_HandleTypeDef *htim_pwm)
{
    if (htim_pwm->Instance == TIM3) {
        __HAL_RCC_TIM3_CLK_ENABLE();
        __HAL_RCC_GPIOA_CLK_ENABLE();
        __HAL_RCC_DMA1_CLK_ENABLE();

        /* TIM3_CH1 -> DMA1 Channel6 (fixed request mapping on STM32F103). */
        hdma_tim3_ch1.Instance = DMA1_Channel6;
        hdma_tim3_ch1.Init.Direction = DMA_MEMORY_TO_PERIPH;
        hdma_tim3_ch1.Init.PeriphInc = DMA_PINC_DISABLE;
        hdma_tim3_ch1.Init.MemInc = DMA_MINC_ENABLE;
        hdma_tim3_ch1.Init.PeriphDataAlignment = DMA_PDATAALIGN_HALFWORD;
        hdma_tim3_ch1.Init.MemDataAlignment = DMA_MDATAALIGN_HALFWORD;
        hdma_tim3_ch1.Init.Mode = DMA_NORMAL;
        hdma_tim3_ch1.Init.Priority = DMA_PRIORITY_HIGH;
        if (HAL_DMA_Init(&hdma_tim3_ch1) != HAL_OK) {
            Error_Handler();
        }

        __HAL_LINKDMA(htim_pwm, hdma[TIM_DMA_ID_CC1], hdma_tim3_ch1);
    }
}

void HAL_TIM_MspPostInit(TIM_HandleTypeDef *htim)
{
    GPIO_InitTypeDef GPIO_InitStruct = {0};

    if (htim->Instance == TIM3) {
        __HAL_RCC_GPIOA_CLK_ENABLE();

        GPIO_InitStruct.Pin = WS2812_DIN_Pin;          /* PA6 = TIM3_CH1 */
        GPIO_InitStruct.Mode = GPIO_MODE_AF_PP;
        GPIO_InitStruct.Speed = GPIO_SPEED_FREQ_HIGH;
        HAL_GPIO_Init(WS2812_DIN_GPIO_Port, &GPIO_InitStruct);
    }
}

void HAL_TIM_PWM_MspDeInit(TIM_HandleTypeDef *htim_pwm)
{
    if (htim_pwm->Instance == TIM3) {
        __HAL_RCC_TIM3_CLK_DISABLE();
        HAL_DMA_DeInit(&hdma_tim3_ch1);
    }
}

void HAL_UART_MspInit(UART_HandleTypeDef *huart)
{
    GPIO_InitTypeDef GPIO_InitStruct = {0};

    if (huart->Instance == USART1) {
        __HAL_RCC_USART1_CLK_ENABLE();
        __HAL_RCC_GPIOA_CLK_ENABLE();

        /* PA9 = USART1_TX: alternate-function push-pull */
        GPIO_InitStruct.Pin   = GPIO_PIN_9;
        GPIO_InitStruct.Mode  = GPIO_MODE_AF_PP;
        GPIO_InitStruct.Speed = GPIO_SPEED_FREQ_HIGH;
        HAL_GPIO_Init(GPIOA, &GPIO_InitStruct);

        /* PA10 = USART1_RX: pull-up input (idle high when adapter absent) */
        GPIO_InitStruct.Pin  = GPIO_PIN_10;
        GPIO_InitStruct.Mode = GPIO_MODE_INPUT;
        GPIO_InitStruct.Pull = GPIO_PULLUP;
        HAL_GPIO_Init(GPIOA, &GPIO_InitStruct);

        HAL_NVIC_SetPriority(USART1_IRQn, 2, 0);
        HAL_NVIC_EnableIRQ(USART1_IRQn);
    }
}
