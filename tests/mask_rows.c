/* Run the actual 6502 row loop in Oscar64's native emulator. Both buffers
 * cross a page boundary. Exercise every bit pair and all horizontal shifts. */
typedef unsigned char byte;
#include "../src/mask_rows.c"

int main(void)
{
    volatile byte *a = (volatile byte *)0x60ef;
    volatile byte *b = (volatile byte *)0x62f9;
    __asm volatile { jsr init_shifts }
    for (unsigned i = 0; i < 256; i++)
    {
        unsigned value = i << 8;
        for (byte shift = 0; shift < 8; shift++)
        {
            unsigned k = ((unsigned)shift << 8) | i;
            if (((byte *)0xe000)[k] != value >> 8 ||
                ((byte *)0xe800)[k] != (byte)value)
                return 1;
            value >>= 1;
        }
    }
    for (byte i = 0; i < 48; i++)
        a[i] = b[i] = 0;
    for (byte shift = 0; shift < 16; shift++)
        for (byte x = 0; x < 16; x++)
            for (byte y = 0; y < 16; y++)
            {
                byte r = ((x*13 + y*3 + shift) % 24)*2;
                a[r+(x>>3)] = 1 << (x & 7);
                b[r+(y>>3)] = 1 << (y & 7);
                left_rows = (const byte *)a;
                right_rows = (const byte *)b;
                row_count = 24;
                row_shift = shift;
                __asm volatile { jsr test_rows }
                if (row_hit != (x == y+shift))
                    return 2;
                a[r+(x>>3)] = b[r+(y>>3)] = 0;
            }
    return 0;
}
