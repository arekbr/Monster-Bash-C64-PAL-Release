/* Only the foreground calls these routines. The eight zero page bytes are
 * shared with the sprite sorter, never the IRQ. For each possible byte, build
 * the low and high results of a right shift once, under the KERNAL ROM. */
__zeropage static byte workspace[8];
static const byte *left_rows, *right_rows;
static byte row_count, row_shift, row_hit;
#define row_a workspace+0
#define row_b workspace+2
#define carry_bits workspace+4

__asm init_shifts
{
    ldx #0
next:
    lda #0
    sta carry_bits
    sta $e800,x
    txa
    sta $e000,x
    lsr
    ror carry_bits
    sta $e100,x
    tay
    lda carry_bits
    sta $e900,x
    tya
    lsr
    ror carry_bits
    sta $e200,x
    tay
    lda carry_bits
    sta $ea00,x
    tya
    lsr
    ror carry_bits
    sta $e300,x
    tay
    lda carry_bits
    sta $eb00,x
    tya
    lsr
    ror carry_bits
    sta $e400,x
    tay
    lda carry_bits
    sta $ec00,x
    tya
    lsr
    ror carry_bits
    sta $e500,x
    tay
    lda carry_bits
    sta $ed00,x
    tya
    lsr
    ror carry_bits
    sta $e600,x
    tay
    lda carry_bits
    sta $ee00,x
    tya
    lsr
    ror carry_bits
    sta $e700,x
    tay
    lda carry_bits
    sta $ef00,x
    tya
    inx
    bne next
    rts
}

/* Bit zero is the left edge. Compare rows from the bottom. Shift by
 * at least eight pixels and only one byte can overlap. The three patched
 * page numbers below depend on dx, which is constant across the rows. */
__asm test_rows
{
    lda left_rows
    sta row_a
    lda left_rows+1
    sta row_a+1
    lda right_rows
    sta row_b
    lda right_rows+1
    sta row_b+1
    lda row_count
    asl
    tay
    dey
    lda row_shift
    beq aligned
    cmp #8
    bcs edge
    ora #$e0
    sta high_load+2
    sta low_load+2
    ora #8
    sta carry_load+2
full:
    lda (row_a),y
    tax
high_load:
    lda $e000,x
    and (row_b),y
    bne hit
carry_load:
    lda $e800,x
    sta carry_bits
    dey
    lda (row_a),y
    tax
low_load:
    lda $e000,x
    ora carry_bits
    and (row_b),y
    bne hit
    dey
    bpl full
    bmi miss
edge:
    and #7
    ora #$e0
    sta edge_load+2
half:
    lda (row_a),y
    tax
edge_load:
    lda $e000,x
    dey
    and (row_b),y
    bne hit
    dey
    bpl half
    bmi miss
aligned:
    lda (row_a),y
    and (row_b),y
    bne hit
    dey
    bpl aligned
miss:
    lda #0
    sta row_hit
    rts
hit:
    lda #1
    sta row_hit
    rts
}
#undef row_a
#undef row_b
#undef carry_bits
