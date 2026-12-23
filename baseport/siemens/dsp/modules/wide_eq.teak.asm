#define ROM_INIT_LEFT 0xCB54
#define ROM_BIQUAD    0xCB82
#define COEFFICIENTS  0xED80
#define LEFT_HISTORY  0x5C25
#define RIGHT_HISTORY 0x5BFC
#define INPUT_WORD    0x5C2D
#define OUTPUT_WORD   0x5C2E

segment p 0x1A60

install:
	mov     process, a0l
	mov     a0l, [r4]

configure:
	mov     RIGHT_HISTORY, r4
	clr     a0
	rep     #7
	mov     a0l, [r4++]
	br      ROM_INIT_LEFT

process:
	mov     a1l, r5
	mov     INPUT_WORD, r2
	mov     OUTPUT_WORD, r3
	load    #-3, stepi

frame:
	mov     [r0], a0h
	mov     LEFT_HISTORY, r1
	mov     COEFFICIENTS, r4
	call    ROM_BIQUAD
	call    ROM_BIQUAD
	mov     a0h, [r0++]

	mov     [r0], a0h
	mov     RIGHT_HISTORY, r1
	mov     COEFFICIENTS, r4
	call    ROM_BIQUAD
	call    ROM_BIQUAD
	mov     a0h, [r0++]
	modr    [r5--]
	brr     frame, nr
	load    #1, stepi
	ret
