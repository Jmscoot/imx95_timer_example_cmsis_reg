/*
 * Copyright (c) 2016, Freescale Semiconductor, Inc.
 * Copyright 2016-2021 NXP
 * All rights reserved.
 *
 * SPDX-License-Identifier: BSD-3-Clause
 */

/*
 * TPM2 오버플로 인터럽트마다 GPIO2_IO03을 토글하는 레지스터 레벨 예제.
 *
 *   출력 핀  : GPIO_IO03 패드 (EVK J22-3, GND는 J22-8)
 *   기대 파형: 1ms마다 토글 -> 주기 2ms, 500Hz 구형파
 *
 * i.MX95의 CCM(클럭)과 IOMUXC(핀먹스)는 M33의 System Manager(SM)가 관리한다.
 * 그래서 M7은 이 둘만 HAL(SCMI)로 SM에 요청하고, GPIO2와 TPM2는 직접 접근한다.
 */

#include "fsl_debug_console.h"
#include "board.h"
#include "app.h"
#include "hal_clock.h"
#include "hal_pinctrl.h"

/*******************************************************************************
 * Definitions
 ******************************************************************************/
#define OUT_PIN      3U /* GPIO2_IO03 */
#define OUT_PIN_MASK (1UL << OUT_PIN)

#define TIMER_PERIOD_US 1000U /* 토글 간격. LED로 눈으로 보려면 500000U */

#define TPM_CLK_HZ 24000000U /* OSC 24MHz */
#define TPM_PS     3U        /* SC[PS]: 분주비 = 2^PS -> 8분주 -> 3MHz */

/*******************************************************************************
 * Variables
 ******************************************************************************/
static volatile uint32_t g_tickCount = 0U;

/*******************************************************************************
 * Code
 ******************************************************************************/
/* 1) TPM2 소스 클럭 선택: OSC 24MHz (STM32의 RCC 클럭 소스/분주 설정에 해당) */
static void Clock_SelectSource(void)
{
    hal_clk_t clk = {
        .clk_id        = hal_clock_tpm2,
        .pclk_id       = hal_clock_osc24m,
        .rate          = TPM_CLK_HZ,
        .clk_round_opt = hal_clk_round_auto,
    };

    if (HAL_ClockSetParent(&clk) != (int32_t)kStatus_Success)
    {
        PRINTF("TPM2 clock: set parent failed\r\n");
    }
    if (HAL_ClockSetRate(&clk) != (int32_t)kStatus_Success)
    {
        PRINTF("TPM2 clock: set rate failed\r\n");
    }
}

/*
 * 2) GPIO2 클럭: 코드에서 따로 켜지 않는다.
 *    소스는 BUS_WAKEUP_CLK_ROOT(시스템 버스 클럭)이고, 게이트는 BLK_CTRL_WAKEUPMIX의
 *    QREQ_CTL_0[gpio2_qreq_n]에 있다. NXP의 rgpio 예제도 이 게이트를 건드리지 않고 GPIO2를 쓴다.
 */

/* 3) GPIO 핀 설정 */
static void Gpio_Init(void)
{
    /*
     * 3-1) 핀먹스와 패드 (STM32의 MODER/OSPEEDR/PUPDR에 해당). SM이 아래 레지스터에 써 준다.
     *      MUX_CTL 0x443C001C = 0 (ALT0 = GPIO2_IO03)
     *      PAD_CTL 0x443C0220 = DSE(15) | FSEL1(2) | PD
     */
    HAL_PinctrlSetPinMux(HAL_PINCTRL_PLATFORM_IOMUXC_PAD_GPIO_IO03__GPIO2_IO_BIT3, 0U);
    HAL_PinctrlSetPinCfg(HAL_PINCTRL_PLATFORM_IOMUXC_PAD_GPIO_IO03__GPIO2_IO_BIT3,
                         HAL_PINCTRL_PLATFORM_IOMUXC_PAD_DSE(15U) |
                         HAL_PINCTRL_PLATFORM_IOMUXC_PAD_FSEL1(2U) |
                         HAL_PINCTRL_PLATFORM_IOMUXC_PAD_PD_MASK);

    /* 3-2) GPIO2 레지스터 */
    GPIO2->PCNS &= ~OUT_PIN_MASK; /* 핀 제어 권한: Secure (rgpio 예제와 같은 설정) */
    GPIO2->PCOR = OUT_PIN_MASK;   /* 출력으로 바꾸기 전에 초기값 Low */
    GPIO2->PDDR |= OUT_PIN_MASK;  /* 방향: 출력 */
}

