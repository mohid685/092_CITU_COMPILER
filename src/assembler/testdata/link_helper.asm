default rel
global helper
global shared_value

section .data
shared_value: dd 41

section .text
helper:
    jmp local_done
    mov eax, 0
local_done:
    mov eax, [shared_value]
    add eax, 1
    ret
