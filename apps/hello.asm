bits 32
org 0x01000000 - 12

db 'L', 'X', 'E', 0
dd program_end - program_start
dd 0x01000000

program_start:
    mov eax, [esp + 4]
    push message
    call dword [eax]
    add esp, 4
    ret

message db 'Hello from HELLO.LXE!', 0
program_end:
