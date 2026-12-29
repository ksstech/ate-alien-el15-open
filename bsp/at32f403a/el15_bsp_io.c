// SPDX-License-Identifier: AGPL-3.0-or-later
// el15_bsp_io.c — Verified AT32F403AVGT7 peripheral BSP for Alientek EL15
#include "el15_bsp_io.h"
#include "at32_regs.h"
#include "el15_bsp_clk.h"

#include <stddef.h>

// TMR1 (fan PA9 CH2, buzzer PA10 CH3), TMR2 (aux PB3 CH2), TMR3 (backlight PC9 CH4)
#define TMR1_CTRL1      REG32(TMR1_BASE + 0x00UL)
#define TMR1_SWEVT      REG32(TMR1_BASE + 0x14UL)
#define TMR1_CM1        REG32(TMR1_BASE + 0x18UL)
#define TMR1_CM2        REG32(TMR1_BASE + 0x1CUL)
#define TMR1_CCTRL      REG32(TMR1_BASE + 0x20UL)
#define TMR1_DIV        REG32(TMR1_BASE + 0x28UL)
#define TMR1_PR         REG32(TMR1_BASE + 0x2CUL)
#define TMR1_C2DT       REG32(TMR1_BASE + 0x38UL)
#define TMR1_C3DT       REG32(TMR1_BASE + 0x3CUL)
#define TMR1_BRK        REG32(TMR1_BASE + 0x44UL)

#define TMR2_CTRL1      REG32(TMR2_BASE + 0x00UL)
#define TMR2_SWEVT      REG32(TMR2_BASE + 0x14UL)
#define TMR2_CM1        REG32(TMR2_BASE + 0x18UL)
#define TMR2_CCTRL      REG32(TMR2_BASE + 0x20UL)
#define TMR2_DIV        REG32(TMR2_BASE + 0x28UL)
#define TMR2_PR         REG32(TMR2_BASE + 0x2CUL)
#define TMR2_C2DT       REG32(TMR2_BASE + 0x38UL)

#define TMR3_CTRL1      REG32(TMR3_BASE + 0x00UL)
#define TMR3_CM2        REG32(TMR3_BASE + 0x1CUL)
#define TMR3_CCTRL      REG32(TMR3_BASE + 0x20UL)
#define TMR3_DIV        REG32(TMR3_BASE + 0x28UL)
#define TMR3_PR         REG32(TMR3_BASE + 0x2CUL)
#define TMR3_C4DT       REG32(TMR3_BASE + 0x40UL)
#define TMR3_SWEVT      REG32(TMR3_BASE + 0x14UL)

// TMR5 (0x40000C00, APB1 bit 3, IRQ 50 -> NVIC_ISER1 bit 18) transient pulse timer (C-07)
#define TMR5_CTRL1      REG32(TMR5_BASE + 0x00UL)
#define TMR5_IDEN       REG32(TMR5_BASE + 0x0CUL)
#define TMR5_ISTS       REG32(TMR5_BASE + 0x10UL)
#define TMR5_SWEVT      REG32(TMR5_BASE + 0x14UL)
#define TMR5_CVAL       REG32(TMR5_BASE + 0x24UL)
#define TMR5_DIV        REG32(TMR5_BASE + 0x28UL)
#define TMR5_PR         REG32(TMR5_BASE + 0x2CUL)

typedef struct {
    uint32_t u32PortBase;
    uint8_t  u8Pin;
} el15_key_pin_t;

// Verified 9-button GPIO pinout from v2_seg1.bin:0x08019914..0x0801994B
static const el15_key_pin_t s_asKeyPins[el15KEY_COUNT] = {
    { GPIOE_BASE, 15U },
    { GPIOE_BASE, 14U },
    { GPIOB_BASE, 11U },
    { GPIOE_BASE, 13U },
    { GPIOB_BASE, 10U },
    { GPIOB_BASE,  0U },
    { GPIOE_BASE, 12U },
    { GPIOB_BASE,  1U },
    { GPIOD_BASE,  8U }
};

