/* A VIC sprite owns 21 rows. In Y order all sprites have the same lifetime,
 * hence channel i becomes available before channel i+1. Reuse i mod 8.
 * Iterate a persistent order and send the IRQ finished register values.
 * The upper band has four or seven permanent channels. The first eight
 * dynamic slots are padded with a blank instead of branching at the seam.
 * Work arrays belong exclusively to the foreground. */
#define CS_BANK 24
#define CS_ITEMS 18
#define BLANK_SPRITE 80
static byte sy[CS_ITEMS+2], sx[CS_ITEMS], sp[CS_ITEMS], sc[CS_ITEMS];
static byte order[CS_ITEMS+2];
static const byte slot_bit[CS_BANK] = {
    1,2,4,8,16,32,64,128, 1,2,4,8,16,32,64,128, 1,2,4,8,16,32,64,128
};
static const byte slot_keep[CS_BANK] = {
    254,253,251,247,239,223,191,127, 254,253,251,247,239,223,191,127,
    254,253,251,247,239,223,191,127
};
static volatile byte cs_prefix, roof_mask;
static volatile byte cs_n[2], cs_bank, cs_display, cs_writing, cs_sky_frame[2];
static volatile byte cs_line[48], cs_x[48], cs_y[48], cs_col[48], cs_ptr[48],
    cs_msb[48], cs_multi[48];
static volatile byte cs_base, initial_msb, initial_mc, cs_publish_bank, last_drop;
#define current workspace+0
#define prior workspace+1
#define high_x workspace+2
#define multi workspace+3
#define pos workspace+4
#define limit workspace+5
#define index workspace+6
#define item workspace+7

static volatile byte crowded, first_y, last_y, removed;
__export word two_plane_frames, shortened_shots, deferred_actors;

/* Check admission before touching either display list. A ninth actor in a
 * 25-line band needs a different representation or a delayed entrance. */
__asm check_bands
{
    lda #9
    sec
    sbc cs_prefix
    tax
    ldy order,x
    lda sy,y
    cmp #59
    bcs field_check
    sta last_y
    lda #34
    bne full
field_check:
    ldx #9
another:
    ldy order,x
    lda sy,y
    cmp #255
    beq fits
    sta last_y
    ldy order-8,x
    sec
    sbc sy,y
    cmp #25
    bcc overlap
    inx
    bne another
overlap:
    lda sy,y
full:
    sta first_y
    stx crowded
    rts
fits:
    lda #0
    sta crowded
    rts
}

__asm cs_sort
{
    /* Insertion sort. Index 0 is a permanent zero-Y guard. */
    ldx #2
more:
    ldy order,x
    lda sy,y
    ldy order-1,x
    cmp sy,y
    bcs sorted
    stx current
    ldy order,x
    sty item
    sta prior
shift:
    lda order-1,x
    sta order,x
    dex
    ldy order-1,x
    lda prior
    cmp sy,y
    bcc shift
    lda item
    sta order,x
    ldx current
sorted:
    inx
    cpx #19
    bne more
    jmp check_bands
}

__asm skip_item
{
    ldx #1
    lda removed
find:
    cmp order,x
    beq erase
    inx
    bne find
erase:
    tay
    lda #255
    sta sy,y
compact:
    lda order+1,x
    sta order,x
    inx
    cpx #18
    bcc compact
    sty order+18
    jmp check_bands
}

