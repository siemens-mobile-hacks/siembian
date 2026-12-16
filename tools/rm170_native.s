.syntax unified
.cpu arm926ej-s
.thumb
.text
.global init_mixer, add_mixer, close_peer, select_rate, common_rate, open_result, check_slot, check_rate

.global start_error, wait_open, pcm_capabilities

.equ START_OBSERVER, 32
.equ LINK_STATE, 76
.equ STOPPED, 1
.equ SET_STOPPED, 0xf83b0e09
.equ WAIT_REPLY, 0xf83b09a9
.equ FREE_SLOT, 0xf8406d51
.equ FACTORY_LEAVE, 0xf83b0b8d
.equ PEER, 84
.equ RATE_FLOAT, 88
.equ RATE_CODE, 92
.equ SERVER_MIXER, 72
.equ SERVER_LINK, 76
.equ MIXER_SERVER, 60
.equ STREAM, 24
.equ CALLER_R4, 52
.equ CALLER_LR, 68
.equ COMMON_RETURN, 0xf83b7985
.equ CONNECT_LINK, 0xf83b79ad
.equ CLOSE_LINK, 0xf83b7a2f
.equ CLIENTS, 48
.equ OTHER_USERS, 40
.equ MIXER_INIT, 0xf83b7765
.equ NEW_MIXER_CALL, 0xf83b3801
.equ BIND_ENGINE, 0xf83bf889
.equ ADD_CLIENT, 0xf83b7d97
.equ RETRY_OPEN, 0xf83b7971
.equ RELEASE_ROUTE, 0xf83b7a39
.equ OPEN_ERROR, 32
.equ SESSION, 88
.equ PORT_OUT, 100
.equ LINK_OUT, 104
.equ OTHER_SLOTS, 0xf83b0ae3
.equ INVALID_RATE, 0xf8406d3b

.equ DEV_SOUND_CAPABILITIES, 0xf82177cd
.equ SOUND_GROUP, 6
.equ SPEAKER_RATE_HZ, 0x80
.equ NATIVE_RATES, 0x2a

.global pcm_rate, pcm_request, pcm_first_buffer, pcm_next_buffer
.equ SOURCE_HZ, 76
.equ SOURCE_CHANNELS, 80
.equ TARGET_RATE, 96
.equ TARGET_CHANNELS, 104
.equ CONVERT, 112
.equ TARGET_HZ, 116
.equ REQUEST_SIZE, 32
.equ NEXT_CONFIG, 0xf8b4fd93
.equ REQUEST_CALLBACK, 0xf8b4fea5
.equ NEW_BUFFER, 0xf8b500cc
.equ LEAVE, 0xf8b5000c

