// SPDX-License-Identifier: AGPL-3.0-or-later
// el15_bsp_io.h — Verified AT32F403AVGT7 peripheral BSP for Alientek EL15
// Covers: SPI4 (24-bit ADC), USART1 (BT PB6/PB7), DAC (PA4/PA5), ADC2 (PA6),
//         PA1 (4-wire sense), TMR3_CH4 (PC9 BL PWM), and 9-button keypad.
#ifndef EL15_BSP_IO_H
#define EL15_BSP_IO_H

#include "el15_adc_drv.h"

#include <stdbool.h>
#include <stdint.h>

// Verified 9 physical keypad pins from v2_seg1.bin:0x08019914..0x0801994B
typedef enum {
    el15KEY_0_PE15 = 0,
    el15KEY_1_PE14 = 1,
    el15KEY_2_PB11 = 2,
    el15KEY_3_PE13 = 3,
    el15KEY_4_PB10 = 4,
    el15KEY_5_PB0  = 5,
    el15KEY_6_PE12 = 6,
    el15KEY_7_PB1  = 7,
    el15KEY_8_PD8  = 8,
    el15KEY_COUNT  = 9
} el15_key_id_t;

// Initializes GPIO clocks, safe gate-OFF DAC state, 9 keypad inputs, PA1 sense, and TMR3_CH4 BL.
void vEl15BspIoInit(void);

// Sets DAC_OUT1 (PA4) and DAC_OUT2 (PA5) 12-bit outputs (0..4095). Safe zero on fault.
void vEl15BspDacSet(uint16_t u16Ch1, uint16_t u16Ch2);
void vEl15BspGateForceOff(void);

// Switches PA1 4-wire XT30 remote sense relay/mux.
void vEl15BspSetRemoteSense(bool bExt);

// Sets PC9 TMR3_CH4 LCD backlight PWM duty (0..100 % at 1 kHz).
void vEl15BspBacklightDuty_pct(uint8_t u8Duty_pct);

// Sets PB3 TMR2_CH2 cooling fan PWM duty (0..100 % at 100 Hz; 0 = OFF).
void vEl15BspFanDuty_pct(uint8_t u8Duty_pct);

// Reads single conversion from ADC2_IN6 (PA6, 12-bit 0..4095).
uint16_t u16El15BspAdc2Read(void);

// Returns active-low bitmask of pressed physical keys (bits 0..8 matching el15_key_id_t).
uint16_t u16El15BspKeysSample(void);

// Initializes SPI4 (PE2/4/5/6, PE3 DRDY) and binds callbacks into el15_adc_drv_t.
void vEl15BspSpi4Bind(el15_adc_drv_t *psDrv);
bool bEl15BspSpi4Drdy(void);

// Initializes remapped USART1 (PB6 TX / PB7 RX @ 115200 8N1) and PB8 status for BT module.
void     vEl15BspBtInit(void);
void     vEl15BspBtSetEnable(bool bEn);
bool     bEl15BspBtStatusPin(void);
void     vEl15BspBtWrite(const uint8_t *pu8Data, uint32_t u32Len);
uint32_t u32El15BspBtPollRead(uint8_t *pu8Out, uint32_t u32Max);

#endif // EL15_BSP_IO_H
