// SPDX-License-Identifier: AGPL-3.0-or-later
// el15_flash_nzw.c — SRAM-resident AT32F403AVGT7 Bank 1 + Bank 2 Flash driver
#include "el15_flash_nzw.h"
#include "at32_regs.h"

#include <stdbool.h>
#include <string.h>

#define FLASH_KEY1          0x45670123UL
#define FLASH_KEY2          0xCDEF89ABUL
#define FLASH_BANK2_START   0x08080000UL

#define FLASH_STS_OBF       (1UL << 0)
#define FLASH_STS_ERR       ((1UL << 2) | (1UL << 4))
#define FLASH_STS_ODF       (1UL << 5)

#define FLASH_CTRL_FPRGM    (1UL << 0)
#define FLASH_CTRL_SECERS   (1UL << 1)
#define FLASH_CTRL_ERSTR    (1UL << 6)
#define FLASH_CTRL_OPLK     (1UL << 7)

#define RAMFUNC __attribute__((section(".ramfunc"), noinline))

static inline uint32_t u32IrqSave(void)
{
    uint32_t u32P;
    __asm__ volatile ("mrs %0, primask\ncpsid i" : "=r"(u32P) :: "memory");
    return u32P;
}

static inline void vIrqRestore(uint32_t u32P)
{
    __asm__ volatile ("msr primask, %0" :: "r"(u32P) : "memory");
}

static RAMFUNC int xWaitFlash(volatile uint32_t *pu32Sts)
{
    uint32_t u32Guard = 2000000UL;
    while ((*pu32Sts & FLASH_STS_OBF) && u32Guard--) {}
    if (*pu32Sts & FLASH_STS_ERR) {
        *pu32Sts = FLASH_STS_ERR | FLASH_STS_ODF;
        return -1;
    }
    *pu32Sts = FLASH_STS_ODF;
    return (u32Guard == 0UL) ? -2 : 0;
}

static RAMFUNC int xEraseSectorRam(uint32_t u32Addr)
{
    bool bBank2 = (u32Addr >= FLASH_BANK2_START);
    volatile uint32_t *pu32Unlock = bBank2 ? &FLASH_UNLOCK2 : &FLASH_UNLOCK;
    volatile uint32_t *pu32Sts    = bBank2 ? &FLASH_STS2    : &FLASH_STS;
    volatile uint32_t *pu32Ctrl   = bBank2 ? &FLASH_CTRL2   : &FLASH_CTRL;
    volatile uint32_t *pu32Addr   = bBank2 ? &FLASH_ADDR2   : &FLASH_ADDR;

    uint32_t u32Primask = u32IrqSave();
    *pu32Unlock = FLASH_KEY1;
    *pu32Unlock = FLASH_KEY2;
    int iRv = xWaitFlash(pu32Sts);
    if (iRv == 0) {
        *pu32Ctrl = FLASH_CTRL_SECERS;
        *pu32Addr = u32Addr;
        *pu32Ctrl = FLASH_CTRL_SECERS | FLASH_CTRL_ERSTR;
        iRv = xWaitFlash(pu32Sts);
        *pu32Ctrl = FLASH_CTRL_OPLK;
    }
    vIrqRestore(u32Primask);
    return iRv;
}

static RAMFUNC int xProgHalfwordsRam(uint32_t u32Addr, const uint16_t *pu16Data, uint32_t u32Count)
{
    bool bBank2 = (u32Addr >= FLASH_BANK2_START);
    volatile uint32_t *pu32Unlock = bBank2 ? &FLASH_UNLOCK2 : &FLASH_UNLOCK;
    volatile uint32_t *pu32Sts    = bBank2 ? &FLASH_STS2    : &FLASH_STS;
    volatile uint32_t *pu32Ctrl   = bBank2 ? &FLASH_CTRL2   : &FLASH_CTRL;

    uint32_t u32Primask = u32IrqSave();
    *pu32Unlock = FLASH_KEY1;
    *pu32Unlock = FLASH_KEY2;
    int iRv = xWaitFlash(pu32Sts);
    if (iRv == 0) {
        *pu32Ctrl = FLASH_CTRL_FPRGM;
        volatile uint16_t *pu16Dst = (volatile uint16_t *)(uintptr_t)u32Addr;
        for (uint32_t i = 0U; i < u32Count; i++) {
            pu16Dst[i] = pu16Data[i];
            iRv = xWaitFlash(pu32Sts);
            if (iRv != 0) break;
        }
        *pu32Ctrl = FLASH_CTRL_OPLK;
    }
    vIrqRestore(u32Primask);
    return iRv;
}

int xEl15FlashNzwRead(uint32_t u32Block, uint32_t u32Off, void *pvBuf, uint32_t u32Len)
{
    if (!pvBuf || u32Block >= el15FLASH_LFS_SECTORS || (u32Off + u32Len) > el15FLASH_SECTOR_SZ) {
        return -1;
    }
    uint32_t u32Addr = el15FLASH_LFS_BASE + u32Block * el15FLASH_SECTOR_SZ + u32Off;
    memcpy(pvBuf, (const void *)(uintptr_t)u32Addr, u32Len);
    return 0;
}

