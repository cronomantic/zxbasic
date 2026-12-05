/*
 * 3d.c - 3D sencillo: modelos de caras planas con sombreado por tramas
 * (include/zxv_3d.h).
 *
 * Opcional: añade $(SDK)/lib/3d.c y $(SDK)/lib/math.c a tu programa.
 *
 * zxv_3d_add mira primero la esfera que envuelve el modelo (su radio va en
 * el modelo) frente a los cinco planos de la vista: si queda fuera de uno,
 * no hace nada más; si queda dentro de todos, proyecta cada vértice una vez
 * y guarda las caras sin recortarlas ni partirlas (las que dan la espalda
 * las quita por el área de sus puntos en la pantalla). Si no, pasa los
 * vértices a coordenadas de la cámara (una sola matriz: la de la cámara
 * traspuesta por la del objeto), quita las caras que dan la espalda, calcula
 * su tono con la luz, las recorta contra la pirámide de la vista (el plano
 * de cerca y los cuatro lados, con un margen) y guarda sus puntos ya
 * proyectados. Trozo a trozo del modelo (D220): los vértices de uno, y
 * luego sus caras, que solo usan los suyos; las
 * no convexas, partidas en triángulos (recortada, una cara así podría tener
 * muchos más puntos de los que caben). zxv_3d_draw las ordena de lejos a
 * cerca por la distancia media de sus vértices y las rellena con
 * zxv_gfx_poly: el color claro donde la trama del tono tiene un 1 y el
 * oscuro en lo demás (cambiando la trama del motor solo cuando cambia: es
 * cara). Todo con enteros (64 bits en las cuentas largas).
 */
#include <stdint.h>

#include "zxv_3d.h"

#ifdef ZXV_LIB_HOST
/* Las pruebas en el PC (emulator/tests/sdklib/3d_host.c): el motor de la
 * ROM compilado para el PC. */
#include "gfx.h"
#define zxv_gfx_poly gfx_poly
#define zxv_gfx_line gfx_line
#define zxv_gfx_pattern gfx_pattern
#else
#include "zxv_gfx.h"
#endif

#define GUARD       16                  /* píxeles de margen fuera de la vista al recortar */
#define MAX_POINTS  (ZXV_3D_MAX_FACES * 6)    /* de media, 6 por cara (recortadas, alguna más) */
#define CLIP_MAX    (ZXV_3D_FACE_SIDES + 16)  /* puntos al recortar: una cara convexa no pasa de
                                               * FACE_SIDES + 5; zxv_gfx_poly dibuja 64 */
#define FOCAL_MAX   0x7FFF              /* más, las cuentas de los planos se desbordarían */

typedef struct {
    int64_t depth;                      /* para ordenar: la z media, 16.16 */
    uint16_t at;                        /* sus puntos en pts[] */
    uint8_t n;                          /* cuántos */
    uint8_t dark, light, level;         /* colores y tono (0 oscuro ... 4 claro) */
} face_t;

static face_t faces[ZXV_3D_MAX_FACES];
static uint16_t order[ZXV_3D_MAX_FACES];
static int16_t pts[MAX_POINTS * 2];
static uint8_t edges[(MAX_POINTS + 7) / 8];     /* bit a 1: el lado que sale de ese punto es un borde
                                                 * de la cara (con líneas, solo esos) */
static int nfaces, npts;
#if ZXV_3D_CHUNK < 32 || ZXV_3D_CHUNK > 256
#error "ZXV_3D_CHUNK: de 32 a 256 (los vértices de una cara están en su trozo, con índices de un byte)"
#endif

/* Los datos del modelo, leídos de su bloque de bytes (D220): con may_alias,
 * GCC no da por hecho que un int16 no puede estar en un uint8_t[]. */
typedef int16_t __attribute__((may_alias)) i16_t;
typedef uint16_t __attribute__((may_alias)) u16_t;
typedef uint32_t __attribute__((may_alias)) u32_t;

/* Los vértices del trozo que se está haciendo, en la cámara: en 32 bits
 * (D159; eran 64, el doble de memoria), bajados cv_shift bits si el modelo
 * está tan lejos que no cabrían (más de 32.768 unidades de la cámara en
 * algún eje, contando su radio: solo pierden decimales los lejanos). Su
 * valor de verdad: cv << cv_shift. */
static int32_t cv[ZXV_3D_CHUNK][3];
static int cv_shift;
static uint16_t rank[ZXV_3D_MAX_FACES];  /* con bsp: el puesto de cada cara en el orden de dibujo */
static uint8_t front_side[(ZXV_3D_MAX_FACES + 7) / 8];  /* con bsp: la cámara, delante de su plano */
static int16_t sv[ZXV_3D_CHUNK][2];      /* y en la pantalla, si el modelo está entero en la vista */
static int64_t pnorm[5];                /* lo que mide la normal de cada plano de la vista */

static zxv_3d_camera cam;
static zxv_3d_xform view;                  /* la cámara: su rotación (para trasponer) y su sitio */
static zxv_3d_vec light_cam;              /* la luz, unitaria, en la cámara */
static zxv_3d_vec light_world = { -0x5555, 0x9D89, -0x5555 };   /* arriba, delante, a la izquierda */
static int ambient = 1;
static int wire = -1;

/* --- Matrices ------------------------------------------------------------------------ */

static zxv_fix fmul(zxv_fix a, zxv_fix b) { return (zxv_fix)(((int64_t)a * b) >> 16); }

/* Dividir por z sin la división de 64 bits (D180: unos 150 ciclos; esto,
 * una de 32, 19, y un producto). x / z ≈ (|x| · r) >> sh, con r (de 2^16 a
 * 2^17) sacado de los 16 bits de arriba de z, los dos redondeados: un error
 * de menos de 1/30.000 del resultado; en la pantalla, un píxel de más o de
 * menos en un 1 % de los puntos (y nunca más). Un vértice se divide con
 * el mismo r en todas sus caras: sin grietas. Para cocientes de hasta unos
 * 2^31 (los de la pantalla y la luz); z > 0. */
typedef struct {
    uint32_t r;
    int sh;
} zdiv_t;

static __attribute__((noinline, optimize("Os"))) zdiv_t zdiv_make(uint64_t z)    /* sin copiarla: la pila de los juegos */
{
    int lz = __builtin_clzll(z);
    uint32_t zt = (uint32_t)(((z << lz) >> 47) + 1) >> 1;    /* redondeado: de 2^15 a 2^16 */
    uint32_t r = 0xFFFFFFFFu / zt;
    if ((0xFFFFFFFFu - r * zt) * 2 >= zt)                       /* y r, redondeado */
        r++;
    zdiv_t d = { r, 80 - lz };
    return d;
}

