/* x86 member getter uses ECX, takes no stack arguments, and returns in EAX. */
.text
.globl _GetterThunk
_GetterThunk:
    pushfl
    cmpl $0, _getterEnabled
    je 1f
    pushal
    movl %esp, %ebx
    andl $-16, %esp
    leal 36(%ebx), %eax
    pushl %eax             /* original ESP */
    pushl 24(%ebx)         /* original ECX */
    pushl 8(%ebx)          /* original EBP */
    pushl 36(%ebx)         /* immediate return address */
    cld
    call _RecordGetter
    movl %ebx, %esp
    popal
1:  popfl
    jmp *_getterOriginal
