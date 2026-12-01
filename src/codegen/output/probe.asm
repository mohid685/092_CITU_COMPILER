default rel
extern printf
extern scanf
global f
global main

section .data

section .bss

section .rdata
fmt_1: db "%d", 10, "", 0

section .text
f:
    push rbp
    mov rbp, rsp
    sub rsp, 32
    mov [rbp-32], rbx
    mov [rbp-8], rcx
    mov [rbp-16], rdx
    mov [rbp-24], r8
    mov eax, [rbp-8]
    push rax
    mov eax, [rbp-16]
    pop rcx
    add eax, ecx
    push rax
    mov eax, [rbp-24]
    pop rcx
    add eax, ecx
    sub rsp, 32
    mov edx, eax
    lea rcx, fmt_1
    call printf
    add rsp, 32
    mov eax, [rbp-8]
    jmp ret_f_1
ret_f_1:
    mov rbx, [rbp-32]
    mov rsp, rbp
    pop rbp
    ret

main:
    push rbp
    mov rbp, rsp
    sub rsp, 48
    mov [rbp-48], rbx
    mov eax, 0
    movsxd r10, eax
    imul r10, r10, 4
    lea rbx, [rbp-16]
    add rbx, r10
    mov eax, 5
    mov [rbx], eax
    mov eax, 1
    movsxd r10, eax
    imul r10, r10, 4
    lea rbx, [rbp-16]
    add rbx, r10
    mov eax, 9
    mov [rbx], eax
    mov eax, 0
    movsxd r10, eax
    imul r10, r10, 4
    lea rbx, [rbp-16]
    add rbx, r10
    push rbx
    mov eax, 1
    movsxd r10, eax
    imul r10, r10, 4
    lea rbx, [rbp-16]
    add rbx, r10
    mov eax, [rbx]
    pop rbx
    mov [rbx], eax
    mov eax, 10
    mov [rbp-32], eax
    lea rbx, [rbp-40]
    push rbx
    mov eax, [rbp-32]
    push rax
    mov eax, 2
    pop rcx
    mov ebx, eax
    mov eax, ecx
    cdq
    idiv ebx
    pop rbx
    mov [rbx], eax
    mov eax, 1
    mov [rbp-24], eax
    inc dword [rbp-24]
    mov eax, [rbp-24]
    mov eax, 0
    movsxd r10, eax
    imul r10, r10, 4
    lea rbx, [rbp-16]
    add rbx, r10
    mov eax, [rbx]
    sub rsp, 32
    mov edx, eax
    lea rcx, fmt_1
    call printf
    add rsp, 32
    lea rbx, [rbp-40]
    mov eax, [rbx]
    sub rsp, 32
    mov edx, eax
    lea rcx, fmt_1
    call printf
    add rsp, 32
    mov eax, [rbp-24]
    sub rsp, 32
    mov edx, eax
    lea rcx, fmt_1
    call printf
    add rsp, 32
    mov eax, 1
    push rax
    mov eax, 2
    push rax
    mov eax, 3
    push rax
    pop r8
    pop rdx
    pop rcx
    sub rsp, 32
    call f
    add rsp, 32
    sub rsp, 32
    mov edx, eax
    lea rcx, fmt_1
    call printf
    add rsp, 32
ret_main:
    mov rbx, [rbp-48]
    mov rsp, rbp
    pop rbp
    xor eax, eax
    ret
