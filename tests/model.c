/* Shared game logic, regular death rules, no emulator or hardware inference. */
#include <stdio.h>
#include <stdlib.h>
#include <assert.h>
#define MB_HOST
#include "../src/game.h"
byte house_data[0x3800], contact_data[960];
static byte house_files[3][0x3800];
static void game_sound(byte op)
{
    assert(op <= 24);
}
#include "../src/game.c"

static size_t read_file(const char *path, byte *buffer, size_t capacity)
{
    FILE *f = fopen(path, "rb");
    assert(f);
    size_t n = fread(buffer, 1, capacity, f);
    assert(n && !ferror(f) && fgetc(f) == EOF);
    fclose(f);
    return n;
}
static void load_files(void)
{
    assert(read_file("build/houses/contacts.bin", contact_data, sizeof(contact_data)) == 960);
    for (byte h = 1; h <= 3; h++)
    {
        char file[] = "build/houses/house1.bin";
        file[18] = '0' + h;
        byte *data = house_files[h - 1];
        size_t n = read_file(file, data, sizeof(house_data));
        assert(n > 0x2100 && data[0x2003] == h);
        assert(!data[0x1fff]);
    }
}
static void start(byte house, byte round)
{
    new_game();
    session.round = round;
    session.house = house;
    memcpy(house_data, house_files[house - 1], sizeof(house_data));
    enter_house();
    reset_field();
}
static void update(unsigned frames, byte joy)
{
    while (frames--)
        play_frame(joy);
}
/* The 24x8 prone mask is stored as two planes. Rebuild a wide row
 * independently so the reference has no early exits based on shape or pose. */
static unsigned long long actor_row(byte pose, int y)
{
    if (y < 0 || y >= HEIGHT[pose])
        return 0;
    const byte *row = ROOM + (MASK_LO[pose] | ((word)MASK_HI[pose] << 8)) + 2 * y;
    unsigned long long bits = read16(row);
    if (WIDTH[pose] > 16)
        bits |= (unsigned long long)read16(row + 16) << 16;
    return bits;
}
static void actor_pairs(void)
{
    for (byte house = CASTLE; house <= CEMETERY; house++)
    {
        start(house, 2);
        byte poses[20] = {10, 12, 14, 16, 18, 20, 30, 31, 32, 33};
        int count = house == CASTLE ? 10 : 0;
        for (byte k = 0; k < 4; k++)
            for (byte frame = 0; frame < 2; frame++)
                if (house == CASTLE)
                    poses[count++] = wolf_walk[k] + frame;
                else
                {
                    poses[count++] = spider_walk[k] + frame;
                    poses[count++] = boss_walk[k] + frame;
                }
        int span = house == CASTLE ? 23 : 15;
        foes.x[0] = foes.y[0] = 100;
        for (int a = 0; a < count; a++)
            for (int b = 0; b < count; b++)
            {
                foes.shape[0] = poses[a];
                foes.shape[1] = poses[b];
                for (int y = -span; y <= span; y++)
                    for (int x = -span; x <= span; x++)
                    {
                        foes.x[1] = 100 + x;
                        foes.y[1] = 100 + y;
                        int hit = 0;
                        for (int r = 0; r < HEIGHT[poses[a]]; r++)
                            if ((actor_row(poses[a], r) << span) &
                                (actor_row(poses[b], r - y) << (span + x)))
                            {
                                hit = 1;
                                break;
                            }
                        assert(touch_pair(0, 1) == hit);
                    }
            }
    }
}

/* The two small projectiles have empty margins. Check both orientations
 * and both charged variants against the complete, untrimmed mask rows. */
static void shot_targets(void)
{
    for (byte house = DRACULA; house <= CEMETERY; house++)
    {
        start(house, 2);
        for (byte target = 0; target < 40; target++)
        {
            if (WIDTH[target] < 16)
                continue;
            foes.shape[0] = target;
            for (byte shape = 26; shape < 30; shape++)
            {
                byte height = shape == 29 ? 16 : 8;
                for (int y = -23; y <= 15; y++)
                    for (int x = -23; x <= 15; x++)
                    {
                        foes.x[0] = 100 + x;
                        foes.y[0] = 100 + y;
                        int hit = 0;
                        for (int r = 0; r < height; r++)
                        {
                            unsigned long long row = read16(mask(shape) + 2 * r);
                            if ((row << 23) & (actor_row(target, r - y) << (23 + x)))
                            {
                                hit = 1;
                                break;
                            }
                        }
                        assert(contacts_foe(100, 100, height, shape, 0) == hit);
                    }
            }
        }
    }
}

