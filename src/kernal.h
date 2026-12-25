/* Run the ROM routines from the gap between the card font and the screen.
 * Names are raw uppercase PETSCII. The title alone loads another program.
 * During a game LOAD only replaces the house data at $6000. */
#pragma section(disk_io,0)
#pragma region(disk_io,0x4200,0x4400,,,{disk_io})
#pragma code(disk_io)
__asm kernal_prepare
{
    sei
    cld
    lda #$35
    sta $01
    lda #0
    sta $d01a
    sta $d015
    sta $d418
    lda #$0f
    sta $d019
    lda #$7f
    sta $dc0d
    sta $dd0d
    lda $dc0d
    lda $dd0d
    lda #$2f
    sta $00
    lda #$37
    sta $01
    lda #0
    ldx #2
zp:
    sta $00,x
    inx
    bne zp
    ldx #0
pages:
    sta $0200,x
    sta $0300,x
    inx
    bne pages
    lda #4
    sta $0288
    jsr $ff8a
    jsr $ff84
    jsr $ff81
    jsr $ffe7
    lda #0
    sta $d011
    sta $d020
    sta $d021
    jsr $ff90
    lda #$ff
    sta $91
    lda #1
    ldx #8
    ldy #1
    jmp $ffba
}

#ifdef FRONTEND
static const unsigned char title_filename[4] = {'G','A','M','E'};
__asm title_load
{
    ldx #$ff
    txs
    jsr kernal_prepare
    ldx #3
name:
    lda title_filename,x
    sta $0240,x
    dex
    bpl name
    lda #4
    ldx #$40
    ldy #2
    jsr $ffbd
    /* The incoming SFX may overwrite all of $0801..$cfff. */
    ldx #31
copy:
    lda stub,x
    sta $0200,x
    dex
    bpl copy
    cli
    jmp $0200
stub:
    lda #0
    jsr $ffd5
    sei
    bcs failed
    jmp $080d
failed:
    lda #2
    sta $d020
    bne failed
}
#else
static byte saved_zp[256];
static const byte house_name[5] = {'H','O','U','S','E'};
__asm kernal_house
{
    ldx #2
save:
    lda $00,x
    sta saved_zp,x
    inx
    bne save
    jsr kernal_prepare
    lda #$35
    sta $01
    ldx #4
name:
    lda house_name,x
    sta $0240,x
    dex
    bpl name
    lda loading
    ora #$30
    sta $0245
    lda #$37
    sta $01
    lda #6
    ldx #$40
    ldy #2
    jsr $ffbd
    cli
    lda #0
    jsr $ffd5
    sei
    bcc finished
    lda #0
    sta $8000
finished:
    lda #$35
    sta $01
    lda #$7f
    sta $dc0d
    sta $dd0d
    lda $dc0d
    lda $dd0d
    ldx #2
restore:
    lda saved_zp,x
    sta $00,x
    inx
    bne restore
    rts
}
#endif
#pragma code(code)
