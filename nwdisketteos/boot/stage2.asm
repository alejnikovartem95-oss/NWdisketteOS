; NWdisketteOS stage2 v1.9
; Loads kernel to 0x100000, sets VBE/Dispi, enters PM.
[BITS 16]
[ORG 0x8000]

%define VI_BASE 0x7000
%define KERNEL_DST  0x100000
%ifndef KERNEL_SECT
%define KERNEL_SECT 780
%endif
%define KERNEL_LBA  5
%define RECORD_LBA  2879
%define RECORD_DST  0x260000

start:
    cli
    cld
    xor ax, ax
    mov ds, ax
    mov es, ax
    mov ss, ax
    mov sp, 0x7C00
    mov [drive], dl

    in al, 0x92        ; A20
    or al, 2
    out 0x92, al

    ; load kernel (1 sector at a time) to physical KERNEL_DST
    mov dword [cur_lba], KERNEL_LBA
    mov dword [cur_dst], KERNEL_DST
    mov word  [cur_cnt], KERNEL_SECT
    call load_many

    ; load service record (best effort)
    mov dword [cur_lba], RECORD_LBA
    mov dword [cur_dst], RECORD_DST
    mov word  [cur_cnt], 1
    call load_many

    call fwcfg_find
    call parse_res
    call set_dispi
    jnc .mode_done
    call set_vbe
.mode_done:
    cmp dword [VI_BASE], 0
    jne .go_pm
    call set_legacy
.go_pm:
    lgdt [gdt_descriptor]
    mov eax, cr0
    or eax, 1
    mov cr0, eax
    jmp 0x08:pm_start

; Enter unreal mode: DS/ES get 4GB cached limits, CPU stays in real mode.
; Uses a 16-bit code segment for the PM switch so 16-bit encodings are valid.
; Does NOT touch SS/SP so it is safe to call from any stack depth.
unreal_on:
    cli
    push eax
    lgdt [gdt_descriptor]
    mov eax, cr0
    or eax, 1
    mov cr0, eax
    jmp 0x18:.p
.p:
    mov ax, 0x10
    mov ds, ax
    mov es, ax
    mov eax, cr0
    and eax, 0xFFFFFFFE
    mov cr0, eax
    jmp 0x0000:.r
.r:
    pop eax
    sti
    ret

unreal_off:
    push ax
    xor ax, ax
    mov ds, ax
    mov es, ax
    pop ax
    ret

; load cur_cnt sectors from cur_lba to physical cur_dst
; Reads strictly 1 sector at a time via BIOS INT 13h AH=02h (AL=1).
; LBA -> CHS: Cylinder = LBA / 36, Head = (LBA / 18) % 2, Sector = (LBA % 18) + 1
; Copies each sector from low buffer 0x0000:0x9000 to flat physical cur_dst using
; unreal mode (32-bit data selectors), then advances cur_dst by 512.
; This avoids 64KB segment boundary issues for both source and destination.
load_many:
    pushad
.next:
    cmp word [cur_cnt], 0
    je .done

    ; --- LBA -> CHS ---
    mov ax, [cur_lba]       ; LBA (fits in 16-bit for floppy)
    xor dx, dx
    mov bx, 18
    div bx                  ; AX = LBA/18, DX = LBA%18
    mov cl, dl
    inc cl                  ; Sector = (LBA % 18) + 1
    xor dx, dx
    mov bx, 2
    div bx                  ; AX = LBA/36 (cyl), DX = (LBA/18)%2 (head)
    mov ch, al              ; Cylinder
    mov dh, dl              ; Head
    mov [chs_s], cl
    mov [chs_c], ch
    mov [chs_h], dh

    ; --- BIOS read 1 sector to 0x0000:0x9000 ---
    push word 0
    pop es
    mov bx, 0x9000
    mov si, 5               ; retries
