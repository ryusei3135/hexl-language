.text
.globl _start
_start:
	pushq %rbp
	movq %rsp, %rbp
	subq $48, %rsp
	movl $10, -8(%rbp)
	movl $10, -16(%rbp)
	movl $10, -24(%rbp)
	movl $2, -32(%rbp)
	movl -24(%rbp), %eax
	imull -32(%rbp), %eax
	movl %eax, -40(%rbp)
	movl -16(%rbp), %eax
	addl -40(%rbp), %eax
	movl %eax, -48(%rbp)
	movl -48(%rbp), %eax
	leave
	ret
