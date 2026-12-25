/* Main is the sole queue producer; the border IRQ is the sole consumer.
 * The sequencer occupies RAM under I/O. Only sound_irq selects that RAM;
 * its SID shadow and queue remain visible in both mappings. */
#pragma section(sound_code, 0)
#pragma section(sound_data, 0)
#pragma region(sound,0xd000,0xe000,,,{sound_code,sound_data})
static volatile unsigned char sound_queue[16];
__export volatile unsigned char sound_write, sound_read, sound_overflows;
__export volatile unsigned sound_frames;
static unsigned char sound_shadow[21];
static unsigned char sound_retrigger, sound_dirty;
static unsigned char sound_patch, sound_patch_dirty;
static unsigned char sound_pulse, sound_attack, sound_release;
static unsigned char sound_fx_id, sound_fx_time, sound_fx_gate, sound_fx_restore;
static unsigned char sound_fx_lo, sound_fx_hi, sound_fx_width, sound_fx_control;
static unsigned char sound_fx_attack, sound_fx_release;
#pragma data(sound_data)
#include "../assets/fg-sound-assets.h"
static const unsigned char sound_note_tables[2048] = {
#embed "../assets/sid-notes.bin"
};
#pragma align(sound_note_tables, 256)
static const unsigned char sound_voice_limits[16] = {
#embed "../assets/sid-voices.bin"
};
/* Each arcade instrument keeps its pitches and rhythm. SID patches give the
 * lead its own articulation, with softer fixed support on the other stops. */
static const unsigned char sound_lead_wave[16] = {
    0x41, 0x11, 0x41, 0x11, 0x41, 0x21, 0x11, 0x41,
    0x41, 0x41, 0x21, 0x11, 0x41, 0x21, 0x11, 0x11};
static const unsigned char sound_lead_width[16] = {5, 8, 3, 8, 6, 8, 8, 4, 9, 3, 8, 8, 5, 8, 8, 8};
static const unsigned char sound_lead_attack[16] = {
    0x05, 0x24, 0x06, 0x34, 0x07, 0x03, 0x14, 0x12,
    0x17, 0x03, 0x05, 0x15, 0x05, 0x06, 0x24, 0x08};
static const unsigned char sound_lead_release[16] = {
    0x34, 0x75, 0x44, 0x54, 0x65, 0x24, 0x63, 0x23,
    0x54, 0x23, 0x34, 0x45, 0x23, 0x53, 0x54, 0x04};
/* Laugh, growl, howl, vanish, warp, zap and dive. Pitch steps are signed
 * SID frequency words. The tail changes waveform and pulse width once. */