pcm_rate:
	cmp r0, #0
	bge rate_selected
	ldr r1, [sp, #100]
	cmp r1, #NATIVE_RATES
	bne unsupported
	ldr r1, [r4, #SOURCE_HZ]
	ldr r2, =8000
	cmp r1, r2
	bne unsupported
	ldr r1, [r4, #SOURCE_CHANNELS]
	ldr r2, [r4, #TARGET_CHANNELS]
	cmp r1, r2
	bne unsupported
	movs r1, #2
	str r1, [r4, #TARGET_RATE]
	ldr r1, =11025
	str r1, [r4, #TARGET_HZ]
rate_selected:
	ldr r3, =NEXT_CONFIG
	bx r3
unsupported:
	ldr r3, =NEXT_CONFIG
	mov lr, r3
	movs r0, r7
	ldr r3, =LEAVE
	bx r3

pcm_request:
	movs r7, r0
	ldr r0, [r5, #CONVERT]
	cmp r0, #0
	beq request
	ldr r0, [r5, #SOURCE_HZ]
	ldr r1, [r5, #TARGET_HZ]
	cmp r0, r1
	bhs request
	@ 8000 to 11025 expands PCM in the same DevSound buffer. Request half, aligned to stereo frames.
	ldr r0, [r6, #REQUEST_SIZE]
	lsrs r0, r0, #3
	lsls r0, r0, #2
	str r0, [r6, #REQUEST_SIZE]
request:
	ldr r0, [r5, #36]
	ldr r1, [r0]
	ldr r2, [r1, #24]
	ldr r3, =REQUEST_CALLBACK
	bx r3

pcm_first_buffer:
	ldr r3, =0xf8b4f7ff
	b pcm_buffer
pcm_next_buffer:
	ldr r3, =0xf8b4f8bf
pcm_buffer:
	mov lr, r3
	ldr r1, [r0]
	lsls r1, r1, #4
	lsrs r1, r1, #4
	ldr r2, [r4, #SOURCE_HZ]
	ldr r3, [r4, #TARGET_HZ]
	cmp r2, r3
	bhs allocate
	lsls r1, r1, #1
	ldr r2, [r0, #4]
	cmp r1, r2
	bls allocate
	movs r0, #8
	mvns r0, r0
	ldr r3, =LEAVE
	bx r3
allocate:
	movs r0, r1
	ldr r3, =NEW_BUFFER
	bx r3
.ltorg

.thumb_func
pcm_capabilities:
	push {r3, r4, r5, lr}
	movs r4, r0
	ldr r3, =DEV_SOUND_CAPABILITIES
	blx r3
	movs r0, #SOUND_GROUP
	movs r1, #SPEAKER_RATE_HZ
	movs r2, #0
	movs r3, #0
	ldr r5, =HAL_FUNCTION
	blx r5
	ldr r1, =44100
	cmp r0, r1
	bne keep_rates
	ldr r0, [r4]
	movs r1, #NATIVE_RATES
	ands r0, r1
	str r0, [r4]
keep_rates:
	movs r0, r4
	pop {r3, r4, r5, pc}

start_error:
	ldr r0, [r5, #START_OBSERVER]
	cmp r0, #0
	beq no_observer
	ldr r1, [r0]
	bx lr
no_observer:
	ldr r3, =SET_STOPPED
	bx r3

wait_open:
	push {r4, lr}
	ldr r3, =WAIT_REPLY
	blx r3
	ldr r0, [r7, #LINK_STATE]
	cmp r0, #STOPPED
	bne opened
	movs r0, r7
	ldr r3, =FREE_SLOT
	blx r3
	movs r0, #17
	mvns r0, r0
	pop {r2, r3}
	ldr r3, =FACTORY_LEAVE
	bx r3
opened:
	pop {r4, pc}

init_mixer:
	movs r2, #0
	str r2, [r0, #PEER]
	ldr r2, [r1, #SERVER_MIXER]
	cmp r2, #0
	bne native
	movs r2, #64
	ldr r3, =0x473b8000
	b initialize

native:
	movs r2, #32
	ldr r3, =0x472c4400

initialize:
	str r2, [r0, #RATE_CODE]
	str r3, [r0, #RATE_FLOAT]
	ldr r3, =MIXER_INIT
	bx r3

add_mixer:
	ldr r1, [r4, #SERVER_MIXER]
	cmp r1, #0
	bne pair
	str r0, [r4, #SERVER_MIXER]
	movs r0, r4
	ldr r3, =NEW_MIXER_CALL
	bx r3

pair:
	str r0, [r1, #PEER]
	str r1, [r0, #PEER]
	str r1, [r4, #SERVER_LINK]
	bx lr

close_peer:
	push {r4, lr}
	movs r4, r0
	ldr r0, [r4, #PEER]
	cmp r0, #0
	beq done
	ldr r1, [r0]
	ldr r1, [r1, #4]
	blx r1

done:
	movs r0, r4
	ldr r1, [r0]
	ldr r1, [r1, #4]
	pop {r4, pc}

select_rate:
	ldr r3, [r0, #CLIENTS]
	cmp r3, #0
	bne original
	ldr r3, [r0, #OTHER_USERS]
	cmp r3, #0
	bne original
	ldr r3, [r1]
	cmp r3, #32
	bne standard
	ldr r3, [r1, #4]
	cmp r3, #2
	bne standard
	ldr r3, [sp, #STREAM]
	ldr r3, [r3, #88]
	push {r4}
	ldr r4, =0x33504d20
	cmp r3, r4
	pop {r4}
	bne standard
	ldr r3, [r0, #RATE_CODE]
	cmp r3, #32
	beq original
	b switch

standard:
	ldr r3, [r0, #RATE_CODE]
	cmp r3, #64
	beq original
switch:
	ldr r0, [r0, #PEER]

original:
	ldr r3, =ADD_CLIENT
	bx r3

open_result:
	ldr r0, [sp, #OPEN_ERROR]
	cmp r0, #0
	bne failed
	movs r0, r4
	adds r0, #16
	ldr r1, [r4, #12]
	ldr r3, =BIND_ENGINE
	blx r3
	cmp r0, #0
	bne close
	ldr r3, [r4, #MIXER_SERVER]
	str r4, [r3, #SERVER_MIXER]
	str r4, [r3, #SERVER_LINK]
	ldr r3, =CONNECT_LINK
	bx r3

close:
	movs r0, #0
	str r0, [r4, #CLIENTS]
	ldr r3, =CLOSE_LINK
	bx r3

failed:
	movs r0, #0
	str r0, [r4, #CLIENTS]
	ldr r1, [r4, #RATE_CODE]
	cmp r1, #32
	bne release
	ldr r4, [r4, #PEER]
	str r0, [r4, #52]
	str r0, [r4, #56]
	movs r1, r4
	adds r1, #52
	str r1, [sp, #LINK_OUT]
	adds r1, #4
	str r1, [sp, #PORT_OUT]
	movs r1, r4
	adds r1, #16
	str r1, [sp, #SESSION]
	movs r1, #1
	str r1, [r4, #CLIENTS]
	ldr r3, =RETRY_OPEN
	bx r3

release:
	ldr r3, =RELEASE_ROUTE
	bx r3

common_rate:
	ldr r1, [sp, #CALLER_LR]
	ldr r3, =COMMON_RETURN
	cmp r1, r3
	bne current
	ldr r1, [sp, #CALLER_R4]
	b rate
current:
	ldr r1, [r4, #SERVER_MIXER]
rate:
	ldr r1, [r1, #RATE_CODE]
	add r0, sp, #12
	bx lr

check_slot:
	cmp r0, #64
	beq ok
	cmp r0, #32
	beq ok
	ldr r3, =OTHER_SLOTS
	bx r3

check_rate:
	cmp r0, #64
	beq ok
	cmp r0, #32
	beq ok
	ldr r3, =INVALID_RATE
	bx r3

ok:
	bx lr
.ltorg
