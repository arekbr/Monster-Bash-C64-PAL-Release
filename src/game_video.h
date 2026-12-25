#ifndef MB_GAME_VIDEO_H
#define MB_GAME_VIDEO_H

static void game_text_mode(const char *screen, const char *font)
{
#ifdef MB_SPARKLE
    /* Keep Sparkle's IEC bus lock on the port latch. A VIC bank is selected
     * by pulling its two bits low through the corresponding outputs. */
    cia2.ddra = 0x3c | ((unsigned)screen >> 14);
    vic.ctrl1 = VIC_CTRL1_DEN | VIC_CTRL1_RSEL | 3;
    vic.ctrl2 = VIC_CTRL2_CSEL | VIC_CTRL2_MCM;
    vic.memptr = (((unsigned)screen >> 6) & 0xf0) | (((unsigned)font >> 10) & 0x0e);
#else
    vic_setmode(VICM_TEXT_MC, screen, font);
#endif
}

#endif
