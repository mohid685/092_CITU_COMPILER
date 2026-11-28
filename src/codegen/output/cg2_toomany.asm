default rel
extern printf
extern scanf
global main

section .data

section .bss

section .rdata

section .text
    ; ERROR: function 'five_params' has more than 4 parameters -- not supported yet
main:
    push rbp
    mov rbp, rsp
    sub rsp, 16
ret_main:
    mov rsp, rbp
    pop rbp
    xor eax, eax
    ret
