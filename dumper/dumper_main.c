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

static uint32_t dmp_crc32(const uint8_t *data, size_t len)
{
    uint32_t crc = 0xFFFFFFFFUL;
    for (size_t i = 0; i < len; i++) {
        crc ^= (uint32_t)data[i];
        for (int b = 0; b < 8; b++) {
            uint32_t mask = (uint32_t)-(int32_t)(crc & 1UL);
            crc = (crc >> 1) ^ (0xEDB88320UL & mask);
        }
    }
    return ~crc;
}

// Single-cable USB-C CDC transport (AT32F403A USBD 0x40005C00 + HICK48/ACC)
static void tx_byte(uint8_t b)
{
    vEl15UsbdCdcPutByteBlocking(b);
}

static uint8_t rx_byte(void)
{
    return u8El15UsbdCdcGetByteBlocking();
}

static void put_u16_le(uint8_t *p, uint16_t v)
{
    p[0] = (uint8_t)(v & 0xFFU);
    p[1] = (uint8_t)((v >> 8) & 0xFFU);
}

static void put_u32_le(uint8_t *p, uint32_t v)
{
    p[0] = (uint8_t)(v & 0xFFU);
    p[1] = (uint8_t)((v >> 8) & 0xFFU);
    p[2] = (uint8_t)((v >> 16) & 0xFFU);
    p[3] = (uint8_t)((v >> 24) & 0xFFU);
}

static uint16_t get_u16_le(const uint8_t *p)
{
    return (uint16_t)p[0] | (uint16_t)((uint16_t)p[1] << 8);
}

static uint32_t get_u32_le(const uint8_t *p)
{
    return (uint32_t)p[0]
         | ((uint32_t)p[1] << 8)
         | ((uint32_t)p[2] << 16)
         | ((uint32_t)p[3] << 24);
}

static void send_rsp(uint8_t cmd, uint8_t status, uint32_t addr, const uint8_t *data, uint16_t len)
{
    uint8_t hdr[9];
    hdr[0] = DMP_MAGIC_RSP;
    hdr[1] = cmd;
    hdr[2] = status;
    put_u32_le(&hdr[3], addr);
    put_u16_le(&hdr[7], len);

    // Compute streaming CRC32 over header + payload
    uint32_t crc = 0xFFFFFFFFUL;
    for (size_t i = 0; i < sizeof(hdr); i++) {
        crc ^= (uint32_t)hdr[i];
        for (int b = 0; b < 8; b++) {
            uint32_t mask = (uint32_t)-(int32_t)(crc & 1UL);
            crc = (crc >> 1) ^ (0xEDB88320UL & mask);
        }
        tx_byte(hdr[i]);
    }
    for (uint16_t i = 0; i < len; i++) {
        uint8_t ch = data[i];
        crc ^= (uint32_t)ch;
        for (int b = 0; b < 8; b++) {
            uint32_t mask = (uint32_t)-(int32_t)(crc & 1UL);
            crc = (crc >> 1) ^ (0xEDB88320UL & mask);
        }
        tx_byte(ch);
    }
    crc = ~crc;
    uint8_t cb[4];
    put_u32_le(cb, crc);
    for (int i = 0; i < 4; i++) {
        tx_byte(cb[i]);
    }
    vEl15UsbdCdcFlush();
}

static int addr_allowed(uint32_t addr, uint32_t len)
{
    uint32_t flash_bytes = (uint32_t)AT32_FLASH_SIZE_KB * 1024UL;
    if (flash_bytes == 0 || flash_bytes > 1024UL * 1024UL) {
        flash_bytes = 1024UL * 1024UL; // AT32F403AVGT7 verified 1 MB dual-bank Flash
    }
    // D-03: Overflow-safe subtraction bounds checks (prevent 32-bit wrap at 0xFFFFxxxx)
    if (len <= flash_bytes && addr >= AT32_FLASH_BASE && (addr - AT32_FLASH_BASE) <= (flash_bytes - len)) {
        return 1;
    }
    if (len <= 12UL && addr >= AT32_UID_BASE && (addr - AT32_UID_BASE) <= (12UL - len)) {
        return 1;
    }
    if (len <= AT32_OPT_SIZE && addr >= AT32_OPT_BASE && (addr - AT32_OPT_BASE) <= (AT32_OPT_SIZE - len)) {
        return 1;
    }
    return 0;
}

int main(void)
{
    uint8_t req[12];
    uint8_t info[80];

    vEl15BspClockInit240MHz();
    vEl15UsbdCdcInit();

    for (;;) {
        // Wait for request magic 0x5A
        if (rx_byte() != DMP_MAGIC_REQ) {
            continue;
        }
        req[0] = DMP_MAGIC_REQ;
        for (int i = 1; i < 12; i++) {
            req[i] = rx_byte();
        }
        uint8_t cmd   = req[1];
        uint32_t addr = get_u32_le(&req[2]);
        uint16_t len  = get_u16_le(&req[6]);
        uint32_t crc  = get_u32_le(&req[8]);

        if (dmp_crc32(req, 8) != crc) {
            send_rsp(cmd, DMP_STATUS_BAD_CRC, addr, NULL, 0);
            continue;
        }

        if (cmd == DMP_CMD_INFO) {
            put_u16_le(&info[0], AT32_FLASH_SIZE_KB);
            put_u16_le(&info[2], 224U);
            const volatile uint8_t *uid = (const volatile uint8_t *)(uintptr_t)AT32_UID_ADDR;
            for (int i = 0; i < 12; i++) info[4 + i] = uid[i];
            const volatile uint8_t *opt = (const volatile uint8_t *)(uintptr_t)AT32_OPT_ADDR;
            for (int i = 0; i < 64; i++) info[16 + i] = opt[i];
            send_rsp(cmd, DMP_STATUS_OK, 0, info, sizeof(info));
        } else if (cmd == DMP_CMD_READ) {
            if (len == 0 || len > DMP_MAX_READ_LEN) {
                send_rsp(cmd, DMP_STATUS_BAD_LEN, addr, NULL, 0);
            } else if (!addr_allowed(addr, len)) {
                send_rsp(cmd, DMP_STATUS_BAD_ADDR, addr, NULL, 0);
            } else {
                send_rsp(cmd, DMP_STATUS_OK, addr, (const uint8_t *)(uintptr_t)addr, len);
            }
        } else if (cmd == DMP_CMD_REBOOT_DFU) {
            send_rsp(cmd, DMP_STATUS_OK, 0, NULL, 0);
            SCB_AIRCR = 0x05FA0004UL; // System reset (hold Gear to enter DFU)
            while (1) {}
        } else {
            send_rsp(cmd, DMP_STATUS_BAD_CMD, addr, NULL, 0);
        }
    }
}
