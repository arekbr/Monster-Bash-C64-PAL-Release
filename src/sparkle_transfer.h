#ifndef MB_SPARKLE_TRANSFER_H
#define MB_SPARKLE_TRANSFER_H

/* Title and game may overwrite each other. Only their six-byte transfer
 * stub runs below $0801. Loading house data never uses this path. */
__asm sparkle_transfer
{
    sei
    cld
    tay
    ldx #$5f
    txs
    lda #$35
    sta $01
    lda #0
    sta $d011
    sta $d015
    sta $d01a
    sta $d418
    lda #$0f
    sta $d019
    ldx #5
copy:
    lda stub,x
    sta $0400,x
    dex
    bpl copy
    tya
    jmp $0400
stub:
    jsr $019c
    jmp $080d
}

#endif
