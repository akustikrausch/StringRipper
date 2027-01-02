        section sr,code
        xdef    _seek_byte

_seek_byte:
        ifd     SR_FAST68K
        movem.l d2-d5/a2,-(sp)
        move.l  a1,d2
        sub.l   a0,d2
        cmp.l   #16,d2
        bcs.s   .tail
        lea     -15(a1),a2
        mulu.l  #$01010101,d0
        else
        tst.b   d1
        bne     .fold
        move.l  a1,d1
        sub.l   a0,d1
        cmp.l   #64,d1
        bcs     .bytes
        ; Short gaps stay bytewise. Align before the first longword.
        moveq   #15,d1
.prefix:
        cmp.b   (a0)+,d0
        dbeq    d1,.prefix
        bne.s   .align
.early:
        subq.l  #1,a0
        move.l  a0,d0
        rts
.align:
        move.l  a0,d1
        lsr.w   #1,d1
        bcc.s   .even
        cmp.b   (a0)+,d0
        beq.s   .early
.even:
        movem.l d2-d5/a2,-(sp)
        lea     -15(a1),a2
        move.b  d0,d2
        lsl.w   #8,d0
        move.b  d2,d0
        move.w  d0,d2
        swap    d0
        move.w  d2,d0
        endif
        move.l  #$7f7f7f7f,d4
        move.l  d4,d5
        ifd     SR_FAST68K
        tst.b   d1
        beq.s   .again
        move.l  #$5f5f5f5f,d5
        endif
.again:
        ; A clear high bit means a possible match. Verify in byte order.
        rept    2
        move.l  (a0)+,d2
        move.l  (a0)+,d3
        eor.l   d0,d2
        eor.l   d0,d3
        and.l   d5,d2
        and.l   d5,d3
        add.l   d4,d2
        add.l   d4,d3
        and.l   d3,d2
        or.l    d4,d2
        addq.l  #1,d2
        bne.s   .check
        endr
        cmpa.l  a2,a0
        bcs.s   .again
        bra.s   .tail
.check:
        subq.l  #8,a0
        ifd     SR_FAST68K
        moveq   #7,d2
.look:
        move.b  (a0)+,d3
        or.b    d1,d3
        cmp.b   d3,d0
        beq.s   .found
        subq.w  #1,d2
        bpl.s   .look
        cmpa.l  a2,a0
        bcs.s   .again
.tail:
        cmpa.l  a1,a0
        bcc.s   .done
.last:
        move.b  (a0)+,d2
        or.b    d1,d2
        cmp.b   d2,d0
        beq.s   .found
        cmpa.l  a1,a0
        bcs.s   .last
.done:
        move.l  a0,d0
        movem.l (sp)+,d2-d5/a2
        rts
.found:
        subq.l  #1,a0
        bra.s   .done
        else
.tail:
        ; Keep the scalar loop for the rest, including false positives.
        movem.l (sp)+,d2-d5/a2
        move.l  a1,d1
        sub.l   a0,d1
.bytes:
        subq.l  #1,d1
        bcs.s   .done
.exact:
        cmp.b   (a0)+,d0
        dbeq    d1,.exact
        beq.s   .found
        sub.l   #$10000,d1
        bcc.s   .exact
.done:
        move.l  a0,d0
        rts
.found:
        subq.l  #1,a0
        bra.s   .done

.fold:
        move.l  d2,-(sp)
        move.l  a1,d2
        sub.l   a0,d2
        subq.l  #1,d2
        bcs.s   .restore
.next:
        move.b  (a0)+,d1
        bset    #5,d1
        cmp.b   d1,d0
        dbeq    d2,.next
        beq.s   .hit
        sub.l   #$10000,d2
        bcc.s   .next
.restore:
        move.l  (sp)+,d2
        bra.s   .done
.hit:
        move.l  (sp)+,d2
        bra.s   .found
        endif

        xdef    _seek_text
_seek_text:
        movem.l d3-d4,-(sp)
        moveq   #0,d3
        ifd     SR_WIDE68K
        ; Keep short runs scalar. Each table step advances at most 127 bytes.
strides equ     8
span    equ     strides*127
.probe:
        move.b  (a0,d2.w),d3
        move.b  (a2,d3.w),d3
        bmi     .pair
        adda.w  d3,a0
        cmpa.l  a1,a0
        bcc     .end
        move.l  a1,d4
        sub.l   a0,d4
        cmp.l   #span,d4
        bls     .again
        lea     -span(a1),a1
        adda.w  d2,a0
        adda.w  d2,a1
        ; a0 tracks the anchor until a candidate or the tail.
.bulk:
        rept    strides
        move.b  (a0),d3
        move.b  (a2,d3.w),d3
        bmi.s   .candidate
        adda.w  d3,a0
        endr
        cmpa.l  a1,a0
        bcs.s   .bulk
        suba.w  d2,a0
        suba.w  d2,a1
        lea     span(a1),a1
        endif
.again:
        move.b  (a0,d2.w),d3
        move.b  (a2,d3.w),d3
        bmi.s   .pair
.step:
        adda.w  d3,a0
        cmpa.l  a1,a0
        bcs.s   .again
.end:
        move.l  a1,a0
.done:
        move.l  a0,d0
        movem.l (sp)+,d3-d4
        rts
        ifd     SR_WIDE68K
.candidate:
        suba.w  d2,a0
        suba.w  d2,a1
        lea     span(a1),a1
        move.w  (a0),d4
        or.w    d1,d4
        cmp.w   d4,d0
        beq.s   .done
        neg.b   d3
        adda.w  d3,a0
        cmpa.l  a1,a0
        bcc.s   .end
        bra     .probe
        endif
.pair:
        ifd     SR_FAST68K
        move.w  (a0),d4
        else
        move.b  (a0),d4
        lsl.w   #8,d4
        move.b  1(a0),d4
        endif
        or.w    d1,d4
        cmp.w   d4,d0
        beq.s   .done
        neg.b   d3
        bra.s   .step
