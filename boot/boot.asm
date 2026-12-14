bits 16
org 0x7C00
start:
    cli
    xor ax, ax
    mov ss, ax
    mov sp, 0x7C00
    mov ds, ax
    mov es, ax
    cld
    mov [boot_drive], dl
    sti
    mov ax, 0x0003
    int 0x10
load_kernel:
    mov word [disk_packet + 2], 64
    mov si, disk_packet
    mov dl, [boot_drive]
    mov ah, 0x42
    push ds
    int 0x13
    pop ds
    jc disk_error
    add word [disk_packet + 6], 0x0800
    add dword [disk_packet + 8], 64
    dec byte [reads_left]
    jnz load_kernel
    mov dl, [boot_drive]
    jmp 0x1000:0x0000

disk_error:
    mov si, disk_message
.print:
    lodsb
    test al, al
    jz .halt
    mov ah, 0x0E
    xor bh, bh
    mov bl, 0x07
    int 0x10
    jmp .print
.halt:
    cli
    hlt
    jmp .halt
boot_drive db 0
reads_left db 4
disk_message db 'Disk fail', 0
align 4, db 0
disk_packet:
    db 0x10
    db 0
    dw 64
    dw 0x0000
    dw 0x1000
    dq 1
times 510 - ($ - $$) db 0
dw 0xAA55
