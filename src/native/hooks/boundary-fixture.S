.text
.globl _FixtureBoundaryDispatch, _FixtureBoundaryCallerReturn, _FixtureBoundaryStock
.globl _FixtureBoundaryFirst, _FixtureBoundaryRepeat, _FixtureBoundaryLate
.globl _FixtureBoundaryR0, _FixtureBoundaryR1

/* uint32_t FixtureBoundaryDispatch(slot, receiver, viewport, mode) */
_FixtureBoundaryDispatch:
    pushl %ebp
    movl %esp, %ebp
    movl 8(%ebp), %eax
    movl 12(%ebp), %ecx
    pushl 20(%ebp)
    pushl 16(%ebp)
    call *(%eax)
_FixtureBoundaryCallerReturn:
    jnc .LboundaryBad
    leave
    ret
.LboundaryBad:
    xorl %eax, %eax
    leave
    ret

.macro BuildEye offset
    pushl $0
    leal \offset+4(%esp), %eax
    pushl %eax
    pushl 0x28(%esp)       /* stock viewport at original ESP+0x20 */
    pushl $0
    pushl $0
    leal 0x398(%esp), %eax /* stock header at original ESP+0x384 */
    pushl %eax
.endm

_FixtureBoundaryStock:
    pushl %ebp
    movl %esp, %ebp
    andl $-16, %esp
    pushl %ebx
    pushl %esi
    pushl %edi
    subl $0x3e8, %esp       /* match the pinned outer stack offsets */
    movl %ecx, 0x40(%esp)
    movl 8(%ebp), %eax
    movl %eax, 0x20(%esp)
    movl $0, 0x24(%esp)
    leal 0x3a0(%esp), %eax
    movl %eax, 0x384(%esp)
    movl $0, 0x388(%esp)
    movl $2, 0x38c(%esp)

    pushl 12(%ebp)
    leal 0x328(%esp), %eax
    pushl %eax
    leal 0x21c(%esp), %eax
    pushl %eax
    call _FixtureBoundaryInputs
    addl $12, %esp

    BuildEye 0x214
    call .LboundaryBuilder
_FixtureBoundaryR0:
    movl %eax, %esi
    subl $8, %esp
    pushl 12(%ebp)
    call _FixtureBoundaryBetween
    addl $12, %esp
    cmpl $1, 12(%ebp)
    je .Llate
    cmpl $3, 12(%ebp)
    jne .Lright
    incl 0x24(%esp)         /* different world iteration must not make a pair */
.Lright:
    BuildEye 0x324
    call .LboundaryBuilder
_FixtureBoundaryR1:
    testl %eax, %eax
    jz .LboundaryStockBad
.Llate:
    movl 0x20(%esp), %ecx
    movl _fixtureBoundaryGetter, %eax
    call *(%eax)
_FixtureBoundaryLate:
    cmpl $0xFEDCBA98, %eax
    jne .LboundaryStockBad
    cld
    pushl 12(%ebp)
    leal 0x328(%esp), %eax
    pushl %eax
    leal 0x21c(%esp), %eax
    pushl %eax
    call _FixtureBoundaryCheckInputs
    addl $12, %esp
    movl $0x3959B00B, %eax
    jmp .LboundaryStockExit
.LboundaryStockBad:
    xorl %eax, %eax
.LboundaryStockExit:
    movl %ebp, %edx
    andl $-16, %edx
    leal -12(%edx), %esp
    popl %edi
    popl %esi
    popl %ebx
    stc
    leave
    ret $8

.LboundaryBuilder:
    pushl %ebp
    movl %esp, %ebp
    andl $-16, %esp
    subl $0x304, %esp
    pushl %ebx
    pushl %esi              /* stock operand must be visible at aligned EBP-0x30c */
    pushl %edi
    pushl $0
    movl 0x14(%ebp), %ecx
    movl _fixtureBoundaryGetter, %eax
    call *(%eax)
_FixtureBoundaryFirst:
    cmpl $0xFEDCBA98, %eax
    jne .LboundaryBuilderBad
    pcmpeqd %xmm0, %xmm0
    movl 0x14(%ebp), %ecx
    movl _fixtureBoundaryGetter, %eax
    call *(%eax)
_FixtureBoundaryRepeat:
    cmpl $0xFEDCBA98, %eax
    jne .LboundaryBuilderBad
    pmovmskb %xmm0, %edx
    cmpl $0xffff, %edx
    jne .LboundaryBuilderBad
    movl 8(%ebp), %edx
    movl 4(%edx), %ecx
    leal 0x234(%ebp), %eax
    testl %ecx, %ecx
    jz .LboundaryConsume
    leal 0x344(%ebp), %eax
.LboundaryConsume:
    pushl %ecx
    pushl %eax
    pushl 0x18(%ebp)
    call _FixtureBoundaryConsume
    addl $12, %esp
    movl 8(%ebp), %edx
    movl 4(%edx), %ecx
    movl (%edx), %edi
#ifdef EIDOLON_WORLD
    imull $160, %ecx, %eax
    addl $_fixtureViews, %eax
#else
    leal 0x4000(,%ecx,4), %eax
#endif
    movl %eax, (%edi,%ecx,4)
    incl 4(%edx)
    jmp .LboundaryBuilderExit
.LboundaryBuilderBad:
    xorl %eax, %eax
.LboundaryBuilderExit:
    addl $4, %esp
    popl %edi
    popl %esi
    popl %ebx
    leave
    ret $24
