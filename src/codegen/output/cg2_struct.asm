default rel
extern printf
extern scanf
global main

section .data

section .bss
g_g_origin: resb 8

section .rdata

section .text
main:
    push rbp
    mov rbp, rsp
    sub rsp, 8
ret_main:
    mov rsp, rbp
    pop rbp
    xor eax, eax
    ret
