bits 32
org 0x01000000 - 12

%macro RECT 5
    sub esp, 12
    push dword %5
    push dword %4
    push dword %3
    push dword %2
    push dword %1
    call dword [ebx + 4]
    add esp, 32
%endmacro

%macro TEXT 4
    push dword %4
    push dword %3
    push dword %2
    push dword %1
    call dword [ebx + 8]
    add esp, 16
%endmacro

db 'L', 'X', 'E', 0
dd program_end - program_start
dd 0x01000000

program_start:
    push ebx
    push esi
    push edi
    mov ebx, [esp + 16]

    RECT 260, 170, 512, 300, 0x00132218
    RECT 254, 164, 512, 300, 0x00FFD700
    RECT 258, 168, 504, 292, 0x00F5F5DE
    RECT 262, 172, 496, 38, 0x002B5735
    TEXT 278, 184, title, 0x00FFFDF0
    TEXT 284, 244, greeting, 0x0011261C
    TEXT 284, 286, instruction, 0x002B5735

    call dword [ebx + 12]
    mov esi, eax
    call dword [ebx + 16]
    mov edi, eax
    RECT esi, edi, 2, 2, 0x00FFD700

    call dword [ebx + 20]
    call dword [ebx + 24]

    pop edi
    pop esi
    pop ebx
    ret

title db 'LUMO GRAPHICS', 0
greeting db 'HELLO FROM WINDOW.LXE!', 0
instruction db 'CLICK OR ESC TO CLOSE', 0
program_end:
