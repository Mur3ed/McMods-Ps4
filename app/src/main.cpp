// McMods: busca y descarga add-ons (.mcpack/.mcaddon/.mcworld).
// Fuentes: catalogo en GitHub (HTTPS, sin PC) o servidor propio en la red local.
#include <stdio.h>
#include <stdlib.h>
#include <stdarg.h>
#include <string.h>
#include <sys/stat.h>
#include <atomic>
#include <thread>
#include <mutex>
#include <ctype.h>

#include "platform.h"
#include "gfx.h"
#include "logo_img.h"
#include "net.h"
#include "install.h"

static void crumb(const char *what);
#define MAX_ITEMS 12000  // capacidad para un catalogo grande (cada Item pesa ~0.9 KB y hay varias copias: ~40 MB)
#define MAX_JSON (10 * 1024 * 1024)  // un catalogo de 12000 packs pesa ~6 MB
#ifndef AUTO_CHECK_MS
#define AUTO_CHECK_MS (10ull * 60ull * 1000ull)  // revisa GitHub solo cada 10 min en la lista
#endif

// Lo define el Makefile con tu repositorio de GitHub; se puede cambiar con /data/mcstore/source.txt
#ifndef APP_VERSION
#define APP_VERSION "1.00"
#endif
#ifndef CATALOG_FALLBACK_URL
#define CATALOG_FALLBACK_URL "https://raw.githubusercontent.com/Y4ll/Store-Mods-Ps4/main/catalog.json"  // catalogo original (McStore, Y4LL): se usa si el principal no responde
#endif
#ifndef CATALOG_URL
#define CATALOG_URL "https://raw.githubusercontent.com/Mur3ed/McMods-Catalog/main/catalog.json"
#endif

static void draw_prefs();
static void input_prefs(uint32_t p);
static void start_search(bool reload);
static void start_search();
static int g_setSec = 0, g_setRow = 0, g_setScroll = 0, g_setConfirm = -1;
static bool g_guideSeen = false, g_guideFirst = false;
static int g_updPopup = 0;                 // 0 nada, 1 "hay version nueva", 2 "PKG descargado"
static bool g_updPopupPending = false;
static char g_updDismissed[32] = "", g_updSummary[200] = "", g_updPath[300] = "";
static void draw_update_popup();
static void input_update_popup(uint32_t p);
static int g_guideBack = 0;
static void draw_guide();
static void input_guide(uint32_t p);
static void draw_about();
static void input_about(uint32_t p);
static uint64_t g_lastCircle = 0;
enum Screen { S_LIST, S_KEYBOARD, S_SETTINGS, S_INSTALL, S_DETAIL, S_FILTER, S_SPLASH, S_HELP, S_PREFS, S_UPLOAD, S_GUIDE, S_ABOUT };
enum Mode { M_GITHUB = 0, M_LAN = 1 };

// Colores
static uint32_t C_BG, C_BG2, C_PANEL, C_SEL, C_TEXT, C_DIM, C_ACCENT, C_ACC2, C_OK, C_ERR, C_BAR;

struct App {
    Screen scr;
    Server srv;
    int mode;
    char catalogUrl[300];
    Item *cat;
    int catN;
    bool catLoaded;
    Item items[MAX_ITEMS];
    int n, sel, top;             // top = primera FILA visible de la cuadricula
    int page, pages, sort;       // pagina actual / total (modo PC) y orden
    int catSel, kcat;            // categoria aplicada / elegida en el teclado (0 = todas)
    char query[40];
    char status[260];
    uint32_t statusCol;
    bool busy;
    uint64_t jobStart;
    // descarga en curso
    char dlName[96];
    long dlDone, dlTotal;
    // teclado
    int kr, kc;
    char kbuf[40];
    // ajustes
    int field;
    Server edit;
    int editMode;
};

static App A;
static char g_updHint[48] = "";   // "Nueva version X (L3)" cuando la app encontro una actualizacion
static bool g_catSilent = false;
static bool g_cacheFirst = true;     // primera carga de la sesion: usar la copia guardada y revisar GitHub en segundo plano
static bool g_refreshSoon = false;
static char g_catNote[100] = "";  // recarga automatica del catalogo (sin ventana, sin molestar)
static bool g_updSilent = false;  // la busqueda de version corre sin ventana (al abrir la app)

// ---------- pantalla "Instalar en Minecraft" ----------
#define MAX_PACKS 120
struct PackRow {
    char file[128];
    long size;
    bool isMcpack, isAddon;
    int addonN;   // .mcaddon: packs que trae
    McPack info;  // .mcpack: su manifest; .mcaddon: resumen (kind PK_BEH = instalable, min_engine mas alta, types = BP+RP)
};
enum Modal { MD_NONE, MD_NOGAME, MD_VERSION, MD_REPLACE, MD_DONE, MD_ERROR, MD_DELETE, MD_DELALL };
struct Inst {
    PackRow *rows;
    int n, sel, top;
    int modal;
    char line[8][220];
    int nlines;
    McTargets tg;
    int consoleVer[3];
    bool haveVer;
    bool installing; bool resumeOk;
};
static Inst I;

static const char *KB_ROWS[4] = {"abcdefghij", "klmnopqrst", "uvwxyz0123", "456789'-_."};

// ---------- miniaturas: un hilo las baja del servidor (/thumb) sin frenar la pantalla ----------
#define MAX_THUMBS 72
#define THUMB_LIST 128   // tamano que se pide para las tarjetas
#define THUMB_BIG 256    // tamano para la pantalla de detalle
struct Thumb { char id[24]; int size; int w, h; uint32_t *px; int stamp; };
struct ThReq { char id[24]; int size; Server srv; bool gh; char url[420]; };
static Thumb g_th[MAX_THUMBS];
static int g_thN = 0, g_thStamp = 0;
static ThReq g_thQ[64];
static int g_thQN = 0;
static int g_thWorkers = 0;  // miniaturas: varios hilos a la vez (con conexiones reutilizadas)
static std::mutex g_thMx;

static Thumb *th_find(const char *id, int size) {
    for (int i = 0; i < g_thN; i++)
        if (g_th[i].size == size && !strcmp(g_th[i].id, id)) return &g_th[i];
    return NULL;
}

static void th_store(const char *id, int size, int w, int h, uint32_t *px) {
    std::lock_guard<std::mutex> lk(g_thMx);
    int slot = g_thN;
    if (g_thN < MAX_THUMBS) g_thN++;
    else {
        slot = 0;
        for (int i = 1; i < g_thN; i++) if (g_th[i].stamp < g_th[slot].stamp) slot = i;
        free(g_th[slot].px);
    }
    Thumb &t = g_th[slot];
    snprintf(t.id, sizeof(t.id), "%s", id);
    t.size = size; t.w = w; t.h = h; t.px = px; t.stamp = ++g_thStamp;
}

static void th_worker() {
    for (;;) {
        ThReq r;
        bool have = false;
        {
            std::lock_guard<std::mutex> lk(g_thMx);
            if (g_thQN > 0) {
                r = g_thQ[0];
                memmove(&g_thQ[0], &g_thQ[1], sizeof(ThReq) * (size_t)(g_thQN - 1));
                g_thQN--;
                have = true;
            }
        }
        if (!have) { plat_sleep_ms(15); continue; }
        char path[80], err[100];
        char enc[48];
        urlenc(r.id, enc, sizeof(enc));
        snprintf(path, sizeof(path), "/thumb/%s?s=%d", enc, r.size);
        char *buf = NULL;
        long len = 0;
        uint32_t *px = NULL;
        int w = 0, h = 0;
        if (r.gh) {  // catalogo de GitHub: archivo .t96 = 96x96 RGB565 sin cabecera
            // cache en disco: la segunda vez la miniatura sale al instante y sin red
            char cp[300], sid[64];
            { size_t k = 0; for (const char *q = r.id; *q && k + 1 < sizeof(sid); q++) sid[k++] = (isalnum((unsigned char)*q) || *q == '_') ? *q : '_'; sid[k] = 0; }
            snprintf(cp, sizeof(cp), "%s/thumbs/%s.t96", plat_data_dir(), sid);
            int st = -1;
            bool fromDisk = false;
            if (FILE *cf = fopen(cp, "rb")) {
                buf = (char *)malloc(30001);
                if (buf) { len = (long)fread(buf, 1, 30000, cf); if (len == 96 * 96 * 2 || len == 160 * 90 * 2) { st = 200; fromDisk = true; } else { free(buf); buf = NULL; len = 0; } }
                fclose(cf);
            }
            if (!fromDisk) st = fetch(r.url, &buf, &len, 30000, NULL, NULL, NULL, err, sizeof(err));
            if (!fromDisk && st == 200 && (len == 96 * 96 * 2 || len == 160 * 90 * 2)) {
                char td[300];
                snprintf(td, sizeof(td), "%s/thumbs", plat_data_dir());
                mkdir(td, 0777);
                if (FILE *wf = fopen(cp, "wb")) { fwrite(buf, 1, (size_t)len, wf); fclose(wf); }
            }
            int tw = len == 96 * 96 * 2 ? 96 : (len == 160 * 90 * 2 ? 160 : 0), th = len == 96 * 96 * 2 ? 96 : 90;
            if (st == 200 && tw) {
                px = (uint32_t *)malloc((size_t)tw * th * 4);
                if (px) {
                    for (int i = 0; i < tw * th; i++) {
                        unsigned v = (unsigned char)buf[i * 2] | ((unsigned char)buf[i * 2 + 1] << 8);
                        int r5 = (v >> 11) & 31, g6 = (v >> 5) & 63, b5 = v & 31;
                        px[i] = RGB((r5 << 3) | (r5 >> 2), (g6 << 2) | (g6 >> 4), (b5 << 3) | (b5 >> 2));
                    }
                    w = tw; h = th;
                }
            }
        } else if (http_get(r.srv, path, &buf, &len, 8 + 256 * 256 * 4, NULL, NULL, NULL, err, sizeof(err)) == 200 &&
            len >= 8 && !memcmp(buf, "MCT1", 4)) {
            w = (unsigned char)buf[4] | ((unsigned char)buf[5] << 8);
            h = (unsigned char)buf[6] | ((unsigned char)buf[7] << 8);
            if (w > 0 && h > 0 && w <= 256 && h <= 256 && len == 8 + (long)w * h * 4) {
                px = (uint32_t *)malloc((size_t)w * h * 4);
                if (px) memcpy(px, buf + 8, (size_t)w * h * 4);
            }
        }
        free(buf);
        th_store(r.id, r.size, px ? w : 0, px ? h : 0, px);  // px NULL = no hay imagen (no se vuelve a pedir)
    }
}

static void th_request(const char *id, int size, const char *url = NULL) {
    std::lock_guard<std::mutex> lk(g_thMx);
    if (th_find(id, size)) return;
    for (int i = 0; i < g_thQN; i++)
        if (g_thQ[i].size == size && !strcmp(g_thQ[i].id, id)) return;
    if (g_thQN >= 64) return;
    snprintf(g_thQ[g_thQN].id, sizeof(g_thQ[g_thQN].id), "%s", id);
    g_thQ[g_thQN].size = size;
    g_thQ[g_thQN].srv = A.srv;
    g_thQ[g_thQN].gh = url != NULL;
    snprintf(g_thQ[g_thQN].url, sizeof(g_thQ[g_thQN].url), "%s", url ? url : "");
    g_thQN++;
    if (g_thWorkers < 3) {
        g_thWorkers++;
        try { std::thread(th_worker).detach(); } catch (...) { g_thWorkers--; }
    }
}

static void th_clear_queue() {
    std::lock_guard<std::mutex> lk(g_thMx);
    g_thQN = 0;
}

// Dibuja la miniatura (de d x d) si ya llego; si no, un recuadro de color con la inicial. Devuelve true si hay imagen.
static bool draw_thumb(int x, int y, int d, const Item &it, int want) {
    bool drawn = false;
    bool gh = A.mode == M_GITHUB && it.img[0];       // miniatura del catalogo de GitHub (una sola medida)
    bool lan = A.mode == M_LAN && it.th;
    const char *key = gh ? it.img : it.id;
    if (gh) want = THUMB_LIST;
    if (gh || lan) {
        std::lock_guard<std::mutex> lk(g_thMx);
        Thumb *t = th_find(key, want);
        if (!t || !t->px) t = th_find(key, THUMB_LIST);  // mientras llega la grande, se usa la chica
        if (t && t->px) { t->stamp = ++g_thStamp; blit_scaled(x, y, d, t->px, t->w, t->h); drawn = true; }
    }
    if (!drawn) {
        unsigned hsh = 7;
        for (const char *c = it.name; *c; c++) hsh = hsh * 31 + (unsigned char)*c;
        fill(x, y, d, d, RGB(40 + hsh % 40, 60 + (hsh >> 8) % 50, 50 + (hsh >> 16) % 50));
        char ch[2] = {it.name[0] >= 'a' && it.name[0] <= 'z' ? (char)(it.name[0] - 32) : (it.name[0] ? it.name[0] : '?'), 0};
        int sc = d >= 200 ? 12 : 6;
        text(x + (d - 8 * sc) / 2, y + (d - 16 * sc) / 2, ch, sc, C_DIM);
        if (gh || lan) {
            bool asked;
            { std::lock_guard<std::mutex> lk(g_thMx); asked = th_find(key, want) != NULL; }
            if (!asked) {
                if (gh) {
                    char rel[48], url[420];
                    snprintf(rel, sizeof(rel), "thumbs/%s.t96", it.img);
                    resolve_url(A.catalogUrl, rel, url, sizeof(url));
                    th_request(key, want, url);
                } else th_request(key, want);
            }
        }
    } else if (want == THUMB_BIG && lan) {
        bool have;
        { std::lock_guard<std::mutex> lk(g_thMx); Thumb *t = th_find(it.id, THUMB_BIG); have = t && t->px; }
        if (!have) th_request(it.id, THUMB_BIG);
    }
    return drawn;
}

// ---------- categorias (las pide la app al servidor; 0 = todas) ----------
#define MAX_CATS 12
struct Cat { char id[12]; char name[32]; };
static Cat g_cats[MAX_CATS];
static int g_catN = 0;
static bool g_catsTried = false;

// ---------- pantalla de detalle ----------
#define DLINES 120
#define DCOLS 62
#define DVIS 5
static Item g_det;                 // el add-on abierto
static char g_dVer[64];
static char g_dl[DLINES][96];      // descripcion ya partida en lineas
static int g_dN = 0, g_dTop = 0;

static void wrap_desc(const char *s, int cols) {
    g_dN = 0;
    g_dTop = 0;
    char line[100], word[100];
    int ll = 0, wl = 0;
    auto flush = [&]() {
        if (g_dN < DLINES) { line[ll] = 0; snprintf(g_dl[g_dN], sizeof(g_dl[0]), "%s", line); }
        g_dN++;
        ll = 0;
    };
    auto endword = [&]() {
        if (!wl) return;
        if (ll && ll + 1 + wl > cols) flush();
        if (ll) line[ll++] = ' ';
        memcpy(line + ll, word, (size_t)wl);
        ll += wl;
        wl = 0;
    };
    for (const char *p = s; *p; p++) {
        if (*p == '\n') { endword(); flush(); }
        else if (*p == ' ') endword();
        else {
            if (wl >= cols) endword();
            word[wl++] = *p;
        }
    }
    endword();
    if (ll) flush();
    if (g_dN > DLINES) g_dN = DLINES;
}

// ---------- utilidades ----------

static void mkdir_p(const char *dir) {
    char tmp[256];
    snprintf(tmp, sizeof(tmp), "%s", dir);
    for (char *p = tmp + 1; *p; p++) {
        if (*p == '/') { *p = 0; mkdir(tmp, 0777); *p = '/'; }
    }
    mkdir(tmp, 0777);
}

#include <stdarg.h>
#ifndef FEEDBACK_URL
#define FEEDBACK_URL "https://formsubmit.co/ajax/zinoughz22@gmail.com"  // el correo del desarrollador recibe los comentarios y los informes
#endif
#ifndef APP_RELEASE_API
#define APP_RELEASE_API "https://api.github.com/repos/Mur3ed/McMods-Ps4/releases/latest"
#endif
#ifndef APP_PKG_LATEST_URL
#define APP_PKG_LATEST_URL "https://github.com/Mur3ed/McMods-Ps4/releases/latest/download/McMods.pkg"
#endif
static int *g_themePtr = NULL;  // se enlaza con g_theme al arrancar (solo para el informe)
// ---- registro de eventos (ultimas 48 lineas) ----
static char g_log[48][180];
static int g_logHead = 0, g_logCount = 0;
static std::mutex g_logMx;
static void app_log(const char *fmt, ...) __attribute__((format(printf, 1, 2)));
static void app_log(const char *fmt, ...) {
    char line[160];
    va_list ap;
    va_start(ap, fmt);
    vsnprintf(line, sizeof(line), fmt, ap);
    va_end(ap);
    std::lock_guard<std::mutex> lk(g_logMx);
    snprintf(g_log[g_logHead], sizeof(g_log[0]), "[%lus] %s", (unsigned long)(plat_ms() / 1000), line);
    g_logHead = (g_logHead + 1) % 48;
    if (g_logCount < 48) g_logCount++;
}
// ---- informes de fallos y comentarios (se envian por correo a traves de un formulario web) ----
static bool g_autoReport = true;
static std::atomic<bool> g_repBusy(false);
static bool g_repPending = false, g_repResultShow = false, g_repResultOk = false;
static char g_repReason[200] = "", g_repLastReason[200] = "", g_repResult[200] = "";
static int g_repSent = 0;
static uint64_t g_repLast = 0;
static void report_candidate(const char *txt) {
    if (!g_autoReport || !txt || !txt[0]) return;
    if (!strncmp(txt, "Could not send", 14) || !strncmp(txt, "Press ", 6) || !strncmp(txt, "Pulsa ", 6) || strstr(txt, "again") || !strncmp(txt, "Cancel", 6) || !strncmp(txt, "No results", 10)) return;  // avisos, no fallos
    if (!strcmp(txt, g_repLastReason)) return;
    snprintf(g_repReason, sizeof(g_repReason), "%s", txt);
    g_repPending = true;
}
static void json_esc(const char *s, char *o, size_t cap) {
    size_t w = 0;
    for (; *s && w + 8 < cap; s++) {
        unsigned char c = (unsigned char)*s;
        if (c == '"' || c == '\\') { o[w++] = '\\'; o[w++] = (char)c; }
        else if (c == '\n') { o[w++] = '\\'; o[w++] = 'n'; }
        else if (c == '\r' || c == '\t') o[w++] = ' ';
        else if (c >= 32) o[w++] = (char)c;
    }
    o[w] = 0;
}
#ifndef FEEDBACK_CONFIG_URL
#define FEEDBACK_CONFIG_URL "https://raw.githubusercontent.com/Mur3ed/McMods-Ps4/main/feedback.json"
#endif
// Envia el JSON probando, en orden: (1) la direccion publicada en feedback.json del repo (por ejemplo un Google Apps Script
// que manda el correo desde tu Gmail) y (2) FormSubmit. Devuelve true si alguno lo acepta; si no, why explica el motivo.
static bool send_json_chain(const char *js, char *why, size_t whycap) {
    char eps[2][420];
    int ne = 0;
    {
        char *cfg = NULL, e[120] = "";
        long cl = 0;
        if (fetch(FEEDBACK_CONFIG_URL, &cfg, &cl, 4000, NULL, NULL, NULL, e, sizeof(e)) == 200 && cfg) {
            const char *u = strstr(cfg, "\"url\"");
            if (u && (u = strchr(u + 5, ':')) && (u = strchr(u, '"'))) {
                u++;
                const char *q = strchr(u, '"');
                if (q && q - u > 12 && q - u < 400 && !strncmp(u, "https://", 8)) { memcpy(eps[ne], u, (size_t)(q - u)); eps[ne][q - u] = 0; ne++; }
            }
        }
        free(cfg);
    }
    snprintf(eps[ne++], sizeof(eps[0]), "%s", FEEDBACK_URL);
    why[0] = 0;
    for (int i = 0; i < ne; i++) {
        char resp[700] = "", err[200] = "";
        int rc = plat_https_post(eps[i], "application/json", js, (long)strlen(js), resp, sizeof(resp), err, sizeof(err));
        bool script = strstr(eps[i], "script.google.com") != NULL;
        bool bad = strstr(resp, "\"success\":\"false\"") || strstr(resp, "\"success\": false") || strstr(resp, "\"success\":false") || strstr(resp, "\"success\": \"false\"");
        bool ok = (rc >= 200 && rc < 300 && !bad) || (script && rc >= 300 && rc < 400);  // Apps Script contesta con una redireccion
        app_log("send via %s -> %d %s", script ? "script" : "formsubmit", rc, ok ? "ok" : (err[0] ? err : resp));
        if (ok) return true;
        if (strstr(resp, "Activation") || strstr(resp, "activation")) snprintf(why, whycap, "FormSubmit is waiting for activation: open the e-mail it sent to the developer address and click the link");
        else if (const char *mm = strstr(resp, "\"message\"")) {
            mm = strchr(mm + 9, ':');
            if (mm && (mm = strchr(mm, '"'))) { mm++; size_t k = 0; char t[130]; while (*mm && *mm != '"' && k + 1 < sizeof(t)) t[k++] = *mm++; t[k] = 0; snprintf(why, whycap, "%s", t); }
        } else if (rc > 0) snprintf(why, whycap, "the server answered %d", rc);
        else snprintf(why, whycap, "%s", err);
    }
    return false;
}
static void outbox_path(char *p, size_t cap) { snprintf(p, cap, "%s/outbox.json", plat_data_dir()); }

