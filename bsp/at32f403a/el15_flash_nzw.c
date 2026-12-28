// SPDX-License-Identifier: AGPL-3.0-or-later
// el15_flash_nzw.c — SRAM-resident AT32F403AVGT7 Bank 1 + Bank 2 Flash driver
#include "el15_flash_nzw.h"
#include "at32_regs.h"
#include "el15_ota.h"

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
    }
    *pu32Ctrl = FLASH_CTRL_OPLK; // A-12: Always re-lock Flash on every exit path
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
    }
    *pu32Ctrl = FLASH_CTRL_OPLK; // A-12: Always re-lock Flash on every exit path
    vIrqRestore(u32Primask);
    return iRv;
}

int xEl15FlashNzwRead(uint32_t u32Block, uint32_t u32Off, void *pvBuf, uint32_t u32Len)
{
    if (!pvBuf || u32Block >= el15FLASH_LFS_SECTORS ||
        u32Off > el15FLASH_SECTOR_SZ || u32Len > (el15FLASH_SECTOR_SZ - u32Off)) {
        return -1;
    }
    uint32_t u32Addr = el15FLASH_LFS_BASE + u32Block * el15FLASH_SECTOR_SZ + u32Off;
    memcpy(pvBuf, (const void *)(uintptr_t)u32Addr, u32Len);
    return 0;
}