static __attribute__((noinline, optimize("Os"))) int64_t zdiv(int64_t x, zdiv_t d)
{
    uint64_t a = x < 0 ? -(uint64_t)x : (uint64_t)x;
    int sh = d.sh, bits = a ? 64 - __builtin_clzll(a) : 0;
    if (bits > 46) {                                    /* a · r, en 63 bits (r < 2^17) */
        a >>= bits - 46;
        sh -= bits - 46;
    }
    uint64_t q = sh > 0 ? (a * d.r) >> sh : a * d.r;
    return x < 0 ? -(int64_t)q : (int64_t)q;
}

/* Lo mismo, en línea, para proyectar los vértices de un modelo (lo que más
 * se repite): z cabe en 32 bits y |x| < 2^46 (x · focal, con x de 32 bits y
 * focal hasta 32767), así que no hace falta mirar ni bajar nada. Los mismos
 * números que zdiv_make y zdiv: el bit de arriba de z, de 32 bits, va al
 * 31 en vez de al 63, y sus 17 bits de arriba son los mismos. */
static inline __attribute__((always_inline)) zdiv_t zdiv_make32(uint32_t z)  /* z > 0 */
{
    int lz = __builtin_clz(z);
    uint32_t zt = (((z << lz) >> 15) + 1) >> 1;
    uint32_t r = 0xFFFFFFFFu / zt;
    if ((0xFFFFFFFFu - r * zt) * 2 >= zt)
        r++;
    zdiv_t d = { r, 48 - lz };
    return d;
}

static inline __attribute__((always_inline)) int64_t zdiv46(int64_t x, zdiv_t d)    /* |x| < 2^46 */
{
    uint64_t a = x < 0 ? -(uint64_t)x : (uint64_t)x;
    uint64_t q = (a * d.r) >> d.sh;                    /* sh = 48 - lz, de 17 a 48 */
    return x < 0 ? -(int64_t)q : (int64_t)q;
}

/* Lo que hay que bajar big (>= 0) para que quepa en 15 bits: el menor sh
 * con big >> sh < 0x8000. De una vez, con clz (D159; antes, de bit en bit:
 * en las caras de los modelos con árbol era lo más caro de zxv_3d_add). */
static int shift15(int64_t big)
{
    int bits = big ? 64 - __builtin_clzll((uint64_t)big) : 0;
    return bits > 15 ? bits - 15 : 0;
}

void zxv_3d_xform_set(zxv_3d_xform *x, int32_t yaw, int32_t pitch, int32_t roll, zxv_fix px, zxv_fix py, zxv_fix pz)
{
    zxv_fix cy = zxv_cos(yaw), sy = zxv_sin(yaw), cp = zxv_cos(pitch), sp = zxv_sin(pitch);
    zxv_fix cr = zxv_cos(roll), sr = zxv_sin(roll);
    /* Ryaw · Rpitch · Rroll, con
     *   Ryaw   = [c 0 s; 0 1 0; -s 0 c]   (z hacia x: gira a la derecha)
     *   Rpitch = [1 0 0; 0 c s; 0 -s c]   (z hacia y: mira arriba)
     *   Rroll  = [c s 0; -s c 0; 0 0 1]   (y hacia x: se inclina a la derecha) */
    zxv_fix a[3][3] = { { cy, 0, sy }, { 0, ZXV_FIX_ONE, 0 }, { -sy, 0, cy } };
    zxv_fix b[3][3] = { { ZXV_FIX_ONE, 0, 0 }, { 0, cp, sp }, { 0, -sp, cp } };
    zxv_fix c[3][3] = { { cr, sr, 0 }, { -sr, cr, 0 }, { 0, 0, ZXV_FIX_ONE } };
    zxv_fix ab[3][3];
    for (int i = 0; i < 3; i++)
        for (int j = 0; j < 3; j++)
            ab[i][j] = fmul(a[i][0], b[0][j]) + fmul(a[i][1], b[1][j]) + fmul(a[i][2], b[2][j]);
    for (int i = 0; i < 3; i++)
        for (int j = 0; j < 3; j++)
            x->m[i][j] = fmul(ab[i][0], c[0][j]) + fmul(ab[i][1], c[1][j]) + fmul(ab[i][2], c[2][j]);
    x->t.x = px;
    x->t.y = py;
    x->t.z = pz;
}

zxv_3d_vec zxv_3d_xform_apply(const zxv_3d_xform *x, zxv_3d_vec p)
{
    zxv_3d_vec r;
    r.x = (zxv_fix)((((int64_t)x->m[0][0] * p.x + (int64_t)x->m[0][1] * p.y + (int64_t)x->m[0][2] * p.z) >> 16) + x->t.x);
    r.y = (zxv_fix)((((int64_t)x->m[1][0] * p.x + (int64_t)x->m[1][1] * p.y + (int64_t)x->m[1][2] * p.z) >> 16) + x->t.y);
    r.z = (zxv_fix)((((int64_t)x->m[2][0] * p.x + (int64_t)x->m[2][1] * p.y + (int64_t)x->m[2][2] * p.z) >> 16) + x->t.z);
    return r;
}

void zxv_3d_xform_mul(zxv_3d_xform *out, const zxv_3d_xform *a, const zxv_3d_xform *b)
{
    zxv_3d_xform r;
    for (int i = 0; i < 3; i++)
        for (int j = 0; j < 3; j++)
            r.m[i][j] = fmul(a->m[i][0], b->m[0][j]) + fmul(a->m[i][1], b->m[1][j]) + fmul(a->m[i][2], b->m[2][j]);
    r.t = zxv_3d_xform_apply(a, b->t);
    *out = r;
}

/* p en la cámara: la rotación de la cámara traspuesta por (p - su sitio). */
static void to_cam(zxv_fix x, zxv_fix y, zxv_fix z, int64_t out[3])
{
    int64_t dx = (int64_t)x - view.t.x, dy = (int64_t)y - view.t.y, dz = (int64_t)z - view.t.z;
    for (int i = 0; i < 3; i++)
        out[i] = ((int64_t)view.m[0][i] * dx + (int64_t)view.m[1][i] * dy + (int64_t)view.m[2][i] * dz) >> 16;
}

/* Un vector de largo 1 (16.16), con la misma dirección. */
static zxv_3d_vec unit(int64_t x, int64_t y, int64_t z)
{
    zxv_3d_vec r = { 0, 0, 0 };
    while (x > 0x3FFFFFFF || x < -0x3FFFFFFF || y > 0x3FFFFFFF || y < -0x3FFFFFFF || z > 0x3FFFFFFF ||
           z < -0x3FFFFFFF) {
        x >>= 1;
        y >>= 1;
        z >>= 1;
    }
    uint32_t len = zxv_isqrt64((uint64_t)(x * x) + (uint64_t)(y * y) + (uint64_t)(z * z));
    if (!len)
        return r;
    r.x = (zxv_fix)(x * 65536 / len);                   /* x * 65536, no x << 16: x puede ser negativo */
    r.y = (zxv_fix)(y * 65536 / len);
    r.z = (zxv_fix)(z * 65536 / len);
    return r;
}

void zxv_3d_light(zxv_fix x, zxv_fix y, zxv_fix z, int amb)
{
    light_world = unit(x, y, z);
    ambient = amb < 0 ? 0 : amb > 4 ? 4 : amb;
}

void zxv_3d_wireframe(int color) { wire = color >= 0 && color <= 15 ? color : -1; }

/* --- El frame -------------------------------------------------------------------------- */

/* La cámara del frame con lo que no son los ángulos ni el sitio (eye: su
 * giro y su sitio). */
static void begin(const zxv_3d_camera *c, const zxv_3d_xform *eye)
{
    cam = *c;
    if (cam.near <= 0)
        cam.near = 0x4000;
    if (cam.w <= 0)
        cam.w = 256;
    if (cam.h <= 0)
        cam.h = 192;
    if (cam.focal <= 0)
        cam.focal = 128;
    if (cam.focal > FOCAL_MAX)
        cam.focal = FOCAL_MAX;
    view = *eye;
    int64_t l[3];
    for (int i = 0; i < 3; i++)                         /* la luz, girada con la cámara */
        l[i] = ((int64_t)view.m[0][i] * light_world.x + (int64_t)view.m[1][i] * light_world.y +
                (int64_t)view.m[2][i] * light_world.z) >> 16;
    light_cam = unit(l[0], l[1], l[2]);
    nfaces = npts = 0;
    /* Los planos de la vista (plane(), abajo) no son unitarios: lo que mide
     * su normal, para saber a qué distancia de cada uno está una esfera. */
    int64_t hw = cam.w / 2 + GUARD, hh = cam.h / 2 + GUARD, f = cam.focal;
    pnorm[0] = 1;
    pnorm[1] = pnorm[2] = (int64_t)zxv_isqrt64((uint64_t)(hw * hw + f * f)) + 1;
    pnorm[3] = pnorm[4] = (int64_t)zxv_isqrt64((uint64_t)(hh * hh + f * f)) + 1;
}

void zxv_3d_begin(const zxv_3d_camera *c)
{
    zxv_3d_xform eye;
    zxv_3d_xform_set(&eye, c->yaw, c->pitch, c->roll, c->pos.x, c->pos.y, c->pos.z);
    begin(c, &eye);
}

void zxv_3d_begin_xform(const zxv_3d_camera *c, const zxv_3d_xform *eye)
{
    if (!eye) {
        zxv_3d_begin(c);
        return;
    }
    begin(c, eye);
}

/* Lo que cuenta un punto para el plano k: >= 0 dentro. Con las coordenadas
 * de la cámara (hasta unos 2^37), la focal hasta FOCAL_MAX y la vista de 16
 * bits, no pasa de unos 2^53. */
static int64_t plane(int k, const int64_t *p)
{
    int64_t hw = cam.w / 2 + GUARD, hh = cam.h / 2 + GUARD, f = cam.focal;
    switch (k) {
    case 0: return p[2] - cam.near;
    case 1: return hw * p[2] + f * p[0];            /* izquierda */
    case 2: return hw * p[2] - f * p[0];            /* derecha */
    case 3: return hh * p[2] - f * p[1];            /* arriba */
    default: return hh * p[2] + f * p[1];           /* abajo */
    }
}

/* a + (b - a) · num / den, con 0 <= num < den: donde cruza un plano el lado
 * de a (dentro) a b (fuera). La fracción, en 1/2^30; b - a (hasta unos
 * 2^38), en dos trozos para que el producto no se desborde. */
static int64_t towards(int64_t a, int64_t b, int64_t num, int64_t den)
{
    while (den >= ((int64_t)1 << 31)) {
        den >>= 1;
        num >>= 1;
    }
    int64_t t = den > 0 ? num * ((int64_t)1 << 30) / den : 0;
    int64_t d = b - a, hi = d >> 16, lo = d & 0xFFFF;
    return a + ((hi * t) >> 14) + ((lo * t) >> 30);
}

/* Recorta el polígono in (n puntos; ei[i]: el lado de i a i + 1 es un borde
 * de la cara) contra el plano k, en out y eo. Devuelve cuántos puntos
 * quedan, o -1 si pasarían de CLIP_MAX. Cada cruce se calcula desde el punto
 * de dentro: el lado que comparten dos triángulos de una cara queda igual
 * en los dos, sin rendijas entre ellos. */
static int clip(int64_t (*in)[3], const uint8_t *ei, int n, int64_t (*out)[3], uint8_t *eo, int k)
{
    int m = 0;
    for (int i = 0; i < n; i++) {
        const int64_t *a = in[i], *b = in[i + 1 < n ? i + 1 : 0];
        int64_t da = plane(k, a), db = plane(k, b);
        if (da >= 0) {
            if (m >= CLIP_MAX)
                return -1;
            out[m][0] = a[0];
            out[m][1] = a[1];
            out[m][2] = a[2];
            eo[m++] = ei[i];
        }
        if ((da >= 0) != (db >= 0)) {
            if (m >= CLIP_MAX)
                return -1;
            const int64_t *p = da >= 0 ? a : b, *q = da >= 0 ? b : a;
            int64_t dp = da >= 0 ? da : db, dq = da >= 0 ? db : da;      /* dp >= 0 > dq */
            for (int j = 0; j < 3; j++)
                out[m][j] = towards(p[j], q[j], dp, dp - dq);
            /* Al salir, lo que sigue va por el plano: no es un borde de la
             * cara (con líneas no se dibuja). Al entrar, sigue el lado. */
            eo[m++] = da >= 0 ? 0 : ei[i];
        }
    }
    return m;
}

/* Recorta un polígono de una cara (a: n puntos de la cámara, en un búfer de
 * CLIP_MAX; ea, sus bordes) y lo guarda proyectado, con lo demás de proto.
 * 1 si queda algo en la vista, 0 si no, -1 si no cabe en las tablas del
 * frame y -2 si al recortarlo pasaría de CLIP_MAX puntos (con una cara
 * convexa no pasa de n + 5; un triángulo, de 19). */
static int put(int64_t (*a)[3], uint8_t *ea, int n, const face_t *proto)
{
    int64_t b[CLIP_MAX][3];
    uint8_t eb[CLIP_MAX];
    int cnt = n;
    for (int pl = 0; pl < 5 && cnt >= 3; pl++) {     /* de a a b, de b a a...: el último, en b */
        cnt = pl & 1 ? clip(b, eb, cnt, a, ea, pl) : clip(a, ea, cnt, b, eb, pl);
        if (cnt < 0)
            return -2;
    }
    if (cnt < 3)
        return 0;
    if (nfaces >= ZXV_3D_MAX_FACES || npts + cnt > MAX_POINTS)
        return -1;
    face_t *fc = &faces[nfaces++];
    *fc = *proto;
    fc->at = (uint16_t)npts;
    fc->n = (uint8_t)cnt;
    for (int i = 0; i < cnt; i++) {
        zdiv_t z = zdiv_make((uint64_t)(b[i][2] > cam.near ? b[i][2] : cam.near));
        pts[2 * npts] = (int16_t)(cam.cx + zdiv(b[i][0] * cam.focal, z));
        pts[2 * npts + 1] = (int16_t)(cam.cy - zdiv(b[i][1] * cam.focal, z));
        if (eb[i])
            edges[npts >> 3] |= (uint8_t)(1u << (npts & 7));
        else
            edges[npts >> 3] &= (uint8_t)~(1u << (npts & 7));
        npts++;
    }
    return 1;
}

