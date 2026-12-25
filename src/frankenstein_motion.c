/* Frankenstein, $4B73..4ED1. Bit masks describe doors, ledges,
 * direction choices and diversion posts on the castle graph. */
static byte frank_choose(byte x, byte y, byte node)
{
    byte px = hero.x >> 3, py = hero.y >> 3, dir, mask, tries = 4;
    const byte *p;
    if (field.power)
        foes.mood &= ~2;
    else
        foes.mood |= 2;
    if (foes.mood & 2)
        goto chase_doors;
    if ((node & 96) && fg_doors_lit(&doors, x))
    {
        p = fg_doors_destination(x, node);
        if ((unsigned char)(p[1] + 1) != py)
            goto teleport;
    }
    if (py < 24)
    {
        if (node & 8)
            goto down;
        if (node & 16)
            goto edge;
        goto away;
    }
    if (node & 2)
        goto up;
    if (y == 5 && (node & 16))
        goto edge;
    goto away;
edge:
    py = hero.y >> 3; /* Source $4CBA rereads real Y after the candle substitution. */
    if (y != 22)
        goto long_jump;
    if (py != 23)
    {
        if (field.power)
            goto away;
        goto long_jump;
    }
    if (field.sword == IN_FLIGHT)
        goto short_jump;
    if (!(field.power))
        goto short_jump;
    if (x < 13)
    {
        if (px >= 6)
            return NONE;
    }
    else if (px < 20)
        return NONE;
short_jump:
    foes.wait[0] = 1;
    goto jump;
long_jump:
    foes.wait[0] = 8;
jump:
    foes.mood |= 32;
    dir = 8;
    goto set_vector;
away:
    mask = node & 5;
    if (mask != 5)
        goto only_horizontal;
    if (px < x)
        goto right;
    goto left;
down:
    if (y == 22 && (field.power))
        goto away;
    dir = 6;
    goto set_vector;
up:
    dir = 2;
    goto set_vector;
right:
    dir = 0;
    goto set_vector;
left:
    dir = 4;
    goto set_vector;
chase_doors:
    if (node & 96)
    {
        p = fg_doors_destination(x, node);
        if (distance(y, py) >= distance((unsigned char)(p[1] + 1), py) && fg_doors_lit(&doors, x))
        {
            foes.mood &= ~24;
            goto teleport;
        }
    }
chase:
    if (!--tries)
        return NONE;
    if (foes.mood & 24)
    {
        if (foes.mood & 8)
        {
            if (!(node & 1))
                goto detour;
            foes.mood &= ~72;
            goto right;
        }
        if (!(node & 4))
            goto detour;
        foes.mood &= ~80;
        goto left;
    }
    if (py >= 24 && (field.lit))
        py = 23;
    if ((unsigned char)(py - 1) == y)
    {
        if (px >= x)
        {
            if (node & 1)
                goto right;
            foes.mood |= 8;
        }
        else
        {
            if (node & 4)
                goto left;
            foes.mood |= 16;
        }
        goto detour;
    }
    if ((unsigned char)(py - 1) < y)
    {
        if (node & 2)
            goto up;
        if (x < 7)
            goto right;
        goto left;
    }
    if (node & 16)
        goto edge;
    if (node & 8)
        goto down;
    mask = node & 5;
    if (mask != 5)
        goto only_horizontal;
    if (node & 96)
        return foes.dir[0];
    if (x == 4)
        goto left;
    if (x == 22)
        goto right;
    /* The row 12 detour reverses the horizontal comparison for playerX 9..17. */
    if (y == 12 && (unsigned char)(px - 9) < 9)
    {
        if (px < x)
            goto right;
        goto left;
    }
    if (px < x)
        goto left;
    goto right;
only_horizontal:
    if (mask & 1)
        goto right;
    goto left;
detour:
    if (y == 4)
    {
        if (node & 8)
            goto down;
        if (node & 16)
            goto edge;
    }
    if (!(foes.mood & 64) && (node & 2))
        goto up;
    if (node & 8)
        goto down;
    if (x == 25 && y == 22)
        foes.mood &= ~8;
    if (y != 26)
        goto edge;
    foes.mood ^= 24;
    goto chase;
teleport:
    foes.home[0] = node;
    foes.flags[0] |= PORTAL;
    foes.wait[0] = 16;
    return NONE;
set_vector:
    return dir;
}