int xEl15FlashNzwProg(uint32_t u32Block, uint32_t u32Off, const void *pvBuf, uint32_t u32Len)
{
    if (!pvBuf || u32Block >= el15FLASH_LFS_SECTORS || (u32Off + u32Len) > el15FLASH_SECTOR_SZ) {
        return -1;
    }
    if ((u32Off & 1U) != 0U || (u32Len & 1U) != 0U) {
        return -2; // AT32 Flash programs on 16-bit half-word boundaries
    }
    uint32_t u32Addr = el15FLASH_LFS_BASE + u32Block * el15FLASH_SECTOR_SZ + u32Off;
    if (u32Addr < el15FLASH_LFS_BASE || (u32Addr + u32Len) > el15FLASH_LFS_END) {
        return -3;
    }
    // Copy to stack-aligned halfword chunks (256 B max LittleFS prog size)
    uint16_t au16Chunk[128];
    const uint8_t *pu8Src = (const uint8_t *)pvBuf;
    uint32_t u32Rem = u32Len;
    while (u32Rem > 0U) {
        uint32_t u32N = (u32Rem > sizeof(au16Chunk)) ? sizeof(au16Chunk) : u32Rem;
        memcpy(au16Chunk, pu8Src, u32N);
        int iRv = xProgHalfwordsRam(u32Addr, au16Chunk, u32N / 2U);
        if (iRv != 0) return iRv;
        u32Addr += u32N;
        pu8Src  += u32N;
        u32Rem  -= u32N;
    }
    return 0;
}

int xEl15FlashNzwErase(uint32_t u32Block)
{
    if (u32Block >= el15FLASH_LFS_SECTORS) {
        return -1;
    }
    uint32_t u32Addr = el15FLASH_LFS_BASE + u32Block * el15FLASH_SECTOR_SZ;
    if (u32Addr < el15FLASH_LFS_BASE || (u32Addr + el15FLASH_SECTOR_SZ) > el15FLASH_LFS_END) {
        return -3;
    }
    return xEraseSectorRam(u32Addr);
}

RAMFUNC int xEl15FlashOtaCommitFromRam(const uint8_t *pu8Image, uint32_t u32Size)
{
    // P1: Strictly enforce ZW app slot boundaries (NEVER touch 0x08000000 stub or >=0x08020000!)
    if (!pu8Image || (((uintptr_t)pu8Image & 3UL) != 0UL) ||
        u32Size < 16U || u32Size > el15FLASH_APP_MAX_SZ) {
        return -1;
    }
    // Direct aligned reads in SRAM — zero calls to Flash .text (no memcpy)
    const uint32_t *pu32Hdr = (const uint32_t *)(const void *)pu8Image;
    uint32_t u32Msp   = pu32Hdr[0];
    uint32_t u32Reset = pu32Hdr[1];
    if (u32Msp < 0x20000400UL || u32Msp > 0x20038000UL ||
        (u32Reset & 1UL) == 0UL ||
        u32Reset < (el15FLASH_APP_BASE | 1UL) || u32Reset >= (el15FLASH_APP_BASE + el15FLASH_APP_MAX_SZ)) {
        return -2;
    }

    // P1: Force DAC gates OFF, stop SysTick, detach USB D+ pull-up, disable IRQs
    DAC_D1DTH12R = 0UL;
    DAC_D2DTH12R = 0UL;
    (void)u32IrqSave();
    SYST_CSR = 0UL;
    USBD_CFG |= (1UL << 1); // PUO=1 clean USB detach before reboot

    uint32_t u32Sectors = (u32Size + el15FLASH_SECTOR_SZ - 1UL) / el15FLASH_SECTOR_SZ;
    for (uint32_t s = 0U; s < u32Sectors; s++) {
        WDT_CMD = WDT_CMD_RELOAD;
        uint32_t u32SecAddr = el15FLASH_APP_BASE + s * el15FLASH_SECTOR_SZ;
        if (u32SecAddr < el15FLASH_APP_BASE || (u32SecAddr + el15FLASH_SECTOR_SZ) > (el15FLASH_APP_BASE + el15FLASH_APP_MAX_SZ)) {
            return -5;
        }
        if (xEraseSectorRam(u32SecAddr) != 0) {
            return -3;
        }
        WDT_CMD = WDT_CMD_RELOAD;
        uint32_t u32Off = s * el15FLASH_SECTOR_SZ;
        uint32_t u32Len = (u32Size - u32Off > el15FLASH_SECTOR_SZ) ? el15FLASH_SECTOR_SZ : (u32Size - u32Off);
        uint32_t u32Hw  = (u32Len + 1UL) / 2UL;
        if (xProgHalfwordsRam(u32SecAddr, (const uint16_t *)(const void *)(pu8Image + u32Off), u32Hw) != 0) {
            return -4;
        }
    }
    WDT_CMD = WDT_CMD_RELOAD;
    __asm__ volatile("dsb" ::: "memory");
    SCB_AIRCR = 0x05FA0004UL; // Reboot into newly flashed open firmware
    for (;;) {}
}
