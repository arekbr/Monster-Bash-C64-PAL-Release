/* One movement and action path for all three houses. Positions are local
 * arcade pixels. The projection to VIC coordinates belongs to the display. */
#include "../assets/fg-doors.h"
#define FG_DOORS_PALETTE(owner, command) (field.doors_dirty |= ((command) < 14 ? 1 : 2))
#include "scene2_doors.c"
static FgDoors doors;

static void add_score(byte bcd)
{
    byte i = 3, carry = 0;
    do
    {
        byte value = session.score[--i];
        byte lo = (value & 15) + (bcd & 15) + carry;
        byte hi = (value >> 4) + (bcd >> 4);
        if (lo >= 10)
        {
            lo -= 10;
            hi++;
        }
        carry = hi >= 10;
        if (carry)
            hi -= 10;
        session.score[i] = (hi << 4) | lo;
        bcd = 0;
    } while (i && carry);
    field.dirty |= SCORE_DIRTY;
    /* In units of 100, both the middle and upper BCD bytes cross 10,000.
     * Check once here, including the last candle and the fixed house award. */
    if (!session.granted && session.lives < 6 && (session.score[0] || session.score[1]))
    {
        session.granted = 1;
        session.lives++;
        field.dirty |= LIVES_DIRTY;
    }
}

static void switch_color(byte color)
{
    if (color == field.color)
        return;
    field.color = color;
    field.color_dirty = 1;
    foes.flash = 12;
    game_sound(9);
}

static void at_node(byte x, byte y)
{
    static const byte power_zones[36] = {12, 16, 10, 17, 11, 18, 8, 19, 10, 19, 7, 20,
                                         13, 14, 10, 17, 12, 15, 8, 19, 11, 16, 7, 20,
                                         10, 17, 6,  21, 9,  18, 5, 22, 8,  19, 4, 23};
    if (session.house == CEMETERY)
    {
        if (y == 15)
        {
            if (x == 1)
                switch_color(0);
            else if (x == 25)
                switch_color(1);
        }
        else if (x == 13 && y == 27)
            switch_color(2);
        else if (session.round == 1 && y == 9)
        {
            if (x == 6 || x == 20)
                switch_color(x == 6);
        }
        else if (session.round >= 2 && y == 12 && (x == 7 || x == 19))
            switch_color(x == 7);
    }
    else if (field.armed && !field.power && !field.sword)
    {
        byte i = session.round > 5 ? 5 : session.round;
        i = session.house == DRACULA ? i >> 1 : i + 3;
        const byte *p = power_zones + i * 4;
        if (y >= p[0] && y < p[1] && x >= p[2] && x < p[3])
            field.zone = field.power = 1;
    }
}

static byte travel(byte x, byte y, byte request)
{
    if (session.house == CEMETERY)
    {
        if (y == 8 && ((!x && request == LEFT) || (x == 26 && request == RIGHT)))
        {
            hero.x = x ? 0 : 208;
            game_sound(4);
            return NONE;
        }
        return open_path(x, y, request) ? request : NONE;
    }
    byte n = cell(x, y) & 127;
    if (!n)
        return request == hero.dir || request == (hero.dir ^ 4) ? request : NONE;
    byte r = routes[(word)(n - 1) * 4 + (request >> 1)];
    if (r & 128 || r == 39)
        return NONE;
    if (r & 64)
        return r & 7;
    if ((r & 40) == 32)
    {
        static const byte destinations[16] = {5,  27, 21, 27, 22, 7, 4, 7,
                                              13, 23, 18, 27, 25, 5, 1, 9};
        if (hero.warp || (session.house == CASTLE && !fg_doors_lit(&doors, x)))
            return NONE;
        byte i = session.house == CASTLE ? 8 + (r & 7) : (r & 3) * 2;
        hero.x = destinations[i] << 3;
        hero.y = destinations[i + 1] << 3;
        hero.warp = 1;
        if (session.house == CASTLE)
            fg_doors_close(&doors, hero.x >> 3, session.round, session.difficulty);
        game_sound(4);
        return NONE;
    }
    if (r == 16 && session.house == CASTLE)
        hero.falling = 1;
    return request;
}

/* Index is the active-high port-2 nibble. Preserve all eight directions
 * through fire cancellation, then map diagonals exactly once ($0C28). */
static const byte direction_of[16] = {NONE,  UP, DOWN, NONE, LEFT, 3,    5,    NONE,
                                      RIGHT, 1,  7,    NONE, NONE, NONE, NONE, NONE};
static void move_player(byte input)
{
    byte request = direction_of[input & 15];
    byte x = hero.x >> 3, y = hero.y >> 3;
    if (hero.fire)
    {
        if ((request != NONE && request != hero.face) || !--hero.fire)
        {
            hero.fire = 0;
            hero.pose = 1;
        }
        else
            hero.pose = 16 + (hero.face >> 1) + (hero.fire > 5 ? 0 : 4);
        return;
    }
    if (!((hero.x | hero.y) & 7))
    {
        if (hero.falling && (cell(x, y) & 127))
            hero.falling = 0;
        if (!hero.falling)
        {
            at_node(x, y);
            if (request != NONE)
                request &= 6;
            if (request != UP)
                hero.warp = 0;
            if (request == NONE)
                return;
            hero.face = request;
            if (input & FIRE)
                return;
            request = travel(x, y, request);
            if (request == NONE)
                return;
            hero.face = hero.dir = request;
        }
    }
    /* Four pixels in five PAL frames. A drop uses double speed and stays
     * aligned to the same grid at the next junction. */
    if (!field.tick)
        return;
    if (hero.falling)
        hero.y += 2;
    else
    {
        hero.x += dx[hero.dir];
        hero.y += dy[hero.dir];
    }
    if (++hero.walk == 4)
    {
        hero.walk = 0;
        hero.pose = (hero.pose + 1) & 3;
    }
}
static byte player_shape(void)
{
    return hero.pose < 4 ? (hero.face << 1) + hero.pose : hero.pose;
}

