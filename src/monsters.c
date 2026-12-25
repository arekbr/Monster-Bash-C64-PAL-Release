/* Actor clocks count PAL frames. A decision is taken only at a graph node,
 * with a bounded search even if the player is on the very same node. */
#include "dracula.c"
#include "flight.c"
#include "frankenstein_motion.c"

static void change_speed(byte quick)
{
    if (quick)
    {
        foes.slowdown = 0;
        if (session.house != DRACULA || session.round || field.hurry)
            foes.speed = 0;
    }
    else if (!field.hurry)
        foes.speed = session.house == CEMETERY && !field.speedup ? 2 : 1;
}

static byte population(void)
{
    byte r = session.round < 4 ? session.round : 3;
    return POPULATION[3 * r + field.phase];
}
static void spawn(byte i)
{
    static const byte bat_x[4] = {144, 168, 184, 40};
    static const byte bat_y[4] = {168, 96, 176, 120};
    static const byte bat_dir[4] = {LEFT, DOWN, 7, 7};
    static const byte spider_dir[8] = {RIGHT, LEFT, DOWN, LEFT, LEFT, DOWN, DOWN, RIGHT};
    byte j = i - 1;
    foes.flags[i] = ALIVE;
    foes.wait[i] = foes.phase[i] = 0;
    foes.home[i] = NONE;
    if (session.house == DRACULA)
    {
        foes.x[i] = bat_x[j];
        foes.y[i] = bat_y[j];
        foes.dir[i] = bat_dir[j];
        foes.shape[i] = j ? 14 : 16;
        foes.clock[i] = 6 + i;
        foes.base_y[i] = 0;
        foes.wait[i] = i == 1 ? 8 : 1;
        if (i == 1)
            foes.flags[i] |= PURSUIT;
    }
    else
    {
        foes.x[i] = foes.base_x[i] = SPAWNS[j * 2];
        foes.y[i] = foes.base_y[i] = SPAWNS[j * 2 + 1];
        if (session.house == CASTLE)
        {
            foes.bypass[i] = 0;
            foes.dir[i] = j & 1 ? LEFT : RIGHT;
            foes.shape[i] = wolf_walk[foes.dir[i] >> 1];
            foes.clock[i] = 90 + j * 3;
        }
        else
        {
            foes.dir[i] = spider_dir[j];
            foes.shape[i] = spider_walk[foes.dir[i] >> 1];
            static const byte start_delay[8] = {13, 4, 5, 16, 7, 8, 9, 10};
            foes.clock[i] = start_delay[j];
        }
    }
}

static void refill(void)
{
    /* $6764. Door records and perched bats are not population slots.
     * Count occupied actors before subtracting, including pending respawns. */
    byte n = 0;
    for (byte i = 1; i <= foes.limit; i++)
        if (foes.flags[i])
            n++;
    byte quota = population();
    for (byte i = 1; i <= foes.limit && n < quota; i++)
        if (!foes.flags[i])
        {
            spawn(i);
            n++;
        }
}

static void init_monsters(void)
{
    memset(&foes, 0, sizeof(foes));
    foes.x[0] = BOSS_X;
    foes.y[0] = BOSS_Y;
    foes.flags[0] = ALIVE;
    foes.home[0] = NONE;
    foes.dir[0] = LEFT;
    change_speed(0);
    byte n;
    if (session.house == DRACULA)
    {
        static const byte perch_x[5] = {72, 136, 48, 136, 72};
        static const byte perch_y[5] = {120, 16, 80, 120, 16};
        foes.count = 9;
        foes.limit = 4;
        n = session.round < 2 ? session.round + 2 : 4;
        foes.clock[0] = ((random_byte() & 63) + 8) * 5 / 2 - 4;
        foes.mood = 5;
        foes.shape[0] = 4;
        for (byte i = 0; i < 5; i++)
        {
            foes.x[5 + i] = perch_x[i];
            foes.y[5 + i] = perch_y[i];
            foes.shape[5 + i] = 20;
            foes.flags[5 + i] = ALIVE | RESTING;
        }
    }
    else if (session.house == CASTLE)
    {
        foes.count = foes.limit = n = 6;
        foes.clock[0] = 52;
        foes.shape[0] = 14;
        foes.mood = 2;
    }
    else
    {
        foes.count = foes.limit = 8;
        n = FG_ROUND_ENEMIES(session.round);
        foes.clock[0] = 3;
        foes.shape[0] = boss_walk[LEFT >> 1];
        foes.wait[0] = 16;
    }
    for (byte i = 1; i <= n; i++)
        spawn(i);
}