static void shot_pairs(void)
{
    start(1, 0);
    shots[0].x = shots[0].y = 120;
    shots[0].distance = shots[1].distance = 40;
    for (byte a = 0; a < 2; a++)
        for (byte b = 0; b < 2; b++)
            for (byte y = 113; y <= 127; y++)
                for (byte x = 113; x <= 127; x++)
                {
                    shots[0].shape = a;
                    shots[1].shape = b;
                    shots[1].x = x;
                    shots[1].y = y;
                    assert(hit_another_shot(0) ==
                           intersects(120, 120, 8, mask(26 + a), x, y, 8, mask(26 + b)));
                }
}

static void shot_barriers(void)
{
    /* The leading edge of a charged shot spans two cells. A gate in
     * the first row of pixels must stop it in every direction. */
    for (byte dir = 0; dir < 8; dir += 2)
        for (byte charged = 0; charged <= 1; charged++)
            for (byte opened = 0; opened <= 1; opened++)
            {
                start(CEMETERY, 0);
                memset(GRID, 0, 1024);
                hero.x = hero.y = 96;
                hero.face = dir;
                field.power = 1;
                field.sword = charged;
                field.color = opened;
                byte x = 12 + dx[dir] * 5, y = 12 + dy[dir] * 5;
                GRID[cell_at(x, y)] = 3;
                fire_shot();
                assert(field.shot_count == 1);
                byte passed = 0;
                for (byte i = 0; i < 48 && field.shot_count; i++)
                {
                    field.tick = (field.tick + 1) % 5;
                    move_shots();
                    if (!field.shot_count)
                        break;
                    byte width = shots[0].shape == 2 ? 16 : 8;
                    byte height = shots[0].shape == 3 ? 16 : 8;
                    if (near_rect(shots[0].x, shots[0].y, width, height, x * 8, y * 8, 8, 8))
                        passed = 1;
                }
                assert(!field.shot_count && passed == opened);
            }
    for (byte dir = 0; dir < 8; dir += 2)
    {
        start(CEMETERY, 0);
        memset(GRID, 0, 1024);
        hero.x = hero.y = 96;
        hero.face = dir;
        field.power = 1;
        field.sword = CHARGED;
        byte x = dir == RIGHT ? 15 : 12 + dx[dir];
        byte y = dir == DOWN ? 15 : 12 + dy[dir];
        GRID[cell_at(x, y)] = 1;
        fire_shot();
        assert(field.sword == CHARGED && field.power && !field.shot_count);
    }
    start(DRACULA, 0);
    fire_shot();
    fire_shot();
    fire_shot();
    assert(field.shot_count == 2 && shots_rejected == 1);
    hero.face = LEFT;
    fire_shot();
    assert(field.shot_count == 3);
    for (byte i = 0; i < 2; i++)
    {
        release_shot(i);
        fire_shot();
        assert(field.shot_count == 3 && shots[i].distance && shots[i].dir == LEFT);
    }
}

