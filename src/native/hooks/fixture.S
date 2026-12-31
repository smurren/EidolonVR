.text
.globl _FixtureStock, _FixtureCall, _FixtureOuter, _FixtureOtherReturn
.globl _FixtureFirstReturn, _FixtureRepeatReturn, _FixtureR0Return, _FixtureR1Return

/* Same ABI as the game getter. Save independent evidence of the stock call. */
_FixtureStock:
    pushfl
    popl _stockFlags
    movl (%esp), %eax
    movl %eax, _stockReturn
    incl _stockCalls
    pushl _stockFlags
    popfl
    movl 0x5c(%ecx), %eax
    ret

/* int FixtureCall(slot, receiver, result) */
_FixtureCall:
    pushl %ebp
    movl %esp, %ebp
    pushl %ebx
    pushl %esi
    pushl %edi
    movl %esp, %ebx
    movl $0x11223344, %esi
    movl $0x55667788, %edi
    movl 8(%ebp), %eax
    movl 12(%ebp), %ecx
    movl $0x24682468, %edx
    stc
    call *(%eax)
_FixtureOtherReturn:
    jnc .Lbad
    cmpl %esp, %ebx
    jne .Lbad
    cmpl $0x11223344, %esi
    jne .Lbad
    cmpl $0x55667788, %edi
    jne .Lbad
    cmpl 12(%ebp), %ecx
    jne .Lbad
    cmpl $0x24682468, %edx
    jne .Lbad
    cmpl 16(%ebp), %eax
    jne .Lbad
    movl $1, %eax
    jmp .Ldone
.Lbad:
    xorl %eax, %eax
.Ldone:
    popl %edi
    popl %esi
    popl %ebx
    popl %ebp
    ret

/* Copy a stock operand to a correctly aligned caller local and save its address. */
.macro SelectOperand offset
    leal \offset(%esp), %edi
    movl %edi, 16(%esp)
    movl %edi, 20(%esp)
.endm

.macro StageOperand offset, matrix
    SelectOperand \offset
    movl $\matrix, %esi
    movl $16, %ecx
    rep movsl
.endm

/* void FixtureOuter(slot, receiver, path). S is ESP just before the builder call. */
_FixtureOuter:
    pushl %ebp
    movl %esp, %ebp
    pushl %esi
    pushl %edi
    andl $-16, %esp
    subl $0x40c, %esp
    stmxcsr 24(%esp)
    movl $0x3f80, 28(%esp) /* round down, to test preservation and isolated math */
    movl 12(%ebp), %ecx
    movl %ecx, 12(%esp)
    movl 8(%ebp), %eax
    movl %eax, (%esp)
    cmpl $1, 16(%ebp)
    je .Lright
    cmpl $2, 16(%ebp)
    je .Linvalid
    cmpl $3, 16(%ebp)
    je .Lstereo
    StageOperand 0x22c, _fixtureStockR0
.LcallLeft:
    ldmxcsr 28(%esp)
    call .Lbuilder
_FixtureR0Return:
    cmpl $3, 16(%ebp)
    jne .Lexit
    subl $4, %esp
    call _FixtureBetweenEyes
    addl $4, %esp
    SelectOperand 0x33c
    jmp .LcallRight
.Lright:
    StageOperand 0x33c, _fixtureStockR1
.LcallRight:
    ldmxcsr 28(%esp)
    call .Lbuilder
_FixtureR1Return:
    cmpl $3, 16(%ebp)
    jne .Lexit
    subl $4, %esp
    call _FixturePairEnd
    addl $4, %esp
    jmp .Lexit
.Lstereo:
    StageOperand 0x22c, _fixtureStockR0
    StageOperand 0x33c, _fixtureStockR1
    movl %esp, %eax
    subl $8, %esp
    pushl 12(%ebp)
    pushl %ebp
    pushl %eax
    call _FixturePairBegin
    addl $20, %esp
    SelectOperand 0x22c
    jmp .LcallLeft
.Linvalid:
    movl $0, 16(%esp)
    movl $0, 20(%esp)
    ldmxcsr 28(%esp)
    call .Lbuilder
.Lexit:
    ldmxcsr 24(%esp)
    leal -8(%ebp), %esp
    popl %edi
    popl %esi
    leave
    ret

.Lbuilder:
    pushl %ebp
    movl %esp, %ebp
    andl $-16, %esp
    movl 0x14(%ebp), %ecx
    movl 8(%ebp), %eax
    call *(%eax)
_FixtureFirstReturn:
    movl %eax, _fixtureFirstEax
    movl $0x12345678, %eax
    movd %eax, %xmm0
    movl 0x14(%ebp), %ecx
    movl 8(%ebp), %eax
    call *(%eax)
_FixtureRepeatReturn:
    movl %eax, _fixtureRepeatEax
    movd %xmm0, _fixtureXmm
    stmxcsr _fixtureMxcsr
    movl 0x18(%ebp), %eax
    movl 0x1c(%ebp), %edx
    cmpl %eax, %edx
    setne _fixturePointerChanged
    testl %eax, %eax
    jz .Lreturn
    /* Consume after the getter's original return, like the pinned builder. */
    movaps 0x00(%eax), %xmm0
    movaps 0x10(%eax), %xmm1
    movaps 0x20(%eax), %xmm2
    movaps 0x30(%eax), %xmm3
    movaps %xmm0, _fixtureConsumed
    movaps %xmm1, _fixtureConsumed+16
    movaps %xmm2, _fixtureConsumed+32
    movaps %xmm3, _fixtureConsumed+48
    movaps 0x00(%edx), %xmm0
    movaps 0x10(%edx), %xmm1
    movaps 0x20(%edx), %xmm2
    movaps 0x30(%edx), %xmm3
    movaps %xmm0, _fixtureSourceAfter
    movaps %xmm1, _fixtureSourceAfter+16
    movaps %xmm2, _fixtureSourceAfter+32
    movaps %xmm3, _fixtureSourceAfter+48
.Lreturn:
    leave
    ret
