' ----------------------------------------------------------------
' This file is released under the MIT License
'
' zxvtexts.bas: the texts of a game, compressed and by languages (ZX-V SDK
' zxv_texts.h, ZX-V D249). They are written on the PC, one file per
' language, and packed with the textpack.py of the SDK:
'
'   textpack.py -o texts texts.en.txt texts.es.txt --bas
'
' It leaves texts.bas (their names: txt_kitchen...) and texts-en.bin,
' texts-es.bin, for the card or for --embed.
'
'   #include <zxvtexts.bas>
'   #include "texts.bas"
'   IF TEXTOPEN("texts-en.bin", txt_signature) <> 0 THEN STOP
'   TEXTHOLE 0, "Ana"
'   FONTROM 0
'   LET n = TEXTWRAP(TEXTGET(txt_kitchen), 240, 0)
'   LET y = TEXTDRAW(0, 8, 8, 0, n)
' ----------------------------------------------------------------

#ifndef __LIBRARY_ZXVTEXTS__
REM Avoid recursive / multiple inclusion
#define __LIBRARY_ZXVTEXTS__

#include <zxvfont.bas>

#pragma push(case_insensitive)
#pragma case_insensitive = True

REM Errors of TEXTOPEN (and the ones of the files: 0 is fine)
CONST TEXTDATA as Long = -68
CONST TEXTOTHER as Long = -69

REM TEXTOPEN(f$[, signature[, whole]]): opens the texts of a language
REM (closing the ones before). Only its tables go to the memory and each
REM text is read from the file when it is asked for; with whole = 1, all of
REM it, and the file is closed. 0, or an error: TEXTDATA (it is not a file
REM of textpack.py, or it is damaged), TEXTOTHER (it is not the one of that
REM signature: pack and compile again) or the ones of the files
function TEXTOPEN(ByVal f as String, signature as ULong = 0, whole as UByte = 0) as Long
    asm
    lw a0, 8(s0)
    lw a1, 12(s0)
    lw a2, 16(s0)
    zxb_ccall zxb_text_open
    end asm
end function

REM TEXTCLOSE: closes them and empties the holes
sub TEXTCLOSE()
    asm
    zxb_ccall zxb_text_close
    end asm
end sub

REM TEXTCOUNT(): how many there are (0: none open)
function TEXTCOUNT() as UInteger
    asm
    zxb_ccall zxb_text_count
    end asm
end function

REM TEXTHOLE n, t$: what goes in hole {n} (0 to 7) of the texts from now on
sub TEXTHOLE(n as UByte, ByVal t as String)
    asm
    lw a0, 8(s0)
    lw a1, 12(s0)
    zxb_ccall zxb_text_hole
    end asm
end sub

REM TEXTGET(id): text id, with its holes filled and the marks of its styles
REM (TEXTPLAIN takes them out); "" if the file cannot be read. A number that
REM is not there is B Integer out of range
function TEXTGET(id as UInteger) as String
    asm
    lw a0, 8(s0)
    zxb_ccall zxb_text_get
    end asm
end function

REM TEXTPLAIN(t$): without the marks of the styles, for PRINT
function TEXTPLAIN(ByVal t as String) as String
    asm
    lw a0, 8(s0)
    zxb_ccall zxb_text_plain
    end asm
end function

REM TEXTWRAP(t$, w[, n[, scale]]): cuts t$ into lines of up to w without
REM breaking words, and says how many. With font n (0-3, FONTROM or
REM FONTGRAB) w is in pixels; with -1, in letters, for PRINT. The lines stay
REM for TEXTLINE and TEXTDRAW until the next TEXTWRAP
function TEXTWRAP(ByVal t as String, w as Integer, n as Integer = -1, scale as UByte = 1) as Integer
    asm
    lw a0, 8(s0)
    lw a1, 12(s0)
    lw a2, 16(s0)
    lw a3, 20(s0)
    zxb_ccall zxb_text_wrap
    end asm
end function

REM TEXTLINE(i): line i (from 0) of the last TEXTWRAP, without its styles
function TEXTLINE(i as UInteger) as String
    asm
    lw a0, 8(s0)
    zxb_ccall zxb_text_line
    end asm
end function

REM TEXTCOLOUR s, c: the colour of style s (txt_style_...; 0, the rest)
sub TEXTCOLOUR(s as UByte, c as Integer)
    asm
    lw a0, 8(s0)
    lw a1, 12(s0)
    zxb_ccall zxb_text_colour
    end asm
end sub

REM TEXTDRAW(n, x, y, first, count[, scale[, leading]]): draws with font n
REM count lines of the last TEXTWRAP, from line first, at (x, y), with
REM leading pixels between them. It gives the y of the next one
function TEXTDRAW(n as UByte, x as Integer, y as Integer, first as Integer, count as Integer, scale as UByte = 1, leading as UByte = 0) as Integer
    asm
    lw a0, 8(s0)
    lw a1, 12(s0)
    lw a2, 16(s0)
    lw a3, 20(s0)
    lw a4, 24(s0)
    lw a5, 28(s0)
    lw a6, 32(s0)
    zxb_ccall zxb_text_draw
    end asm
end function

REM TEXTROWS(n, h[, scale[, leading]]): how many lines fit in h pixels
function TEXTROWS(n as UByte, h as Integer, scale as UByte = 1, leading as UByte = 0) as Integer
    asm
    lw a0, 8(s0)
    lw a1, 12(s0)
    lw a2, 16(s0)
    lw a3, 20(s0)
    zxb_ccall zxb_text_rows
    end asm
end function

#pragma pop(case_insensitive)

#endif