static void vGpioCfgPin(uint32_t u32PortBase, uint8_t u8Pin, uint32_t u32Mode4)
{
    uint32_t u32Shift = (uint32_t)(u8Pin & 7U) * 4U;
    if (u8Pin < 8U) {
        uint32_t u32V = GPIO_CFGLR(u32PortBase);
        u32V = (u32V & ~(0xFUL << u32Shift)) | ((u32Mode4 & 0xFUL) << u32Shift);
        GPIO_CFGLR(u32PortBase) = u32V;
    } else {
        uint32_t u32V = GPIO_CFGHR(u32PortBase);
        u32V = (u32V & ~(0xFUL << u32Shift)) | ((u32Mode4 & 0xFUL) << u32Shift);
        GPIO_CFGHR(u32PortBase) = u32V;
    }
}

void vEl15BspDacSet(uint16_t u16Ch1, uint16_t u16Ch2)
{
    if (u16Ch1 > 4095U) u16Ch1 = 4095U;
    if (u16Ch2 > 4095U) u16Ch2 = 4095U;
    DAC_D12RD = ((uint32_t)u16Ch1) | ((uint32_t)u16Ch2 << 16);
}

void vEl15BspDacSetDual(uint32_t u32Dual)
{
    DAC_D12RD = u32Dual & 0x0FFF0FFFUL;
}

void vEl15BspDacSetFine(uint16_t u16Ch2)
{
    if (u16Ch2 > 4095U) u16Ch2 = 4095U;
    DAC_D2DTH12R = u16Ch2;
}

uint16_t u16El15BspDacGetFine(void)
{
    return (uint16_t)(DAC_D2DTH12R & 0x0FFFUL);
}

#define NVIC_ISER1      REG32(0xE000E104UL) // IRQ 32..63 enable (USART1 = IRQ 37 -> bit 5, TMR5 = IRQ 50 -> bit 18)
#define NVIC_ICER1      REG32(0xE000E184UL) // IRQ 32..63 disable
#define NVIC_ICPR1      REG32(0xE000E284UL) // IRQ 32..63 clear-pending
#define USART1_IRQ_BIT  (1UL << 5)
#define TMR5_IRQ_BIT    (1UL << 18)

static el15_rx_ring_t *s_psBtRing = NULL;
static void (*s_pfTranIsr)(void)  = NULL;

void vEl15BspEarlySafeOff(void)
{
    // A-26: Enable GPIOA, TMR2, and DAC clocks before writing gate-OFF registers
    CRM_APB2EN |= (1UL << 2);
    CRM_APB1EN |= (1UL << 0) | (1UL << 29);
    GPIO_CLR(GPIOA_BASE) = (1UL << 1) | (1UL << 2);
    DAC_D12RD = 0x0FFF0000UL;
    TMR2_C2DT = 0UL;
}

void vEl15BspGateForceOff(void)
{
    // P1 (v2_seg1:0x080098C8): PA1=0, PA2=0, DAC1=0, DAC2=4095 (inverting vernier max-OFF), PB3=0
    GPIO_CLR(GPIOA_BASE) = (1UL << 1) | (1UL << 2);
    DAC_D12RD = 0x0FFF0000UL;
    TMR2_C2DT = 0UL;
}

void vEl15BspSetBank2(bool bEn)
{
    if (bEn) GPIO_SCR(GPIOA_BASE) = (1UL << 1);
    else     GPIO_CLR(GPIOA_BASE) = (1UL << 1);
}

bool bEl15BspGetBank2(void)
{
    return (GPIO_ODT(GPIOA_BASE) & (1UL << 1)) != 0UL;
}

void vEl15BspSetCvLoop(bool bCv)
{
    if (bCv) GPIO_SCR(GPIOA_BASE) = (1UL << 2);
    else     GPIO_CLR(GPIOA_BASE) = (1UL << 2);
}

