[BITS 32]
section .text
[EXTERN kernel_main]
global _start

_start:
    cld
    call kernel_main
.hang:
    cli
    hlt
    jmp .hang
