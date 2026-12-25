/* Every moving object goes through this contact path. The most common
 * result is separation in one axis, before looking up either frame mask. */
static __forceinline byte near_rect(byte x, byte y, byte w, byte h, byte u, byte v, byte a, byte b)
{
    return (byte)(x - u + w - 1) < w + a - 1 && (byte)(y - v + h - 1) < h + b - 1;
}
static __noinline byte intersects(byte ax, byte ay, byte ah, const byte *a, byte bx, byte by,
                                  byte bh, const byte *b)
{
    if (ay < by)
    {
        byte skip = by - ay;
        a += skip + skip;
        ah -= skip;
    }
    else
    {
        byte skip = ay - by;
        b += skip + skip;
        bh -= skip;
    }
    byte height = ah < bh ? ah : bh;
    if (ax > bx)
    {
        const byte *t = a;
        a = b;
        b = t;
    }
    byte shift = distance(ax, bx);
#ifdef MB_HOST
    do
    {
        if ((read16(a) >> shift) & read16(b))
            return 1;
        a += 2;
        b += 2;
    } while (--height);
    return 0;
#else
    row_count = height;
    row_shift = shift;
    left_rows = a;
    right_rows = b;
    __asm volatile { jsr test_rows }
    return row_hit;
#endif
}
static const byte *mask(byte n)
{
    return contact_data + (word)n * 32;
}
/* A foreground-only scratch list. Preserve the order of the records so
 * simultaneous contacts resolve identically for player, shots and actors.
 * No mask lookup or callback runs in the scan itself. */
static byte nearby[MAX_FOES + 1];
static __noinline void find_near(byte right, byte bottom, byte span_x, byte span_y)
{
    byte n = 0;
    /* Every house has slots 0..6. Unroll the fixed scan and test the
     * variable upper bound only for additional slots. */
#ifndef MB_HOST
#pragma unroll(full)
#endif
    for (byte i = 0; i < MAX_FOES; i++)
        if ((i < 7 || i <= foes.count) && (byte)(right - foes.x[i]) < span_x &&
            (byte)(bottom - foes.y[i]) < span_y && (foes.flags[i] & (ALIVE | PORTAL)) == ALIVE)
            nearby[n++] = i;
    nearby[n] = NONE;
}

static byte contacts_foe(byte x, byte y, byte height, byte shape, byte i)
{
    byte f = foes.shape[i];
    /* A regular shot occupies only the last two rows or columns of
     * its cell. Reject empty margins before shifting any mask rows. */
    if (shape == 26)
    {
        if (!near_rect(x + 1, y + 6, 6, 2, foes.x[i], foes.y[i], WIDTH[f], HEIGHT[f]))
            return 0;
    }
    else if (shape == 27)
    {
        if (!near_rect(x + 6, y + 1, 2, 6, foes.x[i], foes.y[i], WIDTH[f], HEIGHT[f]))
            return 0;
    }
    else if (!near_rect(x, y, 16, height, foes.x[i], foes.y[i], WIDTH[f], HEIGHT[f]))
        return 0;
    const byte *target = ROOM + (MASK_LO[f] | ((word)MASK_HI[f] << 8));
    byte u = foes.x[i];
    if (x < u + 16 && intersects(x, y, height, mask(shape), u, foes.y[i], HEIGHT[f], target))
        return 1;
    /* Only the prone wolf is wider than 16 pixels. The packer supplies
     * its remaining eight pixels as a second plane of eight word rows. */
    return WIDTH[f] > 16 && x > u &&
           intersects(x, y, height, mask(shape), u + 16, foes.y[i], 8, target + 16);
}
static byte wolf_overlap(byte i, byte j, const byte *m, const byte *n)
{
    byte a = foes.shape[i], b = foes.shape[j];
    byte x = foes.x[i], y = foes.y[i], u = foes.x[j], v = foes.y[j];
    byte h = HEIGHT[a], k = HEIGHT[b];
    if (!near_rect(x, y, WIDTH[a], h, u, v, WIDTH[b], k))
        return 0;
    if (distance(x, u) < 16 && intersects(x, y, h, m, u, v, k, n))
        return 1;
    if (WIDTH[a] > 16 && u > x && intersects(x + 16, y, h, m + 16, u, v, k, n))
        return 1;
    if (WIDTH[b] > 16 && x > u && intersects(x, y, h, m, u + 16, v, k, n + 16))
        return 1;
    return WIDTH[a] > 16 && WIDTH[b] > 16 && distance(x, u) < 8 &&
           intersects(x, y, h, m + 16, u, v, k, n + 16);
}