/* --- Caras no convexas --------------------------------------------------------------- */

/* Los vértices de una cara (respecto al primero, reducidos a 15 bits) vistos
 * en el plano en que más se ven: sin el eje de la componente más larga de
 * la normal. u y v son los otros dos en orden, así el producto vectorial en
 * 2D es esa componente; s, su signo (0 si la cara no tiene área). */
typedef struct {
    int32_t (*d)[3];
    int u, v, s;
} flat_t;

static int64_t cross2(const flat_t *f, int ia, int ib, int ic)
{
    const int32_t *a = f->d[ia], *b = f->d[ib], *c = f->d[ic];
    return (((int64_t)b[f->u] - a[f->u]) * ((int64_t)c[f->v] - a[f->v]) -
            ((int64_t)b[f->v] - a[f->v]) * ((int64_t)c[f->u] - a[f->u])) * f->s;
}

/* ¿Convexa? Todas las vueltas hacia el mismo lado y una sola vuelta entera:
 * la u va y vuelve una vez (una estrella de cinco puntas gira siempre hacia
 * el mismo lado, pero da dos vueltas). Sin área (s 0), como convexa: no se
 * ve, y si al recortarla saliera de más, se parte igual. */
static int is_convex(const flat_t *f, int n)
{
    int first = 0, last = 0, changes = 0;
    if (!f->s)
        return 1;
    for (int i = 0; i < n; i++) {
        int ia = i ? i - 1 : n - 1, ic = i + 1 < n ? i + 1 : 0;
        if (cross2(f, ia, i, ic) < 0)
            return 0;
        int64_t du = (int64_t)f->d[ic][f->u] - f->d[i][f->u];
        int sg = du > 0 ? 1 : du < 0 ? -1 : 0;
        if (sg) {
            if (!first)
                first = sg;
            else if (sg != last)
                changes++;
            last = sg;
        }
    }
    if (first && first != last)
        changes++;
    return changes <= 2;
}

/* ¿p dentro del triángulo abc o en su borde? (Un vértice repetido en el
 * mismo sitio que uno de los tres, no.) */
static int in_tri(const flat_t *f, int ip, int ia, int ib, int ic)
{
    const int32_t *p = f->d[ip];
    for (int k = 0; k < 3; k++) {
        const int32_t *q = f->d[k == 0 ? ia : k == 1 ? ib : ic];
        if (p[0] == q[0] && p[1] == q[1] && p[2] == q[2])
            return 0;
    }
    return cross2(f, ia, ib, ip) >= 0 && cross2(f, ib, ic, ip) >= 0 && cross2(f, ic, ia, ip) >= 0;
}

/* Parte en triángulos una cara de n vértices, cortando orejas (un vértice
 * convexo sin otro dentro de su triángulo). tri, los vértices de cada uno,
 * en el orden de la cara; te, si cada lado es un borde de la cara (y no una
 * diagonal). Devuelve cuántos. Con una cara que se cruza consigo misma,
 * cuando no hay oreja se corta por un vértice cualquiera: termina siempre. */
static int triangulate(const flat_t *f, int n, uint8_t (*tri)[3], uint8_t (*te)[3])
{
    uint8_t w[ZXV_3D_FACE_SIDES], e[ZXV_3D_FACE_SIDES];   /* los que quedan; e[i]: el lado de w[i] a w[i + 1] */
    int m = n, nt = 0;
    for (int i = 0; i < n; i++) {
        w[i] = (uint8_t)i;
        e[i] = 1;
    }
    while (m >= 3) {
        int pick = -1, any = -1;
        for (int i = 0; i < m && pick < 0; i++) {
            int ia = w[i ? i - 1 : m - 1], ib = w[i], ic = w[i + 1 < m ? i + 1 : 0];
            int64_t cr = cross2(f, ia, ib, ic);
            if (cr < 0)
                continue;
            any = any < 0 ? i : any;
            if (cr == 0 || m == 3) {                    /* en línea: se quita sin triángulo */
                pick = i;
                break;
            }
            int ok = 1;
            for (int k = 0; k < m && ok; k++)
                if (w[k] != ia && w[k] != ib && w[k] != ic)
                    ok = !in_tri(f, w[k], ia, ib, ic);
            if (ok)
                pick = i;
        }
        if (pick < 0)
            pick = any >= 0 ? any : 0;
        int pi = pick ? pick - 1 : m - 1, ni = pick + 1 < m ? pick + 1 : 0;
        int64_t cr = cross2(f, w[pi], w[pick], w[ni]);
        if (cr) {
            tri[nt][0] = w[pi];
            tri[nt][1] = w[pick];
            tri[nt][2] = w[ni];
            te[nt][0] = e[pi];
            te[nt][1] = e[pick];
            te[nt][2] = m == 3 ? e[ni] : 0;
            nt++;
        }
        if (m == 3)
            break;
        /* El lado nuevo, de w[pi] a w[ni]: una diagonal, o el mismo borde si
         * el vértice estaba en línea. */
        e[pi] = cr ? 0 : (uint8_t)(e[pi] & e[pick]);
        for (int k = pick; k + 1 < m; k++) {
            w[k] = w[k + 1];
            e[k] = e[k + 1];
        }
        m--;
    }
    return nt;
}

/* La cámara, delante del plano de la cara (sus vértices idx, en cv): con
 * la normal de sus tres primeros puntos (obj2c.py pone primero una
 * esquina que la da bien), reducida a 15 bits para no desbordarse. */
static int camera_in_front64(const uint8_t *idx)
{
    const int32_t *p0 = cv[idx[0]], *p1 = cv[idx[1]], *p2 = cv[idx[2]];
    int64_t a[3], b[3], big = 0;
    for (int j = 0; j < 3; j++) {
        a[j] = (int64_t)p1[j] - p0[j];
        b[j] = (int64_t)p2[j] - p0[j];
        int64_t x = a[j] < 0 ? -a[j] : a[j], y = b[j] < 0 ? -b[j] : b[j];
        big = x > big ? x : big;
        big = y > big ? y : big;
    }
    int sh = shift15(big);
    int32_t u[3], v[3], q[3];                   /* en 15 bits: los productos, de 32 por 32 (D159) */
    for (int j = 0; j < 3; j++) {
        u[j] = (int32_t)(a[j] >> sh);
        v[j] = (int32_t)(b[j] >> sh);
    }
    int64_t n[3] = { (int64_t)u[1] * v[2] - (int64_t)u[2] * v[1], (int64_t)u[2] * v[0] - (int64_t)u[0] * v[2],
                     (int64_t)u[0] * v[1] - (int64_t)u[1] * v[0] };
    int64_t big0 = 0;
    for (int j = 0; j < 3; j++) {
        int64_t x = p0[j] < 0 ? -(int64_t)p0[j] : p0[j];
        big0 = x > big0 ? x : big0;
    }
    int sh0 = shift15(big0);
    for (int j = 0; j < 3; j++)
        q[j] = (int32_t)(p0[j] >> sh0);
    /* Por delante si la normal mira a la cámara: n · p0 < 0 (como abajo). */
    return n[0] * q[0] + n[1] * q[1] + n[2] * q[2] < 0;
}

