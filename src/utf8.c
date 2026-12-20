/* utf8.c -- UTF-8 decoding and display widths */

#include "kilo.h"

/*** UTF-8 ***/

/* Text is kept as raw bytes. The cursor (cx) is a byte offset that always
   sits on the first byte of a character; rx is a byte offset into the
   rendered row (tabs expanded); a "column" is a position on screen, which
   is what wide characters (CJK, emoji) and tabs make differ from both. */

int utf8_is_cont(int c) {
    return ((unsigned char)c & 0xC0) == 0x80;
}

/* Decode the character at s (n bytes available). Returns its length in
   bytes (at least 1) and stores the code point in *cp, or -1 for bytes that
   are not valid UTF-8 (they are then treated as one-byte characters). */
int utf8_decode(const char *s, int n, int *cp) {
    const unsigned char *u = (const unsigned char *)s;
    if (n <= 0) { *cp = -1; return 1; }
    if (u[0] < 0x80) { *cp = u[0]; return 1; }
    int len, min;
    int c;
    if ((u[0] & 0xE0) == 0xC0) { len = 2; c = u[0] & 0x1F; min = 0x80; }
    else if ((u[0] & 0xF0) == 0xE0) { len = 3; c = u[0] & 0x0F; min = 0x800; }
    else if ((u[0] & 0xF8) == 0xF0) { len = 4; c = u[0] & 0x07; min = 0x10000; }
    else { *cp = -1; return 1; }
    if (len > n) { *cp = -1; return 1; }
    for (int i = 1; i < len; i++) {
        if ((u[i] & 0xC0) != 0x80) { *cp = -1; return 1; }
        c = (c << 6) | (u[i] & 0x3F);
    }
    if (c < min || c > 0x10FFFF || (c >= 0xD800 && c <= 0xDFFF)) {
        *cp = -1;
        return 1;
    }
    *cp = c;
    return len;
}

/* Rough East Asian Wide/Fullwidth test, used when the C library cannot
   tell us (for instance when the locale is not UTF-8). */
static int utf8_is_wide(int cp) {
    return (cp >= 0x1100 && cp <= 0x115F) || (cp >= 0x2E80 && cp <= 0x303E) ||
           (cp >= 0x3041 && cp <= 0x33FF) || (cp >= 0x3400 && cp <= 0x4DBF) ||
           (cp >= 0x4E00 && cp <= 0x9FFF) || (cp >= 0xA000 && cp <= 0xA4CF) ||
           (cp >= 0xAC00 && cp <= 0xD7A3) || (cp >= 0xF900 && cp <= 0xFAFF) ||
           (cp >= 0xFE30 && cp <= 0xFE4F) || (cp >= 0xFF00 && cp <= 0xFF60) ||
           (cp >= 0xFFE0 && cp <= 0xFFE6) || (cp >= 0x1F300 && cp <= 0x1F64F) ||
           (cp >= 0x1F900 && cp <= 0x1F9FF) || (cp >= 0x20000 && cp <= 0x3FFFD);
}

/* Is this something we must not send to the terminal as-is? */
int utf8_is_control(int cp) {
    return cp < 0 || cp < 0x20 || cp == 0x7F || (cp >= 0x80 && cp < 0xA0);
}

/* Screen columns taken by a code point. Control characters and invalid
   bytes are drawn as a single inverse-video symbol. */
int utf8_width(int cp) {
    if (utf8_is_control(cp)) return 1;
    if (cp < 0x80) return 1;
    int w = wcwidth((wchar_t)cp);
    if (w >= 0) return w;
    return utf8_is_wide(cp) ? 2 : 1;
}

/* Length of the character starting at chars[at], in bytes. */
int editorCharLen(erow *row, int at) {
    if (at >= row->size) return 1;
    int cp;
    return utf8_decode(&row->chars[at], row->size - at, &cp);
}

/* Start of the character before byte offset `at`. */
int editorPrevCharStart(erow *row, int at) {
    if (at <= 0) return 0;
    int p = at - 1;
    while (p > 0 && utf8_is_cont(row->chars[p]) && at - p < 4) p--;
    /* if what we found does not decode to exactly [p, at), step one byte */
    int cp;
    if (utf8_decode(&row->chars[p], row->size - p, &cp) != at - p) return at - 1;
    return p;
}

/* Move a byte offset back to the start of the character it is inside. */
int editorSnapCx(erow *row, int cx) {
    if (cx > row->size) cx = row->size;
    if (cx <= 0 || cx == row->size) return cx < 0 ? 0 : cx;
    if (!utf8_is_cont(row->chars[cx])) return cx;
    int p = editorPrevCharStart(row, cx);
    int cp;
    int len = utf8_decode(&row->chars[p], row->size - p, &cp);
    return (p + len > cx) ? p : cx;
}

/* Display width of a string, and how many of its bytes fit in maxcols. */
int editorStrWidth(const char *s, int len) {
    int w = 0;
    for (int i = 0; i < len;) {
        int cp;
        int l = utf8_decode(&s[i], len - i, &cp);
        w += utf8_width(cp);
        i += l;
    }
    return w;
}

int editorStrFit(const char *s, int len, int maxcols) {
    int w = 0, i = 0;
    while (i < len) {
        int cp;
        int l = utf8_decode(&s[i], len - i, &cp);
        int cw = utf8_width(cp);
        if (w + cw > maxcols) break;
        w += cw;
        i += l;
    }
    return i;
}

/* Encode a code point as UTF-8 into buf (at least 4 bytes); returns the
   number of bytes. */
int utf8_encode(int cp, char *buf) {
    unsigned char *u = (unsigned char *)buf;
    if (cp < 0x80) { u[0] = cp; return 1; }
    if (cp < 0x800) { u[0] = 0xC0 | (cp >> 6); u[1] = 0x80 | (cp & 0x3F); return 2; }
    if (cp < 0x10000) {
        u[0] = 0xE0 | (cp >> 12); u[1] = 0x80 | ((cp >> 6) & 0x3F);
        u[2] = 0x80 | (cp & 0x3F);
        return 3;
    }
    u[0] = 0xF0 | (cp >> 18); u[1] = 0x80 | ((cp >> 12) & 0x3F);
    u[2] = 0x80 | ((cp >> 6) & 0x3F); u[3] = 0x80 | (cp & 0x3F);
    return 4;
}
