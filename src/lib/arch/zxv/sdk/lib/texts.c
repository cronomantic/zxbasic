/*
 * texts.c - Los textos de un juego, comprimidos (zxv_texts.h). Los hace
 * tools/textpack.py. MIT, como el SDK.
 *
 * El formato, todo en little-endian:
 *
 *   +0   "ZXVT", versión (1), bits por símbolo (8 a 12)
 *   +6   u16 letras distintas (A), u16 reglas (R), u16 textos (N)
 *   +12  u32 la huella de los nombres (TXT_SIGNATURE)
 *   +16  u32 lo que ocupan la cabecera y las tablas, u32 lo que ocupan los textos
 *   +24  u32 lo que mide el más largo, sin comprimir, con su 0
 *   +28  u32 CRC-32 de los 28 bytes de antes y de las tablas
 *   +32  u16 x A, el código Unicode de cada letra
 *        3 bytes x R: los dos símbolos (12 bits cada uno) de cada regla
 *        (a múltiplo de 4) u32 x ((N + 15) / 16): dónde empieza el texto
 *        0, 16, 32...
 *        u16 x N, lo que ocupa cada texto (a múltiplo de 4)
 *        los textos, cada uno desde un byte entero
 *
 * Un texto es una tira de símbolos: los A primeros son letras, y cada uno de
 * los R siguientes, otros dos anteriores a él. El programa de 8 a 12 bits lo
 * elige textpack.py: los que den menos.
 */
#include "zxv_texts.h"

#define HEAD        32u
#define STACK       25                  /* STACK de textpack.py, y uno */
#define STYLE_LAST  (ZXV_TEXTS_STYLE + ZXV_TEXTS_STYLES)

static uint32_t get16(const uint8_t *p) { return (uint32_t)p[0] | (uint32_t)p[1] << 8; }
static uint32_t get32(const uint8_t *p) { return get16(p) | get16(p + 2) << 16; }

static uint32_t crc32_add(uint32_t c, const uint8_t *p, uint32_t n)
{
    static const uint32_t t[16] = {
        0x00000000u, 0x1DB71064u, 0x3B6E20C8u, 0x26D930ACu, 0x76DC4190u, 0x6B6B51F4u, 0x4DB26158u, 0x5005713Cu,
        0xEDB88320u, 0xF00F9344u, 0xD6D6A3E8u, 0xCB61B38Cu, 0x9B64C2B0u, 0x86D3D2D4u, 0xA00AE278u, 0xBDBDF21Cu,
    };
    c = ~c;
    while (n--) {
        c ^= *p++;
        c = c >> 4 ^ t[c & 15];
        c = c >> 4 ^ t[c & 15];
    }
    return ~c;
}

/* Prepara t con la cabecera y las tablas de head (len bytes, como mínimo
 * ellas): lo que ocupan, o un error. La usa también texts_bank.c. */
int __zxv_texts_head(zxv_texts *t, const uint8_t *h, uint32_t len, uint32_t signature)
{
    t->count = 0;
    t->data = 0;
    if (len < HEAD || h[0] != 'Z' || h[1] != 'X' || h[2] != 'V' || h[3] != 'T' || h[4] != 1 || h[5] < 8 || h[5] > 12)
        return ZXV_TEXTS_E_DATA;
    uint32_t a = get16(h + 6), r = get16(h + 8), n = get16(h + 10), size = get32(h + 16);
    uint32_t rules = HEAD + 2 * a, blocks = (rules + 3 * r + 3) & ~3u, lens = blocks + (n + 15) / 16 * 4;
    if (!n || !a || a + r > 1u << h[5] || size != ((lens + 2 * n + 3) & ~3u) || size > len ||
        crc32_add(crc32_add(0, h, HEAD - 4), h + HEAD, size - HEAD) != get32(h + HEAD - 4))
        return ZXV_TEXTS_E_DATA;
    if (signature && signature != get32(h + 12))
        return ZXV_TEXTS_E_OTHER;
    t->head = h;
    t->alpha = h + HEAD;
    t->rules = h + rules;
    t->blocks = h + blocks;
    t->lens = h + lens;
    t->data_len = get32(h + 20);
    t->bits = h[5];
    t->alpha_n = (uint16_t)a;
    t->rules_n = (uint16_t)r;
    t->count = (uint16_t)n;
    t->read = 0;
    return (int)size;
}