struct RepJob { char kind[32]; char msg[460]; bool manual; };
static void report_thread(RepJob *rj) {
    char *txt = (char *)malloc(9000), *esc = (char *)malloc(10000), *js = (char *)malloc(10600);
    if (txt && esc && js) {
        int w = snprintf(txt, 9000, "Type: %s\nApp: McMods %s\nLanguage: %d  Theme: %d  Source: %s  Jailbreak: %d\nCatalog: %d add-ons  (%s)\nUptime: %lu s\n\nMessage:\n%s\n\nRecent log:\n",
                         rj->kind, APP_VERSION, g_lang, g_themePtr ? *g_themePtr : -1, A.mode == M_GITHUB ? "online" : "pc-server", plat_jb_status(), A.catN, A.catalogUrl, (unsigned long)(plat_ms() / 1000), rj->msg);
        {
            std::lock_guard<std::mutex> lk(g_logMx);
            for (int i = 0; i < g_logCount && w < 8700; i++) {
                int idx = (g_logHead - g_logCount + i + 96) % 48;
                w += snprintf(txt + w, 9000 - (size_t)w, "%s\n", g_log[idx]);
            }
        }
        json_esc(txt, esc, 10000);
        snprintf(js, 10600, "{\"_subject\":\"McMods %s - v%s\",\"_template\":\"table\",\"_captcha\":\"false\",\"type\":\"%s\",\"version\":\"%s\",\"report\":\"%s\"}", rj->kind, APP_VERSION, rj->kind, APP_VERSION, esc);
        char why[220] = "";
        bool ok = send_json_chain(js, why, sizeof(why));
        if (!ok) {  // se guarda para reintentarlo la proxima vez que se abra la app
            char op[300];
            outbox_path(op, sizeof(op));
            if (FILE *of = fopen(op, "wb")) { fputs(js, of); fclose(of); }
        }
        if (rj->manual) {
            if (ok) snprintf(g_repResult, sizeof(g_repResult), "Feedback sent. Thank you!");
            else snprintf(g_repResult, sizeof(g_repResult), "Could not send: %.120s. Saved: it is retried when the app opens.", why);
            g_repResultOk = ok;
            g_repResultShow = true;
        }
    }
    free(txt); free(esc); free(js);
    delete rj;
    g_repBusy = false;
}
static void outbox_thread() {
    char op[300];
    outbox_path(op, sizeof(op));
    if (FILE *f = fopen(op, "rb")) {
        char *js = (char *)malloc(11000);
        if (js) {
            size_t n = fread(js, 1, 10990, f);
            js[n] = 0;
            fclose(f);
            char why[220];
            if (n > 20 && send_json_chain(js, why, sizeof(why))) remove(op);
            free(js);
        } else fclose(f);
    }
    g_repBusy = false;
}
static bool report_send(const char *kind, const char *msg, bool manual) {
    bool exp = false;
    if (!g_repBusy.compare_exchange_strong(exp, true)) return false;
    RepJob *rj = new RepJob();
    snprintf(rj->kind, sizeof(rj->kind), "%s", kind);
    snprintf(rj->msg, sizeof(rj->msg), "%s", msg);
    rj->manual = manual;
    try { std::thread(report_thread, rj).detach(); } catch (...) { delete rj; g_repBusy = false; return false; }
    return true;
}
static void set_status(uint32_t col, const char *fmt, ...) __attribute__((format(printf, 2, 3)));
static void set_status(uint32_t col, const char *fmt, ...) {
    va_list ap;
    va_start(ap, fmt);
    vsnprintf(A.status, sizeof(A.status), fmt, ap);
    va_end(ap);
    A.statusCol = col;
    app_log("%c %s", col == C_ERR ? 'E' : 'I', tr_en(A.status));
    if (col == C_ERR) report_candidate(A.status);
}

static void fmt_size(long b, char *out, size_t cap) {
    if (b <= 0) snprintf(out, cap, "?");
    else if (b < 1024) snprintf(out, cap, "%ld B", b);
    else if (b < 1024 * 1024) snprintf(out, cap, "%.1f KB", b / 1024.0);
    else snprintf(out, cap, "%.1f MB", b / 1048576.0);
}

// ---------- configuración ----------

static void config_path(char *out, size_t cap) { snprintf(out, cap, "%s/config.txt", plat_data_dir()); }

static bool config_load() {
    char p[300];
    config_path(p, sizeof(p));
    FILE *f = fopen(p, "r");
    if (!f) return false;
    int a, b, c, d, port, mode = 0;
    int k = fscanf(f, "%d.%d.%d.%d:%d %d", &a, &b, &c, &d, &port, &mode);
    fclose(f);
    if (k < 5) return false;
    A.srv.ip[0] = a; A.srv.ip[1] = b; A.srv.ip[2] = c; A.srv.ip[3] = d; A.srv.port = port;
    A.mode = (k >= 6 && mode == M_LAN) ? M_LAN : M_GITHUB;
    return true;
}

static void config_save() {
    char p[300];
    mkdir_p(plat_data_dir());
    config_path(p, sizeof(p));
    FILE *f = fopen(p, "w");
    if (!f) { set_status(C_ERR, "No se pudo guardar la configuracion en %s", p); return; }
    fprintf(f, "%d.%d.%d.%d:%d\n%d\n", A.srv.ip[0], A.srv.ip[1], A.srv.ip[2], A.srv.ip[3], A.srv.port, A.mode);
    fclose(f);
}

// Catalogo: el del Makefile, o el de /data/mcstore/source.txt (primera linea) si existe.
static void source_load() {
    snprintf(A.catalogUrl, sizeof(A.catalogUrl), "%s", CATALOG_URL);
    char p[300];
    snprintf(p, sizeof(p), "%s/source.txt", plat_data_dir());
    FILE *f = fopen(p, "r");
    if (!f) return;
    char line[300];
    if (fgets(line, sizeof(line), f)) {
        size_t l = strlen(line);
        while (l && (line[l - 1] == '\n' || line[l - 1] == '\r' || line[l - 1] == ' ')) line[--l] = 0;
        if (!strncmp(line, "http", 4)) snprintf(A.catalogUrl, sizeof(A.catalogUrl), "%s", line);
    }
    fclose(f);
}

// ---------- dibujo ----------

// ---------- filtros (tipo / version de Minecraft) y tema de color ----------
static int g_fType = 0;       // 0 todos, 1 texturas, 2 addons, 3 otros
static char g_fVer[12] = "";  // "" = todas las versiones; si no, grupo "1.21"
static int g_theme = 0;       // indice en THEMES
static int g_fSort = 0;       // orden en modo GitHub
static int g_fSet = 0;        // 0 todos, 1 favoritos, 2 descargados
static bool g_autoInst = false;  // bajar e instalar en un paso
static int g_fRow = 0;        // fila elegida en el menu de filtros
static char g_verList[40][12];  // grupos de version que existen en el catalogo, de la mas nueva a la mas vieja
static int g_verN = 0;
static const char *TYPE_LABEL[4] = {"Todos", "Texturas", "Addons", "Otros"};
static const char *GSORT_LABEL[5] = {"Popular", "Mas descargados", "Recien actualizado", "Nombre A-Z", "Mas pesados"};
static const char *SET_LABEL[5] = {"Todos", "Solo favoritos", "Solo descargados", "Novedades (lo ultimo)", "Populares (mas bajados)"};
#define SECTION_MAX 60   // cuantos packs muestran Novedades y Populares
static int g_sortEff = 0;
static void install_rescan();
static void install_begin(bool, bool);
#define NTHEMES 8
struct ThemeDef { const char *name; int bg[3], bg2[3], panel[3], sel[3], text[3], dim[3], acc[3], acc2[3], bar[3]; int pat; };  // pat: 0 liso, 1 gotico, 2 y2k, 3 drip, 4 tablero
static const ThemeDef THEMES[NTHEMES] = {
    {"Aqua", {18, 42, 74}, {44, 104, 138}, {30, 76, 110}, {74, 140, 190}, {246, 250, 254}, {178, 200, 216}, {96, 178, 238}, {138, 230, 210}, {104, 148, 178}, 8},
    {"Esmeralda", {8, 20, 15}, {14, 38, 29}, {20, 44, 35}, {30, 98, 68}, {236, 248, 240}, {130, 172, 152}, {64, 224, 150}, {250, 214, 90}, {42, 78, 63}},
    {"Amatista", {14, 8, 26}, {34, 14, 58}, {36, 21, 64}, {100, 46, 176}, {246, 238, 255}, {162, 142, 198}, {192, 124, 255}, {255, 124, 204}, {68, 46, 114}},
    {"Oro negro", {8, 8, 8}, {26, 21, 10}, {30, 26, 18}, {96, 74, 14}, {250, 244, 226}, {172, 162, 132}, {255, 200, 40}, {255, 238, 154}, {76, 66, 34}},
    {"Overworld", {24, 48, 40}, {60, 110, 90}, {34, 70, 60}, {70, 130, 100}, {246, 250, 252}, {196, 218, 204}, {120, 212, 140}, {150, 224, 255}, {96, 140, 118}, 10},
    {"Nether", {40, 14, 16}, {110, 40, 36}, {70, 26, 28}, {140, 60, 50}, {255, 244, 236}, {226, 188, 170}, {255, 150, 80}, {255, 204, 112}, {150, 90, 76}, 11},
    {"Aether", {30, 60, 90}, {130, 170, 200}, {60, 100, 140}, {110, 160, 210}, {252, 254, 255}, {206, 226, 242}, {255, 214, 120}, {150, 232, 255}, {130, 170, 200}, 12},
    {"End", {18, 12, 36}, {60, 40, 100}, {40, 28, 70}, {90, 64, 150}, {246, 242, 255}, {200, 188, 232}, {190, 150, 255}, {120, 224, 232}, {110, 90, 160}, 13},
};
#define C3(a) RGB((a)[0], (a)[1], (a)[2])

static void apply_theme(int t) {
    g_theme = t < 0 || t >= NTHEMES ? 0 : t;
    const ThemeDef &d = THEMES[g_theme];
    C_BG = C3(d.bg); C_BG2 = C3(d.bg2); C_PANEL = C3(d.panel); C_SEL = C3(d.sel);
    C_TEXT = C3(d.text); C_DIM = C3(d.dim); C_ACCENT = C3(d.acc); C_ACC2 = C3(d.acc2);
    C_BAR = C3(d.bar); C_OK = C3(d.acc2); C_ERR = RGB(255, 100, 90);
}

// ---------- fondos con dibujo (gotico, y2k, drip, tablero): se pintan una vez por tema y se copian en cada cuadro ----------
static uint32_t *g_bg = NULL;
static int g_bgTheme = -1;
static unsigned g_rs = 1;
static unsigned rnd() { g_rs = g_rs * 1664525u + 1013904223u; return g_rs >> 8; }
static int isqrt_i(int v) { int r = 0; while ((r + 1) * (r + 1) <= v) r++; return r; }
static void fcircle(int cx, int cy, int r, uint32_t c) {
    for (int dy = -r; dy <= r; dy++) { int dx = isqrt_i(r * r - dy * dy); fill(cx - dx, cy + dy, dx * 2 + 1, 1, c); }
}
static void ring(int cx, int cy, int r, int th, uint32_t c) {
    for (int dy = -r; dy <= r; dy++) {
        int o = isqrt_i(r * r - dy * dy);
        int ri = r - th, in = (dy > -ri && dy < ri) ? isqrt_i(ri * ri - dy * dy) : -1;
        if (in < 0) fill(cx - o, cy + dy, o * 2 + 1, 1, c);
        else { fill(cx - o, cy + dy, o - in, 1, c); fill(cx + in + 1, cy + dy, o - in, 1, c); }
    }
}
static void sparkle(int cx, int cy, int r, uint32_t c) {
    for (int k = 0; k <= r; k++) {
        int w = (r - k) / 4 + 1;
        fill(cx - k, cy - w / 2, 1, w, c); fill(cx + k, cy - w / 2, 1, w, c);
        fill(cx - w / 2, cy - k, w, 1, c); fill(cx - w / 2, cy + k, w, 1, c);
    }
}
static void gothic_arch(int cx, int yb, int w, uint32_t c) {  // arco apuntado: ancho w, arranca en yb
    int hw = w / 2, apex = yb - (w * 866) / 1000;
    for (int y = apex; y <= yb; y++) {
        int dy = yb - y, s = isqrt_i(w * w - dy * dy);
        fill(cx + hw - s, y, 3, 1, c);
        fill(cx - hw + s - 2, y, 3, 1, c);
    }
    fill(cx - hw, yb, 3, 150, c);
    fill(cx + hw - 2, yb, 3, 150, c);
}
#include "anim.h"
static int g_glassPct = 60;   // opacidad del cristal (20..100, 60 = normal)
static int g_badges = 1;      // insignias de version / descargado en las tarjetas
static bool g_animBg = true;  // fondo animado (se puede quitar en Preferencias)

// ---------- temas de VIDEO: fotogramas RGB565 640x360 (Media/bg_*.bin) ampliados x3; un hilo los prepara aparte ----------
#ifndef APP0_DIR
#define APP0_DIR "/app0"
#endif
static const char *VID_FILE[4] = {"bg_overworld.bin", "bg_nether.bin", "bg_aether.bin", "bg_end.bin"};
static int g_vfd = -1, g_vN = 0, g_vFps = 10;
static char g_vErr[140] = "";  // si el video no carga, se muestra en pantalla (diagnostico)
static uint32_t *g_vFront = NULL, *g_vBack = NULL;
static uint16_t *g_vRaw = NULL;
static std::mutex g_vMx;
static std::thread g_vThr;
static std::atomic<bool> g_vRun(false);
static bool g_vActive = false;

static void vid_expand(const uint16_t *src, uint32_t *dst) {
    for (int y = 0; y < 360; y++) {
        uint32_t *d = dst + (size_t)(y * 3) * SCREEN_W;
        const uint16_t *s = src + y * 640;
        for (int x = 0; x < 640; x++) {
            uint32_t v = s[x];
            uint32_t r = (v >> 11) & 31, g = (v >> 5) & 63, b = v & 31;
            uint32_t c = 0x80000000u | (((r << 3) | (r >> 2)) << 16) | (((g << 2) | (g >> 4)) << 8) | ((b << 3) | (b >> 2));
            d[x * 3] = c; d[x * 3 + 1] = c; d[x * 3 + 2] = c;
        }
        memcpy(d + SCREEN_W, d, (size_t)SCREEN_W * 4);
        memcpy(d + 2 * SCREEN_W, d, (size_t)SCREEN_W * 4);
    }
}
static void vid_worker() {
    const long fb = 640L * 360 * 2;
    int last = -1;
    while (g_vRun.load()) {
        int idx = g_animBg ? (int)((plat_ms() * (uint64_t)g_vFps / 1000) % (uint64_t)g_vN) : 0;
        if (idx != last) {
            if (plat_ro_pread(g_vfd, g_vRaw, fb, 16 + (long)idx * fb) == fb) {
                vid_expand(g_vRaw, g_vBack);
                std::lock_guard<std::mutex> lk(g_vMx);
                uint32_t *t = g_vFront; g_vFront = g_vBack; g_vBack = t;
            }
            last = idx;
        }
        plat_sleep_ms(5);
    }
}
static void vid_close() {
    if (g_vRun.load()) { g_vRun = false; if (g_vThr.joinable()) g_vThr.join(); }
    g_vfd = -1;  // el descriptor lo mantiene la plataforma abierto (se abre antes del jailbreak)
    g_vActive = false;
}
static bool vid_open(int k) {
    vid_close();
    g_vErr[0] = 0;
    g_vfd = plat_media_fd(k);
    if (g_vfd < 0) { snprintf(g_vErr, sizeof(g_vErr), "Video theme: cannot open %s (error %08X)", VID_FILE[k], (unsigned)g_vfd); g_vfd = -1; return false; }
    unsigned char h[16];
    if (plat_ro_pread(g_vfd, h, 16, 0) != 16 || memcmp(h, "MCBG", 4)) { snprintf(g_vErr, sizeof(g_vErr), "Video theme: bad file %s", VID_FILE[k]); vid_close(); return false; }
    int w = h[4] | (h[5] << 8), hh = h[6] | (h[7] << 8);
    g_vN = h[8] | (h[9] << 8); g_vFps = h[10] | (h[11] << 8);
    if (w != 640 || hh != 360 || g_vN < 2 || g_vFps < 1) { snprintf(g_vErr, sizeof(g_vErr), "Video theme: unsupported file %s", VID_FILE[k]); vid_close(); return false; }
    if (!g_vRaw) g_vRaw = (uint16_t *)malloc((size_t)640 * 360 * 2);
    if (!g_vFront) g_vFront = (uint32_t *)malloc((size_t)SCREEN_W * SCREEN_H * 4);
    if (!g_vBack) g_vBack = (uint32_t *)malloc((size_t)SCREEN_W * SCREEN_H * 4);
    if (!g_vRaw || !g_vFront || !g_vBack) { snprintf(g_vErr, sizeof(g_vErr), "Video theme: not enough memory"); vid_close(); return false; }
    const long fb = 640L * 360 * 2;
    if (plat_ro_pread(g_vfd, g_vRaw, fb, 16) != fb) { snprintf(g_vErr, sizeof(g_vErr), "Video theme: cannot read %s", VID_FILE[k]); vid_close(); return false; }
    vid_expand(g_vRaw, g_vFront);  // primer fotograma ya listo
    static bool atexitSet = false;
    if (!atexitSet) { atexitSet = true; atexit(vid_close); }
    g_vRun = true;
    g_vThr = std::thread(vid_worker);
    g_vActive = true;
    return true;
}