/* Lo mismo con cuentas de 32 bits, que es lo normal (D182: se hace con
 * todas las caras de los modelos con árbol en cada frame): las diferencias
 * caben en 32 bits; el mayor de los valores tiene los mismos bits que el o
 * de todos; reducidos a 15 bits, los productos de la normal caben en 32; y
 * solo el último producto, el de la normal por p0, va en 64. Los mismos
 * números, el mismo resultado. Si alguna diferencia no cabe, la de 64. */
static int bits32(uint32_t v)
{
    return v ? 32 - __builtin_clz(v) : 0;
}

static uint32_t abs32(int32_t v)
{
    return v < 0 ? 0u - (uint32_t)v : (uint32_t)v;
}

static int camera_in_front(const uint8_t *idx)
{
    const int32_t *p0 = cv[idx[0]], *p1 = cv[idx[1]], *p2 = cv[idx[2]];
    int32_t a[3], b[3];
    uint32_t big = 0, big0 = 0;
    for (int j = 0; j < 3; j++) {
        if (__builtin_sub_overflow(p1[j], p0[j], &a[j]) || __builtin_sub_overflow(p2[j], p0[j], &b[j]))
            return camera_in_front64(idx);
        big |= abs32(a[j]) | abs32(b[j]);
        big0 |= abs32(p0[j]);
    }
    int sh = bits32(big) - 15, sh0 = bits32(big0) - 15;
    sh = sh > 0 ? sh : 0;
    sh0 = sh0 > 0 ? sh0 : 0;
    int32_t u[3], v[3];
    for (int j = 0; j < 3; j++) {
        u[j] = a[j] >> sh;
        v[j] = b[j] >> sh;
    }
    int32_t n0 = u[1] * v[2] - u[2] * v[1], n1 = u[2] * v[0] - u[0] * v[2], n2 = u[0] * v[1] - u[1] * v[0];
    return (int64_t)n0 * (p0[0] >> sh0) + (int64_t)n1 * (p0[1] >> sh0) + (int64_t)n2 * (p0[2] >> sh0) < 0;
}

/* El orden del árbol: de lejos a cerca, el puesto de cada cara en rank[].
 * En cada nodo, primero el lado del plano en el que no está la cámara,
 * luego la cara y luego el otro lado. 0 si el árbol no vale. */
static int bsp_order(const i16_t (*bsp)[2], int nf)
{
    static int16_t stack[ZXV_3D_MAX_FACES];
    static uint8_t state[ZXV_3D_MAX_FACES];     /* 0: por bajar el primer lado; 1: la cara y el segundo */
    int sp = 0, next = 0;
    for (int k = 0; k < nf; k++)
        rank[k] = 0xFFFF;
    stack[sp] = 0;
    state[sp++] = 0;
    while (sp) {
        int k = stack[sp - 1];
        int front = front_side[k >> 3] >> (k & 7) & 1;
        int16_t first = bsp[k][front ? 1 : 0], second = bsp[k][front ? 0 : 1];
        if (state[sp - 1] == 0) {
            state[sp - 1] = 1;
            if (first >= 0) {
                if (first >= nf || sp >= ZXV_3D_MAX_FACES)
                    return 0;
                stack[sp] = first;
                state[sp++] = 0;
            }
            continue;
        }
        sp--;
        if (rank[k] != 0xFFFF)
            return 0;                           /* una cara dos veces: el árbol tiene un ciclo */
        rank[k] = (uint16_t)next++;
        if (second >= 0) {
            if (second >= nf || sp >= ZXV_3D_MAX_FACES)
                return 0;
            stack[sp] = second;
            state[sp++] = 0;
        }
    }
    return next == nf;
}

/* Los bits del material que hay (los demás, de una versión de después: el
 * modelo no vale). */
#define MAT_KNOWN   (0xFFu | ZXV_3D_TWO_SIDED | ZXV_3D_FLAT | ZXV_3D_DECAL)

/* Un trozo del modelo (zxv_3d.h). */
typedef struct {
    u16_t vstart, vcount, fcount, zero;
    u32_t fstart;
} chunk_t;

