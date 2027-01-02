        section .text,code
        xref    _seek_byte,_seek_text
        xdef    _start

_start:
        moveq   #0,d4
        lea     sample(pc),a3
.align:
        moveq   #0,d3
.size:
        move.l  a3,a0
        lea     (a3,d3.w),a1
        moveq   #':',d0
        moveq   #0,d1
        move.l  a1,d5
        cmpi.w  #9,d3
        bls.s   .exact
        move.l  a3,d5
        addi.l  #9,d5
.exact:
        jsr     _seek_byte
        cmp.l   d5,d0
        bne     .fail

        move.l  a3,a0
        lea     (a3,d3.w),a1
        moveq   #'a',d0
        moveq   #32,d1
        move.l  a1,d5
        cmpi.w  #6,d3
        bls.s   .fold
        move.l  a3,d5
        addq.l  #6,d5
.fold:
        jsr     _seek_byte
        cmp.l   d5,d0
        bne     .fail
        addq.w  #1,d3
        cmpi.w  #32,d3
        bls     .size
        addq.w  #1,d4
        cmpi.w  #1,d4
        bhi.s   .large
        lea     unaligned(pc),a3
        bra     .align
.large:
        lea     sizes(pc),a4
.span:
        move.l  (a4)+,d4
        bmi     .text
        lea     finish,a3
        suba.l  d4,a3
        move.l  a3,a0
        lea     finish,a1
        move.l  a1,d5
        moveq   #'z',d0
        moveq   #32,d1
        jsr     _seek_byte
        cmp.l   d5,d0
        bne     .fail
        move.l  a3,a0
        lea     finish+2,a1
        moveq   #':',d0
        moveq   #0,d1
        jsr     _seek_byte
        cmp.l   d5,d0
        bne     .fail
        move.l  a3,a0
        lea     finish+2,a1
        moveq   #'z',d0
        moveq   #32,d1
        jsr     _seek_byte
        addq.l  #1,d5
        cmp.l   d5,d0
        beq.s   .span
        bra.s   .fail
.text:
        lea     jumps,a2
        lea     start,a3
        lea     target,a4
.offset:
        lea     limits,a5
.limit:
        move.w  (a5)+,d3
        move.l  a3,a0
        lea     (a4,d3.w),a1
        move.l  a1,d5
        cmpa.l  a4,a1
        bls.s   .call
        move.l  a4,d5
.call:
        move.l  #$6162,d0
        move.l  #$2020,d1
        moveq   #126,d2
        jsr     _seek_text
        cmp.l   d5,d0
        bne.s   .fail
        cmpi.l  #126,d2
        bne.s   .fail
        cmpa.l  #jumps,a5
        bcs.s   .limit
        lea     127(a3),a3
        cmpa.l  a4,a3
        bcs.s   .offset
        bra.s   .ok
.fail:
        moveq   #1,d1
        bra.s   .exit
.ok:
        moveq   #0,d1
.exit:
        moveq   #1,d0
        trap    #0

        even
sample: dc.b    "123456ABC:......................"
        even
        dc.b    0
unaligned: dc.b "123456abc:......................"

        even
sizes:  dc.l    0,1,2,3,7,8,9,15,16,17,18,19,30,31,32,33,63
        dc.l    4095,4096,4097,32767,32768,32769,65535,65536
        dc.l    65537,98305,131072,131201,-1
        dcb.w   65601,$bafa
finish: dc.b    ":Z"
        even
limits: dc.w    -1,0,1,1024
jumps:  dcb.b   90,127
        dc.b    -127
        dcb.b   165,127
start:  dcb.b   11*127+126,'.'
        dc.b    "Z"
        dcb.b   9*127,'.'
target: dc.b    "Ab"
        dcb.b   124,'.'
        dc.b    "Z"
        dcb.b   1024,'.'
