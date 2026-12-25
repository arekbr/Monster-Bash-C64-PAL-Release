#include "score_handoff.h"

#define SCORE_COUNT 5
#define SCORE_DISK_PAGE 0x0700
#define SCORE_SAVER 0x10
#define SCORE_NO_SLOT 2

typedef struct
{
    unsigned char points[3];
    char initials[3];
} HighScore;

typedef struct
{
    unsigned char magic[3], version, serial;
    HighScore entries[SCORE_COUNT];
    unsigned char crc_lo, crc_hi;
} ScoreTable;

/* This page is private to the title while its score I/O runs. */
#define score_disk_table ((ScoreTable *)SCORE_DISK_PAGE)
static ScoreTable score_table = {{'H', 'S', 'C'}, 1, 0};
static unsigned char score_active_slot = SCORE_NO_SLOT;
static unsigned char score_pending[3], score_entry = SCORE_COUNT, score_cursor;
static char score_initials[3] = {'A', 'A', 'A'};
static unsigned char score_save_failed;
static volatile unsigned char score_disk_bundle, score_disk_pages;

#define SCORE_SWITCH 0x14
static volatile unsigned char score_locked;

/* The title can use the game's card font page for the 1541 routine.
 * Sparkle runs it at $0200. Use only relative branches and VIA addresses.
 * VIA2 PB4 is high for a writable disk. Assert DATA only then. CLK strobes
 * the result until the C64 acknowledges it on ATN. */
#pragma section(drive_page, 0)
#pragma region(drive_page,0x4000,0x4100,,,{drive_page})
#pragma code(drive_page)
__asm drive_switch
{
request:
    bit $1800
    bmi request
    lda #0
    sta $1800
    lda $1c00
    and #$10
    beq report
    lda #2
report:
    sta $1800
    ora #8
    sta $1800
ack:
    bit $1800
    bpl ack
    rts
}
#pragma code(code)

/* The custom plugin has a free page in drive RAM. Transfer zero pages
 * of Sparkle state, send the routine and restore normal indexed loading. */
__asm check_switch
{
    lda #0
    tax
    jsr $0302
    lda #1
    ldx #>drive_switch
    jsr $0380
    lda #8
    sta $dd00
ready:
    bit $dd00
    bvc ready
    lda #0
    sta $dd00
sample:
    bit $dd00
    bvs sample
    lda $dd00
    and #$80
    sta score_locked
    lda #8
    sta $dd00
released:
    bit $dd00
    bvc released
    lda #0
    tax
    jmp $0380
}

static __noinline void score_disk_io(unsigned char bundle, unsigned char pages)
{
    /* A failed read must not validate the previous slot or our own write buffer. */
    if (!pages)
        *(volatile unsigned char *)SCORE_DISK_PAGE = 0;
    score_disk_bundle = bundle;
    score_disk_pages = pages;
    __asm volatile
    {
        php
        sei
        cld
        lda $02
        pha
        lda $03
        pha
        lda $04
        pha
        lda score_disk_bundle
        jsr $019c
        lda score_disk_bundle
        cmp #SCORE_SWITCH
        bne transfer
        jsr check_switch
        jmp done
    transfer:
        lda score_disk_pages
        beq done
        jsr $0302
    done:
        pla
        sta $04
        pla
        sta $03
        pla
        sta $02
        plp
    }
}

static unsigned score_crc(const ScoreTable *table)
{
    const unsigned char *bytes = (const unsigned char *)table;
    unsigned crc = 0xffff;
    for (unsigned char i = 0; i < sizeof(ScoreTable) - 2; i++)
    {
        crc ^= (unsigned)bytes[i] << 8;
        for (unsigned char bit = 0; bit < 8; bit++)
            crc = (crc << 1) ^ ((crc & 0x8000) ? 0x1021 : 0);
    }
    return crc;
}

static bool score_bcd(const unsigned char *points)
{
    for (unsigned char i = 0; i < 3; i++)
        if ((points[i] & 15) > 9 || (points[i] >> 4) > 9)
            return false;
    return true;
}

static bool score_nonzero(const unsigned char *points)
{
    return (points[0] | points[1] | points[2]) != 0;
}

static bool score_higher(const unsigned char *a, const unsigned char *b)
{
    for (unsigned char i = 0; i < 3; i++)
        if (a[i] != b[i])
            return a[i] > b[i];
    return false;
}

static bool score_valid(const ScoreTable *table)
{
    if (table->magic[0] != 'H' || table->magic[1] != 'S' || table->magic[2] != 'C' ||
        table->version != 1 || score_crc(table) != ((unsigned)table->crc_hi << 8 | table->crc_lo))
        return false;
    for (unsigned char i = 0; i < SCORE_COUNT; i++)
    {
        const HighScore *entry = table->entries + i;
        if (!score_bcd(entry->points) || (i && score_higher(entry->points, table->entries[i - 1].points)))
            return false;
        if (score_nonzero(entry->points))
            for (unsigned char j = 0; j < 3; j++)
                if (entry->initials[j] < 'A' || entry->initials[j] > 'Z')
                    return false;
    }
    return true;
}

static void scores_load(void)
{
    for (unsigned char slot = 0; slot < 2; slot++)
    {
        score_disk_io(SCORE_SAVER + slot * 2 + 1, 0);
        if (score_valid(score_disk_table))
        {
            unsigned char newer = score_disk_table->serial - score_table.serial;
            if (score_active_slot == SCORE_NO_SLOT || (newer && newer < 128))
            {
                score_table = *score_disk_table;
                score_active_slot = slot;
            }
        }
    }
}