.try:
    mov ah, 0x02
    mov al, 1
    mov ch, [chs_c]
    mov cl, [chs_s]
    mov dh, [chs_h]
    mov dl, [drive]
    int 0x13
    jnc .ok
    xor ax, ax
    mov dl, [drive]
    int 0x13                ; reset disk
    dec si
    jnz .try
    jmp .skip               ; give up on this sector (should not happen)

.ok:
    ; --- copy 512 bytes to physical cur_dst via unreal mode ---
    call unreal_on
    mov esi, 0x00009000
    mov edi, [cur_dst]
    mov ecx, 128            ; 128 dwords = 512 bytes
    a32 rep movsd
    call unreal_off

.skip:
    add dword [cur_dst], 512
    inc dword [cur_lba]
    dec word [cur_cnt]
    jmp .next

.done:
    popad
    ret

[BITS 32]
pm_start:
    mov ax, 0x10
    mov ds, ax
    mov es, ax
    mov fs, ax
    mov gs, ax
    mov ss, ax
    mov esp, 0x90000
    jmp 0x08:0x100000

; ---------------------------------------------------------------------------
; fw_cfg
; ---------------------------------------------------------------------------
[BITS 16]
fwcfg_find:
    mov dx, 0x510
    mov ax, 0x0019
    out dx, ax
    mov dx, 0x511
    call read_be32
    mov ebp, eax
.entry:
    test ebp, ebp
    jz .fail
    dec ebp
    call read_be32
    mov [fw_size], eax
    call read_be16
    mov [fw_sel], ax
    in al, dx
    in al, dx
    mov di, fw_tmp
    mov cx, 56
.name:
    in al, dx
    stosb
    loop .name
    mov si, fw_tmp
    mov di, want_name
    mov cx, 13
.cmp:
    mov al, [si]
    cmp al, [di]
    jne .entry
    inc si
    inc di
    dec cx
    jnz .cmp
    mov dx, 0x510
    mov ax, [fw_sel]
    out dx, ax
    mov dx, 0x511
    mov ecx, [fw_size]
    test ecx, ecx
    jz .fail
    cmp ecx, 15
    jbe .sz_ok
    mov ecx, 15
.sz_ok:
    mov di, fw_res
.rd:
    in al, dx
    stosb
    dec ecx
    jnz .rd
    mov byte [di], 0
    ret
.fail:
    mov byte [fw_res], 0
    ret

read_be32:
    xor eax, eax
    mov cx, 4
.r: shl eax, 8
    in al, dx
    loop .r
    ret
read_be16:
    xor eax, eax
    mov cx, 2
.r: shl eax, 8
    in al, dx
    loop .r
    ret

parse_res:
    mov si, fw_res
    call read_dec
    jc .def
    mov [req_w], ax
    mov al, [si]
    cmp al, 'x'
    je .x_ok
    cmp al, 'X'
    jne .def
.x_ok:
    inc si
    call read_dec
    jc .def
    mov [req_h], ax
    cmp word [req_w], 320
    jb .def
    cmp word [req_h], 200
    jb .def
    cmp word [req_w], 7680
    jbe .w_ok
    mov word [req_w], 7680
.w_ok:
    cmp word [req_h], 4320
    jbe .done
    mov word [req_h], 4320
    jmp .done
.def:
    mov word [req_w], 800
    mov word [req_h], 600
.done:
    ret

read_dec:
    xor bx, bx
    xor cx, cx
.l:
    mov al, [si]
    sub al, '0'
    cmp al, 9
    ja .end
    imul bx, bx, 10
    mov ah, 0
    add bx, ax
    inc si
    inc cx
    jmp .l
.end:
    mov ax, bx
    test cx, cx
    jz .bad
    clc
    ret
.bad:
    stc
    ret

; ---------------------------------------------------------------------------
; Bochs DISPI
; ---------------------------------------------------------------------------
dispi_wr:
    mov dx, 0x1CE
    mov ax, bx
    out dx, ax
    inc dx
    mov ax, si
    out dx, ax
    ret