bool bEl15BspPolarityOkPin(void)
{
    return (GPIO_IDT(GPIOB_BASE) & (1UL << 9)) != 0UL;
}

void vEl15BspAuxPowerPwm_pct(uint8_t u8Duty_pct)
{
    if (u8Duty_pct > 100U) u8Duty_pct = 100U;
    TMR2_C2DT = (uint32_t)u8Duty_pct;
}

void vEl15BspSetRemoteSense(bool bExt)
{
    // Verified v2_seg1:0x08009A20/0x08009CB0: PA1 is dual-bank current enable (NOT 4W relay).
    // 2W vs 4W selects factory cal Key 1 vs Key 3 in software; keep PA1 forced LOW while load is OFF.
    (void)bExt;
}

void vEl15BspBacklightDuty_pct(uint8_t u8Duty_pct)
{
    if (u8Duty_pct > 100U) {
        u8Duty_pct = 100U;
    }
    // TMR3_PR = 999 (1 kHz PWM), C4DT = u8Duty_pct * 10
    TMR3_C4DT = (uint32_t)u8Duty_pct * 10UL;
}

void vEl15BspFanDuty_pct(uint8_t u8Duty_pct)
{
    if (u8Duty_pct < 10U) {
        u8Duty_pct = 0U;
    } else if (u8Duty_pct > 100U) {
        u8Duty_pct = 100U;
    }
    // Verified v2_seg1:0x08006210..0x08006232 (TMR1_CH2 on PA9: <10% = 0 = OFF)
    TMR1_C2DT = (uint32_t)u8Duty_pct;
}

void vEl15BspBuzzerSet(uint8_t u8Level)
{
    if (u8Level > 4U) u8Level = 4U;
    // Verified v2_seg1:0x0800340A: TMR1_CH3 (PA10, 4 kHz piezo) duty = level * 3 (0..12%)
    TMR1_C3DT = (uint32_t)u8Level * 3UL;
}

void vEl15BspTranBindIsr(void (*pfIsr)(void))
{
    vEl15BspTranTimerStop();
    s_pfTranIsr = pfIsr;
}

void vEl15BspTranTimerStop(void)
{
    NVIC_ICER1 = TMR5_IRQ_BIT;
    if ((CRM_APB1EN & (1UL << 3)) != 0UL) {
        TMR5_CTRL1 = 0UL;
        TMR5_IDEN  = 0UL;
        TMR5_ISTS  = 0UL;
    }
    NVIC_ICPR1 = TMR5_IRQ_BIT;
    __asm__ volatile("dsb\nisb" ::: "memory");
}

void vEl15BspTranTimerStart(uint16_t u16Pr)
{
    CRM_APB1EN |= (1UL << 3); // TMR5EN (APB1=30 MHz -> timer clk = 60 MHz)
    TMR5_CTRL1  = 0UL;
    TMR5_IDEN   = 0UL;
    TMR5_DIV    = 599UL;      // 60 MHz / 600 = 100 kHz (10 us/tick)
    TMR5_PR     = (uint32_t)u16Pr;
    TMR5_CVAL   = 0UL;
    TMR5_SWEVT  = (1UL << 0); // Latch DIV/PR immediately
    TMR5_ISTS   = 0UL;        // Clear update flag set by SWEVT
    NVIC_ICPR1  = TMR5_IRQ_BIT;
    TMR5_IDEN   = (1UL << 0); // OVFIEN
    NVIC_ISER1  = TMR5_IRQ_BIT;
    TMR5_CTRL1  = (1UL << 0); // TMREN (non-preloaded PR so reload takes effect next cycle cleanly)
    __asm__ volatile("dsb\nisb" ::: "memory");
}

void vEl15BspTranTimerReload(uint16_t u16Pr)
{
    TMR5_PR = (uint32_t)u16Pr;
    if (TMR5_CVAL >= (uint32_t)u16Pr) {
        TMR5_CVAL = 0UL;
    }
}

