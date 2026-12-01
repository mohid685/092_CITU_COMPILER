default rel
extern printf
extern scanf
global area
global isEven
global clampAdd
global main

section .data
g_g_base: dd 100

section .bss

section .rdata
fmt_1: db "%d", 10, "", 0
fmt_2: db "%c", 10, "", 0
fmt_3: db "%d", 0
str_1: db "Stress test finished", 0
fmt_4: db "%s", 10, "", 0

section .text
area:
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
    imul eax, ecx
    jmp ret_area_1
ret_area_1:
    mov rbx, [rbp-24]
    mov rsp, rbp
    pop rbp
    ret

isEven:
    push rbp
    mov rbp, rsp
    sub rsp, 32
    mov [rbp-24], rbx
    mov [rbp-8], rcx
    mov eax, [rbp-8]
    push rax
    mov eax, 2
    pop rcx
    mov ebx, eax
    mov eax, ecx
    cdq
    idiv ebx
    mov eax, edx
    push rax
    mov eax, 0
    pop rcx
    cmp ecx, eax
    sete al
    movzx eax, al
    cmp eax, 0
    je else_3
    mov eax, 1
    mov [rbp-16], eax
    jmp endif_4
else_3:
    mov eax, 0
    mov [rbp-16], eax
endif_4:
    mov eax, [rbp-16]
    jmp ret_isEven_2
ret_isEven_2:
    mov rbx, [rbp-24]
    mov rsp, rbp
    pop rbp
    ret

clampAdd:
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
    cmp ecx, eax
    setg al
    movzx eax, al
    cmp eax, 0
    je else_6
    mov eax, [rbp-24]
    jmp ret_clampAdd_5
    jmp endif_7
else_6:
    mov eax, [rbp-8]
    push rax
    mov eax, [rbp-16]
    pop rcx
    add eax, ecx
    jmp ret_clampAdd_5
endif_7:
ret_clampAdd_5:
    mov rbx, [rbp-32]
    mov rsp, rbp
    pop rbp
    ret

main:
    push rbp
    mov rbp, rsp
    sub rsp, 144
    mov [rbp-136], rbx
    lea rbx, [rbp-8]
    mov eax, 6
    mov [rbx], eax
    lea rbx, [rbp-8]
    mov eax, 7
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
    mov eax, [rbp-16]
    sub rsp, 32
    mov edx, eax
    lea rcx, fmt_1
    call printf
    add rsp, 32
    mov eax, [g_g_base]
    push rax
    mov eax, [rbp-16]
    pop rcx
    add eax, ecx
    mov [rbp-24], eax
    mov eax, 0
    mov [rbp-40], eax
    mov eax, 0
    mov [rbp-32], eax
fstart_8:
    mov eax, [rbp-32]
    push rax
    mov eax, 10
    pop rcx
    cmp ecx, eax
    setl al
    movzx eax, al
    cmp eax, 0
    je fend_10
    mov eax, [rbp-32]
    push rax
    mov eax, 5
    pop rcx
    cmp ecx, eax
    sete al
    movzx eax, al
    cmp eax, 0
    je endif_12
    jmp fcont_9
endif_12:
    mov eax, [rbp-32]
    push rax
    pop rcx
    sub rsp, 32
    call isEven
    add rsp, 32
    cmp eax, 0
    je else_13
    mov eax, [rbp-32]
    mov ecx, [rbp-40]
    add ecx, eax
    mov [rbp-40], ecx
    jmp endif_14
else_13:
    mov eax, 1
    mov ecx, [rbp-40]
    sub ecx, eax
    mov [rbp-40], ecx
endif_14:
fcont_9:
    mov eax, [rbp-32]
    push rax
    mov eax, 1
    pop rcx
    add eax, ecx
    mov [rbp-32], eax
    jmp fstart_8
fend_10:
    mov eax, [rbp-40]
    sub rsp, 32
    mov edx, eax
    lea rcx, fmt_1
    call printf
    add rsp, 32
    mov eax, [rbp-24]
    push rax
    mov eax, [rbp-40]
    push rax
    mov eax, 150
    push rax
    pop r8
    pop rdx
    pop rcx
    sub rsp, 32
    call clampAdd
    add rsp, 32
    mov [rbp-48], eax
    mov eax, [rbp-48]
    sub rsp, 32
    mov edx, eax
    lea rcx, fmt_1
    call printf
    add rsp, 32
    mov eax, 0
    mov [rbp-56], eax
wstart_15:
    mov eax, [rbp-56]
    push rax
    mov eax, 3
    pop rcx
    cmp ecx, eax
    setl al
    movzx eax, al
    cmp eax, 0
    je wend_16
    mov eax, [rbp-56]
    sub rsp, 32
    mov edx, eax
    lea rcx, fmt_1
    call printf
    add rsp, 32
    mov eax, [rbp-56]
    push rax
    mov eax, 1
    pop rcx
    add eax, ecx
    mov [rbp-56], eax
    jmp wstart_15
