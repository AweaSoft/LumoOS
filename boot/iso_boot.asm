; BIOS El Torito no-emulation: kernel followed by FAT12 pack.
; The boot info table supplies the image LBA at offset 12.
bits 16
org 0x7c00
%ifndef PACK_SECTORS
%error PACK_SECTORS required
%endif
%define PACK_CD ((PACK_SECTORS + 3) / 4)
    jmp short start
    nop
    times 12-($-$$) db 0
boot_image_lba: dd 0
    times 64-($-$$) db 0
start:
    cli
    xor ax,ax
    mov ds,ax
    mov es,ax
    mov ss,ax
    mov sp,0x7c00
    cld
    mov [drive],dl
    mov dword [es:0x6810],0
    mov dword [es:0x6818],0
    sti
    ; Check all destinations before either kernel or pack is loaded.
    int 0x12
    shl ax,6
    cmp ax,0x4000 + PACK_CD * 128
    jb fail
    call collect_e820
    mov eax,[boot_image_lba]
    test eax,eax
    jz fail
    inc eax
    mov [packet+8],eax
    mov word [packet+6],0x1000
    mov word [remaining],80
    call read_sectors
    mov word [packet+6],0x4000
    mov word [remaining],PACK_CD
    call read_sectors
    xor ax,ax
    mov es,ax
    mov word [es:0x6814],PACK_SECTORS
    mov dword [es:0x6810],0x4253554c
    mov dword [es:0x6818],0x314f5349
    mov dl,[drive]
    jmp 0x1000:0
read_sectors:
    mov ax,[remaining]
    cmp ax,16
    jbe .size
    mov ax,16
.size:
    mov [transfer],ax
    mov [packet+2],ax
    mov si,packet
    mov dl,[drive]
    mov ah,0x42
    push ds
    int 0x13
    pop ds
    jc fail
    mov ax,[transfer]
    sub [remaining],ax
    movzx eax,ax
    add [packet+8],eax
    shl ax,7
    add [packet+6],ax
    cmp word [remaining],0
    jne read_sectors
    ret
%include "boot/e820.inc"
fail:
    mov si,message
.print:
    lodsb
    test al,al
    jz .halt
    mov ah,0x0e
    xor bh,bh
    int 0x10
    jmp .print
.halt: cli
    hlt
    jmp .halt
drive db 0
remaining dw 0
transfer dw 0
message db 'CD boot read error or insufficient conventional memory',0
align 4, db 0
packet:
    db 0x10,0
    dw 16
    dw 0,0x1000
    dq 0
times 510-($-$$) db 0
dw 0xaa55
