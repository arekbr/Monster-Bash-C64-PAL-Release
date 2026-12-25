/* $2192..236B. The route table also serves player movement. */
static byte dracula_route(byte d, byte node)
{
    return routes[(word)node * 4 + (d >> 1)];
}
static byte dracula_guarded(byte code)
{
    return (code & 8) && !(code & 32) && (field.lit & bits[code & 7]);
}
static byte dracula_choose(byte node, byte x, byte y)
{
    byte d, code, carry, px = hero.x >> 3, py = hero.y >> 3, tries = 5;
    /* An aligned overlap has no horizontal or vertical bearing. */
    if (!field.power && x == px && y + 1 == py)
        return NONE;
L2192:
    if (field.power)
        goto L223E;
    if (foes.mood & 4)
        goto L21D1;
L21A0:
    if (!--tries)
        return NONE;
    foes.mood |= 4;
    if (y == 6 && (x == 4 || x == 22))
        d = x == 4 ? 0 : 4;
    else
    {
        if (x == px)
            goto L21D1;
        d = x < px ? 0 : 4;
    }
    if (foes.mood & 32)
    {
        foes.mood &= ~32;
        return d;
    }
    goto L233B;
L21D1:
    foes.mood &= ~4;
    if (y + 1 == py)
        goto L21A0;
    d = y + 1 < py ? 6 : 2;
    code = dracula_route(d, node);
    if (!code)
        return d;
    if (d == 6)
        goto L220F;
    if (code & 32)
        goto L2218;
    if (code & 8)
    {
        if (field.lit & (1 << (code & 7)))
            goto L236B;
        return d;
    }
L220F:
    if (x != px)
        goto L2192;
L2218:
    foes.mood |= 4;
    if (x == 9)
        return px == 1 ? 4 : 0;
    return px == 25 ? 0 : 4;
L223E:
    if (py >= 23)
    {
        if (y == 11)
            goto L225A;
        foes.mood &= ~4;
        carry = y >= 11;
        goto L22A7;
    }
    if (foes.mood & 4)
        goto L226D;
L225A:
    if (!--tries)
        return NONE;
    foes.mood |= 4;
    d = (random_byte() & 1) ? 0 : 4;
    goto L233B;
L226D:
    foes.mood &= ~4;
    carry = y + 1 < py;
    if (y + 1 != py)
        goto L22A7;
    d = (random_byte() & 1) ? 6 : 2;
    code = dracula_route(d, node);
    if (!code)
        return d;
    if (code & 160)
        return 255;
    if (dracula_guarded(code))
        goto L236B;
    return (d + 4) & 7;
L22A7:
    d = carry ? 2 : 6;
    if (py < 18 && y == 11 && (x < 5 || x >= 22))
        d = 6;
    code = dracula_route(d, node);
    if (!code)
        return d;
    if (d == 2)
    {
        if (code & 128)
        {
            if (y != 11)
                goto L225A;
            if (x != 1 && x != 25)
                return 255;
            foes.mood |= 4;
            return x == 1 ? 0 : 4;
        }
        if (code & 32)
        {
            foes.mood |= 4;
            return x == 4 ? 0 : 4;
        }
        if (dracula_guarded(code))
            goto L236B;
        return d;
    }
    if (y == 26 && (x == 1 || x == 25))
    {
        foes.mood |= 4;
        return x == 1 ? 0 : 4;
    }
    goto L225A;
L233B:
    code = dracula_route(d, node);
    if (code & 128)
        return 255;
    if (dracula_guarded(code))
        goto L236B;
    if ((px == 13 || px == 14) && (node == 4 || node == 5) && !(field.lit & 3))
        return d ^ 4;
    return d;
L236B:
    foes.mood &= ~4;
    if (y != 6)
        return 6;
    foes.mood |= 4;
    d = (foes.dir[0] + 4) & 7;
    if (d == 6)
        foes.mood &= ~4;
    return d;
}
