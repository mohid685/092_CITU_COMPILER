default rel
extern printf
global main

section .rdata
sample_float: dd 1.5
format_float: db "%f", 10, 0

section .text
main:
    push rbp
    mov rbp, rsp
    sub rsp, 32
    mov eax, 6
    mov ecx, 2
    and eax, ecx
    or eax, ecx
    cvtsi2ss xmm0, eax
    movss xmm1, [sample_float]
    addss xmm1, xmm0
    subss xmm1, xmm0
    movss xmm3, [sample_float]
    mulss xmm1, xmm3
    divss xmm1, xmm3
    pxor xmm2, xmm2
    comiss xmm1, xmm3
    sete al
    movzx eax, al
    cvtss2sd xmm1, xmm1
    movq rdx, xmm1
    lea rcx, format_float
    call printf
    mov eax, 42
    add rsp, 32
    mov rsp, rbp
    pop rbp
    ret
