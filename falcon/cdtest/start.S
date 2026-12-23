	.text
	.globl _start
_start:	move.l 4(%sp),%a0          | basepage
	lea    stack_top(%pc),%sp
	move.l #0x20000,-(%sp)        | Mshrink: 128 KB
	move.l %a0,-(%sp)
	clr.w  -(%sp)
	move.w #0x4a,-(%sp)
	trap   #1
	lea    12(%sp),%sp
	bsr    start_c
	clr.w  -(%sp)
	trap   #1
	.bss
	.space 8192
stack_top:
