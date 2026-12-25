// Dibujo 2D mínimo sobre el framebuffer: rectángulos y texto con fuente bitmap 8x16.
#pragma once
#include "i18n.h"
#include "platform.h"
#include "font.h"
#include "ttf_font.h"
#include "ar_font.h"
#include <string.h>

static uint32_t *FB = 0;

static inline uint32_t RGB(int r, int g, int b) {
    return 0x80000000u | ((uint32_t)r << 16) | ((uint32_t)g << 8) | (uint32_t)b;
}

// Mezcla a->b, pct = 0..100 de b.
static inline uint32_t mix(uint32_t a, uint32_t b, int pct) {
    int r = (((a >> 16) & 255) * (100 - pct) + ((b >> 16) & 255) * pct) / 100;
    int g = (((a >> 8) & 255) * (100 - pct) + ((b >> 8) & 255) * pct) / 100;
    int bl = ((a & 255) * (100 - pct) + (b & 255) * pct) / 100;
    return RGB(r, g, bl);
}

static int g_clipT = 0, g_clipB = 100000;  // zona vertical de dibujo (scroll suave)

static void gfx_begin() { FB = plat_framebuffer(); }

static void fill(int x, int y, int w, int h, uint32_t c) {
    if (x < 0) { w += x; x = 0; }
    if (y < 0) { h += y; y = 0; }
    if (y < g_clipT) { h -= g_clipT - y; y = g_clipT; }
    if (x + w > SCREEN_W) w = SCREEN_W - x;
    if (y + h > SCREEN_H) h = SCREEN_H - y;
    if (y + h > g_clipB) h = g_clipB - y;
    if (w <= 0 || h <= 0) return;
    for (int yy = y; yy < y + h; yy++) {
        uint32_t *row = FB + (size_t)yy * SCREEN_W + x;
        for (int xx = 0; xx < w; xx++) row[xx] = c;
    }
}

// Degradado vertical a (arriba) -> b (abajo).
static void fill_vgrad(int x, int y, int w, int h, uint32_t a, uint32_t b) {
    for (int i = 0; i < h; i++) fill(x, y + i, w, 1, mix(a, b, h > 1 ? i * 100 / (h - 1) : 0));
}

// ---- Texto con fuentes TrueType pre-rasterizadas (ttf_font.h) ----
// Roles: 1 = Inter (cuerpo), 2 = Plus Jakarta Sans (titulos, pestanas, botones), 3 = JetBrains Mono (cifras).
static int g_trole = 0;  // 0 = automatico (escala >= 3 usa titulos), 1..3 = rol forzado
static const int TF_SIZES[5] = {18, 22, 28, 40, 56};
static inline int tf_size_idx(int scale) { return scale <= 1 ? 0 : scale == 2 ? 2 : scale == 3 ? 3 : 4; }
static inline int tf_role(int scale) { return g_trole ? g_trole - 1 : (scale >= 3 ? 1 : 0); }

// ---------- mezcla rapida ----------
static inline uint32_t blend32(uint32_t d, uint32_t c, uint32_t a) {
    a += a >> 7;
    uint32_t ia = 256 - a;
    uint32_t rb = (((d & 0x00FF00FFu) * ia + (c & 0x00FF00FFu) * a) >> 8) & 0x00FF00FFu;
    uint32_t gg = (((d & 0x0000FF00u) * ia + (c & 0x0000FF00u) * a) >> 8) & 0x0000FF00u;
    return 0x80000000u | rb | gg;
}
static inline void blend_px(int x, int y, uint32_t col, int a) {
    if (x < 0 || x >= SCREEN_W || y < 0 || y >= SCREEN_H || y < g_clipT || y >= g_clipB) return;
    uint32_t *p = FB + (size_t)y * SCREEN_W + x;
    *p = blend32(*p, col, (uint32_t)a);
}

