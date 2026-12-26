// SPDX-License-Identifier: AGPL-3.0-or-later
// dumper_proto.h — Stage 0 minimal read-only flash backup wire protocol
//
// Frame format (binary, little-endian, USB-CDC or HID 64-byte vendor report):
//   Host -> Dev: [0x5A] [cmd] [addr: u32 LE] [len: u16 LE] [crc32: u32 LE]
//   Dev  -> Host: [0xA5] [cmd] [status] [addr: u32 LE] [len: u16 LE] [data...] [crc32: u32 LE]
//
// Commands (strictly READ-ONLY — NO erase/write commands exist in Stage 0!):
//   0x01  DMP_CMD_INFO      Return { flash_kb: u16, sram_kb: u16, uid[12], opt[64] }
//   0x02  DMP_CMD_READ      Read `len` bytes (max 1024) from `addr` (Flash / SysMem / OptBytes)
//   0x03  DMP_CMD_SHA_CHUNK Optional streaming hash helper
//   0x0F  DMP_CMD_REBOOT_DFU Safely reboot back into stock DFU bootloader
#ifndef EL15_DUMPER_PROTO_H
#define EL15_DUMPER_PROTO_H

#include <stdint.h>

#define DMP_MAGIC_REQ       0x5AU
#define DMP_MAGIC_RSP       0xA5U

#define DMP_CMD_INFO        0x01U
#define DMP_CMD_READ        0x02U
#define DMP_CMD_REBOOT_DFU  0x0FU

#define DMP_STATUS_OK       0x00U
#define DMP_STATUS_BAD_CRC  0x01U
#define DMP_STATUS_BAD_ADDR 0x02U
#define DMP_STATUS_BAD_LEN  0x03U
#define DMP_STATUS_BAD_CMD  0x04U

#define DMP_MAX_READ_LEN    1024U

// AT32F403A fixed memory regions for Stage 0 backup
#define AT32_FLASH_BASE     0x08000000UL
#define AT32_BOOTLOADER_SZ  0x00001000UL // 4 KB stock bootloader
#define AT32_SEG2_BASE      0x08020000UL
#define AT32_FLASH_SIZE_REG 0x1FFFF7E0UL // uint16_t KB
#define AT32_UID_BASE       0x1FFFF7E8UL // 12 bytes
#define AT32_OPT_BASE       0x1FFFF800UL // 64 bytes
#define AT32_OPT_SIZE       0x00000040UL

#endif // EL15_DUMPER_PROTO_H
