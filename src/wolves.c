/* $50ee..$567d. Keep graph coordinates independent of pose offsets.
 * All targets and detours use the original 8-pixel cell coordinates. */
#define WANDERING RETURNING
static void reserve_post(byte i, byte x, byte y)
{
    /* The packer sorted each row once, with the tie order from $5209. */
    const byte *index = wolf_nodes + 768 + 16;
    const byte *order = index + 192 + index[((y - 5) >> 2) * 32 + x];
    for (byte j = 0; j < 8; j++)
    {
        byte k = order[j];
        if (!(foes.occupied & bits[k]))
        {
            foes.occupied |= bits[k];
            foes.home[i] = k;
            return;
        }
    }
}

static byte wolf_node(byte i, byte x, byte y, byte node)
{
    const byte *posts = wolf_nodes + 768;
    byte px = hero.x >> 3, py = hero.y >> 3;
    byte tx, ty, d;
    if (foes.flags[i] & (RESTING | WANDERING))
    {
        byte near = distance(x, px) + distance(y, py);
        if (!field.power && near <= 12 + level_index(session.round, session.difficulty))
        {
            release_post(i);
            foes.flags[i] = ALIVE | PURSUIT;
            game_sound(2);
            goto chase;
        }
        if (--foes.wait[i])
        {
            if (foes.flags[i] & WANDERING)
                goto wander;
            return NONE;
        }
        if ((foes.flags[i] & RESTING) && !(node & 64))
            goto leave;
        foes.flags[i] = ALIVE;
    }
    else if (foes.flags[i] & PURSUIT)
    {
        /* $5185 leaves a descriptor in IY. Never substitute its animation
         * phase and bank number for the two coordinates of the player. */
        if (distance(y, py) < 10)
            goto chase;
        foes.flags[i] &= ~PURSUIT;
        foes.bypass[i] = 0;
    }
    else if ((node & 64) || ((node & 128) && foes.home[i] != NONE && posts[foes.home[i] * 2] == x &&
                             posts[foes.home[i] * 2 + 1] == y))
    {
        foes.wait[i] = node & 64 ? 1 : 4;
        foes.flags[i] = ALIVE | RESTING;
        foes.bypass[i] = 0;
        return NONE;
    }
    if (foes.home[i] == NONE)
        reserve_post(i, x, y);
    if (foes.home[i] == NONE)
        goto leave;
    tx = posts[foes.home[i] * 2];
    ty = posts[foes.home[i] * 2 + 1];
    goto target;
chase:
    tx = px;
    ty = py;
target:
    if (foes.bypass[i])
    {
        byte dir = foes.bypass[i];
        if (!(node & bits[dir >> 1]))
            return foes.dir[i];
        foes.bypass[i] = 0;
        return dir;
    }
    if (distance(y, ty) >= 4 || x == tx)
    {
        byte dir = y >= ty ? UP : DOWN;
        if (node & bits[dir >> 1])
            return dir;
        foes.bypass[i] = dir;
        tx = 13;
    }
    if (x < tx && (node & 1))
        return RIGHT;
    if (x > tx && (node & 4))
        return LEFT;
leave:
    release_post(i);
    foes.bypass[i] = 0;
    foes.flags[i] = ALIVE | WANDERING;
    foes.wait[i] = 3;
wander:
    /* Bound the original retry loop even for an invalid exit mask. */
    d = random_byte() & 3;
    for (byte k = 0; k < 4; k++)
    {
        if (node & bits[d])
            return d * 2;
        d = (d + 1) & 3;
    }
    return NONE;
}

static void wolf_pose(byte i, byte x, byte y)
{
    if ((foes.dir[i] & 2) || x < 7 || x >= 20)
        goto stand;
    byte gap = distance(x, hero.x >> 3);
    if (foes.flags[i] & PRONE)
    {
        if ((!session.round && gap < 6) ||
            (!shots[0].distance && !(session.round && shots[1].distance)))
            goto stand;
        return;
    }
    if (shots[0].distance && (shots[0].y >> 3) == y && gap >= 4)
    {
        if (session.round < 2)
            for (byte j = 1; j <= 6; j++)
                if (foes.flags[j] & PRONE)
                    return;
        foes.flags[i] |= PRONE;
    }
    return;
stand:
    foes.flags[i] &= ~PRONE;
}

static byte wolf(byte i)
{
    byte x = foes.base_x[i], y = foes.base_y[i], dir = foes.dir[i];
    if (!((x | y) & 7))
    {
        byte cx = x >> 3, cy = y >> 3;
        byte node = wolf_nodes[cell_at(cx, cy - 4)];
        if (node)
        {
            dir = wolf_node(i, cx, cy, node);
            if (dir == NONE || (dir == DOWN && cy == 23 && field.lit))
            {
                foes.clock[i] = 9;
                return 0;
            }
            foes.dir[i] = dir;
        }
        wolf_pose(i, cx, cy);
    }
    x += 2 * dx[dir];
    y += 2 * dy[dir];
    if (x < 8 || x > 200 || y < 40 || y > 216)
    {
        foes.dir[i] ^= 4;
        return 0;
    }
    foes.base_x[i] = x;
    foes.base_y[i] = y;
    byte phase = (++foes.phase[i] >> 2) & 1;
    if (foes.flags[i] & PRONE)
    {
        /* $545b. The drawn offset also applies to the contact mask. */
        foes.x[i] = dir == RIGHT ? x - 8 : x;
        foes.y[i] = y + 8;
        foes.shape[i] = (dir == RIGHT ? 30 : 32) + phase;
    }
    else
    {
        foes.x[i] = x;
        foes.y[i] = y;
        foes.shape[i] = wolf_walk[dir >> 1] + phase;
    }
    return !(foes.phase[i] & 1);
}
