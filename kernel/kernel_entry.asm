bits 16
section .text
global _start
extern main
extern __bss_start
extern __bss_end
_start:
    cli
    mov ax, 0x1000
    mov ds, ax
    xor ax, ax
    mov es, ax
    sti
    mov si, config_packet - _start
    mov dl, 0x81
    mov ah, 0x42
    push ds
    int 0x13
    pop ds
    jc mode_search
    xor ax, ax
    mov es, ax
    cmp dword [es:0x6a00], 0x4f4d554c
    jne mode_search
    cmp dword [es:0x6a04], 0x41544144
    jne mode_search
    mov dword [config_packet - _start + 8], 4105
    mov si, config_packet - _start
    mov dl, 0x81
    mov ah, 0x42
    push ds
    int 0x13
    pop ds
    jc mode_search
    xor ax, ax
    mov es, ax
    cmp dword [es:0x6a00], 0x4f4d554c
    jne mode_search
    cmp dword [es:0x6a04], 0x31534552
    jne mode_search
    cmp word [es:0x6a08], 0xfe01
    jne mode_search
    mov byte [wide - _start], 1
mode_search:
    xor ax, ax
    mov es, ax
    mov dword [es:0x6000], 0x32454256
    mov di, 0x6000
    mov ax, 0x4F00
    push ds
    int 0x10
    pop ds
    cmp ax, 0x004F
    jne video_error
    xor ax, ax
    mov es, ax
    cmp word [es:0x6004], 0x0200
    jb video_error
    mov ax, [es:0x600E]
    mov [list_offset - _start], ax
    mov ax, [es:0x6010]
    mov [list_segment - _start], ax
    mov word [modes_left - _start], 512
next_mode:
    cmp word [modes_left - _start], 0
    je mode_failed
    dec word [modes_left - _start]
    mov ax, [list_segment - _start]
    mov fs, ax
    mov si, [list_offset - _start]
    mov cx, [fs:si]
    add word [list_offset - _start], 2
    jnc list_ready
    add word [list_segment - _start], 0x1000
list_ready:
    cmp cx, 0xFFFF
    je mode_failed
    mov [candidate - _start], cx
    xor ax, ax
    mov es, ax
    mov di, 0x6200
    mov ax, 0x4F01
    push ds
    int 0x10
    pop ds
    cmp ax, 0x004F
    jne next_mode
    xor ax, ax
    mov es, ax
    mov ax, [es:0x6200]
    and ax, 0x0081
    cmp ax, 0x0081
    jne next_mode
    cmp byte [wide - _start], 0
    jne match_wide
    cmp word [es:0x6212], 1024
    jne next_mode
    cmp word [es:0x6214], 768
    jne next_mode
    jmp matched_dimensions
match_wide:
    cmp word [es:0x6212], 1280
    jne next_mode
    cmp word [es:0x6214], 720
    jne next_mode
matched_dimensions:
    cmp byte [es:0x6219], 32
    jne next_mode
    cmp byte [es:0x621B], 6
    jne next_mode
    cmp dword [es:0x621F], 0x08081008
    jne next_mode
    cmp word [es:0x6223], 0x0008
    jne next_mode
    cmp dword [es:0x6228], 0
    je next_mode
    movzx eax, word [es:0x6210]
    cmp word [es:0x6004], 0x0300
    jb pitch_ready
    cmp word [es:0x6232], 0
    je pitch_ready
    movzx eax, word [es:0x6232]
    cmp byte [es:0x6236], 0
    je pitch_ready
    cmp dword [es:0x6236], 0x08081008
    jne next_mode
    cmp word [es:0x623A], 0x0008
    jne next_mode
pitch_ready:
    movzx edx, word [es:0x6212]
    shl edx, 2
    cmp eax, edx
    jb next_mode
    mov [es:0x6804], eax
    mov eax, [es:0x6228]
    mov [es:0x6800], eax
    mov al, [wide - _start]
    mov [es:0x6808], al
    mov bx, [candidate - _start]
    or bx, 0x4000
    mov ax, 0x4F02
    push ds
    int 0x10
    pop ds
    cmp ax, 0x004F
    jne mode_failed
    in al, 0x92
    or al, 0x02
    and al, 0xFE
    out 0x92, al
    call check_a20
    jne a20_error
    cli
    mov ax, 0x1000
    mov ds, ax
    lgdt [gdt_descriptor - _start]
    mov eax, cr0
    or eax, 1
    mov cr0, eax
    jmp dword 0x08:protected_mode
mode_failed:
    cmp byte [wide - _start], 0
    je video_error
    mov byte [wide - _start], 0
    jmp mode_search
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
video_error:
    mov si, video_message - _start
    jmp print_error
a20_error:
    mov ax, 0x1000
    mov ds, ax
    mov si, a20_message - _start
print_error:
    cld
    lodsb
    test al, al
    jz halt16
    mov ah, 0x0E
    xor bh, bh
    mov bl, 7
    int 0x10
    jmp print_error
halt16:
    cli
    hlt
    jmp halt16
wide db 0
list_offset dw 0
list_segment dw 0
modes_left dw 0
candidate dw 0
video_message db 'VBE fail',0
a20_message db 'A20 error',0
align 4
config_packet:
    db 0x10,0
    dw 1
    dw 0x6a00
    dw 0
    dq 0
bits 32
protected_mode:
    mov ax, 0x10
    mov ds, ax
    mov es, ax
    mov fs, ax
    mov gs, ax
    mov ss, ax
    mov esp, 0x7C00
    cld
    mov edi, __bss_start
    mov ecx, __bss_end
    sub ecx, edi
    xor eax, eax
    rep stosb
    call main
halt:
    cli
    hlt
    jmp halt
align 8
gdt_start:
    dq 0x0000000000000000
    dq 0x00CF9A000000FFFF
    dq 0x00CF92000000FFFF
gdt_end:
gdt_descriptor:
    dw gdt_end - gdt_start - 1
    dd gdt_start
