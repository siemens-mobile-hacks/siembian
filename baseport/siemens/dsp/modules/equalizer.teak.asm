#define BP 0xED80
#define LP 0x5C25
#define GAINS 0x5BFC
#define ENABLED 0x5C01

segment p 0x1B00

install:
	br      initialize
	nop
configure:
	mov     GAINS, r1
	mov     6, r5
copy:
	mov     [r0++], a0l
	mov     a0l, [r1++]
	modr    [r5--]
	brr     copy, nr
	mov     [ENABLED], a0
	ret     neq
	br      reset

initialize:
	mov     process48, a0l
	mov     [r0++], a1
	br      selected, eq
	mov     process44, a0l
	sub     1, a1
	br      selected, eq
	mov     media48, a0l
	sub     1, a1
	br      selected, eq
	mov     media44, a0l
selected:
	mov     a0l, [r4]
	call    reset
	br      configure
reset:
	clr     a0
	mov     BP, r1
	rep     #9
	mov     a0l, [r1++]
	mov     LP, r1
	rep     #9
	mov     a0l, [r1++]
	ret

// Q14 state-variable filter. Products are doubled by the chain runner.
// Keep x and lp separate so the difference cannot overflow a signed word.
#define BAND(C1,C2,C3) \
	mov [r3], a0; br active##C1, neq; \
	mov a0l, [r1++]; mov a0l, [r2++]; modr [r3++]; br next##C1; \
	active##C1: mov C1, y0; mpy y0, [r1], a0; mov p*, a0; \
	mov C2, y0; mpy y0, [r0], a0; add p*, a0; \
	mpy y0, [r2], a0; sub p*, a0; \
	mpy y0, [r1], a1; mov p*, a1; \
	mov C3, y0; mpy y0, [r0], a1; add p*, a1; \
	mpy y0, [r2], a1; sub p*, a1; \
	add 8192, a1; shfi a1, a1, #-14; add [r2], a1; \
	shfi a1, a1, #16; lim a1, a1; mov a1h, [r2++]; \
	add 16384, a0; shfi a0, a0, #-15; call accumulate; next##C1:

// The rounded band pass can need 17 bits. Multiply its signed high
// 16 bits and restore the low bit before shifting the Q12 product.
accumulate:
	shfi    a0, a1, #-1
	mov     a1l, y0
	mpy     y0, [r3], a1
	mov     p*, a1
	tstb    a0l, 0
	br      even, neq
	add     [r3], a1
even:
	modr    [r3++]
	shl     a0
	sub     [r1], a0
	shfi    a0, a0, #16
	lim     a0, a0
	mov     a0h, [r1++]
	shfi    a1, a1, #-12
	mov     b0, a0
	add     a1, a0
	mov     a0, b0
	ret

media48:
	mov     mediaBands48, r4
	br      process
media44:
	mov     mediaBands44, r4
	br      process
process48:
	mov     bands48, r4
	br      process
process44:
	mov     bands44, r4
process:
	mov     [ENABLED], a0
	ret     eq
	mov     a1l, r5
frame:
	mov     BP, r1
	mov     LP, r2
	call    sample
	call    sample
	modr    [r5--]
	brr     frame, nr
	ret
sample:
	mov     [r0], a0
	mov     a0, b0
	mov     GAINS, r3
	mov     r4, a0l
	calla   a0l
	mov     b0, a0
	shfi    a0, a0, #16
	lim     a0, a0
	mov     a0h, [r0++]
	ret

bands48:
	BAND(16320, 64, 0)
	BAND(16137, 243, 4)
	BAND(15410, 919, 55)
	BAND(12625, 3031, 728)
	BAND(4094, 5336, 6954)
	ret
bands44:
	BAND(16314, 70, 0)
	BAND(16116, 264, 4)
	BAND(15325, 995, 65)
	BAND(12310, 3228, 846)
	BAND(3313, 5129, 7942)
	ret
mediaBands48:
	BAND(16277, 107, 1)
	BAND(15902, 468, 14)
	BAND(15208, 1097, 79)
	BAND(13741, 2269, 375)
	BAND(8575, 4951, 2858)
	ret
mediaBands44:
	BAND(16267, 116, 1)
	BAND(15859, 509, 16)
	BAND(15105, 1186, 93)
	BAND(13514, 2432, 438)
	BAND(7986, 5118, 3280)
	ret
