default rel
extern printf
extern scanf
global choose
global loopTotal
global main

section .data

section .bss

section .rdata
fmt_1: db "%d", 10, "", 0

section .text
choose:
    push rbp
    mov rbp, rsp
    sub rsp, 16
    mov [rbp-16], rbx
    mov [rbp-8], rcx
    mov eax, [rbp-8]
    push rax
    mov eax, 0
    pop rcx
    cmp ecx, eax
    setg al
    movzx eax, al
    cmp eax, 0
    je else_2
    mov eax, 7
    jmp ret_choose_1
else_2:
    mov eax, 9
ret_choose_1:
    mov rbx, [rbp-16]
    mov rsp, rbp
    pop rbp
    ret

loopTotal:
    push rbp
    mov rbp, rsp
    sub rsp, 32
    mov [rbp-24], rbx
    mov eax, 0
    mov [rbp-8], eax
    mov eax, 0
    mov [rbp-16], eax
wstart_5:
    mov eax, [rbp-8]
    push rax
    mov eax, 6
    pop rcx
    cmp ecx, eax
    setl al
    movzx eax, al
    cmp eax, 0
    je wend_6
    inc dword [rbp-8]
    mov eax, [rbp-8]
    mov eax, [rbp-8]
    push rax
    mov eax, 2
    pop rcx
    cmp ecx, eax
    sete al
    movzx eax, al
    cmp eax, 0
    je endif_8
    jmp wstart_5
endif_8:
    mov eax, [rbp-8]
    push rax
    mov eax, 5
    pop rcx
    cmp ecx, eax
    sete al
    movzx eax, al
    cmp eax, 0
    je endif_10
    jmp wend_6
endif_10:
    mov eax, [rbp-8]
    mov ecx, [rbp-16]
    add ecx, eax
    mov [rbp-16], ecx
    jmp wstart_5
wend_6:
    mov eax, [rbp-16]
    mov rbx, [rbp-24]
    mov rsp, rbp
    pop rbp
    ret

main:
    push rbp
    mov rbp, rsp
    sub rsp, 16
    mov [rbp-16], rbx
    mov eax, 40
    mov [rbp-8], eax
    mov eax, 0
    mov ecx, [rbp-8]
    add ecx, eax
    mov [rbp-8], ecx
    mov eax, 0
    mov ecx, [rbp-8]
    sub ecx, eax
    mov [rbp-8], ecx
    mov eax, [rbp-8]
    push rax
    mov eax, 1
    pop rcx
    imul eax, ecx
    mov [rbp-8], eax
    mov eax, [rbp-8]
    sub rsp, 32
    mov edx, eax
    lea rcx, fmt_1
    call printf
    add rsp, 32
    mov eax, 1
    push rax
    pop rcx
    sub rsp, 32
    call choose
    add rsp, 32
    sub rsp, 32
    mov edx, eax
    lea rcx, fmt_1
    call printf
    add rsp, 32
    mov eax, 1
    neg eax
    push rax
    pop rcx
    sub rsp, 32
    call choose
    add rsp, 32
    sub rsp, 32
    mov edx, eax
    lea rcx, fmt_1
    call printf
    add rsp, 32
    sub rsp, 32
    call loopTotal
    add rsp, 32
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
