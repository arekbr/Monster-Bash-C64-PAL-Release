/* A palette operation lists only the cells whose glyph or ink changes.
 * Repeated requests replace pending changes in the same part of the room.
 * Draw the changing foreground separately so no palette hides a pickup. */
static const byte *pending[5], *last_patch[5], *painting;
static byte left_to_paint, maze_left, floor_left, floor_ink, perches, lamp_state;
static word lamp_cell;
static __forceinline byte before_line(byte limit)
{
    /* A SID interrupt can straddle line 255. Read the high bit last so
     * the wrap of $d012 cannot look like the start of the next frame. */
    return vic.raster < limit && !(vic.ctrl1 & 128);
}
static void request_patch(byte group, byte command)
{
    const byte *p = ROOM + read16(patches + command * 2);
    if (p != last_patch[group])
    {
        pending[group] = last_patch[group] = p;
        lamp_state = 1;
    }
}

static void place_perches(void)
{
    static const byte actors[] = {5, 7, 8};
    static const word positions[] = {455, 252, 463};
    static const byte offset[] = {0, 1, 40, 41};
    for (byte i = 0; i < 3; i++)
    {
        byte actor = actors[i];
        byte mask = bits[i];
        byte shown = foes.flags[actor] ? mask : 0;
        if ((perches & mask) == shown)
            continue;
        perches ^= mask;
        for (byte j = 0; j < 4; j++)
        {
            word cell = positions[i] + offset[j];
            if (shown)
                paint(cell, 226 + i * 4 + j, 10);
            else
            {
                byte c = INKS[cell >> 1];
                paint(cell, TILES[cell], cell & 1 ? c >> 4 : c & 15);
            }
        }
    }
}

static void single_candle(void)
{
    byte slot = 226 + field.wick[0] * 4;
    paint(lamp_cell, slot, 15);
    paint(lamp_cell + 40, slot + 2, 15);
    if (session.house == CEMETERY)
    {
        paint(lamp_cell + 1, slot + 1, 15);
        paint(lamp_cell + 41, slot + 3, 15);
    }
}
static void draw_lamp(byte i)
{
    byte state = i < field.lamps && !(field.spent & 128) ? field.wick[i] : 5;
    byte k = i * 6 + state, slot = 101 + i * 2;
    word target = (word)slot * 8;
    memcpy(GLYPHS + target, lamps + (word)k * 16, 16);
    const byte *ink = lamps + 480 + k * 2;
    paint(read16(LAMP_CELLS + 4 * i), slot, ink[0]);
    paint(read16(LAMP_CELLS + 4 * i + 2), slot + 1, ink[1]);
}
static void next_candle(void)
{
    if (session.house == DRACULA)
    {
        for (byte i = 0; i < 5; i++)
            if (field.lamps_dirty & bits[i])
            {
                field.lamps_dirty &= ~bits[i];
                draw_lamp(i);
                request_patch(i, 2 * i + ((field.lit & bits[i]) != 0));
                return;
            }
        if (field.lamps_dirty & FLASH_LAMPS)
        {
            byte ink = field.flash == 10 ? 3 : (field.flash & 1) ? 1 : 7;
            for (byte j = 0; j < 20; j += 2)
            {
                word cell = read16(LAMP_CELLS + j);
                colors[cell] = (colors[cell] & 8) | ink;
            }
            field.lamps_dirty = 0;
        }
    }
    else
    {
        single_candle();
        byte w = field.wick[0];
        request_patch(1, (session.house == CEMETERY ? 11 : 7) + (w & 3));
        field.lamps_dirty = 0;
    }
}
/* Sprites already cover the player, monsters and sky. The six segments
 * have cell-aligned positions. Preserve their current background, including
 * changes to a blade, light or floor while the tongue covers it. */
static byte tongue_count, old_tile[6], old_ink[6];
static word tongue_cell[6];
static __noinline void draw_tongue(void)
{
    static const delta steps[] = {1, -40, -1, 40};
    byte count = foes.tongue;
    byte dir = foes.dir[0] >> 1;
    if (count > tongue_count)
    {
        word cell;
        if (!tongue_count)
        {
            cell = 6 + (foes.x[0] >> 3) + ((word)(foes.y[0] >> 3) - 4) * 40;
            if (dir == 0 || dir == 3)
                cell += steps[dir];
        }
        else
            cell = tongue_cell[tongue_count - 1];
        tongue_cell[tongue_count] = cell + steps[dir];
    }
    byte n = count > tongue_count ? count : tongue_count;
    for (byte i = 0; i < n; i++)
    {
        word cell = tongue_cell[i];
        byte tile = screen[cell], ink = colors[cell] & 15;
        if (tile < 84 || tile > 89)
        {
            old_tile[i] = tile;
            old_ink[i] = ink;
        }
        else if (ink != 10)
            old_ink[i] = ink;
        if (i < count)
            paint(cell, 69 + tongue_pose(foes.dir[0], i + 1 == count), 10);
        else
            paint(cell, old_tile[i], old_ink[i]);
    }
    tongue_count = count;
}

