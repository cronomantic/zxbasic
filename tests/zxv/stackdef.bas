REM The same array as stack.bas, without --stack: 4 Out of memory
SUB grande()
    DIM a(40999) AS ULONG
    a(40999) = 7
    PRINT a(40999)
END SUB
grande()