static void build_bg() {
    if (!g_bg) g_bg = (uint32_t *)malloc((size_t)SCREEN_W * SCREEN_H * 4);
    if (!g_bg) { g_bgTheme = g_theme; return; }
    uint32_t *save = FB;
    FB = g_bg;
    fill_vgrad(0, 0, SCREEN_W, SCREEN_H, C_BG, C_BG2);
    int pat = THEMES[g_theme].pat;
    g_rs = 12345;
    if (pat >= 10 && pat <= 13) {  // video: primer fotograma (el resto lo pone vid_tick)
        if (vid_open(pat - 10)) { FB = save; g_bgTheme = g_theme; return; }
    } else { vid_close(); g_vErr[0] = 0; }
    if (pat >= 5 && pat <= 7) {  // llamas / vaporwave / bloques: cuadro quieto (con animacion se pinta aparte en cada cuadro)
        anim_draw(pat, 0, true);
    } else if (pat == 8) {  // Aqua: degradado diagonal azul-turquesa con luces suaves (calculado pixel a pixel una sola vez)
        int r0 = (C_BG >> 16) & 255, g0 = (C_BG >> 8) & 255, b0 = C_BG & 255;
        int r1 = (C_BG2 >> 16) & 255, g1 = (C_BG2 >> 8) & 255, b1 = C_BG2 & 255;
        for (int y = 0; y < SCREEN_H; y++) {
            for (int x = 0; x < SCREEN_W; x++) {
                float t = (x * 0.42f + y * 0.58f) / (SCREEN_W * 0.42f + SCREEN_H * 0.58f);
                float dx1 = (x - 1560) / 760.0f, dy1 = (y - 90) / 560.0f, d1 = 1.0f - (dx1 * dx1 + dy1 * dy1);
                float dx2 = (x - 260) / 700.0f, dy2 = (y - 980) / 520.0f, d2 = 1.0f - (dx2 * dx2 + dy2 * dy2);
                float l1 = d1 > 0 ? d1 * d1 * 0.30f : 0, l2 = d2 > 0 ? d2 * d2 * 0.22f : 0;
                int r = (int)(r0 + (r1 - r0) * t + 120 * l1 + 60 * l2);
                int g = (int)(g0 + (g1 - g0) * t + 150 * l1 + 40 * l2);
                int b = (int)(b0 + (b1 - b0) * t + 170 * l1 + 150 * l2);
                FB[(size_t)y * SCREEN_W + x] = 0x80000000u | ((uint32_t)(r > 255 ? 255 : r) << 16) | ((uint32_t)(g > 255 ? 255 : g) << 8) | (uint32_t)(b > 255 ? 255 : b);
            }
        }
    } else if (pat == 1) {  // gotico: ventanas de arco apuntado en ladrillo + rosetones
        uint32_t c1 = mix(C_BG2, C_ACCENT, 40), c2 = mix(C_BG2, C_ACCENT, 24);
        for (int j = -1; j < 6; j++)
            for (int i = -1; i < 14; i++) {
                int cx = i * 170 + ((j & 1) ? 85 : 0), yb = j * 230 + 150;
                gothic_arch(cx, yb, 120, c1);
                gothic_arch(cx, yb + 14, 84, c2);
                ring(cx, yb - 36, 15, 3, c1);
                fill(cx - 1, yb - 90, 3, 38, c2);
            }
    } else if (pat == 2) {  // y2k: rejilla, burbujas y destellos
        uint32_t g = mix(C_BG2, C_ACC2, 12);
        for (int x = 0; x < SCREEN_W; x += 60) fill(x, 0, 2, SCREEN_H, g);
        for (int y = 0; y < SCREEN_H; y += 60) fill(0, y, SCREEN_W, 2, g);
        for (int i = 0; i < 9; i++) ring(rnd() % SCREEN_W, rnd() % SCREEN_H, 30 + rnd() % 70, 3, mix(C_BG2, C_ACC2, 26));
        for (int i = 0; i < 46; i++) {
            int r = 8 + rnd() % 18;
            sparkle(rnd() % SCREEN_W, rnd() % SCREEN_H, r, (i & 1) ? mix(C_BG2, C_TEXT, 70) : mix(C_BG2, C_ACC2, 75));
        }
    } else if (pat == 3) {  // drip: baba que cuelga de la cabecera + manchas
        uint32_t col = mix(C_ACCENT, C_BG, 52), hi = mix(col, C_TEXT, 30);
        for (int i = 0; i < 16; i++) fcircle(rnd() % SCREEN_W, 200 + rnd() % 760, 6 + rnd() % 26, mix(C_BG2, C_ACCENT, 9));
        fill(0, 90, SCREEN_W, 10, col);
        for (int x = 4; x < SCREEN_W - 20;) {
            int w = 10 + rnd() % 18, len = 12 + rnd() % 44;
            fill(x, 100, w, len, col);
            fcircle(x + w / 2, 100 + len, w / 2 + 2, col);
            fill(x + 3, 100, 3, len - 4, hi);
            x += w + 14 + rnd() % 56;
        }
        for (int i = 0; i < 40; i++) fcircle(rnd() % SCREEN_W, 150 + rnd() % 800, 2 + rnd() % 4, mix(C_BG2, C_ACCENT, 22));
    } else if (pat == 4) {  // tablero punk
        uint32_t c = mix(C_BG, C_ACCENT, 15);
        for (int y = 0; y < SCREEN_H; y += 54)
            for (int x = 0; x < SCREEN_W; x += 54)
                if (((x / 54) + (y / 54)) & 1) fill(x, y, 54, 54, c);
    }
    FB = save;
    g_bgTheme = g_theme;
}

#include "filters.h"

static void ui_path(char *out, size_t cap) { snprintf(out, cap, "%s/ui.txt", plat_data_dir()); }

static void ui_save() {
    char p[300];
    ui_path(p, sizeof(p));
    FILE *f = fopen(p, "w");
    if (!f) return;
    fprintf(f, "%d %s %d %d %d\n", g_fType, g_fVer[0] ? g_fVer : "-", g_theme, g_fSort, g_fSet);
    fclose(f);
}

static void ui_load() {
    char p[300], v[16] = "-";
    int t = 0, th = 0, so = 0, st = 0;
    ui_path(p, sizeof(p));
    FILE *f = fopen(p, "r");
    if (f) {
        int nf = fscanf(f, "%d %15s %d %d %d", &t, v, &th, &so, &st);
        if (nf >= 2) {
            if (nf >= 5) { g_fSort = so < 0 || so > 4 ? 0 : so; g_fSet = st < 0 || st > 4 ? 0 : st; }
            g_fType = t < 0 || t > 3 ? 0 : t;
            snprintf(g_fVer, sizeof(g_fVer), "%s", v[0] == '-' ? "" : v);
        }
        fclose(f);
    }
    apply_theme(th);
}

// Rectangulo redondeado con degradado vertical (c1 arriba, c2 abajo).
static void rrect(int x, int y, int w, int h, int r, uint32_t c1, uint32_t c2) {
    if (r * 2 > h) r = h / 2;
    if (r * 2 > w) r = w / 2;
    for (int i = 0; i < h; i++) {
        int inset = 0, dy = 0;
        if (i < r) dy = r - i; else if (i >= h - r) dy = i - (h - r) + 1;
        if (dy > 0) inset = r - isqrt_i(r * r - dy * dy);
        fill(x + inset, y + i, w - 2 * inset, 1, mix(c1, c2, h > 1 ? i * 100 / (h - 1) : 0));
    }
}
// ---- translucidos (cristal) ----
static inline void rr_span(int w, int h, int r, int i, int &x0, int &x1) {
    if (r * 2 > h) r = h / 2;
    if (r * 2 > w) r = w / 2;
    int inset = 0, dy = 0;
    if (i < r) dy = r - i; else if (i >= h - r) dy = i - (h - r) + 1;
    if (dy > 0) inset = r - isqrt_i(r * r - dy * dy);
    x0 = inset; x1 = w - inset;
}
static void blend_span(int x, int y, int w, uint32_t col, int a) {
    if (w <= 0 || y < 0 || y >= SCREEN_H || y < g_clipT || y >= g_clipB) return;
    int x0 = x < 0 ? 0 : x, x1 = x + w > SCREEN_W ? SCREEN_W : x + w;
    if (x1 <= x0) return;
    uint32_t *p = FB + (size_t)y * SCREEN_W + x0;
    uint32_t aa = (uint32_t)a + ((uint32_t)a >> 7), ia = 256 - aa;
    uint32_t crb = (col & 0x00FF00FFu) * aa, cg = (col & 0x0000FF00u) * aa;
    for (int k = x0; k < x1; k++, p++) {
        uint32_t d = *p;
        uint32_t rb = (((d & 0x00FF00FFu) * ia + crb) >> 8) & 0x00FF00FFu;
        uint32_t gg = (((d & 0x0000FF00u) * ia + cg) >> 8) & 0x0000FF00u;
        *p = 0x80000000u | rb | gg;
    }
}
static void rrect_a(int x, int y, int w, int h, int r, uint32_t col, int a) {
    for (int i = 0; i < h; i++) { int x0, x1; rr_span(w, h, r, i, x0, x1); blend_span(x + x0, y + i, x1 - x0, col, a); }
}
static void ring_a(int x, int y, int w, int h, int r, int t, uint32_t col, int a) {
    for (int i = 0; i < h; i++) {
        int ox0, ox1; rr_span(w, h, r, i, ox0, ox1);
        int j = i - t;
        if (j >= 0 && j < h - 2 * t) {
            int ix0, ix1; rr_span(w - 2 * t, h - 2 * t, r > t ? r - t : 1, j, ix0, ix1);
            blend_span(x + ox0, y + i, t + ix0 - ox0, col, a);
            blend_span(x + t + ix1, y + i, ox1 - (t + ix1), col, a);
        } else blend_span(x + ox0, y + i, ox1 - ox0, col, a);
    }
}
static void glass_a(int x, int y, int w, int h, int r, int fillA, int edgeA) {
    fillA = fillA * g_glassPct / 60; if (fillA > 235) fillA = 235;
    edgeA = edgeA * (g_glassPct + 60) / 120; if (edgeA > 255) edgeA = 255;
    rrect_a(x, y, w, h, r, C_TEXT, fillA);
    ring_a(x, y, w, h, r, 2, C_TEXT, edgeA);
}
// Superficie "cristal": relleno blanco translucido + borde fino (los porcentajes antiguos se convierten a opacidad).
static void glass(int x, int y, int w, int h, int r, int fillPct, int edgePct) { glass_a(x, y, w, h, r, fillPct * 62 / 100 + 6, edgePct * 5 + 10); }

// Bloque de hierba isometrico (logo)
// Bloque de hierba isometrico (logo): se dibuja una vez en un sprite y luego solo se copia.
struct CubeSpr { int R, w, h; uint32_t *px; };
static CubeSpr g_cubeSpr[3];
static void cube_build(CubeSpr &s, int R) {
    float dx = R * 0.866f, hy = R * 0.5f;
    s.R = R; s.w = (int)(2 * dx) + 2; s.h = 2 * R + 1;
    s.px = (uint32_t *)calloc((size_t)s.w * s.h, 4);
    if (!s.px) return;
    int cx = s.w / 2, cy = R;
    for (int y = 0; y < s.h; y++) {
        for (int x = 0; x < s.w; x++) {
            float fx = (float)(x - cx);
            uint32_t c = 0; bool in = false;
            float ax = fx < 0 ? -fx : fx;
            float ry = (float)(y - (cy - hy)); if (ry < 0) ry = -ry;
            if (ax / dx + ry / hy <= 1.0f) { in = true; unsigned h = ((unsigned)(x / 4) * 73856093u) ^ ((unsigned)(y / 4) * 19349663u); int n = (int)(h % 24); c = RGB(86 + n, 176 + n / 2, 72 + n / 3); }
            else if (fx < 0 && fx >= -dx) {
                float yt = cy - hy + (x - (cx - dx)) * (hy / dx);
                if (y >= yt && y <= yt + R) { in = true; float v = (y - yt) / R; unsigned h = ((unsigned)(x / 5) * 83492791u) ^ ((unsigned)(y / 5) * 19349663u); int n = (int)(h % 20);
                    c = v < 0.26f ? RGB(70 + n / 2, 140 + n / 2, 60) : RGB(140 + n, 98 + n / 2, 66 + n / 3); }
            } else if (fx >= 0 && fx <= dx) {
                float yt = cy - fx * (hy / dx);
                if (y >= yt && y <= yt + R) { in = true; float v = (y - yt) / R; unsigned h = ((unsigned)(x / 5) * 83492791u) ^ ((unsigned)(y / 5) * 19349663u); int n = (int)(h % 20);
                    c = v < 0.26f ? RGB(54 + n / 2, 116 + n / 2, 50) : RGB(112 + n, 76 + n / 2, 52 + n / 3); }
            }
            if (in) s.px[y * s.w + x] = c;
        }
    }
}
static void draw_logo_cube(int cx, int cy, int R) {
    CubeSpr *s = NULL;
    for (int i = 0; i < 3 && !s; i++) if (g_cubeSpr[i].px && g_cubeSpr[i].R == R) s = &g_cubeSpr[i];
    for (int i = 0; i < 3 && !s; i++) if (!g_cubeSpr[i].px) { cube_build(g_cubeSpr[i], R); s = &g_cubeSpr[i]; }
    if (!s || !s->px) return;
    int ox = cx - s->w / 2, oy = cy - s->R;
    for (int y = 0; y < s->h; y++) {
        int yy = oy + y;
        if (yy < 0 || yy >= SCREEN_H || yy < g_clipT || yy >= g_clipB) continue;
        for (int x = 0; x < s->w; x++) {
            uint32_t c = s->px[y * s->w + x];
            int xx = ox + x;
            if (c && xx >= 0 && xx < SCREEN_W) FB[(size_t)yy * SCREEN_W + xx] = c;
        }
    }
}

static const char *g_hdrRight = NULL;  // texto alternativo de la pastilla de arriba a la derecha

static void draw_sprite(int x, int y, const uint32_t *px, int w, int h) {
    for (int j = 0; j < h; j++) {
        int yy = y + j;
        if (yy < 0 || yy >= SCREEN_H || yy < g_clipT || yy >= g_clipB) continue;
        uint32_t *row = FB + (size_t)yy * SCREEN_W;
        for (int i = 0; i < w; i++) {
            uint32_t c = px[j * w + i];
            uint32_t a = c >> 24;
            int xx = x + i;
            if (!a || xx < 0 || xx >= SCREEN_W) continue;
            row[xx] = a == 255 ? (0x80000000u | (c & 0xFFFFFF)) : blend32(row[xx], c & 0xFFFFFF, a);
        }
    }
}

static void draw_header(const char *title) {
    title = tr_en(title);
    draw_sprite(80, 56, LOGO_S, LOGO_S_W, LOGO_S_H);  // logo MCMODS
    const char *sec = strstr(title, " - ");
    sec = sec ? sec + 3 : title;
    int x = 80 + LOGO_S_W + 26;
    if (strcmp(sec, "McMods")) {
        fill(x, 66, 3, 40, mix(C_TEXT, C_DIM, 60));
        text_h(x + 28, 62, sec, 3, C_TEXT, 30);
    }
    char s[240];
    if (g_hdrRight) snprintf(s, sizeof(s), "%s", g_hdrRight);
    else if (g_updHint[0]) snprintf(s, sizeof(s), "%s", g_updHint);
    else if (A.mode == M_GITHUB) snprintf(s, sizeof(s), "Online catalog");
    else snprintf(s, sizeof(s), "PC %d.%d.%d.%d:%d", A.srv.ip[0], A.srv.ip[1], A.srv.ip[2], A.srv.ip[3], A.srv.port);
    int w = text_wr(s, 0, 1) + 52;
    glass_a(SCREEN_W - 80 - w, 70, w, 48, 24, g_updHint[0] && !g_hdrRight ? 60 : 26, g_updHint[0] && !g_hdrRight ? 120 : 70);
    text_px(SCREEN_W - 80 - w + 26, 70, s, 0, 1, 48, C_TEXT, 0);
}

// Glifos de los botones del mando (X, circulo, cuadrado, triangulo)
static void pad_glyph(int cx, int cy, int kind, uint32_t col) {
    if (kind == 0) {
        for (int i = -8; i <= 8; i++) { fill(cx + i - 1, cy + i - 1, 3, 3, col); fill(cx - i - 1, cy + i - 1, 3, 3, col); }
    } else if (kind == 1) {
        ring_a(cx - 10, cy - 10, 20, 20, 10, 3, col, 255);
    } else if (kind == 2) {
        for (int k = 0; k < 3; k++) { fill(cx - 9, cy - 9 + k, 18, 1, col); fill(cx - 9, cy + 8 - k, 18, 1, col); fill(cx - 9 + k, cy - 9, 1, 18, col); fill(cx + 8 - k, cy - 9, 1, 18, col); }
    } else {
        for (int i = 0; i < 18; i++) {
            int half = i / 2 + 1;
            fill(cx - half, cy - 10 + i, 2 * half, 1, col);
        }
        for (int i = 5; i < 15; i++) {
            int half = (i - 5) / 2;
            if (half > 0) fill(cx - half, cy - 10 + i, 2 * half, 1, mix(C_BG2, C_BG, 30));
        }
    }
}

static int g_listFooter = 0;  // 0 barra inferior, 1 pastilla + estado abajo (lista), 2 pastilla + estado arriba a la derecha (detalle)  // la lista usa pastilla flotante; el resto de pantallas, barra inferior

// Dibuja (o mide) la hilera "X: abrir | L1/R1: categoria"; devuelve la x final.
static int footer_run(const char *hints, int x, int y, bool draw) {
    const char *p = hints;
    while (*p) {
        const char *e = strstr(p, " | ");
        int len = e ? (int)(e - p) : (int)strlen(p);
        char seg[96];
        snprintf(seg, sizeof(seg), "%.*s", len < 95 ? len : 95, p);
        char *c = strchr(seg, ':');
        if (c) {
            *c = 0;
            const char *lab = c + 1;
            while (*lab == ' ') lab++;
            int kind = !strcmp(seg, "X") ? 0 : (!strcmp(seg, "Circ") || !strcmp(seg, "O")) ? 1 : (!strcmp(seg, "Cuad") || !strcmp(seg, "Sq")) ? 2 : !strcmp(seg, "Tri") ? 3 : -1;
            if (kind >= 0) {
                if (draw) {
                    uint32_t gc = kind == 0 ? RGB(150, 190, 255) : kind == 1 ? RGB(255, 150, 160) : kind == 2 ? RGB(240, 170, 226) : RGB(150, 232, 186);
                    pad_glyph(x + 17, y + 17, kind, gc);
                }
                x += 42;
            } else {
                char *sl = strchr(seg, '/');
                char k1[40], k2[40];
                k2[0] = 0;
                if (sl) { *sl = 0; snprintf(k1, sizeof(k1), "%s", seg); snprintf(k2, sizeof(k2), "%s", sl + 1); } else snprintf(k1, sizeof(k1), "%s", seg);
                for (int q = 0; q < (k2[0] ? 2 : 1); q++) {
                    const char *k = q ? k2 : k1;
                    int tw = text_wr(k, 2, 0), kw = tw + 22;
                    if (kw < 40) kw = 40;
                    if (draw) {
                        rrect(x, y + 1, kw, 32, 10, RGB(232, 240, 248), RGB(200, 216, 232));
                        text_px(x + (kw - tw) / 2, y + 1, k, 2, 0, 32, RGB(44, 72, 104), 0);
                    }
                    x += kw;
                    if (q == 0 && k2[0]) { if (draw) text_px(x + 8, y, "/", 0, 1, 34, C_DIM, 0); x += 26; }
                }
                x += 4;
            }
            x += 8;
            if (draw) text_px(x, y, lab, 0, 1, 34, C_TEXT, 0);
            x += text_wr(lab, 0, 1);
        } else {
            if (draw) text_px(x, y, seg, 0, 1, 34, C_DIM, 0);
            x += text_wr(seg, 0, 1);
        }
        x += 34;
        if (!e) break;
        p = e + 3;
    }
    return x - 34;
}

// Pie: estado + barra de botones
static void draw_footer(const char *hints0) {
    char hbuf[400];
    snprintf(hbuf, sizeof(hbuf), "%s", tr(hints0));
    int total = footer_run(hbuf, 0, 0, false);
    if (g_listFooter) {
        if (g_listFooter == 1) text(80, SCREEN_H - 198, A.status, 2, A.statusCol, 100);
        else { const char *st = tr(A.status); int sw = text_wr(st, 0, 1); if (sw > 700) sw = 700; text_px(SCREEN_W - 80 - sw, 20, st, 0, 1, 40, A.statusCol, 700); }
        int w = total + 64;
        if (w > SCREEN_W - 80) w = SCREEN_W - 80;
        int x0 = (SCREEN_W - w) / 2;
        glass_a(x0, SCREEN_H - 118, w, 66, 33, 30, 78);
        footer_run(hbuf, x0 + 32, SCREEN_H - 118 + 16, true);
    } else {
        for (int yy = SCREEN_H - 120; yy < SCREEN_H; yy++) blend_span(0, yy, SCREEN_W, RGB(8, 24, 44), 170);
        text(40, SCREEN_H - 112, A.status, 2, A.statusCol, 115);
        footer_run(hbuf, 40, SCREEN_H - 60, true);
    }
}

#define ROW_H 46
#define LIST_Y 190
#define LIST_ROWS 15

static bool g_updCheck = false;  // true mientras se busca una version nueva de la app
static int g_busyKind = 0;        // tipo del trabajo de red en curso (4 = detalle: no tapa la pantalla)