dispi_rd:
    mov dx, 0x1CE
    mov ax, bx
    out dx, ax
    inc dx
    in ax, dx
    ret

set_dispi:
    mov bx, 0
    call dispi_rd
    cmp ax, 0xB0C5
    jne .fail
    mov bx, 0x0A
    call dispi_rd
    movzx eax, ax
    shl eax, 16
    mov ebx, eax
    movzx eax, word [req_w]
    add eax, 7
    and eax, 0xFFFFFFF8
    movzx ecx, word [req_h]
    imul eax, ecx
    imul eax, eax, 3
    cmp eax, ebx
    jbe .fit
    cmp ebx, 26000000
    jae .m4k
    cmp ebx, 12000000
    jae .m1440
    cmp ebx, 6400000
    jae .m1080
    mov word [req_w], 800
    mov word [req_h], 600
    jmp .fit
.m4k:
    mov word [req_w], 3840
    mov word [req_h], 2160
    jmp .fit
.m1440:
    mov word [req_w], 2560
    mov word [req_h], 1440
    jmp .fit
.m1080:
    mov word [req_w], 1920
    mov word [req_h], 1080
.fit:
    mov ax, [req_w]
    add ax, 7
    and ax, 0xFFF8
    mov [virt_w], ax
    mov bx, 4
    xor si, si
    call dispi_wr
    mov bx, 1
    mov si, [virt_w]
    call dispi_wr
    mov bx, 2
    mov si, [req_h]
    call dispi_wr
    mov bx, 3
    mov si, 24
    call dispi_wr
    mov bx, 6
    mov si, [virt_w]
    call dispi_wr
    mov bx, 8
    xor si, si
    call dispi_wr
    mov bx, 9
    xor si, si
    call dispi_wr
    mov bx, 4
    mov si, 0x41
    call dispi_wr
    mov bx, 1
    call dispi_rd
    cmp ax, [virt_w]
    jne .fail
    mov bx, 2
    call dispi_rd
    cmp ax, [req_h]
    jne .fail
    mov bx, 3
    call dispi_rd
    cmp ax, 24
    jne .fail
    mov dx, 0xCF8
    mov eax, 0x80001010
    out dx, eax
    mov dx, 0xCFC
    in eax, dx
    and eax, 0xFFFFFFF0
    test eax, eax
    jz .fail
    mov [VI_BASE], eax
    mov ax, [virt_w]
    mov [VI_BASE + 4], ax
    mov ax, [req_h]
    mov [VI_BASE + 6], ax
    mov ax, [virt_w]
    mov cx, ax
    add ax, ax
    add ax, cx
    mov [VI_BASE + 8], ax
    mov byte [VI_BASE + 10], 24
    mov byte [VI_BASE + 11], 1
    clc
    ret
.fail:
    stc
    ret

; ---------------------------------------------------------------------------
; VBE fallback
; ---------------------------------------------------------------------------
set_vbe:
    xor ax, ax
    mov es, ax
    mov ax, 0x4F00
    mov di, 0x7600
    int 0x10
    cmp ax, 0x004F
    jne .legacy
    cmp dword [0x7600], 0x41534556 ; 'VESA'
    jne .legacy
    mov ax, [0x7600 + 16]
    mov es, ax
    mov si, [0x7600 + 14]
    xor ax, ax
    mov ds, ax
    mov di, 0x7400
    mov cx, 128
.copy:
    mov ax, [es:si]
    mov [di], ax
    add si, 2
    add di, 2
    cmp ax, 0xFFFF
    je .copied
    loop .copy
.copied:
    xor ax, ax
    mov es, ax
    mov word [best_below], 0
    mov word [best_below_mode], 0
    mov word [best_above], 0xFFFF
    mov word [best_above_mode], 0
    mov si, 0x7400
