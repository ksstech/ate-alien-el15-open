// SPDX-License-Identifier: AGPL-3.0-or-later
// el15_flash_nzw.h — SRAM-resident AT32F403AVGT7 NZW Flash HAL & OTA RAM committer
// Enforces AT32F403A AN0023 (no hardware RWW): all erase/prog execute from .ramfunc.
// Hard-protects:
//   - 0x08000000..0x08000FFF (4 KiB stock USB-HID bootloader)
//   - 0x080FA000..0x080FFFFF (24 KiB OEM Bank 2 calibration around sector 501)
#ifndef EL15_FLASH_NZW_H
#define EL15_FLASH_NZW_H

#include <stddef.h>
#include <stdint.h>

#define el15FLASH_SECTOR_SZ     2048UL
#define el15FLASH_APP_BASE      0x08001000UL
#define el15FLASH_APP_MAX_SZ    (124UL * 1024UL) // 0x08001000..0x0801FFFF (ZW)

#define el15FLASH_LFS_BASE      0x08040000UL
#define el15FLASH_LFS_END       0x080FA000UL     // Exclusive (protects 0x080FA000..0x080FFFFF)
#define el15FLASH_LFS_SECTORS   ((el15FLASH_LFS_END - el15FLASH_LFS_BASE) / el15FLASH_SECTOR_SZ) // 372

// LittleFS NZW block operations (strictly bounded inside [el15FLASH_LFS_BASE .. el15FLASH_LFS_END))
int xEl15FlashNzwRead(uint32_t u32Block, uint32_t u32Off, void *pvBuf, uint32_t u32Len);
int xEl15FlashNzwProg(uint32_t u32Block, uint32_t u32Off, const void *pvBuf, uint32_t u32Len);
int xEl15FlashNzwErase(uint32_t u32Block);

// SRAM-resident OTA commit: copies verified image from SRAM/NZW into 0x08001000..0x0801FFFF and reboots.
// Returns negative on boundary/vector failure without erasing Flash.
int xEl15FlashOtaCommitFromRam(const uint8_t *pu8Image, uint32_t u32Size);

#endif // EL15_FLASH_NZW_H
