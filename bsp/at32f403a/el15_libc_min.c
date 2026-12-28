// SPDX-License-Identifier: AGPL-3.0-or-later
// el15_libc_min.c — Minimal zero-heap freestanding C runtime for arm-none-eabi-gcc
// Enables compiling `build/el15_open.atk` without newlib or dynamic heap (P2/P4).
#include <stdarg.h>
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

void *memset(void *dst, int c, size_t n)
{
    uint8_t *p = (uint8_t *)dst;
    while (n--) *p++ = (uint8_t)c;
    return dst;
}

void *memcpy(void *dst, const void *src, size_t n)
{
    uint8_t *d = (uint8_t *)dst;
    const uint8_t *s = (const uint8_t *)src;
    while (n--) *d++ = *s++;
    return dst;
}

void *memmove(void *dst, const void *src, size_t n)
{
    uint8_t *d = (uint8_t *)dst;
    const uint8_t *s = (const uint8_t *)src;
    if (d < s) {
        while (n--) *d++ = *s++;
    } else if (d > s) {
        d += n; s += n;
        while (n--) *--d = *--s;
    }
    return dst;
}

int memcmp(const void *a, const void *b, size_t n)
{
    const uint8_t *pa = (const uint8_t *)a;
    const uint8_t *pb = (const uint8_t *)b;
    while (n--) {
        if (*pa != *pb) return (int)*pa - (int)*pb;
        pa++; pb++;
    }
    return 0;
}

size_t strlen(const char *s)
{
    size_t n = 0;
    while (s[n]) n++;
    return n;
}

char *strcpy(char *dst, const char *src)
{
    char *d = dst;
    while ((*d++ = *src++) != '\0') {}
    return dst;
}

char *strncpy(char *dst, const char *src, size_t n)
{
    size_t i = 0;
    for (; i < n && src[i]; i++) dst[i] = src[i];
    for (; i < n; i++) dst[i] = '\0';
    return dst;
}

size_t strspn(const char *s, const char *accept)
{
    size_t n = 0;
    while (s[n]) {
        const char *a = accept;
        bool found = false;
        while (*a) { if (*a == s[n]) { found = true; break; } a++; }
        if (!found) break;
        n++;
    }
    return n;
}

size_t strcspn(const char *s, const char *reject)
{
    size_t n = 0;
    while (s[n]) {
        const char *r = reject;
        while (*r) { if (*r == s[n]) return n; r++; }
        n++;
    }
    return n;
}

int strcmp(const char *a, const char *b)
{
    while (*a && *a == *b) { a++; b++; }
    return (int)(unsigned char)*a - (int)(unsigned char)*b;
}

int strncmp(const char *a, const char *b, size_t n)
{
    while (n && *a && *a == *b) { a++; b++; n--; }
    return n ? ((int)(unsigned char)*a - (int)(unsigned char)*b) : 0;
}

char *strchr(const char *s, int c)
{
    while (*s) {
        if (*s == (char)c) return (char *)s;
        s++;
    }
    return (c == 0) ? (char *)s : NULL;
}

int toupper(int c) { return (c >= 'a' && c <= 'z') ? (c - 32) : c; }
int tolower(int c) { return (c >= 'A' && c <= 'Z') ? (c + 32) : c; }

int strcasecmp(const char *a, const char *b)
{
    while (*a && tolower((unsigned char)*a) == tolower((unsigned char)*b)) { a++; b++; }
    return tolower((unsigned char)*a) - tolower((unsigned char)*b);
}

