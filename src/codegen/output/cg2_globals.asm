default rel
extern printf
extern scanf
global main

section .data

section .bss
g_g_count: resb 4
g_g_ratio: resb 4
g_g_flag: resb 4
g_g_grade: resb 4
g_g_scores: resb 20

section .rdata

section .text
main:
    push rbp
    mov rbp, rsp
    sub rsp, 16
ret_main:
    mov rsp, rbp
    pop rbp
    xor eax, eax
    ret