void TMR5_IRQHandler(void)
{
    if ((TMR5_ISTS & (1UL << 0)) != 0UL) {
        TMR5_ISTS = 0UL;
        if (s_pfTranIsr) {
            s_pfTranIsr();
        } else {
            TMR5_CTRL1 = 0UL;
            TMR5_IDEN  = 0UL;
        }
    }
}

uint16_t u16El15BspAdc2Read(void)
{
    ADC2_OSQ1 = 0UL;       // 1 conversion
    ADC2_OSQ3 = 6UL;       // Channel 6 = PA6
    ADC2_CTRL2 |= (1UL << 22); // OCSWTRG start
    uint32_t u32Guard = 100000UL;
    while (((ADC2_STS & (1UL << 1)) == 0UL) && u32Guard--) {}
    return (uint16_t)(ADC2_ODT & 0x0FFFUL);
}

uint16_t u16El15BspKeysSample(void)
{
    uint16_t u16Mask = 0U;
    for (uint8_t i = 0U; i < el15KEY_COUNT; i++) {
        // Active-low tactile switches with internal pull-up
        if ((GPIO_IDT(s_asKeyPins[i].u32PortBase) & (1UL << s_asKeyPins[i].u8Pin)) == 0UL) {
            u16Mask |= (uint16_t)(1U << i);
        }
    }
    return u16Mask;
}

