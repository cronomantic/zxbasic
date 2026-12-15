/*
 * zxv_texts.h - Los textos de un juego, comprimidos y por idiomas
 * (sdk/lib/texts.c; los de los bancos, sdk/lib/texts_bank.c; para dibujarlos
 * con zxv_font.h, sdk/lib/texts_font.c).
 *
 * Para juegos con mucho texto: aventuras, juegos de rol... Los textos se
 * escriben en el PC, en un fichero por idioma, y tools/textpack.py los
 * comprime a algo menos de la mitad, cada uno por su lado: se saca uno sin
 * tocar los demás. Cada idioma es un banco (zxv_bank.h), y se abre solo el
 * que se usa, entero en la memoria o dejándolo en el fichero del programa:
 *
 *   static uint8_t mem[TXT_SIZE];
 *   static zxv_texts texts;
 *   char s[TXT_LONGEST];
 *   zxv_texts_open(&texts, "textos-es", TXT_SIGNATURE, mem, sizeof mem);
 *   zxv_texts_get(&texts, TXT_COCINA, s, sizeof s);
 *
 * Un texto puede llevar huecos para nombres y números (zxv_texts_format) y
 * estilos con nombre, a los que el juego da color. zxv_texts_wrap lo parte en
 * líneas con cualquier fuente: las de zxv_font.h o una propia.
 */
#ifndef ZXV_TEXTS_H
#define ZXV_TEXTS_H

#include <stdint.h>

#include "zxv_font.h"

#define ZXV_TEXTS_E_DATA    (-68)       /* no son textos de textpack.py, o están dañados */
#define ZXV_TEXTS_E_OTHER   (-69)       /* son de otra cabecera: hay que volver a compilar */
#define ZXV_TEXTS_E_ID      (-70)       /* no hay un texto con ese número */
#define ZXV_TEXTS_E_SPACE   (-71)       /* no cabe: se queda cortado en una letra entera */

#define ZXV_TEXTS_HOLES     8           /* huecos por texto, {0} a {7} */
#define ZXV_TEXTS_STYLES    15          /* estilos */

/* Lo que lleva un texto sacado, además de UTF-8 y '\n': donde empieza un
 * estilo, el byte ZXV_TEXTS_STYLE + TXT_STYLE_..., y donde acaba,
 * ZXV_TEXTS_STYLE. zxv_texts_wrap y zxv_texts_draw ya los entienden;
 * zxv_texts_plain los quita. */
#define ZXV_TEXTS_STYLE     0x0F

typedef struct zxv_texts {
    const uint8_t *head;                /* la cabecera y sus tablas */
    const uint8_t *data;                /* los textos; NULL: en el fichero */
    const uint8_t *alpha, *rules, *blocks, *lens;
    uint32_t data_len;
    uint32_t at;                        /* dónde empiezan en el fichero */
    int (*read)(const struct zxv_texts *t, uint32_t at, void *buf, uint32_t n);
    uint16_t count;                     /* cuántos textos */
    uint16_t alpha_n, rules_n;
    uint8_t bits;
} zxv_texts;

/* --- Abrirlos ---------------------------------------------------------------- */

/* El banco, entero en mem (hasta max bytes: TXT_SIZE vale para todos los
 * idiomas). signature es TXT_SIGNATURE, o 0 para no mirarla. Lo que ocupa, o
 * un error (ZXV_E_* los de leer el banco). Con un error no se puede usar t. */
int zxv_texts_open(zxv_texts *t, const char *bank, uint32_t signature, void *mem, uint32_t max);

/* Lo mismo, pero en mem van solo las tablas (hasta max bytes: TXT_HEAD) y
 * cada texto se lee del fichero del programa al pedirlo. */
int zxv_texts_open_file(zxv_texts *t, const char *bank, uint32_t signature, void *mem, uint32_t max);

/* Unos textos que ya están en la memoria: dentro del programa, por ejemplo. */
int zxv_texts_use(zxv_texts *t, const void *data, uint32_t len, uint32_t signature);

/* --- Sacarlos ---------------------------------------------------------------- */

/* El texto id en out (hasta max bytes, con el 0 del final: TXT_LONGEST vale
 * para todos). Los huecos se quedan vacíos. Lo que mide, sin el 0, o un
 * error; con un error que no sea ZXV_TEXTS_E_SPACE, out queda vacío. */
int zxv_texts_get(const zxv_texts *t, int id, char *out, uint32_t max);

/* Lo mismo, rellenando los huecos: {0} con args[0]... (n, cuántos hay; un
 * hueco sin el suyo, o con NULL, se queda vacío). */
int zxv_texts_format(const zxv_texts *t, int id, char *out, uint32_t max, const char *const *args, int n);

/* Un número para un hueco: lo escribe en buf (12 bytes) y devuelve buf. */
const char *zxv_texts_num(char *buf, int32_t v);

/* Quita los estilos de s, en el sitio, y devuelve s. */
char *zxv_texts_plain(char *s);

/* --- Partirlos en líneas ------------------------------------------------------ */

typedef struct {
    const char *s;                      /* dónde empieza, dentro del texto */
    uint16_t len;                       /* sus bytes, sin el espacio del final */
    int16_t w;                          /* lo que mide, en las unidades de width */
    uint8_t style;                      /* el estilo con que empieza; 0, ninguno */
} zxv_texts_line;

/* Lo que avanza la letra c (Unicode) con la fuente del juego. */
typedef int (*zxv_texts_advance)(void *ctx, uint32_t c);

/* Parte s en líneas de hasta width, sin cortar palabras (si una sola no
 * cabe, la corta), con advance(ctx, letra) o, si es NULL, 8 por letra (la
 * de la ROM). Deja en lines desde la línea first, hasta max, y devuelve
 * cuántas líneas hay en total: con first se pasan las páginas. Las líneas
 * señalan a s, que tiene que seguir donde está. */
int zxv_texts_wrap(const char *s, int width, zxv_texts_advance advance, void *ctx, int first, zxv_texts_line *lines, int max);

/* --- Con zxv_font.h (sdk/lib/texts_font.c) -------------------------------------- */

typedef struct {
    const zxv_font *font;
    const int8_t *colors;               /* TXT_STYLES colores: [0] el normal y, detrás, el de cada estilo */
    uint8_t scale;                      /* de 1 a 8 */
    uint8_t leading;                    /* píxeles entre líneas */
} zxv_texts_look;

/* zxv_texts_wrap con width en píxeles y las medidas de la fuente de look. */
int zxv_texts_wrap_font(const char *s, int width, const zxv_texts_look *look, int first, zxv_texts_line *lines, int max);

/* Dibuja n líneas desde (x, y), cada palabra con el color de su estilo.
 * Devuelve la y de la línea siguiente. */
int zxv_texts_draw(const zxv_texts_look *look, int x, int y, const zxv_texts_line *lines, int n);

/* Cuántas líneas caben en height píxeles: las de una página. */
int zxv_texts_rows(const zxv_texts_look *look, int height);

#endif /* ZXV_TEXTS_H */
