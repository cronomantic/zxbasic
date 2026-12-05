/*
 * zxv_input.h - Teclado y mandos a la vez, para juegos (sdk/lib/input.c).
 *
 * El juego piensa en acciones (arriba, fuego, pausa...), hasta 32, un bit
 * cada una (D221). Un mapa dice qué teclas (hasta 3) y qué botones del mando hacen
 * cada acción; zxv_input_update, una vez por frame, mira el teclado y el
 * mando y dice qué acciones están pulsadas, cuáles se acaban de pulsar o
 * de soltar y cuánto llevan. Con dos mapas, dos jugadores.
 *
 *   zxv_input in;
 *   zxv_input_init(&in, 0);                     // el mapa de siempre: cursores, QAOP, mando 0
 *   for (;;) {
 *       zxv_input_update(&in);
 *       if (in.held & ZXV_INPUT_LEFT) x--;
 *       if (in.pressed & ZXV_INPUT_FIRE) shoot();
 *       ...
 *   }
 *
 * Para redefinir las teclas: zxv_input_new_key() da la que se acaba de
 * pulsar y zxv_input_key_name() su nombre; el mapa es de datos, así que se
 * puede copiar, cambiar y guardar (zxv_save.h).
 */
#ifndef ZXV_INPUT_H
#define ZXV_INPUT_H

#include <stdint.h>

#define ZXV_INPUT_ACTIONS      32
#define ZXV_INPUT_KEYS         3

/* Las acciones del mapa de siempre: las doce primeras, los mismos bits que
 * los botones del mando (ZXV_JOY_...: el fuego 4, L y R, solo con el
 * mando); luego Esc. De la 13 a la 31, libres: un juego puede usar las
 * suyas. */
#define ZXV_INPUT_RIGHT        0x00000001u
#define ZXV_INPUT_LEFT         0x00000002u
#define ZXV_INPUT_DOWN         0x00000004u
#define ZXV_INPUT_UP           0x00000008u
#define ZXV_INPUT_FIRE         0x00000010u
#define ZXV_INPUT_FIRE2        0x00000020u
#define ZXV_INPUT_FIRE3        0x00000040u
#define ZXV_INPUT_START        0x00000080u
#define ZXV_INPUT_SELECT       0x00000100u
#define ZXV_INPUT_FIRE4        0x00000200u
#define ZXV_INPUT_L            0x00000400u
#define ZXV_INPUT_R            0x00000800u
#define ZXV_INPUT_ESC          0x00001000u

typedef struct {
    uint8_t keys[ZXV_INPUT_ACTIONS][ZXV_INPUT_KEYS];  /* teclas (códigos HID) de cada acción; 0: ninguna */
    uint16_t joy[ZXV_INPUT_ACTIONS];               /* botones del mando que la hacen (ZXV_JOY_...) */
    int8_t pad;                                 /* el mando: de 0 a 3, o -1 (ninguno) */
    uint8_t flags;                              /* ZXV_INPUT_KEEP_QUEUE */
} zxv_input_map;                                /* 162 bytes: se puede guardar con zxv_save_write */

/* zxv_input_update vacía la cola de teclas (zxv_key_get) para que lo
 * tecleado durante la partida no llegue al BASIC al volver; con esto, no. */
#define ZXV_INPUT_KEEP_QUEUE   0x01u

/* El mapa de siempre: cursores o Q A O P, fuego con Espacio o M (y los
 * botones 1 del mando), fuego 2 con N o Z (botón 2), fuego 3 con B o X
 * (botón 3), Intro para START, Tab para SELECT, Esc; el fuego 4, L y R, solo
 * con sus botones del mando; el mando 0. */
extern const zxv_input_map zxv_input_default;

typedef struct {
    const zxv_input_map *map;
    uint32_t held;                              /* pulsadas ahora */
    uint32_t pressed;                           /* las que se han pulsado desde el frame anterior */
    uint32_t released;                          /* las que se han soltado desde el frame anterior */
    uint16_t frames[ZXV_INPUT_ACTIONS];            /* cuántos frames lleva pulsada cada una */
    /* Lo de la vez anterior (D157), para zxv_input_update: de la biblioteca,
     * no del programa (puede cambiar en una 1.x, D221). */
    struct {
        uint8_t hits;                           /* 1: la ROM tiene KEY_HITS (especificación 0.4) */
        uint8_t keymap[32], key_hits[32];       /* KEYMAP y KEY_HITS */
        uint8_t keys_new[32];                   /* las teclas pulsadas desde la vez anterior */
        uint16_t joy, joy_hits;                 /* el mando y sus pulsaciones */
    } priv;
} zxv_input;

/* Empieza sin nada pulsado; map NULL: zxv_input_default. El mapa no se
 * copia: tiene que seguir existiendo. */
void zxv_input_init(zxv_input *in, const zxv_input_map *map);

/* Una vez por frame: lee el teclado y el mando. Con una ROM de la
 * especificación 0.4 o posterior, una tecla o un botón pulsado y soltado
 * entre dos llamadas (un frame largo, una carga) cuenta en 'pressed' (y en
 * 'released'), aunque ya no esté en 'held' (D157); con una anterior, solo
 * cuenta lo que sigue pulsado. Dos pulsaciones de la misma tecla entre dos
 * llamadas cuentan como ninguna. */
void zxv_input_update(zxv_input *in);

/* 1 si alguna de 'actions' se acaba de pulsar, o lleva pulsada más de
 * 'delay' frames y toca repetir (cada 'rate'): para moverse por un menú. */
int zxv_input_repeat(const zxv_input *in, uint32_t actions, int delay, int rate);

/* 1 si la tecla hid (código USB HID) está pulsada ahora. */
int zxv_input_key_down(int hid);

/* 1 si la tecla hid se ha pulsado entre las dos últimas llamadas a
 * zxv_input_update (como 'pressed', pero de una tecla cualquiera, esté o no
 * en el mapa: para las teclas de función, las de prueba...). */
int zxv_input_key_pressed(const zxv_input *in, int hid);

/* La tecla que se ha pulsado desde la llamada anterior (la de código más
 * bajo si son varias), o -1. La primera llamada solo toma nota de lo que
 * ya estaba pulsado y da -1. */
int zxv_input_new_key(void);

/* El nombre de una tecla para enseñarlo («Q», «Espacio», «Cursor
 * arriba»...), en el idioma de la máquina. Las teclas de símbolos cambian
 * de sitio según el teclado: salen como «Tecla 33» (su código). */
const char *zxv_input_key_name(int hid);

#endif /* ZXV_INPUT_H */
