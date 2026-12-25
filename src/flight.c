/* $25fa..$28be. Check proximity on a row boundary. Between decisions
 * the bat keeps flying, including the alternating rise and fall. */
#define SIDE_ENTRY PRONE
static byte can_land(byte x, byte y)
{
    if (y == 2)
        return 1;
    if (y == 10)
        return (x >= 4 && x < 8) || (x >= 11 && x < 16) || (x >= 19 && x < 21);
    if (y == 15)
        return (x >= 3 && x < 12) || (x >= 15 && x < 24);
    return y == 20 && x >= 3 && x < 24 && (x & 7) >= 3;
}
static byte bat_turn(byte i, byte x, byte y)
{
    byte cx = x >> 3, cy = y >> 3, dir = foes.dir[i];
    byte px = hero.x >> 3, py = hero.y >> 3;
    if (foes.flags[i] & RESTING)
    {
        if (distance(cx, px) < 5 && distance(cy, py) < 5)
            return NONE;
        foes.flags[i] = ALIVE | RETURNING;
        foes.wait[i] = 16;
    }
    if (foes.flags[i] & RETURNING)
    {
        if (foes.wait[i])
        {
            foes.wait[i]--;
            foes.shape[i] = 14 + (++foes.phase[i] & 1);
            return NONE;
        }
        foes.flags[i] = ALIVE;
        foes.wait[i] = 24;
        return cy == 2 ? 5 : dir;
    }
    if (!(y & 7))
    {
        static const byte proximity[12] = {6, 8, 10, 13, 14, 15, 16, 17, 18, 19, 20, 21};
        byte range = proximity[session.round < 11 ? session.round : 11];
        if (distance(cx, px) < range && distance(cy, py) < range)
            foes.flags[i] = ALIVE | PURSUIT;
        else if (foes.flags[i] & SIDE_ENTRY)
        {
            if (cx != 9 && cx != 18)
                return dir;
            foes.flags[i] = ALIVE;
            foes.wait[i] = 24;
            return hero.dir & 2 ? 7 : 5;
        }
        if (!(x & 7) && can_land(cx, cy) && (cy == 2 || !(foes.flags[i] & PURSUIT) || dir < 5))
        {
            foes.shape[i] = 18;
            foes.flags[i] = ALIVE | RESTING;
            foes.clock[i] = 159;
            return NONE;
        }
        if (foes.flags[i] & PURSUIT)
        {
            if (py == cy)
                return px < cx ? LEFT : RIGHT;
            if (px == cx)
                return py < cy ? UP : DOWN;
            return px < cx ? (py < cy ? 3 : 5) : (py < cy ? 1 : 7);
        }
        if (cy == 26)
        {
            foes.wait[i] = 24;
            return 1;
        }
    }
    if (foes.flags[i] & SIDE_ENTRY)
        return dir;
    if (!--foes.wait[i])
    {
        dir = (dir + 3) & 7;
        foes.wait[i] = dir == DOWN ? 32 : 24;
    }
    if (!(x & 7) && ((dx[dir] < 0 && (cx == 1 || (cy < 9 && cx < 8))) ||
                     (dx[dir] > 0 && (cx == 25 || (cy < 9 && cx >= 19)))))
    {
        dir ^= 2;
        foes.wait[i] = 24;
    }
    return dir;
}
static void fly(byte i)
{
    static const byte pose[8] = {14, 16, 16, 14, 16, 16, 14, 14};
    byte x = foes.x[i], y = foes.y[i];
    byte dir = bat_turn(i, x, y);
    if (dir == NONE)
        return;
    if ((x < 2 && dx[dir] < 0) || (x > 206 && dx[dir] > 0))
        dir = (4 - dir) & 7;
    if ((y < 18 && dy[dir] < 0) || (y > 214 && dy[dir] > 0))
        dir = (8 - dir) & 7;
    if (dir != foes.dir[i])
    {
        foes.dir[i] = dir;
        foes.base_y[i] = 0;
        foes.phase[i]++;
    }
    /* Store the half-step separately. At $27a1 an upward turn could
     * shift the vertical speed down to zero and never start again. */
    byte first = foes.base_y[i] ^= 1;
    delta vx = dx[dir], vy = dy[dir];
    if (dir == RIGHT || dir == LEFT)
    {
        vx += vx;
        vy = first ? -1 : 1;
    }
    else if (first)
        vy += vy;
    else
        vy = -vy;
    foes.x[i] = x + vx;
    y += vy;
    foes.y[i] = y < 16 ? 16 : y > 216 ? 216 : y;
    foes.shape[i] = pose[dir] + (++foes.phase[i] & 1);
}
