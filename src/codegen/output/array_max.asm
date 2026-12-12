default rel
extern printf
extern scanf
global main

section .data

section .bss

section .rdata
fmt_1: db "%d", 10, "", 0
str_1: db "yai raha max", 0
fmt_2: db "%s", 10, "", 0

section .text
main:
    push rbp
    mov rbp, rsp
    sub rsp, 48
    mov [rbp-48], rbx
    mov eax, 0
    movsxd r10, eax
    imul r10, r10, 4
    lea rbx, [rbp-24]
    add rbx, r10
    push rbx
    mov eax, 12
    neg eax
    pop rbx
    mov [rbx], eax
    mov eax, 1
    movsxd r10, eax
    imul r10, r10, 4
    lea rbx, [rbp-24]
    add rbx, r10
    push rbx
    mov eax, 3
    neg eax
    pop rbx
    mov [rbx], eax
    mov eax, 2
    movsxd r10, eax
    imul r10, r10, 4
    lea rbx, [rbp-24]
    add rbx, r10
    push rbx
    mov eax, 27
    neg eax
    pop rbx
    mov [rbx], eax
    mov eax, 3
    movsxd r10, eax
    imul r10, r10, 4
    lea rbx, [rbp-24]
    add rbx, r10
    push rbx
    mov eax, 8
    neg eax
    pop rbx
    mov [rbx], eax
    mov eax, 4
    movsxd r10, eax
    imul r10, r10, 4
    lea rbx, [rbp-24]
    add rbx, r10
    push rbx
    mov eax, 19
    neg eax
    pop rbx
    mov [rbx], eax
    mov eax, 0
    mov [rbp-32], eax
wstart_1:
    mov eax, [rbp-32]
    push rax
    mov eax, 5
    pop rcx
    cmp ecx, eax
    setl al
    movzx eax, al
    cmp eax, 0
    je wend_2
    mov eax, [rbp-32]
    movsxd r10, eax
    imul r10, r10, 4
    lea rbx, [rbp-24]
    add rbx, r10
    mov eax, [rbx]
    sub rsp, 32
    mov edx, eax
    lea rcx, fmt_1
    call printf
    add rsp, 32
    mov eax, [rbp-32]
    push rax
    mov eax, 1
    pop rcx
    add eax, ecx
    mov [rbp-32], eax
    jmp wstart_1
wend_2:
    mov eax, 0
    movsxd r10, eax
    imul r10, r10, 4
    lea rbx, [rbp-24]
    add rbx, r10
    mov eax, [rbx]
    mov [rbp-40], eax
    mov eax, 1
    mov [rbp-32], eax
wstart_3:
    mov eax, [rbp-32]
    push rax
    mov eax, 5
    pop rcx
    cmp ecx, eax
    setl al
    movzx eax, al
    cmp eax, 0
    je wend_4
    mov eax, [rbp-32]
    movsxd r10, eax
    imul r10, r10, 4
    lea rbx, [rbp-24]
    add rbx, r10
    mov eax, [rbx]
    push rax
    mov eax, [rbp-40]
    pop rcx
    cmp ecx, eax
    setg al
    movzx eax, al
    cmp eax, 0
    je endif_6
    mov eax, [rbp-32]
    movsxd r10, eax
    imul r10, r10, 4
    lea rbx, [rbp-24]
    add rbx, r10
    mov eax, [rbx]
    mov [rbp-40], eax
endif_6:
    mov eax, [rbp-32]
    push rax
    mov eax, 1
    pop rcx
    add eax, ecx
    mov [rbp-32], eax
    jmp wstart_3
wend_4:
    lea rax, str_1
    sub rsp, 32
    mov rdx, rax
    lea rcx, fmt_2
    call printf
    add rsp, 32
    mov eax, [rbp-40]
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