int zxv_3d_add(const zxv_3d_model *m, const zxv_3d_xform *pos)
{
    /* La cabecera: lo justo para no salirse del bloque (D220: un modelo que
     * no se ve no se mira más; las caras, al hacerlas). */
    if (!m || ((uintptr_t)m & 3) || m->magic != ZXV_3D_MAGIC || m->version != ZXV_3D_VERSION || m->reserved ||
        (m->flags & ~ZXV_3D_HAS_BSP) || m->max_chunk > ZXV_3D_CHUNK || !m->nchunks || m->faces_at > m->size ||
        ((m->flags & ZXV_3D_HAS_BSP) && (m->bsp_at > m->size || (m->bsp_at & 1))))
        return -1;                              /* desalineado, la CPU no lo lee: ni el bloque ni el árbol */
    zxv_3d_xform id;
    if (!pos) {
        zxv_3d_xform_set(&id, 0, 0, 0, 0, 0, 0);
        pos = &id;
    }
    /* El modelo entero frente a la vista, por la esfera que lo envuelve: si
     * está fuera de un plano no se mira nada más; si está dentro de los
     * cinco, sus caras no hay que recortarlas y cada vértice se proyecta una
     * sola vez. La esfera: el radio del modelo (su vértice más lejano del
     * origen, de obj2c.py), con su escala y la de la matriz (su columna más
     * larga). */
    int64_t colmax = 0;
    for (int c = 0; c < 3; c++) {
        int64_t l = (int64_t)zxv_isqrt64((uint64_t)((int64_t)pos->m[0][c] * pos->m[0][c]) +
                                         (uint64_t)((int64_t)pos->m[1][c] * pos->m[1][c]) +
                                         (uint64_t)((int64_t)pos->m[2][c] * pos->m[2][c]));
        colmax = l > colmax ? l : colmax;
    }
    int64_t radius = ((int64_t)m->radius + 1) * (m->scale < 0 ? -(int64_t)m->scale : m->scale);  /* 16.16 */
    radius = radius * colmax / 65536 + 2;
    int64_t centre[3];
    to_cam(pos->t.x, pos->t.y, pos->t.z, centre);
    int inside = 1;
    for (int k = 0; k < 5; k++) {
        int64_t d = plane(k, centre), r = radius * pnorm[k];
        if (d < -r)                                     /* fuera: nada que dibujar */
            return 0;
        if (d < r)
            inside = 0;
    }
    /* Los vértices, a la cámara: las cuentas en 64 bits, como
     * zxv_3d_project (el mundo mide ±32768 unidades, y de un extremo a otro
     * hay más); el resultado, en 32 (cv), bajado lo justo para que quepa:
     * ningún vértice está más lejos que el centro más el radio. La matriz del
     * objeto y la de la cámara (traspuesta), juntas una vez por objeto: así
     * cada vértice se gira una sola vez. */
    int64_t reach = 0;
    for (int k = 0; k < 3; k++) {
        int64_t c = centre[k] < 0 ? -centre[k] : centre[k];
        reach = c > reach ? c : reach;
    }
    reach += radius;
    int rbits = 64 - __builtin_clzll((uint64_t)reach | 1);
    cv_shift = rbits > 31 ? rbits - 31 : 0;
    int64_t near = cam.near >> cv_shift;
    near = near > 0 ? near : 1;
    /* Proyectar con zdiv_make32 y zdiv46: z en 32 bits y x · focal en 46. */
    int proj32 = near <= INT32_MAX && cam.focal >= 0 && cam.focal <= 32767;
    int64_t mc[3][3];
    for (int i = 0; i < 3; i++)
        for (int j = 0; j < 3; j++)
            mc[i][j] = ((int64_t)view.m[0][i] * pos->m[0][j] + (int64_t)view.m[1][i] * pos->m[1][j] +
                        (int64_t)view.m[2][i] * pos->m[2][j]) / 65536;
    /* mc cabe en 32 bits (lo de dos matrices de giro, con la escala de la
     * del objeto): cada vértice, con productos de 32 por 32 y la escala del
     * modelo por fuera de la suma (el mismo número que mc · v · escala). */
    int32_t mc32[3][3];
    int small = 1;
    for (int i = 0; i < 3; i++)
        for (int j = 0; j < 3; j++) {
            small &= mc[i][j] >= INT32_MIN && mc[i][j] <= INT32_MAX;
            mc32[i][j] = (int32_t)mc[i][j];
        }
    /* Y si mc · escala también cabe en 32 bits (lo normal), la escala va ya
     * dentro: (mc · v) · escala = (mc · escala) · v, el mismo número entero,
     * con tres productos de 32 por 32 por eje en vez de uno más de 64 por 32. */
    int32_t ms[3][3];
    int scaled = small;
    for (int i = 0; i < 3 && scaled; i++)
        for (int j = 0; j < 3; j++) {
            int64_t p = (int64_t)mc32[i][j] * m->scale;
            scaled &= p >= INT32_MIN && p <= INT32_MAX;
            ms[i][j] = (int32_t)p;
        }
    /* Con el árbol: de qué lado de cada plano está la cámara (de todas las
     * caras, también de las que no se ven), al hacer cada trozo; el orden de
     * dibujo, al final. Las caras guardadas llevan mientras tanto su número
     * como distancia. */
    int use_bsp = (m->flags & ZXV_3D_HAS_BSP) && m->nfaces <= ZXV_3D_MAX_FACES;
    const chunk_t *ch = (const chunk_t *)(const void *)m->data;
    const i16_t (*vv)[3] = (const i16_t (*)[3])(const void *)(m->data + 12u * m->nchunks);
    const uint8_t *fdata = m->data + m->faces_at;
    int first_face = nfaces, seen = 0, k = 0;
    int64_t prev_depth = INT64_MIN;                     /* la de la cara anterior, para las calcas */
    for (int c = 0; c < m->nchunks; c++) {
        int nv = ch[c].vcount;
        if (nv > m->max_chunk || ch[c].vstart + nv > m->nverts || m->faces_at + ch[c].fstart > m->size)
            return -1;
        const i16_t (*v)[3] = vv + ch[c].vstart;
        for (int i = 0; i < nv; i++) {
            int32_t x = v[i][0], y = v[i][1], z = v[i][2];
            for (int j = 0; j < 3; j++) {
                int64_t r;
                if (scaled)
                    r = (int64_t)ms[j][0] * x + (int64_t)ms[j][1] * y + (int64_t)ms[j][2] * z;
                else if (small)
                    r = ((int64_t)mc32[j][0] * x + (int64_t)mc32[j][1] * y + (int64_t)mc32[j][2] * z) * m->scale;
                else
                    r = mc[j][0] * ((int64_t)x * m->scale) + mc[j][1] * ((int64_t)y * m->scale) +
                        mc[j][2] * ((int64_t)z * m->scale);
                int64_t w = centre[j] + r / 65536;
                cv[i][j] = (int32_t)(cv_shift ? w >> cv_shift : w);    /* lo normal, sin bajar nada */
            }
            if (inside) {                               /* x / z no cambia con cv_shift */
                if (proj32) {
                    zdiv_t zd = zdiv_make32((uint32_t)(cv[i][2] > near ? cv[i][2] : near));
                    sv[i][0] = (int16_t)(cam.cx + zdiv46((int64_t)cv[i][0] * cam.focal, zd));
                    sv[i][1] = (int16_t)(cam.cy - zdiv46((int64_t)cv[i][1] * cam.focal, zd));
                } else {
                    zdiv_t zd = zdiv_make((uint64_t)(cv[i][2] > near ? cv[i][2] : near));
                    sv[i][0] = (int16_t)(cam.cx + zdiv((int64_t)cv[i][0] * cam.focal, zd));
                    sv[i][1] = (int16_t)(cam.cy - zdiv((int64_t)cv[i][1] * cam.focal, zd));
                }
            }
        }
        const uint8_t *f = fdata + ch[c].fstart;
        for (int q = 0; q < ch[c].fcount; q++, k++) {
            int n = f[0];
            uint16_t mat = (uint16_t)(f[1] | f[2] << 8);
            const uint8_t *idx = f + 3;
            f += 3 + n;
            if (n < 3 || n > ZXV_3D_FACE_SIDES || k >= m->nfaces || f > (const uint8_t *)m + m->size ||
                (mat & ~MAT_KNOWN))
                return -1;
            int bad = 0;
            for (int i = 0; i < n; i++)
                bad |= idx[i] >= nv;
            if (bad)
                return -1;
            if (use_bsp) {
                if (camera_in_front(idx))
                    front_side[k >> 3] |= (uint8_t)(1u << (k & 7));
                else
                    front_side[k >> 3] &= (uint8_t)~(1u << (k & 7));
            }
            /* Con el modelo entero en la vista, si la cara da la espalda se ve
             * ya en la pantalla (el área con signo de sus puntos proyectados),
             * sin calcular su normal: la mitad de las caras se va aquí. */
            if (inside && !(mat & ZXV_3D_TWO_SIDED)) {
                int32_t area = 0;
                for (int i = 0; i < n; i++) {
                    const int16_t *a = sv[idx[i]], *b = sv[idx[i + 1 < n ? i + 1 : 0]];
                    area += (int32_t)a[0] * b[1] - (int32_t)b[0] * a[1];
                }
                if (area <= 0)
                    continue;
            }
            /* Los vértices respecto al primero, reducidos a 15 bits (así no se
             * desborda nada): para la normal y para ver si es convexa. */
            const int32_t *p0 = cv[idx[0]];
            int32_t d[ZXV_3D_FACE_SIDES][3];
            /* Lo normal: las restas caben en 32 bits, y el desplazamiento solo
             * depende del bit más alto de la mayor (el de todas juntas con o).
             * Si alguna no cabe, en 64 bits. Los mismos números. */
            int wide = 0;
            uint32_t big32 = 0;
            for (int i = 0; i < n && !wide; i++)
                for (int j = 0; j < 3; j++) {
                    int32_t a;
                    if (__builtin_sub_overflow(cv[idx[i]][j], p0[j], &a)) {
                        wide = 1;
                        break;
                    }
                    d[i][j] = a;
                    big32 |= abs32(a);
                }
            if (!wide) {
                int sh = shift15(big32);
                if (sh)
                    for (int i = 0; i < n; i++)
                        for (int j = 0; j < 3; j++)
                            d[i][j] >>= sh;
            } else {
                int64_t big = 0;
                for (int i = 0; i < n; i++)
                    for (int j = 0; j < 3; j++) {
                        int64_t a = (int64_t)cv[idx[i]][j] - p0[j];
                        a = a < 0 ? -a : a;
                        big = a > big ? a : big;
                    }
                int sh = shift15(big);
                for (int i = 0; i < n; i++)
                    for (int j = 0; j < 3; j++)
                        d[i][j] = (int32_t)(((int64_t)cv[idx[i]][j] - p0[j]) >> sh);
            }
            /* La normal de toda la cara (Newell: la suma de d[i] × d[i + 1]):
             * vale con vértices en línea y con caras no convexas, en las que los
             * tres primeros pueden dar la vuelta. d está en 15 bits (de
             * -32768 a 32767): cada producto cabe en 32 bits (hasta 2^30); la
             * resta de dos, no siempre, así que va en 64. */
            int64_t nv[3] = { 0, 0, 0 };
            for (int i = 0; i < n; i++) {
                const int32_t *a = d[i], *b = d[i + 1 < n ? i + 1 : 0];
                nv[0] += (int64_t)(a[1] * b[2]) - a[2] * b[1];
                nv[1] += (int64_t)(a[2] * b[0]) - a[0] * b[2];
                nv[2] += (int64_t)(a[0] * b[1]) - a[1] * b[0];
            }
            /* Por delante si la normal mira a la cámara: n · p0 < 0. */
            int64_t big0 = 0;
            int32_t q[3];                                   /* en 15 bits */
            for (int j = 0; j < 3; j++) {
                int64_t a = p0[j] < 0 ? -(int64_t)p0[j] : p0[j];
                big0 = a > big0 ? a : big0;
            }
            int sh0 = shift15(big0);
            for (int j = 0; j < 3; j++)
                q[j] = (int32_t)(p0[j] >> sh0);
            int64_t facing = nv[0] * q[0] + nv[1] * q[1] + nv[2] * q[2];
            if (facing >= 0 && !(mat & ZXV_3D_TWO_SIDED))
                continue;
            /* La cara en el plano en que más se ve: para ver si es convexa y
             * partirla. */
            int64_t ax = nv[0] < 0 ? -nv[0] : nv[0], ay = nv[1] < 0 ? -nv[1] : nv[1], az = nv[2] < 0 ? -nv[2] : nv[2];
            int drop = ax >= ay && ax >= az ? 0 : ay >= az ? 1 : 2;
            flat_t fl = { d, (drop + 1) % 3, (drop + 2) % 3, nv[drop] > 0 ? 1 : nv[drop] < 0 ? -1 : 0 };
            if (facing >= 0) {                              /* se ve por detrás: la luz, por ese lado */
                nv[0] = -nv[0];
                nv[1] = -nv[1];
                nv[2] = -nv[2];
            }
            /* El tono: el ambiente si no le da la luz, y hasta el claro de cara a ella. */
            int level = 0;
            if (!(mat & ZXV_3D_FLAT)) {
                /* La normal · la luz, entre lo que mide la normal: una sola
                 * división (unit() haría tres). */
                int64_t ux = nv[0], uy = nv[1], uz = nv[2];
                while (ux > 0x3FFFFFFF || ux < -0x3FFFFFFF || uy > 0x3FFFFFFF || uy < -0x3FFFFFFF || uz > 0x3FFFFFFF ||
                       uz < -0x3FFFFFFF) {
                    ux /= 2;
                    uy /= 2;
                    uz /= 2;
                }
                int64_t len = (int64_t)zxv_isqrt64((uint64_t)(ux * ux) + (uint64_t)(uy * uy) + (uint64_t)(uz * uz));
                int64_t dl = len ? zdiv(ux * light_cam.x + uy * light_cam.y + uz * light_cam.z, zdiv_make((uint64_t)len)) : 0;
                level = ambient;
                if (dl > 0)
                    level = ambient + (int)((dl * (4 - ambient) + 0x8000) >> 16);
                level = level > 4 ? 4 : level;
            }
            int64_t zsum = 0, zmin = INT64_MAX;
            for (int i = 0; i < n; i++) {                   /* en su valor de verdad: para ordenar con otros */
                int64_t z = (int64_t)cv[idx[i]][2] << cv_shift;
                zsum += z;
                zmin = z < zmin ? z : zmin;
            }
            int64_t depth = zsum * (65536 / n) / 65536;    /* la media, sin dividir en 64 bits */
            /* Una calca, justo después de la cara anterior del modelo (la suya,
             * u otra calca sobre ella): por su propia distancia, la de la mitad
             * lejana de una cara inclinada saldría antes que su cara, tapada. */
            if (mat & ZXV_3D_DECAL)
                depth = prev_depth != INT64_MIN ? prev_depth - 1 : zmin - 1;
            /* Con el árbol, el modelo entero a la distancia de su centro, y cada
             * cara por su puesto (las primeras, las más lejanas): ni se mezcla
             * con otros modelos ni se equivoca dentro. */
            if (use_bsp)
                depth = k;                                  /* su puesto, al final */
            prev_depth = depth;
            face_t proto = { depth, 0, 0, (uint8_t)(mat & 15),
                             (uint8_t)((mat >> 4) & 15), (uint8_t)level };
            if (inside) {                                   /* entera en la vista: sin recortar ni partir
                                                             * (zxv_gfx_poly rellena también las no convexas) */
                if (nfaces >= ZXV_3D_MAX_FACES || npts + n > MAX_POINTS)
                    return -1;
                face_t *fc = &faces[nfaces++];
                *fc = proto;
                fc->at = (uint16_t)npts;
                fc->n = (uint8_t)n;
                for (int i = 0; i < n; i++) {
                    pts[2 * npts] = sv[idx[i]][0];
                    pts[2 * npts + 1] = sv[idx[i]][1];
                    edges[npts >> 3] |= (uint8_t)(1u << (npts & 7));
                    npts++;
                }
                seen++;
                continue;
            }
            /* Recorte contra la vista: entera si es convexa; si no (o si por el
             * redondeo saliera de más), en triángulos, con el tono y la
             * distancia de la cara, y que con líneas solo dibujan sus bordes. */
            int64_t a[CLIP_MAX][3];
            uint8_t ea[CLIP_MAX];
            int r = -2;
            if (is_convex(&fl, n)) {
                for (int i = 0; i < n; i++) {
                    for (int j = 0; j < 3; j++)
                        a[i][j] = (int64_t)cv[idx[i]][j] << cv_shift;
                    ea[i] = 1;
                }
                r = put(a, ea, n, &proto);
            }
            if (r == -2) {
                uint8_t tri[ZXV_3D_FACE_SIDES - 2][3], te[ZXV_3D_FACE_SIDES - 2][3];
                int nt = triangulate(&fl, n, tri, te);
                r = 0;
                for (int t = 0; t < nt; t++) {
                    for (int c = 0; c < 3; c++) {
                        for (int j = 0; j < 3; j++)
                            a[c][j] = (int64_t)cv[idx[tri[t][c]]][j] << cv_shift;
                        ea[c] = te[t][c];
                    }
                    int s = put(a, ea, 3, &proto);
                    if (s == -1)
                        return -1;
                    r |= s > 0;
                }
            }
            if (r < 0)
                return -1;
            seen += r;
        }
    }
    /* El orden del árbol, y con él la distancia de las caras guardadas: el
     * modelo entero a la distancia de su centro, y cada cara por su puesto
     * (las primeras, las más lejanas): ni se mezcla con otros modelos ni se
     * equivoca dentro. */
    if (use_bsp) {
        if (k != m->nfaces || !bsp_order((const i16_t (*)[2])(const void *)(m->data + m->bsp_at), m->nfaces))
            return -1;
        for (int i = first_face; i < nfaces; i++)
            faces[i].depth = centre[2] + (m->nfaces - rank[faces[i].depth]);
    }
    return seen;
}