// ---------- arabe: union de letras (formas de presentacion) + orden derecha-izquierda ----------
// join: 0 no une, 1 une solo con la letra anterior (R), 2 une con ambas (D). f = {aislada, final, inicial, media}
struct ArForm { uint16_t cp; uint16_t f[4]; uint8_t join; };
static const ArForm AR_FORMS[] = {
    {0x0621, {0xFE80, 0, 0, 0}, 0}, {0x0622, {0xFE81, 0xFE82, 0, 0}, 1}, {0x0623, {0xFE83, 0xFE84, 0, 0}, 1},
    {0x0624, {0xFE85, 0xFE86, 0, 0}, 1}, {0x0625, {0xFE87, 0xFE88, 0, 0}, 1}, {0x0626, {0xFE89, 0xFE8A, 0xFE8B, 0xFE8C}, 2},
    {0x0627, {0xFE8D, 0xFE8E, 0, 0}, 1}, {0x0628, {0xFE8F, 0xFE90, 0xFE91, 0xFE92}, 2}, {0x0629, {0xFE93, 0xFE94, 0, 0}, 1},
    {0x062A, {0xFE95, 0xFE96, 0xFE97, 0xFE98}, 2}, {0x062B, {0xFE99, 0xFE9A, 0xFE9B, 0xFE9C}, 2}, {0x062C, {0xFE9D, 0xFE9E, 0xFE9F, 0xFEA0}, 2},
    {0x062D, {0xFEA1, 0xFEA2, 0xFEA3, 0xFEA4}, 2}, {0x062E, {0xFEA5, 0xFEA6, 0xFEA7, 0xFEA8}, 2}, {0x062F, {0xFEA9, 0xFEAA, 0, 0}, 1},
    {0x0630, {0xFEAB, 0xFEAC, 0, 0}, 1}, {0x0631, {0xFEAD, 0xFEAE, 0, 0}, 1}, {0x0632, {0xFEAF, 0xFEB0, 0, 0}, 1},
    {0x0633, {0xFEB1, 0xFEB2, 0xFEB3, 0xFEB4}, 2}, {0x0634, {0xFEB5, 0xFEB6, 0xFEB7, 0xFEB8}, 2}, {0x0635, {0xFEB9, 0xFEBA, 0xFEBB, 0xFEBC}, 2},
    {0x0636, {0xFEBD, 0xFEBE, 0xFEBF, 0xFEC0}, 2}, {0x0637, {0xFEC1, 0xFEC2, 0xFEC3, 0xFEC4}, 2}, {0x0638, {0xFEC5, 0xFEC6, 0xFEC7, 0xFEC8}, 2},
    {0x0639, {0xFEC9, 0xFECA, 0xFECB, 0xFECC}, 2}, {0x063A, {0xFECD, 0xFECE, 0xFECF, 0xFED0}, 2}, {0x0641, {0xFED1, 0xFED2, 0xFED3, 0xFED4}, 2},
    {0x0642, {0xFED5, 0xFED6, 0xFED7, 0xFED8}, 2}, {0x0643, {0xFED9, 0xFEDA, 0xFEDB, 0xFEDC}, 2}, {0x0644, {0xFEDD, 0xFEDE, 0xFEDF, 0xFEE0}, 2},
    {0x0645, {0xFEE1, 0xFEE2, 0xFEE3, 0xFEE4}, 2}, {0x0646, {0xFEE5, 0xFEE6, 0xFEE7, 0xFEE8}, 2}, {0x0647, {0xFEE9, 0xFEEA, 0xFEEB, 0xFEEC}, 2},
    {0x0648, {0xFEED, 0xFEEE, 0, 0}, 1}, {0x0649, {0xFEEF, 0xFEF0, 0, 0}, 1}, {0x064A, {0xFEF1, 0xFEF2, 0xFEF3, 0xFEF4}, 2},
};
#define AR_N ((int)(sizeof(AR_FORMS) / sizeof(AR_FORMS[0])))
static const ArForm *ar_form(unsigned cp) {
    if (cp < 0x0621 || cp > 0x064A) return NULL;
    for (int i = 0; i < AR_N; i++) if (AR_FORMS[i].cp == cp) return &AR_FORMS[i];
    return NULL;
}
static inline bool is_ar_cp(unsigned c) { return (c >= 0x0600 && c <= 0x06FF) || (c >= 0xFE70 && c <= 0xFEFF); }

#define TL_MAX 420
struct TLay { unsigned cp[TL_MAX]; int n; bool rtl; };

static int tf_decode(const char *s, unsigned *out, int cap) {
    int n = 0;
    for (const unsigned char *p = (const unsigned char *)s; *p && n < cap; ) {
        unsigned c = *p;
        if (c < 0x80) { out[n++] = c; p++; }
        else if ((c & 0xE0) == 0xC0 && (p[1] & 0xC0) == 0x80) { out[n++] = ((c & 0x1F) << 6) | (p[1] & 0x3F); p += 2; }
        else if ((c & 0xF0) == 0xE0 && (p[1] & 0xC0) == 0x80 && (p[2] & 0xC0) == 0x80) { out[n++] = '?'; p += 3; }
        else if ((c & 0xF8) == 0xF0) { out[n++] = '?'; p += 4; }
        else { out[n++] = '?'; p++; }
    }
    return n;
}

