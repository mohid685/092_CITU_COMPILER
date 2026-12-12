default rel
extern printf
extern scanf
global addValues

section .data

section .bss

section .rdata

section .text
addValues:
    push rbp
    mov rbp, rsp
    sub rsp, 32
    mov [rbp-24], rbx
    mov [rbp-8], rcx
    mov [rbp-16], rdx
    mov eax, [rbp-8]
    push rax
    mov eax, [rbp-16]
    pop rcx
    add eax, ecx
    mov rbx, [rbp-24]
    mov rsp, rbp
    pop rbp
    ret