/* 4) TPM2 클럭 인가 (STM32의 RCC->APBxENR에 해당) */
static void Clock_EnableTpm2(void)
{
    hal_clk_t clk = {
        .clk_id = hal_clock_tpm2,
    };

    if (HAL_ClockEnable(&clk) != (int32_t)kStatus_Success)
    {
        PRINTF("TPM2 clock: enable failed\r\n");
    }
}

/* 5) TPM2 설정 */
static void Tpm2_Init(uint32_t clkHz)
{
    uint32_t cntHz = clkHz >> TPM_PS;
    uint32_t mod   = (uint32_t)(((uint64_t)cntHz * TIMER_PERIOD_US) / 1000000U) - 1U;

    /* 소프트웨어 리셋: 모든 레지스터가 초기값이 되고 카운터는 정지 상태 */
    TPM2->GLOBAL |= TPM_GLOBAL_RST_MASK;
    TPM2->GLOBAL &= ~TPM_GLOBAL_RST_MASK;

    /* 분주비 (STM32의 PSC). 카운터가 멈춘 상태(CMOD=0)에서만 바꿀 수 있다 */
    TPM2->SC = TPM_SC_PS(TPM_PS);

    /* 주기 (STM32의 ARR). 0 ~ MOD까지 세므로 주기는 MOD+1 카운트.
     * ERR008068 때문에 값이 실제로 반영될 때까지 다시 쓴다. */
    do
    {
        TPM2->MOD = mod;
    } while (TPM2->MOD != mod);

    /* 남아 있는 오버플로 플래그 클리어 (1을 쓰면 지워짐, STM32의 SR.UIF) */
    TPM2->STATUS = TPM_STATUS_TOF_MASK;

    /* 오버플로 인터럽트 허용 (STM32의 DIER.UIE) */
    TPM2->SC |= TPM_SC_TOIE_MASK;

    /* NVIC에서 TPM2 인터럽트 허용 */
    NVIC_ClearPendingIRQ(TPM2_IRQn);
    NVIC_EnableIRQ(TPM2_IRQn);

    /* 카운터 시작: CMOD=1, 내부 클럭으로 카운트 (STM32의 CR1.CEN) */
    TPM2->SC |= TPM_SC_CMOD(1U);
}

int main(void)
{
    uint32_t clkHz;
    uint32_t lastPrint     = 0U;
    uint32_t ticksPerPrint = 1000000U / TIMER_PERIOD_US;

    /* SM 통신, 디버그 UART, MPU 초기화 */
    BOARD_InitHardware();

    Clock_SelectSource(); /* 1) 소스 클럭 (2)는 별도 코드 없음) */
    Gpio_Init();          /* 3) GPIO 핀 */
    Clock_EnableTpm2();   /* 4) TPM2 클럭 인가 */

    /* 요청한 값이 아니라 실제 적용된 클럭으로 주기를 계산한다 */
    clkHz = (uint32_t)HAL_ClockGetRate(hal_clock_tpm2);
    PRINTF("\r\nTPM2 clock = %u Hz\r\n", clkHz);
    if (clkHz == 0U)
    {
        PRINTF("TPM2 clock is not running, stop here\r\n");
        while (true)
        {
        }
    }

    Tpm2_Init(clkHz); /* 5) TPM2 설정 및 시작 */
    PRINTF("SC = 0x%x, MOD = %u\r\n", TPM2->SC, TPM2->MOD);

    while (true)
    {
        /* 토글은 ISR이 한다. 여기서는 1초마다 카운트만 출력 */
        if ((g_tickCount - lastPrint) >= ticksPerPrint)
        {
            lastPrint += ticksPerPrint;
            PRINTF("tick = %u\r\n", lastPrint);
        }
        __WFI();
    }
}

void TPM2_IRQHandler(void)
{
    TPM2->STATUS = TPM_STATUS_TOF_MASK; /* 플래그 클리어 (write 1 to clear) */
    GPIO2->PTOR  = OUT_PIN_MASK;        /* 핀 토글 */
    g_tickCount++;
    __DSB(); /* 플래그 클리어가 끝나기 전에 ISR을 빠져나가 재진입하는 것을 방지 */
}