static void difficulty_tick(void)
{
    if (++field.subticks != 30)
        return;
    field.subticks = 0;
    /* $3862 and $3889 clobber A. The clock here is independent of callbacks. */
    if (++field.seconds == 11 && !field.speedup)
    {
        field.speedup = 1;
        /* $3932..$3964. Dracula stops avoiding the player. A charged
         * sword is independent of the grace period at the start of a life. */
        if (session.house == DRACULA && !field.sword)
            field.zone = field.power = 0;
        if (session.house == CEMETERY && foes.speed == 2)
            foes.speed = 1;
    }
    if (field.seconds == 30)
    {
        field.seconds = 0;
        if (field.phase == 2)
            return;
        if (++field.phase == 2)
        {
            field.hurry = 1;
            change_speed(1);
        }
        refill();
    }
}

static void release_post(byte i)
{
    if (foes.home[i] != NONE)
    {
        foes.occupied &= ~bits[foes.home[i]];
        foes.home[i] = NONE;
    }
}
static void hit_minion(byte i)
{
    if (foes.flags[i] & HIT)
        return;
    if (session.house == CASTLE)
        release_post(i);
    foes.flags[i] = HIT;
    foes.shape[i] = session.house == DRACULA ? 19 : session.house == CASTLE ? 23 : 24;
    foes.clock[i] = 10;
    add_score(session.round < 6 ? session.round + 1 : 6);
}

static void respawn(byte i)
{
    if (i > foes.limit)
    {
        field.dirty |= PERCH_DIRTY;
        foes.flags[i] = 0;
        return;
    }
    if (foes.flags[i] & HIT)
    {
        foes.flags[i] = HIDDEN;
        foes.clock[i] = 36;
        return;
    }
    /* $4464, $562a. A waiting actor already occupies one slot. */
    byte count = 0;
    for (byte j = 1; j <= foes.limit; j++)
        if (j != i && foes.flags[j])
            count++;
    if (count >= population())
    {
        foes.flags[i] = 0;
        return;
    }
    spawn(i);
    if (session.house == DRACULA)
    {
        byte left = hero.x < 112;
        foes.cursor ^= 1;
        foes.flags[i] = ALIVE | SIDE_ENTRY;
        foes.dir[i] = left ? RIGHT : LEFT;
        foes.x[i] = foes.cursor ? (left ? 0 : 208) : (left ? 24 : 184);
        foes.y[i] = foes.cursor ? 40 : 120;
        foes.shape[i] = left ? 14 : 16;
        foes.wait[i] = 24;
    }
    else if (session.house == CEMETERY)
    {
        /* $4464. Alternate the upper entrances and the opposite corner. */
        byte left = hero.x < 112, high = hero.y == 32;
        foes.cursor ^= 1;
        if (foes.cursor)
        {
            foes.x[i] = high ? (left ? 8 : 200) : (left ? 80 : 128);
            foes.y[i] = high ? 48 : 32;
        }
        else
        {
            left ^= 1;
            foes.x[i] = left ? 8 : 200;
            foes.y[i] = 216;
        }
        foes.dir[i] = left ? RIGHT : LEFT;
        foes.shape[i] = spider_walk[foes.dir[i] >> 1];
        foes.wait[i] = 8;
        foes.clock[i] = 8;
        return;
    }
    else
    {
        byte y = 184, x = hero.x;
        if (hero.y >= 144)
        {
            if ((hero.y >> 3) == 23 && field.power && hero.x >= 48 && hero.x < 168)
                x = foes.x[0];
            else
            {
                x = 104;
                y = 40;
            }
        }
        foes.dir[i] = x >= 104 ? RIGHT : LEFT;
        foes.shape[i] = wolf_walk[foes.dir[i] >> 1];
        foes.x[i] = foes.base_x[i] = x >= 104 ? 8 : 200;
        foes.y[i] = foes.base_y[i] = y;
    }
    foes.clock[i] = 3;
}

/* A wolf or spider leaves play on bumping into another monster. The
 * original $43f0 CP 6 missed the last two spiders. All active IDs count.
 * A returning spider has a short grace period against other spiders. */