static void tf_layout(const char *s, TLay &L) {
    unsigned in[TL_MAX];
    int n = tf_decode(s, in, TL_MAX - 1);
    bool hasAr = false;
    for (int i = 0; i < n; i++) if (in[i] >= 0x0600 && in[i] <= 0x06FF) { hasAr = true; break; }
    if (!hasAr) { for (int i = 0; i < n; i++) L.cp[i] = in[i]; L.n = n; L.rtl = false; return; }
    // 1) union de letras (orden logico)
    unsigned sh[TL_MAX];
    int m = 0;
    bool prevDual = false;
    for (int i = 0; i < n; i++) {
        unsigned c = in[i];
        if (c >= 0x064B && c <= 0x065F) continue;  // marcas (tashkeel): se ignoran
        const ArForm *f = ar_form(c);
        if (!f) { sh[m++] = c; prevDual = false; continue; }
        int j = i + 1;
        while (j < n && in[j] >= 0x064B && in[j] <= 0x065F) j++;
        const ArForm *nx = j < n ? ar_form(in[j]) : NULL;
        bool nextJ = nx && nx->join >= 1;
        if (c == 0x0644 && j < n && (in[j] == 0x0622 || in[j] == 0x0623 || in[j] == 0x0625 || in[j] == 0x0627)) {  // lam-alef
            unsigned base = in[j] == 0x0622 ? 0xFEF5 : in[j] == 0x0623 ? 0xFEF7 : in[j] == 0x0625 ? 0xFEF9 : 0xFEFB;
            sh[m++] = prevDual ? base + 1 : base;
            prevDual = false;
            i = j;
            continue;
        }
        int idx = 0;
        if (f->join == 2) idx = (prevDual && nextJ) ? 3 : prevDual ? 1 : nextJ ? 2 : 0;
        else if (f->join == 1) idx = prevDual ? 1 : 0;
        unsigned o = f->f[idx];
        sh[m++] = o ? o : f->f[0];
        prevDual = f->join == 2;
    }
    // 2) orden visual: se invierte el orden de los tramos; el arabe se escribe al reves; numeros y latin siguen de izquierda a derecha
    int runStart[TL_MAX], runEnd[TL_MAX];
    bool runLtr[TL_MAX];
    int nr = 0;
    auto alnum = [](unsigned c) { return (c >= '0' && c <= '9') || (c >= 'A' && c <= 'Z') || (c >= 'a' && c <= 'z'); };
    for (int i = 0; i < m; ) {
        int st = i;
        if (alnum(sh[i])) {
            while (i < m && (alnum(sh[i]) || ((sh[i] == '.' || sh[i] == '%' || sh[i] == '/' || sh[i] == '-' || sh[i] == '_' || sh[i] == '+' || sh[i] == ':' || sh[i] == ',') && i + 1 < m && alnum(sh[i + 1])))) i++;
            runStart[nr] = st; runEnd[nr] = i; runLtr[nr++] = true;
        } else {
            while (i < m && !alnum(sh[i])) i++;
            runStart[nr] = st; runEnd[nr] = i; runLtr[nr++] = false;
        }
    }
    int k = 0;
    for (int r = nr - 1; r >= 0; r--) {
        if (runLtr[r]) for (int i = runStart[r]; i < runEnd[r]; i++) L.cp[k++] = sh[i];
        else for (int i = runEnd[r] - 1; i >= runStart[r]; i--) {
            unsigned c = sh[i];
            if (c == '(') c = ')'; else if (c == ')') c = '('; else if (c == '[') c = ']'; else if (c == ']') c = '['; else if (c == '<') c = '>'; else if (c == '>') c = '<';
            L.cp[k++] = c;
        }
    }
    L.n = k;
    L.rtl = true;
}

static inline const TGlyph *tf_glyph(int role, int sidx, unsigned cp, const unsigned char **bits) {
    if (cp >= 32 && cp <= 126) { *bits = TF_BITS; return &TF_FACES[role][sidx].g[cp - 32]; }
    if (cp >= 0x0600) {
        const AFace &af = AR_FACES[role][sidx];
        int lo = 0, hi = af.n - 1;
        while (lo <= hi) {
            int mid = (lo + hi) >> 1;
            if (af.g[mid].cp == cp) { *bits = AR_BITS; return (const TGlyph *)(void *)&af.g[mid].off; }
            if (af.g[mid].cp < cp) lo = mid + 1; else hi = mid - 1;
        }
    }
    *bits = TF_BITS;
    return &TF_FACES[role][sidx].g['?' - 32];
}
// AGlyph y TGlyph comparten el orden de campos tras 'cp': se usa un puntero a 'off' como TGlyph (mismo diseno)

static int tf_adv(int role, int sidx, unsigned cp) { const unsigned char *b; return tf_glyph(role, sidx, cp, &b)->adv16; }
static int tf_measure_cp(const unsigned *cp, int n, int role, int sidx) {
    int a = 0;
    for (int i = 0; i < n; i++) a += tf_adv(role, sidx, cp[i]);
    return (a + 8) >> 4;
}

