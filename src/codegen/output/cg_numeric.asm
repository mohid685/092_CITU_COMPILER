default rel
extern printf
extern scanf
global main

section .data

section .bss

section .rdata
fmt_1: db "%d", 10, "", 0

section .text
area:
    push rbp
    mov rbp, rsp
    sub rsp, 16
    mov [rbp-8], rcx
    mov [rbp-16], rdx
    mov eax, [rbp-8]
    push rax
    mov eax, [rbp-16]
    pop rcx
    imul eax, ecx
    jmp ret_area_1
ret_area_1:
    mov rsp, rbp
    pop rbp
    ret

main:
    push rbp
    mov rbp, rsp
    sub rsp, 32
    lea rbx, [rbp-8]
    mov eax, 5
    mov [rbx], eax
    lea rbx, [rbp-8]
    mov eax, 5
    mov [rbx+4], eax
    lea rbx, [rbp-8]
    mov eax, [rbx]
    push rax
    lea rbx, [rbp-8]
    mov eax, [rbx+4]
    push rax
    pop rdx
    pop rcx
    sub rsp, 32
    call area
    add rsp, 32
    mov [rbp-16], eax
    mov eax, 10
    neg eax
    mov [rbp-24], eax
    mov eax, [rbp-16]
    push rax
    mov eax, [rbp-24]
    pop rcx
    add eax, ecx
    mov [rbp-32], eax
    mov eax, [rbp-32]
    sub rsp, 32
    mov edx, eax
    lea rcx, fmt_1
    call printf
    add rsp, 32
ret_main:
    mov rsp, rbp
    pop rbp
    xor eax, eax
    ret