static __noinline byte touch_pair(byte i, byte j)
{
    /* Every active pair overlaps in this central rectangle. Castle
     * silhouettes overlap farther along the floor, even for prone wolves.
     * The host test checks the bounds against every pair of masks. */
    if ((byte)(foes.y[i] - foes.y[j] + 4) <= 8)
    {
        byte reach = session.house == CASTLE ? 9 : 4;
        if ((byte)(foes.x[i] - foes.x[j] + reach) <= reach + reach)
            return 1;
    }
    byte a = foes.shape[i], b = foes.shape[j];
    if (session.house == CEMETERY)
    {
        /* Same row or column, even separation. Nibbles hold the last
         * overlapping offset, indexed from the left or top pose. */
        const byte *row = ROOM + 0x1240, *col = row + 32, *last = ROOM + 0x1300;
        byte x = foes.x[i], y = foes.y[i], u = foes.x[j], v = foes.y[j];
        if (y == v && !((x ^ u) & 1))
            return x < u ? u - x <= (last[row[a] | col[b]] & 15)
                         : x - u <= (last[row[b] | col[a]] & 15);
        if (x == u && !((y ^ v) & 1))
            return y < v ? v - y <= (last[row[a] | col[b]] >> 4)
                         : y - v <= (last[row[b] | col[a]] >> 4);
    }
    const byte *m = ROOM + (MASK_LO[a] | ((word)MASK_HI[a] << 8));
    const byte *n = ROOM + (MASK_LO[b] | ((word)MASK_HI[b] << 8));
    if (session.house == CASTLE)
        return wolf_overlap(i, j, m, n);
    return intersects(foes.x[i], foes.y[i], 16, m, foes.x[j], foes.y[j], 16, n);
}
static __noinline void resolve_monsters(byte i)
{
    for (byte p = 0; nearby[p] != NONE; p++)
    {
        byte j = nearby[p];
        if (i == j || (i && j && session.house == CEMETERY && foes.wait[i]))
            continue;
        if (touch_pair(i, j))
        {
            byte k = i ? i : j;
            if (session.house == CASTLE)
                release_post(k);
            foes.flags[k] = HIDDEN;
            foes.clock[k] = session.house == CASTLE ? 9 : 160;
            return;
        }
    }
}

static void monster_contacts(byte i)
{
    byte x = foes.x[i], y = foes.y[i];
    if (session.house == CASTLE)
        find_near(x + 23, y + 23, 47, 47);
    else
        find_near(x + 15, y + 15, 31, 31);
    /* The moving actor always appears in its own list. */
    if (nearby[1] != NONE)
        resolve_monsters(i);
}

#include "wolves.c"

static void portal(void)
{
    if (--foes.wait[0] == 8)
    {
        if (session.house == DRACULA)
        {
            static const byte warp[8] = {5, 26, 21, 26, 22, 6, 4, 6};
            byte target = foes.home[0];
            if (target == 7)
                target = (random_byte() & 1) | (field.power && hero.y >= 160 ? 2 : 0);
            foes.x[0] = warp[target * 2] * 8;
            foes.y[0] = warp[target * 2 + 1] * 8;
        }
        else
        {
            const byte *p = fg_doors_destination(foes.x[0] >> 3, foes.home[0]);
            foes.x[0] = p[0] * 8;
            foes.y[0] = p[1] * 8;
            fg_doors_close(&doors, p[0], session.round, session.difficulty);
        }
        game_sound(3);
    }
    else if (!foes.wait[0])
        foes.flags[0] = ALIVE | RETURNING;
}

static byte dracula_node(byte x, byte y)
{
    byte n = cell(x, y + 1) & 127;
    if (!n || !boss_nodes[n - 1])
        return foes.dir[0];
    n--;
    if (field.power && field.zone && !field.sword && (y == 6 || y == 26))
        field.power = field.zone = 0;
    byte code = dracula_route(UP, n);
    if ((code & 32) && !(foes.flags[0] & RETURNING))
    {
        static const byte candle[4] = {2, 4, 0, 1};
        byte goal = code & 7;
        if ((goal == 7 && !(field.lit & 20)) ||
            (goal < 4 && (distance(y, hero.y >> 3) < 10) == (field.power != 0) &&
             (y == 6 || !(field.lit & bits[candle[goal]]))))
        {
            foes.flags[0] |= PORTAL;
            foes.home[0] = goal;
            foes.wait[0] = 16;
            return NONE;
        }
    }
    foes.flags[0] &= ~RETURNING;
    return dracula_choose(n, x, y);
}

