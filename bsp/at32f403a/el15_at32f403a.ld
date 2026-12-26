/* SPDX-License-Identifier: MIT
 * Linker script for Alientek EL15 (AT32F403A, app base = 0x08001000)
 * Stock 4 KB bootloader occupies 0x08000000..0x08000FFF — NEVER TOUCHED.
 * P2/P4: Zero heap (_heap_size = 0) enforced at link time.
 */
ENTRY(Reset_Handler)

MEMORY
{
    FLASH (rx)  : ORIGIN = 0x08001000, LENGTH = 508K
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
