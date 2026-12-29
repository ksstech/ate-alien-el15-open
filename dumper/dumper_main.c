// SPDX-License-Identifier: AGPL-3.0-or-later
// dumper_main.c — Stage 0 minimal READ-ONLY flash & option-byte dumper
//
// P1 SAFETY:
//   - Contains ZERO flash erase or write routines.
//   - Never energizes the MOSFET gate driver or DAC.
//   - Linked at 0x08001000 so stock 4 KB bootloader (0x08000000) is untouched.
//   - Streams CRC32-framed reads of: flash size, 96-bit UID, option bytes,
//     4 KB bootloader, and upper flash (0x08020000..end_of_flash).
#include "at32_regs.h"
#include "dumper_proto.h"
#include "el15_bsp_clk.h"
#include "el15_usbd_cdc.h"

#include <stddef.h>
#include <stdint.h>

static uint32_t u32DmpCrc32(const uint8_t *pu8Data, size_t xLen)
{
    uint32_t u32Crc = 0xFFFFFFFFUL;
    for (size_t xI = 0U; xI < xLen; xI++) {
        u32Crc ^= (uint32_t)pu8Data[xI];
        for (int iB = 0; iB < 8; iB++) {
            uint32_t u32Mask = (uint32_t)-(int32_t)(u32Crc & 1UL);
            u32Crc = (u32Crc >> 1) ^ (0xEDB88320UL & u32Mask);
        }
    }
    return ~u32Crc;
}

// Single-cable USB-C CDC transport (AT32F403A USBD 0x40005C00 + HICK48/ACC)
static void vTxByte(uint8_t u8Byte)
{
    vEl15UsbdCdcPutByteBlocking(u8Byte);
}

static uint8_t u8RxByte(void)
{
    return u8El15UsbdCdcGetByteBlocking();
}

static void vPutU16Le(uint8_t *pu8Dst, uint16_t u16Val)
{
    pu8Dst[0] = (uint8_t)(u16Val & 0xFFU);
    pu8Dst[1] = (uint8_t)((u16Val >> 8) & 0xFFU);
}

static void vPutU32Le(uint8_t *pu8Dst, uint32_t u32Val)
{
    pu8Dst[0] = (uint8_t)(u32Val & 0xFFU);
    pu8Dst[1] = (uint8_t)((u32Val >> 8) & 0xFFU);
    pu8Dst[2] = (uint8_t)((u32Val >> 16) & 0xFFU);
    pu8Dst[3] = (uint8_t)((u32Val >> 24) & 0xFFU);
}

static uint16_t u16GetU16Le(const uint8_t *pu8Src)
{
    return (uint16_t)pu8Src[0] | (uint16_t)((uint16_t)pu8Src[1] << 8);
}

static uint32_t u32GetU32Le(const uint8_t *pu8Src)
{
    return (uint32_t)pu8Src[0]
         | ((uint32_t)pu8Src[1] << 8)
         | ((uint32_t)pu8Src[2] << 16)
         | ((uint32_t)pu8Src[3] << 24);
}

static void vSendRsp(uint8_t u8Cmd, uint8_t u8Status, uint32_t u32Addr,
                     const uint8_t *pu8Data, uint16_t u16Len)
{
    uint8_t au8Hdr[9];
    au8Hdr[0] = DMP_MAGIC_RSP;
    au8Hdr[1] = u8Cmd;
    au8Hdr[2] = u8Status;
    vPutU32Le(&au8Hdr[3], u32Addr);
    vPutU16Le(&au8Hdr[7], u16Len);

    // Compute streaming CRC32 over header + payload
    uint32_t u32Crc = 0xFFFFFFFFUL;
    for (size_t xI = 0U; xI < sizeof(au8Hdr); xI++) {
        u32Crc ^= (uint32_t)au8Hdr[xI];
        for (int iB = 0; iB < 8; iB++) {
            uint32_t u32Mask = (uint32_t)-(int32_t)(u32Crc & 1UL);
            u32Crc = (u32Crc >> 1) ^ (0xEDB88320UL & u32Mask);
        }
        vTxByte(au8Hdr[xI]);
    }
    for (uint16_t u16I = 0U; u16I < u16Len; u16I++) {
        uint8_t u8Ch = pu8Data[u16I];
        u32Crc ^= (uint32_t)u8Ch;
        for (int iB = 0; iB < 8; iB++) {
            uint32_t u32Mask = (uint32_t)-(int32_t)(u32Crc & 1UL);
            u32Crc = (u32Crc >> 1) ^ (0xEDB88320UL & u32Mask);
        }
        vTxByte(u8Ch);
    }
    u32Crc = ~u32Crc;
    uint8_t au8Cb[4];
    vPutU32Le(au8Cb, u32Crc);
    for (int iI = 0; iI < 4; iI++) {
        vTxByte(au8Cb[iI]);
    }
    vEl15UsbdCdcFlush();
}