static void pickups(void)
{
    byte x = hero.x, y = hero.y;
    if ((relight() || (field.armed && !field.sword)) &&
        near_rect(x, y, 16, 16, 104, SWORD_Y, 16, 16) &&
        intersects(x, y, 16, mask(player_shape()), 104, SWORD_Y, 16, mask(24)))
        take_sword();
    for (byte i = 0; i < field.lamps; i++)
    {
        if ((field.spent | field.lit) & bits[i])
            continue;
        byte u = field.lamp_x[i], v = field.lamp_y[i];
        if (near_rect(x, y, 16, 16, u, v, 16, 16))
        {
            const byte *candle = session.house == CEMETERY
                                     ? ROOM + (MASK_LO[8] | ((word)MASK_HI[8] << 8))
                                     : mask(25);
            if (intersects(x, y, 16, mask(player_shape()), u, v, 16, candle))
                light(i);
        }
    }
}
static byte blocked(byte x, byte y)
{
    byte c = cell(x, y);
    return session.house == CEMETERY ? !pass(c) : (c & 128);
}
/* The low bit selects a charged shot. At $39BA..$39C8 the Z80
 * advances a second cell for a downward shot but misses the extra
 * column on the right. Probe the leading edge of both long shapes. */
static const delta probe_x[8] = {1, 2, 0, 0, -1, -1, 0, 0};
static const delta probe_y[8] = {0, 0, -1, -1, 0, 0, 1, 2};
static void fire_shot(void)
{
    byte super = field.sword == CHARGED && field.power;
    byte dir = hero.face, x = hero.x >> 3, y = hero.y >> 3, slot;
    if (dir == RIGHT)
        x++;
    if (dir == DOWN)
        y++;
    if (field.sword == IN_FLIGHT || (super && field.shot_count) ||
        blocked(x + dx[dir], y + dy[dir]) ||
        (super && (dir == RIGHT || dir == DOWN) &&
         blocked(x + probe_x[dir + 1], y + probe_y[dir + 1])))
    {
        shots_rejected++;
        return;
    }
    for (slot = 0; slot < 3; slot++)
        if (!shots[slot].distance)
            break;
    /* $0C55..$0C85. Only the third slot requires a direction change.
     * A previously freed first or second slot can fire straight away. */
    if (slot == 3 || (slot == 2 && dir == field.last_dir))
    {
        shots_rejected++;
        return;
    }
    Shot *s = shots + slot;
    s->dir = field.last_dir = dir;
    s->x = x * 8;
    s->y = y * 8;
    s->distance = 68;
    s->shape = (super ? 2 : 0) + ((dir & 2) != 0);
    field.shot_count++;
    shots_fired++;
    hero.fire = 11;
    if (super)
    {
        field.sword = IN_FLIGHT;
        field.blade_dirty = 1;
        change_speed(0);
        game_sound(5);
        game_sound(17);
    }
    else
        game_sound(18);
}
static void release_shot(byte slot)
{
    if (shots[slot].shape >= 2)
    {
        field.sword = PLAIN;
        field.power = 0;
        field.blade_dirty = 1;
    }
    shots[slot].distance = 0;
    field.shot_count--;
}
static void hit_boss(byte slot)
{
    /* $3EC8/$3A27: save the shot mode before cleanup. An actor-side hit
     * must not depend on the walking phase of the player. */
    byte super = shots[slot].shape >= 2;
    release_shot(slot);
    if (super)
    {
        field.state = VICTORY;
        field.timer = 96;
        field.armed = field.power = 0;
        field.blade_dirty = 1;
        foes.tongue = foes.pull = 0;
        for (byte i = 1; i <= foes.count; i++)
            foes.flags[i] = 0;
        if (session.house == DRACULA)
            field.dirty |= PERCH_DIRTY;
        hero.fire = 0;
        hero.pose = 1;
        game_sound(22);
        game_sound(14);
    }
    else
    {
        static const byte dracula_slow[12] = {2, 2, 3, 3, 4, 4, 5, 5, 6, 7, 8, 9};
        static const byte frank_slow[12] = {8, 7, 6, 5, 4, 3, 3, 2, 2, 1, 1, 1};
        byte index = level_index(session.round, session.difficulty);
        if (session.house == CEMETERY)
        {
            foes.flash = 12;
            foes.mood = 0;
        }
        else
        {
            foes.slowdown = session.house == CASTLE ? frank_slow[index] : dracula_slow[index];
            if (!field.hurry)
                foes.speed = 4;
        }
    }
}

/* $4237, $42bf. The body and the four tips have different masks.
 * Return the last visible segment after capture, counting from the mouth. */
