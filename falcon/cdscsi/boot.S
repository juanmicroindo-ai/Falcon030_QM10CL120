| CDSCSI.BOS - BOS driver entry points (MetaDOS/BetaDOS). Parameters at 4(sp), passed to C as 32-bit integers.
	.text
	.globl _start
_start:	lea	devinit(%pc),%a0
	lea	pinit(%pc),%a1
	move.l	%a0,(%a1)
	move.l	%a1,%d0               | pointer to the pointer to the init function
	rts
pinit:	.long	0
devinit: movem.l %d2-%d7/%a2-%a6,-(%sp)      | D0 = letter, D1 = channel (SCSI ID)
	moveq	#0,%d2
	move.w	%d1,%d2
	move.l	%d2,-(%sp)
	moveq	#0,%d2
	move.w	%d0,%d2
	move.l	%d2,-(%sp)
	bsr	bos_init
	addq.l	#8,%sp
	movem.l	(%sp)+,%d2-%d7/%a2-%a6
	rts
	.globl f_open,f_close,f_read,f_write,f_seek,f_status,f_ioctl,f_none
f_open:	move.l	4(%sp),%a0
	lea	name(%pc),%a1
	move.l	%a1,(%a0)+
	clr.l	(%a0)+
	clr.l	(%a0)+
	clr.l	(%a0)+
f_close: moveq	#0,%d0
	rts
f_read:	moveq	#0,%d0
	move.w	12(%sp),%d0
	move.l	%d0,-(%sp)
	move.l	12(%sp),-(%sp)
	move.l	12(%sp),-(%sp)
	bsr	bos_read
	lea	12(%sp),%sp
	rts
f_write: moveq	#-13,%d0
	rts
f_seek:	moveq	#0,%d0
	rts
f_status: move.l 4(%sp),-(%sp)
	bsr	bos_status
	addq.l	#4,%sp
	rts
f_ioctl: cmp.l	#0x4643544C,4(%sp)            | 'FCTL'
	bne.w	f_none
	cmp.w	#0x4300,8(%sp)                | start of the last session: 0
	bne.w	f_none
	move.l	10(%sp),%a0
	clr.l	(%a0)
	moveq	#0,%d0
	rts
f_none:	moveq	#-32,%d0
	rts