__asm cs_build
{
    lda initial_msb
    sta high_x
    lda initial_mc
    sta multi
    lda cs_base
    clc
    adc #8
    sta limit
    lda cs_prefix
    sta pos
    clc
    adc cs_base
    tax
    lda #1
    sta index
next:
    ldy index
    lda order,y
    tay
    lda sy,y
    cmp #255
    bne visible
    jmp pad
visible:
    cpx limit
    bcc first_eight
    lda cs_y-8,x
    cmp #224
    bcs overflow
    adc #22
    sta cs_line,x
    adc #3
    cmp sy,y
    bcc first_eight
    beq first_eight
overflow:
    sty last_drop
    inc char_stage_overflows
    bne skip
    inc char_stage_overflows+1
    jmp skip
first_eight:
    lda sy,y
    sta cs_y,x
    lda sp,y
    sta cs_ptr,x
    lda sc,y
    sta cs_col,x
    lda sx,y
    clc
    adc #72
    sta cs_x,x
    /* Slots 0..5 are the player's three planes and three projectiles.
     * All remaining actors use the shared multicolour pens. */
    sty item
    ldy pos
    lda high_x
    and slot_keep,y
    bcc no_msb
    ora slot_bit,y
no_msb:
    sta high_x
    sta cs_msb,x
    lda multi
    and slot_keep,y
    pha
    lda item
    cmp #6
    pla
    bcc hires
    ora slot_bit,y
hires:
    sta multi
    sta cs_multi,x
    inx
    inc pos
skip:
    inc index
    jmp next

pad:
    lda cs_prefix
    clc
    adc limit
    sta limit
    cpx limit
    bcs publish
fill:
    lda #80
    sta cs_ptr,x
    lda #249
    sta cs_y,x
    lda high_x
    sta cs_msb,x
    lda multi
    sta cs_multi,x
    inx
    inc pos
    cpx limit
    bcc fill
publish:
    ldx cs_publish_bank
    lda pos
    sta cs_n,x
    stx cs_bank
    lda #0
    sta cs_writing
    rts
}
#undef current
#undef prior
#undef high_x
#undef multi
#undef pos
#undef limit
#undef index
#undef item

/* The player normally uses three full-resolution colour planes. Under
 * pressure join the red and brown layers, preserving every pixel and the
 * yellow highlights. Write only to the non-displayed bank. */
static byte shade_source[2];
static void merge_body(void)
{
    byte bank = cs_publish_bank;
    byte ptr = 83 + bank;
    if (shade_source[bank] != sp[1])
    {
        const byte *src = (const byte *)(0x4000 + (word)sp[1]*64);
        byte *dest = (byte *)(0x4000 + (word)ptr*64);
        /* Walking and firing use two bytes per row. The wider death
         * frames only occur at the end of a life, before setup_sprites
         * clears both banks again. */
        if (sp[1] < 117)
        {
            #pragma unroll(full)
            for (byte j = 0; j < 48; j += 3)
            {
                dest[j] = src[j] | src[j+64];
                dest[j+1] = src[j+1] | src[j+65];
            }
        }
        else
            for (byte j = 0; j < 63; j++)
                dest[j] = src[j] | src[j+64];
        shade_source[bank] = sp[1];
    }
    sp[1] = ptr;
    sc[1] = sc[2];
    two_plane_frames++;
}
/* Two yellow 8x8 projectiles may share one 24x21 VIC sprite. Their
 * logical slots, directions, masks and remaining ranges stay independent.
 * The earlier slot in Y still owns the hardware channel. */
__export word joined_shots, one_plane_frames, coincident_bats;
static void stamp_shot(byte *dest, byte slot, byte x, byte y)
{
    byte offset = sx[slot] - x;
    const byte *src = (const byte *)(0x4000 + (word)sp[slot]*64);
    const byte *shift = (const byte *)(0xe000 + ((word)(offset & 7) << 8));
    dest += (sy[slot]-y)*3 + (offset>>3);
    /* Horizontal marks occupy rows 6..7, vertical ones 1..6. */
    byte first = sp[slot] == 89 ? 18 : 3;
    for (byte j = first; j < 24; j += 3)
    {
        byte bits = src[j];
        dest[j] |= shift[bits];
        /* At x+16 this is a zero, at most the padding byte of the sprite. */
        dest[j+1] |= shift[0x800+bits];
    }
}
static __noinline byte combine_shots(void)
{
    for (byte a = 3; a < 5; a++)
    {
        if (sy[a] < first_y || sy[a] > last_y || sp[a] < 89 || sp[a] > 90)
            continue;
        for (byte b = a+1; b < 6; b++)
        {
            if (sy[b] < first_y || sy[b] > last_y || sp[b] < 89 || sp[b] > 90 ||
                distance(sx[a],sx[b]) > 16 || distance(sy[a],sy[b]) > 13)
                continue;
            byte keep = sy[a] <= sy[b] ? a : b;
            byte x = sx[a] < sx[b] ? sx[a] : sx[b];
            byte y = sy[keep];
            byte ptr;
            if (sy[a] == sy[b] && sp[a] == 89 && sp[b] == 89)
            {
                /* A simultaneous body merge and two generic stamps can
                 * miss a PAL deadline. These rows change only with dx. */
                byte gap = distance(sx[a],sx[b]);
                ptr = 87 + cs_publish_bank;
                memcpy((byte *)(0x4000 + (word)ptr*64 + 18),horizontal_pairs + gap*6,6);
            }
            else if (sx[a] == sx[b] && sp[a] == 90 && sp[b] == 90)
            {
                /* A full spider row can require a body merge and two
                 * vertical shots together. Only column zero has ink. */
                byte gap = distance(sy[a],sy[b]);
                byte base = cs_publish_bank << 6;
                ptr = 126 + cs_publish_bank;
                #pragma unroll(full)
                for (byte row = 0; row < 19; row++)
                    ((byte *)0x5f80)[base + 3 + row*3] = vertical_pairs[row*14 + gap];
            }
            else
            {
                ptr = 85 + cs_publish_bank;
                byte *dest = (byte *)(0x4000 + (word)ptr*64);
                memset(dest,0,64);
                stamp_shot(dest,a,x,y);
                stamp_shot(dest,b,x,y);
            }
            sx[keep] = x;
            sp[keep] = ptr;
            removed = keep == a ? b : a;
            joined_shots++;
            return 1;
        }
    }
    return 0;
}
/* Pursuing bats can travel in perfect formation. The VIC needs one
 * copy of identical pixels, even though contacts still visit each bat. */