.mode:
    mov cx, [si]
    cmp cx, 0xFFFF
    je .enumerated
    add si, 2
    mov [cur_mode], cx
    xor ax, ax
    mov es, ax
    mov ax, 0x4F01
    mov di, 0x7600
    int 0x10
    cmp ax, 0x004F
    jne .mode
    mov ax, [0x7600]
    and ax, 0x0081
    cmp ax, 0x0081
    jne .mode
    mov al, [0x7600 + 25]
    cmp al, 24
    je .bpp_ok
    cmp al, 32
    jne .mode
.bpp_ok:
    cmp dword [0x7600 + 40], 0
    je .mode
    movzx eax, word [0x7600 + 18]
    movzx ebx, word [0x7600 + 20]
    imul eax, ebx
    movzx ecx, word [req_w]
    movzx edx, word [req_h]
    imul ecx, edx
    cmp eax, ecx
    ja .above
    cmp eax, [best_below]
    jbe .mode
    mov [best_below], eax
    mov cx, [cur_mode]
    mov [best_below_mode], cx
    jmp .mode
.above:
    cmp eax, [best_above]
    jae .mode
    mov [best_above], eax
    mov cx, [cur_mode]
    mov [best_above_mode], cx
    jmp .mode
.enumerated:
    mov cx, [best_below_mode]
    test cx, cx
    jnz .have_mode
    cmp word [best_above_mode], 0
    je .legacy
    mov cx, [best_above_mode]
.have_mode:
    mov [cur_mode], cx
    xor ax, ax
    mov es, ax
    mov ax, 0x4F01
    mov di, 0x7600
    int 0x10
    cmp ax, 0x004F
    jne .legacy
    call vbe_store_info
    mov cx, [cur_mode]
    or cx, 0x4000
    mov ax, 0x4F02
    mov bx, cx
    int 0x10
    cmp ax, 0x004F
    jne .legacy
    clc
    ret
.legacy:
    call set_legacy
    clc
    ret

vbe_store_info:
    mov eax, [0x7600 + 40]
    mov [VI_BASE], eax
    mov ax, [0x7600 + 18]
    mov [VI_BASE + 4], ax
    mov ax, [0x7600 + 20]
    mov [VI_BASE + 6], ax
    mov ax, [0x7600 + 16]
    mov [VI_BASE + 8], ax
    mov al, [0x7600 + 25]
    mov [VI_BASE + 10], al
    mov byte [VI_BASE + 11], 0
    ret

set_legacy:
    xor ax, ax
    mov es, ax
    mov ax, 0x4F01
    mov cx, 0x0115
    mov di, 0x7600
    int 0x10
    call vbe_store_info
    mov ax, 0x4F02
    mov bx, 0x4115
    int 0x10
    ret

; ---------------------------------------------------------------------------
align 8
gdt_start:
    dq 0x0000000000000000  ; 0x00 null
    dq 0x00CF9A000000FFFF  ; 0x08 32-bit code
    dq 0x00CF92000000FFFF  ; 0x10 32-bit data (flat 4GB)
    dq 0x00009A000000FFFF  ; 0x18 16-bit code (for unreal mode switch)
gdt_end:
gdt_descriptor:
    dw gdt_end - gdt_start - 1
    dd gdt_start

want_name: db "opt/nwos/res", 0
fw_res:    db 0
           times 16 db 0
fw_tmp:    times 56 db 0
fw_size:   dd 0
fw_sel:    dw 0
req_w:     dw 800
req_h:     dw 600
virt_w:    dw 800
cur_mode:  dw 0
best_below: dd 0
best_below_mode: dw 0
best_above: dd 0xFFFFFFFF
best_above_mode: dw 0xFFFF
drive:     db 0
chs_c:     db 0
chs_h:     db 0
chs_s:     db 0
cur_lba:   dd 0
cur_dst:   dd 0
cur_cnt:   dw 0

%if ($ - $$) > 2048
%error "stage2 exceeds 2048 bytes"
%endif
times 2048 - ($ - $$) db 0
