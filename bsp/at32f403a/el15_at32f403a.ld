/* SPDX-License-Identifier: AGPL-3.0-or-later
 * Linker script for Alientek EL15 (AT32F403AVGT7: 1024 KB Flash, 224 KB SRAM)
 * Verified from v2_seg1.bin disassembly (docs/DECOMPILED_FIRMWARE.md):
 *   - 0x08000000..0x08000FFF (  4 KB): Stock DFU bootloader — NEVER TOUCHED
 *   - 0x08001000..0x080F9FFF (996 KB): Application Flash (Bank 1 + Bank 2)
 *   - 0x080FA000..0x080FFFFF ( 24 KB): Stock NV / factory calibration (sector 501 @ 0x080FA800) — PROTECTED
 * P2/P4: Zero heap enforced at link time.
 */
ENTRY(Reset_Handler)

MEMORY
{
    /* Zero-Wait (ZW) 124 KiB app slot (0x08001000..0x0801FFFF); NZW 0x08040000..0x080F9FFF = LittleFS */
    FLASH (rx)  : ORIGIN = 0x08001000, LENGTH = 124K
    RAM   (rwx) : ORIGIN = 0x20000000, LENGTH = 224K
}

_estack = ORIGIN(RAM) + LENGTH(RAM);

SECTIONS
{
    .isr_vector :
    {
        . = ALIGN(4);
        KEEP(*(.isr_vector))
        . = ALIGN(4);
    } > FLASH

    .text :
    {
        . = ALIGN(4);
        *(.text*)
        *(.rodata*)
        . = ALIGN(4);
        _etext = .;
    } > FLASH

    _sidata = LOADADDR(.data);

    .data :
    {
        . = ALIGN(4);
        _sdata = .;
        *(.data*)
        *(.ramfunc*)
        . = ALIGN(4);
        _edata = .;
    } > RAM AT > FLASH

    .bss :
    {
        . = ALIGN(4);
        _sbss = .;
        *(.bss*)
        *(COMMON)
        . = ALIGN(4);
        _ebss = .;
    } > RAM

    /* P2: Fail link if anything pulls in heap allocation or exceeds stack reserve */
    ._user_stack (NOLOAD) :
    {
        . = ALIGN(8);
        . = . + 0x2000; /* 8 KB minimum guaranteed MSP stack */
        . = ALIGN(8);
    } > RAM

    /DISCARD/ :
    {
        *(.note*)
        *(.comment*)
    }
}
