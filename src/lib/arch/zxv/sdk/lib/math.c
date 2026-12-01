/*
 * math.c - Cuentas para juegos sin coma flotante (include/zxv_math.h).
 *
 * Opcional: añádelo a los ficheros de tu programa ($(SDK)/lib/math.c) si
 * usas zxv_math.h. La tabla del seno es la del motor gráfico de la ROM
 * (rom/tools/mksin.py: sin(i·90°/256) en 16.16), así que zxv_sin da lo
 * mismo que el seno con el que m7_camera y m7_affine calculan sus líneas.
 */
#include "zxv_math.h"

static const int32_t sin_q[257] = {
    0, 402, 804, 1206, 1608, 2010, 2412, 2814,
    3216, 3617, 4019, 4420, 4821, 5222, 5623, 6023,
    6424, 6824, 7224, 7623, 8022, 8421, 8820, 9218,
    9616, 10014, 10411, 10808, 11204, 11600, 11996, 12391,
    12785, 13180, 13573, 13966, 14359, 14751, 15143, 15534,
    15924, 16314, 16703, 17091, 17479, 17867, 18253, 18639,
    19024, 19409, 19792, 20175, 20557, 20939, 21320, 21699,
    22078, 22457, 22834, 23210, 23586, 23961, 24335, 24708,
    25080, 25451, 25821, 26190, 26558, 26925, 27291, 27656,
    28020, 28383, 28745, 29106, 29466, 29824, 30182, 30538,
    30893, 31248, 31600, 31952, 32303, 32652, 33000, 33347,
    33692, 34037, 34380, 34721, 35062, 35401, 35738, 36075,
    36410, 36744, 37076, 37407, 37736, 38064, 38391, 38716,
    39040, 39362, 39683, 40002, 40320, 40636, 40951, 41264,
    41576, 41886, 42194, 42501, 42806, 43110, 43412, 43713,
    44011, 44308, 44604, 44898, 45190, 45480, 45769, 46056,
    46341, 46624, 46906, 47186, 47464, 47741, 48015, 48288,
    48559, 48828, 49095, 49361, 49624, 49886, 50146, 50404,
    50660, 50914, 51166, 51417, 51665, 51911, 52156, 52398,
    52639, 52878, 53114, 53349, 53581, 53812, 54040, 54267,
    54491, 54714, 54934, 55152, 55368, 55582, 55794, 56004,
    56212, 56418, 56621, 56823, 57022, 57219, 57414, 57607,
    57798, 57986, 58172, 58356, 58538, 58718, 58896, 59071,
    59244, 59415, 59583, 59750, 59914, 60075, 60235, 60392,
    60547, 60700, 60851, 60999, 61145, 61288, 61429, 61568,
    61705, 61839, 61971, 62101, 62228, 62353, 62476, 62596,
    62714, 62830, 62943, 63054, 63162, 63268, 63372, 63473,
    63572, 63668, 63763, 63854, 63944, 64031, 64115, 64197,
    64277, 64354, 64429, 64501, 64571, 64639, 64704, 64766,
    64827, 64884, 64940, 64993, 65043, 65091, 65137, 65180,
    65220, 65259, 65294, 65328, 65358, 65387, 65413, 65436,
    65457, 65476, 65492, 65505, 65516, 65525, 65531, 65535,
    65536,
};

/* Un cuarto de vuelta, con p en [0, 0x4000] (1/64 de paso de la tabla). */
static int32_t sin_quarter(uint32_t p)
{
    uint32_t idx = p >> 6, frac = p & 63;
    if (idx >= 256)
        return sin_q[256];
    int32_t s0 = sin_q[idx], s1 = sin_q[idx + 1];
    return s0 + (int32_t)(((uint32_t)(s1 - s0) * frac) >> 6);
}

zxv_fix zxv_sin(int32_t a)
{
    uint32_t u = (uint32_t)a & 0xFFFFu, o = u & 0x3FFFu, quad = u >> 14;
    int32_t v = sin_quarter(quad & 1 ? 0x4000u - o : o);   /* 90°-180°: espejo */
    return quad & 2 ? -v : v;
}