/* Las tramas de los tonos 1, 2 y 3: un cuarto, la mitad y tres cuartos del claro. */
static const uint8_t tone[3][8] = {
    { 0x88, 0x22, 0x88, 0x22, 0x88, 0x22, 0x88, 0x22 },
    { 0xAA, 0x55, 0xAA, 0x55, 0xAA, 0x55, 0xAA, 0x55 },
    { 0x77, 0xDD, 0x77, 0xDD, 0x77, 0xDD, 0x77, 0xDD },
};

void zxv_3d_draw(void)
{
    /* De lejos a cerca: Shell sort por la distancia, de mayor a menor. */
    for (int i = 0; i < nfaces; i++)
        order[i] = (uint16_t)i;
    for (int gap = nfaces / 2; gap > 0; gap /= 2)
        for (int i = gap; i < nfaces; i++) {
            uint16_t t = order[i];
            int j = i;
            for (; j >= gap && faces[order[j - gap]].depth < faces[t].depth; j -= gap)
                order[j] = order[j - gap];
            order[j] = t;
        }
    int cur_tone = 0, cur_paper = -1;                   /* la trama puesta en el motor (0: liso) */
    for (int i = 0; i < nfaces; i++) {
        const face_t *f = &faces[order[i]];
        const int16_t *p = &pts[2 * f->at];
        if (wire >= 0) {
            for (int k = 0; k < f->n; k++) {
                int k2 = (k + 1) % f->n, at = f->at + k;
                if (edges[at >> 3] >> (at & 7) & 1)     /* no las diagonales de las caras partidas */
                    zxv_gfx_line(p[2 * k], p[2 * k + 1], p[2 * k2], p[2 * k2 + 1], wire);
            }
            continue;
        }
        int lv = f->dark == f->light ? 0 : f->level;
        if (lv == 0 || lv == 4) {
            if (cur_tone) {                             /* cambiar la trama cuesta: solo si hace falta */
                zxv_gfx_pattern(0, 0);
                cur_tone = 0;
            }
            zxv_gfx_poly(p, f->n, lv == 4 ? f->light : f->dark);
        } else {
            if (cur_tone != lv || cur_paper != f->dark) {
                zxv_gfx_pattern(tone[lv - 1], f->dark);
                cur_tone = lv;
                cur_paper = f->dark;
            }
            zxv_gfx_poly(p, f->n, f->light);
        }
    }
    if (cur_tone)
        zxv_gfx_pattern(0, 0);
}

