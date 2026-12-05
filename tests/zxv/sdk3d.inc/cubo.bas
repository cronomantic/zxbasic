' Generado por sdk/tools/obj2c.py --bas a partir de cubo.obj: para
' zxv3d.bas (el bloque del modelo de zxv_3d.h, D220).

DIM cubo(127) AS UBYTE => { _
    128, 0, 0, 0, 16, 0, 0, 0, 8, 0, 6, 0, 183, 27, 1, 0, _
    60, 0, 0, 0, 0, 0, 0, 0, 0, 0, 8, 0, 6, 0, 0, 0, _
    0, 0, 0, 0, 0, 16, 0, 240, 0, 16, 0, 16, 0, 16, 0, 16, _
    0, 240, 0, 16, 0, 16, 0, 240, 0, 240, 0, 16, 0, 240, 0, 16, _
    0, 240, 0, 16, 0, 16, 0, 240, 0, 16, 0, 240, 0, 240, 0, 240, _
    0, 240, 0, 240, 4, 162, 0, 0, 1, 2, 3, 4, 162, 0, 4, 5, _
    6, 7, 4, 145, 0, 2, 4, 7, 3, 4, 145, 0, 6, 5, 1, 0, _
    4, 196, 0, 1, 5, 4, 2, 4, 196, 0, 7, 6, 0, 3, 0, 0 }

' cubo_model(n): el modelo n de MODEL3D, ADD3D...
SUB cubo_model(n AS UBYTE)
    MODEL3D n, @cubo(0)
END SUB