static void candle_sets(void)
{
    start(DRACULA, 0);
    for (byte i = 0; i < 5; i++)
    {
        light(i);
        assert(field.lock == (i < 4));
    }
    assert(field.state == EXTRA && field.lit == 31 && session.score[2] == 5);
    byte x = hero.x;
    byte phases = 0;
    for (byte t = 0; t < 155; t++)
    {
        play_frame(8 | FIRE);
        if (field.flash != phases)
        {
            phases++;
            assert(field.flash == phases && (field.lamps_dirty & FLASH_LAMPS));
            field.lamps_dirty = 0;
        }
    }
    assert(phases == 10);
    assert(field.state == EXTRA && hero.x == x && !shots_fired);
    update(1, 0);
    assert(field.state == PLAY && !field.lit && field.spent == 159);
    assert(session.score[2] == 0x15 && !relight());
    field.cloud_x = (LOCK_X - 1) * 8 - 2;
    field.clouds = 0;
    field.drift = field.lock = 1;
    move_cloud();
    assert(field.lamps == 4 && !field.spent && !field.drift);
    for (byte count = 4; count; count--)
    {
        for (byte i = 0; i < count; i++)
        {
            light(i);
            field.burn[i] = 0;
            field.wick[i] = 1;
        }
        burn_lights();
        assert(field.state == PLAY && !field.lit && relight());
        take_sword();
        assert(!relight() && !field.spent && field.lamps == (count == 1 ? 1 : count - 1));
    }
    for (byte h = CASTLE; h <= CEMETERY; h++)
    {
        start(h, 0);
        field.power = 1;
        for (byte visit = 0; visit < 2; visit++)
        {
            field.clouds = 0;
            field.cloud_x = (LOCK_X - 2) * 8 - 2;
            move_cloud();
            assert(field.covered_once && field.power == !visit);
        }
        light(0);
        assert(!field.lock && field.lit);
        field.clouds = 0;
        field.cloud_x = (LOCK_X - 1) * 8 - 2;
        move_cloud();
        assert(field.lit && field.wick[0] == 3);
        field.burn[0] = 0;
        field.wick[0] = 1;
        burn_lights();
        assert(!field.lit && field.spent == 1);
        field.clouds = 0;
        field.cloud_x = (LOCK_X - 1) * 8 - 2;
        move_cloud();
        assert(!field.spent && field.wick[0] == 4);
    }
}

static void passages(void)
{
    start(DRACULA, 0);
    hero.x = 32;
    hero.y = 56;
    move_player(1);
    assert(hero.warp && hero.x == 168 && hero.y == 216);
    move_player(1);
    assert(hero.x == 168 && hero.y == 216);
    move_player(0);
    move_player(1);
    assert(hero.x == 32 && hero.y == 56);
    start(CASTLE, 255);
    hero.x = 104;
    hero.y = 184;
    move_player(1);
    assert(!hero.warp);
    fg_doors_step(&doors, 23, session.round, session.difficulty);
    assert(fg_doors_lit(&doors, 13) && fg_doors_lit(&doors, 25));
    assert(!fg_doors_lit(&doors, 1) && !fg_doors_lit(&doors, 255));
    move_player(1);
    assert(hero.warp && hero.x == 200 && hero.y == 40);
    assert(!fg_doors_lit(&doors, 25));
    assert(doors.pair[1].count == fg_doors_cooldown[11]);
    assert(!fg_doors_close(&doors, 99, 0, 1));
    for (byte i = 0; i < fg_doors_cooldown[11]; i++)
        fg_doors_step(&doors, 5, session.round, session.difficulty);
    assert(!fg_doors_lit(&doors, 25));
    fg_doors_step(&doors, 5, session.round, session.difficulty);
    assert(fg_doors_lit(&doors, 25));
    move_player(0);
    move_player(1);
    assert(hero.x == 104 && hero.y == 184);
    assert(!fg_doors_lit(&doors, 13));
    start(CEMETERY, 0);
    hero.x = 0;
    hero.y = 64;
    move_player(4);
    assert(hero.x == 208 && hero.y == 64);
    move_player(8);
    assert(hero.x == 0 && hero.y == 64);
}

static void maze_paths(void)
{
    for (byte level = 0; level < 3; level++)
    {
        start(CEMETERY, level);
        for (byte color = 0; color < 3; color++)
        {
            field.color = color;
            for (byte y = 4; y <= 27; y++)
                for (byte x = 0; x <= 26; x++)
                    for (byte dir = 0; dir < 8; dir += 2)
                    {
                        byte u = x + dx[dir] + (dir == RIGHT);
                        byte v = y + dy[dir] + (dir == DOWN);
                        byte clear = pass(cell(u, v)) &&
                                     pass(cell(u + ((dir & 2) != 0), v + ((dir & 2) == 0)));
                        assert(open_path(x, y, dir) == clear);
                    }
        }
    }
}

