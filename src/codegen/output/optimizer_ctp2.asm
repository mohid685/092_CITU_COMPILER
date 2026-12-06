default rel
extern printf
extern scanf
global loopTotal
global repeatedSum
global overwrittenLocal
global main

section .data

section .bss

section .rdata
fmt_1: db "%d", 10, "", 0

section .text
loopTotal:
    push rbp
    mov rbp, rsp
    sub rsp, 32
    mov [rbp-24], rbx
    mov eax, 0
    mov eax, 0
    mov [rbp-16], eax
    mov eax, 0
    mov [rbp-8], eax
fstart_2:
    mov eax, [rbp-8]
    push rax
    mov eax, 5
    pop rcx
    cmp ecx, 5
    setl al
    movzx eax, al
    cmp eax, 0
    je fend_4
    mov eax, [rbp-8]
    push rax
    mov eax, 3
    pop rcx
    cmp ecx, 3
    sete al
    movzx eax, al
    cmp eax, 0
    je else_5
    mov eax, 1
    mov ecx, [rbp-16]
    add ecx, 1
    mov [rbp-16], ecx
    jmp endif_6
else_5:
    mov eax, 2
    mov ecx, [rbp-16]
    add ecx, 2
    mov [rbp-16], ecx
endif_6:
    mov eax, [rbp-8]
    push rax
    mov eax, 1
    pop rcx
    add eax, ecx
    mov [rbp-8], eax
    jmp fstart_2
fend_4:
    mov eax, [rbp-16]
    mov rbx, [rbp-24]
    mov rsp, rbp
    pop rbp
    ret
repeatedSum:
    push rbp
    mov rbp, rsp
    sub rsp, 32
    mov [rbp-32], rbx
    mov [rbp-8], rcx
    mov [rbp-16], rdx
    mov eax, [rbp-8]
    push rax
    mov eax, [rbp-16]
    pop rcx
    add eax, ecx
    mov [rbp-24], eax




    mov eax, [rbp-24]
    mov [rbp-24], eax
    mov eax, [rbp-24]
    mov rbx, [rbp-32]
    mov rsp, rbp
    pop rbp
    ret
overwrittenLocal:
    push rbp
    mov rbp, rsp
    sub rsp, 16
    mov [rbp-16], rbx
    mov eax, 1
    mov eax, 2
    mov [rbp-8], eax
    mov eax, [rbp-8]
    mov rbx, [rbp-16]
    mov rsp, rbp
    pop rbp
    ret
main:
    push rbp
    mov rbp, rsp
    sub rsp, 16
    mov [rbp-8], rbx
    mov eax, 0
    cmp eax, 0
    jmp else_9
else_9:
    mov eax, 42
    sub rsp, 32
    mov edx, 42
    lea rcx, fmt_1
    call printf
    add rsp, 32
endif_10:
    sub rsp, 32
    call loopTotal
    add rsp, 32
    sub rsp, 32
    mov edx, eax
    lea rcx, fmt_1
    call printf
    add rsp, 32
    mov eax, 20
    push rax
    mov eax, 22
    push rax
    pop rdx
    pop rcx
    sub rsp, 32
    call repeatedSum
    add rsp, 32
    sub rsp, 32
    mov edx, eax
    lea rcx, fmt_1
    call printf
    add rsp, 32
    sub rsp, 32
    call overwrittenLocal
    add rsp, 32
    sub rsp, 32
    mov edx, eax
    lea rcx, fmt_1
    call printf
    add rsp, 32
    mov rbx, [rbp-8]
    mov rsp, rbp
    pop rbp
    xor eax, eax
    ret
