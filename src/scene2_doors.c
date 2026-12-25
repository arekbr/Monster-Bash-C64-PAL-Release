/* ROM $577F,5859,5886,4FBB. Include fg-doors.h first. One call = one
 * handler invocation; scheduler clocks and platform IRQ waits belong to caller.
 * Palette callback sees the source intermediate state (before counter reload).
 * Coordinates are monster graph coordinates; player destinations need Y+1.
 */
#ifndef FG_DOORS_PALETTE
#error Scene2 doors require a synchronous palette callback
#endif
typedef struct
{
    unsigned char flags, count, palette, delay;
} FgDoorPair;
typedef struct
{
    FgDoorPair pair[2];
} FgDoors;
static void fg_doors_init(FgDoors *doors)
{
    memcpy(doors, fg_doors_seed, sizeof(*doors));
}
/* Source $5835 assumes one of the four valid columns and has no terminator.
 * Native caller gets 255 for invalid input instead of scanning unrelated ROM. */
static unsigned char fg_doors_pair(unsigned char x)
{
    unsigned char i;
    for (i = 0; i < 4; i++)
        if (x == fg_doors_coordinates[i * 2])
            return i >> 1;
    return 255;
}
static unsigned char fg_doors_lit(const FgDoors *doors, unsigned char x)
{
    unsigned char i = fg_doors_pair(x);
    return i < 2 ? (doors->pair[i].flags & 1) : 0;
}
static unsigned char fg_doors_close(FgDoors *doors, unsigned char x, unsigned char round,
                                    unsigned char difficulty)
{
    unsigned char i = fg_doors_pair(x);
    FgDoorPair *p;
    if (i >= 2)
        return 0;
    p = &doors->pair[i];
    p->flags &= ~1;
    FG_DOORS_PALETTE(doors, (p->flags & 128) ? 14 : 11);
    p->count = fg_doors_cooldown[level_index(round, difficulty)];
    return 1;
}
static const unsigned char *fg_doors_destination(unsigned char x, unsigned char node)
{
    const unsigned char *p = fg_doors_coordinates + ((node & 64) ? 0 : 4);
    if (x == p[0])
        p += 2;
    return p;
}
static void fg_doors_step(FgDoors *doors, unsigned char player_y, unsigned char round,
                          unsigned char difficulty)
{
    unsigned char i, top;
    FgDoorPair *p;
    for (i = 0; i < 2; i++)
    {
        p = &doors->pair[i];
        if (p->flags & 1)
        {
            if (p->delay)
                p->delay--;
            else
            {
                p->delay = 1;
                top = (p->flags & 128) ? 16 : 13;
                if (p->palette >= top)
                    p->palette = top - 2;
                else
                    p->palette++;
                FG_DOORS_PALETTE(doors, p->palette);
                if (!--p->count)
                {
                    p->flags &= ~1;
                    FG_DOORS_PALETTE(doors, (p->flags & 128) ? 14 : 11);
                    p->count = fg_doors_cooldown[level_index(round, difficulty)];
                }
            }
        }
        else if (p->flags & 2)
        {
            if ((p->flags & 128) ? (player_y == 5 || player_y == 23)
                                 : (player_y == 9 || player_y == 27))
            {
                p->flags = (p->flags | 1) & ~2;
                p->count = fg_doors_charge[level_index(round, difficulty)];
            }
        }
        else if (!--p->count)
            p->flags |= 2;
        if (p->flags & 128)
            break;
    }
}
