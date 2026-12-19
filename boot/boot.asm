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
    ; The kernel and its staging header must fit in conventional RAM.
    int 0x12
    cmp ax, 253
    jb disk_error
load_kernel:
    mov word [disk_packet + 2], 64
    mov si, disk_packet
    mov dl, [boot_drive]
    mov ah, 0x42
    push ds
    int 0x13
    pop ds
    jc disk_error
    cmp word [disk_packet + 2], 64
    jne disk_error
    add word [disk_packet + 6], 0x0800
    add dword [disk_packet + 8], 64
    dec byte [reads_left]
    jnz load_kernel
    call collect_e820
    mov dl, [boot_drive]
    jmp 0x1000:0x0000

%include "boot/e820.inc"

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
reads_left db 5
disk_message db 'Disk fail', 0
align 4, db 0
disk_packet:
    db 0x10
    db 0
    dw 64
    dw 0x0000
    dw 0x1000
    dq 1
; Keep standard MBR table free for the USB builder. The same boot code also
; serves as a fallback volume boot record at the start of the active partition.
times 440 - ($ - $$) db 0
dd 0  ; disk signature (filled by builder)
dw 0
times 64 db 0  ; partition table (filled by builder)
dw 0xAA55
