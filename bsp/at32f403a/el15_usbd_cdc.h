// SPDX-License-Identifier: AGPL-3.0-or-later
// el15_usbd_cdc.h — Zero-heap AT32F403A USBD (0x40005C00) CDC-ACM transport
// Shared by Stage 0 Flash dumper and main SCPI-over-USB-C firmware.
#ifndef EL15_USBD_CDC_H
#define EL15_USBD_CDC_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

// C-02: Optional per-unit USB serial string (call before vEl15UsbdCdcInit; max 12 ASCII chars).
void vEl15UsbdCdcSetSerial(const char *pcSerial);

// Initializes HICK48 + ACC SOF calibration and AT32 USBD CDC-ACM (EP0/EP1/EP2/EP3).
void vEl15UsbdCdcInit(void);

// Services USB reset, suspend/wake, EP0 control transfers, EP2 OUT RX, and EP1 IN TX completions.
void vEl15UsbdCdcPoll(void);

// Returns true once USB host has issued SET_CONFIGURATION(1) and bus is not suspended.
bool bEl15UsbdCdcReady(void);

// Returns true when USB-CDC RX/TX rings, EP0/EP1 transfers, and pending USBD IRQ flags are all idle.
bool bEl15UsbdCdcIdle(void);

// Returns true once when USB bus reset, suspend, or DTR drop occurred (for A-09/A-14).
bool bEl15UsbdCdcTakeResetEvent(void);

// Pops up to u32Max bytes from RX ring (non-blocking).
uint32_t u32El15UsbdCdcRead(uint8_t *pu8Out, uint32_t u32Max);

// Enqueues bytes into TX ring and triggers EP1 IN transfer (returns bytes queued).
uint32_t u32El15UsbdCdcWrite(const uint8_t *pu8Data, uint32_t u32Len);

// Blocking helpers for Stage 0 dumper (continually calls vEl15UsbdCdcPoll).
uint8_t u8El15UsbdCdcGetByteBlocking(void);
void    vEl15UsbdCdcPutByteBlocking(uint8_t u8Byte);
void    vEl15UsbdCdcFlush(void);

#endif // EL15_USBD_CDC_H