zxv_fix zxv_cos(int32_t a) { return zxv_sin(a + 0x4000); }

/* atan2 con CORDIC: se gira el vector hacia el eje x con pasos de atan(2^-i)
 * sumando lo girado (en 1/2^24 de vuelta). Antes se lleva al semiplano de
 * x >= 0 (sumando media vuelta) y a entre 2^27 y 2^29 de tamaño (de una vez,
 * con clz): ni se desborda ni pierde precisión con vectores pequeños. Tras
 * 11 pasos queda menos de atan(2^-10) por girar, y ahí atan(y/x) es y/x (a
 * menos de 2^-31 de vuelta): una división en vez de otros 11 pasos (D155). */
static const int32_t atan_steps[11] = {
    2097152, 1238021, 654136, 332050, 166669, 83416, 41718, 20860, 10430, 5215, 2608,
};

int32_t zxv_atan2(int32_t y, int32_t x)
{
    if (x == 0 && y == 0)
        return 0;
    int64_t X = x, Y = y;
    int32_t acc = 0;
    if (X < 0) {
        X = -X;
        Y = -Y;
        acc = 1 << 23;                          /* media vuelta */
    }
    uint32_t ay = (uint32_t)(Y < 0 ? -Y : Y);   /* hasta 2^31: cabe */
    uint32_t m = (uint32_t)X > ay ? (uint32_t)X : ay;
    int bits = 32 - __builtin_clz(m);           /* m tiene 'bits' cifras */
    if (bits > 29) {
        X >>= bits - 29;                        /* hasta [2^28, 2^29) */
        Y >>= bits - 29;
    } else if (bits < 28) {
        X *= (int64_t)1 << (28 - bits);         /* hasta [2^27, 2^28); no <<: Y puede ser negativa */
        Y *= (int64_t)1 << (28 - bits);
    }
    int32_t cx = (int32_t)X, cy = (int32_t)Y;
    for (int i = 0; i < 11; i++) {
        int32_t dx = cx >> i, dy = cy >> i;
        if (cy > 0) {
            cx += dy;
            cy -= dx;
            acc += atan_steps[i];
        } else {
            cx -= dy;
            cy += dx;
            acc -= atan_steps[i];
        }
    }
    /* Lo que queda: cx está entre 2^27,7 y 2^30,3 y |cy| no pasa de
     * cx·2^-10, así que cy·2^10 cabe. z es y/x en 2^-23, redondeado; por
     * 2^24/(2π)/2^23 (20861/65536) pasa a 1/2^24 de vuelta. */
    int32_t num = cy * 1024, den = cx >> 13;
    int32_t z = (num + (num < 0 ? -(den >> 1) : den >> 1)) / den;
    acc += (z * 20861 + 32768) >> 16;
    return ((acc + 128) >> 8) & 0xFFFF;
}

/* La raíz de partida para n normalizado (de 2^30 a 2^32): la del centro de
 * su tramo de 2^24, por los 8 bits altos (tools: sqrt((i + 0,5)·2^24)). */
static const uint16_t sqrt_start[192] = {
    32896, 33150, 33402, 33652, 33900, 34147, 34392, 34635, 34876, 35116, 35354, 35590,
    35825, 36059, 36291, 36521, 36750, 36978, 37204, 37429, 37652, 37874, 38095, 38315,
    38533, 38750, 38966, 39181, 39394, 39606, 39818, 40028, 40237, 40445, 40652, 40857,
    41062, 41266, 41469, 41671, 41871, 42071, 42270, 42468, 42665, 42861, 43057, 43251,
    43445, 43637, 43829, 44020, 44210, 44400, 44588, 44776, 44963, 45149, 45334, 45519,
    45703, 45886, 46069, 46250, 46431, 46612, 46791, 46970, 47149, 47326, 47503, 47679,
    47855, 48030, 48204, 48378, 48551, 48723, 48895, 49067, 49237, 49407, 49577, 49746,
    49914, 50082, 50249, 50416, 50582, 50747, 50912, 51077, 51241, 51404, 51567, 51730,
    51892, 52053, 52214, 52374, 52534, 52694, 52853, 53011, 53169, 53327, 53484, 53640,
    53797, 53952, 54108, 54262, 54417, 54571, 54724, 54877, 55030, 55182, 55334, 55485,
    55636, 55787, 55937, 56087, 56236, 56385, 56534, 56682, 56830, 56977, 57124, 57271,
    57417, 57563, 57709, 57854, 57999, 58143, 58287, 58431, 58574, 58717, 58860, 59002,
    59144, 59286, 59427, 59568, 59709, 59849, 59989, 60129, 60268, 60407, 60546, 60684,
    60822, 60960, 61098, 61235, 61372, 61508, 61644, 61780, 61916, 62051, 62186, 62321,
    62456, 62590, 62724, 62857, 62991, 63124, 63256, 63389, 63521, 63653, 63785, 63916,
    64047, 64178, 64309, 64439, 64569, 64699, 64828, 64957, 65086, 65215, 65344, 65472,
};

