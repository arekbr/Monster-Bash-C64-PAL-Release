/* Pure6502 source sound API and PAL6/5 tick. Include fg-sound-assets.h first.
 * command: A=00..17,X=demo,Y=7751-ready; A=accepted, clobbers X/Y.
 * command/reset run only in the audio IRQ service with RAM selected.
 * tick/pal: call with I=1,$01=$34 after outer IRQ saved A/X/Y/$01.
 * No compiler ZP/software stack. Only tick owns scratch and read SMC.
 * Main commands use no tick scratch; reset7162 preserves sequence and phase.
 * Source state is flags,count,index,original sequence low/high (five bytes).
 */
__export unsigned char fg_audio_state[5] = {0, 0, 0, 0xe5, 0x83};
__export unsigned char fg_audio_phase, fg_audio_command_arg;
__export unsigned char fg_audio_instrument, fg_audio_raw, fg_audio_note;
__export unsigned char fg_audio_mask, fg_audio_voice, fg_audio_foot;

/* The ready frequency table avoids scanning organ stops inside the IRQ.
 * Only these four table operands and fg_audio_read's two operands are mutable. */
__asm fg_audio_port
{
    #ifdef FG_AUDIO_TRACE
    jsr fg_audio_trace
    #endif
    cpx #12;
    beq sid;
    rts
sid:
    cmp #255;
    bne not_silence;
    jmp mute
not_silence:
    sta fg_audio_note
    lsr;
    lsr;
    lsr;
    lsr;
    tax
    lda sound_voice_limits,x;
    bne voices;
    jmp mute
voices:
    sta fg_audio_mask
    lda fg_audio_note;
    and #15;
    cmp #13;
    bcc pitched;
    rts
pitched:
    tay;
    cpx sound_patch;
    beq patch_ready
    stx sound_patch
    lda #1;
    sta sound_patch_dirty
    lda sound_lead_width,x;
    sta sound_pulse
    lda sound_lead_attack,x;
    sta sound_attack
    lda sound_lead_release,x;
    sta sound_release
patch_ready:
    lda sound_lead_wave,x;
    sta sound_shadow+4
    txa;
    lsr;
    clc;
    adc #>sound_note_tables
    sta load_low+2;
    sta load_high+2
    txa;
    and #1;
    beq even
    lda #128;
    bne offset
even:
    lda #0
offset:
    sta load_low+1;
    clc;
    adc #16;
    sta load_high+1
    inc sound_dirty
    lda #7;
    sta sound_retrigger
    ldx #0
voice:
load_low:
    lda sound_note_tables,y;
    sta sound_shadow,x
load_high:
    lda sound_note_tables+16,y;
    sta sound_shadow+1,x
    tya;
    clc;
    adc #32;
    tay
    txa;
    clc;
    adc #7;
    tax
    cpx fg_audio_mask;
    beq unused
    lda #17;
    sta sound_shadow+4,x
    jmp voice
unused:
    cpx #21;
    beq done
    lda #64;
    sta sound_shadow+4,x
    txa;
    clc;
    adc #7;
    tax;
    bne unused
done:
    rts
mute:
    inc sound_dirty
    lda #64;
    sta sound_shadow+4;
    sta sound_shadow+11;
    sta sound_shadow+18
    rts
}
/* A/Y hold the low and high bytes of the ROM address. Check that it falls
 * inside either sequence table. The IRQ tick owns the writable operands. */
