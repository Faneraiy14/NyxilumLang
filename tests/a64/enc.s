// enc.s - форми інструкцій AArch64 для tests/a64/asm_check.sh: кожне слово - як у aarch64-linux-gnu-as
    .text
_start:
    mov x0, #0
    mov x1, #65535
    mov x2, #0x10000
    mov x3, #0xffff00000000
    mov x4, #-1
    mov x5, #-2
    mov w6, #-1
    mov w7, #0x12340000
    mov x8, #0x5555555555555555
    mov w9, #0xff00ff
    mov x10, x11
    mov w12, w13
    mov sp, x29
    mov x29, sp
    movz x0, #1, lsl #16
    movk x0, #0xbeef, lsl #48
    movk w1, #7
    movn x2, #3
    add x0, x1, x2
    add w0, w1, w2
    add x0, x1, #4095
    add x0, x1, #1, lsl #12
    add x0, x1, #0x5000
    add sp, sp, #32
    sub sp, sp, #16
    add x0, sp, x1
    add x0, x1, x2, lsl #3
    sub x3, x4, x5, asr #2
    subs x0, x1, #1
    adds w0, w1, w2
    add x0, x1, #-8
    cmp x0, #0
    cmp x1, x2
    cmp w1, w2
    cmn x0, #5
    neg x0, x1
    neg x0, x1, lsl #2
    negs x3, x4, asr #7
    negs w2, w3
    and x0, x1, x2
    orr x0, x1, x2, lsl #4
    eor w0, w1, w2
    ands x0, x1, x2
    bic x0, x1, x2
    orn x0, x1, x2
    mvn x0, x1
    mvn x0, x1, lsl #3
    mov sp, #0xff0
    add x0, sp, x2, lsl #4
    ldr w0, [sp, x1]
    str xzr, [x0]
    add x0, x1, xzr
    tst x0, x1
    and x0, x1, #0xff
    orr w0, w1, #1
    eor x0, x1, #0xfffffffffffffff0
    tst w0, #0x80000000
    and x0, x1, #0x0f0f0f0f0f0f0f0f
    mul x0, x1, x2
    madd x0, x1, x2, x3
    msub x0, x1, x2, x3
    smulh x0, x1, x2
    umulh x0, x1, x2
    sdiv x0, x1, x2
    udiv w0, w1, w2
    lsl x0, x1, x2
    lsr x0, x1, x2
    asr w0, w1, w2
    ror x0, x1, x2
    lsl x0, x1, #3
    lsr x0, x1, #63
    asr x0, x1, #1
    lsl w0, w1, #31
    lsr w0, w1, #5
    asr w0, w1, #31
    ror x0, x1, #8
    sxtb x0, w1
    sxth x0, w1
    sxtw x0, w1
    sxtb w0, w1
    uxtb w0, w1
    uxth w0, w1
    ubfx x0, x1, #4, #8
    sbfx w0, w1, #0, #16
    csel x0, x1, x2, eq
    csinc x0, x1, x2, lt
    csneg w0, w1, w2, ge
    cset x0, ne
    cset w0, hi
    csetm x0, lo
    ldr x0, [x1]
    ldr x0, [x1, #8]
    ldr x0, [x1, #32760]
    ldr w0, [x1, #4]
    ldrh w0, [x1, #2]
    ldrb w0, [x1, #1]
    ldrsw x0, [x1, #4]
    ldrsh x0, [x1]
    ldrsh w0, [x1]
    ldrsb x0, [x1]
    ldrsb w0, [x1, #3]
    str x0, [sp, #16]
    str w0, [x1]
    strh w0, [x1, #6]
    strb w0, [x1, #4095]
    ldr x0, [x1, #-8]
    str x0, [x29, #-16]
    ldr x0, [x1, #3]
    ldur x0, [x1, #8]
    stur w0, [x1, #-4]
    ldr x0, [sp, #-16]!
    str x0, [sp, #-16]!
    ldr x0, [sp], #16
    str w1, [x2], #-4
    ldr x0, [x1, x2]
    ldr x0, [x1, x2, lsl #3]
    ldr w0, [x1, x2, lsl #2]
    ldrb w0, [x1, x2]
    strh w0, [x1, x2, lsl #1]
    ldr x0, [x1, w2, sxtw]
    ldr x0, [x1, w2, sxtw #3]
    ldr d0, [x1]
    str d1, [x2, #8]
    ldr s0, [x1, #4]
    str s2, [sp, #-4]!
    ldr d3, [x1, x2, lsl #3]
    stp x29, x30, [sp, #-16]!
    ldp x29, x30, [sp], #16
    stp x0, x1, [sp, #16]
    ldp x2, x3, [x4]
    stp w0, w1, [sp, #8]
    stp d8, d9, [sp, #-32]!
    ldp d8, d9, [sp], #32
    ldxr x0, [x1]
    ldxr w0, [x1]
    stxr w2, x0, [x1]
    stlxr w3, w0, [x1]
    ldaxr x0, [x2]
    ldaxrb w16, [x2]
    stlxrb w15, w1, [x2]
    ldaxrh w4, [x9]
    stlxrh w15, w7, [sp]
    ldar x0, [x1]
    stlr w0, [x1]
    dmb ish
    dmb sy
    dsb sy
    isb
    nop
    svc #0
    svc 1
    svc 0xffff
    brk 4660
    mov x0, #010
    add x0, x1, #010
    ldr x0, [x1, #010]
    add x0, x1, x2 ; add x1, x2, x3
    nop ;; nop ; // коментар; не речення
    lsl x0, x1, 3
    ubfx x0, x1, 3, 4
    brk #1
    hlt #0x2a
    mrs x0, tpidr_el0
    mrs x16, cntvct_el0
    mrs x3, cntfrq_el0
    msr tpidr_el0, x1
    br x16
    blr x17
    ret
    ret x1
    fmov d0, d1
    fmov s0, s1
    fmov d0, x1
    fmov x0, d1
    fmov s0, w1
    fmov w0, s1
    fadd d0, d1, d2
    fsub s0, s1, s2
    fmul d0, d1, d2
    fdiv d0, d1, d2
    fmax d0, d1, d2
    fmin s0, s1, s2
    fneg d0, d1
    fabs d0, d1
    fsqrt d0, d1
    frintn d0, d1
    frintp d0, d1
    frintm d0, d1
    frintz s0, s1
    frinta d0, d1
    fcmp d0, d1
    fcmp s0, #0
    fcmpe d0, d1
    scvtf d0, x1
    scvtf d0, w1
    scvtf s0, x1
    ucvtf d0, x1
    fcvtzs x0, d1
    fcvtzs w0, d1
    fcvtzs x0, s1
    fcvtzu x0, d1
    fcvtms x0, d1
    fcvtps x0, d1
    fcvtas x0, d1
    fcvtns x0, d1
    fcvt s0, d1
    fcvt d0, s1
back:
    b back
    bl fwd
    b.eq back
    b.ne fwd
    b.lt back
    b.ge fwd
    b.hi fwd
    b.ls back
    b.hs fwd
    b.lo fwd
    cbz x0, back
    cbnz w1, fwd
    tbz x0, #3, back
    tbnz x1, #40, fwd
    adr x0, back
    adr x1, fwd
    ldr x2, lit
    ldr w3, lit
    ldr d4, lit
1:
    b 1b
    b 2f
2:
    nop
    .p2align 4
fwd:
    nop
lit:
    .quad 0x1122334455667788

    .data
d0:
    .byte 1
    .p2align 4, 0xff
    .ascii "\x41\101\t\"q\\", "z"
    .asciz "a\0b"
    .ascii "a;b//c"
    .byte 010, -010, 0x7f
    .word 010
    .space 3, 7
    .zero 2
    .p2align 3
    .hword 0x1234
    .word 0x89abcdef
    .xword -2