int strncasecmp(const char *a, const char *b, size_t n)
{
    while (n && *a && tolower((unsigned char)*a) == tolower((unsigned char)*b)) { a++; b++; n--; }
    return n ? (tolower((unsigned char)*a) - tolower((unsigned char)*b)) : 0;
}
int isspace(int c) { return c == ' ' || c == '\t' || c == '\n' || c == '\r' || c == '\v' || c == '\f'; }
int isdigit(int c) { return c >= '0' && c <= '9'; }
int isalpha(int c) { return (c >= 'A' && c <= 'Z') || (c >= 'a' && c <= 'z'); }
int isalnum(int c) { return isalpha(c) || isdigit(c); }
int isupper(int c) { return c >= 'A' && c <= 'Z'; }
int islower(int c) { return c >= 'a' && c <= 'z'; }

double strtod(const char *s, char **endptr)
{
    const char *p = s;
    while (isspace((unsigned char)*p)) p++;
    int neg = 0;
    if (*p == '-') { neg = 1; p++; }
    else if (*p == '+') { p++; }

    double val = 0.0;
    bool has_dig = false;
    while (isdigit((unsigned char)*p)) {
        val = val * 10.0 + (double)(*p - '0');
        p++; has_dig = true;
    }
    if (*p == '.') {
        p++;
        double scale = 0.1;
        while (isdigit((unsigned char)*p)) {
            val += (double)(*p - '0') * scale;
            scale *= 0.1;
            p++; has_dig = true;
        }
    }
    if (has_dig && (*p == 'e' || *p == 'E')) {
        const char *ep = p + 1;
        int eneg = 0;
        if (*ep == '-') { eneg = 1; ep++; }
        else if (*ep == '+') { ep++; }
        int exp = 0;
        if (isdigit((unsigned char)*ep)) {
            // A-21: Prevent signed integer overflow UB on huge exponents like "1e9999999999"
            while (isdigit((unsigned char)*ep)) {
                if (exp < 1000) exp = exp * 10 + (*ep - '0');
                ep++;
            }
            p = ep;
            if (exp > 308) {
                val = eneg ? 0.0 : __builtin_huge_val();
            } else {
                double f = 1.0;
                for (int i = 0; i < exp; i++) f *= 10.0;
                val = eneg ? (val / f) : (val * f);
            }
        }
    }
    if (endptr) *endptr = (char *)(has_dig ? p : s);
    return neg ? -val : val;
}

long strtol(const char *s, char **endptr, int base)
{
    const char *p = s;
    while (isspace((unsigned char)*p)) p++;
    int neg = 0;
    if (*p == '-') { neg = 1; p++; }
    else if (*p == '+') { p++; }
    if (base == 0) {
        if (p[0] == '0' && (p[1] == 'x' || p[1] == 'X')) { base = 16; p += 2; }
        else base = 10;
    }
    long v = 0;
    bool has = false;
    while (*p) {
        int d = -1;
        if (*p >= '0' && *p <= '9') d = *p - '0';
        else if (*p >= 'a' && *p <= 'f') d = *p - 'a' + 10;
        else if (*p >= 'A' && *p <= 'F') d = *p - 'A' + 10;
        if (d < 0 || d >= base) break;
        v = v * base + d;
        p++; has = true;
    }
    if (endptr) *endptr = (char *)(has ? p : s);
    return neg ? -v : v;
}

static void vPutChar(char *buf, size_t cap, size_t *pos, char ch)
{
    if (buf && *pos + 1U < cap) buf[*pos] = ch;
    (*pos)++;
}

// B-02: Pure 32-bit formatter eliminates libgcc __udivmoddi4 / __fixunsdfdi (~1 KiB ZW Flash)
static void vPutUint32(char *buf, size_t cap, size_t *pos, uint32_t v, unsigned base,
                       bool upper, int width, char pad)
{
    char tmp[16];
    int n = 0;
    const char *digs = upper ? "0123456789ABCDEF" : "0123456789abcdef";
    do { tmp[n++] = digs[v % base]; v /= base; } while (v && n < 16);
    while (n < width) { vPutChar(buf, cap, pos, pad); width--; }
    while (n--) vPutChar(buf, cap, pos, tmp[n]);
}