#define GRID_COLS 2
#define GRID_ROWS 3
#define CARD_W 610
#define CARD_H 190
#define CARD_GAP 22
#define GRID_X0 80
#define GRID_Y 240
#define PREV_X 1346
#define PREV_W 494

static const char *SORT_KEY[5] = {"popular", "downloads", "updated", "new", "name"};
static const char *SORT_LABEL[5] = {"Popular", "Mas bajado", "Actualizado", "Nuevo", "Nombre"};

static void fmt_count(long n, char *out, size_t cap) {
    if (n < 1000) snprintf(out, cap, "%ld", n);
    else if (n < 1000000) snprintf(out, cap, "%.1fK", n / 1000.0);
    else snprintf(out, cap, "%.1fM", n / 1000000.0);
}

static bool quiet_job() { return g_busyKind == 4 || g_busyKind == 5 || (g_busyKind == 3 && g_updSilent) || (g_busyKind == 1 && g_catSilent); }

static void draw_busy() {
    if (quiet_job()) return;
    if (A.busy) {
        int w = 1300, h = 240, x = (SCREEN_W - w) / 2, y = (SCREEN_H - h) / 2;
        rrect(x - 2, y - 2, w + 4, h + 4, 26, C_BAR, C_BAR);
        rrect(x, y, w, h, 24, mix(C_PANEL, C_TEXT, 6), C_PANEL);
        unsigned long secs = (unsigned long)((plat_ms() - A.jobStart) / 1000);
        char s[160];
        if (A.dlName[0]) {
            text(x + 40, y + 30, "Descargando", 2, C_ACCENT);
            text(x + 40, y + 70, A.dlName, 2, C_TEXT, 70);
            int bx = x + 40, by = y + 120, bw = w - 80, bh = 30;
            rrect(bx, by, bw, bh, 15, C_BG, C_BG);
            if (A.dlTotal > 0) { int fw = (int)((long long)bw * A.dlDone / A.dlTotal); if (fw > 30) rrect(bx, by, fw, bh, 15, C_ACC2, C_ACCENT); }
            char a1[24], b1[24];
            fmt_size(A.dlDone, a1, sizeof(a1));
            fmt_size(A.dlTotal, b1, sizeof(b1));
            snprintf(s, sizeof(s), "%s / %s   %lus   (Circulo: cancelar)", a1, b1, secs);
            text(bx, by + 50, s, 2, C_DIM);
        } else {
            if (A.mode == M_GITHUB) {
                text(x + 40, y + 30, g_updCheck ? "Buscando actualizacion de McStore..." : "Cargando catalogo...", 2, C_ACCENT);
                snprintf(s, sizeof(s), "Conectando con GitHub   %lus", secs);
            } else {
                text(x + 40, y + 30, "Buscando...", 2, C_ACCENT);
                snprintf(s, sizeof(s), "Conectando con %d.%d.%d.%d:%d   %lus", A.srv.ip[0], A.srv.ip[1], A.srv.ip[2], A.srv.ip[3], A.srv.port, secs);
            }
            text(x + 40, y + 80, s, 2, C_TEXT);
            text(x + 40, y + 130, "Circulo: cancelar", 2, C_DIM);
            if (secs >= 6)
                text(x + 40, y + 175, A.mode == M_GITHUB ? "Tarda mucho: revisa tu conexion a internet." : "Tarda mucho: revisa la IP (cancela y pulsa Triangulo).", 2, C_ERR, 70);
        }
    }
}

static void draw_heart(int x, int y, int sc, uint32_t c) {
    static const unsigned char H[8] = {0x66, 0xFF, 0xFF, 0xFF, 0x7E, 0x3C, 0x18, 0x00};
    for (int r = 0; r < 8; r++)
        for (int b = 0; b < 8; b++)
            if (H[r] & (0x80 >> b)) fill(x + b * sc, y + r * sc, sc, sc, c);
}

// Nombre para mostrar en la tarjeta: sin etiquetas cortas tipo [Add-on] ni espacios dobles.
static void clean_name(const char *in, char *out, size_t cap) {
    size_t o = 0;
    for (const char *p = in; *p && o + 1 < cap; p++) {
        if (*p == '[' || *p == '(') {
            const char *e = strchr(p, *p == '[' ? ']' : ')');
            if (e && e - p <= 14) { p = e; continue; }
        }
        if (*p == ' ' && (o == 0 || out[o - 1] == ' ')) continue;
        out[o++] = *p;
    }
    while (o > 0 && (out[o - 1] == ' ' || out[o - 1] == '-')) o--;
    out[o] = 0;
    if (!out[0]) snprintf(out, cap, "%s", in);
}

// Texto en varias lineas (por palabras). Devuelve cuantas lineas dibujo; la ultima se recorta con ".." si sobra texto.
// Con draw=false solo cuenta las lineas.
static int wrap_text(int x, int y, const char *s, int role, int sidx, int lineH, uint32_t col, int maxw, int maxLines, bool draw = true, bool alignRight = false) {
    s = tr(s);
    char buf[1500];
    snprintf(buf, sizeof(buf), "%s", s);
    char line[800];
    line[0] = 0;
    int lines = 0;
    char *save = NULL;
    for (char *w = strtok_r(buf, " \n", &save); w; w = strtok_r(NULL, " \n", &save)) {
        char trial[800];
        snprintf(trial, sizeof(trial), "%s%s%s", line, line[0] ? " " : "", w);
        if (line[0] && text_wr(trial, role, sidx) > maxw) {
            if (lines + 1 >= maxLines) {
                char rest[800];
                snprintf(rest, sizeof(rest), "%s %s", line, w);
                if (draw) text_px(alignRight ? x + maxw - text_wr(rest, role, sidx) : x, y + lines * lineH, rest, role, sidx, lineH, col, maxw);
                return lines + 1;
            }
            if (draw) text_px(alignRight ? x + maxw - text_wr(line, role, sidx) : x, y + lines * lineH, line, role, sidx, lineH, col, maxw);
            lines++;
            snprintf(line, sizeof(line), "%s", w);
        } else snprintf(line, sizeof(line), "%s", trial);
    }
    if (line[0] && lines < maxLines) { if (draw) text_px(alignRight ? x + maxw - text_wr(line, role, sidx) : x, y + lines * lineH, line, role, sidx, lineH, col, maxw); lines++; }
    return lines;
}

static float g_scrollF = 0, g_hx = 0, g_hy = 0;  // scroll y resaltado, ambos con suavizado por tiempo
static uint64_t g_lastMs = 0;

static void dot(int x, int y, uint32_t c) { fcircle(x, y, 3, c); }

// Fondo de una tarjeta (cristal translucido)
static void draw_card_bg(int x, int y) { glass_a(x, y, CARD_W, CARD_H, 26, 30, 56); }

// Contenido de una tarjeta: miniatura con insignias, titulo, autor y cifras.
static void draw_card_content(int idx, int x, int y, bool sel) {
    const Item &it = A.items[idx];
    int ts = 128, tx0 = x + 22, ty0 = y + (CARD_H - ts) / 2;
    rrect(tx0 - 4, ty0 - 4, ts + 8, ts + 8, 16, RGB(12, 28, 48), RGB(12, 28, 48));
    draw_thumb(tx0, ty0, ts, it, THUMB_LIST);
    if (it.ver[0] && g_badges) {  // version de Minecraft: insignia verde abajo a la izquierda
        char vb[9];
        snprintf(vb, sizeof(vb), "%.7s", it.ver);
        int vw = text_wr(vb, 2, 0) + 16;
        rrect(tx0 + 6, ty0 + ts - 32, vw, 26, 9, RGB(200, 244, 208), RGB(168, 228, 182));
        text_px(tx0 + 14, ty0 + ts - 32, vb, 2, 0, 26, RGB(24, 84, 48), 0);
    }
    if (it.have && g_badges) {  // descargado: "OK" arriba a la derecha
        rrect(tx0 + ts - 46, ty0 + 6, 40, 26, 9, RGB(200, 244, 208), RGB(168, 228, 182));
        text_px(tx0 + ts - 40, ty0 + 6, "OK", 2, 0, 26, RGB(24, 84, 48), 0);
    }
    int tx = x + 22 + ts + 26, maxw = CARD_W - (tx - x) - 24;
    char nm[160];
    clean_name(it.name, nm, sizeof(nm));
    int tl = wrap_text(0, 0, nm, 1, 2, 34, C_TEXT, maxw, 2, false);
    int blockH = tl * 34 + 6 + 30 + 4 + 30;
    int ty = y + (CARD_H - blockH) / 2;
    wrap_text(tx, ty, nm, 1, 2, 34, C_TEXT, maxw, 2);
    ty += tl * 34 + 6;
    if (it.author[0]) { char by[100]; snprintf(by, sizeof(by), "by %s", it.author); text_px(tx, ty, by, 0, 1, 30, mix(C_TEXT, C_DIM, 45), maxw); }
    else text_px(tx, ty, it.summary, 0, 1, 30, mix(C_TEXT, C_DIM, 45), maxw);
    ty += 34;
    char a1[24], b1[24], info[64];
    fmt_count(it.dl, a1, sizeof(a1));
    fmt_size(it.size, b1, sizeof(b1));
    uint32_t mc = mix(C_TEXT, C_DIM, 30);
    int ix = tx;
    if (it.dl > 0) {
        snprintf(info, sizeof(info), "%s downloads", a1);
        text_px(ix, ty, info, 2, 1, 30, mc, 0);
        ix += text_wr(info, 2, 1) + 16;
        dot(ix, ty + 15, mc);
        ix += 16;
    }
    text_px(ix, ty, b1, 2, 1, 30, mc, 0);
    int rx = x + CARD_W - 26;
    if (it.fav) { draw_heart(rx - 10, y + 30, 3, RGB(255, 140, 160)); rx -= 34; }
    if (it.flag) {
        const char *tg = it.flag == 1 ? "NEW" : (A.mode == M_LAN ? "UPDATE" : "UPDATED");
        int tw = text_wr(tg, 2, 0) + 18;
        rrect(rx - tw, y + 20, tw, 28, 10, it.flag == 1 ? RGB(150, 236, 200) : RGB(160, 206, 255), it.flag == 1 ? RGB(120, 214, 176) : RGB(130, 184, 244));
        text_px(rx - tw + 9, y + 20, tg, 2, 0, 28, RGB(16, 50, 70), 0);
    }
    (void)sel;
}

// Panel de vista previa del elemento seleccionado (derecha).
static void draw_preview() {
    int px = PREV_X, py = GRID_Y, pw = PREV_W, ph = GRID_ROWS * CARD_H + (GRID_ROWS - 1) * CARD_GAP;
    glass_a(px, py, pw, ph, 30, 30, 56);
    if (A.n <= 0) return;
    const Item &it = A.items[A.sel];
    int x = px + 24, w = pw - 48, y = py + 22;
    rrect(x, y, w, 256, 22, RGB(14, 32, 54), RGB(14, 32, 54));
    draw_thumb(x + (w - 256) / 2, y, 256, it, THUMB_LIST);
    y += 256 + 16;
    char nm[160];
    clean_name(it.name, nm, sizeof(nm));
    int n = wrap_text(x, y, nm, 1, 2, 36, C_TEXT, w, 2);
    y += n * 36 + 2;
    char vb[16], tmp[100];
    snprintf(vb, sizeof(vb), "v%.8s", it.ver[0] ? it.ver : "-");
    int ax = x;
    if (it.author[0]) { snprintf(tmp, sizeof(tmp), "by %s", it.author); text_px(ax, y, tmp, 0, 1, 30, mix(C_TEXT, C_DIM, 40), w - 120); ax += text_wr(tmp, 0, 1) + 14; if (ax > x + w - 110) ax = x + w - 110; dot(ax, y + 15, C_DIM); ax += 14; }
    text_px(ax, y, vb, 2, 1, 30, mix(C_TEXT, C_DIM, 40), 0);
    y += 34;
    char a1[24], b1[24], info[80];
    fmt_count(it.dl, a1, sizeof(a1));
    fmt_size(it.size, b1, sizeof(b1));
    int ix = x;
    if (it.dl > 0) { snprintf(info, sizeof(info), "%s Downloads", a1); text_px(ix, y, info, 2, 0, 28, C_DIM, 0); ix += text_wr(info, 2, 0) + 14; dot(ix, y + 14, C_DIM); ix += 14; }
    snprintf(info, sizeof(info), "%s size", b1);
    text_px(ix, y, info, 2, 0, 28, C_DIM, 0);
    y += 40;
    int btnH = 58, btnY = py + ph - 22 - btnH;
    if (it.summary[0]) {
        int room = (btnY - 14 - y) / 31;
        if (room > 0) wrap_text(x, y, it.summary, 0, 1, 31, RGB(228, 238, 246), w, room > 4 ? 4 : room);
    }
    rrect(x, btnY, w, btnH, 20, RGB(104, 168, 224), RGB(70, 132, 196));
    const char *bt = it.have ? "Press [X] to open" : "Press [X] to download";
    int bw = text_wr(bt, 1, 1);
    text_px(x + (w - bw) / 2, btnY, bt, 1, 1, btnH, C_TEXT, 0);
}

// Pantalla de detalle: foto grande, datos y descripcion con scroll.
// Fondo difuso con los colores de la imagen del pack (se calcula una vez por pack)
static uint32_t *g_detBg = NULL;
static char g_detBgKey[24] = "";
static bool detail_bg_ready(const Item &it) {
    if (!it.img[0]) return false;
    if (g_detBg && !strcmp(g_detBgKey, it.img)) return true;
    const int GW = 6, GH = 4;
    float cr[GH][GW][3];
    {
        std::lock_guard<std::mutex> lk(g_thMx);
        Thumb *t = th_find(it.img, THUMB_LIST);
        if (!t || !t->px || t->w < GW || t->h < GH) return false;
        for (int gy = 0; gy < GH; gy++)
            for (int gx = 0; gx < GW; gx++) {
                int x0 = gx * t->w / GW, x1 = (gx + 1) * t->w / GW, y0 = gy * t->h / GH, y1 = (gy + 1) * t->h / GH;
                long sr = 0, sg = 0, sb = 0, n = 0;
                for (int y = y0; y < y1; y++) for (int x = x0; x < x1; x++) { uint32_t p = t->px[y * t->w + x]; sr += (p >> 16) & 255; sg += (p >> 8) & 255; sb += p & 255; n++; }
                if (!n) n = 1;
                cr[gy][gx][0] = (float)sr / n; cr[gy][gx][1] = (float)sg / n; cr[gy][gx][2] = (float)sb / n;
            }
    }
    if (!g_detBg) g_detBg = (uint32_t *)malloc((size_t)SCREEN_W * SCREEN_H * 4);
    if (!g_detBg) return false;
    for (int y = 0; y < SCREEN_H; y++) {
        float fy = (y + 0.5f) / SCREEN_H * GH - 0.5f;
        if (fy < 0) fy = 0;
        if (fy > GH - 1) fy = GH - 1;
        int y0 = (int)fy, y1 = y0 + 1 < GH ? y0 + 1 : y0;
        float wy = fy - y0;
        for (int x = 0; x < SCREEN_W; x++) {
            float fx = (x + 0.5f) / SCREEN_W * GW - 0.5f;
            if (fx < 0) fx = 0;
            if (fx > GW - 1) fx = GW - 1;
            int x0 = (int)fx, x1 = x0 + 1 < GW ? x0 + 1 : x0;
            float wx = fx - x0, c[3];
            for (int k = 0; k < 3; k++) {
                float top = cr[y0][x0][k] * (1 - wx) + cr[y0][x1][k] * wx, bot = cr[y1][x0][k] * (1 - wx) + cr[y1][x1][k] * wx;
                c[k] = top * (1 - wy) + bot * wy;
            }
            int r = (int)(c[0] * 0.5f + 16), g = (int)(c[1] * 0.5f + 30), b = (int)(c[2] * 0.5f + 50);
            g_detBg[(size_t)y * SCREEN_W + x] = 0x80000000u | ((uint32_t)(r > 255 ? 255 : r) << 16) | ((uint32_t)(g > 255 ? 255 : g) << 8) | (uint32_t)(b > 255 ? 255 : b);
        }
    }
    snprintf(g_detBgKey, sizeof(g_detBgKey), "%s", it.img);
    return true;
}

static const char *cls_label(const char *c) {
    if (!strcmp(c, "tex")) return "Texture Pack";
    if (!strcmp(c, "add")) return "Add-on";
    if (!strcmp(c, "map")) return "World Map";
    if (!strcmp(c, "skin")) return "Skin Pack";
    return c[0] ? c : "Pack";
}

// Boton en forma de pastilla con glifo del mando (o texto) y etiqueta. Devuelve su ancho.
static int pill_btn(int x, int y, int h, int kind, const char *key, const char *label, bool primary) {
    int lw = text_wr(label, 1, 1);
    int gw = kind >= 0 ? 36 : text_wr(key, 2, 0) + 22;
    if (gw < 36) gw = 36;
    int w = 26 + gw + 14 + lw + 30;
    if (primary) rrect(x, y, w, h, h / 2, RGB(96, 170, 244), RGB(58, 126, 218));
    else glass_a(x, y, w, h, h / 2, 34, 84);
    uint32_t gc = primary ? C_TEXT : (kind == 0 ? RGB(150, 190, 255) : kind == 1 ? RGB(255, 150, 160) : kind == 2 ? RGB(240, 170, 226) : RGB(150, 232, 186));
    if (kind >= 0) pad_glyph(x + 26 + 18, y + h / 2, kind, gc);
    else { rrect(x + 26, y + h / 2 - 16, gw, 32, 10, RGB(232, 240, 248), RGB(200, 216, 232)); text_px(x + 26 + (gw - text_wr(key, 2, 0)) / 2, y + h / 2 - 16, key, 2, 0, 32, RGB(44, 72, 104), 0); }
    text_px(x + 26 + gw + 14, y, label, 1, 1, h, C_TEXT, 0);
    return w;
}

static void draw_stat_card(int x, int y, int w, int h, const char *label, const char *val) {
    glass_a(x, y, w, h, 24, 30, 62);
    text_px(x + 22, y + 18, val, 2, strlen(val) > 8 ? 1 : 2, 40, C_TEXT, w - 30);
    text_px(x + 22, y + 66, label, 0, 0, 30, mix(C_TEXT, C_DIM, 55), w - 30);
}