static byte castle_node(byte x, byte y)
{
    if (field.power && !field.sword && (y == 4 || y == 22))
        field.power = 0;
    if (foes.mood & 32)
    {
        if (--foes.wait[0])
            return NONE;
        foes.mood &= ~32;
        game_sound(19);
        return 8;
    }
    if (foes.mood & 1)
    {
        if (--foes.wait[0])
            return NONE;
        foes.mood &= ~1;
        return frank_choose(x, y, 5);
    }
    byte node = boss_nodes[cell_at(x, y - 4)];
    if (!node)
        return foes.dir[0];
    if (node & 128)
    {
        foes.mood |= 1;
        foes.wait[0] = field.power ? 4 : 1;
        return NONE;
    }
    byte dir = frank_choose(x, y, node);
    return dir == 8 ? NONE : dir;
}

static void tower_boss(void)
{
    byte x = foes.x[0], y = foes.y[0], dir = foes.dir[0];
    if (foes.flags[0] & PORTAL)
    {
        portal();
        return;
    }
    if (!((x | y) & 7))
    {
        if (foes.slowdown && !--foes.slowdown)
            change_speed(0);
        dir = session.house == DRACULA ? dracula_node(x >> 3, y >> 3) : castle_node(x >> 3, y >> 3);
        if (dir == NONE)
            return;
        foes.dir[0] = dir;
    }
    byte jump = dir == 8;
    if (jump)
        dir = DOWN;
    byte speed = session.house == CASTLE && session.round >= 2 ? 2 : 1;
    if (jump)
        speed *= 2;
    x += dx[dir] * speed;
    y += dy[dir] * speed;
    if (x < 8 || x > 200 || y < (session.house == DRACULA ? 48 : 32) || y > 208)
    {
        foes.dir[0] = dir ^ 4;
        return;
    }
    foes.x[0] = x;
    foes.y[0] = y;
    byte pose = session.house == DRACULA ? (dir < 4 ? 0 : 4) : jump ? 18 : (dir & 4) ? 14 : 10;
    foes.shape[0] = pose + ((++foes.phase[0] >> 1) & 2);
    if (session.house == CASTLE && !(foes.phase[0] & 1))
        monster_contacts(0);
}

/* $4088, $4123, $4300. Choose the longer axis (ties go to Y). A wall
 * starts a detour around its edge. Each actor keeps its preferred direction
 * until it has rounded the obstacle, even if the player changes position. */
static byte chase_direction(byte x, byte y)
{
    byte px = (hero.x >> 3) + 1, py = hero.y >> 3;
    byte h = px < x ? LEFT : RIGHT, v = py < y ? UP : DOWN;
    byte dir = distance(y, py) < distance(x, px) ? h : v;
    return field.power ? dir ^ 4 : dir;
}
static byte can_turn(byte x, byte y, byte dir)
{
    if ((dir == LEFT && x < 2) || (dir == RIGHT && x >= 25) || (dir == UP && y <= 4) ||
        (dir == DOWN && y >= 27))
        return 0;
    return open_path(x, y, dir);
}
static byte cemetery_direction(byte i, byte x, byte y)
{
    byte dir = foes.dir[i];
    if (foes.home[i] != NONE)
    {
        byte right = (dir - 2) & 7, left = (dir + 2) & 7;
        if (!can_turn(x, y, dir))
        {
            if (can_turn(x, y, right))
                return right;
            if (can_turn(x, y, left))
                return left;
            return can_turn(x, y, dir ^ 4) ? dir ^ 4 : NONE;
        }
        if (dir != foes.home[i])
            return can_turn(x, y, right) ? right : dir;
        foes.home[i] = NONE;
    }
    dir = chase_direction(x, y);
    if (!can_turn(x, y, dir))
    {
        foes.home[i] = dir;
        dir = (dir + 2) & 7;
        foes.dir[i] = dir;
        foes.shape[i] = i ? spider_walk[dir >> 1] : boss_walk[dir >> 1];
        return NONE;
    }
    if (!i && foes.wait[0])
        foes.wait[0]--;
    return dir;
}

