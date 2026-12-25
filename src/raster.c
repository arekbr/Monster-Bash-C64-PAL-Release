/* Two immutable display lists. Swap only at raster 0. */
__export volatile byte irq_frame, char_game_ready;
__export volatile word frame_count, logic_frames, missed_frames, late_frames, repeated_frames, char_stage_overflows;
static volatile byte cs_irq_stage, cs_irq_i, cs_irq_end, cs_display_sky, irq_base;
#include "mux.c"
__asm cs_raster_irq
{
    pha;
    txa;
    pha;
    tya;
    pha;
    lda $01;
    pha;
    lda #$35;
    sta $01
    /* A later programmed raster can become pending before this IRQ returns.
    * Acknowledge this event now so that the next one survives the epilogue. */
    lda #1;
    sta $d019
    lda cs_irq_stage;
    bne dispatch_sky;
    jmp top
dispatch_sky:
    cmp #1;
    bne dispatch_seam;
    jmp sky
dispatch_seam:
    cmp #2;
    bne dispatch_events;
    jmp seam
dispatch_events:
    cmp #3;
    bne dispatch_border;
    jmp events
dispatch_border:
    cmp #4;
    bne dispatch_roof_reuse;
    jmp border
dispatch_roof_reuse:
    jmp roof_pointers
top:
    lda #$1b;
    sta $d011;
    lda #0;
    sta $d021
    lda #0;
    sta $d015;
    sta $d010;
    sta $d01d;
    sta $d01c
    lda cs_writing;
    bne repeat
    ldx cs_bank;
    cpx cs_display;
    beq repeat
    stx cs_display;
    jmp held
repeat:
    inc repeated_frames;
    bne held;
    inc repeated_frames+1
held:
    inc irq_frame;
    inc frame_count;
    bne counted;
    inc frame_count+1
counted:

    ldx cs_display;
    lda cs_sky_frame,x;
    sta cs_display_sky;
    txa
    beq zero
    lda #24
zero:
    sta irq_base
    clc
    adc cs_n,x
    sta cs_irq_end
    ldx irq_base
    lda cs_x+0,x
    sta $d000
    lda cs_y+0,x
    sta $d001
    lda cs_col+0,x
    sta $d027
    lda cs_ptr+0,x
    sta $47f8
    lda cs_x+1,x
    sta $d002
    lda cs_y+1,x
    sta $d003
    lda cs_col+1,x
    sta $d028
    lda cs_ptr+1,x
    sta $47f9
    lda cs_x+2,x
    sta $d004
    lda cs_y+2,x
    sta $d005
    lda cs_col+2,x
    sta $d029
    lda cs_ptr+2,x
    sta $47fa
    lda cs_x+3,x
    sta $d006
    lda cs_y+3,x
    sta $d007
    lda cs_col+3,x
    sta $d02a
    lda cs_ptr+3,x
    sta $47fb
    lda cs_x+4,x
    sta $d008
    lda cs_y+4,x
    sta $d009
    lda cs_col+4,x
    sta $d02b
    lda cs_ptr+4,x
    sta $47fc
    lda cs_x+5,x
    sta $d00a
    lda cs_y+5,x
    sta $d00b
    lda cs_col+5,x
    sta $d02c
    lda cs_ptr+5,x
    sta $47fd
    lda cs_x+6,x
    sta $d00c
    lda cs_y+6,x
    sta $d00d
    lda cs_col+6,x
    sta $d02d
    lda cs_ptr+6,x
    sta $47fe
    lda cs_x+7,x
    sta $d00e
    lda cs_y+7,x
    sta $d00f
    lda cs_col+7,x
    sta $d02e
    lda cs_ptr+7,x
    sta $47ff
    lda cs_msb+7,x
    sta $d010
    lda cs_multi+7,x
    sta $d01c
    lda roof_mask
    sta $d01d
    lda #255
    sta $d015
start_done:
    lda #1;
    sta cs_irq_stage;
    lda #33;
    sta $d012;
    jmp done
sky:
    /* Enter early, then change colour in cycles 6..12 of the exact line.
    * This keeps both the upper padding and all 16 native sky rows intact. */
    lda cs_display_sky;
    beq sky_done
    ldx #35
sky_wait:
    cpx $d012;
    bne sky_wait
    sta $d021
sky_done:
    lda #2;
    sta cs_irq_stage;
    lda #48;
    sta $d012;
    jmp done
seam:
    /* A black sky already matches the playfield. A redundant colour write
     * at the seam could produce a VIC grey dot. */
    lda cs_display_sky;
    bne seam_active
    jmp seam_done
seam_active:
    /* Roof and moon DMA hold the final reads across the seam. Shorten the
    * delay when sprite 4 adds DMA at the start of line 51. A sprite already
    * active on line 50 also delays the poll itself. */
    ldx #0;
    ldy #9;
    lda $d015;
    and #$10;
    beq seam_sync
    lda $d009;
    cmp #50;
    beq seam_edge;
    bcs seam_sync
    dey;
    inx
seam_sync:
    lda #2
    /* Bit 1 is clear on lines 48 and 49 and first becomes set on line 50. */
seam_wait:
    bit $d012;
    beq seam_wait
seam_delay:
    dey;
    bne seam_delay
    cpx #1;
    bcc seam_color;
    nop
seam_color:
    sty $d021;
    jmp seam_done
seam_edge:
    /* A new sprite at Y=50 only steals the second line's cycles. */
    lda #2
seam_edge_wait:
    bit $d012;
    beq seam_edge_wait
seam_edge_delay:
    dey;
    bne seam_edge_delay
    bit $00
    sty $d021;
    jmp seam_done
seam_done:
    /* All roof pointers still belong to the old DMA until raster 56.
     * The position/colour pass fits in the five blank rows before reuse. */
    lda #5
    sta cs_irq_stage
    lda #56
    sta $d012
    ldx irq_base
    lda cs_x+8,x
    sta $d000
    lda cs_y+8,x
    sta $d001
    lda cs_col+8,x
    sta $d027
    lda cs_x+9,x
    sta $d002
    lda cs_y+9,x
    sta $d003
    lda cs_col+9,x
    sta $d028
    lda cs_x+10,x
    sta $d004
    lda cs_y+10,x
    sta $d005
    lda cs_col+10,x
    sta $d029
    lda cs_x+11,x
    sta $d006
    lda cs_y+11,x
    sta $d007
    lda cs_col+11,x
    sta $d02a
    lda cs_prefix
    cmp #4
    beq masks
    lda cs_x+12,x
    sta $d008
    lda cs_y+12,x
    sta $d009
    lda cs_col+12,x
    sta $d02b
    lda cs_x+13,x
    sta $d00a
    lda cs_y+13,x
    sta $d00b
    lda cs_col+13,x
    sta $d02c
    lda cs_x+14,x
    sta $d00c
    lda cs_y+14,x
    sta $d00d
    lda cs_col+14,x
    sta $d02d
masks:
    txa
    clc
    adc cs_prefix
    tax
    lda cs_msb+7,x
    sta $d010
    lda cs_multi+7,x
    sta $d01c
    lda #0
    sta $d01d
    jmp done
roof_pointers:
    ldx irq_base
    lda cs_ptr+8,x
    sta $47f8
    lda cs_ptr+9,x
    sta $47f9
    lda cs_ptr+10,x
    sta $47fa
    lda cs_ptr+11,x
    sta $47fb
    lda cs_prefix
    cmp #4
    beq resume
    lda cs_ptr+12,x
    sta $47fc
    lda cs_ptr+13,x
    sta $47fd
    lda cs_ptr+14,x
    sta $47fe
resume:
    txa
    clc
    adc cs_prefix
    adc #8
    sta cs_irq_i
    jmp schedule

events:
    ldx cs_irq_i;
    jsr write_sprite;
    inc cs_irq_i
    ldx cs_irq_i;
    cpx cs_irq_end;
    beq schedule
    lda cs_line,x;
    cmp $d012;
    bcc events;
    beq events
schedule:
    ldx cs_irq_i;
    cpx cs_irq_end;
    beq end_events
    lda cs_line,x;
    cmp $d012;
    bcc event_due;
    beq event_due;
    sta $d012;
    /* A bad line can stall the CPU between CMP and STA. Recheck
     * the raster and consume this event if its line has arrived. */
    cmp $d012
    bcc already_due
    beq already_due
    lda #3;
    sta cs_irq_stage;
    jmp done
already_due:
    lda #1
    sta $d019
event_due:
    lda #3;
    sta cs_irq_stage;
    jmp events
end_events:
    lda $d011;
    bmi border
    lda $d012;
    cmp #248;
    bcs border
    lda #248;
    sta $d012;
    cmp $d012
    bcc open_now
    beq open_now
    lda #4;
    sta cs_irq_stage;
    jmp done
open_now:
    lda #1
    sta $d019
border:
    lda #$13;
    sta $d011;
    lda #0;
    sta cs_irq_stage;
    sta $d012;
    jsr sound_irq
    jmp done
write_sprite:
    txa
    and #7
    tay
    lda cs_ptr,x
    sta $47f8,y
    lda cs_col,x
    sta $d027,y
    tya
    asl
    tay
    lda cs_x,x
    sta $d000,y
    lda cs_y,x
    sta $d001,y
    lda cs_msb,x
    sta $d010
    lda cs_multi,x
    sta $d01c
    rts

done:
    pla;
    sta $01;
    pla;
    tay;
    pla;
    tax;
    pla;
    rti
}
__asm cs_raster_nmi
{
    rti
}
static void fg_platform_init(void)
{
    __asm volatile
    {
        sei;
        lda #$35;
        sta $01
    }
    cia1.icr = 127;
    cia2.icr = 127;
    unsigned char pending = cia1.icr;
    pending = cia2.icr;
    (void)pending;
    cia1.ddra = 0;
    cia1.ddrb = 0;
    vic.intr_enable = 0;
    vic.intr_ctrl = 15;
    vic.color_border = vic.color_back = 0;
    vic.spr_enable = vic.spr_expand_x = vic.spr_expand_y = vic.spr_multi = vic.spr_priority = 0;
    vic.spr_mcolor0 = 1;
    vic.spr_mcolor1 = 0;
    game_text_mode(screen, bitmap);
    vic.color_back1 = INK_A;
    vic.color_back2 = INK_B;
    *(volatile unsigned char *)0x7fff = 0;
    *(void **)0xfffe = cs_raster_irq;
    *(void **)0xfffa = cs_raster_nmi;
    vic.ctrl1 = 0x1b;
    vic.raster = 0;
    vic.intr_ctrl = 1;
    vic.intr_enable = 1;
    __asm volatile { cli }
}