void vEl15BspIoInit(void)
{
    // Enable IOMUX + GPIOA..E + ADC2 + TMR1 on APB2, TMR2 + TMR3 + DAC on APB1
    CRM_APB2EN |= (1UL << 0) | (1UL << 2) | (1UL << 3) | (1UL << 4) | (1UL << 5) | (1UL << 6) | (1UL << 10) | (1UL << 11);
    CRM_APB1EN |= (1UL << 0) | (1UL << 1) | (1UL << 29);

    // Disable JTAG (keep SWD) to release PB3 (v2_seg1:0x08013E86)
    IOMUX_REMAP6 = (IOMUX_REMAP6 & ~(7UL << 16)) | (2UL << 16);

    // PA9 (TMR1_CH2 = cooling fan PWM) + PA10 (TMR1_CH3 = 4 kHz piezo buzzer), v2_seg1:0x08003290..0x08003460
    // APB2*2 = 240 MHz: DIV=599 -> 400 kHz tick, PR=99 -> 4.0 kHz PWM (250 us period); C2DT=0, C3DT=0
    IOMUX_REMAP4 = (IOMUX_REMAP4 & ~0xFUL) | 1UL;
    vGpioCfgPin(GPIOA_BASE, 9U, 0xBU);  // PA9 AF PP 50 MHz (fan PWM)
    vGpioCfgPin(GPIOA_BASE, 10U, 0xBU); // PA10 AF PP 50 MHz (buzzer)
    TMR1_DIV   = 599UL;
    TMR1_PR    = 99UL;
    TMR1_C2DT  = 0UL;                   // Fan OFF at boot
    TMR1_C3DT  = 0UL;                   // Buzzer OFF at boot
    TMR1_CM1   = (7UL << 12) | (1UL << 11); // CH2 PWM Mode B + preload
    TMR1_CM2   = (7UL << 4)  | (1UL << 3);  // CH3 PWM Mode B + preload
    TMR1_CCTRL = (1UL << 5) | (1UL << 4) | (1UL << 9) | (1UL << 8); // CH2+CH3 active-low enabled
    TMR1_BRK   = (1UL << 15);           // OEN (Main Output Enable)
    TMR1_SWEVT = (1UL << 0);
    TMR1_CTRL1 = (1UL << 7) | (1UL << 0);

    // PB3 -> TMR2_CH2 aux/power PWM (TMR2_GMUX_01: IOMUX_REMAP4 bits[5:4]=1, v2_seg1:0x0800975C)
    IOMUX_REMAP4 = (IOMUX_REMAP4 & ~(3UL << 4)) | (1UL << 4);
    vGpioCfgPin(GPIOB_BASE, 3U, 0xBU); // AF PP 50 MHz
    TMR2_DIV   = 5999UL;               // 60 MHz / 6000 = 10 kHz tick
    TMR2_PR    = 99UL;                 // 100 Hz PWM
    TMR2_C2DT  = 0UL;                  // OFF at boot
    TMR2_CM1   = (7UL << 12) | (1UL << 11); // CH2 PWM Mode B + preload
    TMR2_CCTRL = (1UL << 5) | (1UL << 4);   // C2P=1 (active low) | C2EN
    TMR2_SWEVT = (1UL << 0);
    TMR2_CTRL1 = (1UL << 7) | (1UL << 0);   // PRBEN | TMREN

    // PA4 (coarse), PA5 (inverting fine vernier): pre-load HARD-OFF (0, 4095) before enabling DAC (P1)
    vGpioCfgPin(GPIOA_BASE, 4U, 0x0U);
    vGpioCfgPin(GPIOA_BASE, 5U, 0x0U);
    DAC_D12RD = 0x0FFF0000UL;
    DAC_CTRL  = (1UL << 0) | (1UL << 16); // D1EN | D2EN (output buffers enabled: D1OBDIS=0, D2OBDIS=0)

    // PB9 reverse-polarity / fault sense input (floating, verified v2_seg1:0x08009A48)
    vGpioCfgPin(GPIOB_BASE, 9U, 0x4U);

    // PA6 analog input for ADC2_IN6 + AT32 ADC2 calibration sequence (A-11)
    vGpioCfgPin(GPIOA_BASE, 6U, 0x0U);
    ADC2_SPT2  = (7UL << 18); // Max sample time on ch6
    ADC2_CTRL2 = (1UL << 0) | (7UL << 17) | (1UL << 20); // ADCEN | SWTRG | OCTEN
    for (volatile uint32_t i = 0U; i < 2000UL; i++) {}   // t_STAB after ADCEN
    ADC2_CTRL2 |= (1UL << 3);                            // ADCALINIT (reset cal)
    for (uint32_t g = 100000UL; ((ADC2_CTRL2 & (1UL << 3)) != 0UL) && g--; ) {}
    ADC2_CTRL2 |= (1UL << 2);                            // ADCAL (start cal)
    for (uint32_t g = 100000UL; ((ADC2_CTRL2 & (1UL << 2)) != 0UL) && g--; ) {}

    // PA1 (bank-2 current enable) & PA2 (CC=0/CV=1 loop mux): force LOW at boot (P1, v2_seg1:0x08009A76)
    GPIO_CLR(GPIOA_BASE) = (1UL << 1) | (1UL << 2);
    vGpioCfgPin(GPIOA_BASE, 1U, 0x2U); // Output PP 2 MHz
    vGpioCfgPin(GPIOA_BASE, 2U, 0x2U); // Output PP 2 MHz

    // PE1 analog front-end power rail enable (verified v2_seg1:0x08014680, set HIGH after DAC/PA1/PA2=0)
    vGpioCfgPin(GPIOE_BASE, 1U, 0x2U);
    GPIO_SCR(GPIOE_BASE) = (1UL << 1);

    // Configure 9 verified physical keypad inputs with pull-ups (mode=0x8, ODT=1)
    for (uint8_t i = 0U; i < el15KEY_COUNT; i++) {
        vGpioCfgPin(s_asKeyPins[i].u32PortBase, s_asKeyPins[i].u8Pin, 0x8U);
        GPIO_SCR(s_asKeyPins[i].u32PortBase) = (1UL << s_asKeyPins[i].u8Pin);
    }

    // PC9 -> TMR3_CH4 (full remap TMR3_GMUX_0011: IOMUX_REMAP4 bits[11:8]=3, v2_seg1:0x08019696)
    // APB1=30 MHz (x2 for timer = 60 MHz): DIV=59 -> 1 MHz tick, PR=999 -> 1 kHz PWM
    IOMUX_REMAP4 = (IOMUX_REMAP4 & ~(0xFUL << 8)) | (3UL << 8);
    vGpioCfgPin(GPIOC_BASE, 9U, 0xBU); // AF PP 50 MHz
    TMR3_DIV   = 59UL;
    TMR3_PR    = 999UL;
    TMR3_C4DT  = 730UL;                // Default level 7 (~73%)
    TMR3_CM2   = (6UL << 12) | (1UL << 11); // CH4 PWM mode 1 + preload
    TMR3_CCTRL = (1UL << 12);          // C4EN
    TMR3_SWEVT = (1UL << 0);           // Update event
    TMR3_CTRL1 = (1UL << 7) | (1UL << 0); // PRBEN | TMREN
}