static bool bAddrAllowed(uint32_t u32Addr, uint32_t u32Len)
{
    uint32_t u32FlashBytes = (uint32_t)AT32_FLASH_SIZE_KB * 1024UL;
    if (u32FlashBytes == 0U || u32FlashBytes > 1024UL * 1024UL) {
        u32FlashBytes = 1024UL * 1024UL; // AT32F403AVGT7 verified 1 MB dual-bank Flash
    }
    // D-03: Overflow-safe subtraction bounds checks (prevent 32-bit wrap at 0xFFFFxxxx)
    if (u32Len <= u32FlashBytes && u32Addr >= AT32_FLASH_BASE && (u32Addr - AT32_FLASH_BASE) <= (u32FlashBytes - u32Len)) {
        return true;
    }
    if (u32Len <= 12UL && u32Addr >= AT32_UID_BASE && (u32Addr - AT32_UID_BASE) <= (12UL - u32Len)) {
        return true;
    }
    if (u32Len <= AT32_OPT_SIZE && u32Addr >= AT32_OPT_BASE && (u32Addr - AT32_OPT_BASE) <= (AT32_OPT_SIZE - u32Len)) {
        return true;
    }
    return false;
}

int main(void)
{
    uint8_t au8Req[12];
    uint8_t au8Info[80];

    vEl15BspClockInit240MHz();
    vEl15UsbdCdcInit();

    for (;;) {
        // Wait for request magic 0x5A
        if (u8RxByte() != DMP_MAGIC_REQ) {
            continue;
        }
        au8Req[0] = DMP_MAGIC_REQ;
        for (int iI = 1; iI < 12; iI++) {
            au8Req[iI] = u8RxByte();
        }
        uint8_t  u8Cmd   = au8Req[1];
        uint32_t u32Addr = u32GetU32Le(&au8Req[2]);
        uint16_t u16Len  = u16GetU16Le(&au8Req[6]);
        uint32_t u32Crc  = u32GetU32Le(&au8Req[8]);

        if (u32DmpCrc32(au8Req, 8U) != u32Crc) {
            vSendRsp(u8Cmd, DMP_STATUS_BAD_CRC, u32Addr, NULL, 0U);
            continue;
        }

        if (u8Cmd == DMP_CMD_INFO) {
            vPutU16Le(&au8Info[0], AT32_FLASH_SIZE_KB);
            vPutU16Le(&au8Info[2], 224U);
            const volatile uint8_t *pu8Uid = (const volatile uint8_t *)(uintptr_t)AT32_UID_ADDR;
            for (int iI = 0; iI < 12; iI++) au8Info[4 + iI] = pu8Uid[iI];
            const volatile uint8_t *pu8Opt = (const volatile uint8_t *)(uintptr_t)AT32_OPT_ADDR;
            for (int iI = 0; iI < 64; iI++) au8Info[16 + iI] = pu8Opt[iI];
            vSendRsp(u8Cmd, DMP_STATUS_OK, 0U, au8Info, (uint16_t)sizeof(au8Info));
        } else if (u8Cmd == DMP_CMD_READ) {
            if (u16Len == 0U || u16Len > DMP_MAX_READ_LEN) {
                vSendRsp(u8Cmd, DMP_STATUS_BAD_LEN, u32Addr, NULL, 0U);
            } else if (!bAddrAllowed(u32Addr, u16Len)) {
                vSendRsp(u8Cmd, DMP_STATUS_BAD_ADDR, u32Addr, NULL, 0U);
            } else {
                vSendRsp(u8Cmd, DMP_STATUS_OK, u32Addr, (const uint8_t *)(uintptr_t)u32Addr, u16Len);
            }
        } else if (u8Cmd == DMP_CMD_REBOOT_DFU) {
            vSendRsp(u8Cmd, DMP_STATUS_OK, 0U, NULL, 0U);
            SCB_AIRCR = 0x05FA0004UL; // System reset (hold Gear to enter DFU)
            while (1) {}
        } else {
            vSendRsp(u8Cmd, DMP_STATUS_BAD_CMD, u32Addr, NULL, 0U);
        }
    }
}
