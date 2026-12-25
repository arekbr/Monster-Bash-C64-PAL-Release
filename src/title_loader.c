#ifdef MB_SPARKLE
#include "sparkle_transfer.h"
__asm title_load
{
    lda #1
    jmp sparkle_transfer
}
#else
#include "kernal.h"
#endif