int vsnprintf(char *buf, size_t cap, const char *fmt, va_list ap)
{
    size_t pos = 0;
    for (const char *f = fmt; *f; f++) {
        if (*f != '%') { vPutChar(buf, cap, &pos, *f); continue; }
        f++;
        if (*f == '\0') break; // A-21: Guard trailing '%' OOB read
        char pad = ' ';
        int width = 0;
        if (*f == '0') { pad = '0'; f++; }
        while (isdigit((unsigned char)*f)) { width = width * 10 + (*f - '0'); f++; }
        int prec = -1;
        if (*f == '.') {
            f++; prec = 0;
            while (isdigit((unsigned char)*f)) { prec = prec * 10 + (*f - '0'); f++; }
        }
        while (*f == 'l' || *f == 'z') f++;
        if (*f == '\0') break;
        if (*f == 'd' || *f == 'i') {
            int32_t v = va_arg(ap, int32_t);
            uint32_t u;
            if (v < 0) { vPutChar(buf, cap, &pos, '-'); u = 0U - (uint32_t)v; if (width > 0) width--; }
            else { u = (uint32_t)v; }
            vPutUint32(buf, cap, &pos, u, 10U, false, width, pad);
        } else if (*f == 'u') {
            uint32_t u = va_arg(ap, uint32_t);
            vPutUint32(buf, cap, &pos, u, 10U, false, width, pad);
        } else if (*f == 'x' || *f == 'X') {
            uint32_t u = va_arg(ap, uint32_t);
            vPutUint32(buf, cap, &pos, u, 16U, *f == 'X', width, pad);
        } else if (*f == 's') {
            const char *s = va_arg(ap, const char *);
            if (!s) s = "(null)";
            int n = 0;
            while (*s && (prec < 0 || n < prec)) { vPutChar(buf, cap, &pos, *s++); n++; }
        } else if (*f == 'c') {
            vPutChar(buf, cap, &pos, (char)va_arg(ap, int));
        } else if (*f == 'f' || *f == 'g') {
            double v = va_arg(ap, double);
            if (__builtin_isnan(v) || !__builtin_isfinite(v)) {
                const char *s = __builtin_isnan(v) ? "nan" : "inf";
                while (*s) vPutChar(buf, cap, &pos, *s++);
                continue;
            }
            if (prec < 0) prec = 3;
            if (prec > 6) prec = 6;
            if (v < 0.0) { vPutChar(buf, cap, &pos, '-'); v = -v; }
            // A-21 + B-02: Safe bound before uint32_t integer conversion
            if (v >= 4294967294.0) {
                const char *s = "9.91E+37";
                while (*s) vPutChar(buf, cap, &pos, *s++);
                continue;
            }
            uint32_t scale = 1U;
            for (int i = 0; i < prec; i++) scale *= 10U;
            uint32_t ipart = (uint32_t)v;
            float fpart = (float)(v - (double)ipart) * (float)scale + 0.5f;
            uint32_t frac = (uint32_t)fpart;
            if (frac >= scale) { ipart++; frac -= scale; }
            vPutUint32(buf, cap, &pos, ipart, 10U, false, 0, ' ');
            if (prec > 0) {
                vPutChar(buf, cap, &pos, '.');
                for (uint32_t d = scale / 10U; d > 0U; d /= 10U) {
                    vPutChar(buf, cap, &pos, (char)('0' + (frac / d) % 10U));
                }
            }
        } else if (*f == '%') {
            vPutChar(buf, cap, &pos, '%');
        }
    }
    if (buf && cap > 0U) {
        buf[(pos < cap) ? pos : (cap - 1U)] = '\0';
    }
    return (int)pos;
}

int snprintf(char *buf, size_t cap, const char *fmt, ...)
{
    va_list ap;
    va_start(ap, fmt);
    int n = vsnprintf(buf, cap, fmt, ap);
    va_end(ap);
    return n;
}