uint32_t zxv_isqrt(uint32_t v)
{
    if (v < 2)
        return v;
    /* n = v·4^k, de 2^30 a 2^32: su raíz es la de v por 2^k. Desde la de
     * la tabla (a menos de 1/256), un paso de Newton la deja a 2 o menos
     * por encima (nunca por debajo); al deshacer el 2^k, la corrección. */
    int k = __builtin_clz(v) >> 1;
    uint32_t n = v << (2 * k);
    uint32_t r = sqrt_start[(n >> 24) - 64];
    r = (r + n / r) >> 1;
    r >>= k;
    if (r > 65535)
        r = 65535;
    while (r * r > v)
        r--;
    return r;
}

uint32_t zxv_isqrt64(uint64_t v)
{
    if (v <= 0xFFFFFFFFu)
        return zxv_isqrt((uint32_t)v);
    /* n = v·4^k, de 2^62 a 2^64. La raíz de la mitad alta (hi) da los 16
     * bits altos (r1) y su resto; los 16 bajos, una división del resto
     * entre 2·r1 (Karatsuba). Sale a unas pocas unidades; al deshacer el
     * 2^k, se corrige con r² (dos multiplicaciones). */
    int k = __builtin_clzll(v) >> 1;
    uint64_t n = v << (2 * k);
    uint32_t hi = (uint32_t)(n >> 32), lo = (uint32_t)n;
    uint32_t r1 = zxv_isqrt(hi), rem = hi - r1 * r1;   /* rem <= 2·r1 < 2^17 */
    uint32_t q = ((rem << 15) | (lo >> 17)) / r1;
    uint64_t r = ((uint64_t)r1 << 16) + q;
    r >>= k;
    if (r > 0xFFFFFFFFu)
        r = 0xFFFFFFFFu;
    while (r * r > v)
        r--;
    while (r < 0xFFFFFFFFu && (r + 1) * (r + 1) <= v)
        r++;
    return (uint32_t)r;
}

zxv_fix zxv_fsqrt(zxv_fix v) { return v <= 0 ? 0 : (zxv_fix)zxv_isqrt64((uint64_t)v << 16); }

uint32_t zxv_hypot(int32_t x, int32_t y)
{
    return zxv_isqrt64((uint64_t)((int64_t)x * x) + (uint64_t)((int64_t)y * y));
}

static uint32_t rng_state = 2463534242u;

uint32_t zxv_rand_next(uint32_t *state)
{
    uint32_t s = *state ? *state : 1;
    s ^= s << 13;
    s ^= s >> 17;
    s ^= s << 5;
    *state = s;
    return s;
}

void zxv_srand(uint32_t seed) { rng_state = seed ? seed : 1; }

uint32_t zxv_rand(void) { return zxv_rand_next(&rng_state); }

int zxv_rand_range(int lo, int hi)
{
    if (hi < lo) {
        int t = lo;
        lo = hi;
        hi = t;
    }
    uint32_t span = (uint32_t)hi - (uint32_t)lo + 1u;
    uint32_t r = zxv_rand();
    if (span == 0)                              /* todos los int */
        return (int)r;
    return (int)((uint32_t)lo + (uint32_t)(((uint64_t)r * span) >> 32));
}