static __noinline void share_bats(void)
{
    for (byte i = 9; i <= 11; i++)
    {
        if (sy[i] == 255)
            continue;
        for (byte j = 8; j < i; j++)
            if (sy[i] == sy[j] && sx[i] == sx[j] && sp[i] == sp[j] && sc[i] == sc[j])
            {
                removed = i;
                __asm volatile { jsr skip_item }
                coincident_bats++;
                if (!crowded)
                    return;
                break;
            }
    }
}

/* An empty roof perch still has a scheduled DMA at Y=34. A regular
 * vertical shot can use that channel without moving the seam interrupt.
 * The house data supplies the shifted pixels, including transparent rows. */
__export word perch_shots;
static byte borrow_perch(void)
{
    byte k = order[1];
    if (k < 3 || k > 5 || sp[k] != 90 || sy[k] < 35 || sy[k] > 48)
        return 0;
    byte base = cs_base;
    byte slot = cs_ptr[base + 2] == BLANK_SPRITE ? 2 : 3;
    if (cs_ptr[base + slot] != BLANK_SPRITE)
        return 0;
    initial_mc &= ~bits[slot];
    if (sx[k] >= 184)
        initial_msb |= bits[slot];
    slot += base;
    cs_x[slot] = 72 + sx[k];
    cs_col[slot] = 7;
    cs_ptr[slot] = 182 + (sy[k] - 35);
    removed = k;
    perch_shots++;
    return 1;
}

static __noinline void clear_pressure(void)
{
    byte y = first_y, end = last_y;
    if (sy[2] >= y && sy[2] <= end)
    {
        merge_body();
        removed = 2;
        return;
    }
    if (field.shot_count >= 2 && combine_shots())
        return;
    if (sy[1] >= y && sy[1] <= end)
    {
        /* All remaining channels are busy. Keep the entire silhouette in
         * yellow, in the same back-buffer sprite as the two-colour pass. */
        byte bank = cs_publish_bank;
        byte *dest = (byte *)(0x4000 + (word)sp[1]*64);
        const byte *src = (const byte *)(0x4000 + (word)sp[0]*64);
        for (byte j = 0; j < 48; j++)
            dest[j] |= src[j];
        shade_source[bank] = 0;
        sp[0] = sp[1];
        removed = 1;
        one_plane_frames++;
        return;
    }
    /* A cloud and the two bats perched on the roof leave one free channel
     * above the first platform. Never make an active threat invisible.
     * End a regular bolt first. A charged bolt cannot be discarded. */
    for (byte j = 0; j < 3; j++)
    {
        byte k = 3+j;
        if (sy[k] >= y && sy[k] <= end && sp[k] >= 89 && sp[k] <= 90)
        {
            release_shot(j);
            shortened_shots++;
            removed = k;
            return;
        }
    }
    for (byte i = foes.limit; i; i--)
    {
        byte k = 7+i;
        if (sy[k] >= y && sy[k] <= end)
        {
            if (session.house == CASTLE)
                release_post(i);
            foes.flags[i] = HIDDEN;
            foes.clock[i] = 36;
            deferred_actors++;
            removed = k;
            return;
        }
    }
    /* Defensive guard. Two player planes, one super shot and a boss alone
     * cannot fill nine slots. The ordinary overflow counter remains live. */
    removed = NONE;
}
