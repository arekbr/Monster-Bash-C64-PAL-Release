/* The live game has one owner. Only the data at ROOM changes across houses. */
#ifndef MB_GAME_H
#define MB_GAME_H
#include <string.h>
#include <stdbool.h>
typedef signed char delta;
#ifdef MB_HOST
typedef unsigned char byte;
typedef unsigned short word;
#endif
#include "../assets/fg-round-rules.h"
/* The round counter wraps as a byte. Lookup tables saturate independently. */
#define ROUND_VALUE(t, r) ((t)[(r) < 6 ? (r) : 5])
#define FG_ROUND_BONUS(r) ROUND_VALUE(fg_round_bonus, r)
#define FG_ROUND_CANDLE_A(r) ROUND_VALUE(fg_round_candle_a, r)
#define FG_ROUND_CANDLE_OTHER(r) ROUND_VALUE(fg_round_candle_other, r)
#define FG_ROUND_ENEMIES(r) ROUND_VALUE(fg_round_cemetery_enemies, r)
#define FG_ROUND_CANDLE_Y(r) fg_round_cemetery_candle[((r) < 2 ? (r) : 2) * 2 + 1]

#ifdef MB_HOST
#define __noinline
#define __forceinline inline
#define __export
extern byte house_data[0x3800], contact_data[960];
#define ROOM house_data
#else
#define ROOM ((byte *)0x6000)
#endif

/* tools/houses.py lays out identical fixed offsets followed by variable-length
 * records. Do not cast unaligned offsets to word pointers in the host build. */
#define GLYPHS ROOM
#define TILES (ROOM + 0x1600)
#define INKS (ROOM + 0x1a00)
#define GRID (ROOM + 0x1c00)
#define INFO (ROOM + 0x2000)
#define START_X INFO[4]
#define START_Y INFO[5]
#define BOSS_X INFO[6]
#define BOSS_Y INFO[7]
#define CLOUD_X INFO[8]
#define LOCK_X INFO[9]
#define CLOUD_SPEED INFO[10]
#define SWORD_Y INFO[11]
#define LIGHTS INFO[12]
#define INK_A INFO[14]
#define INK_B INFO[15]
#define MOON_X INFO[16]
#define ROOFS INFO[17]
#define ROOF_X (INFO + 18)
#define ROOF_INK (INFO + 21)
#define LAMP_X (INFO + 24)
#define LAMP_Y (INFO + 29)
#define POPULATION (INFO + 34)
#define SKY_INK (INFO + 46)
#define MOON_INK (INFO + 51)
#define SWORD_CELLS (INFO + 56)
#define LAMP_CELLS (INFO + 64)
#define SPAWNS (INFO + 84)
#define WIDTH (INFO + 108)
#define HEIGHT (INFO + 148)
#define MASK_LO (INFO + 188)
#define MASK_HI (INFO + 228)
static word read16(const byte *p)
{
    return p[0] | ((word)p[1] << 8);
}

#define RIGHT 0
#define UP 2
#define LEFT 4
#define DOWN 6
#define NONE 255
#define FIRE 16
#define PLAY 1
#define DYING 2
#define VICTORY 3
#define EXITING 4
#define RESTART 5
#define NEXT 6
#define GAME_OVER 7
#define MENU 8
#define EXTRA 9
#define PLAIN 0
#define CHARGED 1
#define IN_FLIGHT 2

typedef struct
{
    byte score[3], lives, granted, round, difficulty, house;
    word rng;
} Session;

typedef struct
{
    byte x, y, dir, face, pose, walk, fire, warp, falling, last_fire;
} Player;

typedef struct
{
    byte x, y, dir, shape, distance;
} Shot;

/* The first slot belongs to the boss. Direct arrays keep loop indices in X
 * and avoid indirect addressing while gathering sprites or looking for hits. */
