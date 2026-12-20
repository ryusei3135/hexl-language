.text
.globl _start
_start:
	pushq %rbp
	movq %rsp, %rbp
	subq $48, %rsp
	movl $10, %r10d
	movl %r10d, %r8d
	movl $10, %r10d
	movl %r10d, %r9d
	movl $10, %r10d
	movl %r10d, %r8d
	movl $2, %r10d
	movl %r9d, -16(%rbp)
	movl %r10d, %r9d
	movl %r8d, %r10d
	imull %r9d, %r10d
	movl %r10d, %r8d
	movl -16(%rbp), %r10d
	addl %r8d, %r10d
	movl %r10d, %r9d
	movl %r9d, %eax
	leave
	ret
