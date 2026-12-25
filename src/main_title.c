#include <c64/vic.h>
#include <c64/cia.h>
#include <string.h>
#include "game_video.h"
#define FRONTEND 1
#pragma region(main,0x0900,0x4000,,,{code,data,bss,heap,stack})
#pragma heapsize(0)
#pragma stacksize(256)
#pragma section(title_screen, 0)
#pragma region(title_screen,0x4400,0x4800,,,{title_screen})
#pragma section(title_charset, 0)
#pragma region(title_charset,0x6000,0x6800,,,{title_charset})
#pragma data(title_screen)
static unsigned char title_screen[1024] = {0};
#pragma data(title_charset)
static unsigned char title_charset[2048] = {
#embed "../assets/frontend-charset.bin"
};
#pragma data(data)
static const unsigned char title_logo[96] = {
#embed "../assets/frontend-logo.bin"
};
static const unsigned char title_lightning[1000] = {
#embed "../assets/frontend-lightning.bin"
};
#include "sound.c"
#define CARD_SCREEN title_screen
#define CARD_CHARSET title_charset
#include "screens.c"
#include "title_loader.c"
#ifdef MB_SPARKLE
#include "title_scores.c"
#endif
enum { TITLE, CONTROLS, SCORES, CREDITS };
__export volatile unsigned char title_page, title_ready;

/* Add the credits punctuation and initials cursor to the title font only. */
static void title_font(void)
{
    static const unsigned char glyphs[][9] = {
        {'(' - 32, 0x10, 0x20, 0x40, 0x40, 0x40, 0x20, 0x10, 0},
        {')' - 32, 0x40, 0x20, 0x10, 0x10, 0x10, 0x20, 0x40, 0},
        {'/' - 32, 0x08, 0x08, 0x10, 0x20, 0x40, 0x80, 0x80, 0},
        {'^' - 32, 0x20, 0x70, 0xf8, 0x20, 0x20, 0, 0, 0},
    };
    for (unsigned char i = 0; i < sizeof(glyphs) / sizeof(glyphs[0]); i++)
        memcpy(title_charset + 8 * (unsigned)glyphs[i][0], glyphs[i] + 1, 8);
}

/* C connects PA2 to PB4. Drive only that column low and release it
 * before reading joystick 2 again. Ignore an already low PB4 (port 1). */
static unsigned char credits_key(void)
{
    if (!(cia1.prb & 16))
        return 0;
    cia1.pra = 0xfb;
    cia1.ddra = 4;
    unsigned char key = cia1.prb;
    cia1.ddra = 0;
    return !(key & 16);
}

#define TITLE_LINE(row, text, ink) screen_text((41 - sizeof(text)) / 2, row, text, ink)

static void title_credits(void)
{
    screen_clear();
    TITLE_LINE(2, "CREDITS", 7);
    TITLE_LINE(6, "ORIGINAL ARCADE GAME", 2);
    TITLE_LINE(7, "DESIGN AND PROGRAMMING", 1);
    TITLE_LINE(8, "STEVE HANAWA", 7);
    TITLE_LINE(10, "(C) SEGA 1982", 1);
#ifdef MB_SPARKLE
    TITLE_LINE(15, "SPARKLE LOADER BY SPARTA/OMG", 1);
#else
    TITLE_LINE(14, "KERNAL DISK LOADER", 1);
    TITLE_LINE(15, "EXOMIZER BY MAGNUS LIND", 1);
#endif
    TITLE_LINE(17, "BUILT WITH OSCAR64", 1);
    TITLE_LINE(22, "PRESS FIRE TO START", 7);
}

