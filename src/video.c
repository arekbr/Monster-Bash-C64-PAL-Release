/* Project local arcade pixels into the VIC bank. */
#define colors ((volatile byte *)0xd800)
static void paint(word cell, byte glyph, byte ink)
{
    screen[cell] = glyph;
    colors[cell] = ink;
}
static void draw_blade(void)
{
    byte slot = session.house == DRACULA ? 111 : 80;
    byte phase = 0;
    if (field.armed && !field.sword)
        phase = session.house == DRACULA ? 1 + field.palette : (field.palette == 3 ? 2 : 1);
    if (session.house == CEMETERY)
        phase += field.color * 3;
    const byte *ink = blade + (session.house == DRACULA ? 160 : session.house == CASTLE ? 96 : 288);
    ink += phase * 4;
    memcpy(GLYPHS + (word)slot * 8, blade + (word)phase * 32, 32);
    for (byte i = 0; i < 4; i++)
        paint(read16(SWORD_CELLS + i * 2), slot + i, ink[i]);
    field.blade_dirty = 0;
}
static void draw_player(void)
{
    byte y = hero.y + 19;
    byte pose = player_shape();
    byte ptr = pose < 16 ? 32 + pose * 3 : 93 + (pose - 16) * 3;
    if (field.final_pose)
    {
        ptr = 114 + field.final_pose * 3;
        if (field.final_pose == 3)
        {
            y = (hero.y & 248) + 27;
            if (session.house == CEMETERY && hero.x == 208)
                ptr = 196;
        }
    }
    sx[0] = sx[1] = sx[2] = hero.x;
    sy[0] = sy[1] = sy[2] = y;
    sp[0] = ptr;
    sp[1] = ptr + 1;
    sp[2] = ptr + 2;
    if (field.sword == CHARGED && field.state == PLAY && field.power)
    {
        static const byte pulse[] = {1, 2, 6, 5};
        sc[0] = pulse[field.palette];
        sc[1] = 0;
        sc[2] = 1;
    }
    else
    {
        sc[0] = 7;
        sc[1] = 9;
        sc[2] = 2;
    }
    if (field.state == EXITING && hero.x == hero.warp)
    {
        if (session.house == CASTLE)
        {
            static const byte first[] = {160, 163, 165, 167};
            static const byte last[] = {162, 164, 166, 169};
            byte frame = hero.walk == 10 ? 3 : hero.walk & 1;
            sp[0] = first[frame];
            sp[1] = frame == 3 ? 168 : 161;
            sp[2] = last[frame];
        }
        else if (session.house == CEMETERY)
        {
            sp[0] = hero.walk & 1 ? 194 : 191;
            sp[1] = 192;
            sp[2] = sp[0] + 2;
        }
    }
}
#include "hud.c"
#include "lighting.c"

static const byte clouds[125 + 50 * 36] = {
#embed "../build/houses/clouds.bin"
};
static byte cloud_cache[2], cloud_slot, roof_msb;

static byte cloud_pose(byte x)
{
    if (session.house != DRACULA && x <= 200)
        return 200;
    byte position = (byte)(x + 24) >> 1;
    byte frame = clouds[position];
    if (!frame)
        return BLANK_SPRITE;
    if (frame == 12)
        return 200;
    byte bank = cs_publish_bank;
    if (frame != cloud_cache[bank])
    {
        cloud_cache[bank] = frame;
        memcpy((byte *)(0x5440 + bank * 64), clouds + 125 + (word)frame * 36, 36);
    }
    return 81 + bank;
}
static void fixed_sprite(byte slot, byte x, byte ptr, byte color)
{
    if (x >= 184)
        roof_msb |= bits[slot];
    cs_x[slot] = cs_x[slot + 24] = 72 + x;
    cs_y[slot] = cs_y[slot + 24] = 34;
    cs_col[slot] = cs_col[slot + 24] = color;
    cs_ptr[slot] = cs_ptr[slot + 24] = ptr;
}
static void setup_sprites(void)
{
    memset((byte *)0x5400, 0, 9 * 64);
    memset((byte *)0x5f80, 0, 2 * 64);
    cloud_cache[0] = cloud_cache[1] = 0;
    shade_source[0] = shade_source[1] = 0;
    memset(sy, 255, sizeof(sy));
    memset(sc, 8, sizeof(sc));
    for (byte i = 0; i < CS_ITEMS; i++)
        order[i + 1] = i;
    order[0] = CS_ITEMS;
    order[CS_ITEMS + 1] = CS_ITEMS + 1;
    sy[CS_ITEMS] = 0;
    roof_msb = 0;
    if (session.house == DRACULA)
    {
        fixed_sprite(2, 136, 180, 8);
        fixed_sprite(3, 72, 180, 8);
        roof_mask = 112;
        cloud_slot = 0;
        cs_prefix = 7;
    }
    else
    {
        roof_mask = 3;
        cloud_slot = 2;
        initial_mc = 7;
        cs_prefix = 4;
    }
    for (byte i = 0; i < ROOFS; i++)
        fixed_sprite(cloud_slot ? i : 4 + i, ROOF_X[i], 212 + i, ROOF_INK[i]);
    fixed_sprite(cloud_slot, 0, 200, 12);
    fixed_sprite(cloud_slot + 1, MOON_X, 211, 7);
}

