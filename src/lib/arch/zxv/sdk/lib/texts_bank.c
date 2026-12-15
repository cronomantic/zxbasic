/*
 * texts_bank.c - Los textos de zxv_texts.h en un banco del programa
 * (zxv_bank.h): enteros en la memoria, o leídos del fichero al pedirlos.
 * MIT, como el SDK.
 */
#include "zxv.h"
#include "zxv_api.h"
#include "zxv_bank.h"
#include "zxv_texts.h"

#define HEAD 32u

int __zxv_texts_head(zxv_texts *t, const uint8_t *h, uint32_t len, uint32_t signature);
int __zxvbank_find(const char *name, uint8_t e[ZXV_BANK_ENTRY]);

static uint32_t get32(const uint8_t *p)
{
    return (uint32_t)p[0] | (uint32_t)p[1] << 8 | (uint32_t)p[2] << 16 | (uint32_t)p[3] << 24;
}

int zxv_texts_open(zxv_texts *t, const char *bank, uint32_t signature, void *mem, uint32_t max)
{
    t->count = 0;
    int n = zxv_bank_load(bank, mem, max);
    return n < 0 ? n : zxv_texts_use(t, mem, (uint32_t)n, signature);
}

/* n bytes del fichero del programa, que la ROM deja abierto mientras va. */
static int read_file(uint32_t at, void *buf, uint32_t n)
{
    uint32_t f = *(volatile uint32_t *)(uintptr_t)ZXV_SV_PROG_FILE;
    if (!f)
        return ZXV_E_NOENT;
    int r = zxv_file_seek((int)f - 1, (int32_t)at, ZXV_SEEK_SET);
    if (r < 0)
        return r;
    r = zxv_file_read((int)f - 1, buf, n);
    return r < 0 ? r : (uint32_t)r == n ? 0 : ZXV_E_CHANGED;
}

static int read_text(const zxv_texts *t, uint32_t at, void *buf, uint32_t n) { return read_file(t->at + at, buf, n); }

int zxv_texts_open_file(zxv_texts *t, const char *bank, uint32_t signature, void *mem, uint32_t max)
{
    t->count = 0;
    uint8_t e[ZXV_BANK_ENTRY];
    int r = __zxvbank_find(bank, e);
    if (r < 0)
        return r;
    uint32_t at = get32(e + ZXV_BANK_E_OFFSET), stored = get32(e + ZXV_BANK_E_STORED);
    if (e[ZXV_BANK_E_METHOD] != ZXV_BANK_STORED || stored < HEAD)
        return ZXV_TEXTS_E_DATA;
    if (max < HEAD)
        return ZXV_E_RANGE;
    if ((r = read_file(at, mem, HEAD)) < 0)
        return r;
    uint32_t size = get32((uint8_t *)mem + 16);
    if (size < HEAD || size > stored)
        return ZXV_TEXTS_E_DATA;
    if (size > max)
        return ZXV_E_RANGE;
    if ((r = read_file(at + HEAD, (uint8_t *)mem + HEAD, size - HEAD)) < 0)
        return r;
    if ((r = __zxv_texts_head(t, mem, size, signature)) < 0)
        return r;
    if (t->data_len > stored - size) {
        t->count = 0;
        return ZXV_TEXTS_E_DATA;
    }
    t->at = at + size;
    t->read = read_text;
    return r;
}
