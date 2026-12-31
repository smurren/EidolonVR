.text
.globl _OuterThunk, _OuterStockReturn, _ReadPairRecordsPreservingFp
#ifdef EIDOLON_WORLD
.set invocationBytes, 400
#else
.set invocationBytes, 272
#endif

.macro InvocationAddress
    movl %ebp, %eax
    andl $-16, %eax
    subl $invocationBytes, %eax
.endm

/* Receiver in ECX, two stock stack arguments, callee pops both. */
_OuterThunk:
    pushfl
    pushl %eax
    movl 8(%esp), %eax
    cmpl _outerCaller, %eax
    jne .LouterForward
    movl _outerArm, %eax
    testl %eax, %eax
    je .LouterForward
    cmpl $1, (%eax)
    jne .LouterForward
    popl %eax
    popfl

    pushl %ebp
    movl %esp, %ebp
    andl $-16, %esp
    subl $invocationBytes, %esp   /* Invocation, immediately above the stock arguments */
    pushfl
    pushal
    movl %esp, %ebx
    andl $-16, %esp
    subl $512, %esp
    fxsave (%esp)
    cld
    subl $4, %esp
    pushl 8(%ebp)
    pushl 24(%ebx)          /* saved ECX */
    InvocationAddress
    pushl %eax
    call _BeginOuter
    addl $16, %esp
    fxrstor (%esp)
    movl %ebx, %esp
    popal
    popfl

    pushl 12(%ebp)
    pushl 8(%ebp)
    call *_outerOriginal
_OuterStockReturn:
    pushfl
    pushal
    movl %esp, %ebx
    andl $-16, %esp
    subl $512, %esp
    fxsave (%esp)
    cld
    subl $12, %esp
    InvocationAddress
    pushl %eax
    call _EndOuter
    addl $16, %esp
    fxrstor (%esp)
    movl %ebx, %esp
    popal
    popfl
    leave
    ret $8

.LouterForward:
    popl %eax
    popfl
    jmp *_outerOriginal

/* Win32 and memory-copy helpers must preserve the live getter's FP/SIMD state. */
.macro GuardThreeArgs entry, target
\entry:
    pushl %ebp
    movl %esp, %ebp
    andl $-16, %esp
    subl $512, %esp
    fxsave (%esp)
    subl $4, %esp
    pushl 16(%ebp)
    pushl 12(%ebp)
    pushl 8(%ebp)
    call \target
    addl $16, %esp
    fxrstor (%esp)
    leave
    ret
.endm
GuardThreeArgs _ReadPairRecordsPreservingFp, _ReadPairRecords
#ifdef EIDOLON_WORLD
.globl _RememberViewsPreservingFp
GuardThreeArgs _RememberViewsPreservingFp, _RememberViews
#endif

#ifdef EIDOLON_GAMEPLAY
.globl _WorldTickThunk
/* Receiver in ECX, two stack arguments, callee pops both. */
.macro ObserveWorldTick target
    pushfl
    pushal
    movl %esp, %ebx
    andl $-16, %esp
    subl $512, %esp
    fxsave (%esp)
    cld
    subl $12, %esp
    pushl -4(%ebp)
    call \target
    addl $16, %esp
    fxrstor (%esp)
    movl %ebx, %esp
    popal
    popfl
.endm
_WorldTickThunk:
    pushl %ebp
    movl %esp, %ebp
    pushl %ecx
    ObserveWorldTick _BeginWorldTick
    pushl 12(%ebp)
    pushl 8(%ebp)
    call *_worldTickOriginal
    ObserveWorldTick _EndWorldTick
    leave
    ret $8
#endif
