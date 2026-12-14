/* Hydrogen kernel linker script (x86-64, Limine protocol).
 *
 * The kernel is a static, non-relocatable ELF64 executable linked in the top
 * 2 GiB of the address space, which is what -mcmodel=kernel expects and what
 * the Limine protocol requires (segments at or above 0xffffffff80000000).
 * Debug sections are kept on purpose: development builds need symbols.
 */

OUTPUT_FORMAT(elf64-x86-64)
ENTRY(kmain)

/* p_flags: X = 1, W = 2, R = 4 */
PHDRS
{
    limine_requests PT_LOAD FLAGS(6);  /* RW: the bootloader writes responses here */
    text            PT_LOAD FLAGS(5);  /* RX */
    rodata          PT_LOAD FLAGS(4);  /* R  */
    data            PT_LOAD FLAGS(6);  /* RW */
}

SECTIONS
{
    . = 0xffffffff80000000;
    __kernel_start = .;

    .limine_requests : {
        KEEP(*(.limine_requests_start))
        KEEP(*(.limine_requests))
        KEEP(*(.limine_requests_end))
    } :limine_requests

    . = ALIGN(CONSTANT(MAXPAGESIZE));

    /* Section boundaries are page aligned: the kernel maps each range with
     * its own permissions (see mm/vmm.c). */
    __text_start = .;
    .text : {
        *(.text .text.*)
    } :text
    . = ALIGN(CONSTANT(MAXPAGESIZE));
    __text_end = .;

    __rodata_start = .;
    .rodata : {
        *(.rodata .rodata.*)
    } :rodata
    . = ALIGN(CONSTANT(MAXPAGESIZE));
    __rodata_end = .;

    __data_start = .;
    .data : {
        *(.data .data.*)
    } :data

    .bss : {
        *(.bss .bss.*)
        *(COMMON)
    } :data
    . = ALIGN(CONSTANT(MAXPAGESIZE));
    __data_end = .;

    __kernel_end = .;

    /DISCARD/ : {
        *(.eh_frame*)
        *(.note .note.*)
        *(.comment)
    }
}
