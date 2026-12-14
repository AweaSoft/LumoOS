bits 32

section .header
extern program_size
db 'L', 'X', 'E', 0
dd program_size
dd 0x01000000

section .text
global _start
extern app_main
_start:
    push ebp
    mov ebp, esp
    and esp, -16
    sub esp, 8
    push dword [ebp + 12]
    push dword [ebp + 8]
    call app_main
    mov esp, ebp
    pop ebp
    ret
