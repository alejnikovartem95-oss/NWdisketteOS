[BITS 16]
[ORG 0x7C00]

start:
    cli
    cld
    xor ax, ax
    mov ds, ax
    mov es, ax
    mov ss, ax
    mov sp, 0x7C00
    sti
    mov [drive], dl

    mov ah, 0x0E
    mov al, 'B'
    int 0x10

    ; reset disk
    xor ax, ax
    mov dl, [drive]
    int 0x13

    ; load stage2 (4 sectors, LBA 1..4) to 0x8000
    mov ax, 0x0800
    mov es, ax
    xor bx, bx
    mov si, 5
.try:
    mov ah, 0x02
    mov al, 4          ; sectors
    mov ch, 0          ; cylinder
    mov cl, 2          ; sector 2 (LBA 1)
    mov dh, 0          ; head
    mov dl, [drive]
    int 0x13
    jnc .ok
    xor ax, ax
    mov dl, [drive]
    int 0x13
    dec si
    jnz .try
    jmp err
.ok:
    mov ah, 0x0E
    mov al, 'J'
    int 0x10
    jmp 0x0000:0x8000

err:
    mov ah, 0x0E
    mov al, 'E'
    int 0x10
    hlt
    jmp err

drive db 0

times 510 - ($ - $$) db 0
dw 0xAA55
