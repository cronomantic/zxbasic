/*
 * zxv_3d.h - 3D sencillo: modelos de caras planas con sombreado por tramas
 * (sdk/lib/3d.c, con sdk/lib/math.c).
 *
 * Un modelo son vértices (enteros de 16 bits) y caras de hasta 32 lados, cada
 * una con dos colores: con la luz, la cara se ve del oscuro, del claro o de
 * una mezcla con las tramas de zxv_gfx_pattern (cinco tonos), como en los
 * juegos 3D de los 8 bits. sdk/tools/obj2c.py convierte modelos .obj (los
 * de Blender y casi todos los programas) en C: un modelo es un solo bloque
 * de datos (zxv_3d_model, abajo), que también se puede cargar tal cual de un
 * fichero o de un banco.
 *
 * Coordenadas: x a la derecha, y hacia arriba, z hacia delante (adonde mira
 * la cámara sin girar), en coma fija 16.16 (zxv_math.h). Ángulos de 0x10000
 * por vuelta: yaw gira a la derecha, pitch mira hacia arriba, roll inclina
 * hacia la derecha. Una cara se ve por delante si sus vértices van en el
 * sentido del reloj mirándola desde fuera.
 *
 * Cada frame:
 *
 *   zxv_3d_begin(&cam);
 *   zxv_3d_add(&ship_model, &ship_pos);          // cada objeto en su sitio
 *   zxv_3d_add(&rock_model, &rock_pos);
 *   zxv_3d_draw();                               // de atrás adelante
 *
 * Las caras se ordenan de atrás adelante por su distancia (el algoritmo del
 * pintor): va bien con objetos sencillos; dos caras que se cruzan pueden
 * salir mal, como en los juegos de entonces.
 */
#ifndef ZXV_3D_H
#define ZXV_3D_H

#include <stdint.h>

#include "zxv_math.h"

/* Lo que cabe en un frame (cambia con -D al compilar lib/3d.c): con estos,
 * unos 23 KB de memoria; cada vértice de ZXV_3D_CHUNK, 16 bytes. */
#ifndef ZXV_3D_MAX_FACES
#define ZXV_3D_MAX_FACES    400         /* caras que se ven, entre todos los objetos */
#endif
#ifndef ZXV_3D_CHUNK
#define ZXV_3D_CHUNK        256         /* vértices de un trozo de modelo (de 32 a 256): los de
                                         * obj2c.py --chunk no pueden ser más (D220) */
#endif
#define ZXV_3D_FACE_SIDES   32          /* lados de una cara, como mucho: convexa y recortada contra
                                         * los 5 planos de la vista no pasa de 37 (zxv_gfx_poly dibuja
                                         * 64); una no convexa se parte en triángulos */

typedef struct {
    zxv_fix x, y, z;
} zxv_3d_vec;

/* Una posición: rotación (3 × 3, 16.16) y traslación. */
typedef struct {
    zxv_fix m[3][3];
    zxv_3d_vec t;
} zxv_3d_xform;

/* El material de una cara: los colores y lo que hace. */
#define ZXV_3D_MAT(dark, light, flags) ((uint16_t)((dark) | (light) << 4 | (flags)))
#define ZXV_3D_TWO_SIDED    0x0100u     /* se ve por los dos lados */
#define ZXV_3D_FLAT         0x0200u     /* sin luz: siempre del color oscuro */
#define ZXV_3D_DECAL        0x0400u     /* pegada encima de otra (una puerta en una pared): va
                                         * justo después de la cara anterior del modelo, así que
                                         * ponla detrás de su cara (obj2c.py ya lo hace) */

/* Un modelo (D220, D221): un solo bloque, la cabecera (32 bytes, con su
 * firma y su versión) y detrás los datos, todo en little-endian. Lo hace
 * obj2c.py; el formato, por si se generan a mano:
 *
 *   data: los trozos (12 bytes cada uno), los vértices (x, y, z en int16 de
 *   cada trozo, uno detrás de otro), las caras (en faces_at) y el árbol (en
 *   bsp_at).
 *   Un trozo: el primero de sus vértices y cuántos son (u16 y u16, hasta
 *   ZXV_3D_CHUNK), cuántas caras (u16), 0 (u16) y dónde empiezan (u32,
 *   desde faces_at). Cada vértice que usan sus caras está en el trozo: los
 *   de las costuras entre trozos, repetidos.
 *   Una cara: el número de lados (u8, 3 a 32), el material (u16,
 *   ZXV_3D_MAT) y los vértices (u8 cada uno, dentro de su trozo). Plana y
 *   sin cruzarse consigo misma; puede no ser convexa (una L, una sierra): se
 *   parte en triángulos al dibujarla (obj2c.py ya las da partidas).
 *   El árbol (con ZXV_3D_HAS_BSP; obj2c.py --bsp): por cada cara, contando
 *   las de todos los trozos en orden, la de delante de su plano y la de
 *   detrás (int16; -1, ninguna); la raíz es la cara 0. Con él, las caras del
 *   modelo se dibujan en el orden correcto desde cualquier lado (aunque sean
 *   grandes o el modelo no sea convexo) y el modelo, entero, sin mezclarse
 *   con los demás; sin él, cada cara por su distancia media, mezclada con
 *   las de todos. Las caras, convexas y sin cruzarse con el plano de otra
 *   (obj2c.py --bsp ya las parte), y el giro de la posición, sin deformar
 *   (puede tener escala, igual en los tres ejes).
 *
 * El bloque, alineado a 4 bytes. */
