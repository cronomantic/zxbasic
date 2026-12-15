REM sdktexts.bas: zxvtexts.bas (ZX-V SDK zxv_texts.h, D249). The texts of
REM sdktexts.inc, packed with textpack.py; texts-en.bin goes inside the
REM .zxv (sdktexts.opt) and texts-es.bin on the card (sdktexts.sd)
#include <zxvtexts.bas>
#include "sdktexts.inc/texts.bas"

DIM n, y as Integer
DIM k as UByte

PRINT TEXTOPEN("texts-fr.bin")
PRINT TEXTOPEN("texts-es.bin", txt_signature + 1)
PRINT TEXTOPEN("sdktexts.txt"); " "; TEXTCOUNT()
FOR k = 0 TO 1
    PRINT TEXTOPEN("texts-es.bin", txt_signature, k); " "; TEXTCOUNT()
    TEXTHOLE 0, "Ana"
    TEXTHOLE 1, STR$(12)
    PRINT TEXTPLAIN(TEXTGET(txt_hit))
NEXT k
PRINT TEXTOPEN("texts-en.bin", txt_signature)
PRINT TEXTGET(txt_hit)
TEXTHOLE 0, "somebody with a really long name, so long that the text does not fit at first"
TEXTHOLE 1, "1"
PRINT TEXTGET(txt_hit)
PRINT TEXTGET(txt_yes); LEN(TEXTGET(txt_room))

LET n = TEXTWRAP(TEXTGET(txt_room), 28)
FOR k = 0 TO n - 1
    PRINT k; " "; TEXTLINE(k); "|"
NEXT k

FONTROM 0
TEXTCOLOUR 0, 7
TEXTCOLOUR txt_style_thing, 14
LET n = TEXTWRAP(TEXTGET(txt_room), 200, 0)
PRINT n; " "; TEXTROWS(0, 64, 1, 2)
CLS
LET y = TEXTDRAW(0, 8, 100, 0, n, 1, 2)
PRINT y; " "; TEXTDRAW(0, 8, 100, n, 5)
TEXTCLOSE
PRINT TEXTCOUNT()
PRINT TEXTGET(txt_room)
