; Bounded, all-or-nothing BIOS memory map for kernel and xHCI validation.
; Header 0x4ff0='E820', count word at 0x4ff4, records at 0x5100 (24 bytes).
; BIOS writes to the same scratch record each call for firmware compatibility.
collect_e820:
    xor ax,ax
    mov ds,ax
    mov es,ax
    mov dword [0x4ff0],0
    mov word [0x4ff4],0
    xor ebx,ebx
.next:
    mov di,0x5000
    mov dword [es:di+20],1
    mov eax,0xe820
    mov edx,0x534d4150
    mov ecx,24
    push ds
    push es
    int 0x15
    pop es
    pop ds
    jc .bad
    cmp eax,0x534d4150
    jne .bad
    cmp ecx,20
    je .copy
    cmp ecx,24
    jne .bad
.copy:
    mov ax,[0x4ff4]
    cmp ax,128
    jae .bad
    imul di,ax,24
    add di,0x5100
    mov si,0x5000
    mov cx,12
    cld
    rep movsw
    inc word [0x4ff4]
    test ebx,ebx
    jnz .next
    mov dword [0x4ff0],0x30323845
.bad:
    ret
