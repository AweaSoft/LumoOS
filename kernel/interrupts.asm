bits 32

section .text

global interrupt_default
global interrupt_timer
global interrupt_keyboard
global interrupt_mouse
global interrupt_floppy
global interrupt_e1000
extern interrupt_timer_dispatch
extern interrupt_keyboard_dispatch
extern interrupt_mouse_dispatch
extern interrupt_floppy_dispatch
extern interrupt_e1000_dispatch

interrupt_default:
    cli
    hlt
    jmp interrupt_default

interrupt_timer:
    pushad
    cld
    mov ebx, esp
    and esp, 0xFFFFFFF0
    call interrupt_timer_dispatch
    mov esp, ebx
    popad
    iretd

interrupt_keyboard:
    pushad
    cld
    mov ebx, esp
    and esp, 0xFFFFFFF0
    call interrupt_keyboard_dispatch
    mov esp, ebx
    popad
    iretd

interrupt_mouse:
    pushad
    cld
    mov ebx, esp
    and esp, 0xFFFFFFF0
    call interrupt_mouse_dispatch
    mov esp, ebx
    popad
    iretd

interrupt_floppy:
    pushad
    cld
    mov ebx, esp
    and esp, 0xFFFFFFF0
    call interrupt_floppy_dispatch
    mov esp, ebx
    popad
    iretd

interrupt_e1000:
    pushad
    cld
    mov ebx, esp
    and esp, 0xFFFFFFF0
    call interrupt_e1000_dispatch
    mov esp, ebx
    popad
    iretd
