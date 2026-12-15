/* SPDX-License-Identifier: MIT. Copyright (c) 2026 Cronomantic. */
/*
 * zxb_texts.c - The compressed texts of the ZX-V SDK (zxv_texts.h, ZX-V
 * D249) for zxvtexts.bas: one set of texts open at a time, its eight holes,
 * and the last text cut into lines, with the colours to draw it.
 */
#include "zxb.h"
#include "zxv_font.h"
#include "zxv_texts.h"

#define ERR_INT_RANGE   10              /* B Integer out of range */
#define ERR_COLOUR      19              /* K Invalid colour */
#define HEAD            32u             /* the fixed part of the file */

int __zxv_texts_head(zxv_texts *t, const uint8_t *h, uint32_t len, uint32_t signature);
const zxv_font *zxb_font_of(int n);

static zxv_texts texts;
static uint8_t *texts_mem;              /* its tables, or all of it */
static int texts_file;                  /* the handle of the file + 1; 0, it is all in memory */
static uint32_t longest;
static char *holes[ZXV_TEXTS_HOLES];

static char *wrapped;                   /* the text of TEXTWRAP, and its lines */
static zxv_texts_line *lines;
static int line_count;
static int8_t colours[ZXV_TEXTS_STYLES + 1] = { 15, 14, 13, 12, 11, 10, 9, 7, 6, 5, 4, 3, 2, 1, 15, 15 };

static void range(int v, int lo, int hi)
{
    if (v < lo || v > hi)
        zxb_ERROR(ERR_INT_RANGE);
}

static void drop(void *p)
{
    if (p)
        zxb_free(p);
}

static uint32_t c_len(const char *s)
{
    uint32_t n = 0;
    while (s[n])
        n++;
    return n;
}

/* A string of the BASIC as a C one, in the heap */
static char *c_copy(zstr s)
{
    uint32_t n = zstr_len(s);
    char *p = zxb_alloc(n + 1);
    for (uint32_t i = 0; i < n; i++)
        p[i] = (char)s[2 + i];
    p[n] = 0;
    return p;
}

static int read_text(const zxv_texts *t, uint32_t at, void *buf, uint32_t n)
{
    int r = zxb_rd_seek(texts_file - 1, (int32_t)(t->at + at), ZXV_SEEK_SET);
    if (r < 0)
        return r;
    r = zxb_rd_read(texts_file - 1, buf, n);
    return r < 0 ? r : (uint32_t)r == n ? 0 : ZXV_E_CHANGED;
}

void zxb_text_close(void)
{
    if (texts_file)
        zxb_rd_close(texts_file - 1);
    texts_file = 0;
    texts.count = 0;
    drop(texts_mem);
    texts_mem = 0;
    for (int i = 0; i < ZXV_TEXTS_HOLES; i++) {
        drop(holes[i]);
        holes[i] = 0;
    }
}

/* The file of one language: only its tables in the heap and every text read
 * when it is asked for (from the .zxv itself if it is embedded) or, with
 * whole, all of it */
int zxb_text_open(zstr name, uint32_t signature, int whole)
{
    char f[256];
    uint32_t n = zstr_len(name);
    if (n + 1 > sizeof f)
        return ZXV_E_NAME;
    for (uint32_t i = 0; i < n; i++)
        f[i] = (char)name[2 + i];
    f[n] = 0;
    zxb_text_close();
    int h = zxb_rd_open(f);
    if (h < 0)
        return h;
    texts_file = h + 1;
    uint8_t first[HEAD];
    int size = zxb_rd_seek(h, 0, ZXV_SEEK_END), r = size;
    if (r >= 0 && (r = zxb_rd_seek(h, 0, ZXV_SEEK_SET)) >= 0)
        r = zxb_rd_read(h, first, HEAD);
    uint32_t tables = (uint32_t)first[16] | (uint32_t)first[17] << 8 | (uint32_t)first[18] << 16 | (uint32_t)first[19] << 24;
    if (r >= 0 && (r != (int)HEAD || tables < HEAD || tables > (uint32_t)size || first[0] != 'Z' || first[1] != 'X'))
        r = ZXV_TEXTS_E_DATA;
    if (r >= 0) {
        uint32_t want = whole ? (uint32_t)size : tables;
        texts_mem = zxb_alloc(want);
        if ((r = zxb_rd_seek(h, 0, ZXV_SEEK_SET)) >= 0)
            r = zxb_rd_read(h, texts_mem, want);
        if (r >= 0 && r != (int)want)
            r = ZXV_E_CHANGED;
        if (r >= 0)
            r = whole ? zxv_texts_use(&texts, texts_mem, want, signature) : __zxv_texts_head(&texts, texts_mem, want, signature);
        if (r >= 0 && !whole && texts.data_len > (uint32_t)size - tables)
            r = ZXV_TEXTS_E_DATA;
    }
    if (r < 0) {
        zxb_text_close();
        return r;
    }
    longest = (uint32_t)first[24] | (uint32_t)first[25] << 8 | (uint32_t)first[26] << 16;
    if (whole) {
        zxb_rd_close(h);
        texts_file = 0;
    } else {
        texts.at = tables;
        texts.read = read_text;
    }
    return 0;
}