#define MAX_FOES 10
#define ALIVE 1
#define HIT 2
#define HIDDEN 4
#define RESTING 8
#define PRONE 16
#define PURSUIT 32
#define PORTAL 64
#define RETURNING 128
typedef struct
{
    byte x[MAX_FOES], y[MAX_FOES], dir[MAX_FOES], shape[MAX_FOES];
    byte flags[MAX_FOES], clock[MAX_FOES], wait[MAX_FOES], phase[MAX_FOES];
    byte base_x[MAX_FOES], base_y[MAX_FOES], home[MAX_FOES], count, limit, cursor, slowdown, speed,
        mood;
    byte tongue, length, retract, pull, tongue_tick, flash, occupied;
    byte bypass[7];
} Monsters;

typedef struct
{
    byte state, timer, tick, step, cloud_x, floor, released, final_pose;
    byte lit, spent, lamps, lamp_x[5], lamp_y[5], wick[5], burn[5];
    byte armed, sword, power, zone, palette, moon, clouds, drift, lock, cell_count;
    byte phase, seconds, subticks, hurry, speedup, color, covered_once;
    byte bonus, dirty, lamps_dirty, blade_dirty, color_dirty, doors_dirty;
    byte shot_count, last_dir, cloud_delay, moon_delay, anchor;
    word ticks;
    byte flash;
} Playfield;

__export Session session;
__export Playfield field;
__export Player hero;
__export Shot shots[3];
__export Monsters foes;
__export word shots_fired, shots_rejected, enemy_hits, player_contacts;
static const byte *routes, *blade, *lamps, *patches, *boss_nodes, *wolf_nodes;
static const byte bits[8] = {1, 2, 4, 8, 16, 32, 64, 128};
static const delta dx[8] = {1, 1, 0, -1, -1, -1, 0, 1};
static const delta dy[8] = {0, -1, -1, -1, 0, 1, 1, 1};

#define SCORE_DIRTY 1
#define LIVES_DIRTY 2
#define BONUS_DIRTY 4
#define OVER_DIRTY 8
#define PERCH_DIRTY 16
#define CLOUD_DIRTY 32
#define FLASH_LAMPS 128
#define DRACULA 1
#define CASTLE 2
#define CEMETERY 3

static byte distance(byte a, byte b)
{
    return a < b ? b - a : a - b;
}
static byte level_index(byte round, byte difficulty)
{
    word index = (word)round + 2u * difficulty;
    return index < 12 ? index : 11;
}
static byte random_byte(void)
{
    byte lo = session.rng, hi = session.rng >> 8, a = hi;
    a = (a >> 2) | (a << 6);
    a ^= hi;
    a = (a >> 1) | (a << 7);
    a ^= lo;
    a = (a >> 4) | (a << 4);
    a ^= lo;
    session.rng = (session.rng << 1) | (a & 1);
    if (!session.rng)
        session.rng = 0x733c;
    return session.rng;
}
static word cell_at(byte x, byte y)
{
    return ((word)y << 5) + x;
}
static byte cell(byte x, byte y)
{
    if (x >= 28 || y >= 30)
        return session.house == CEMETERY ? 1 : 128;
    return GRID[cell_at(x, y)];
}
static byte pass(byte c)
{
    return !c || c == (byte)(field.color + 2);
}
static byte open_path(byte x, byte y, byte dir)
{
    /* A 2x2 actor checks the two cells directly ahead. The same row
     * pointer serves both reads, also when a spider tries several exits. */
    const byte *p = GRID + cell_at(x, y);
    if (dir == LEFT)
        return x && pass(p[-1]) && pass(p[31]);
    if (dir == RIGHT)
        return x < 26 && pass(p[2]) && pass(p[34]);
    if (dir == UP)
        return y && pass(p[-32]) && pass(p[-31]);
    return y < 28 && pass(p[64]) && pass(p[65]);
}
static void die(void);
static void fire_shot(void);
static void spawn(byte i);
static void change_speed(byte quick);
static void hit_minion(byte i);
static void init_monsters(void);
static void move_monsters(void);
static void reset_field(void);
static void play_frame(byte input);
#endif