wend_16:
    inc dword [rbp-56]
    mov eax, [rbp-56]
    mov eax, [rbp-56]
    sub rsp, 32
    mov edx, eax
    lea rcx, fmt_1
    call printf
    add rsp, 32
    mov eax, 0
    mov [rbp-32], eax
fstart_17:
    mov eax, [rbp-32]
    push rax
    mov eax, 5
    pop rcx
    cmp ecx, eax
    setl al
    movzx eax, al
    cmp eax, 0
    je fend_19
    mov eax, [rbp-32]
    movsxd r10, eax
    imul r10, r10, 4
    lea rbx, [rbp-80]
    add rbx, r10
    push rbx
    mov eax, [rbp-32]
    push rax
    mov eax, [rbp-32]
    pop rcx
    imul eax, ecx
    pop rbx
    mov [rbx], eax
fcont_18:
    mov eax, [rbp-32]
    push rax
    mov eax, 1
    pop rcx
    add eax, ecx
    mov [rbp-32], eax
    jmp fstart_17
fend_19:
    mov eax, 0
    mov [rbp-88], eax
    mov eax, 0
    mov [rbp-32], eax
fstart_20:
    mov eax, [rbp-32]
    push rax
    mov eax, 5
    pop rcx
    cmp ecx, eax
    setl al
    movzx eax, al
    cmp eax, 0
    je fend_22
    mov eax, [rbp-88]
    push rax
    mov eax, [rbp-32]
    movsxd r10, eax
    imul r10, r10, 4
    lea rbx, [rbp-80]
    add rbx, r10
    mov eax, [rbx]
    pop rcx
    add eax, ecx
    mov [rbp-88], eax
fcont_21:
    mov eax, [rbp-32]
    push rax
    mov eax, 1
    pop rcx
    add eax, ecx
    mov [rbp-32], eax
    jmp fstart_20
fend_22:
    mov eax, [rbp-88]
    sub rsp, 32
    mov edx, eax
    lea rcx, fmt_1
    call printf
    add rsp, 32
    mov eax, 1
    neg eax
    mov [rbp-104], eax
    mov eax, 0
    mov [rbp-96], eax
fstart_23:
    mov eax, [rbp-96]
    push rax
    mov eax, 10
    pop rcx
    cmp ecx, eax
    setl al
    movzx eax, al
    cmp eax, 0
    je fend_25
    mov eax, [rbp-96]
    push rax
    mov eax, 3
    pop rcx
    cmp ecx, eax
    setg al
    movzx eax, al
    cmp eax, 0
    je endif_27
    mov eax, [rbp-96]
    mov [rbp-104], eax
    jmp fend_25
endif_27:
fcont_24:
    mov eax, [rbp-96]
    push rax
    mov eax, 1
    pop rcx
    add eax, ecx
    mov [rbp-96], eax
    jmp fstart_23
fend_25:
    mov eax, [rbp-104]
    sub rsp, 32
    mov edx, eax
    lea rcx, fmt_1
    call printf
    add rsp, 32
    mov eax, [rbp-48]
    push rax
    pop rcx
    sub rsp, 32
    call isEven
    add rsp, 32
    mov [rbp-112], eax
    mov eax, [rbp-112]
    sub rsp, 32
    mov edx, eax
    lea rcx, fmt_1
    call printf
    add rsp, 32
    mov eax, [rbp-48]
    push rax
    mov eax, 150
    pop rcx
    cmp ecx, eax
    setge al
    movzx eax, al
    cmp eax, 0
    je else_28
    mov eax, 65
    mov [rbp-120], eax
    jmp endif_29
else_28:
    mov eax, [rbp-48]
    push rax
    mov eax, 100
    pop rcx
    cmp ecx, eax
    setge al
    movzx eax, al
    cmp eax, 0
    je else_30
    mov eax, 66
    mov [rbp-120], eax
    jmp endif_31
else_30:
    mov eax, 67
    mov [rbp-120], eax
endif_31:
endif_29:
    mov eax, [rbp-120]
    sub rsp, 32
    mov edx, eax
    lea rcx, fmt_2
    call printf
    add rsp, 32
    mov eax, [rbp-24]
    sub rsp, 32
    mov edx, eax
    lea rcx, fmt_1
    call printf
    add rsp, 32
    sub rsp, 32
    lea rdx, [rbp-128]
    lea rcx, fmt_3
    call scanf
    add rsp, 32
    mov eax, [rbp-128]
    sub rsp, 32
    mov edx, eax
    lea rcx, fmt_1
    call printf
    add rsp, 32
    lea rax, str_1
    sub rsp, 32
    mov rdx, rax
    lea rcx, fmt_4
    call printf
    add rsp, 32
ret_main:
    mov rbx, [rbp-136]
    mov rsp, rbp
    pop rbp
    xor eax, eax
    ret
