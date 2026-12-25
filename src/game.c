/* Shared session, lifecycle and frame dispatch. Included by both the PAL
 * program and the native logic tests. Time always advances by one PAL tick. */
#include "../build/houses/poses.h"
#include "player.c"
#include "combat.c"
#include "monsters.c"

/* $1F85..$1FF8. An alignment moves smoothly to the centre of its
 * destination cell. Reaching it must also work from odd PAL positions. */
static byte align_target(byte death)
{
    byte x = hero.x >> 3;
    if (session.house != CASTLE)
        return hero.x;
    if (death && (hero.y >> 3) == 5)
        return x == 22 || x == 23 ? 156 : hero.x;
    if (x >= 3 && x <= 5)
        return 52;
    return x >= 21 && x <= 23 ? 156 : hero.x;
}
static byte align_step(void)
{
    byte target = hero.warp;
    if (hero.x == target)
        return 0;
    if (distance(hero.x, target) < 3)
        hero.x = target;
    else if (hero.x < target)
        hero.x += 2;
    else
        hero.x -= 2;
    return 1;
}
static void die(void)
{
#ifndef MB_INVINCIBLE
    if (field.state != PLAY)
        return;
    field.state = DYING;
    field.timer = 14;
    field.final_pose = 0;
    field.floor = hero.y;
    if (session.house != CEMETERY)
    {
        static const byte floors[10] = {56, 96, 136, 216, 40, 72, 104, 144, 184, 216};
        byte n = session.house == DRACULA ? 0 : 4;
        byte last = n ? 9 : 3;
        while (n < last && floors[n] < (hero.y & 248))
            n++;
        if (floors[n] > hero.y)
            field.floor = floors[n];
    }
#endif
}
static void death_tick(void)
{
    if (field.final_pose == 1 && hero.y < field.floor)
    {
        hero.y += field.floor - hero.y > 1 ? 2 : 1;
        return;
    }
    if (field.final_pose == 1 && align_step())
        return;
    if (--field.timer)
        return;
    if (!field.final_pose)
    {
        hero.x &= 248;
        hero.warp = hero.y == field.floor ? align_target(1) : hero.x;
        hero.fire = 0;
        game_sound(22);
        game_sound(12);
    }
    if (field.final_pose < 3)
    {
        field.final_pose++;
        field.timer = field.final_pose == 3 ? 53 : 27;
        return;
    }
    field.dirty |= LIVES_DIRTY;
    if (--session.lives)
        field.state = RESTART;
    else
    {
        field.state = GAME_OVER;
        field.dirty |= OVER_DIRTY;
        field.released = 0;
        game_sound(21);
        game_sound(15);
    }
}
static void victory_tick(void)
{
    if (field.timer)
    {
        if (field.timer <= 64)
        {
            byte phase = (64 - field.timer) >> 4;
            if (session.house == DRACULA)
                foes.shape[0] = phase < 3 ? 8 + 2 * phase : 12;
            else if (session.house == CASTLE)
                foes.shape[0] = phase == 3 ? 41 : 34 + 2 * phase;
            else
                foes.shape[0] = phase == 3 ? 23 : 21 + phase;
        }
        if (!--field.timer)
        {
            foes.flags[0] = 0;
            add_score(0x10);
        }
        return;
    }
    if (field.bonus)
    {
        if (field.tick == 1 || field.tick == 3)
        {
            field.bonus--;
            add_score(1);
            field.dirty |= BONUS_DIRTY;
        }
    }
    else
    {
        field.state = EXITING;
        field.timer = session.house == DRACULA ? 25 : session.house == CASTLE ? 187 : 160;
        hero.warp = align_target(0);
        hero.walk = 0;
        hero.fire = 13;
    }
}
static void lifecycle(byte input)
{
    switch (field.state)
    {
    case DYING:
        death_tick();
        break;
    case EXTRA:
    {
        /* $2C75..$2CA0. Convert the cumulative waits to PAL to avoid
         * rounding each flash independently. The final palette stays on
         * for both waits at $2C93 and $2C98. */
        static const byte next[] = {155, 141, 127, 113, 99, 84, 70, 56, 42, 28};
        if (!--field.timer)
        {
            add_score(0x10);
            field.lit = 0;
            field.spent = 128 | 31; /* Hidden until the next cloud stop. */
            field.lamps_dirty = 31;
            field.state = PLAY;
        }
        else if (field.flash < 10 && field.timer == next[field.flash])
        {
            field.flash++;
            field.lamps_dirty |= FLASH_LAMPS;
        }
        break;
    }
    case VICTORY:
        victory_tick();
        break;
    case EXITING:
        if (align_step())
            break;
        /* $6187/$61E9. Ten 16-IRQ poses, then a 64 or 32 IRQ hold.
         * Three wait intervals of 13,13,14 ticks give exactly 40 PAL frames. */
        if (session.house != DRACULA && hero.walk < 10 && !--hero.fire)
        {
            hero.walk++;
            hero.fire = hero.walk % 3 == 2 ? 14 : 13;
        }
        if (!--field.timer)
            field.state = NEXT;
        break;
    case GAME_OVER:
        if (!(input & FIRE))
            field.released = 1;
        else if (field.released)
            field.state = MENU;
        break;
    }
}

static void new_game(void)
{
    memset(&session, 0, sizeof(session));
    session.lives = 3;
    session.difficulty = 1;
    session.house = DRACULA;
    /* $ca06 at $19aa after a cold one-player start. */
    session.rng = 0xe000;
    shots_fired = shots_rejected = enemy_hits = player_contacts = 0;
}
static void next_house(void)
{
    if (session.house == CEMETERY)
    {
        session.house = DRACULA;
        session.round++; /* Only the round byte wraps; table indices saturate. */
    }
    else
        session.house++;
}
/* $64ED and $67B0 select three cemetery layouts. Expand one tile
 * dictionary into navigation, the starting picture and its three palettes.
 * The two staging buffers turn back into tiles and collision cells in place.
 * Done once per load, never during play or when a life is lost. */
