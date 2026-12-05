/*
 * La libc del juego (PSY-Q libc2) que el C de src/ llama con otro nombre (build.rs: LIBC_RENAMES, `printf` →
 * `psx_printf`…). Se compila sin la cabecera forzada y sin la CRT: lo que hace es lo de la consola, no lo de Windows.
 * malloc, calloc y free son los del propio juego (src/main/main_text2.c); memcpy y memset, los de aquí (con un destino
 * nulo no hacen nada, como en la consola); strcpy y compañía, los de la CRT, que hacen lo mismo.
 */
#include <stdarg.h>

typedef unsigned int u32;
typedef int s32;

/* Sus datos van con los del SLUS (build.rs: la sección de `main`), que replay.rs resume en la huella del estado. */
#pragma data_seg(".data$moh_main_1")
#pragma bss_seg(".data$moh_main_1")

/* Rust (psx/sys.rs): escribe una línea del registro del juego. */
void port_log_game(const char *text, s32 len);

/* rand de libc2 (sdk_8001535C/rand.s): congruencial, semilla en el .bss del SLUS (empieza en 0). */
static u32 s_RandNext;

/* memcpy y memset de libc2 (sdk_8001535C/memcpy.s y memset.s): si el destino es NULL no hacen nada y devuelven 0
   (el juego cuenta con ello: Obj_SetAnim copia los vértices de un modelo sin `prevVerts`), y copian byte a byte hacia
   delante, también cuando los bloques se solapan. Lo que no se solapa lo copia la CRT, más deprisa y con el mismo
   resultado. */
typedef unsigned int size_t;
void *memcpy(void *dst, const void *src, size_t n);
void *memmove(void *dst, const void *src, size_t n);
void *memset(void *dst, int c, size_t n);

void *psx_memcpy(void *dst, const void *src, s32 n) {
    unsigned char *d = dst;
    const unsigned char *s = src;

    if (dst == 0) {
        return 0;
    }
    if (n <= 0) {
        return dst;
    }
    if (d + n <= s || d >= s + n) {
        memcpy(d, s, n);
    } else if (d < s) {
        memmove(d, s, n);
    } else {
        while (n-- > 0) {
            *d++ = *s++;
        }
    }
    return dst;
}

void *psx_memset(void *dst, s32 c, s32 n) {
    if (dst == 0 || n <= 0) {
        return 0;
    }
    memset(dst, c, n);
    return dst;
}

s32 psx_rand(void) {
    s_RandNext = s_RandNext * 0x41C64E6D + 0x3039;
    return (s_RandNext >> 16) & 0x7FFF;
}

void psx_srand(u32 seed) {
    s_RandNext = seed;
}

s32 libc_abs(s32 x) {
    return x < 0 ? -x : x;
}

s32 libc_labs(s32 x) {
    return x < 0 ? -x : x;
}

/* new y delete del C++ del juego (libsn): sobre su propio heap (src/main/main_text2.c). El nombre COFF lleva el `_`
   de cdecl delante. */
void *psx_malloc(s32 size);
void psx_free(void *p);
void *port_builtin_new(s32 size) __asm__("___builtin_new");
void port_builtin_delete(void *p) __asm__("___builtin_delete");
void *port_builtin_new(s32 size) {
    return psx_malloc(size);
}
void port_builtin_delete(void *p) {
    psx_free(p);
}

void psx_bzero(void *p, s32 n) {
    unsigned char *b = p;
    while (n-- > 0) {
        *b++ = 0;
    }
}