// ###################################### SPI4 (24-bit ADC) ######################################

static void vSpi4Cs(bool bHigh, void *pvCtx)
{
    (void)pvCtx;
    if (bHigh) {
        GPIO_SCR(GPIOE_BASE) = (1UL << 4);
    } else {
        GPIO_CLR(GPIOE_BASE) = (1UL << 4);
    }
}

static uint8_t u8Spi4Xfer(uint8_t u8Tx, void *pvCtx)
{
    (void)pvCtx;
    while ((SPI4_STS & (1UL << 1)) == 0UL) {} // TDBE
    SPI4_DT = u8Tx;
    while ((SPI4_STS & (1UL << 0)) == 0UL) {} // RDBF
    return (uint8_t)(SPI4_DT & 0xFFUL);
}

static void vSpi4Delay_ms(uint32_t u32Ms, void *pvCtx)
{
    (void)pvCtx;
    // Rough busy-wait at 240 MHz (~48,000 loops/ms) used only during ADC probe reset
    for (uint32_t m = 0U; m < u32Ms; m++) {
        for (volatile uint32_t i = 0U; i < 48000UL; i++) {}
    }
}

bool bEl15BspSpi4Drdy(void)
{
    return (GPIO_IDT(GPIOE_BASE) & (1UL << 3)) == 0UL; // Active-low PE3 DRDY
}

static void vSpi4SetMode(uint8_t u8Mode, void *pvCtx)
{
    (void)pvCtx;
    // DIV=8 (bits[5:3]=2 -> 30 MHz / 8 = 3.75 MHz), Master, SWCSEN+SWCSIL, SPIEN
    uint32_t u32PolPha = (u8Mode == 3U) ? ((1UL << 1) | (1UL << 0)) : (1UL << 0); // Mode 3 vs Mode 1
    SPI4_CTRL1 = 0UL;
    SPI4_CTRL1 = (1UL << 9) | (1UL << 8) | (1UL << 6) | (2UL << 3) | (1UL << 2) | u32PolPha;
}

void vEl15BspSpi4Bind(el15_adc_drv_t *psDrv)
{
    CRM_APB2EN |= (1UL << 6);  // GPIOE
    CRM_APB1EN |= (1UL << 16); // SPI4

    // PE2 SCK (AF PP), PE4 CS (GPIO PP high), PE5 MISO (input float), PE6 MOSI (AF PP), PE3 DRDY (input PU)
    GPIO_SCR(GPIOE_BASE) = (1UL << 4) | (1UL << 3);
    vGpioCfgPin(GPIOE_BASE, 2U, 0xBU);
    vGpioCfgPin(GPIOE_BASE, 3U, 0x8U);
    vGpioCfgPin(GPIOE_BASE, 4U, 0x3U);
    vGpioCfgPin(GPIOE_BASE, 5U, 0x4U);
    vGpioCfgPin(GPIOE_BASE, 6U, 0xBU);

    // Default to SPI Mode 1 (CPOL=0, CPHA=1, verified v2_seg1:0x08009E90 for LTD2220)
    vSpi4SetMode(1U, NULL);

    if (psDrv) {
        psDrv->pfCsSet      = vSpi4Cs;
        psDrv->pfSpiXfer    = u8Spi4Xfer;
        psDrv->pfDelay_ms   = vSpi4Delay_ms;
        psDrv->pfSetSpiMode = vSpi4SetMode;
        psDrv->pvUd         = NULL;
    }
}

