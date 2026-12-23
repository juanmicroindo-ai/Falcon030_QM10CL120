	.text
	.org 0
	.long 0x00008000, 0x00E00100
	.org 0x100
start:	move.w #0x2700,%sr
	move.l #0x0011,%d0
	movec %d0,%cacr
	move.w #0x1000,0x2000.w
	move.l #400000,%d0          | wait until the FPU is present (heartbeat)
w:	tst.w 0x2002.w
	jeq w
	move.l #0x3111,%d0
	movec %d0,%cacr
	fmove.l #0,%fpcr
	fmove.l #3,%fp1
	fmove.l #7,%fp0
	fnop
	lea 0x3000.w,%a4
	.macro mk n
	fnop
	move.w #\n,0x2000.w
	.endm
	mk 1
	moveq #3,%d7
1:
	fadd.x %fp1,%fp0
	fadd.x %fp1,%fp0
	fadd.x %fp1,%fp0
	fadd.x %fp1,%fp0
	fadd.x %fp1,%fp0
	fadd.x %fp1,%fp0
	fadd.x %fp1,%fp0
	fadd.x %fp1,%fp0
	fadd.x %fp1,%fp0
	fadd.x %fp1,%fp0
	dbra %d7,1b
	mk 2
	moveq #3,%d7
1:
	fmove.l %d7,%fp0
	fmove.l %d7,%fp0
	fmove.l %d7,%fp0
	fmove.l %d7,%fp0
	fmove.l %d7,%fp0
	fmove.l %d7,%fp0
	fmove.l %d7,%fp0
	fmove.l %d7,%fp0
	fmove.l %d7,%fp0
	fmove.l %d7,%fp0
	dbra %d7,1b
	mk 3
	moveq #3,%d7
1:
	fmove.x %fp0,(%a4)
	fmove.x %fp0,(%a4)
	fmove.x %fp0,(%a4)
	fmove.x %fp0,(%a4)
	fmove.x %fp0,(%a4)
	fmove.x %fp0,(%a4)
	fmove.x %fp0,(%a4)
	fmove.x %fp0,(%a4)
	fmove.x %fp0,(%a4)
	fmove.x %fp0,(%a4)
	dbra %d7,1b
	mk 4
	moveq #3,%d7
1:
	fmove.l %fp1,%d0
	fmove.l %fp1,%d0
	fmove.l %fp1,%d0
	fmove.l %fp1,%d0
	fmove.l %fp1,%d0
	fmove.l %fp1,%d0
	fmove.l %fp1,%d0
	fmove.l %fp1,%d0
	fmove.l %fp1,%d0
	fmove.l %fp1,%d0
	dbra %d7,1b
	move.l %d0,0x2010.w
	mk 5
	moveq #3,%d7
1:
	fmul.d (%a4),%fp0
	fmul.d (%a4),%fp0
	fmul.d (%a4),%fp0
	fmul.d (%a4),%fp0
	fmul.d (%a4),%fp0
	fmul.d (%a4),%fp0
	fmul.d (%a4),%fp0
	fmul.d (%a4),%fp0
	fmul.d (%a4),%fp0
	fmul.d (%a4),%fp0
	dbra %d7,1b
	mk 6
	moveq #3,%d7
1:
	fnop
	fnop
	fnop
	fnop
	fnop
	fnop
	fnop
	fnop
	fnop
	fnop
	dbra %d7,1b
	mk 7
e:	jra e