/* Formateador de printf/sprintf: %d %i %u %x %X %o %c %s %p %%, con -, 0, +, espacio, ancho, precisión y l/h. */
static s32 fmt_out(char *dst, s32 cap, const char *fmt, va_list ap) {
    s32 n = 0;
#define PUT(ch) do { if (n < cap - 1) dst[n] = (char) (ch); n++; } while (0)
    while (*fmt) {
        char c = *fmt++;
        s32 left = 0, zero = 0, plus = 0, space = 0, width = 0, prec = -1;
        char buf[40];
        s32 len, neg, i;
        const char *s;
        u32 v;
        u32 base;
        const char *digits;

        if (c != '%') {
            PUT(c);
            continue;
        }
        for (;; fmt++) {
            if (*fmt == '-') left = 1;
            else if (*fmt == '0') zero = 1;
            else if (*fmt == '+') plus = 1;
            else if (*fmt == ' ') space = 1;
            else if (*fmt == '#') {}
            else break;
        }
        if (*fmt == '*') { width = va_arg(ap, s32); fmt++; }
        else while (*fmt >= '0' && *fmt <= '9') width = width * 10 + (*fmt++ - '0');
        if (*fmt == '.') {
            fmt++;
            prec = 0;
            if (*fmt == '*') { prec = va_arg(ap, s32); fmt++; }
            else while (*fmt >= '0' && *fmt <= '9') prec = prec * 10 + (*fmt++ - '0');
        }
        while (*fmt == 'l' || *fmt == 'h') fmt++;
        c = *fmt ? *fmt++ : 0;
        neg = 0;
        len = 0;
        s = buf;
        switch (c) {
        case 'd': case 'i': {
            s32 sv = va_arg(ap, s32);
            neg = sv < 0;
            v = neg ? (u32) -sv : (u32) sv;
            base = 10; digits = "0123456789";
            goto number;
        }
        case 'u': v = va_arg(ap, u32); base = 10; digits = "0123456789"; goto number;
        case 'o': v = va_arg(ap, u32); base = 8; digits = "01234567"; goto number;
        case 'x': case 'p': v = va_arg(ap, u32); base = 16; digits = "0123456789abcdef"; goto number;
        case 'X': v = va_arg(ap, u32); base = 16; digits = "0123456789ABCDEF";
        number:
            i = sizeof(buf);
            do { buf[--i] = digits[v % base]; v /= base; } while (v);
            while (prec > (s32) sizeof(buf) - i && i > 1) buf[--i] = '0';
            if (neg) buf[--i] = '-';
            else if (plus) buf[--i] = '+';
            else if (space) buf[--i] = ' ';
            s = buf + i;
            len = sizeof(buf) - i;
            break;
        case 'c': buf[0] = (char) va_arg(ap, s32); len = 1; break;
        case 's':
            s = va_arg(ap, const char *);
            if (!s) s = "(null)";
            while (s[len] && (prec < 0 || len < prec)) len++;
            zero = 0;
            break;
        case '%': buf[0] = '%'; len = 1; break;
        default: buf[0] = c; len = c ? 1 : 0; break;
        }
        if (!left) {
            if (zero && (s[0] == '-' || s[0] == '+' || s[0] == ' ') && len > 0) {
                PUT(*s++);
                len--;
                width--;
            }
            for (i = len; i < width; i++) PUT(zero ? '0' : ' ');
        }
        for (i = 0; i < len; i++) PUT(s[i]);
        if (left) for (i = len; i < width; i++) PUT(' ');
    }
    if (cap > 0) dst[n < cap ? n : cap - 1] = 0;
    return n;
#undef PUT
}

s32 psx_sprintf(char *dst, const char *fmt, ...) {
    va_list ap;
    s32 n;
    va_start(ap, fmt);
    n = fmt_out(dst, 0x7FFFFFFF, fmt, ap);
    va_end(ap);
    return n;
}

s32 psx_printf(const char *fmt, ...) {
    char buf[1024];
    va_list ap;
    s32 n;
    va_start(ap, fmt);
    n = fmt_out(buf, sizeof(buf), fmt, ap);
    va_end(ap);
    port_log_game(buf, n < (s32) sizeof(buf) ? n : (s32) sizeof(buf) - 1);
    return n;
}