static __noinline void sprites_frame(void)
{
    cs_writing = 1;
    cs_publish_bank = cs_display ^ 1;
    byte base = cs_publish_bank ? CS_BANK : 0;
    cs_base = base;
    cs_sky_frame[cs_publish_bank] = SKY_INK[field.moon];
    byte slot = base + cloud_slot;
    cs_col[slot + 1] = MOON_INK[field.moon];
    byte c = field.cloud_x;
    cs_x[slot] = c + 72;
    cs_ptr[slot] = cloud_pose(c);
    initial_msb = c >= 184 && c < 232 ? roof_msb | bits[cloud_slot] : roof_msb;
    if (session.house == DRACULA)
    {
        /* Upper bats disappear until the next setup_sprites. Reset both
         * colour modes before borrowing an empty perch for this frame. */
        initial_mc = 13;
        cs_ptr[base + 2] = foes.flags[6] ? 160 + foes.shape[6] : BLANK_SPRITE;
        cs_ptr[base + 3] = foes.flags[9] ? 160 + foes.shape[9] : BLANK_SPRITE;
    }
    draw_player();
    for (byte j = 0; j < 3; j++)
        if (shots[j].distance)
        {
            sx[3 + j] = shots[j].x;
            sy[3 + j] = 19 + shots[j].y;
            sp[3 + j] = 89 + shots[j].shape;
            sc[3 + j] = shots[j].shape < 2 ? 7 : 3;
        }
        else
            sy[3 + j] = 255;
    sy[6] = sy[7] = 255;
    if (foes.flags[0] & ALIVE && !(foes.flags[0] & (HIDDEN | PORTAL)))
    {
        sx[6] = foes.x[0];
        sy[6] = 19 + foes.y[0];
        sp[6] = 160 + foes.shape[0];
        sc[6] = sc[7] = (foes.flash & 2)                     ? 1
                        : !foes.speed && field.state == PLAY ? 14
                        : session.house == DRACULA           ? 2
                                                             : 5;
        if (session.house != CEMETERY)
        {
            sx[7] = foes.x[0];
            sy[7] = 40 + foes.y[0];
            sp[7] = sp[6] == 180 ? 168 : sp[6] + 1;
        }
    }
    for (byte i = 1; i <= foes.limit; i++)
    {
        byte flags = foes.flags[i];
        if (!flags || (flags & HIDDEN))
            sy[i + 7] = 255;
        else
        {
            sx[i + 7] = foes.x[i];
            sy[i + 7] = foes.y[i] + 19;
            sp[i + 7] = foes.shape[i] + 160;
            sc[i + 7] = (flags & HIT) ? 10 : 8;
        }
    }
    __asm volatile { jsr cs_sort }
    if (crowded && session.house == DRACULA)
    {
        if (first_y == 34 && borrow_perch())
        {
            __asm volatile { jsr skip_item }
        }
        if (crowded)
            share_bats();
    }
    while (crowded)
    {
        clear_pressure();
        if (removed == NONE)
            break;
        __asm volatile { jsr skip_item }
    }
    __asm volatile { jsr cs_build }
}
static __noinline void video_frame(void)
{
    sprites_frame();
    if (field.dirty || field.blade_dirty || field.doors_dirty || field.lamps_dirty ||
        field.color_dirty || lamp_state || floor_left)
    {
        paint_updates();
        if (tongue_count || foes.tongue)
            draw_tongue();
    }
    else if (tongue_count != foes.tongue)
        draw_tongue();
}
static void video_init(void)
{
    memcpy(screen, TILES, 1000);
    for (word i = 0; i < 500; i++)
    {
        byte c = INKS[i];
        colors[i * 2] = c & 15;
        colors[i * 2 + 1] = c >> 4;
    }
    hud_init();
    lighting_init();
    draw_blade();
    setup_sprites();
    sprites_frame();
}
