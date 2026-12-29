// SPDX-License-Identifier: AGPL-3.0-or-later
// el15_bsp_io.h — Verified AT32F403AVGT7 peripheral BSP for Alientek EL15
// Covers: SPI4 (24-bit ADC), USART1 (BT PB6/PB7), DAC (PA4/PA5), ADC2 (PA6),
//         PA1 (4-wire sense), TMR3_CH4 (PC9 BL PWM), and 9-button keypad.
#ifndef EL15_BSP_IO_H
#define EL15_BSP_IO_H

#include "el15_adc_drv.h"
#include "el15_rx_ring.h"

#include <stdbool.h>
#include <stdint.h>

// Verified 9 physical keypad pins (v2_seg1.bin:0x08019914..0x0801994B + live HW 2.0 map)
typedef enum {
    el15KEY_GEAR  = 0, // PE15 (Settings / DFU)
    el15KEY_UP    = 1, // PE14
    el15KEY_HOME  = 2, // PB11
    el15KEY_LEFT  = 3, // PE13
    el15KEY_OK    = 4, // PB10
    el15KEY_RIGHT = 5, // PB0
    el15KEY_BACK  = 6, // PE12
    el15KEY_DOWN  = 7, // PB1
    el15KEY_POWER = 8, // PD8
    el15KEY_COUNT = 9
} el15_key_id_t;

// P1 (A-26): Enables GPIOA/DAC/TMR2 clocks and forces power stage HARD-OFF before clock init.
void vEl15BspEarlySafeOff(void);

// Initializes GPIO clocks, safe gate-OFF DAC state, 9 keypad inputs, PA1 sense, and TMR3_CH4 BL.
void vEl15BspIoInit(void);

// Sets DAC_OUT1 (PA4 coarse) and DAC_OUT2 (PA5 inverting fine vernier) 12-bit outputs.
void     vEl15BspDacSet(uint16_t u16Ch1, uint16_t u16Ch2);
void     vEl15BspDacSetDual(uint32_t u32Dual);
void     vEl15BspDacSetFine(uint16_t u16Ch2);
uint16_t u16El15BspDacGetFine(void);
void     vEl15BspGateForceOff(void);

// Power-stage control & sense pins (verified v2_seg1:0x0800984C..0x08009BF0)
void vEl15BspSetBank2(bool bEn);        // PA1: 0=Bank 1 (<=1.2A), 1=Dual-Bank (>1.2A / CV)
bool bEl15BspGetBank2(void);            // Reads PA1 output latch
void vEl15BspSetCvLoop(bool bCv);       // PA2: 0=CC loop, 1=CV loop
bool bEl15BspPolarityOkPin(void);       // PB9: 1=normal polarity, 0 when V>1V=reverse fault
void vEl15BspAuxPowerPwm_pct(uint8_t u8Duty_pct); // PB3 TMR2_CH2 100 Hz load-power PWM

// Switches 2W/4W software sense hook (PA1 is Bank-2 enable, not 4W relay).
void vEl15BspSetRemoteSense(bool bExt);

// Sets PC9 TMR3_CH4 LCD backlight PWM duty (0..100 % at 1 kHz).
void vEl15BspBacklightDuty_pct(uint8_t u8Duty_pct);

// Sets PA9 TMR1_CH2 cooling fan PWM duty (0..100 % at 4 kHz; <10% = 0% OFF).
void vEl15BspFanDuty_pct(uint8_t u8Duty_pct);

// Sets PA10 TMR1_CH3 4 kHz piezo buzzer volume level (0 = OFF, 1..4 -> duty 3/6/9/12%).
void vEl15BspBuzzerSet(uint8_t u8Level);

// TMR5 (0x40000C00, IRQ 50, 100 kHz tick) transient pulse timer helpers (C-07)
void vEl15BspTranBindIsr(void (*pfIsr)(void));
void vEl15BspTranTimerStart(uint16_t u16Pr);
void vEl15BspTranTimerReload(uint16_t u16Pr);
void vEl15BspTranTimerStop(void);

// Reads single conversion from ADC2_IN6 (PA6, 12-bit 0..4095).
uint16_t u16El15BspAdc2Read(void);

// Returns active-low bitmask of pressed physical keys (bits 0..8 matching el15_key_id_t).
uint16_t u16El15BspKeysSample(void);

// Initializes SPI4 (PE2/4/5/6, PE3 DRDY) and binds callbacks into el15_adc_drv_t.
void vEl15BspSpi4Bind(el15_adc_drv_t *psDrv);
bool bEl15BspSpi4Drdy(void);

// Initializes remapped USART1 (PB6 TX / PB7 RX @ 115200 8N1) and PB8 status for BT module.
void     vEl15BspBtInit(void);
void     vEl15BspBtBindRing(el15_rx_ring_t *psRing);
void     vEl15BspBtIrqMask(bool bMask);
void     vEl15BspBtSetEnable(bool bEn);
void     vEl15BspBtSetName(const char *pcName);
bool     bEl15BspBtStatusPin(void);
void     vEl15BspBtWrite(const uint8_t *pu8Data, uint32_t u32Len);
uint32_t u32El15BspBtPollRead(uint8_t *pu8Out, uint32_t u32Max);

#endif // EL15_BSP_IO_H