static void draw_detail() {
    const Item &it = g_det;
    if (detail_bg_ready(it)) memcpy(FB, g_detBg, (size_t)SCREEN_W * SCREEN_H * 4);
    for (int yy = 0; yy < SCREEN_H; yy++) blend_span(0, yy, SCREEN_W, RGB(6, 18, 34), 62);
    // miga de pan: <- Add-ons / nombre
    for (int i = 0; i < 18; i++) fill(100 + (i < 9 ? 9 - i : i - 9), 78 + i, 3, 3, mix(C_TEXT, C_DIM, 40));
    fill(100, 86, 26, 3, mix(C_TEXT, C_DIM, 40));
    text_h(146, 60, "Add-ons /", 2, mix(C_TEXT, C_DIM, 55));
    int bx = 146 + text_wh("Add-ons /", 2) + 14;
    char nm[160];
    clean_name(it.name, nm, sizeof(nm));
    text_h(bx, 60, nm, 2, C_TEXT, 36);
    // chip de tipo
    {
        const char *cl = cls_label(it.cls);
        int w = text_wr(cl, 0, 0) + 40;
        glass_a(96, 130, w, 40, 20, 26, 70);
        text_px(96 + 20, 130, cl, 0, 0, 40, mix(C_TEXT, C_DIM, 35), 0);
    }
    // icono + titulo + autor + datos
    rrect_a(92, 204, 164, 164, 30, RGB(6, 18, 34), 140);
    draw_thumb(96, 208, 156, it, THUMB_BIG);
    int tx = 290, tw = 700;
    int tl = wrap_text(0, 0, nm, 1, 3, 50, C_TEXT, tw, 2, false);
    wrap_text(tx, 200, nm, 1, 3, 50, C_TEXT, tw, 2);
    int ay = 200 + tl * 50 + 4;
    char tmp[120], a1[24], b1[24];
    if (it.author[0]) { snprintf(tmp, sizeof(tmp), "by %s", it.author); text_px(tx, ay, tmp, 0, 2, 36, mix(C_TEXT, C_DIM, 40), tw); }
    fmt_count(it.dl, a1, sizeof(a1));
    fmt_size(it.size, b1, sizeof(b1));
    {   // pastilla: version - tamano - fecha
        char vb[64];
        snprintf(vb, sizeof(vb), "v%s", g_dVer[0] ? g_dVer : (it.ver[0] ? it.ver : "-"));
        int w1 = text_wr(vb, 2, 0), w2 = text_wr(b1, 2, 0), w3 = text_wr(it.upd[0] ? it.upd : "-", 2, 0);
        int pw = 24 + w1 + 36 + w2 + 36 + w3 + 24, py = ay + 46;
        glass_a(tx, py, pw, 40, 20, 24, 66);
        int px = tx + 24;
        text_px(px, py, vb, 2, 0, 40, mix(C_TEXT, C_DIM, 35), 0); px += w1 + 18; fcircle(px, py + 20, 3, C_DIM); px += 18;
        text_px(px, py, b1, 2, 0, 40, mix(C_TEXT, C_DIM, 35), 0); px += w2 + 18; fcircle(px, py + 20, 3, C_DIM); px += 18;
        text_px(px, py, it.upd[0] ? it.upd : "-", 2, 0, 40, mix(C_TEXT, C_DIM, 35), 0);
    }
    // botones
    char lab[80];
    snprintf(lab, sizeof(lab), "%s (%s)", tr(it.flag == 2 ? "Update" : (it.have && it.flag == 3 ? "Download again" : "Download")), b1);
    int bw = pill_btn(96, 410, 66, 0, "", lab, true);
    pill_btn(96 + bw + 18, 410, 66, 2, "", it.fav ? "Favorited" : "Favorite", false);
    int bw2 = pill_btn(96, 492, 66, 3, "", "Download & Install", false);
    pill_btn(96 + bw2 + 18, 492, 66, -1, "R2", "Installation Manager", false);
    // cifras
    const char *vmc = g_dVer[0] ? g_dVer : (it.ver[0] ? it.ver : "-");
    int cw = 202, cy = 590;
    draw_stat_card(96, cy, cw, 112, "Downloads", it.dl > 0 ? a1 : "-");
    draw_stat_card(96 + (cw + 18), cy, cw, 112, "Size", b1);
    draw_stat_card(96 + 2 * (cw + 18), cy, cw, 112, "Minecraft", vmc);
    draw_stat_card(96 + 3 * (cw + 18), cy, cw, 112, "Updated", it.upd[0] ? it.upd : "-");
    // descripcion
    text_h(96, 724, "Description", 2, C_TEXT);
    int y0 = 770, lh = 32;
    if (A.busy && g_busyKind == 4) text_px(96, y0, "Loading description...", 0, 1, lh, C_DIM, 0);
    for (int i = 0; i < DVIS && g_dTop + i < g_dN; i++) text_px(96, y0 + i * lh, g_dl[g_dTop + i], 0, 1, lh, RGB(232, 240, 248), 900);
    if (g_dN > DVIS) {
        int h = DVIS * lh, bh = h * DVIS / g_dN;
        if (bh < 30) bh = 30;
        int by = y0 + (h - bh) * g_dTop / (g_dN - DVIS);
        rrect_a(1010, y0, 4, h, 2, C_TEXT, 30);
        rrect_a(1010, by, 4, bh, 2, C_TEXT, 160);
    }
    // columna derecha: imagen grande, capturas y perfil del creador
    int rx = 1064, rw = 776;
    glass_a(rx, 150, rw, 400, 30, 12, 60);
    rrect_a(rx + (rw - 380) / 2 - 6, 160 - 0, 392, 392 - 12, 26, RGB(6, 18, 34), 70);
    draw_thumb(rx + (rw - 380) / 2, 156, 380, it, THUMB_BIG);
    int cardY = 574;
    bool shots = A.mode == M_GITHUB && it.img[0] && it.nshots > 0;
    if (shots) {
        int n = it.nshots > 3 ? 3 : it.nshots, sw = (rw - 2 * 20) / 3, sh = 138;
        for (int k = 0; k < n; k++) {
            int sx = rx + k * (sw + 20), sy = 574;
            char key[24];
            snprintf(key, sizeof(key), "%s_%d", it.img, k + 1);
            rrect_a(sx - 3, sy - 3, sw + 6, sh + 6, 18, C_TEXT, 60);
            rrect(sx, sy, sw, sh, 15, RGB(10, 24, 42), RGB(10, 24, 42));
            bool got = false;
            {
                std::lock_guard<std::mutex> lk(g_thMx);
                Thumb *t = th_find(key, THUMB_LIST);
                if (t && t->px) { t->stamp = ++g_thStamp; blit_rect(sx + 4, sy + 4, sw - 8, sh - 8, t->px, t->w, t->h); got = true; }
            }
            if (!got) {
                bool asked;
                { std::lock_guard<std::mutex> lk(g_thMx); asked = th_find(key, THUMB_LIST) != NULL; }
                if (!asked) {
                    char rel[64], url[420];
                    snprintf(rel, sizeof(rel), "shots/%s.t96", key);
                    resolve_url(A.catalogUrl, rel, url, sizeof(url));
                    th_request(key, THUMB_LIST, url);
                }
            }
        }
        cardY = 574 + 138 + 28;
    }
    {   // perfil del creador (datos reales del catalogo)
        static char cAuthor[48] = "";
        static int cN = 0;
        static long cDl = 0;
        if (strcmp(cAuthor, it.author) || cN == 0) {
            snprintf(cAuthor, sizeof(cAuthor), "%s", it.author);
            cN = 0; cDl = 0;
            for (int i = 0; i < A.catN; i++) if (!strcmp(A.cat[i].author, it.author)) { cN++; cDl += A.cat[i].dl; }
            if (cN == 0) cN = 1;
        }
        int ch = 940 - cardY;
        if (ch > 120 && it.author[0]) {
            glass_a(rx, cardY, rw, ch, 28, 28, 62);
            text_h(rx + 28, cardY + 12, "Creator Profile", 2, C_TEXT);
            unsigned hh = 0;
            for (const char *p = it.author; *p; p++) hh = hh * 31 + (unsigned char)*p;
            rrect(rx + 28, cardY + 62, 72, 72, 20, RGB(70 + hh % 90, 110 + (hh >> 8) % 80, 170 + (hh >> 16) % 70), RGB(50 + hh % 60, 80 + (hh >> 8) % 60, 140 + (hh >> 16) % 60));
            char ini[2] = {(char)((it.author[0] >= 'a' && it.author[0] <= 'z') ? it.author[0] - 32 : it.author[0]), 0};
            int iw = text_wr(ini, 1, 3);
            text_px(rx + 28 + (72 - iw) / 2, cardY + 62, ini, 1, 3, 72, C_TEXT, 0);
            text_px(rx + 120, cardY + 60, it.author, 0, 2, 38, C_TEXT, rw - 170);
            char cf[24], st[100];
            fmt_count(cDl, cf, sizeof(cf));
            snprintf(st, sizeof(st), cN == 1 ? "%d mod in catalog   %s total downloads" : "%d mods in catalog   %s total downloads", cN, cf);
            text_px(rx + 120, cardY + 98, st, 0, 1, 32, mix(C_TEXT, C_DIM, 45), rw - 150);
            if (ch > 190) pill_btn(rx + 28, cardY + ch - 64, 48, -1, "Opt", "More by this creator", false);
        }
    }
    draw_busy();
    g_listFooter = 2;
    draw_footer("X: download | Tri: download + install | Cuad: favorite | R2: install manager | Up/Down: read | Circ: back");
    g_listFooter = 0;
}

static void filter_catalog();
static const char *TAB_LABEL[8] = {"All", "Add-ons", "Textures", "Other", "Popular", "New", "Favorites", "Downloaded"};
static int tab_cur() {
    if (g_fSet == 4) return 4;
    if (g_fSet == 3) return 5;
    if (g_fSet == 1) return 6;
    if (g_fSet == 2) return 7;
    return g_fType == 2 ? 1 : g_fType == 1 ? 2 : g_fType == 3 ? 3 : 0;
}
static void tab_set(int t) {
    g_fSet = t == 4 ? 4 : t == 5 ? 3 : t == 6 ? 1 : t == 7 ? 2 : 0;
    g_fType = t == 1 ? 2 : t == 2 ? 1 : t == 3 ? 3 : 0;
    ui_save();
    filter_catalog();
    A.sel = 0;
    A.top = 0;
}

static void draw_search_icon(int x, int y, uint32_t c) {
    ring_a(x, y, 22, 22, 11, 3, c, 255);
    for (int i = 0; i < 9; i++) fill(x + 18 + i, y + 18 + i, 4, 4, c);
}

// Barra de pestanas (categorias) + buscador + contador
static void draw_tabs() {
    int bx = 80, by = 152, bw = 1150, bh = 60;
    glass_a(bx, by, bw, bh, 30, 26, 60);
    int sum = 0;
    for (int i = 0; i < 8; i++) sum += text_wr(TAB_LABEL[i], 1, 1);
    int pad = (bw - 24 - sum) / 8;
    int x = bx + 12, cur = tab_cur();
    for (int i = 0; i < 8; i++) {
        int tw = text_wr(TAB_LABEL[i], 1, 1), w = tw + pad;
        if (i == cur) {
            rrect(x, by + 6, w, bh - 12, 24, RGB(104, 176, 232), RGB(70, 140, 204));
        }
        text_px(x + pad / 2, by, TAB_LABEL[i], 1, 1, bh, i == cur ? C_TEXT : mix(C_TEXT, C_DIM, 55), 0);
        x += w;
    }
    // buscador
    int sx = 1254, sw = 500;
    glass_a(sx, by, sw, bh, 30, 26, 60);
    draw_search_icon(sx + 24, by + 18, mix(C_TEXT, C_DIM, 60));
    char q[160];
    if (A.query[0]) snprintf(q, sizeof(q), "Search: %s", A.query); else snprintf(q, sizeof(q), "Search: [all]");
    if (g_fVer[0]) { size_t l = strlen(q); snprintf(q + l, sizeof(q) - l, "   MC %s", g_fVer); }
    text_px(sx + 66, by, q, 0, 1, bh, C_DIM, sw - 90);
    char cnt[48];
    snprintf(cnt, sizeof(cnt), "%d / %d", A.n ? A.sel + 1 : 0, A.n);
    int cw = text_wr(cnt, 2, 1);
    text_px(SCREEN_W - 80 - cw, by, cnt, 2, 1, bh, mix(C_TEXT, C_DIM, 50), 0);
}

static void draw_list() {
    draw_header("McMods - Add-ons");

    if (A.mode == M_GITHUB) draw_tabs();
    else {
        glass_a(80, 152, 1150, 60, 30, 26, 60);
        char q[140];
        if (A.catSel > 0 && A.catSel < g_catN) snprintf(q, sizeof(q), "Search: %s   |   %s", A.query[0] ? A.query : "[all]", g_cats[A.catSel].name);
        else snprintf(q, sizeof(q), "Search: %s", A.query[0] ? A.query : "[all]");
        text_px(112, 152, q, 0, 1, 60, C_TEXT, 1000);
        char cnt[96];
        snprintf(cnt, sizeof(cnt), "Order: %s   Page %d/%d", tr(SORT_LABEL[A.sort]), A.page, A.pages);
        int cw = text_wr(cnt, 2, 1);
        text_px(SCREEN_W - 80 - cw, 152, cnt, 2, 1, 60, C_DIM, 0);
    }
    draw_preview();

    if (A.n == 0 && !A.busy) {
        if (A.mode == M_GITHUB && A.catLoaded && A.catN == 0)
            text(GRID_X0 + 20, GRID_Y + 20, "The catalog is empty: add add-ons to catalog.json in your repository.", 2, C_DIM);
        else
            text(GRID_X0 + 20, GRID_Y + 20, "No results. Triangle: search | Options: settings", 2, C_DIM);
    }
    if (A.n > 0) {
        int rows = (A.n + GRID_COLS - 1) / GRID_COLS, rh = CARD_H + CARD_GAP, cw2 = CARD_W + CARD_GAP;
        uint64_t now = plat_ms();
        float dt = g_lastMs ? (float)(now - g_lastMs) : 16.0f;
        if (dt > 60) dt = 60;
        if (dt < 1) dt = 1;
        g_lastMs = now;
        float tgt = (float)(A.top * rh), d = tgt - g_scrollF;
        g_scrollF += d * (dt / (dt + 62.0f));
        if (d > -0.5f && d < 0.5f) g_scrollF = tgt;
        int srow = A.sel / GRID_COLS, scol = A.sel % GRID_COLS;
        float tx = (float)(scol * cw2), ty = (float)(srow * rh);
        float dx = tx - g_hx, dy = ty - g_hy;
        float kk = dt / (dt + 44.0f);
        g_hx += dx * kk; g_hy += dy * kk;
        if (dx > -0.5f && dx < 0.5f) g_hx = tx;
        if (dy > -0.5f && dy < 0.5f) g_hy = ty;
        int sp = (int)(g_scrollF + 0.5f);
        int r0 = sp / rh, off = sp % rh;
        g_clipT = GRID_Y - 16;
        g_clipB = GRID_Y + GRID_ROWS * rh - CARD_GAP + 16;
        for (int r = 0; r <= GRID_ROWS; r++)
            for (int col = 0; col < GRID_COLS; col++) {
                int idx = (r0 + r) * GRID_COLS + col;
                if (idx >= A.n) break;
                draw_card_bg(GRID_X0 + col * cw2, GRID_Y + r * rh - off);
            }
        {   // resaltado que se desliza de una tarjeta a otra
            int hx = GRID_X0 + (int)(g_hx + 0.5f), hy = GRID_Y + (int)(g_hy + 0.5f) - sp;
            rrect_a(hx - 6, hy - 6, CARD_W + 12, CARD_H + 12, 32, C_ACCENT, 44);
            rrect_a(hx, hy, CARD_W, CARD_H, 26, C_TEXT, 40);
            ring_a(hx - 1, hy - 1, CARD_W + 2, CARD_H + 2, 27, 3, RGB(170, 222, 255), 255);
        }
        for (int r = 0; r <= GRID_ROWS; r++)
            for (int col = 0; col < GRID_COLS; col++) {
                int idx = (r0 + r) * GRID_COLS + col;
                if (idx >= A.n) break;
                draw_card_content(idx, GRID_X0 + col * cw2, GRID_Y + r * rh - off, idx == A.sel);
            }
        g_clipT = 0;
        g_clipB = 100000;
        if (rows > GRID_ROWS) {  // barra de scroll fina
            int h = GRID_ROWS * rh - CARD_GAP, span = (rows - GRID_ROWS) * rh;
            int bh = h * GRID_ROWS / rows;
            if (bh < 40) bh = 40;
            int sc = sp < span ? sp : span;
            int by = GRID_Y + (h - bh) * sc / span;
            rrect_a(PREV_X - 14, GRID_Y, 4, h, 2, C_TEXT, 30);
            rrect_a(PREV_X - 14, by, 4, bh, 2, C_TEXT, 150);
        }
    } else { g_scrollF = 0; g_hx = g_hy = 0; }

    draw_busy();
    g_listFooter = 1;
    if (A.mode == M_GITHUB) draw_footer("Opt: Settings | Cuad: Reload | Circ: Back | Tri: Search | L1/R1: Category | X: Open | R2: Download | L2: Favorite");
    else draw_footer("Opt: Settings | Cuad: Reload | Circ: Back | Tri: Search | L1/R1: Page | X: Open | R2: Download | L2: Favorite");
    g_listFooter = 0;
}

// Teclado QWERTY: filas de teclas (en medias celdas) + fila de acciones
static const char *KB_L[4] = {"1234567890", "qwertyuiop", "asdfghjkl", "zxcvbnm-."};
static const int KB_OFF[4] = {0, 0, 1, 1};
static int kb_len(int r) { return r < 4 ? (int)strlen(KB_L[r]) : 3; }
static void kb_key(int r, int c, int &x2, int &w2) {
    if (r < 4) { x2 = KB_OFF[r] + c * 2; w2 = 2; }
    else { static const int S[3] = {2, 6, 14}, W[3] = {4, 8, 4}; x2 = S[c]; w2 = W[c]; }
}
static void kb_move_row(int dr) {
    int x2, w2;
    kb_key(A.kr, A.kc, x2, w2);
    int cx = x2 * 2 + w2;  // centro (en cuartos de celda)
    A.kr = (A.kr + dr + 5) % 5;
    int best = 0, bd = 1 << 30;
    for (int c = 0; c < kb_len(A.kr); c++) {
        int xx, ww;
        kb_key(A.kr, c, xx, ww);
        int d = abs(xx * 2 + ww - cx);
        if (d < bd) { bd = d; best = c; }
    }
    A.kc = best;
}

static int g_kbMode = 0;        // 0 buscar, 1 escribir un comentario para el desarrollador
static char g_fbBuf[420] = "";

static void draw_keyboard() {
    draw_header(g_kbMode ? "McMods - Feedback" : "McMods - Search");
    int half = 52, gx = (SCREEN_W - 20 * half) / 2;
    // campo de texto
    glass_a(gx, 150, 20 * half, 84, 28, 36, 80);
    draw_search_icon(gx + 30, 180, mix(C_TEXT, C_DIM, 55));
    const char *kb = g_kbMode ? g_fbBuf : A.kbuf;
    int fw = 20 * half - 140;
    const char *shown = kb;
    while (*shown && text_wr(shown, 0, 2) > fw) shown++;  // en textos largos se ve el final, donde se escribe
    int tw = text_wr(shown, 0, 2);
    if (kb[0]) text_px(gx + 84, 150, shown, 0, 2, 84, C_TEXT, 0);
    else text_px(gx + 84, 150, g_kbMode ? "Write your feedback..." : "Type to search...", 0, 2, 84, mix(C_TEXT, C_DIM, 70), 0);
    if ((plat_ms() / 500) % 2 == 0) fill(gx + 84 + (kb[0] ? tw : 0) + 4, 168, 3, 48, C_ACCENT);
    if (A.mode == M_LAN && g_catN > 1) {
        char cs[80];
        snprintf(cs, sizeof(cs), "Category (L1/R1):  < %s >", g_cats[A.kcat].name);
        text(gx, 250, cs, 2, A.kcat ? C_ACCENT : C_DIM, 70);
    }
    int ky = 318, kh = 96, gap = 14;
    for (int r = 0; r < 5; r++) {
        for (int c = 0; c < kb_len(r); c++) {
            int x2, w2;
            kb_key(r, c, x2, w2);
            int x = gx + x2 * half, w = w2 * half - 10, y = ky + r * (kh + gap);
            bool sel = r == A.kr && c == A.kc;
            if (sel) {
                rrect_a(x - 6, y - 6, w + 12, kh + 12, 28, C_ACCENT, 70);
                rrect(x, y, w, kh, 22, mix(C_ACCENT, C_TEXT, 30), C_ACCENT);
            } else glass_a(x, y, w, kh, 22, r == 4 ? 40 : 30, 60);
            if (r < 4) {
                char ch[2] = {(char)(KB_L[r][c] >= 'a' && KB_L[r][c] <= 'z' ? KB_L[r][c] - 32 : KB_L[r][c]), 0};
                int cw = text_wh(ch, 3);
                text_px(x + (w - cw) / 2, y, ch, 1, 3, kh, sel ? C_BG : C_TEXT, 0);
            } else {
                const char *lab = c == 0 ? "Delete" : c == 1 ? "Space" : (g_kbMode ? "Send" : "Search");
                int lw = text_wr(lab, 1, 2);
                text_px(x + (w - lw) / 2, y, lab, 1, 2, kh, sel ? C_BG : C_TEXT, 0);
            }
        }
    }
    g_listFooter = 1;
    if (A.mode == M_LAN && g_catN > 1) draw_footer("X: Type | Cuad: Delete | Tri: Space | L1/R1: Category | Opt: Search | Circ: Cancel");
    else if (g_kbMode) draw_footer("X: Type | Cuad: Delete | Tri: Space | Opt: Send | Circ: Cancel");
    else draw_footer("X: Type | Cuad: Delete | Tri: Space | Opt: Search | Circ: Cancel");
    g_listFooter = 0;
}