#define ZXV_3D_MAGIC        0x4433585Au /* "ZX3D" en la memoria: la firma del bloque (D221) */
#define ZXV_3D_VERSION      1u          /* la versión del formato */
#define ZXV_3D_HAS_BSP      0x01u       /* zxv_3d_model.flags: lleva el árbol de las caras */

typedef struct {
    uint32_t magic;                     /* ZXV_3D_MAGIC */
    uint32_t size;                      /* todo el bloque, en bytes */
    zxv_fix scale;                      /* lo que mide una unidad del modelo */
    uint16_t nverts, nfaces;            /* en todos los trozos (los vértices, con los repetidos) */
    uint16_t radius;                    /* el vértice más lejano del origen, en unidades: la parte
                                         * entera de la raíz, de todos los vértices (zxv_3d_add le
                                         * suma 1, como antes de D220) */
    uint16_t max_chunk;                 /* los vértices del trozo mayor: no más que ZXV_3D_CHUNK */
    uint8_t nchunks, flags;             /* flags: ZXV_3D_HAS_BSP */
    uint8_t version, reserved;          /* ZXV_3D_VERSION, 0 */
    uint32_t faces_at, bsp_at;          /* dónde empiezan las caras y el árbol, desde data */
    uint8_t data[];
} zxv_3d_model;

typedef struct {
    zxv_3d_vec pos;
    int32_t yaw, pitch, roll;
    int32_t focal;                      /* distancia focal en píxeles (enteros, hasta 32767): con
                                         * 128 y una vista de 256, unos 90° de lado a lado */
    int16_t cx, cy;                     /* el centro de la vista en la pantalla */
    int16_t w, h;                       /* lo que mide la vista (para recortar) */
    zxv_fix near;                       /* más cerca no se dibuja (por defecto, 0.25) */
} zxv_3d_camera;

/* Rotación de los ángulos (primero roll, luego pitch, luego yaw) y la
 * posición (x, y, z). */
void zxv_3d_xform_set(zxv_3d_xform *x, int32_t yaw, int32_t pitch, int32_t roll, zxv_fix px, zxv_fix py, zxv_fix pz);
/* El punto p en el mundo (con la escala que se le dé). */
zxv_3d_vec zxv_3d_xform_apply(const zxv_3d_xform *x, zxv_3d_vec p);
/* a · b: primero b y luego a (un brazo sobre un cuerpo: cuerpo · brazo). */
void zxv_3d_xform_mul(zxv_3d_xform *out, const zxv_3d_xform *a, const zxv_3d_xform *b);

/* La luz: de dónde viene (un vector hacia ella, de cualquier largo) y el
 * tono de las caras que no la reciben, de 0 (el oscuro) a 4 (el claro). Por
 * defecto, de arriba, delante y a la izquierda, con tono 1. */
void zxv_3d_light(zxv_fix x, zxv_fix y, zxv_fix z, int ambient);

/* Líneas en vez de caras: el color de las aristas (-1, caras otra vez). */
void zxv_3d_wireframe(int color);

/* Empieza un frame con la cámara. */
void zxv_3d_begin(const zxv_3d_camera *cam);
/* Lo mismo, pero el giro y el sitio de la cámara los da eye (su matriz: las
 * columnas son la derecha, el arriba y el delante de la cámara en el mundo),
 * no los ángulos ni pos de cam, que no se miran. Para lo que gira en
 * cualquier sentido, como una nave: con tres ángulos, al mirar arriba del
 * todo el alabeo y la guiñada se confunden. eye NULL: como zxv_3d_begin. */
void zxv_3d_begin_xform(const zxv_3d_camera *cam, const zxv_3d_xform *eye);
/* Añade un modelo en la posición pos (NULL: en el origen, sin girar).
 * Devuelve las caras que se ven, o -1 si no caben o el modelo no vale. Si
 * la esfera que envuelve el modelo queda entera fuera de la vista, no hace
 * nada más; si queda entera dentro, no recorta sus caras. */
int zxv_3d_add(const zxv_3d_model *m, const zxv_3d_xform *pos);
/* Dibuja todo lo añadido, de atrás adelante, en el destino actual. */
void zxv_3d_draw(void);

/* Dónde se ve un punto del mundo: 1 y (sx, sy) si está delante de la
 * cámara; *scale (si no es NULL), los píxeles que mide una unidad allí
 * (16.16). Para poner sprites en el mundo 3D. */
int zxv_3d_project(const zxv_3d_camera *cam, zxv_3d_vec p, int *sx, int *sy, zxv_fix *scale);
/* Lo mismo con la cámara del frame (la del último zxv_3d_begin o
 * zxv_3d_begin_xform), sin volver a calcular su matriz: para muchos puntos
 * (estrellas, polvo, disparos). */
int zxv_3d_point(zxv_3d_vec p, int *sx, int *sy, zxv_fix *scale);

#endif /* ZXV_3D_H */
