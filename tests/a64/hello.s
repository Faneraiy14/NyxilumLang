// hello.s - програма AArch64 для tests/a64/asm_check.sh: adrp/:lo12: до .rodata і .data, виклик
// функції зі stp/ldp, цикл, ldr-літерал, .quad з адресою мітки; write і exit через svc
    .text
    .global _start
_start:
    adrp x19, msg
    add x19, x19, :lo12:msg
    mov x20, #3               // тричі
1:
    mov x0, x19
    bl puts
    subs x20, x20, #1
    b.ne 1b
    // лічильник у .data: прочитати, додати, записати, вивести цифру
    adrp x1, counter
    ldr x2, [x1, :lo12:counter]
    add x2, x2, #5
    str x2, [x1, :lo12:counter]
    adrp x3, digit
    add x3, x3, :lo12:digit
    add w4, w2, #48
    strb w4, [x3]
    mov x0, #1
    mov x1, x3
    mov x2, #2
    mov x8, #64               // write
    svc #0
    // адреса з таблиці (.quad мітка) і літерал
    adrp x5, table
    ldr x5, [x5, :lo12:table]
    mov x0, x5
    bl puts
    ldr x6, magic
    mov x7, #0x2a
    cmp x6, x7
    cset x0, ne               // код виходу 0, якщо літерал = 42
    adrp x9, al64             // .p2align 6 у .data вирівнює саму адресу
    add x9, x9, :lo12:al64
    and x9, x9, #63
    orr x0, x0, x9
    mov x8, #93               // exit
    svc #0

// puts(x0 = рядок з нулем у кінці)
puts:
    stp x29, x30, [sp, #-16]!
    mov x29, sp
    mov x1, x0
    mov x2, #0
2:
    ldrb w3, [x1, x2]
    cbz w3, 3f
    add x2, x2, #1
    b 2b
3:
    mov x0, #1
    mov x8, #64
    svc #0
    ldp x29, x30, [sp], #16
    ret

    .p2align 3
magic:
    .quad 42

    .section .rodata
msg:
    .asciz "Привіт, ARM64!\n"
other:
    .string "з таблиці\n"
    .data
    .p2align 3
counter:
    .quad 2
table:
    .quad other
digit:
    .byte 0, 10
    .p2align 6
al64:
    .quad 0
