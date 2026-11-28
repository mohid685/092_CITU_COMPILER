default rel
extern printf
extern scanf
global main

section .data

section .bss

section .rdata

section .text
noop:
    push rbp
    mov rbp, rsp
    sub rsp, 16
ret_noop_1:
    mov rsp, rbp
    pop rbp
    ret

one_param:
    push rbp
    mov rbp, rsp
    sub rsp, 8
    mov [rbp-8], rcx
    mov eax, [rbp-8]
    jmp ret_one_param_2
ret_one_param_2:
    mov rsp, rbp
    pop rbp
    ret

two_params:
    push rbp
    mov rbp, rsp
    sub rsp, 16
    movss [rbp-8], xmm0
    movss [rbp-16], xmm1
    movss xmm0, [rbp-8]
    jmp ret_two_params_3
ret_two_params_3:
    mov rsp, rbp
    pop rbp
    ret

four_params:
    push rbp
    mov rbp, rsp
    sub rsp, 32
    mov [rbp-8], rcx
    mov [rbp-16], rdx
    mov [rbp-24], r8
    mov [rbp-32], r9
    mov eax, [rbp-8]
    jmp ret_four_params_4
ret_four_params_4:
    mov rsp, rbp
    pop rbp
    ret

mixed_params:
    push rbp
    mov rbp, rsp
    sub rsp, 32
    mov [rbp-8], rcx
    movss [rbp-16], xmm1
    mov [rbp-24], r8
    movss [rbp-32], xmm3
    mov eax, [rbp-8]
    jmp ret_mixed_params_5
ret_mixed_params_5:
    mov rsp, rbp
    pop rbp
    ret

main:
    push rbp
    mov rbp, rsp
    sub rsp, 16
ret_main:
    mov rsp, rbp
    pop rbp
    xor eax, eax
    ret
