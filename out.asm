default rel
extern printf
extern scanf
global main

section .data

section .bss

section .rdata
fmt_1: db "%d", 10, "", 0

section .text
add:
    push rbp
    mov rbp, rsp
    sub rsp, 16
    mov [rbp-8], rcx
    mov [rbp-16], rdx
    mov eax, [rbp-8]
    push rax
    mov eax, [rbp-16]
    pop rcx
    add eax, ecx
    jmp ret_add_1
ret_add_1:
    mov rsp, rbp
    pop rbp
    ret

main:
    push rbp
    mov rbp, rsp
    sub rsp, 16
    mov eax, 0
    mov [rbp-8], eax
    mov eax, 0
    mov [rbp-16], eax
fstart_2:
    mov eax, [rbp-16]
    push rax
    mov eax, 5
    pop rcx
    cmp ecx, eax
    setl al
    movzx eax, al
    cmp eax, 0
    je fend_4
    mov eax, [rbp-16]
    push rax
    mov eax, 2
    pop rcx
    cmp ecx, eax
    sete al
    movzx eax, al
    cmp eax, 0
    je else_5
    jmp fcont_3
    jmp endif_6
else_5:
    mov eax, [rbp-8]
    push rax
    mov eax, [rbp-16]
    push rax
    mov eax, 1
    push rax
    pop rdx
    pop rcx
    sub rsp, 8
    sub rsp, 32
    call add
    add rsp, 32
    add rsp, 8
    pop rcx
    add eax, ecx
    mov [rbp-8], eax
endif_6:
fcont_3:
    mov eax, [rbp-16]
    push rax
    mov eax, 1
    pop rcx
    add eax, ecx
    mov [rbp-16], eax
    jmp fstart_2
fend_4:
    mov eax, [rbp-8]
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
