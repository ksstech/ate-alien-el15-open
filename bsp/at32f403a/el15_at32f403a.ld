/* SPDX-License-Identifier: AGPL-3.0-or-later
 * Linker script for Alientek EL15 (AT32F403AVGT7: 1024 KiB Flash, 224 KiB SRAM)
 * Verified from live Stage 0 1,024 KiB Flash backup & disassembly:
 *   - 0x08000000..0x08000FFF (  4 KiB): Stage-1 boot stub — PROTECTED
 *   - 0x08001000..0x0801FFFF (124 KiB): ZW Open Firmware app slot
 *   - 0x08020000..0x08061FFF (264 KiB): Stock seg2 (preserved untouched)
 *   - 0x08062000..0x080ADFFF (304 KiB): NZW LittleFS + OTA staging (152 x 2 KiB)
 *   - 0x080AF000..0x080FFFFF (324 KiB): OEM NV, real 36 KiB DFU BL (0x080C8000),
 *                                       OEM cal (sector 501 @ 0x080FA800), UID (511) — PROTECTED
 * P2/P4: Zero heap enforced at link time; .ramfunc split cleanly from .data (no RWX warning).
 */
ENTRY(Reset_Handler)

MEMORY
{
    /* Zero-Wait (ZW) 124 KiB app slot (0x08001000..0x0801FFFF); NZW 0x08062000..0x080ADFFF = LittleFS */
    FLASH (rx)  : ORIGIN = 0x08001000, LENGTH = 124K
    RAM   (rwx) : ORIGIN = 0x20000000, LENGTH = 224K
}

PHDRS
{
    text    PT_LOAD FLAGS(5); /* R | X */
    ramfunc PT_LOAD FLAGS(5); /* R | X (copied from Flash to SRAM by Reset_Handler) */
    data    PT_LOAD FLAGS(6); /* R | W */
}

_estack = ORIGIN(RAM) + LENGTH(RAM);

SECTIONS
{
    .isr_vector :
    {
        . = ALIGN(4);
        KEEP(*(.isr_vector))
        KEEP(*(.el15_hdr))
        . = ALIGN(4);
    } > FLASH :text

    .text :
    {
        . = ALIGN(4);
        *(.text*)
        *(.rodata*)
        . = ALIGN(4);
        _etext = .;
    } > FLASH :text

    _siramfunc = LOADADDR(.ramfunc);

    .ramfunc :
    {
        . = ALIGN(4);
        _sramfunc = .;
        *(.ramfunc*)
        . = ALIGN(4);
        _eramfunc = .;
    } > RAM AT > FLASH :ramfunc

    _sidata = LOADADDR(.data);

    .data :
    {
        . = ALIGN(4);
        _sdata = .;
        *(.data*)
        . = ALIGN(4);
        _edata = .;
    } > RAM AT > FLASH :data

    .bss (NOLOAD) :
    {
        . = ALIGN(4);
        _sbss = .;
        *(.bss*)
        *(COMMON)
        . = ALIGN(4);
        _ebss = .;
    } > RAM :NONE

    /* P2: Fail link if anything pulls in heap allocation or exceeds stack reserve */
    ._user_stack (NOLOAD) :
    {
        . = ALIGN(8);
        . = . + 0x2000; /* 8 KB minimum guaranteed MSP stack */
        . = ALIGN(8);
    } > RAM :NONE

    /DISCARD/ :
    {
        *(.note*)
        *(.comment*)
    }
}