static byte tongue_pose(byte dir, byte tip)
{
    static const byte ends[] = {18, 16, 19, 20};
    return tip ? ends[dir >> 1] : (dir & 2 ? 15 : 17);
}
static byte tongue_touches(byte x, byte y, byte w, byte h, byte shape)
{
    byte n = foes.tongue;
    if (!n)
        return 0;
    byte u = foes.x[0], v = foes.y[0];
    byte dir = foes.dir[0];
    if (dir == LEFT || dir == RIGHT)
    {
        u = dir ? u - n * 8 : u + 16;
        if (!near_rect(x, y, w, h, u, v, n * 8, 8))
            return 0;
        if (dir == LEFT)
            u = foes.x[0] - 8;
    }
    else
    {
        v = dir == UP ? v - n * 8 : v + 16;
        if (!near_rect(x, y, w, h, u, v, 8, n * 8))
            return 0;
        if (dir == UP)
            v = foes.y[0] - 8;
    }
    for (byte k = 1; k <= n; k++)
    {
        if (near_rect(x, y, w, h, u, v, 8, 8))
        {
            byte f = tongue_pose(dir, k == n);
            const byte *m = ROOM + (MASK_LO[f] | ((word)MASK_HI[f] << 8));
            if (intersects(x, y, h, mask(shape), u, v, 8, m))
                return k;
        }
        u += dx[dir] * 8;
        v += dy[dir] * 8;
    }
    return 0;
}

/* $3a3a..$3a44. Only the projectile processing this contact disappears.
 * A special shot occupies the whole pool, so both masks here are 8x8. */
static byte hit_another_shot(byte slot)
{
    Shot *s = shots + slot;
    for (byte j = slot + 1; j < 3; j++)
    {
        Shot *t = shots + j;
        if (t->distance && near_rect(s->x, s->y, 8, 8, t->x, t->y, 8, 8))
        {
            byte index, bit;
            if (s->x <= t->x)
            {
                index = s->shape * 32 + t->shape * 16 + 7 + t->y - s->y;
                bit = t->x - s->x;
            }
            else
            {
                index = t->shape * 32 + s->shape * 16 + 7 + s->y - t->y;
                bit = s->x - t->x;
            }
            if (shot_overlap[index] & bits[bit])
                return 1;
        }
    }
    return 0;
}
static void contacts(void)
{
    if (field.shot_count)
        for (byte j = 0; j < 3; j++)
        {
            Shot *s = shots + j;
            if (!s->distance)
                continue;
            byte x = s->x, y = s->y, shape = s->shape;
            byte h = shape == 3 ? 16 : 8, w = shape == 2 ? 16 : 8;
            if (field.shot_count > 1 && hit_another_shot(j))
            {
                release_shot(j);
                continue;
            }
            if (foes.tongue && tongue_touches(x, y, w, h, 26 + shape))
            {
                if (shape >= 2)
                    foes.tongue = foes.pull = 0;
                release_shot(j);
                continue;
            }
            find_near(x + w - 1, y + h - 1, w + 23, h + 23);
            for (byte p = 0; nearby[p] != NONE; p++)
            {
                byte i = nearby[p];
                if (!contacts_foe(x, y, h, 26 + shape, i))
                    continue;
                enemy_hits++;
                if (!i)
                {
                    hit_boss(j);
                    if (field.state == VICTORY)
                        return;
                }
                else
                {
                    if (shape < 2)
                        release_shot(j);
                    hit_minion(i);
                }
                break;
            }
        }
#ifndef MB_INVINCIBLE
    byte x = hero.x, y = hero.y;
    find_near(x + 15, y + 15, 39, 39);
    for (byte p = 0; nearby[p] != NONE; p++)
    {
        byte i = nearby[p];
        if (contacts_foe(x, y, 16, player_shape(), i))
        {
            if (hero.falling && i)
                hit_minion(i);
            else
            {
                player_contacts++;
                die();
                return;
            }
        }
    }
    if (foes.tongue && !foes.pull)
    {
        byte length = tongue_touches(x, y, 16, 16, player_shape());
        if (length)
        {
            foes.pull = 1;
            foes.tongue = length;
        }
    }
#endif
}
static void move_shots(void)
{
    static const byte speed[5] = {2, 1, 2, 1, 2};
    for (byte i = 0; i < 3; i++)
    {
        Shot *s = shots + i;
        if (!s->distance)
            continue;
        byte dir = s->dir;
        byte remaining = speed[field.tick];
        /* A shot can cross a cell boundary with one substep left. Test the
         * leading cell there, even when the previous position was not aligned. */
        while (remaining--)
        {
            if (!((s->x | s->y) & 7))
            {
                byte probe = dir + (s->shape >> 1);
                if (blocked((s->x >> 3) + probe_x[probe], (s->y >> 3) + probe_y[probe]))
                {
                    release_shot(i);
                    break;
                }
            }
            s->x += dx[dir];
            s->y += dy[dir];
            if (!--s->distance || s->x > (s->shape == 2 ? 208 : 216) || s->y < 16 ||
                s->y > (s->shape == 3 ? 216 : 224))
            {
                release_shot(i);
                break;
            }
        }
    }
}
