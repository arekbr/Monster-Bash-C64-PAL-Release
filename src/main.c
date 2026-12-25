// Monster Bash for the PAL Commodore 64
// Original arcade game designed and programmed by Steve Hanawa. (C) SEGA 1982.
// Sparkle loader by Sparta/OMG. Built with Oscar64.

/* One resident PAL program. Sparkle replaces only $6000..$97ff in play. */
#include <c64/vic.h>
#include <c64/cia.h>
#include "game_video.h"
#include "game.h"

#pragma region(main,0x0900,0x3700,,,{code,data})
#pragma region(state,0x3700,0x3e80,,,{bss})
#pragma region(work,0x3e80,0x4000,,,{heap,stack})
#pragma region(upper,0x9800,0xd000,,,{code,data})
#pragma region(high,0xf000,0xfff0,,,{code,data})
#pragma heapsize(0)
#pragma stacksize(384)
#pragma section(card_font,0)
#pragma region(card_font,0x4000,0x4200,,,{card_font})
#pragma section(sprites,0)
#pragma region(sprites,0x4800,0x5400,,,{sprites})
#pragma data(sprites)
__export const byte player_sprites[48*64] = {
#embed "../assets/player-sprites.bin"
};
#pragma data(card_font)
__export const byte card_charset[512] = {
#embed 512 0 "../assets/frontend-charset.bin"
};
#pragma section(poses,0)
#pragma region(poses,0x5640,0x5f80,,,{poses})
#pragma data(poses)
__export const byte poses[37*64] = {
#embed "../assets/projectile-sprites.bin"
#embed "../assets/firing-sprites.bin"
#embed "../assets/death-sprites.bin"
};
#pragma data(data)
static const byte contact_data[960] = {
#embed "../build/houses/contacts.bin"
};
#define screen ((byte *)0x4400)
#define bitmap GLYPHS
#define CARD_SCREEN screen
#define CARD_CHARSET card_charset

#include "sound.c"
#include "mask_rows.c"
#include "game.c"
#include "raster.c"
#define raster_irq cs_raster_irq
#include "screens.c"
#include "video.c"

__export volatile byte load_error, loading;
#ifdef MB_SPARKLE
#include "sparkle_transfer.h"
#include "score_handoff.h"
static void submit_score(void)
{
    for (byte i = 0; i < 3; i++)
        score_handoff_points[i] = session.score[i];
    score_handoff_marker[0] = 'M';
    score_handoff_marker[1] = 'B';
    score_handoff_marker[2] = 'H';
    score_handoff_marker[3] = 'S';
    __asm volatile
    {
        lda #0
        jmp sparkle_transfer
    }
}
static __noinline void load_house(void)
{
    loading = session.house + 1;
    INFO[0] = 0;
    __asm volatile
    {
        cld
        lda $02
        pha
        lda $03
        pha
        lda $04
        pha
        lda loading
        jsr $019c
        pla
        sta $04
        pla
        sta $03
        pla
        sta $02
    }
    loading = 0;
}
#else
#include "kernal.h"
static __noinline void load_house(void)
{
    loading = session.house;
    INFO[0] = 0;
    __asm volatile { jsr kernal_house }
    loading = 0;
}
#endif

static void blank(void)
{
    __asm volatile
    {
        sei
        lda #$35
        sta $01
    }
    char_game_ready = 0;
    vic.intr_enable = 0;
    vic.intr_ctrl = 15;
    vic.ctrl1 = 0;
    vic.spr_enable = 0;
    vic.color_border = vic.color_back = 0;
    *(volatile byte *)0xd418 = 0;
}

static __noinline void run_field(void)
{
    reset_field();
    video_init();
    sound_start();
    cs_irq_stage = 0;
    byte last = irq_frame;
    char_game_ready = 0xa5;
    fg_platform_init();
    while (field.state != RESTART && field.state != NEXT && field.state != MENU)
    {
        byte now;
        do
            now = irq_frame;
        while (now == last);
        missed_frames += (byte)(now - last - 1);
        last = now;
        play_frame(~cia1.pra & 31);
        video_frame();
        if (now != irq_frame)
            late_frames++;
        logic_frames++;
    }
    /* A last life, house exit or menu request can finish above the border.
     * Let the current frame reach the SID interrupt before blanking it. */
    while (cs_irq_stage)
        ;
    blank();
}

int main(void)
{
    blank();
    cia1.icr = 127;
    cia2.icr = 127;
    byte pending = cia1.icr;
    pending = cia2.icr;
    cia1.ddra = 0;
    cia1.ddrb = 0;
    *(void **)0xfffa = cs_raster_nmi;
    __asm volatile { jsr init_shifts }
    new_game();
    byte warm = 0;
    for (;;)
    {
        load_house();
        if (INFO[0] != 'M' || INFO[1] != 'B' || INFO[2] != 'H' || INFO[3] != session.house)
        {
            load_error = session.house;
            vic.color_border = 2;
            for (;;)
                ;
        }
        enter_house();
        if (session.house == DRACULA)
        {
            sound_init();
            round_card(session.round, warm);
            warm = 1;
            blank();
        }
        do
        {
            sound_init();
            run_field();
        } while (field.state == RESTART);
        if (field.state == MENU)
        {
#ifdef MB_SPARKLE
            submit_score();
#else
            new_game();
            warm = 0;
#endif
        }
        else
            next_house();
    }
}
