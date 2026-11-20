/*
 * payload.lds - link script for the hwemul NAND payload (docs/payload-abi.md).
 *
 * Entry MUST be at 0x3A00 (NOT 0x3940: 0x3940 is usb_buffer[0] and CALLing it
 * wedges the device; 0x3944 and 0x3A00 work fine).  hwemul's 0x3940..0x8000 is
 * its USB transfer buffer, so the whole image is uploaded as ONE single control
 * transfer to 0x3940 (payload sits at blob offset 0x60) and CALLed at 0x3A00
 * immediately; no other USB transfer may happen in between.
 */
ENTRY(nand_payload_entry)

MEMORY
{
    SRAM (rwx) : ORIGIN = 0x3A00, LENGTH = 0x26C0
}

SECTIONS
{
    .text : {
        KEEP(*(.text.entry))          /* nand_payload_entry first, at 0x3940 */
        *(.text)
        *(.text.*)
        *(.rodata)
        *(.rodata.*)
    } > SRAM

    .data : {
        . = ALIGN(32);
        *(.dma)                       /* 32-byte aligned DMA descriptors     */
        . = ALIGN(4);
        *(.data)
        *(.data.*)
    } > SRAM

    .bss (NOLOAD) : {
        . = ALIGN(4);
        __bss_start = .;
        *(.bss)
        *(.bss.*)
        *(COMMON)
        . = ALIGN(4);
        __bss_end = .;
    } > SRAM

    /DISCARD/ : {
        *(.ARM.exidx*)
        *(.ARM.extab*)
        *(.comment)
        *(.note*)
        *(.eh_frame*)
    }

    ASSERT(ADDR(.text) == 0x3A00, "payload entry is not at 0x3A00")
    ASSERT(__bss_end <= 0x6000, "payload image overlaps page data buffer at 0x6000")
}