static void refresh_lights(void)
{
    if (field.lamps > 1)
        field.lamps--;
    field.lit = field.spent = 0;
    for (byte i = 0; i < field.lamps; i++)
        field.wick[i] = 4;
    field.lamps_dirty = 31;
}
static byte relight(void)
{
    /* A set shrinks on each refill. Only the original five earn EXTRA. */
    static const byte sets[6] = {0, 1, 3, 7, 15, 31};
    return session.house == DRACULA && field.spent == sets[field.lamps];
}
static void take_sword(void)
{
    if (relight())
        refresh_lights();
    else if (field.armed && field.sword == PLAIN)
    {
        field.sword = CHARGED;
        field.power = field.blade_dirty = 1;
        change_speed(1);
        game_sound(6);
        game_sound(7);
    }
}
static void light(byte i)
{
    byte bit = bits[i];
    field.lit |= bit;
    field.lamps_dirty |= bit;
    field.burn[i] = session.house == DRACULA ? FG_ROUND_CANDLE_A(session.round)
                                             : FG_ROUND_CANDLE_OTHER(session.round);
    field.wick[i] = 3;
    /* At $2C43 only the complete first-house set frees the cloud. */
    if (session.house != DRACULA || field.lit == 31)
        field.lock = 0;
    if (!field.armed)
    {
        field.armed = field.blade_dirty = 1;
        if (field.sword != IN_FLIGHT)
            field.sword = PLAIN;
    }
    add_score(1);
    game_sound(8);
    if (field.lit == 31)
    {
        field.state = EXTRA;
        field.timer = 156;
        field.flash = 0;
        game_sound(16);
    }
}
static void burn_lights(void)
{
    for (byte i = 0; i < field.lamps; i++)
    {
        byte bit = bits[i];
        if (!(field.lit & bit) || (field.burn[i] && field.burn[i]--))
            continue;
        field.lamps_dirty |= bit;
        field.burn[i] = session.house == DRACULA ? FG_ROUND_CANDLE_A(session.round)
                                                 : FG_ROUND_CANDLE_OTHER(session.round);
        if (--field.wick[i])
            continue;
        field.lit &= ~bit;
        field.spent |= bit;
        if (session.house == CASTLE)
            continue;
        /* $2BD8 used to hide a zero without committing the decrement. */
        if (field.bonus)
        {
            field.bonus--;
            field.dirty |= BONUS_DIRTY;
        }
        if (!field.lit && field.drift == 0)
        {
            field.armed = field.power = 0;
            field.blade_dirty = 1;
            change_speed(0);
            game_sound(5);
        }
    }
}
static void move_cloud(void)
{
    if (field.clouds)
    {
        field.clouds--;
        return;
    }
    field.clouds = field.cloud_delay ? 8 : CLOUD_SPEED;
    field.cloud_delay = 0;
    if (field.moon_delay)
        field.moon_delay--;
    else if (field.anchor && field.moon != field.anchor - 1)
    {
        if (field.moon < field.anchor - 1)
            field.moon++;
        else
            field.moon--;
        field.moon_delay = 1;
        field.dirty |= CLOUD_DIRTY;
    }
    if (!field.drift)
    {
        if (field.lock)
            return;
        field.drift = 1;
        field.cell_count = 0;
    }
    field.cloud_x += 2;
    if (field.cloud_x == 224)
    {
        field.cloud_x = 232; /* -24 in the local pixel system */
        field.lock = 1;
        return;
    }
    if (field.cloud_x & 7)
        return;
    if (++field.cell_count == 3)
    {
        field.cell_count = 0;
        if (field.bonus)
        {
            field.bonus--;
            field.dirty |= BONUS_DIRTY;
        }
    }
    byte x = field.cloud_x >> 3;
    if (x == LOCK_X - 2)
    {
        field.anchor = 5;
        field.moon_delay = 1;
        /* $6CEE spares the player on the first pass of each life. */
        if (field.covered_once)
            field.power = 0;
        field.covered_once = 1;
        if (!field.lit)
        {
            field.armed = 0;
            field.blade_dirty = 1;
        }
        change_speed(0);
        game_sound(5);
        game_sound(11);
    }
    else if (x == LOCK_X - 1)
    {
        field.drift = 0;
        if (field.spent && (session.house != DRACULA || (field.spent & 128)))
            refresh_lights();
    }
    else if (x == LOCK_X)
    {
        field.anchor = 1;
        field.armed = field.blade_dirty = 1;
        if (field.sword != IN_FLIGHT)
            field.sword = PLAIN;
        game_sound(10);
    }
}