// ###################################### USART1 (BT PB6/PB7 + PB8) ##############################

static void vBtSendAt(const char *pcCmd)
{
    // Pause USART1 RX IRQ while draining local AT response so AT replies do not enter SCPI ring
    vEl15BspBtIrqMask(true);
    uint32_t u32Len = 0U;
    while (pcCmd[u32Len] != '\0') u32Len++;
    vEl15BspBtWrite((const uint8_t *)pcCmd, u32Len);
    vSpi4Delay_ms(40U, NULL);
    uint8_t au8Drain[64];
    while (u32El15BspBtPollRead(au8Drain, sizeof(au8Drain)) > 0U) {}
    if (s_psBtRing) {
        vEl15BspBtIrqMask(false);
    }
}

void vEl15BspBtSetEnable(bool bEn)
{
    // Verified AT sequence from v2_seg1.bin:0x08008B94..0x08008D50 (CRLF terminated)
    if (bEn) {
        vBtSendAt("AT+SBSW1\r\n");
        vBtSendAt("AT+SSSW1\r\n");
        vBtSendAt("AT+SPR0\r\n");
        vBtSendAt("AT+SLED0\r\n");
    } else {
        vBtSendAt("AT+SBSW0\r\n");
        vBtSendAt("AT+SSSW0\r\n");
    }
}

void vEl15BspBtSetName(const char *pcName)
{
    if (!pcName || !pcName[0]) return;
    // C-01 + D-04: Validate strict [A-Za-z0-9_-] 1..9 chars before forming AT commands
    char acClean[10];
    uint32_t n = 0U;
    while (pcName[n] && n < 9U) {
        char ch = pcName[n];
        if (!((ch >= 'A' && ch <= 'Z') || (ch >= 'a' && ch <= 'z') ||
              (ch >= '0' && ch <= '9') || ch == '_' || ch == '-')) {
            return;
        }
        acClean[n++] = ch;
    }
    acClean[n] = '\0';

    char acCmd[24];
    static const char acBlePre[] = "AT+SBN";
    static const char acBleSuf[] = "_BLE\r\n";
    uint32_t k = 0U;
    for (uint32_t i = 0U; acBlePre[i]; i++) acCmd[k++] = acBlePre[i];
    for (uint32_t i = 0U; i < n; i++)       acCmd[k++] = acClean[i];
    for (uint32_t i = 0U; acBleSuf[i]; i++) acCmd[k++] = acBleSuf[i];
    acCmd[k] = '\0';
    vBtSendAt(acCmd);

    static const char acSppPre[] = "AT+SSN";
    static const char acSppSuf[] = "_SPP\r\n";
    k = 0U;
    for (uint32_t i = 0U; acSppPre[i]; i++) acCmd[k++] = acSppPre[i];
    for (uint32_t i = 0U; i < n; i++)       acCmd[k++] = acClean[i];
    for (uint32_t i = 0U; acSppSuf[i]; i++) acCmd[k++] = acSppSuf[i];
    acCmd[k] = '\0';
    vBtSendAt(acCmd);
}

void vEl15BspBtIrqMask(bool bMask)
{
    if (bMask) {
        NVIC_ICER1 = USART1_IRQ_BIT;
    } else {
        NVIC_ISER1 = USART1_IRQ_BIT;
    }
    __asm__ volatile("dsb\nisb" ::: "memory");
}