int zxv_texts_use(zxv_texts *t, const void *data, uint32_t len, uint32_t signature)
{
    if (!t)
        return ZXV_TEXTS_E_DATA;
    t->count = 0;
    if (!data)
        return ZXV_TEXTS_E_DATA;
    int size = __zxv_texts_head(t, data, len, signature);
    if (size < 0)
        return size;
    if (t->data_len > len - (uint32_t)size) {
        t->count = 0;
        return ZXV_TEXTS_E_DATA;
    }
    t->data = (const uint8_t *)data + size;
    return size + (int)t->data_len;
}

/* Donde se va escribiendo el texto. Guarda sitio para el 0. */
typedef struct {
    char *p, *end;
    int full;
} out_t;

static void put_bytes(out_t *o, const char *s, int n)
{
    if (o->full || o->end - o->p < n) {
        o->full = 1;                    /* desde aquí, nada: no sale un texto con letras de menos */
        return;
    }
    while (n--)
        *o->p++ = *s++;
}

static void put_char(out_t *o, uint32_t c)
{
    char b[3];
    int n = 1;
    if (c < 0x80) {
        b[0] = (char)c;
    } else if (c < 0x800) {
        b[0] = (char)(0xC0 | c >> 6);
        b[1] = (char)(0x80 | (c & 0x3F));
        n = 2;
    } else {
        b[0] = (char)(0xE0 | c >> 12);
        b[1] = (char)(0x80 | (c >> 6 & 0x3F));
        b[2] = (char)(0x80 | (c & 0x3F));
        n = 3;
    }
    put_bytes(o, b, n);
}

/* Un argumento, letra a letra: si no cabe, se corta en una entera. */
static void put_arg(out_t *o, const char *s)
{
    while (s && *s) {
        int n = 1;
        while ((s[n] & 0xC0) == 0x80)
            n++;
        put_bytes(o, s, n);
        s += n;
    }
}

int zxv_texts_format(const zxv_texts *t, int id, char *out, uint32_t max, const char *const *args, int n)
{
    if (!out || !max)
        return ZXV_TEXTS_E_SPACE;
    out[0] = 0;
    if (!t || id < 0 || id >= t->count)
        return ZXV_TEXTS_E_ID;
    uint32_t at = get32(t->blocks + (id >> 4) * 4), left = get16(t->lens + id * 2);
    for (int i = id & ~15; i < id; i++)
        at += get16(t->lens + i * 2);
    if (at > t->data_len || left > t->data_len - at)
        return ZXV_TEXTS_E_DATA;

    out_t o = { out, out + max - 1, 0 };
    uint8_t chunk[64];
    const uint8_t *p = t->data ? t->data + at : chunk, *end = t->data ? p + left : chunk;
    uint32_t symbols = left * 8 / t->bits, acc = 0;
    int have = 0;
    while (symbols-- && !o.full) {
        while (have < t->bits) {
            if (p == end) {             /* del fichero, a trozos */
                uint32_t k = left < sizeof chunk ? left : sizeof chunk;
                int r = t->read(t, at, chunk, k);
                if (r < 0) {
                    out[0] = 0;
                    return r;
                }
                at += k;
                left -= k;
                p = chunk;
                end = chunk + k;
            }
            acc |= (uint32_t)*p++ << have;
            have += 8;
        }
        uint32_t s = acc & ((1u << t->bits) - 1);
        acc >>= t->bits;
        have -= t->bits;
        uint16_t stack[STACK];
        int depth = 0;
        for (;;) {
            while (s >= t->alpha_n) {
                uint32_t rule = s - t->alpha_n;
                if (rule >= t->rules_n || depth == STACK) {
                    out[0] = 0;
                    return ZXV_TEXTS_E_DATA;
                }
                const uint8_t *q = t->rules + rule * 3;
                uint32_t v = (uint32_t)q[0] | (uint32_t)q[1] << 8 | (uint32_t)q[2] << 16;
                if ((v & 0xFFF) >= s || v >> 12 >= s) { /* siempre hacia atrás: así acaba */
                    out[0] = 0;
                    return ZXV_TEXTS_E_DATA;
                }
                stack[depth++] = (uint16_t)(v >> 12);
                s = v & 0xFFF;
            }
            uint32_t c = get16(t->alpha + s * 2);
            if (c > ZXV_TEXTS_HOLES)
                put_char(&o, c);
            else if ((int)c - 1 < n && args)
                put_arg(&o, args[c - 1]);
            if (!depth)
                break;
            s = stack[--depth];
        }
    }
    *o.p = 0;
    return o.full ? ZXV_TEXTS_E_SPACE : (int)(o.p - out);
}