static byte launch_tongue(byte x, byte y)
{
    byte dir = foes.dir[0], length = 2;
    if (x == hero.x >> 3)
    {
        dir = hero.y < foes.y[0] ? UP : DOWN;
        length = 6;
    }
    else if (y == hero.y >> 3)
    {
        dir = hero.x < foes.x[0] ? LEFT : RIGHT;
        length = 6;
    }
    if (dir == RIGHT)
        x++;
    if (dir == DOWN)
        y++;
    byte k;
    for (k = 0; k < length; k++)
    {
        x += dx[dir];
        y += dy[dir];
        if (y < 4 || y >= 29 || !pass(cell(x, y)))
            break;
    }
    foes.wait[0] = (random_byte() & 3) + 3;
    if (!k)
        return 0;
    foes.dir[0] = dir;
    foes.length = k;
    foes.tongue = 1;
    foes.tongue_tick = 4;
    foes.retract = 0;
    foes.shape[0] = boss_walk[dir >> 1];
    game_sound(3);
    return 1;
}
static void tongue_step(void)
{
    if (foes.pull)
    {
        /* Pull over several PAL ticks. There is no unbounded cell loop. */
        byte dir = foes.dir[0];
        if (dir & 2)
            hero.x = foes.x[0];
        else
            hero.y = foes.y[0];
        if (distance(hero.x, foes.x[0]) <= 8 && distance(hero.y, foes.y[0]) <= 8)
        {
            die();
            return;
        }
        hero.x -= 2 * dx[dir];
        hero.y -= 2 * dy[dir];
        if (++foes.pull == 40)
        {
            die();
            return;
        }
        if (!(foes.pull & 3) && foes.tongue > 1)
            foes.tongue--;
        return;
    }
    if (--foes.tongue_tick)
        return;
    foes.tongue_tick = 5;
    if (foes.retract)
        foes.tongue--;
    else if (foes.tongue < foes.length)
        foes.tongue++;
    else
    {
        foes.retract = 1;
        foes.tongue_tick = 16;
    }
}
static byte maze_actor(byte i)
{
    byte x = foes.x[i], y = foes.y[i];
    byte dir = foes.dir[i];
    if (!((x | y) & 7))
    {
        byte cx = x >> 3, cy = y >> 3;
        if (!i && foes.home[0] == NONE && !foes.wait[0])
        {
            /* $3CB8: the first pause only arms the attack. */
            if (foes.mood)
            {
                foes.mood = 0;
                if (launch_tongue(cx, cy))
                    return 0;
            }
            else
            {
                foes.mood = 1;
                foes.wait[0] = (random_byte() & 3) + 3;
            }
        }
        if (!i || !foes.wait[i])
        {
            dir = cemetery_direction(i, cx, cy);
            if (dir == NONE)
                return 0;
            foes.dir[i] = dir;
        }
        else if (!can_turn(cx, cy, dir))
        {
            foes.wait[i] = 0;
            return 0;
        }
    }
    foes.x[i] = x + dx[dir] * 2;
    foes.y[i] = y + dy[dir] * 2;
    foes.shape[i] =
        (i ? spider_walk[dir >> 1] : boss_walk[dir >> 1]) + ((++foes.phase[i] >> 1) & 1);
    if (i && foes.wait[i])
        foes.wait[i]--;
    return 1;
}
static void move_monsters(void)
{
    byte spiders_moved = 0;
    if (foes.flash)
        foes.flash--;
    if (foes.tongue)
        tongue_step();
    else if (foes.clock[0])
        foes.clock[0]--;
    else
    {
        /* 2 px per original visit at 20 Hz. Split tower motion into single
         * pixels. The cemetery uses 4 px/visit and splits them into pairs. */
        byte n = foes.speed + 1;
        foes.clock[0] = n - 1 + ((foes.phase[0] & 3) < n);
        if (session.house == CEMETERY)
        {
            if (maze_actor(0))
                monster_contacts(0);
        }
        else
            tower_boss();
    }
    for (byte i = 1; i <= foes.count; i++)
    {
        byte flags = foes.flags[i];
        if (!flags)
            continue;
        if (foes.clock[i])
        {
            foes.clock[i]--;
            continue;
        }
        if (!(flags & ALIVE))
        {
            respawn(i);
            continue;
        }
        if (i > foes.limit)
            continue;
        if (session.house == DRACULA)
        {
            foes.clock[i] = 6;
            fly(i);
        }
        else
        {
            foes.clock[i] = 4;
            if (session.house == CASTLE)
            {
                if (wolf(i))
                {
                    monster_contacts(i);
                    if ((foes.flags[i] & ALIVE) && field.lit && foes.base_y[i] >= 192)
                        hit_minion(i);
                }
            }
            else
            {
                /* Interleave path and mask work. A burst of simultaneous
                 * re-entries may put more than two visits on the same tick.
                 * Keep any excess due, instead of skipping a movement. */
                if (spiders_moved == 2)
                {
                    foes.clock[i] = 0;
                    continue;
                }
                spiders_moved++;
                if (i > 4)
                    foes.clock[i] = 2 + (foes.phase[i] & 1);
                if (maze_actor(i))
                    monster_contacts(i);
            }
        }
    }
}