__asm fg_audio_read
{
    cpy #$6f;
    bne upper_first;
    cmp #$b2;
    bcs first;
    bcc invalid
upper_first:
    cpy #$70;
    bne lower_second;
    cmp #$a3;
    bcc first;
    bcs invalid
lower_second:
    cpy #$83;
    bne upper_second;
    cmp #$e5;
    bcs second;
    bcc invalid
upper_second:
    cpy #$84;
    bne invalid;
    cmp #$77;
    bcs invalid
second:
    clc;
    adc #<(fg_sound_data+241-$83e5);
    sta read+1
    tya;
    adc #>(fg_sound_data+241-$83e5);
    sta read+2;
    jmp read
first:
    clc;
    adc #<(fg_sound_data-$6fb2);
    sta read+1
    tya;
    adc #>(fg_sound_data-$6fb2);
    sta read+2
read:
    lda $ffff;
    rts
invalid:
    lda #255;
    rts
}
__asm fg_audio_tick
{
    cld
    #ifdef FG_AUDIO_TICK_COUNTER
    inc fg_audio_check_ticks;
    bne counter_done;
    inc fg_audio_check_ticks+1
counter_done:
    #endif
    lda fg_audio_state;
    and #1;
    bne active;
    rts
active:
    lda fg_audio_state;
    and #2;
    beq countdown
    lda #255;
    ldx #12;
    jsr fg_audio_port
    lda #127;
    ldx #13;
    jsr fg_audio_port
    lda fg_audio_state;
    and #253;
    sta fg_audio_state
    lda #0;
    sta fg_audio_state+2;
    jmp fetch
countdown:
    lda fg_audio_state+1;
    beq fetch
    dec fg_audio_state+1;
    rts
fetch:
    lda fg_audio_state+3;
    ldy fg_audio_state+4;
    jsr fg_audio_read
    sta fg_audio_instrument
    lda fg_audio_state+2;
    bne advance
    lda #1;
    sta fg_audio_state+2
    lda fg_audio_instrument;
    ora #15;
    ldx #12;
    jsr fg_audio_port
advance:
    inc fg_audio_state+2
    lda fg_audio_state+3;
    clc;
    adc fg_audio_state+2;
    pha
    lda fg_audio_state+4;
    adc #0;
    tay;
    pla;
    jsr fg_audio_read
    cmp #255;
    beq end_sequence
    sta fg_audio_raw;
    and #15;
    ora fg_audio_instrument
    ldx #12;
    jsr fg_audio_port
    lda fg_audio_state+3;
    clc;
    adc #1;
    pha
    lda fg_audio_state+4;
    adc #0;
    tay;
    pla;
    jsr fg_audio_read
    clc;
    adc #1;
    tay
    lda fg_audio_raw;
    lsr;
    lsr;
    lsr;
    lsr;
    sta fg_audio_raw
    lda #0
multiply:
    clc;
    adc fg_audio_raw;
    dey;
    bne multiply
    sta fg_audio_state+1;
    rts
end_sequence:
    lda fg_audio_state;
    and #8;
    beq background
    lda #255;
    ldx #12;
    jsr fg_audio_port
    lda #0;
    sta fg_audio_state;
    rts
background:
    lda fg_audio_instrument;
    ora #15;
    ldx #12;
    jsr fg_audio_port
    lda fg_audio_state;
    and #4;
    beq normal_background
    lda #$68;
    sta fg_audio_state+3;
    lda #$84;
    bne selected
normal_background:
    lda #$e5;
    sta fg_audio_state+3;
    lda #$83
selected:
    sta fg_audio_state+4
    lda fg_audio_state;
    ora #128;
    sta fg_audio_state
    lda #0;
    sta fg_audio_state+1;
    sta fg_audio_state+2
    lda #255;
    ldx #13;
    jmp fg_audio_port
}
__asm fg_audio_pal
{
    cld
    lda fg_audio_phase;
    clc;
    adc #6
again:
    sec;
    sbc #5;
    sta fg_audio_phase
    jsr fg_audio_tick
    lda fg_audio_phase;
    cmp #5;
    bcs again;
    rts
}
__asm fg_audio_reset
{
    lda #255;
    ldx #12;
    jsr fg_audio_port
    lda #0;
    sta fg_audio_state;
    sta fg_audio_state+1;
    sta fg_audio_state+2
    rts
}
__asm fg_audio_command
{
    sta fg_audio_command_arg
    lda fg_audio_command_arg;
    cmp #24;
    bcc valid;
    lda #0;
    jmp leave
valid:
    cpx #0;
    beq audible;
    jmp accepted
audible:
    cmp #5;
    bcs sequence_or_control
    cpy #0;
    bne sample;
    jmp accepted
sample:
    cmp #0;
    bne not_laugh;
    lda #7;
    bne sample_edges
not_laugh:
    cmp #3;
    bcs not_wolf;
    lda #6;
    bne sample_edges
not_wolf:
    cmp #3;
    bne warp;
    lda #5;
    bne sample_edges
warp:
    lda #4
sample_edges:
    pha;
    ldx #14;
    jsr fg_audio_port
    pla;
    ora #8;
    ldx #14;
    jsr fg_audio_port;
    jmp accepted
sequence_or_control:
    cmp #18;
    bcs control
    cmp #7;
    bcs effect
    lda #255;
    ldx #13;
    jsr fg_audio_port
    lda fg_audio_command_arg;
    cmp #5;
    beq normal
    lda fg_audio_state;
    ora #4;
    bne set_flags
normal:
    lda fg_audio_state;
    and #251;
    jmp set_flags
effect:
    lda #127;
    ldx #13;
    jsr fg_audio_port
    lda fg_audio_command_arg;
    cmp #12;
    bcc repeat_effect
    cmp #16;
    bcs repeat_effect
    lda fg_audio_state;
    ora #8;
    sta fg_audio_state
repeat_effect:
    lda fg_audio_state;
    ora #3
set_flags:
    sta fg_audio_state
    lda #0;
    sta fg_audio_state+1;
    sta fg_audio_state+2
    lda fg_audio_command_arg;
    asl;
    tax
    lda fg_sound_sequences-10,x;
    sta fg_audio_state+3
    lda fg_sound_sequences-9,x;
    sta fg_audio_state+4
    jmp accepted
control:
    cmp #20;
    bcs stop_or_start
    cmp #18;
    bne dive;
    lda #14;
    bne sample_b
dive:
    lda #13
sample_b:
    pha;
    lda fg_audio_state;
    and #128;
    sta fg_audio_command_arg
    pla;
    ora fg_audio_command_arg;
    pha
    ldx #13;
    jsr fg_audio_port
    pla;
    ora #15;
    ldx #13;
    jsr fg_audio_port;
    jmp accepted
stop_or_start:
    bne start_or_once
    lda fg_audio_state;
    and #254;
    sta fg_audio_state
    lda #255;
    ldx #12;
    jsr fg_audio_port;
    jmp accepted
start_or_once:
    cmp #21;
    bne once_or_nop
    lda #0;
    sta fg_audio_state+1;
    sta fg_audio_state+2
    lda fg_audio_state;
    ora #1;
    sta fg_audio_state;
    jmp accepted
once_or_nop:
    cmp #22;
    bne accepted
    lda fg_audio_state;
    ora #8;
    sta fg_audio_state
accepted:
    lda #1
leave:
    rts
}