int zxb_text_count(void) { return texts.count; }

void zxb_text_hole(int n, zstr s)
{
    range(n, 0, ZXV_TEXTS_HOLES - 1);
    drop(holes[n]);
    holes[n] = zstr_len(s) ? c_copy(s) : 0;
}

/* Text id with its holes filled; '' if it cannot be read */
zstr zxb_text_get(int id)
{
    uint32_t max = longest;
    for (int i = 0; i < ZXV_TEXTS_HOLES; i++)
        max += holes[i] ? c_len(holes[i]) : 0;
    char *out = zxb_alloc(max + 1);
    int r;
    /* A hole can be twice in a text: with more room until it fits */
    while ((r = zxv_texts_format(&texts, id, out, max + 1, (const char *const *)holes, ZXV_TEXTS_HOLES)) == ZXV_TEXTS_E_SPACE && max < 0xFFFF) {
        zxb_free(out);
        max = max * 2 + 16;
        out = zxb_alloc(max + 1);
    }
    if (r < 0 && r != ZXV_TEXTS_E_SPACE) {
        zxb_free(out);
        if (r == ZXV_TEXTS_E_ID)
            zxb_ERROR(ERR_INT_RANGE);
        return zxb_newstr("", 0);
    }
    zstr s = zxb_newstr(out, c_len(out));
    zxb_free(out);
    return s;
}

zstr zxb_text_plain(zstr s)
{
    char *p = zxv_texts_plain(c_copy(s));
    zstr r = zxb_newstr(p, c_len(p));
    zxb_free(p);
    return r;
}

static int one(void *ctx, uint32_t c)
{
    (void)ctx;
    (void)c;
    return 1;
}

static void look_of(zxv_texts_look *look, int font, int scale, int leading)
{
    range(scale, 1, 8);
    range(leading, 0, 255);
    look->font = zxb_font_of(font);
    look->colors = colours;
    look->scale = (uint8_t)scale;
    look->leading = (uint8_t)leading;
}

/* Cuts s into lines up to width: pixels with a font (0 to 3), or letters
 * with -1 (for PRINT). The lines stay until the next time */
int zxb_text_wrap(zstr s, int width, int font, int scale)
{
    zxv_texts_look look;
    range(width, 1, 32767);
    range(font, -1, 3);
    if (font >= 0)
        look_of(&look, font, scale, 0);
    drop(wrapped);
    drop(lines);
    wrapped = 0;
    lines = 0;
    line_count = 0;
    char *text = c_copy(s);
    int n = font < 0 ? zxv_texts_wrap(text, width, one, 0, 0, 0, 0) : zxv_texts_wrap_font(text, width, &look, 0, 0, 0);
    wrapped = text;
    if (n) {
        lines = zxb_alloc((uint32_t)n * sizeof *lines);
        if (font < 0)
            zxv_texts_wrap(text, width, one, 0, 0, lines, n);
        else
            zxv_texts_wrap_font(text, width, &look, 0, lines, n);
    }
    return line_count = n;
}

/* Line i of TEXTWRAP, without its styles */
zstr zxb_text_line(int i)
{
    range(i, 0, line_count - 1);
    char *p = zxb_alloc(lines[i].len + 1u);
    for (int k = 0; k < lines[i].len; k++)
        p[k] = lines[i].s[k];
    p[lines[i].len] = 0;
    zxv_texts_plain(p);
    zstr r = zxb_newstr(p, c_len(p));
    zxb_free(p);
    return r;
}

void zxb_text_colour(int style, int c)
{
    range(style, 0, ZXV_TEXTS_STYLES);
    if (c < -1 || c > 15)
        zxb_ERROR(ERR_COLOUR);
    colours[style] = (int8_t)c;
}

/* Lines first to first + n - 1 from (x, y); the y of the next one */
int zxb_text_draw(int font, int x, int y, int first, int n, int scale, int leading)
{
    zxv_texts_look look;
    look_of(&look, font, scale, leading);
    if (first < 0 || first >= line_count || n <= 0)
        return y;
    if (n > line_count - first)
        n = line_count - first;
    zxb_gfx_begin();
    y = zxv_texts_draw(&look, x, y, lines + first, n);
    zxb_gfx_end();
    return y;
}

/* How many lines fit in height pixels */
int zxb_text_rows(int font, int height, int scale, int leading)
{
    zxv_texts_look look;
    look_of(&look, font, scale, leading);
    return zxv_texts_rows(&look, height);
}
