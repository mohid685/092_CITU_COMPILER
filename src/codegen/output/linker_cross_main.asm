default rel
extern printf
extern scanf
extern addValues
global main

section .data

section .bss

section .rdata
fmt_1: db "%d", 10, "", 0

section .text
main:
    push rbp
    mov rbp, rsp
    sub rsp, 16
    mov [rbp-16], rbx
    mov eax, 19
    push rax
    mov eax, 23
    push rax
    pop rdx
    pop rcx
    sub rsp, 32
    call addValues
    add rsp, 32
    mov [rbp-8], eax
    mov eax, [rbp-8]
    sub rsp, 32
    mov edx, eax
    lea rcx, fmt_1
    call printf
    add rsp, 32
    mov eax, [rbp-8]
    push rax
    mov eax, 2
    pop rcx
    add eax, ecx
    sub rsp, 32
    mov edx, eax
    lea rcx, fmt_1
    call printf
    add rsp, 32
    mov rbx, [rbp-16]
    mov rsp, rbp
    pop rbp
    xor eax, eax
    ret