static void kb_apply_feedback() {
    if (!g_fbBuf[0]) { set_status(C_DIM, "Write something first, then choose Send."); return; }
    if (report_send("feedback", g_fbBuf, true)) { set_status(C_TEXT, "Sending your feedback..."); g_fbBuf[0] = 0; }
    else set_status(C_DIM, "Another report is still being sent, try again in a moment.");
    A.scr = S_PREFS;
}

static void kb_apply_search() {
    A.catSel = A.kcat;
    snprintf(A.query, sizeof(A.query), "%s", A.kbuf);
    A.scr = S_LIST;
    A.page = 1;
    start_search();
}

static void draw_settings() {
    draw_header("Ajustes");
    text(200, 140, "Fuente de add-ons:", 2, C_TEXT);
    bool selMode = A.field == 0;
    fill(200, 185, 1000, 80, selMode ? C_ACCENT : C_PANEL);
    text(230, 205, A.editMode == M_GITHUB ? "GitHub (sin PC, por internet)" : "PC en mi red (server.py)", 3, selMode ? C_BG : C_TEXT);

    uint32_t lbl = A.editMode == M_LAN ? C_TEXT : C_DIM;
    text(200, 320, "Direccion del PC (solo para la fuente PC):", 2, lbl);
    int x = 200, y = 370;
    for (int i = 0; i < 5; i++) {
        char s[16];
        int v = i < 4 ? A.edit.ip[i] : A.edit.port;
        snprintf(s, sizeof(s), "%d", v);
        int w = i < 4 ? 180 : 260;
        bool sel = (i + 1) == A.field;
        fill(x, y, w, 100, sel ? C_ACCENT : C_PANEL);
        text(x + (w - text_w(s, 4)) / 2, y + 18, s, 4, sel ? C_BG : lbl);
        x += w + 10;
        if (i < 3) { text(x - 8, y + 36, ".", 4, C_DIM); }
        if (i == 3) { text(x - 8, y + 36, ":", 4, C_DIM); }
        x += 24;
    }
    text(200, 520, "Izquierda/Derecha: elegir campo   Arriba/Abajo: cambiar   L1/R1: +-10 (puerto: +-100)", 2, C_DIM);
    text(200, 560, "GitHub: lee catalog.json de tu repositorio. PC: usa server.py en tu red.", 2, C_DIM);
    draw_footer("X: guardar | Circulo: cancelar | Cuadrado: preferencias | Triangulo: ayuda");
}

static bool ends_with_ci(const char *s, const char *suf);
static const char *pack_kind_label(const PackRow &r, uint32_t *col) {
    *col = C_DIM;
    if (r.isAddon) {
        if (r.info.kind == PK_BAD) { *col = C_ERR; return "no instalable"; }
        *col = C_OK;
        return "Addon -> carpetas BP/RP";
    }
    if (!r.isMcpack) { if (ends_with_ci(r.file, ".wav")) { *col = C_OK; return "Musica de fondo (X)"; } return "archivo (solo guardado)"; }
    if (r.info.kind == PK_RES) { *col = C_OK; return "Texturas -> resource_packs"; }
    if (r.info.kind == PK_BEH) { *col = C_OK; return "Comportamiento -> behavior_packs"; }
    *col = C_ERR;
    return "no instalable";
}

#define INST_ROWS 4
#define INST_ROW_H 140
#define INST_GAP 16
#define INST_Y 268

static const Item *cat_find_file(const char *file) {
    for (int i = 0; i < A.catN; i++) if (!strcmp(A.cat[i].file, file)) return &A.cat[i];
    return NULL;
}

static void draw_install() {
    // cabecera: <- Add-ons / Installation Manager
    for (int i = 0; i < 18; i++) fill(100 + (i < 9 ? 9 - i : i - 9), 70 + i, 3, 3, mix(C_TEXT, C_DIM, 40));
    fill(100, 78, 26, 3, mix(C_TEXT, C_DIM, 40));
    text_h(146, 48, "Add-ons /", 3, mix(C_TEXT, C_DIM, 55));
    text_h(146 + text_wh("Add-ons /", 3) + 16, 48, "Installation Manager", 3, C_TEXT);
    int ready = 0, bad = 0;
    long total = 0;
    for (int i = 0; i < I.n; i++) {
        const PackRow &r = I.rows[i];
        total += r.size;
        if ((r.isMcpack || r.isAddon) && (r.info.kind == PK_RES || r.info.kind == PK_BEH)) ready++;
        else if (r.isMcpack || r.isAddon) bad++;
    }
    char sub[120], tsz[24];
    fmt_size(total, tsz, sizeof(tsz));
    snprintf(sub, sizeof(sub), "%d %s", I.n, tr(I.n == 1 ? "downloaded pack" : "downloaded packs"));
    text_px(146, 112, sub, 0, 2, 36, mix(C_TEXT, C_DIM, 50), 0);
    int sx = 146 + text_wr(sub, 0, 2) + 18;
    fcircle(sx, 130, 3, C_DIM);
    snprintf(sub, sizeof(sub), "%d ready to install", ready);
    text_px(sx + 18, 112, sub, 0, 2, 36, mix(C_TEXT, C_DIM, 50), 0);
    // tarjeta de almacenamiento y velocidad (arriba a la derecha)
    {
        int cx = SCREEN_W - 80 - 540, cy = 44, cw = 540, ch = 124;
        glass_a(cx, cy, cw, ch, 24, 28, 62);
        char l1[120];
        snprintf(l1, sizeof(l1), "%s: %s   %d %s", tr("Downloads folder"), tsz, I.n, tr(I.n == 1 ? "file" : "files"));
        text_px(cx + 24, cy + 12, l1, 0, 0, 30, mix(C_TEXT, C_DIM, 40), cw - 48);
        bool dl = A.busy && A.dlName[0];
        int bx = cx + 24, by = cy + 54, bw = cw - 48;
        rrect_a(bx, by, bw, 12, 6, C_TEXT, 40);
        char l2[160];
        if (dl) {
            unsigned long secs = (unsigned long)((plat_ms() - A.jobStart) / 1000);
            if (secs == 0) secs = 1;
            char d1[24], d2[24], sp[24];
            fmt_size(A.dlDone, d1, sizeof(d1));
            fmt_size(A.dlTotal, d2, sizeof(d2));
            fmt_size(A.dlDone / (long)secs, sp, sizeof(sp));
            if (A.dlTotal > 0) { int fw = (int)((long long)bw * A.dlDone / A.dlTotal); if (fw > 12) rrect(bx, by, fw, 12, 6, C_ACC2, C_ACCENT); }
            snprintf(l2, sizeof(l2), "%s / %s   %s/s", d1, d2, sp);
        } else snprintf(l2, sizeof(l2), "No active downloads");
        text_px(cx + 24, cy + 76, l2, 2, 0, 30, mix(C_TEXT, C_DIM, 40), cw - 48);
    }
    // pestana (solo hay una lista real: lo descargado)
    {
        char tb[48];
        snprintf(tb, sizeof(tb), "Downloaded (%d)", I.n);
        int tw = text_wr(tb, 1, 1) + 56;
        int px = (SCREEN_W - tw) / 2 - 12;
        glass_a(px - 12, 186, tw + 24, 60, 30, 26, 60);
        rrect(px, 192, tw, 48, 24, RGB(104, 176, 232), RGB(70, 140, 204));
        text_px(px + 28, 192, tb, 1, 1, 48, C_TEXT, 0);
    }
    if (I.n == 0) {
        glass_a(80, INST_Y, SCREEN_W - 160, 140, 30, 24, 56);
        text_px(80 + 40, INST_Y, "No downloaded files yet. Press Circle to go back and download one with X.", 1, 1, 140, C_DIM, 1600);
    }
    for (int i = 0; i < INST_ROWS; i++) {
        int idx = I.top + i;
        if (idx >= I.n) break;
        const PackRow &r = I.rows[idx];
        int x = 80, y = INST_Y + i * (INST_ROW_H + INST_GAP), w = SCREEN_W - 160, h = INST_ROW_H;
        bool sel = idx == I.sel;
        glass_a(x, y, w, h, 28, 28, 56);
        if (sel) {
            rrect_a(x - 8, y - 8, w + 16, h + 16, 34, C_ACCENT, 36);
            rrect_a(x, y, w, h, 28, C_TEXT, 30);
            ring_a(x - 1, y - 1, w + 2, h + 2, 29, 3, RGB(170, 222, 255), 255);
        }
        // icono (del catalogo si se reconoce el archivo)
        const Item *ci = cat_find_file(r.file);
        rrect_a(x + 24, y + 20, 100, 100, 18, RGB(6, 18, 34), 150);
        if (ci) draw_thumb(x + 28, y + 24, 92, *ci, THUMB_LIST);
        else { draw_logo_cube(x + 74, y + 72, 30); }
        // nombre y subtitulo
        char nm[160];
        clean_name(ci ? ci->name : r.file, nm, sizeof(nm));
        text_px(x + 150, y + 22, nm, 1, 2, 40, C_TEXT, 560);
        uint32_t kc;
        const char *kl = pack_kind_label(r, &kc);
        char szs[24], subt[200];
        fmt_size(r.size, szs, sizeof(szs));
        snprintf(subt, sizeof(subt), "%s   %s%s%s", szs, ci && ci->author[0] ? "by " : "", ci && ci->author[0] ? ci->author : "", ci && ci->ver[0] ? "   v" : "");
        if (ci && ci->ver[0]) snprintf(subt + strlen(subt), sizeof(subt) - strlen(subt), "%s", ci->ver);
        text_px(x + 150, y + 70, subt, 0, 1, 34, mix(C_TEXT, C_DIM, 50), 560);
        text_px(x + 150, y + 100, tr(kl), 0, 0, 28, kc, 560);
        // barra de estado (centro) y pastilla
        bool okPack = (r.isMcpack || r.isAddon) && (r.info.kind == PK_RES || r.info.kind == PK_BEH);
        bool badPack = (r.isMcpack || r.isAddon) && r.info.kind == PK_BAD;
        int barX = x + 760, barW = 560;
        const char *st = okPack ? "Ready to install" : badPack ? "Can't install" : (ends_with_ci(r.file, ".wav") ? "Background music" : "Saved only");
        uint32_t sc1 = okPack ? RGB(110, 214, 140) : badPack ? RGB(240, 120, 120) : RGB(150, 166, 184);
        uint32_t sc2 = okPack ? RGB(80, 190, 120) : badPack ? RGB(210, 90, 100) : RGB(120, 136, 156);
        int pw = text_wr(st, 0, 0) + 34;
        rrect_a(barX + barW - pw, y + 24, pw, 34, 17, sc2, 70);
        text_px(barX + barW - pw + 17, y + 24, st, 0, 0, 34, sc1, 0);
        rrect_a(barX, y + 68, barW, 12, 6, C_TEXT, 38);
        if (okPack || badPack) rrect(barX, y + 68, barW, 12, 6, sc1, sc2);
        else rrect_a(barX, y + 68, 120, 12, 6, sc1, 160);
        if (badPack && r.info.err[0]) text_px(barX, y + 90, tr(r.info.err), 0, 0, 30, mix(C_TEXT, C_DIM, 40), barW);
        else if (okPack && r.info.hasMin) { char mv[80]; snprintf(mv, sizeof(mv), "Needs Minecraft %d.%d.%d or newer", r.info.minEng[0], r.info.minEng[1], r.info.minEng[2]); text_px(barX, y + 90, mv, 0, 0, 30, mix(C_TEXT, C_DIM, 40), barW); }
        // botones (en la fila elegida)
        if (sel) {
            int bxr = x + w - 28;
            int w2 = text_wr("Delete", 1, 1) + 26 + 36 + 14 + 26;
            bxr -= w2;
            pill_btn(bxr, y + 34, 56, 2, "", "Delete", false);
            int w1 = text_wr(okPack ? "Install" : "Open", 1, 1) + 26 + 36 + 14 + 26;
            pill_btn(bxr - 14 - w1, y + 34, 56, 0, "", okPack ? "Install" : "Open", okPack);
        }
    }
    if (I.n > INST_ROWS) {
        int h = INST_ROWS * (INST_ROW_H + INST_GAP) - INST_GAP, bh = h * INST_ROWS / I.n;
        if (bh < 40) bh = 40;
        int by = INST_Y + (h - bh) * I.top / (I.n - INST_ROWS);
        rrect_a(SCREEN_W - 50, INST_Y, 4, h, 2, C_TEXT, 30);
        rrect_a(SCREEN_W - 50, by, 4, bh, 2, C_TEXT, 150);
    }

    if (I.installing) {
        int w = 1100, h = 160, x = (SCREEN_W - w) / 2, y = (SCREEN_H - h) / 2;
        rrect_a(0, 0, SCREEN_W, SCREEN_H, 0, RGB(4, 12, 24), 120);
        rrect(x - 2, y - 2, w + 4, h + 4, 34, C_ACCENT, C_ACC2);
        rrect(x, y, w, h, 32, RGB(20, 46, 76), RGB(14, 34, 60));
        text_h(x + 50, y + 50, "Installing... do not turn off the console", 3, C_TEXT, 44);
    } else if (I.modal != MD_NONE) {
        int w = 1500, h = 120 + I.nlines * 44 + 70, x = (SCREEN_W - w) / 2, y = (SCREEN_H - h) / 2 - 40;
        uint32_t edge = (I.modal == MD_DONE) ? C_OK : (I.modal == MD_NOGAME || I.modal == MD_ERROR || I.modal == MD_DELETE || I.modal == MD_DELALL) ? C_ERR : C_ACCENT;
        for (int yy = 0; yy < SCREEN_H; yy++) blend_span(0, yy, SCREEN_W, RGB(4, 12, 24), 120);
        rrect(x - 2, y - 2, w + 4, h + 4, 34, edge, mix(edge, C_BG, 40));
        rrect(x, y, w, h, 32, RGB(20, 46, 76), RGB(14, 34, 60));
        static const char *titles[] = {"", "Minecraft is not open", "Minecraft version", "The pack already exists", "Done", "Could not install", "Delete file", "Delete everything"};
        text_h(x + 48, y + 28, titles[I.modal], 3, edge);
        for (int i = 0; i < I.nlines; i++) text(x + 48, y + 100 + i * 44, I.line[i], 2, C_TEXT, 88);
        const char *hint = (I.modal == MD_VERSION) ? "X: install anyway | Circle: cancel"
                         : (I.modal == MD_REPLACE) ? "X: replace | Circle: cancel"
                         : (I.modal == MD_DELETE || I.modal == MD_DELALL) ? "X: delete | Circle: cancel"
                         : (I.modal == MD_DONE) ? "Triangle: back to Minecraft | X or Circle: close"
                                                   : "X or Circle: close";
        text(x + 48, y + h - 58, hint, 2, C_DIM);
    }
    g_listFooter = 1;
    draw_footer("X: Install | Cuad: Delete | Tri: Delete all | L2: Install all | L1/R1: Page | Opt: Refresh | Circ: Back");
    g_listFooter = 0;
}

// Menu de filtros y tema: tipo, version de Minecraft y color de la app.
static int filter_count() {
    int c = 0;
    for (int i = 0; i < A.catN; i++) if (item_passes_filters(A.cat[i])) c++;
    return c;
}

static void draw_filter() {
    draw_header("McMods - Filtros y tema");
    char val[5][64];
    snprintf(val[0], sizeof(val[0]), "%s", TYPE_LABEL[g_fType]);
    if (g_fVer[0]) snprintf(val[1], sizeof(val[1]), "%s.x", g_fVer);
    else snprintf(val[1], sizeof(val[1]), "%s", g_verN ? "Todas" : "Todas (aun sin versiones)");
    snprintf(val[2], sizeof(val[2]), "%s", GSORT_LABEL[g_fSort]);
    snprintf(val[3], sizeof(val[3]), "%s", SET_LABEL[g_fSet]);
    snprintf(val[4], sizeof(val[4]), "%s", THEMES[g_theme].name);
    static const char *lbl[5] = {"Tipo de add-on", "Version de Minecraft", "Ordenar por", "Mostrar", "Tema de color"};
    static const char *hint[5] = {"Texturas = resource packs. Addons = comportamiento, mobs, items.",
                                  "Solo packs hechos para esa version (1.21.x incluye 1.21.0, 1.21.50...).",
                                  "Descargas, fecha y tamano salen del catalogo (ejecuta Build catalog si faltan).",
                                  "Favorites: L2 in the list. New: latest uploads. Popular: most downloaded (60 of each).",
                                  "Cambia al instante y se guarda."};
    for (int i = 0; i < 5; i++) {
        int y = 112 + i * 128;
        bool sel = g_fRow == i;
        if (sel) {
            rrect(198, y - 2, 1524, 116, 22, C_ACCENT, mix(C_ACCENT, C_ACC2, 60));
            rrect(200, y, 1520, 112, 20, mix(C_SEL, C_TEXT, 8), C_SEL);
        } else glass(200, y, 1520, 112, 20, 38, 7);
        text(240, y + 12, lbl[i], 2, C_DIM);
        text(240, y + 44, val[i], 3, C_TEXT, 30);
        if (sel) text(1560, y + 44, "<  >", 3, C_TEXT);
        if (i == 4) {  // muestras de todos los temas
            for (int t = 0; t < NTHEMES; t++) {
                int sx = 700 + t * 62;
                if (t == g_theme) fill(sx - 4, y + 18, 54, 76, C_ACCENT);
                fill(sx, y + 22, 46, 68, C3(THEMES[t].bg2));
                fill(sx, y + 22, 46, 18, C3(THEMES[t].panel));
                fill(sx + 5, y + 50, 24, 26, C3(THEMES[t].acc));
                fill(sx + 33, y + 50, 9, 26, C3(THEMES[t].acc2));
            }
        }
    }
    char info[120];
    snprintf(info, sizeof(info), "%d de %d add-ons con este filtro", filter_count(), A.catN);
    text(200, 770, info, 3, C_OK);
    text(200, 820, hint[g_fRow], 2, C_DIM, 110);
    draw_footer("Arriba/Abajo: fila | Izq/Der: cambiar | X o Circulo: aplicar y volver | Triangulo: quitar filtros");
}

#include "ui2.h"
#include "upload.h"

// ---------- marca de agua del autor ----------
// Se dibuja al final de render(): sale en TODAS las pantallas (y en las grabaciones). Va en el hueco del encabezado,
// entre el titulo y el chip de "Fuente", para no tapar nada. Usa los colores del tema activo.
static void render() {
    gfx_begin();
    if (g_animBg && THEMES[g_theme].pat >= 5 && THEMES[g_theme].pat <= 7) anim_draw(THEMES[g_theme].pat, plat_ms(), false);
    else {
        if (g_bgTheme != g_theme) build_bg();
        if (g_vActive && g_vFront) { std::lock_guard<std::mutex> lk(g_vMx); memcpy(FB, g_vFront, (size_t)SCREEN_W * SCREEN_H * 4); }
        else if (g_bg) memcpy(FB, g_bg, (size_t)SCREEN_W * SCREEN_H * 4);
        else fill_vgrad(0, 0, SCREEN_W, SCREEN_H, C_BG, C_BG2);
    }
    if (A.scr == S_LIST) draw_list();
    else if (A.scr == S_KEYBOARD) draw_keyboard();
    else if (A.scr == S_INSTALL) draw_install();
    else if (A.scr == S_DETAIL) draw_detail();
    else if (A.scr == S_FILTER) draw_filter();
    else if (A.scr == S_SPLASH) draw_splash();
    else if (A.scr == S_HELP) draw_help();
    else if (A.scr == S_PREFS) draw_prefs();
    else if (A.scr == S_GUIDE) draw_guide();
    else if (A.scr == S_ABOUT) draw_about();
    else if (A.scr == S_UPLOAD) draw_upload();
    else draw_settings();
    draw_update_popup();
    if (g_vErr[0]) {  // aviso si un tema de video no pudo cargar
        static bool vlogged = false;
        if (!vlogged) { vlogged = true; app_log("%s", g_vErr); report_candidate(g_vErr); }
        int w = text_wr(g_vErr, 0, 0) + 40;
        rrect_a(40, 24, w, 40, 20, RGB(120, 20, 30), 220);
        text_px(60, 24, g_vErr, 0, 0, 40, C_TEXT, 0);
    }
    plat_present();
}

// ---------- trabajos de red (en un hilo, para no congelar la pantalla) ----------