static const unsigned char sound_fx_times[7] = {22, 15, 21, 13, 15, 6, 12};
static const unsigned char sound_fx_priorities[7] = {3, 2, 2, 3, 3, 1, 2};
static const unsigned char sound_fx_pitch[7] = {18, 10, 8, 31, 12, 63, 35};
static const unsigned char sound_fx_step_lo[7] = {0x90, 0x70, 0xd0, 0x20, 0x10, 0x00, 0x60};
static const unsigned char sound_fx_step_hi[7] = {0x00, 0xff, 0x00, 0xfe, 0x02, 0xf9, 0xfd};
static const unsigned char sound_fx_wave[7] = {0x41, 0x81, 0x11, 0x21, 0x11, 0x81, 0x41};
static const unsigned char sound_fx_tail[7] = {0x21, 0x41, 0x41, 0x81, 0x41, 0x41, 0x81};
static const unsigned char sound_fx_turn[7] = {11, 8, 8, 5, 8, 3, 6};
static const unsigned char sound_fx_pulse[7] = {4, 7, 8, 8, 8, 3, 7};
static const unsigned char sound_fx_ad[7] = {0x05, 0x15, 0x28, 0x04, 0x07, 0x02, 0x06};
static const unsigned char sound_fx_sr[7] = {0x74, 0x64, 0x65, 0x53, 0x64, 0x43, 0x63};
#pragma data(data)
static unsigned char sound_command_budget;
#pragma code(sound_code)
#include "sound_driver.c"
__asm sound_service
{
    lda #4;
    sta sound_command_budget
next_command:
    ldx sound_read;
    cpx sound_write;
    bne read_command
    jmp commands_done
read_command:
    lda sound_queue,x;
    pha
    inx;
    txa;
    and #15;
    sta sound_read
    pla;
    cmp #24;
    bcc valid_command;
    beq reset
    jmp next_tick
reset:
    lda #0;
    sta fg_audio_state;
    sta fg_audio_state+1;
    sta fg_audio_state+2
    sta fg_audio_phase
    sta sound_fx_time;
    sta sound_fx_gate;
    inc sound_fx_restore
    lda #64;
    sta sound_shadow+4;
    sta sound_shadow+11;
    sta sound_shadow+18
    lda #7;
    sta sound_retrigger
    lda #1;
    sta sound_dirty
    jmp next_tick
valid_command:
    pha;
    cmp #5;
    bcc effect
    cmp #18;
    beq shot
    cmp #19;
    beq dive
    bne sequence
shot:
    lda #5;
    bne effect
dive:
    lda #6
effect:
    tax;
    lda sound_fx_time;
    beq start_effect
    ldy sound_fx_id;
    lda sound_fx_priorities,x;
    cmp sound_fx_priorities,y;
    bcc sequence
start_effect:
    stx sound_fx_id
    lda sound_fx_times,x;
    sta sound_fx_time
    lda sound_fx_pitch,x;
    sta sound_fx_hi
    lda sound_fx_wave,x;
    sta sound_fx_control
    lda sound_fx_pulse,x;
    sta sound_fx_width
    lda sound_fx_ad,x;
    sta sound_fx_attack
    lda sound_fx_sr,x;
    sta sound_fx_release
    lda #0;
    sta sound_fx_lo
    lda #1;
    sta sound_fx_gate
sequence:
    pla;
    ldx #0;
    ldy #1;
    jsr fg_audio_command
next_tick:
    dec sound_command_budget;
    beq commands_done
    jmp next_command
commands_done:
    jsr fg_audio_pal
    lda sound_fx_time;
    beq done
    lda sound_fx_gate;
    bne done
    dec sound_fx_time
    bne effect_active
    inc sound_fx_restore;
    bne done
effect_active:
    ldx sound_fx_id;
    lda sound_fx_time;
    cmp sound_fx_turn,x;
    bne check_release
    lda sound_fx_tail,x;
    sta sound_fx_control
    lda #9;
    sta sound_fx_width
    jmp sweep
check_release:
    cmp #2;
    bne sweep
    lsr sound_fx_control;
    asl sound_fx_control
sweep:
    clc;
    lda sound_fx_lo;
    adc sound_fx_step_lo,x;
    sta sound_fx_lo
    lda sound_fx_hi;
    adc sound_fx_step_hi,x;
    sta sound_fx_hi
done:
    inc sound_frames;
    bne counted;
    inc sound_frames+1
counted:
    rts
}
#pragma code(code)
__asm sound_voice_three
{
    lda sound_shadow+14;
    sta $d40e
    lda sound_shadow+15;
    sta $d40f
    lda sound_shadow+18;
    sta $d412
    rts
}
/* This bridge must stay outside $D000..$DFFF. No compiler scratch is used. */
__asm sound_irq
{
    lda #$34;
    sta $01
    jsr sound_service
    lda #$35;
    sta $01
    lda sound_dirty;
    bne changed
    lda sound_fx_time;
    beq idle_or_restore;
    jmp effects
idle_or_restore:
    lda sound_fx_restore;
    beq quiet;
    jmp restore
quiet:
    rts
changed:
    lda sound_retrigger;
    and #1;
    beq second_voice
    lda #64;
    sta $d404
    lda sound_patch_dirty;
    beq second_voice
    lsr sound_patch_dirty
    lda sound_pulse;
    sta $d403
    lda sound_attack;
    sta $d405
    lda sound_release;
    sta $d406
second_voice:
    lda sound_retrigger;
    and #2;
    beq third_voice
    lda #64;
    sta $d40b
third_voice:
    lda sound_shadow;
    sta $d400
    lda sound_shadow+1;
    sta $d401
    lda sound_shadow+4;
    sta $d404
    lda sound_shadow+7;
    sta $d407
    lda sound_shadow+8;
    sta $d408
    lda sound_shadow+11;
    sta $d40b
    ldx sound_retrigger;
    lda #0;
    sta sound_retrigger;
    sta sound_dirty
    lda sound_fx_time;
    bne effects
    lda sound_fx_restore;
    bne restore
    txa;
    and #4;
    beq music_pitch
    lda #64;
    sta $d412
music_pitch:
    jmp sound_voice_three
effects:
    lda sound_fx_gate;
    beq effect
    lda #64;
    sta $d412
    lda #0;
    sta sound_fx_gate
    sta $d410
    lda sound_fx_attack;
    sta $d413
    lda sound_fx_release;
    sta $d414
effect:
    lda sound_fx_lo;
    sta $d40e
    lda sound_fx_hi;
    sta $d40f
    lda sound_fx_width;
    sta $d411
    lda sound_fx_control;
    sta $d412
    rts
restore:
    lda #0;
    sta sound_fx_restore
    sta $d412
    sta $d411
    lda #8;
    sta $d413
    lda #$24;
    sta $d414
    jmp sound_voice_three
}
static void game_sound(unsigned char command)
{
    unsigned char next = (sound_write + 1) & 15;
    if (next == sound_read)
    {
        sound_overflows++;
        return;
    }
    sound_queue[sound_write] = command;
    sound_write = next;
}
static void sound_start(void)
{
    /* Internal reset clears one-shot state when a card or melody is skipped. */
    game_sound(24);
    game_sound(5);
    game_sound(21);
}
static void sound_init(void)
{
    unsigned char i, bank = *(volatile unsigned char *)1;
    volatile unsigned char *sid_regs = (volatile unsigned char *)0xd400;
    __asm volatile
    {
        php;
        sei
    }
    *(volatile unsigned char *)1 = 0x35;
    for (i = 0; i < 25; i++)
        sid_regs[i] = 0;
    sid_regs[12] = 0x16;
    sid_regs[13] = 0x34;
    sid_regs[19] = 8;
    sid_regs[20] = 0x24;
    sid_regs[24] = 15;
    *(volatile unsigned char *)1 = bank;
    __asm volatile
    {
        plp
    }
    /* A respawn resets the sequencer. Keep the BSS counters for the
     * whole program so a lost frame or overflow survives the reset. */
    sound_read = sound_write = 0;
    for (i = 0; i < 21; i++)
        sound_shadow[i] = 0;
    sound_fx_time = sound_fx_gate = sound_fx_restore = sound_retrigger = 0;
    sound_patch = 255;
    sound_patch_dirty = 0;
    sound_dirty = 1;
    fg_audio_state[0] = fg_audio_state[1] = fg_audio_state[2] = 0;
    fg_audio_state[3] = 0xe5;
    fg_audio_state[4] = 0x83;
    fg_audio_phase = 0;
}