/* Dónde se ve p con la cámara de cam y view (las del frame, o las de
 * zxv_3d_project un momento). */
static int project(zxv_3d_vec p, int *sx, int *sy, zxv_fix *scale)
{
    int64_t q[3];
    to_cam(p.x, p.y, p.z, q);
    int ok = q[2] >= cam.near;
    if (ok) {
        int64_t x = cam.cx + (q[0] * cam.focal) / q[2], y = cam.cy - (q[1] * cam.focal) / q[2];
        ok = x > -0x40000000 && x < 0x40000000 && y > -0x40000000 && y < 0x40000000;
        if (ok) {
            if (sx)
                *sx = (int)x;
            if (sy)
                *sy = (int)y;
            if (scale)
                *scale = (zxv_fix)((((int64_t)cam.focal << 32) / q[2]) > 0x7FFFFFFF ? 0x7FFFFFFF
                                                                                   : (((int64_t)cam.focal << 32) / q[2]));
        }
    }
    return ok;
}

int zxv_3d_project(const zxv_3d_camera *c, zxv_3d_vec p, int *sx, int *sy, zxv_fix *scale)
{
    zxv_3d_camera save = cam;
    zxv_3d_xform vs = view;
    cam = *c;
    if (cam.near <= 0)
        cam.near = 0x4000;
    if (cam.focal <= 0)
        cam.focal = 128;
    if (cam.focal > FOCAL_MAX)
        cam.focal = FOCAL_MAX;
    zxv_3d_xform_set(&view, cam.yaw, cam.pitch, cam.roll, cam.pos.x, cam.pos.y, cam.pos.z);
    int ok = project(p, sx, sy, scale);
    cam = save;
    view = vs;
    return ok;
}

int zxv_3d_point(zxv_3d_vec p, int *sx, int *sy, zxv_fix *scale)
{
    return project(p, sx, sy, scale);
}
