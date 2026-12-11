default rel
extern printf
extern scanf
global main

section .data

section .bss

section .rdata
flt_1: dd 1.5
flt_2: dd 2.0
fmt_1: db "%f", 10, "", 0

section .text
main:
    push rbp
    mov rbp, rsp
    sub rsp, 32
    mov [rbp-32], rbx
    movss xmm0, [flt_1]
    movss [rbp-8], xmm0
    movss xmm0, [flt_2]
    movss [rbp-16], xmm0
    movss xmm0, [rbp-8]
    sub rsp, 8
    movss [rsp], xmm0
    movss xmm0, [rbp-16]
    movss xmm1, [rsp]
    add rsp, 8
    addss xmm1, xmm0
    movss xmm0, xmm1
    movss [rbp-24], xmm0
    movss xmm0, [rbp-24]
    sub rsp, 32
    cvtss2sd xmm1, xmm0
    movq rdx, xmm1
    lea rcx, fmt_1
    call printf
    add rsp, 32
    mov rbx, [rbp-32]
    mov rsp, rbp
    pop rbp
    xor eax, eax
    ret
