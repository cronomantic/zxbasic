/*
 * zxvlib.c - Lo mínimo de la biblioteca C que el compilador puede llamar
 * por su cuenta (por ejemplo, para copiar o inicializar estructuras).
 * Se enlaza con todos los programas del SDK. Y zxv_stack_unused (zxv.h).
 */
#include <stddef.h>
#include <stdint.h>

/*
 * De palabra en palabra (D177): solo cuando el origen y el destino van
 * igual de alineados (en el Hazard3 un acceso desalineado da una
 * excepción); si no, de byte en byte. Siempre con -Os (están en todos los
 * programas, y algunos caben justos), y sin que el compilador cambie sus
 * bucles por llamadas a ellas mismas.
 */
typedef uint32_t __attribute__((may_alias)) word_t;
#define MEMFN __attribute__((optimize("Os", "no-tree-loop-distribute-patterns")))

MEMFN void *memcpy(void *d, const void *s, size_t n)
{
    unsigned char *dp = d, *end = dp + n;
    const unsigned char *sp = s;
    if (n >= 8 && !(((uintptr_t)dp ^ (uintptr_t)sp) & 3)) {
        while ((uintptr_t)dp & 3)
            *dp++ = *sp++;
        word_t *dw = (word_t *)dp, *wend = (word_t *)((uintptr_t)end & ~(uintptr_t)3);
        const word_t *sw = (const word_t *)sp;
        do                              /* do-while: con -Os, la comprobación abajo */
            *dw++ = *sw++;
        while (dw != wend);
        dp = (unsigned char *)dw;
        sp = (const unsigned char *)sw;
    }
    if (dp != end)
        do
            *dp++ = *sp++;
        while (dp != end);
    return d;
}

/* Hacia delante, memcpy (el destino va por detrás: cada palabra se lee
 * antes de pisarla); hacia atrás, lo mismo desde el final. */
MEMFN void *memmove(void *d, const void *s, size_t n)
{
    unsigned char *dp = d;
    const unsigned char *sp = s;
    if (dp <= sp || dp >= sp + n)
        return memcpy(d, s, n);
    unsigned char *start = dp;
    dp += n;
    sp += n;
    if (n >= 8 && !(((uintptr_t)dp ^ (uintptr_t)sp) & 3)) {
        while ((uintptr_t)dp & 3)
            *--dp = *--sp;
        word_t *dw = (word_t *)dp, *wstart = (word_t *)(((uintptr_t)start + 3) & ~(uintptr_t)3);
        const word_t *sw = (const word_t *)sp;
        do
            *--dw = *--sw;
        while (dw != wstart);
        dp = (unsigned char *)dw;
        sp = (const unsigned char *)sw;
    }
    if (dp != start)
        do
            *--dp = *--sp;
        while (dp != start);
    return d;
}

MEMFN void *memset(void *s, int c, size_t n)
{
    unsigned char *p = s, *end = p + n;
    if (n >= 8) {
        while ((uintptr_t)p & 3)
            *p++ = (unsigned char)c;
        uint32_t v = (unsigned char)c * 0x01010101u;
        word_t *w = (word_t *)p, *wend = (word_t *)((uintptr_t)end & ~(uintptr_t)3);
        do
            *w++ = v;
        while (w != wend);
        p = (unsigned char *)w;
    }
    if (p != end)
        do
            *p++ = (unsigned char)c;
        while (p != end);
    return s;
}

/* Las palabras iguales, de una vez; la que cambia, byte a byte. */
MEMFN int memcmp(const void *a, const void *b, size_t n)
{
    const unsigned char *x = a, *y = b, *end = x + n;
    if (n >= 8 && !(((uintptr_t)x ^ (uintptr_t)y) & 3)) {
        for (; (uintptr_t)x & 3; x++, y++)
            if (*x != *y)
                return *x - *y;
        const word_t *xw = (const word_t *)x, *yw = (const word_t *)y;
        const word_t *wend = (const word_t *)((uintptr_t)end & ~(uintptr_t)3);
        while (xw != wend && *xw == *yw) {
            xw++;
            yw++;
        }
        x = (const unsigned char *)xw;
        y = (const unsigned char *)yw;
    }
    for (; x != end; x++, y++)
        if (*x != *y)
            return *x - *y;
    return 0;
}

/* Lo que la pila no ha usado nunca (zxv.h, D161): crt0.S marca con 0xA5 la
 * RAM libre desde __zxv_end. */
extern char __zxv_end[];

uint32_t zxv_stack_unused(void)
{
    const uint32_t *start = (const uint32_t *)(((uintptr_t)__zxv_end + 3) & ~(uintptr_t)3), *p = start;
    while (*p == 0xA5A5A5A5u)
        p++;
    return (uint32_t)((const char *)p - (const char *)start);
}
