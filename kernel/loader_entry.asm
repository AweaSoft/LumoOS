bits 32

section .text

global lxe_call

lxe_call:
    push ebp
    mov ebp, esp
    pushfd
    pushad
    push ds
    push es
    push fs
    push gs
    cld
    mov eax, [ebp + 8]
    sub esp, 12
    push dword [ebp + 16]
    push dword [ebp + 12]
    call eax
    add esp, 20
    pop gs
    pop fs
    pop es
    pop ds
    popad
    popfd
    mov esp, ebp
    pop ebp
    ret