static void lighting_init(void)
{
    tongue_count = 0;
    left_to_paint = maze_left = floor_left = lamp_state = perches = 0;
    memset(pending, 0, sizeof(pending));
    memset(last_patch, 0, sizeof(last_patch));
    if (session.house == DRACULA)
    {
        for (byte i = 0; i < 5; i++)
        {
            draw_lamp(i);
            last_patch[i] = ROOM + read16(patches + i * 4);
        }
        place_perches();
    }
    else
    {
        lamp_cell = 6 + (field.lamp_x[0] >> 3) + ((word)(field.lamp_y[0] >> 3) - 4) * 40;
        single_candle();
        last_patch[0] = ROOM + read16(patches + 4);
        last_patch[1] = ROOM + read16(patches + (session.house == CASTLE ? 14 : 22));
    }
}

static const byte *paint_cells(const byte *p, byte n)
{
    do
    {
        byte info = p[1];
        word cell = p[0] | ((word)(info & 3) << 8);
        paint(cell, p[2], info >> 2);
        p += 3;
    } while (--n);
    return p;
}

/* The two castle door pairs occupy disjoint cells. They can interrupt the
 * long moon and candle patches without losing their current position. */
static void paint_doors(void)
{
    for (byte i = 0; i < 2; i++)
        if ((field.doors_dirty & bits[i]) && before_line(208))
        {
            byte command = doors.pair[i].flags & 1 ? doors.pair[i].palette : 11 + i * 3;
            const byte *p = ROOM + read16(patches + command * 2);
            paint_cells(p + 1, *p);
            field.doors_dirty &= ~bits[i];
        }
}

static void paint_patch(void)
{
    if (!left_to_paint)
    {
        lamp_state = 0;
        for (byte i = 0; i < 5; i++)
            if (pending[i])
            {
                painting = pending[i];
                pending[i] = (const byte *)0;
                left_to_paint = *painting++;
                lamp_state = 1;
                break;
            }
    }
    if (!left_to_paint)
        return;
    byte n = left_to_paint < 16 ? left_to_paint : 16;
    left_to_paint -= n;
    painting = paint_cells(painting, n);
    if (!left_to_paint && session.house == CEMETERY)
        single_candle();
}
/* Changes are already grouped by VIC page. The first four groups are
 * interactive gates. Finish those before updating the decorative walls. */
static __forceinline void maze_page(byte i, byte end, const byte *tiles, word page)
{
    do
    {
        byte x = MAZE_CELLS[i];
        screen[page + x] = tiles[i];
        colors[page + x] = tiles[256 + i];
    } while (++i != end);
}

static __forceinline void maze_panel(byte group, byte i, byte end, const byte *tiles)
{
    switch (group & 3)
    {
    case 0:
        maze_page(i, end, tiles, 0);
        break;
    case 1:
        maze_page(i, end, tiles, 256);
        break;
    case 2:
        maze_page(i, end, tiles, 512);
        break;
    case 3:
        maze_page(i, end, tiles, 768);
        break;
    }
}

static __noinline void maze_step(void)
{
    byte group = 8 - maze_left--;
    byte i = group * 32;
    byte end = i + MAZE_COUNTS[group];
    switch (field.color)
    {
    case 0:
        maze_panel(group, i, end, MAZE_PALETTES);
        break;
    case 1:
        maze_panel(group, i, end, MAZE_PALETTES + 512);
        break;
    case 2:
        maze_panel(group, i, end, MAZE_PALETTES + 1024);
        break;
    }
}

static __noinline void floor_step(void)
{
    byte i = floor_left;
    floor_left -= 32;
    byte ink = floor_ink;
    do
    {
        i--;
        colors[FLOOR_PAGES[i]] = ink;
        colors[256 + FLOOR_PAGES[128 + i]] = ink;
        colors[512 + FLOOR_PAGES[256 + i]] = ink;
        colors[768 + FLOOR_PAGES[384 + i]] = ink;
    } while (i != floor_left);
}

static __noinline void paint_updates(void)
{
    if (field.dirty & CLOUD_DIRTY)
    {
        field.dirty &= ~CLOUD_DIRTY;
        if (session.house != DRACULA)
            request_patch(0, 2 + field.moon);
    }
    if (field.color_dirty)
    {
        static const byte inks[] = {6, 5, 2};
        field.color_dirty = 0;
        field.blade_dirty = 1;
        maze_left = 8;
        floor_ink = inks[field.color];
        floor_left = 128;
    }
    if (field.doors_dirty)
        paint_doors();
    if (field.dirty & PERCH_DIRTY)
    {
        field.dirty &= ~PERCH_DIRTY;
        place_perches();
    }
    if (field.dirty && before_line(208))
        hud_update();
    if (field.lamps_dirty && before_line(208))
        next_candle();
    if (field.blade_dirty && before_line(208))
    {
        /* The next sprite list is already published. Use idle raster time
         * until the VIC has read the last row of the previous phase.
         * The field starts at arcade Y 32 on PAL raster line 51. */
        byte past = SWORD_Y - 32 + 51 + 16;
        while (before_line(past))
            ;
        draw_blade();
    }
    /* Spend the remaining time on gates before changing the surroundings.
     * Reserve the lower screen for the tongue, raster IRQs and SID. */
    static const byte deadline[7] = {220, 217, 213, 208, 201, 193, 185};
    byte limit = deadline[foes.tongue > tongue_count ? foes.tongue : tongue_count];
    while (maze_left && before_line(limit))
        maze_step();
    if (lamp_state && before_line(208))
        paint_patch();
    while (floor_left && !maze_left && before_line(limit))
        floor_step();
}