static void title_draw(unsigned char flash)
{
    screen_clear();
    if (flash)
    {
        memcpy(title_screen, title_lightning, 1000);
        for (unsigned i = 0; i < 1000; i++)
            ((volatile unsigned char *)0xd800)[i] = 9;
    }
    for (unsigned char y = 0; y < 4; y++)
        for (unsigned char x = 0; x < 24; x++)
        {
            unsigned cell = (unsigned)(y + 6) * 40 + x + 8;
            title_screen[cell] = title_logo[(unsigned)y * 24 + x];
            ((volatile unsigned char *)0xd800)[cell] = 9;
        }
    screen_text(13, 13, "DRACULA HOUSE", 2);
    screen_text(10, 15, "FRANKENSTEIN CASTLE", 2);
    screen_text(8, 17, "CHAMELEON MAN GRAVEYARD", 2);
    screen_text(11, 21, "PRESS FIRE TO START", 7);
#ifdef MB_SPARKLE
    TITLE_LINE(23, "LEFT SCORES   UP CREDITS   RIGHT HELP", 1);
#else
    TITLE_LINE(23, "UP CREDITS   RIGHT HELP", 1);
#endif
}
static void title_controls(void)
{
    screen_clear();
    screen_text(14, 3, "HOW TO PLAY", 7);
    screen_text(6, 7, "MOVE WITH JOYSTICK IN PORT 2", 1);
    screen_text(6, 10, "LIGHT A CANDLE", 7);
    screen_text(6, 12, "TAKE THE SWORD FOR SUPERZAP", 1);
    screen_text(6, 14, "FIRE TO SHOOT THE MONSTERS", 1);
    screen_text(6, 16, "DEFEAT THE MASTER OF EACH HOUSE", 2);
    screen_text(6, 18, "THREE HOUSES MAKE ONE ROUND", 1);
    TITLE_LINE(20, "C FOR CREDITS", 1);
    TITLE_LINE(22, "PRESS FIRE TO START", 7);
}
int main(void)
{
    __asm volatile
    {
        sei;
        lda #$35;
        sta $01
    }
    /* Keep CIA mask writes separate: a chained volatile assignment reads
     * the first ICR back, which clears pending flags and changes the value. */
    cia1.icr = 127;
    cia2.icr = 127;
    unsigned char pending = cia1.icr;
    pending = cia2.icr;
    cia1.ddra = 0;
    cia1.ddrb = 0;
#ifdef MB_SPARKLE
    scores_load();
    if (scores_receive())
        title_page = SCORES;
#endif
    unsigned char previous = 0;
    title_font();
    sound_init();
    sound_start();
    screen_begin();
#ifdef MB_SPARKLE
    if (title_page == SCORES)
        scores_draw();
    else
#endif
        title_draw(0);
    title_ready = 0xa5;
    unsigned last = screen_clock();
    unsigned since = last;
    unsigned char old_flash = 0;
    for (;;)
    {
        if (screen_fire())
        {
#ifdef MB_SPARKLE
            if (title_page == SCORES && score_entry < SCORE_COUNT)
            {
                screen_released = 0;
                scores_commit();
            }
            else
#endif
            {
                __asm volatile
                {
                    jmp title_load
                }
            }
        }
        unsigned now = screen_clock();
        if (now == last)
            continue;
        last = now;
        unsigned char held = ~cia1.pra & 15;
        unsigned char pressed = held & ~previous;
        previous = held;
        unsigned char page = title_page;
#ifdef MB_SPARKLE
        if (page == SCORES && score_entry < SCORE_COUNT)
        {
            scores_edit(pressed);
            continue;
        }
#endif
        if ((held & 1) || credits_key())
        {
            page = CREDITS;
            since = now;
        }
        else if (pressed & 8)
            page = page == SCORES || page == CREDITS ? TITLE : CONTROLS;
        else if (pressed & 4)
#ifdef MB_SPARKLE
            page = page == CONTROLS || page == CREDITS ? TITLE : SCORES;
#else
            page = TITLE;
#endif
        else if (page != SCORES && (unsigned)(now - since) >= 500)
            page = page == TITLE ? CONTROLS : page == CONTROLS ? CREDITS : TITLE;

        if (page != title_page)
        {
            title_page = page;
            since = now;
            if (page == CONTROLS)
                title_controls();
            else if (page == CREDITS)
                title_credits();
#ifdef MB_SPARKLE
            else if (page == SCORES)
                scores_draw();
#endif
            else
                title_draw(0);
            old_flash = 0;
        }
        if (title_page == TITLE)
        {
            unsigned phase = now - since;
            unsigned char flash = phase == 12 || phase == 72;
            if (flash != old_flash)
                title_draw(flash);
            old_flash = flash;
        }
    }
}