int xEl15FlashNzwProg(uint32_t u32Block, uint32_t u32Off, const void *pvBuf, uint32_t u32Len)
{
    if (!pvBuf || u32Block >= el15FLASH_LFS_SECTORS ||
        u32Off > el15FLASH_SECTOR_SZ || u32Len > (el15FLASH_SECTOR_SZ - u32Off)) {
        return -1;
    }
    if ((u32Off & 1U) != 0U || (u32Len & 1U) != 0U) {
        return -2; // AT32 Flash programs on 16-bit half-word boundaries
    }
    uint32_t u32Addr = el15FLASH_LFS_BASE + u32Block * el15FLASH_SECTOR_SZ + u32Off;
    if (u32Addr < el15FLASH_LFS_BASE || u32Len > (el15FLASH_LFS_END - u32Addr)) {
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
    if (u32Addr < el15FLASH_LFS_BASE || el15FLASH_SECTOR_SZ > (el15FLASH_LFS_END - u32Addr)) {
        return -3;
    }
    return xEraseSectorRam(u32Addr);
}

RAMFUNC int xEl15FlashOtaCommitFromRam(const uint8_t *pu8Image, uint32_t u32Size)
{
    // P1: Strictly enforce ZW app slot boundaries (NEVER touch 0x08000000 stub or >=0x08020000!)
    if (!pu8Image || (((uintptr_t)pu8Image & 3UL) != 0UL) ||
        u32Size < el15OTA_MIN_BYTES || u32Size > el15FLASH_APP_MAX_SZ) {
        return -1;
    }
    // Direct aligned reads in SRAM — zero calls to Flash .text (no memcpy)
    const uint32_t *pu32Words = (const uint32_t *)(const void *)pu8Image;
    uint32_t u32Msp   = pu32Words[0];
    uint32_t u32Reset = pu32Words[1];
    if (u32Msp < 0x20000400UL || u32Msp > 0x20038000UL ||
        (u32Reset & 1UL) == 0UL ||
        u32Reset < (el15FLASH_APP_BASE | 1UL) || u32Reset >= (el15FLASH_APP_BASE + el15FLASH_APP_MAX_SZ)) {
        return -2;
    }
    // D-01: Verify embedded 16-byte EL15 app image marker immediately after 97-entry vector table
    const el15_img_hdr_t *psHdr = (const el15_img_hdr_t *)(const void *)(pu8Image + el15OTA_HDR_OFFSET);
    if (psHdr->u32Magic != el15OTA_IMG_MAGIC ||
        psHdr->u16BoardId != el15OTA_BOARD_ID ||
        psHdr->u16ImgType != el15OTA_IMG_TYPE_APP) {
        return -6;
    }

    // P1 (A-01): Atomic hard-OFF (PA1=0, PA2=0, DAC1=0, DAC2=4095 inverting vernier max-OFF, PB3=0)
    GPIO_CLR(GPIOA_BASE) = (1UL << 1) | (1UL << 2);
    DAC_D12RD = 0x0FFF0000UL;
    REG32(TMR2_BASE + 0x38UL) = 0UL;
    uint32_t u32Primask = u32IrqSave();
    SYST_CSR = 0UL;
    USBD_CFG |= (1UL << 1); // PUO=1 clean USB detach before reboot

    uint32_t u32Sectors = (u32Size + el15FLASH_SECTOR_SZ - 1UL) / el15FLASH_SECTOR_SZ;
    bool bErasedAny = false;
    for (uint32_t s = 0U; s < u32Sectors; s++) {
        WDT_CMD = WDT_CMD_RELOAD;
        uint32_t u32SecAddr = el15FLASH_APP_BASE + s * el15FLASH_SECTOR_SZ;
        if (u32SecAddr < el15FLASH_APP_BASE ||
            el15FLASH_SECTOR_SZ > ((el15FLASH_APP_BASE + el15FLASH_APP_MAX_SZ) - u32SecAddr)) {
            if (!bErasedAny) {
                // R2-02: Restore USB/SysTick/IRQs cleanly when returning to intact Flash
                USBD_CFG &= ~(1UL << 1);
                SYST_CSR = 7UL;
                vIrqRestore(u32Primask);
                return -5;
            }
            break;
        }
        int iEr = -1;
        for (uint32_t r = 0U; r < 3U && iEr != 0; r++) {
            WDT_CMD = WDT_CMD_RELOAD;
            iEr = xEraseSectorRam(u32SecAddr);
        }
        if (iEr != 0) {
            if (!bErasedAny) {
                // R2-02: Restore USB/SysTick/IRQs cleanly when Sector 0 erase fails
                USBD_CFG &= ~(1UL << 1);
                SYST_CSR = 7UL;
                vIrqRestore(u32Primask);
                return -3;
            }
            // A-12: Sector 0 already erased — never return to erased Flash; reboot from SRAM
            __asm__ volatile("dsb" ::: "memory");
            SCB_AIRCR = 0x05FA0004UL;
            for (;;) {}
        }
        bErasedAny = true;
        WDT_CMD = WDT_CMD_RELOAD;

        uint32_t u32Off = s * el15FLASH_SECTOR_SZ;
        uint32_t u32Len = (u32Size - u32Off > el15FLASH_SECTOR_SZ) ? el15FLASH_SECTOR_SZ : (u32Size - u32Off);
        uint32_t u32Hw  = (u32Len + 1UL) / 2UL;
        int iPr = xProgHalfwordsRam(u32SecAddr, (const uint16_t *)(const void *)(pu8Image + u32Off), u32Hw);
        if (iPr != 0) {
            // Retry erase + program up to 2 more times before safe SRAM reset
            for (uint32_t r = 0U; r < 2U && iPr != 0; r++) {
                WDT_CMD = WDT_CMD_RELOAD;
                if (xEraseSectorRam(u32SecAddr) == 0) {
                    WDT_CMD = WDT_CMD_RELOAD;
                    iPr = xProgHalfwordsRam(u32SecAddr, (const uint16_t *)(const void *)(pu8Image + u32Off), u32Hw);
                }
            }
            if (iPr != 0) {
                __asm__ volatile("dsb" ::: "memory");
                SCB_AIRCR = 0x05FA0004UL;
                for (;;) {}
            }
        }
    }
    WDT_CMD = WDT_CMD_RELOAD;
    __asm__ volatile("dsb" ::: "memory");
    SCB_AIRCR = 0x05FA0004UL; // Reboot into newly flashed open firmware
    for (;;) {}
}
