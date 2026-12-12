default rel
extern helper
global main

section .text
main:
    sub rsp, 40
    jmp local_done
    mov eax, 0
local_done:
    call helper
    add rsp, 40
    ret
