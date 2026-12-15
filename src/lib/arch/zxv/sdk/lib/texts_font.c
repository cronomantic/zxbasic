/*
 * texts_font.c - Los textos de zxv_texts.h, partidos y dibujados con una
 * fuente de zxv_font.h (la de la ROM o una propia). MIT, como el SDK.
 */
#include "zxv_font.h"
#include "zxv_texts.h"

static int clamp_scale(int s) { return s < 1 ? 1 : s > 8 ? 8 : s; }

static int advance(void *ctx, uint32_t c)
{
    const zxv_texts_look *look = ctx;
    char s[4];
    int n = 0;
    if (c < 0x80) {
        s[n++] = (char)c;
    } else if (c < 0x800) {
        s[n++] = (char)(0xC0 | c >> 6);
        s[n++] = (char)(0x80 | (c & 0x3F));
    } else {
        s[n++] = (char)(0xE0 | (c >> 12 & 0x0F));
        s[n++] = (char)(0x80 | (c >> 6 & 0x3F));
        s[n++] = (char)(0x80 | (c & 0x3F));
    }
    s[n] = 0;
    /* El ancho de una letra no cuenta el espaciado de detrás: aquí sí. */
    return zxv_font_width(look->font, s, look->scale) + look->font->spacing * clamp_scale(look->scale);
}

int zxv_texts_wrap_font(const char *s, int width, const zxv_texts_look *look, int first, zxv_texts_line *lines, int max)
{
    /* Ni el de detrás de la última: la línea puede ser eso más ancha. */
    int extra = look->font->spacing * clamp_scale(look->scale);
    int n = zxv_texts_wrap(s, width + extra, advance, (void *)(uintptr_t)look, first, lines, max);
    for (int i = 0; i < max && first + i < n && lines; i++)
        if (lines[i].w >= extra)
            lines[i].w = (int16_t)(lines[i].w - extra);
    return n;
}

int zxv_texts_draw(const zxv_texts_look *look, int x, int y, const zxv_texts_line *lines, int n)
{
    int high = look->font->h * clamp_scale(look->scale) + look->leading;
    for (int i = 0; i < n; i++, y += high) {
        const char *p = lines[i].s, *end = p + lines[i].len;
        int style = lines[i].style, at = x;
        while (p < end) {
            char part[49];
            int k = 0;
            while (p < end && k < 45) {             /* lo de un mismo color, sin partir una letra */
                uint8_t c = (uint8_t)*p;
                if (c >= ZXV_TEXTS_STYLE && c <= ZXV_TEXTS_STYLE + ZXV_TEXTS_STYLES)
                    break;
                do
                    part[k++] = *p++;
                while (p < end && (*p & 0xC0) == 0x80 && k < 48);
            }
            part[k] = 0;
            if (k)
                at = zxv_font_draw(look->font, at, y, part, look->colors ? look->colors[style] : 15, look->scale);
            else
                style = (uint8_t)*p++ - ZXV_TEXTS_STYLE;
        }
    }
    return y;
}

int zxv_texts_rows(const zxv_texts_look *look, int height)
{
    int scale = clamp_scale(look->scale), n = (height + look->leading) / (look->font->h * scale + look->leading);
    return n < 1 ? 1 : n;
}