/* A new record is written to the older of two independently checked pages. */
static void scores_save(void)
{
    /* A drive can read back cached track data even on a protected disk. */
    score_disk_io(SCORE_SWITCH, 0);
    if (score_locked)
    {
        score_save_failed = 1;
        return;
    }
    unsigned char slot = score_active_slot == SCORE_NO_SLOT ? 0 : score_active_slot ^ 1;
    unsigned char bundle = SCORE_SAVER + slot * 2;
    score_table.serial++;
    unsigned crc = score_crc(&score_table);
    score_table.crc_lo = crc;
    score_table.crc_hi = crc >> 8;
    memset((void *)SCORE_DISK_PAGE, 0, 256);
    *score_disk_table = score_table;
    score_disk_io(bundle, 1);
    score_disk_io(bundle + 1, 0);
    score_save_failed = memcmp(score_disk_table, &score_table, sizeof(score_table)) != 0;
    if (!score_save_failed)
        score_active_slot = slot;
}

static __noinline unsigned char score_position(const unsigned char *points)
{
    for (unsigned char i = 0; i < SCORE_COUNT; i++)
        if (score_higher(points, score_table.entries[i].points))
            return i;
    return SCORE_COUNT;
}

static bool scores_receive(void)
{
    if (score_handoff_marker[0] != 'M' || score_handoff_marker[1] != 'B' ||
        score_handoff_marker[2] != 'H' || score_handoff_marker[3] != 'S')
        return false;
    score_handoff_marker[0] = 0;
    for (unsigned char i = 0; i < 3; i++)
        score_pending[i] = score_handoff_points[i];
    if (score_bcd(score_pending) && score_nonzero(score_pending))
        score_entry = score_position(score_pending);
    return true;
}

static void scores_row(unsigned char index, const unsigned char *points, const char *initials,
                       unsigned char color)
{
    char rank[2] = {'1' + index, 0};
    char name[4] = "---";
    char digits[9] = "--------";
    unsigned char y = 7 + index * 2;
    if (score_nonzero(points))
    {
        memcpy(name, initials, 3);
        for (unsigned char i = 0; i < 3; i++)
        {
            digits[i * 2] = '0' + (points[i] >> 4);
            digits[i * 2 + 1] = '0' + (points[i] & 15);
        }
        digits[6] = digits[7] = '0';
        for (unsigned char i = 0; i < 7 && digits[i] == '0'; i++)
            digits[i] = ' ';
    }
    screen_text(8, y, rank, color);
    screen_text(14, y, name, color);
    screen_text(24, y, digits, color);
}

static void scores_footer(void)
{
    if (score_save_failed)
        screen_text(11, 19, score_locked ? "DISK IS READ ONLY" : "DISK WRITE FAILED", 2);
    screen_text(10, 21, "FIRE STARTS A GAME", 7);
    screen_text(12, 23, "RIGHT FOR TITLE", 1);
}

/* The preview already placed all the other rows. Clearing the entire
 * screen here could miss FIRE being released after the disk write. */
static void scores_commit(void)
{
    for (unsigned char i = SCORE_COUNT - 1; i > score_entry; i--)
        score_table.entries[i] = score_table.entries[i - 1];
    memcpy(score_table.entries[score_entry].points, score_pending, 3);
    memcpy(score_table.entries[score_entry].initials, score_initials, 3);
    unsigned char row = score_entry;
    score_entry = SCORE_COUNT;
    scores_save();
    scores_row(row, score_pending, score_initials, 1);
    screen_text(14 + score_cursor, 8 + row * 2, " ", 1);
    memset(CARD_SCREEN + 19 * 40, 0, 5 * 40);
    scores_footer();
}

static void scores_draw(void)
{
    bool entering = score_entry < SCORE_COUNT;
    screen_clear();
    screen_text(14, 3, "HIGH SCORES", 7);
    for (unsigned char i = 0; i < SCORE_COUNT; i++)
    {
        if (i == score_entry)
            scores_row(i, score_pending, score_initials, 7);
        else
        {
            const HighScore *entry = score_table.entries + (i > score_entry ? i - 1 : i);
            scores_row(i, entry->points, entry->initials, 1);
        }
    }
    if (entering)
    {
        screen_text(14 + score_cursor, 8 + score_entry * 2, "^", 7);
        screen_text(8, 19, "UP/DOWN CHANGES LETTER", 1);
        screen_text(7, 21, "LEFT/RIGHT MOVES CURSOR", 1);
        screen_text(11, 23, "FIRE SAVES INITIALS", 7);
    }
    else
        scores_footer();
}

static void scores_edit(unsigned char pressed)
{
    if (!pressed)
        return;
    if (pressed & 1)
        score_initials[score_cursor] = score_initials[score_cursor] == 'Z' ? 'A' : score_initials[score_cursor] + 1;
    if (pressed & 2)
        score_initials[score_cursor] = score_initials[score_cursor] == 'A' ? 'Z' : score_initials[score_cursor] - 1;
    if ((pressed & 4) && score_cursor)
        score_cursor--;
    if ((pressed & 8) && score_cursor < 2)
        score_cursor++;
    scores_row(score_entry, score_pending, score_initials, 7);
    screen_text(14, 8 + score_entry * 2, "   ", 1);
    screen_text(14 + score_cursor, 8 + score_entry * 2, "^", 7);
}
