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
    mov si, loading_message
    call print_string

    mov si, disk_packet
    mov dl, [boot_drive]
    mov ah, 0x42
    push ds
    int 0x13
    pop ds
    jc disk_error

    xor ax, ax
    mov es, ax
    mov dword [0x6000], 0x32454256
    mov di, 0x6000
    mov ax, 0x4F00
    int 0x10
    cmp ax, 0x004F
    jne video_error
    cmp word [0x6004], 0x0200
    jb video_error
    mov ax, [0x600E]
    mov [list_offset], ax
    mov ax, [0x6010]
    mov [list_segment], ax
    mov word [modes_left], 512

next_mode:
    cmp word [modes_left], 0
    je video_error
    dec word [modes_left]
    mov ax, [list_segment]
    mov fs, ax
    mov si, [list_offset]
    mov cx, [fs:si]
    add word [list_offset], 2
    jnc list_ready
    add word [list_segment], 0x1000

list_ready:
    cmp cx, 0xFFFF
    je video_error
    mov [candidate], cx
    xor ax, ax
    mov es, ax
    mov di, 0x6200
    mov ax, 0x4F01
    int 0x10
    cmp ax, 0x004F
    jne next_mode
    mov ax, [0x6200]
    and ax, 0x0081
    cmp ax, 0x0081
    jne next_mode
    cmp word [0x6212], 1024
    jne next_mode
    cmp word [0x6214], 768
    jne next_mode
    cmp byte [0x6219], 32
    jne next_mode
    cmp byte [0x621B], 6
    jne next_mode
    cmp dword [0x621F], 0x08081008
    jne next_mode
    cmp word [0x6223], 0x0008
    jne next_mode
    cmp dword [0x6228], 0
    je next_mode

    movzx eax, word [0x6210]
    cmp word [0x6004], 0x0300
    jb pitch_ready
    cmp word [0x6232], 0
    je pitch_ready
    movzx eax, word [0x6232]
    cmp byte [0x6236], 0
    je pitch_ready
    cmp dword [0x6236], 0x08081008
    jne next_mode
    cmp word [0x623A], 0x0008
    jne next_mode

pitch_ready:
    cmp eax, 4096
    jb next_mode
    mov [0x6804], eax
    mov eax, [0x6228]
    mov [0x6800], eax
    mov bx, [candidate]
    or bx, 0x4000
    mov ax, 0x4F02
    int 0x10
    cmp ax, 0x004F
    jne video_error

    in al, 0x92
    or al, 0x02
    and al, 0xFE
    out 0x92, al
    call check_a20
    jne a20_error
    jmp 0x1000:0x0000

check_a20:
    xor ax, ax
    mov ds, ax
    mov ax, 0xFFFF
    mov es, ax
    mov si, 0x0500
    mov di, 0x0510
    mov bl, [ds:si]
    mov bh, [es:di]
    mov byte [ds:si], 0
    mov byte [es:di], 0xFF
    cmp byte [ds:si], 0
    pushf
    mov [es:di], bh
    mov [ds:si], bl
    popf
    ret

disk_error:
    mov si, disk_message
    jmp print_error

video_error:
    mov si, video_message
    jmp print_error

a20_error:
    mov ax, 0x0003
    int 0x10
    mov si, a20_message

print_error:
    call print_string

halt:
    cli
    hlt
    jmp halt

print_string:
    cld
    lodsb
    test al, al
    jz print_done
    mov ah, 0x0E
    xor bh, bh
    mov bl, 0x07
    int 0x10
    jmp print_string

print_done:
    ret

boot_drive db 0
list_offset dw 0
list_segment dw 0
modes_left dw 0
candidate dw 0
loading_message db 'Loading', 13, 10, 0
disk_message db 'Disk read error', 0
video_message db 'VBE error', 0
a20_message db 'A20 error', 0

disk_packet:
    db 0x10
    db 0
    dw 120
    dw 0x0000
    dw 0x1000
    dq 1

times 510 - ($ - $$) db 0
dw 0xAA55