struct Job {
    std::atomic<int> refs;       // 2: hilo de red + hilo principal; el ultimo lo libera
    std::atomic<int> finished;
    std::atomic<bool> cancel;
    std::atomic<long> done, total;
    int kind;                    // 1 = buscar, 2 = descargar
    int mode;                    // M_GITHUB o M_LAN
    char url[420];               // modo GitHub: URL completa
    Server srv;
    char path[320];
    char finalPath[400];
    int ok;
    char err[200];
    Item *items;
    int n;
    int page, pages;             // modo PC: pagina devuelta y total
    char *raw;                   // kind 4: JSON del detalle
    char id[24];                 // kind 4: add-on pedido
};
static Job *g_job = NULL;
static Item g_prevCat[MAX_ITEMS];  // catalogo anterior, para detectar novedades al actualizar
static int g_prevN = 0;

static void job_release(Job *j) {
    if (j->refs.fetch_sub(1) == 1) {
        free(j->raw);
        delete[] j->items;
        delete j;
    }
}

static bool job_progress(long done, long total, void *ctx) {
    Job *j = (Job *)ctx;
    j->done = done;
    j->total = total;
    return !j->cancel.load();
}

// Respuesta de la API de GitHub (releases/latest) -> un Item {name = version, summary, url del .pkg, size}
static int release_to_item(const char *js, Item *it) {
    memset(it, 0, sizeof(*it));
    const char *t = strstr(js, "\"tag_name\"");
    if (!t) return 0;
    t = strchr(t + 10, '"');  // comilla que abre el valor
    if (!t) return 0;
    t++;
    if (*t == 'v' || *t == 'V') t++;
    size_t k = 0;
    while (*t && *t != '"' && k + 1 < sizeof(it->name)) it->name[k++] = *t++;
    it->name[k] = 0;
    const char *b = strstr(js, "\"body\"");
    if (b && (b = strchr(b + 6, '"'))) {
        b++;
        k = 0;
        while (*b && *b != '"' && !(*b == '\\' && (b[1] == 'n' || b[1] == 'r')) && k + 1 < sizeof(it->summary)) it->summary[k++] = *b++;
        it->summary[k] = 0;
    }
    const char *p = js;
    while ((p = strstr(p, "\"browser_download_url\"")) != NULL) {
        const char *q = strchr(p + 22, '"');
        if (!q) break;
        q++;
        const char *e = strchr(q, '"');
        if (!e) break;
        size_t n = (size_t)(e - q);
        if (n > 4 && !strncasecmp(e - 4, ".pkg", 4) && n < sizeof(it->url)) {
            memcpy(it->url, q, n);
            it->url[n] = 0;
            const char *s = NULL, *w = js;  // el "size" del asset va justo antes de su browser_download_url
            while ((w = strstr(w, "\"size\"")) != NULL && w < p) { s = w; w += 6; }
            if (s) it->size = atol(s + 7);
            break;
        }
        p = e;
    }
    return it->name[0] && it->url[0] ? 1 : 0;
}

static void job_main(Job *j) {
    if (j->kind == 4 && j->mode == M_GITHUB) {  // descripcion completa en texto
        char *txt = NULL;
        long len = 0;
        if (fetch(j->url, &txt, &len, 12000, NULL, NULL, NULL, j->err, sizeof(j->err)) == 200) { j->raw = txt; j->ok = 1; }
        else free(txt);
    } else if (j->kind == 4) {  // detalle de un add-on (modo PC)
        char *json = NULL;
        long len = 0;
        if (http_get(j->srv, j->path, &json, &len, MAX_JSON, NULL, job_progress, j, j->err, sizeof(j->err)) == 200) {
            j->raw = json;
            j->ok = 1;
        } else free(json);
    } else if (j->kind == 1 || j->kind == 3 || j->kind == 5) {
        char *json = NULL;
        long len = 0;
        bool isCat = j->kind == 1 && j->mode == M_GITHUB && strstr(j->url, "catalog");
        char cpath[300];
        snprintf(cpath, sizeof(cpath), "%s/catalog_cache.json", plat_data_dir());
        auto cache_read = [&]() -> bool {
            FILE *cf = fopen(cpath, "rb");
            if (!cf) return false;
            fseek(cf, 0, SEEK_END);
            long sz = ftell(cf);
            fseek(cf, 0, SEEK_SET);
            if (sz < 100 || sz > MAX_JSON) { fclose(cf); return false; }
            json = (char *)malloc((size_t)sz + 1);
            if (!json) { fclose(cf); return false; }
            len = (long)fread(json, 1, (size_t)sz, cf);
            fclose(cf);
            json[len] = 0;
            return len == sz;
        };
        int st = -1;
        bool fromCache = false;
        if (isCat && g_cacheFirst && cache_read()) {
            st = 200; fromCache = true; g_cacheFirst = false; g_refreshSoon = true;
            char mp[300], src[300] = "";
            snprintf(mp, sizeof(mp), "%s/catalog_cache.src", plat_data_dir());
            if (FILE *mf = fopen(mp, "rb")) { size_t n = fread(src, 1, sizeof(src) - 1, mf); src[n] = 0; fclose(mf); }
            if (!strncmp(src, "http", 4)) { snprintf(A.catalogUrl, sizeof(A.catalogUrl), "%s", src); snprintf(j->url, sizeof(j->url), "%s", src); }
        }
        else {
            g_cacheFirst = false;
            st = (j->mode == M_GITHUB)
                     ? fetch(j->url, &json, &len, MAX_JSON, NULL, job_progress, j, j->err, sizeof(j->err))
                     : http_get(j->srv, j->path, &json, &len, MAX_JSON, NULL, job_progress, j, j->err, sizeof(j->err));
            if (isCat && st != 200 && !strcmp(j->url, CATALOG_URL) && strcmp(CATALOG_URL, CATALOG_FALLBACK_URL)) {
                // el catalogo principal no esta (o no responde): se usa el original y tambien se piden de ahi las miniaturas
                snprintf(j->url, sizeof(j->url), "%s", CATALOG_FALLBACK_URL);
                st = fetch(j->url, &json, &len, MAX_JSON, NULL, job_progress, j, j->err, sizeof(j->err));
                if (st == 200) snprintf(A.catalogUrl, sizeof(A.catalogUrl), "%s", CATALOG_FALLBACK_URL);
            }
            if (isCat && st == 200) {  // guardamos la copia para el proximo arranque (y de que catalogo es)
                if (FILE *wf = fopen(cpath, "wb")) { fwrite(json, 1, (size_t)len, wf); fclose(wf); }
                char mp[300];
                snprintf(mp, sizeof(mp), "%s/catalog_cache.src", plat_data_dir());
                if (FILE *mf = fopen(mp, "wb")) { fputs(j->url, mf); fclose(mf); }
            } else if (isCat && st != 200 && cache_read()) {  // sin internet: se usa la copia guardada
                st = 200; fromCache = true;
                snprintf(g_catNote, sizeof(g_catNote), "Offline: showing the saved catalog.");
            }
        }
        (void)fromCache;
        if (st == 200) {
            crumb("7 catalogo bajado");
            int icap = j->kind == 3 ? 8 : MAX_ITEMS;
            j->items = new Item[icap];
            j->n = parse_items(json, j->items, icap);
            crumb("8 catalogo leido");
            j->page = json_int(json, "\"page\":", 1);
            j->pages = json_int(json, "\"pages\":", 1);
            j->ok = 1;
        }
        if (j->kind == 3) {  // sin app_update.json en el repo: se mira la ultima Release de GitHub
            if (!j->items) j->items = new Item[8];
            if (j->n <= 0) {
                char *api = NULL;
                long al = 0;
                char e2[200] = "";
                int s2 = fetch(APP_RELEASE_API, &api, &al, 400000, NULL, NULL, NULL, e2, sizeof(e2));
                if (s2 == 200 && api) j->n = release_to_item(api, &j->items[0]);
                free(api);
                if (j->n > 0) j->ok = 1;
                else if (s2 == 200 || s2 == 404 || st == 200 || st == 404) { j->ok = 1; j->n = 0; }  // aun no hay nada publicado: no es un error
                else if (!j->err[0]) snprintf(j->err, sizeof(j->err), "%s", e2);
            }
        }
        free(json);
    } else {
        char part[420];
        snprintf(part, sizeof(part), "%s.part", j->finalPath);
        FILE *fp = fopen(part, "wb");
        if (!fp) {
            snprintf(j->err, sizeof(j->err), "No se pudo crear %s", part);
        } else {
            int st = (j->mode == M_GITHUB)
                         ? fetch(j->url, NULL, NULL, 0, fp, job_progress, j, j->err, sizeof(j->err))
                         : http_get(j->srv, j->path, NULL, NULL, 0, fp, job_progress, j, j->err, sizeof(j->err));
            if (st != 200 && strstr(j->finalPath, "/data/pkg/") && strcmp(j->url, APP_PKG_LATEST_URL)) {  // el enlace del JSON fallo: ultima Release
                fclose(fp);
                fp = fopen(part, "wb");
                if (fp) st = fetch(APP_PKG_LATEST_URL, NULL, NULL, 0, fp, job_progress, j, j->err, sizeof(j->err));
            }
            if (fp) fclose(fp);
            if (st != 200) {
                remove(part);
            } else {
                remove(j->finalPath);
                if (rename(part, j->finalPath) == 0) j->ok = 1;
                else snprintf(j->err, sizeof(j->err), "No se pudo renombrar a %s", j->finalPath);
            }
        }
    }
    j->finished = 1;
    job_release(j);
}

static Job *job_new(int kind) {
    Job *j = new Job();
    j->refs = 2;
    j->finished = 0;
    j->cancel = false;
    j->done = 0;
    j->total = 0;
    j->kind = kind;
    j->mode = A.mode;
    j->url[0] = 0;
    j->srv = A.srv;
    j->path[0] = 0;
    j->finalPath[0] = 0;
    j->ok = 0;
    j->err[0] = 0;
    j->items = NULL;
    j->n = 0;
    j->page = 1;
    j->pages = 1;
    j->raw = NULL;
    j->id[0] = 0;
    return j;
}

static void job_start(Job *j) {
    g_job = j;
    g_busyKind = j->kind;
    A.busy = true;
    A.jobStart = plat_ms();
    try {
        std::thread(job_main, j).detach();
    } catch (...) {
        g_job = NULL;
        A.busy = false;
        A.dlName[0] = 0;
        set_status(C_ERR, "No se pudo iniciar el hilo de red");
        job_release(j);
        job_release(j);
    }
}

static void lower_in_place(char *t) {
    for (; *t; t++) if (*t >= 'A' && *t <= 'Z') *t = (char)(*t + 32);
}

// Copia a la lista los add-ons del catalogo que coinciden con la busqueda (sin usar la red).
#include "favs.h"

#include "changes.h"

static void start_search(bool reload) {
    if (g_job) return;
    if (A.mode == M_GITHUB && A.catLoaded && !reload) { filter_catalog(); return; }
    Job *j = job_new(1);
    if (A.mode == M_GITHUB) {
        snprintf(j->url, sizeof(j->url), "%s", A.catalogUrl);
        if (!g_catSilent) set_status(C_TEXT, "Cargando catalogo...");
    } else {
        char enc[160];
        urlenc(A.query, enc, sizeof(enc));
        snprintf(j->path, sizeof(j->path), "/browse?q=%s&page=%d&sort=%s", enc, A.page < 1 ? 1 : A.page, SORT_KEY[A.sort]);
        if (A.catSel > 0 && A.catSel < g_catN) {
            size_t l = strlen(j->path);
            snprintf(j->path + l, sizeof(j->path) - l, "&cat=%s", g_cats[A.catSel].id);
        }
        set_status(C_TEXT, "Buscando...");
        th_clear_queue();
    }
    A.dlName[0] = 0;
    job_start(j);
}
static void start_search() { start_search(false); }

static bool g_bulk = false;
static int g_bulkTotal = 0, g_bulkDone = 0;
static int g_dlIdx = -1;  // indice (en A.items) de la descarga en curso

// Al abrir la app: borra de /data/pkg los McStore-X.pkg que ya estan instalados (version <= la actual),
// para que no queden en Package Installer despues de actualizar.
static void pkg_cleanup_cb(const char *name, void *) {
    int b[3] = {0, 0, 0}, a[3] = {0, 0, 0};
    int off = !strncmp(name, "McMods-", 7) ? 7 : !strncmp(name, "McStore-", 8) ? 8 : 0;
    if (!off || !strstr(name, ".pkg")) return;
    sscanf(name + off, "%d.%d.%d", &b[0], &b[1], &b[2]);
    sscanf(APP_VERSION, "%d.%d.%d", &a[0], &a[1], &a[2]);
    int cmp = 0;
    for (int i = 0; i < 3 && !cmp; i++) cmp = b[i] > a[i] ? 1 : (b[i] < a[i] ? -1 : 0);
    if (cmp <= 0) {
        char p[300];
        snprintf(p, sizeof(p), "/data/pkg/%s", name);
        remove(p);
    }
}
static void pkg_cleanup() { plat_listdir("/data/pkg", pkg_cleanup_cb, NULL); }

// ---------- actualizacion de la propia app (app_update.json junto a catalog.json) ----------
// Formato: [{"name":"1.01","summary":"que cambia","url":"McStore.pkg","size":123456}]
struct AppUpd { bool avail; char ver[32]; char url[420]; long size; };
static AppUpd g_upd = {false, "", "", 0};
static bool g_musDl = false;  // true si la descarga en curso es la musica propia
static bool g_pkgDl = false;  // true si la descarga en curso es el PKG de la app

#ifndef APP_UPDATE_URL
#define APP_UPDATE_URL "https://raw.githubusercontent.com/Mur3ed/McMods-Ps4/main/app_update.json"
#endif
static void check_app_update() {
    if (g_job) return;
    if (g_upd.avail) {
        // segunda pulsacion: bajar el PKG nuevo a /data/pkg (se instala luego desde Debug Settings > Package Installer)
        mkdir_p("/data/pkg");
        Job *j = job_new(2);
        j->mode = M_GITHUB;
        snprintf(j->finalPath, sizeof(j->finalPath), "/data/pkg/McMods-%s.pkg", g_upd.ver);
        snprintf(j->url, sizeof(j->url), "%s", g_upd.url);
        snprintf(A.dlName, sizeof(A.dlName), "McMods %s (PKG)", g_upd.ver);
        A.dlDone = 0;
        A.dlTotal = g_upd.size;
        g_bulk = false;
        g_dlIdx = -1;
        g_pkgDl = true;
        set_status(C_TEXT, "Descargando McMods %s...", g_upd.ver);
        job_start(j);
        return;
    }
    Job *j = job_new(3);
    j->mode = M_GITHUB;
    snprintf(j->url, sizeof(j->url), "%s", APP_UPDATE_URL);  // las actualizaciones salen del repo de McMods
    A.dlName[0] = 0;
    g_updCheck = true;
    if (!g_updSilent) set_status(C_TEXT, "Checking for updates...");
    job_start(j);
}

static void draw_update_popup() {
    if (!g_updPopup) return;
    for (int yy = 0; yy < SCREEN_H; yy++) blend_span(0, yy, SCREEN_W, RGB(3, 10, 22), 160);
    int w = 1300, h = 580, x = (SCREEN_W - w) / 2, y = (SCREEN_H - h) / 2 - 24;
    rrect(x - 2, y - 2, w + 4, h + 4, 40, RGB(130, 190, 255), RGB(90, 150, 235));
    rrect(x, y, w, h, 38, RGB(26, 56, 92), RGB(16, 38, 66));
    fcircle(x + 120, y + 128, 56, RGB(110, 180, 246));      // flecha hacia arriba dentro de un circulo
    for (int i = 0; i < 30; i++) fill(x + 120 - (i / 2 + 1), y + 100 + i, 2 * (i / 2 + 1), 1, C_TEXT);
    fill(x + 120 - 9, y + 128, 18, 30, C_TEXT);
    bool offer = g_updPopup == 1;
    const char *title = tr(offer ? "Update available" : "Update downloaded");
    text_px(x + 220, y + 54, title, 1, 3, 64, C_TEXT, w - 280);
    char l1[240], sz[24];
    if (offer) snprintf(l1, sizeof(l1), tr("McMods %s is out (you have %s)."), g_upd.ver, APP_VERSION);
    else snprintf(l1, sizeof(l1), tr("The new version was saved as %s."), g_updPath);
    text_px(x + 220, y + 130, l1, 0, 2, 42, C_TEXT, w - 280);
    int ty = y + 190;
    if (offer && g_updSummary[0]) { int n = wrap_text(x + 220, ty, g_updSummary, 0, 1, 34, mix(C_TEXT, C_DIM, 30), w - 280, 3); ty += n * 34 + 12; }
    if (offer && g_upd.size > 0) { fmt_size(g_upd.size, sz, sizeof(sz)); char l2[80]; snprintf(l2, sizeof(l2), tr("Download size: %s"), sz); text_px(x + 220, ty, l2, 0, 1, 34, mix(C_TEXT, C_DIM, 45), 0); ty += 44; }
    wrap_text(x + 220, ty + 6, offer ? "It will be saved on your PS4. Then install it from Settings > Debug Settings > Package Installer." : "Install it from Settings > Debug Settings > Package Installer, then open McMods again.", 0, 1, 34, C_TEXT, w - 280, 3);
    if (offer) {
        int bw = pill_btn(x + 220, y + h - 118, 70, 0, "", "Download now", true);
        pill_btn(x + 220 + bw + 24, y + h - 118, 70, 1, "", "Later", false);
    } else pill_btn(x + 220, y + h - 118, 70, 0, "", "OK", true);
}
static void input_update_popup(uint32_t p) {
    if (g_updPopup == 1) {
        if (p & BTN_CROSS) { g_updPopup = 0; check_app_update(); }  // con la version ya detectada, esto baja el PKG
        else if (p & (BTN_CIRCLE | BTN_OPTIONS)) { snprintf(g_updDismissed, sizeof(g_updDismissed), "%s", g_upd.ver); g_updPopup = 0; }
    } else if (p & (BTN_CROSS | BTN_CIRCLE | BTN_OPTIONS)) g_updPopup = 0;
}


// Musica propia: baja music/musica.wav del repo (la carpeta music/ del repo convierte solo un mp3 a ese WAV).
static void music_import() {
    if (g_job) return;
    if (A.mode != M_GITHUB) { set_status(C_DIM, "Importar musica solo funciona con la fuente GitHub."); return; }
    char dir[300];
    snprintf(dir, sizeof(dir), "%s/music", plat_data_dir());
    mkdir_p(dir);
    Job *j = job_new(2);
    snprintf(j->finalPath, sizeof(j->finalPath), "%s", g_auOwnPath);
    resolve_url(A.catalogUrl, "music/musica.wav", j->url, sizeof(j->url));
    snprintf(A.dlName, sizeof(A.dlName), "musica.wav");
    A.dlDone = 0;
    A.dlTotal = 0;
    g_bulk = false;
    g_dlIdx = -1;
    g_pkgDl = true;
    g_musDl = true;
    set_status(C_TEXT, "Descargando tu musica...");
    job_start(j);
}

// Descarga en cadena de todo lo marcado [NUEVO] / [ACTUALIZADO] (boton L2).

static int next_flagged() {
    for (int i = 0; i < A.n; i++)
        if ((A.items[i].flag == 1 || A.items[i].flag == 2) && (A.items[i].url[0] || A.mode == M_LAN)) return i;
    return -1;
}

static void start_download_idx(int idx) {
    if (g_job || idx < 0 || idx >= A.n) return;
    const Item &it = A.items[idx];
    if (A.mode == M_GITHUB && !it.url[0]) {
        set_status(C_ERR, "Esta entrada no tiene \"url\" en catalog.json");
        g_bulk = false;
        return;
    }
    g_dlIdx = idx;

    char fname[128], dir[256];
    safe_filename(it.file[0] ? it.file : it.name, fname, sizeof(fname));
    snprintf(dir, sizeof(dir), "%s/downloads", plat_data_dir());
    mkdir_p(dir);

    Job *j = job_new(2);
    snprintf(j->finalPath, sizeof(j->finalPath), "%s/%s", dir, fname);
    if (A.mode == M_GITHUB) snprintf(j->url, sizeof(j->url), "%s", it.url);
    else snprintf(j->path, sizeof(j->path), "/download/%s", it.id);
    snprintf(A.dlName, sizeof(A.dlName), "%s", it.name);
    A.dlDone = 0;
    A.dlTotal = it.size;
    if (g_bulk) set_status(C_TEXT, "Descargando %d de %d: %s", g_bulkDone + 1, g_bulkTotal, fname);
    else set_status(C_TEXT, "Descargando %s...", fname);
    job_start(j);
}