#define MAZE_CELLS (ROOM + 0x2d00)
#define MAZE_PALETTES (ROOM + 0x2e00)
#define FLOOR_PAGES (ROOM + 0x3400)
#define MAZE_COUNTS (ROOM + 0x3600)
static __noinline void expand_maze(void)
{
    byte level = session.round < 2 ? session.round : 2;
    word cell = 6, pos = 128;
    const byte *map = routes;
    memset(MAZE_COUNTS, 0, 12);
    for (byte y = 0; y < 25; y++)
    {
        for (byte x = 0; x < 28; x++)
        {
            byte id = level == 0 ? TILES[cell] : level == 1 ? GRID[pos] : *map++;
            const byte *p = routes + 700 + (word)id * 8;
            GRID[pos++] = p[0];
            TILES[cell] = p[4];
            if (cell & 1)
                INKS[cell >> 1] |= p[5] << 4;
            else
                INKS[cell >> 1] = p[5];
            byte page = cell >> 8;
            if (p[1] == 1)
                FLOOR_PAGES[(word)page * 128 + MAZE_COUNTS[page + 8]++] = cell;
            else if (p[1] >= 2)
            {
                byte group = page + (p[1] == 2 ? 0 : 4);
                byte index = group * 32 + MAZE_COUNTS[group]++;
                MAZE_CELLS[index] = cell;
                for (byte k = 0; k < 6; k++)
                    MAZE_PALETTES[(word)k * 256 + index] = p[k + 2];
            }
            cell++;
        }
        pos += 4;
        cell += 12;
    }
    /* Pad with a duplicate within the same page. This permits four
     * independent indexed stores in one loop without per-pixel branches. */
    for (byte i = 0; i < 4; i++)
    {
        byte *page = FLOOR_PAGES + (word)i * 128;
        byte n = MAZE_COUNTS[i + 8];
        while (n < 128)
            page[n++] = page[0];
    }
    /* The candle and its 4x4 illumination move with the crypt. */
    if (level)
        for (byte k = 11; k <= 14; k++)
        {
            byte *p = ROOM + read16(patches + k * 2);
            byte n = *p++;
            while (n--)
            {
                word value = read16(p) + 40 * level;
                p[0] = value;
                p[1] = value >> 8;
                p += 3;
            }
        }
}
static void enter_house(void)
{
    routes = ROOM + read16(INFO + 100);
    blade = ROOM + read16(INFO + 102);
    lamps = ROOM + read16(INFO + 104);
    patches = ROOM + read16(INFO + 106);
    boss_nodes = ROOM + read16(INFO + 268);
    wolf_nodes = ROOM + read16(INFO + 270);
    if (session.house == CEMETERY)
        expand_maze();
    field.bonus = FG_ROUND_BONUS(session.round);
}
static void reset_field(void)
{
    byte keep = field.bonus;
    memset(&field, 0, sizeof(field));
    memset(&hero, 0, sizeof(hero));
    memset(shots, 0, sizeof(shots));
    field.bonus = keep;
    field.armed = 1;
    field.lamps = LIGHTS;
    field.cloud_x = CLOUD_X;
    field.lock = 1;
    field.power = session.house == DRACULA;
    field.cell_count = field.power ? 2 : 0;
    field.drift = !field.power;
    field.moon = field.power ? 4 : 0;
    field.clouds = field.power ? 3 : session.house == CASTLE ? 13 : 16;
    field.cloud_delay = !field.power;
    field.palette = 1;
    field.color = 1;
    field.dirty = SCORE_DIRTY | LIVES_DIRTY | BONUS_DIRTY;
    field.blade_dirty = 1;
    for (byte i = 0; i < LIGHTS; i++)
    {
        field.lamp_x[i] = LAMP_X[i];
        field.lamp_y[i] = LAMP_Y[i];
        field.wick[i] = 4;
    }
    if (session.house == CEMETERY)
        field.lamp_y[0] = FG_ROUND_CANDLE_Y(session.round) * 8;
    fg_doors_init(&doors);
    hero.x = START_X;
    hero.y = START_Y;
    hero.pose = 2;
    init_monsters();
    field.state = PLAY;
}

static __noinline void play_frame(byte input)
{
    field.ticks++;
    if (++field.tick == 5)
        field.tick = 0;
    if (field.state != PLAY)
    {
        lifecycle(input);
        return;
    }
    if (!foes.pull)
    {
        move_player(input);
        if ((input & FIRE) && !hero.last_fire)
            fire_shot();
        if (!((hero.x | hero.y) & 1))
            pickups();
    }
    hero.last_fire = input & FIRE;
    if (field.state != PLAY)
        return;
    if (field.shot_count)
        move_shots();
    /* The 20 Hz timers count down independently of joystick, motion and
     * contacts. Split the work over different PAL frames. */
    if (field.tick == 0 || field.tick == 3)
    {
        difficulty_tick();
        move_cloud();
        if (field.lit)
            burn_lights();
        if (session.house == CASTLE)
            fg_doors_step(&doors, hero.y >> 3, session.round, session.difficulty);
        if (++field.step == 3)
        {
            field.step = 0;
            field.palette = (field.palette + 1) & 3;
            if (field.armed && !field.sword)
                field.blade_dirty = 1;
        }
    }
    move_monsters();
    if (field.state == PLAY)
        contacts();
}
