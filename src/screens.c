/* Full-screen cards use a private screen and font; gameplay graphics survive. */
__export volatile unsigned screen_frames;
static unsigned char screen_released;
__asm screen_irq
{
    pha;
    txa;
    pha;
    tya;
    pha
    lda $01;
    pha;
    lda #$35;
    sta $01
    lda #1;
    sta $d019
    jsr sound_irq
    inc screen_frames;
    bne counted;
    inc screen_frames+1
counted:
    pla;
    sta $01;
    pla;
    tay;
    pla;
    tax;
    pla;
    rti
}
static void screen_text(unsigned char x, unsigned char y, const char *text, unsigned char color)
{
    unsigned cell = (unsigned)y * 40 + x;
    while (*text)
    {
        unsigned char value = *text++;
        CARD_SCREEN[cell] = value >= 32 && value < 96 ? value - 32 : 0;
        ((volatile unsigned char *)0xd800)[cell++] = color;
    }
}
static void screen_clear(void)
{
    for (unsigned i = 0; i < 1000; i++)
    {
        CARD_SCREEN[i] = 0;
        ((volatile unsigned char *)0xd800)[i] = 1;
    }
}
static void screen_begin(void)
{
    __asm volatile
    {
        sei;
        lda #$35;
        sta $01
    }
    vic.intr_enable = 0;
    vic.spr_enable = 0;
    vic.color_border = vic.color_back = 0;
    game_text_mode(CARD_SCREEN, CARD_CHARSET);
    vic.color_back1 = 2;
    vic.color_back2 = 7;
    screen_clear();
    screen_frames = 0;
    screen_released = 0;
    *(void **)0xfffe = screen_irq;
    vic.ctrl1 = 0x1b;
    vic.raster = 248;
    vic.intr_ctrl = 15;
    vic.intr_enable = 1;
    __asm volatile
    {
        cli
    }
}
static unsigned char screen_fire(void)
{
    if (*(volatile unsigned char *)0xdc00 & 16)
        screen_released = 1;
    else if (screen_released)
        return 1;
    return 0;
}
static unsigned screen_clock(void)
{
    unsigned first, second;
    do
    {
        first = screen_frames;
        second = screen_frames;
    } while (first != second);
    return first;
}
static void screen_hold(unsigned duration)
{
    unsigned start = screen_clock();
    while ((unsigned)(screen_clock() - start) < duration)
        if (screen_fire())
            break;
}
#ifndef FRONTEND
static void screen_end(void)
{
    __asm volatile
    {
        sei
    }
    vic.intr_enable = 0;
    *(void **)0xfffe = raster_irq;
    game_text_mode(screen, bitmap);
    vic.color_back1 = 3;
    vic.color_back2 = 4;
}
static void round_card(unsigned char round, unsigned char warm)
{
    screen_begin();
    if (warm)
    {
        unsigned value = (unsigned)round + 1;
        char number[4];
        unsigned char n = 0;
        if (value >= 100)
        {
            number[n++] = '0' + value / 100;
            value %= 100;
        }
        if (n || value >= 10)
        {
            number[n++] = '0' + value / 10;
            value %= 10;
        }
        number[n++] = '0' + value;
        number[n] = 0;
        screen_text(14, 8, "ROUND", 7);
        screen_text(20, 8, number, 7);
        screen_text(12, 12, "THE MONSTERS WILL", 2);
        screen_text(10, 14, "CATCH YOU THIS TIME.", 2);
        screen_text(15, 17, "BE CAREFUL!", 7);
        game_sound(13);
        screen_hold(320);
    }
    else
    {
        screen_text(16, 8, "PLAYER 1", 7);
        screen_text(13, 12, "DRACULA HOUSE", 2);
        screen_text(15, 16, "GET READY", 1);
        game_sound(0);
        screen_hold(100);
    }
    screen_end();
}
#endif