static int text_wr(const char *s, int role, int sidx) {  // ancho en pixeles
    s = tr(s);
    TLay L;
    tf_layout(s, L);
    return tf_measure_cp(L.cp, L.n, role, sidx);
}
static inline int text_w(const char *s, int scale) { return text_wr(s, tf_role(scale), tf_size_idx(scale)); }

// Dibuja s con la cara (role, sidx), centrada en vertical dentro de una caja de alto boxH.
// maxw > 0: recorta con ".." si no cabe (en arabe se recorta por el principio de la frase).
static void text_px(int x, int y, const char *s, int role, int sidx, int boxH, uint32_t col, int maxw) {
    s = tr(s);
    TLay L;
    tf_layout(s, L);
    const TFace &f = TF_FACES[role][sidx];
    unsigned *cp = L.cp;
    int n = L.n;
    bool cut = false;
    if (maxw > 0 && tf_measure_cp(cp, n, role, sidx) > maxw) {
        cut = true;
        unsigned dd[2] = {'.', '.'};
        int dots = tf_measure_cp(dd, 2, role, sidx);
        while (n > 0 && tf_measure_cp(cp, n, role, sidx) + dots > maxw) { if (L.rtl) { cp++; n--; } else n--; }
    }
    int by = y + (boxH + f.cap) / 2, pen = 0;
    int total = n + (cut ? 2 : 0);
    for (int i = 0; i < total; i++) {
        unsigned ch;
        if (cut && L.rtl) ch = i < 2 ? '.' : cp[i - 2];
        else ch = i < n ? cp[i] : '.';
        const unsigned char *bp;
        const TGlyph *gl = tf_glyph(role, sidx, ch, &bp);
        if (gl->w) {
            const unsigned char *bm = bp + gl->off;
            int gx = x + ((pen + 8) >> 4) + gl->xo, gy = by + gl->yo;
            for (int r = 0; r < gl->h; r++)
                for (int c = 0; c < gl->w; c++) {
                    int a = bm[r * gl->w + c];
                    if (a) blend_px(gx + c, gy + r, col, a);
                }
        }
        pen += gl->adv16;
    }
}

// Misma firma que la antigua fuente bitmap: scale 1..4 elige el tamano; maxChars recorta.
static void text(int x, int y, const char *s, int scale, uint32_t col, int maxChars = 0) {
    s = tr(s);
    text_px(x, y, s, tf_role(scale), tf_size_idx(scale), 16 * scale, col, maxChars > 0 ? maxChars * 8 * scale : 0);
}
static void text_h(int x, int y, const char *s, int scale, uint32_t col, int maxChars = 0) { g_trole = 2; text(x, y, s, scale, col, maxChars); g_trole = 0; }
static void text_m(int x, int y, const char *s, int scale, uint32_t col, int maxChars = 0) { g_trole = 3; text(x, y, s, scale, col, maxChars); g_trole = 0; }
static void text_b(int x, int y, const char *s, int scale, uint32_t col, int maxChars = 0) { g_trole = 1; text(x, y, s, scale, col, maxChars); g_trole = 0; }
static inline int text_wh(const char *s, int scale) { g_trole = 2; int w = text_w(s, scale); g_trole = 0; return w; }
static inline int text_wm(const char *s, int scale) { g_trole = 3; int w = text_w(s, scale); g_trole = 0; return w; }

// Dibuja una imagen cruda (0x80RRGGBB, w x h) escalada a d x d con vecino mas cercano.
static void blit_scaled(int x, int y, int d, const uint32_t *px, int w, int h) {
    for (int dy = 0; dy < d; dy++) {
        int yy = y + dy;
        if (yy < 0 || yy >= SCREEN_H || yy < g_clipT || yy >= g_clipB) continue;
        const uint32_t *src = px + (size_t)(dy * h / d) * w;
        uint32_t *dst = FB + (size_t)yy * SCREEN_W;
        for (int dx = 0; dx < d; dx++) {
            int xx = x + dx;
            if (xx >= 0 && xx < SCREEN_W) dst[xx] = src[dx * w / d];
        }
    }
}

// Imagen cruda w x h escalada a dw x dh (vecino mas cercano).
static void blit_rect(int x, int y, int dw, int dh, const uint32_t *px, int w, int h) {
    for (int dy = 0; dy < dh; dy++) {
        int yy = y + dy;
        if (yy < 0 || yy >= SCREEN_H || yy < g_clipT || yy >= g_clipB) continue;
        const uint32_t *src = px + (size_t)(dy * h / dh) * w;
        uint32_t *dst = FB + (size_t)yy * SCREEN_W;
        for (int dx = 0; dx < dw; dx++) {
            int xx = x + dx;
            if (xx >= 0 && xx < SCREEN_W) dst[xx] = src[dx * w / dw];
        }
    }
}
