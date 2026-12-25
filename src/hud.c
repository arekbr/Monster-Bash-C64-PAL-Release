/* Eight six-pixel digits in six cells. Each cell has two independent
 * halves; cache their source digits so a carry redraws only changed cells. */
static const byte score_parts[528] = {
#embed "../build/houses/score.bin"
};
static byte previous_digits[6];

static __noinline void digit_pair(byte cell, byte first, byte second)
{
    byte key = (first << 4) | second;
    if (previous_digits[cell] == key)
        return;
    previous_digits[cell] = key;
    const byte *base = score_parts + (word)(cell < 3 ? cell : cell - 3) * 176;
    const byte *left = base + (word)first * 8;
    const byte *right = base + 88 + (word)second * 8;
    byte *tile = GLYPHS + ((word)115 + cell) * 8;
    for (byte i = 0; i < 8; i++)
        tile[i] = left[i] | right[i];
}
static void draw_score(void)
{
    byte a = session.score[0], b = session.score[1], c = session.score[2];
    byte u = a >> 4, v = a & 15, w = b >> 4, x = b & 15, y = c >> 4, z = c & 15;
    if (!u)
    {
        u = 10;
        if (!a)
        {
            v = 10;
            if (!w)
            {
                w = 10;
                if (!b)
                    x = 10;
            }
        }
    }
    digit_pair(0, u, v);
    digit_pair(1, v, w);
    digit_pair(2, w, x);
    byte lead = a | b;
    digit_pair(3, lead || y ? y : 10, lead || c ? z : 10);
    digit_pair(4, lead || c ? z : 10, lead || c ? 0 : 10);
    digit_pair(5, lead || c ? 0 : 10, 0);
}
static void hud_update(void)
{
    byte f = field.dirty;
    if (f & LIVES_DIRTY)
        paint(403, 176 + session.lives, 1);
    if (f & BONUS_DIRTY)
    {
        byte n = field.bonus, tens = 0;
        while (n >= 10)
        {
            n -= 10;
            tens++;
        }
        paint(435, tens ? 176 + tens : 160, 1);
        paint(436, 176 + n, 1);
        paint(437, 176, 1);
        paint(438, 176, 1);
    }
    if (f & OVER_DIRTY)
        for (byte i = 0; i < 4; i++)
        {
            paint(835 + i, 128 + "GAME"[i], 2);
            paint(915 + i, 128 + "OVER"[i], 2);
        }
    if (f & SCORE_DIRTY)
        draw_score();
    field.dirty &= CLOUD_DIRTY;
}
static void hud_init(void)
{
    memset(previous_digits, 255, sizeof(previous_digits));
    for (byte i = 0; i < 6; i++)
        paint(160 + i, 115 + i, 1);
    word value = (word)session.round + 1;
    paint(195, value >= 100 ? 176 + value / 100 : 160, 1);
    paint(196, value >= 10 ? 176 + (value / 10) % 10 : 160, 1);
    paint(197, 176 + value % 10, 1);
    hud_update();
}