void vEl15BspBtBindRing(el15_rx_ring_t *psRing)
{
    vEl15BspBtIrqMask(true);
    s_psBtRing = psRing;
    if (psRing) {
        // Clear any stale STS/DT error flags before enabling RXNE + ERR IRQ (A-08)
        (void)USART1_STS;
        (void)USART1_DT;
        USART1_CTRL1 |= (1UL << 5); // RDBFIE
        USART1_CTRL3 |= (1UL << 0); // ERRIE
        vEl15BspBtIrqMask(false);
    } else {
        USART1_CTRL1 &= ~(1UL << 5);
        USART1_CTRL3 &= ~(1UL << 0);
    }
}

void USART1_IRQHandler(void)
{
    uint32_t u32Sts = USART1_STS;
    // A-08 Guardrail #3: On AT32F403A, ROERR/FERR/NERR/PERR clear via STS read followed by DT read
    if (u32Sts & ((1UL << 3) | (1UL << 2) | (1UL << 1) | (1UL << 0))) {
        (void)USART1_DT;
        if (s_psBtRing) {
            el15_rx_ring_mark_reset(s_psBtRing);
        }
        return;
    }
    while ((USART1_STS & (1UL << 5)) != 0UL) {
        uint8_t u8Ch = (uint8_t)(USART1_DT & 0xFFUL);
        if (s_psBtRing) {
            el15_rx_ring_push(s_psBtRing, &u8Ch, 1U);
        }
    }
}

bool bEl15BspBtStatusPin(void)
{
    return (GPIO_IDT(GPIOB_BASE) & (1UL << 8)) != 0UL;
}

void vEl15BspBtInit(void)
{
    CRM_APB2EN |= (1UL << 0) | (1UL << 3) | (1UL << 14); // IOMUX + GPIOB + USART1
    // USART1_GMUX_0001 -> PB6 TX, PB7 RX (IOMUX_REMAP5 bits[19:16]=1, v2_seg1:0x08019556)
    IOMUX_REMAP5 = (IOMUX_REMAP5 & ~(0xFUL << 16)) | (1UL << 16);
    // Disconnect XMC_NADV from PB7 (IOMUX_REMAP6 bit27=1, v2_seg1:0x0801969E)
    IOMUX_REMAP6 |= (1UL << 27);

    vGpioCfgPin(GPIOB_BASE, 6U, 0xBU); // PB6 AF PP 50 MHz (TX)
    vGpioCfgPin(GPIOB_BASE, 7U, 0x4U); // PB7 Floating input (RX)
    // PB8 input pull-up (BT link status, verified v2_seg1:0x080193D8)
    vGpioCfgPin(GPIOB_BASE, 8U, 0x8U);
    GPIO_SCR(GPIOB_BASE) = (1UL << 8);

    // PCLK2 = 120 MHz -> 120,000,000 / 115,200 = 1041.67 -> 0x0412 (115200 verified v2_seg1:0x08019560)
    USART1_BAUDR = (el15CLK_PCLK2_HZ + 57600UL) / 115200UL;
    USART1_CTRL1 = (1UL << 13) | (1UL << 3) | (1UL << 2); // UEN | TEN | REN

    vSpi4Delay_ms(50U, NULL);
    vEl15BspBtSetEnable(true);
}

void vEl15BspBtWrite(const uint8_t *pu8Data, uint32_t u32Len)
{
    for (uint32_t i = 0U; i < u32Len; i++) {
        uint32_t u32Guard = 200000UL; // Bounded wait (~4 ms max per byte)
        while (((USART1_STS & (1UL << 7)) == 0UL) && u32Guard--) {} // TDBE
        if ((USART1_STS & (1UL << 7)) == 0UL) break;
        USART1_DT = pu8Data[i];
    }
}

uint32_t u32El15BspBtPollRead(uint8_t *pu8Out, uint32_t u32Max)
{
    uint32_t u32N = 0U;
    while (u32N < u32Max && (USART1_STS & (1UL << 5)) != 0UL) { // RDBF
        pu8Out[u32N++] = (uint8_t)(USART1_DT & 0xFFUL);
    }
    return u32N;
}