// Abre la pantalla de detalle del add-on seleccionado (en modo PC pide la descripcion completa).
static void open_detail() {
    if (A.n == 0) return;
    g_det = A.items[A.sel];
    snprintf(g_dVer, sizeof(g_dVer), "%s", g_det.vers[0] ? g_det.vers : g_det.ver);
    wrap_desc(g_det.summary, DCOLS);
    A.scr = S_DETAIL;
    set_status(C_DIM, "Pulsa X para descargar.");
    if (A.mode == M_GITHUB && g_det.img[0] && g_det.hasdesc && !g_job) {  // descripcion completa (desc/<img>.txt)
        Job *j = job_new(4);
        char rel[48];
        snprintf(rel, sizeof(rel), "desc/%s.txt", g_det.img);
        resolve_url(A.catalogUrl, rel, j->url, sizeof(j->url));
        snprintf(j->id, sizeof(j->id), "%s", g_det.id);
        A.dlName[0] = 0;
        job_start(j);
        return;
    }
    if (A.mode != M_LAN || g_job) return;
    th_request(g_det.id, THUMB_BIG);
    Job *j = job_new(4);
    char enc[48];
    urlenc(g_det.id, enc, sizeof(enc));
    snprintf(j->path, sizeof(j->path), "/detail/%s", enc);
    snprintf(j->id, sizeof(j->id), "%s", g_det.id);
    A.dlName[0] = 0;
    job_start(j);
}

static void start_download() {
    if (g_job || A.n == 0) return;
    g_bulk = false;
    start_download_idx(A.sel);
}

static void start_bulk() {
    if (g_job || A.n == 0) return;
    int c = 0;
    for (int i = 0; i < A.n; i++)
        if ((A.items[i].flag == 1 || A.items[i].flag == 2) && (A.items[i].url[0] || A.mode == M_LAN)) c++;
    if (!c) {
        if (A.mode == M_LAN) set_status(C_DIM, "No hay actualizaciones en esta pagina (solo se actualiza lo que ya descargaste).");
        else set_status(C_DIM, "No hay nada [NUEVO] ni [ACTUALIZADO]. Pulsa Options para buscar novedades en GitHub.");
        return;
    }
    g_bulk = true;
    g_bulkTotal = c;
    g_bulkDone = 0;
    start_download_idx(next_flagged());
}

// Se llama en cada fotograma: pasa el progreso a la pantalla y recoge el resultado.
static void job_poll() {
    Job *j = g_job;
    if (!j) return;
    A.dlDone = j->done.load();
    if (j->total.load() > 0) A.dlTotal = j->total.load();
    if (!j->finished.load()) return;

    if (j->kind == 4 && j->mode == M_GITHUB) {
        if (j->ok && j->raw && j->raw[0] && A.scr == S_DETAIL && !strcmp(g_det.id, j->id)) wrap_desc(j->raw, DCOLS);
    } else if (j->kind == 4) {
        if (j->ok && A.scr == S_DETAIL && !strcmp(g_det.id, j->id)) {
            char desc[2000];
            json_str(j->raw, "desc", desc, sizeof(desc), true);
            json_str(j->raw, "ver", g_dVer, sizeof(g_dVer));
            json_str(j->raw, "author", g_det.author, sizeof(g_det.author));
            json_str(j->raw, "upd", g_det.upd, sizeof(g_det.upd));
            g_det.dl = json_int(j->raw, "\"dl\":", (int)g_det.dl);
            if (desc[0]) wrap_desc(desc, DCOLS);
        } else if (!j->ok) {
            set_status(C_ERR, "No pude cargar la descripcion: %s", j->err);
        }
    } else if (j->kind == 5) {  // categorias del servidor
        if (j->ok && j->n > 0) {
            g_catN = 1;
            g_cats[0].id[0] = 0;
            snprintf(g_cats[0].name, sizeof(g_cats[0].name), "Todas");
            for (int i = 0; i < j->n && g_catN < MAX_CATS; i++) {
                snprintf(g_cats[g_catN].id, sizeof(g_cats[g_catN].id), "%s", j->items[i].id);
                snprintf(g_cats[g_catN].name, sizeof(g_cats[g_catN].name), "%s", j->items[i].name);
                g_catN++;
            }
        }
    } else if (j->kind == 3) {
        bool silent = g_updSilent;
        g_updCheck = false;
        g_updSilent = false;
        if (!j->ok) {
            if (!silent) set_status(C_ERR, "Could not check for updates: %s", j->err);
        } else if (j->n == 0) {
            { g_upd.avail = false; g_updHint[0] = 0; if (!silent) set_status(C_OK, "McMods %s is up to date (no newer version published yet).", APP_VERSION); }
        } else {
            const Item &u = j->items[0];
            int a[3] = {0, 0, 0}, b[3] = {0, 0, 0};
            sscanf(APP_VERSION, "%d.%d.%d", &a[0], &a[1], &a[2]);
            sscanf(u.name, "%d.%d.%d", &b[0], &b[1], &b[2]);
            int cmp = 0;
            for (int i = 0; i < 3 && !cmp; i++) cmp = b[i] > a[i] ? 1 : (b[i] < a[i] ? -1 : 0);
            if (cmp > 0 && u.url[0]) {
                g_upd.avail = true;
                snprintf(g_upd.ver, sizeof(g_upd.ver), "%s", u.name);
                resolve_url(j->url, u.url, g_upd.url, sizeof(g_upd.url));
                g_upd.size = u.size;
                snprintf(g_updHint, sizeof(g_updHint), "Update available: %s", u.name);
                snprintf(g_updSummary, sizeof(g_updSummary), "%s", u.summary);
                if (strcmp(g_updDismissed, g_upd.ver)) g_updPopupPending = true;
                set_status(C_OK, "New version %s available (you have %s): %s  Settings > Reset & Debug > Check for McMods update to download it.", u.name, APP_VERSION, u.summary);
            } else {
                g_upd.avail = false;
                g_updHint[0] = 0;
                if (!silent) set_status(C_OK, "McMods %s is up to date.", APP_VERSION);
            }
        }
    } else if (j->kind == 1) {
        if (j->ok && j->mode == M_GITHUB) {
            if (!A.cat) A.cat = new Item[MAX_ITEMS];
            g_prevN = A.catLoaded ? A.catN : 0;
            if (g_prevN > 0) memcpy(g_prevCat, A.cat, sizeof(Item) * (size_t)g_prevN);
            for (int i = 0; i < j->n; i++) {
                Item &it = j->items[i];
                if (!it.url[0] && it.file[0]) snprintf(it.url, sizeof(it.url), "addons/%s", it.file);
                if (!it.file[0] && it.url[0]) {
                    const char *b = strrchr(it.url, '/');
                    snprintf(it.file, sizeof(it.file), "%s", b ? b + 1 : it.url);
                }
                if (it.url[0]) {
                    char full[420];
                    resolve_url(j->url, it.url, full, sizeof(full));
                    snprintf(it.url, sizeof(it.url), "%s", full);
                }
                A.cat[i] = it;
            }
            int nNew = 0, nUpd = 0;
            bool wasLoaded = A.catLoaded;
            if (!wasLoaded) seen_load();
            // A.cat ya contiene lo nuevo: comparamos contra una copia de lo anterior
            mark_changes(A.cat, j->n, wasLoaded ? g_prevCat : NULL, wasLoaded ? g_prevN : 0, &nNew, &nUpd);
            seen_save(A.cat, j->n);
            A.catN = j->n;
            A.catLoaded = true;
            if (g_catNote[0]) { set_status(C_DIM, "%s", g_catNote); g_catNote[0] = 0; }
            build_ver_list();
            // Revision automatica sin novedades: no tocamos la lista que el usuario esta viendo.
            if (!(g_catSilent && wasLoaded && nNew + nUpd == 0)) filter_catalog();
            if (wasLoaded) {
                if (nNew + nUpd == 0) {
                    if (!g_catSilent) set_status(C_OK, "Catalogo al dia: %d add-on(s), sin novedades.", A.catN);
                } else set_status(C_OK, "GitHub has updates: %d new, %d updated. Options > Downloads & Cache > Update.", nNew, nUpd);
            } else if (nNew + nUpd > 0) {
                set_status(C_OK, "Desde la ultima vez: %d nuevo(s), %d actualizado(s).", nNew, nUpd);
            }
        } else if (j->ok) {
            memcpy(A.items, j->items, sizeof(Item) * (size_t)j->n);
            A.n = j->n;
            A.sel = A.top = 0;
            mark_got(A.items, A.n);
            A.page = j->page < 1 ? 1 : j->page;
            A.pages = j->pages < 1 ? 1 : j->pages;
            if (A.n) set_status(C_OK, "Pagina %d de %d. Pulsa X para ver el detalle.", A.page, A.pages);
            else set_status(C_DIM, "No hay resultados para esa busqueda.");
        } else if (g_catSilent && A.catLoaded) {
            // revision automatica fallida (sin internet, etc.): se ignora y se reintenta luego
        } else {
            A.n = 0;
            set_status(C_ERR, "Error: %s", j->err); sfx(SFX_ERROR);
        }
    } else {
        if (j->ok) {
            if (g_musDl) {
                if (audio_own_load()) { g_auMusic = 1; prefs_save(); set_status(C_OK, "Listo: ahora suena tu musica."); }
                else set_status(C_ERR, "No pude usar ese archivo: debe ser un WAV de 16 bits (music/musica.wav en el repo).");
            } else if (g_pkgDl) { set_status(C_OK, "PKG nuevo en %s: instalalo desde Debug Settings > Package Installer.", j->finalPath); snprintf(g_updPath, sizeof(g_updPath), "%s", j->finalPath); g_updPopup = 2; }
            else set_status(C_OK, "Guardado en %s", j->finalPath);
            if (!g_bulk) sfx(SFX_DONE);
            if (A.mode == M_LAN && !g_pkgDl && g_dlIdx >= 0 && g_dlIdx < A.n) {
                got_set(A.items[g_dlIdx]);
                A.items[g_dlIdx].flag = 3;
                if (!strcmp(g_det.id, A.items[g_dlIdx].id)) g_det.flag = 3;
            } else if (g_dlIdx >= 0 && g_dlIdx < A.n) {
                // ya descargado: quita la marca de nuevo/actualizado
                const char *k = item_key(A.items[g_dlIdx]);
                for (int i = 0; A.cat && i < A.catN; i++)
                    if (!strcmp(item_key(A.cat[i]), k)) A.cat[i].flag = 0;
                A.items[g_dlIdx].flag = 0;
            }
            if (g_bulk) g_bulkDone++;
            refresh_have();
            if (g_autoInst && !g_pkgDl && !g_bulk) {  // bajar e instalar: salta a la pantalla de instalar
                g_autoInst = false;
                const char *base = strrchr(j->finalPath, '/');
                base = base ? base + 1 : j->finalPath;
                I.modal = MD_NONE;
                install_rescan();
                I.top = 0;
                for (int i = 0; i < I.n; i++) if (!strcmp(I.rows[i].file, base)) I.sel = i;
                if (I.sel >= LIST_ROWS) I.top = I.sel - LIST_ROWS + 1;
                A.scr = S_INSTALL;
                install_begin(false, false);
            }
        } else {
            set_status(C_ERR, "Error: %s", j->err); sfx(SFX_ERROR);
            g_bulk = false;
            g_autoInst = false;
        }
    }
    A.busy = false;
    A.dlName[0] = 0;
    g_pkgDl = false;
    g_musDl = false;
    g_busyKind = 0;
    g_catSilent = false;
    g_job = NULL;
    job_release(j);
    if (g_bulk) {
        int nx = next_flagged();
        if (nx >= 0) start_download_idx(nx);
        else {
            g_bulk = false;
            set_status(C_OK, "Listo: %d add-on(s) descargado(s). Pulsa R2 para instalar.", g_bulkDone);
            sfx(SFX_DONE);
        }
    }
    static bool updAuto = false;
    if (!g_job && !g_bulk && A.scr == S_LIST) {
        if (A.mode == M_LAN && !g_catsTried) {  // categorias para el filtro del teclado
            g_catsTried = true;
            Job *c = job_new(5);
            snprintf(c->path, sizeof(c->path), "/categories");
            A.dlName[0] = 0;
            job_start(c);
        } else if (A.mode == M_GITHUB && A.catLoaded && !updAuto) {  // aviso de version nueva, sin molestar
            updAuto = true;
            g_updSilent = true;
            check_app_update();
            if (!g_job) g_updSilent = false;
        }
    }
}

// Abandona el trabajo actual. El hilo termina solo (o por timeout) y limpia lo suyo.
static void job_cancel() {
    Job *j = g_job;
    if (!j) return;
    j->cancel = true;
    g_bulk = false;
    g_job = NULL;
    g_busyKind = 0;
    A.busy = false;
    A.dlName[0] = 0;
    if (j->kind != 4 && j->kind != 5) set_status(C_DIM, "Cancelado.");
    g_updCheck = false;
    g_updSilent = false;
    g_catSilent = false;
    job_release(j);
}

#include "install_ui.h"

#include "input.h"
#include "settings_ui.h"
#include "guide_ui.h"

// ---------- main ----------

// Migas de pan: guarda en /data/mcstore/paso.txt el ultimo paso del arranque, para saber donde se cae si la app se cierra sola.
static void crumb(const char *what) {
    char p[300];
    snprintf(p, sizeof(p), "%s/paso.txt", plat_data_dir());
    FILE *f = fopen(p, "wb");
    if (!f) return;
    fprintf(f, "%s\n", what);
    fclose(f);
}

int main(void) {
    apply_theme(0);  // Aqua
    g_themePtr = &g_theme;
    (void)C_BAR;

    memset(&A, 0, sizeof(A));
    A.srv.ip[0] = 192; A.srv.ip[1] = 168; A.srv.ip[2] = 1; A.srv.ip[3] = 100;
    A.srv.port = 8080;
    A.mode = M_GITHUB;
    A.page = A.pages = 1;
    A.statusCol = C_DIM;

    if (!plat_init()) {
        // Sin video no hay nada que mostrar.
        for (;;) plat_sleep_ms(1000);
    }

    mkdir_p(plat_data_dir());
    crumb("1 video listo");
    ui_load();  // filtros y tema guardados
    {   // primera vez de McMods: tema Slate e ingles (se puede cambiar despues)
        char mk[200];
        snprintf(mk, sizeof(mk), "%s/mcmods.v3", plat_data_dir());
        bool d;
        long sz;
        if (!plat_stat(mk, &d, &sz)) {
            apply_theme(0);
            g_lang = 1;
            ui_save();
            FILE *f = fopen(mk, "wb");
            if (f) { fputs("1\n", f); fclose(f); }
        }
    }
    pkg_cleanup();
    fav_load();
    A.statusCol = C_DIM;
    got_load();
    crumb("2 ajustes cargados");
    config_load();
    source_load();
    prefs_load();
    crumb("3 preferencias cargadas");
    snprintf(g_auOwnPath, sizeof(g_auOwnPath), "%s/music/musica.wav", plat_data_dir());
    audio_own_load();
    crumb("4 musica propia");
    plat_audio_start(audio_render);
    crumb("5 audio iniciado");
#ifdef MCSTORE_NOSPLASH
    A.scr = S_LIST;  // pruebas en PC: sin inicio ni ayuda
#else
    A.scr = S_SPLASH;
    g_splashStart = plat_ms();
#endif
    start_search();
    crumb("6 buscando catalogo");
    uint64_t lastAuto = plat_ms();

    for (;;) {
        uint32_t p = poll_input();
        job_poll();
        // Cada AUTO_CHECK_MS, con la lista abierta y sin nada en curso, mira GitHub en silencio.
        if (!g_job && !g_bulk && !A.busy && A.scr == S_LIST && A.mode == M_GITHUB && A.catLoaded &&
            plat_ms() - lastAuto > AUTO_CHECK_MS) {
            lastAuto = plat_ms();
            g_catSilent = true;
            start_search(true);
            if (!g_job) g_catSilent = false;
        }
        if (g_refreshSoon && !g_job && !g_bulk && !A.busy && A.scr == S_LIST && A.mode == M_GITHUB && A.catLoaded) {  // copia guardada mostrada: revisar GitHub ya
            g_refreshSoon = false;
            g_catSilent = true;
            start_search(true);
            if (!g_job) g_catSilent = false;
            lastAuto = plat_ms();
        }
        // informes: envio automatico de fallos (maximo 5 por sesion y uno cada 2 minutos) y resultado del envio manual
        if (g_repPending && !g_repBusy && g_repSent < 5 && (g_repLast == 0 || plat_ms() - g_repLast > 120000)) {
            g_repPending = false;
            g_repLast = plat_ms();
            g_repSent++;
            snprintf(g_repLastReason, sizeof(g_repLastReason), "%s", g_repReason);
            report_send("error report", g_repReason, false);
        }
        if (g_repResultShow) { g_repResultShow = false; set_status(g_repResultOk ? C_OK : C_ERR, "%s", g_repResult); }
        {   // informes guardados porque no se pudieron enviar: se reintentan una vez por sesion
            static bool outboxTried = false;
            if (!outboxTried && A.catLoaded && A.scr == S_LIST && !g_repBusy.load()) {
                outboxTried = true;
                char op[300];
                outbox_path(op, sizeof(op));
                bool d;
                long sz;
                bool exp = false;
                if (plat_stat(op, &d, &sz) && sz > 20 && g_repBusy.compare_exchange_strong(exp, true)) {
                    try { std::thread(outbox_thread).detach(); } catch (...) { g_repBusy = false; }
                }
            }
        }
        {   // al abrir la app: mira (sin molestar) si hay una version nueva; si la hay, sale el aviso
            static bool launchCheck = false;
            if (!launchCheck && A.scr == S_LIST && !g_job && !g_bulk && !A.busy && plat_ms() > 4000) {
                launchCheck = true;
                g_updSilent = true;
                check_app_update();
                if (!g_job) g_updSilent = false;
            }
        }
        if (g_updPopupPending && A.scr == S_LIST && !g_updPopup && !g_job) { g_updPopupPending = false; g_updPopup = 1; }
        {   // precalienta la conexion con el servidor de descargas del add-on elegido: la descarga empieza al instante
            static int pwSel = -1;
            static uint64_t pwSince = 0, pwLast = 0;
            static std::atomic<bool> pwBusy(false);
            static char pwUrl[420];
            if ((A.scr == S_LIST || A.scr == S_DETAIL) && A.n > 0 && A.mode == M_GITHUB && !g_job) {
                uint64_t now = plat_ms();
                if (A.sel != pwSel) { pwSel = A.sel; pwSince = now; }
                else if (now - pwSince > 350 && now - pwLast > 40000 && !pwBusy.load() && A.items[A.sel].url[0]) {
                    pwLast = now;
                    pwBusy = true;
                    snprintf(pwUrl, sizeof(pwUrl), "%s", A.items[A.sel].url);
                    try { std::thread([]() { plat_https_prewarm(pwUrl); pwBusy = false; }).detach(); } catch (...) { pwBusy = false; }
                }
            }
        }
        if (g_updPopup) { input_update_popup(p); p = 0; }
        if (A.scr == S_SPLASH) input_splash(p);
        else if (A.scr == S_HELP) input_help(p);
        else if (A.scr == S_PREFS) input_prefs(p);
        else if (A.scr == S_GUIDE) input_guide(p);
        else if (A.scr == S_ABOUT) input_about(p);
        else if (A.scr == S_UPLOAD) input_upload(p);
        else if (A.busy && !quiet_job()) {
            if (p & BTN_CIRCLE) job_cancel();
        }
        else if (A.scr == S_FILTER) input_filter(p);
        else if (A.scr == S_DETAIL) input_detail(p);
        else if (A.scr == S_LIST) input_list(p);
        else if (A.scr == S_KEYBOARD) input_keyboard(p);
        else if (A.scr == S_INSTALL) input_install(p);
        else input_settings(p);
        render();
    }
    return 0;
}