int zxv_texts_get(const zxv_texts *t, int id, char *out, uint32_t max)
{
    return zxv_texts_format(t, id, out, max, 0, 0);
}

const char *zxv_texts_num(char *buf, int32_t v)
{
    char d[10];
    uint32_t u = v < 0 ? 0u - (uint32_t)v : (uint32_t)v;
    int n = 0;
    do
        d[n++] = (char)('0' + u % 10);
    while (u /= 10);
    char *p = buf;
    if (v < 0)
        *p++ = '-';
    while (n)
        *p++ = d[--n];
    *p = 0;
    return buf;
}

static int is_style(char c) { return (uint8_t)c >= ZXV_TEXTS_STYLE && (uint8_t)c <= STYLE_LAST; }

char *zxv_texts_plain(char *s)
{
    char *o = s;
    for (const char *p = s; *p; p++)
        if (!is_style(*p))
            *o++ = *p;
    *o = 0;
    return s;
}

/* La letra que hay en *s, y lo pasa (lo que no es UTF-8, byte a byte). */
static uint32_t next_char(const char **s)
{
    const uint8_t *p = (const uint8_t *)*s;
    uint32_t c = p[0], v = c;
    int n = c >= 0xF0 ? 3 : c >= 0xE0 ? 2 : c >= 0xC0 ? 1 : 0;
    if (n)
        v = n == 3 ? c & 7 : n == 2 ? c & 15 : c & 31;
    for (int k = 1; k <= n; k++) {
        if ((p[k] & 0xC0) != 0x80) {
            *s += 1;
            return c;
        }
        v = v << 6 | (p[k] & 0x3F);
    }
    *s += 1 + n;
    return v;
}

int zxv_texts_wrap(const char *s, int width, zxv_texts_advance advance, void *ctx, int first, zxv_texts_line *lines, int max)
{
    if (!s)
        return 0;
    int count = 0, style = 0;
    while (*s) {
        /* Una línea: hasta donde quepa, y el último sitio para cortarla. */
        const char *start = s, *cut = 0, *next = 0;
        int begin = style, w = 0, cut_w = 0, cut_style = style, space = 0;
        for (;;) {
            const char *here = s;
            if (!*s || *s == '\n') {
                if (!space) {                       /* los espacios del final no cuentan */
                    cut = here;
                    cut_w = w;
                }
                cut_style = style;
                next = *s ? s + 1 : s;
                break;
            }
            if (is_style(*s)) {
                style = (uint8_t)*s++ - ZXV_TEXTS_STYLE;
                continue;
            }
            uint32_t c = next_char(&s);
            int a = advance ? advance(ctx, c) : 8;
            if (c == ' ') {                         /* el espacio del final puede salirse */
                if (!space) {
                    cut = here;
                    cut_w = w;
                }
                space = 1;
                cut_style = style;
                next = s;
                w += a;
                continue;
            }
            if (w + a > width) {
                if (!cut && here == start) {        /* ni una letra cabe: va sola */
                    cut = s;
                    next = *s == ' ' || *s == '\n' ? s + 1 : s;
                    cut_w = a;
                    cut_style = style;
                } else if (!cut) {                  /* una palabra más ancha que la línea */
                    cut = next = here;
                    cut_w = w;
                    cut_style = style;
                }
                break;
            }
            w += a;
            space = 0;
        }
        if (count >= first && count - first < max && lines) {
            zxv_texts_line *l = &lines[count - first];
            l->s = start;
            l->len = (uint16_t)(cut - start);
            l->w = (int16_t)cut_w;
            l->style = (uint8_t)begin;
        }
        count++;
        s = next;
        style = cut_style;
    }
    return count;
}