static void spiders(void)
{
    start(CEMETERY, 2);
    for (byte i = 7; i <= 8; i++)
    {
        for (byte peer = 0; peer <= 1; peer++)
        {
            memset(foes.flags, 0, sizeof(foes.flags));
            foes.flags[peer] = foes.flags[i] = ALIVE;
            foes.x[peer] = foes.x[i] = 64;
            foes.y[peer] = foes.y[i] = 72;
            foes.wait[i] = 8;
            monster_contacts(i);
            assert(foes.flags[i] == (peer ? ALIVE : HIDDEN));
            foes.wait[i] = 0;
            foes.flags[i] = ALIVE;
            monster_contacts(i);
            assert(foes.flags[peer] == ALIVE && foes.flags[i] == HIDDEN);
            assert(foes.clock[i] == 160);
        }
    }
    start(CEMETERY, 2);
    foes.x[8] = foes.x[0];
    foes.y[8] = foes.y[0];
    monster_contacts(0);
    assert(foes.flags[8] == HIDDEN);
    for (byte level = 0; level < 3; level++)
    {
        start(CEMETERY, level);
        assert(field.lamp_y[0] == 144 + 8 * level);
        byte gates = 0;
        for (byte y = 4; y < 29; y++)
            for (byte x = 0; x < 28; x++)
            {
                byte c = cell(x, y);
                assert(c <= 4);
                if (c >= 2)
                {
                    gates++;
                    for (field.color = 0; field.color < 3; field.color++)
                        assert(pass(c) == (field.color + 2 == c));
                }
            }
        assert(gates == (level == 0 ? 42 : level == 1 ? 80 : 86));
        for (byte i = 0; i < 4; i++)
        {
            assert(MAZE_COUNTS[i] && MAZE_COUNTS[i] <= 32);
            assert(MAZE_COUNTS[i + 4] && MAZE_COUNTS[i + 4] <= 32);
            assert(MAZE_COUNTS[i + 8] && MAZE_COUNTS[i + 8] <= 128);
        }
        if (level)
        {
            byte y = level == 1 ? 9 : 12;
            at_node(5 + level, y);
            assert(field.color == 1);
            at_node(21 - level, y);
            assert(field.color == 0);
        }
    }
}

