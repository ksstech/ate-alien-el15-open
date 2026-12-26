// SPDX-License-Identifier: AGPL-3.0-or-later
// el15_flash_nzw.h — SRAM-resident AT32F403AVGT7 NZW Flash HAL & OTA RAM committer
// Enforces AT32F403A AN0023 (no hardware RWW): all erase/prog execute from .ramfunc.
// Hard-protects (verified from live Stage 0 1,024 KiB Flash backup 2026-12-26):
//   - 0x08000000..0x08000FFF (  4 KiB): Stage-1 boot stub
//   - 0x08020000..0x08061FFF (264 KiB): Stock seg2 (preserved untouched)
//   - 0x080AF000..0x080FFFFF (324 KiB): OEM NV (0x080AF000), REAL 36 KiB DFU bootloader
//                                       (0x080C8000..0x080D0FFF), OEM cal (0x080E1000..0x080FBFFF),
//                                       and unit identity sector 511 (0x080FF800)
#ifndef EL15_FLASH_NZW_H
#define EL15_FLASH_NZW_H

#include <stddef.h>
#include <stdint.h>

#define el15FLASH_SECTOR_SZ     2048UL
#define el15FLASH_APP_BASE      0x08001000UL
#define el15FLASH_APP_MAX_SZ    (124UL * 1024UL) // 0x08001000..0x0801FFFF (ZW)

// Verified 100% 0xFF-empty NZW window strictly below OEM NV (0x080AF000) and DFU (0x080C8000)
#define el15FLASH_LFS_BASE      0x08062000UL
#define el15FLASH_LFS_END       0x080AE000UL     // Exclusive (304 KiB = 152 x 2 KiB sectors)
#define el15FLASH_LFS_SECTORS   ((el15FLASH_LFS_END - el15FLASH_LFS_BASE) / el15FLASH_SECTOR_SZ) // 152

// LittleFS NZW block operations (strictly bounded inside [el15FLASH_LFS_BASE .. el15FLASH_LFS_END))
int xEl15FlashNzwRead(uint32_t u32Block, uint32_t u32Off, void *pvBuf, uint32_t u32Len);
int xEl15FlashNzwProg(uint32_t u32Block, uint32_t u32Off, const void *pvBuf, uint32_t u32Len);
int xEl15FlashNzwErase(uint32_t u32Block);

// SRAM-resident OTA commit: copies verified image from SRAM/NZW into 0x08001000..0x0801FFFF and reboots.
// Returns negative on boundary/vector failure without erasing Flash.
int xEl15FlashOtaCommitFromRam(const uint8_t *pu8Image, uint32_t u32Size);

#endif // EL15_FLASH_NZW_H
