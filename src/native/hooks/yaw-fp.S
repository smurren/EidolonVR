.text
.globl _ComputeR1YawPreservingFp
.globl _ComputeStereoYawPreservingFp
_ComputeR1YawPreservingFp:
    pushl %ebp
    movl %esp, %ebp
    andl $-16, %esp
    subl $528, %esp
    fxsave (%esp)
    movl $0x1f80, 512(%esp)
    ldmxcsr 512(%esp)
    subl $8, %esp
    pushl 12(%ebp)
    pushl 8(%ebp)
    call _ComputeR1Yaw
    addl $16, %esp
    fxrstor (%esp)
    leave
    ret

_ComputeStereoYawPreservingFp:
    pushl %ebp
    movl %esp, %ebp
    andl $-16, %esp
    subl $528, %esp
    fxsave (%esp)
    movl $0x1f80, 512(%esp)
    ldmxcsr 512(%esp)
    pushl 20(%ebp)
    pushl 16(%ebp)
    pushl 12(%ebp)
    pushl 8(%ebp)
    call _ComputeStereoYaw
    addl $16, %esp
    fxrstor (%esp)
    leave
    ret
