ENTRY(start_32)
OUTPUT_FORMAT(elf32-i386)

MEMORY {
    ram (rwx) : ORIGIN = 0x100000, LENGTH = 384K
}

SECTIONS {
    . = 0x100000;

    .text BLOCK(4K) : ALIGN(4K) {
        *(.text)
        *(.rodata)
    } > ram

    kernel_text_end = .;

    .data  BLOCK(4K) : ALIGN(4K) {
        *(.data)
    } > ram

    .bss  BLOCK(4K) : ALIGN(4K) {
        *(COMMON)
        *(.bss)
    } > ram

    kernel_end = .;
}