static void controls(void)
{
    start(1, 0);
    update(10, 8);
    assert(hero.x == 56 && hero.y == 176);
    update(4, 8);
    byte face = hero.face;
    move_player(FIRE | 1);
    assert(hero.face == face);
    assert(direction_of[10] == 7 && (direction_of[5] & 6) == UP);
    for (byte charged = 0; charged < 2; charged++)
    {
        start(1, 0);
        field.sword = charged;
        for (int n = 0; n < 329; n++)
            difficulty_tick();
        assert(field.power);
        difficulty_tick();
        assert(field.power == charged && field.seconds == 11);
    }
    start(1, 0);
    fire_shot();
    fire_shot();
    assert(field.shot_count == 2);
    shots[0].y++;
    shots[0].x += 7;
    contacts();
    assert(field.shot_count == 2);
    shots[0] = shots[1];
    contacts();
    assert(field.shot_count == 1 && !shots[0].distance && shots[1].distance);
    start(1, 2);
    field.power = 0;
    at_node(9, 12);
    assert(field.power);
    field.power = 0;
    session.round = 1;
    at_node(9, 12);
    assert(!field.power);
    assert(dracula_choose(0, hero.x >> 3, (hero.y >> 3) - 1) == NONE);
    assert(level_index(254, 1) == 11 && level_index(255, 1) == 11);
    assert(level_index(0, 1) == 2);
    for (byte h = 1; h <= 3; h++)
    {
        start(h, 0);
        session.score[2] = 0x99;
        light(0);
        assert(session.lives == 4 && session.granted && !session.score[2] && session.score[1] == 1);
        add_score(1);
        assert(session.lives == 4);
        session.score[0] = 1;
        session.score[1] = session.granted = 0;
        add_score(1);
        assert(session.lives == 5);
        field.bonus = field.wick[0] = 1;
        field.burn[0] = 0;
        burn_lights();
        assert(field.bonus == (h == 2 ? 1 : 0));
        hero.y = SWORD_Y;
        hero.x = 90;
        pickups();
        assert(!field.sword);
        hero.x = 94;
        field.armed = 1;
        pickups();
        assert(field.sword == CHARGED);
        fire_shot();
        assert(field.sword == IN_FLIGHT);
    }
    start(1, 0);
    assert(foes.clock[0] == 16);
    for (byte i = 0; i < 9; i++)
    {
        fly(1);
        fly(2);
        if (!i)
        {
            assert(foes.x[1] == 143 && foes.y[1] == 170 && foes.wait[1] == 8);
            assert(foes.x[2] == 169 && foes.y[2] == 94 && foes.wait[2] == 24);
        }
    }
    assert(foes.x[1] == 138 && foes.y[1] == 171 && foes.dir[1] == RIGHT);
    assert(foes.x[2] == 177 && foes.y[2] == 90 && foes.dir[2] == 1);
    start(1, 0);
    foes.flags[1] = ALIVE;
    foes.x[1] = 80;
    foes.y[1] = 128;
    foes.dir[1] = UP;
    foes.wait[1] = 4;
    fly(1);
    fly(1);
    assert(foes.y[1] == 127 && foes.x[1] == 80);
    start(2, 0);
    for (byte i = 1; i <= 6; i++)
    {
        wolf(i);
        assert(foes.home[i] == i - 1);
        assert(foes.x[i] == SPAWNS[(i - 1) * 2] + (i & 1 ? 2 : -2));
    }
    assert(foes.occupied == 63);
    for (byte i = 1; i <= 6; i++)
        release_post(i);
    assert(!foes.occupied);
    start(2, 0);
    for (byte i = 4; i < 7; i++)
        foes.flags[i] = 0;
    field.subticks = field.seconds = 29;
    difficulty_tick();
    assert(foes.flags[4] && !foes.flags[5] && !foes.flags[6]);
    assert(doors.pair[0].flags == 2);
    foes.base_x[1] = 72;
    foes.base_y[1] = 104;
    foes.flags[1] = ALIVE | PRONE | PURSUIT;
    hero.x = 96;
    hero.y = 104;
    shots[0].distance = 24;
    shots[0].y = 104;
    wolf(1);
    assert(foes.dir[1] == RIGHT && !(foes.flags[1] & PRONE));
    start(3, 0);
    foes.x[0] = 80;
    foes.y[0] = 88;
    foes.dir[0] = RIGHT;
    foes.tongue = 5;
    assert(!tongue_touches(96, 84, 8, 8, 26));
    assert(tongue_touches(96, 88, 8, 8, 26) == 1);
    assert(!tongue_touches(136, 88, 8, 8, 26));
    assert(tongue_touches(128, 88, 8, 8, 26) == 5);
    hero.x = 112;
    hero.y = 88;
    contacts();
    assert(foes.pull && foes.tongue == 3);
    update(35, 0);
    assert(field.state == DYING);
    start(3, 0);
    field.phase = 1;
    refill();
    assert(!foes.flags[7] && !foes.flags[8]);
    for (byte super = 0; super < 2; super++)
        for (byte phase = 1; phase < 3; phase++)
            for (byte side = 0; side < 2; side++)
            {
                start(3, 0);
                hero.walk = phase;
                shots[0].distance = 40;
                shots[0].shape = super ? 2 : 0;
                field.shot_count = 1;
                shots[0].x = foes.x[0] + 3;
                shots[0].y = foes.y[0] + 3;
                if (side)
                    foes.x[0]++;
                else
                    shots[0].x--;
                contacts();
                assert(!field.shot_count && (field.state == VICTORY) == super);
            }
    start(3, 255);
    hero.x = 208;
    hero.y = 64;
    session.lives = 2;
    die();
    update(130, FIRE);
    assert(session.difficulty == 1 && session.lives == 1 && field.state == RESTART);
    reset_field();
    die();
    update(130, FIRE);
    assert(field.state == GAME_OVER);
    update(1, 0);
    update(1, FIRE);
    assert(field.state == MENU);
    next_house();
    assert(session.house == 1 && session.round == 0 && session.difficulty == 1);
}
int main(void)
{
    load_files();
    controls();
    candle_sets();
    passages();
    maze_paths();
    spiders();
    actor_pairs();
    shot_targets();
    shot_pairs();
    shot_barriers();
    puts("Logic checks passed");
    return 0;
}
