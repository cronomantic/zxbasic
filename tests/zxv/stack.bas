REM zxbc --stack 8192: the heap gets 24 KB more (ZX-V D230). With the 32 KB
REM of the stack by default this local array (164 KB) does not fit: stackdef
SUB grande()
    DIM a(40999) AS ULONG
    a(40999) = 7
    PRINT a(40999)
END SUB
grande()
