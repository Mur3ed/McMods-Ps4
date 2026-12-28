// Implementación para PS4 (OpenOrbis): video, mando y reloj.
#include "platform.h"

#include <orbis/libkernel.h>
#include <orbis/VideoOut.h>
#include <orbis/Pad.h>
#include <orbis/UserService.h>
#include <orbis/Http.h>
#include <orbis/Ssl.h>
#include <orbis/Net.h>
#include <orbis/Sysmodule.h>
#include <thread>
#include <mutex>
#include <emmintrin.h>
#include <stdlib.h>
#include <string.h>

#ifndef ORBIS_PAD_BUTTON_R3
#define ORBIS_PAD_BUTTON_R3 0x00000004
#endif
#ifndef ORBIS_PAD_BUTTON_TOUCH_PAD
#define ORBIS_PAD_BUTTON_TOUCH_PAD 0x00100000
#endif

static int g_video = -1;
static OrbisKernelEqueue g_eq;
static uint32_t *g_fb[2];
static uint32_t *g_sw = NULL;  // lienzo en RAM normal (cacheada): la memoria de video es de solo escritura para la CPU y leerla es lentisimo
static int g_cur = 0;
static int g_frame = 0;
static int g_pad = -1;

// ---------- red / HTTPS (mismos pasos que el ejemplo net_http de OpenOrbis) ----------
#define NET_POOLSIZE (4 * 1024)
// Memoria de SSL/HTTP: el error 0x809517D5 es SCE_SSL_ERROR_OUT_OF_MEMORY (la pool de SSL se queda corta cuando hay
// varias conexiones HTTPS a la vez: catalogo, miniaturas y descargas). Pools mas grandes que las del ejemplo.
#undef SSL_POOLSIZE
#define SSL_POOLSIZE (2 * 1024 * 1024)
#undef LIBHTTP_POOLSIZE
#define LIBHTTP_POOLSIZE (2 * 1024 * 1024)
static int g_netMem = 0, g_httpCtx = 0, g_sslCtx = 0;
static bool g_httpOk = false;

static int skip_ssl_callback(int, unsigned int, void *const[], int, void *) {
    return 1;  // aceptar el certificado (la PS4 trae autoridades antiguas)
}

static bool https_init() {
    if (sceSysmoduleLoadModuleInternal(ORBIS_SYSMODULE_INTERNAL_NET) < 0) return false;
    if (sceSysmoduleLoadModuleInternal(ORBIS_SYSMODULE_INTERNAL_HTTP) < 0) return false;
    if (sceSysmoduleLoadModuleInternal(ORBIS_SYSMODULE_INTERNAL_SSL) < 0) return false;
    sceNetInit();
    int r = sceNetPoolCreate("mcstoreNet", NET_POOLSIZE, 0);
    if (r < 0) return false;
    g_netMem = r;
    r = sceSslInit(SSL_POOLSIZE);
    if (r < 0) return false;
    g_sslCtx = r;
    r = sceHttpInit(g_netMem, g_sslCtx, LIBHTTP_POOLSIZE);
    if (r < 0) return false;
    g_httpCtx = r;
    return true;
}

struct HttpIds {
    int tpl = 0, conn = 0, req = 0;
    ~HttpIds() {
        if (req > 0) sceHttpDeleteRequest(req);
        if (conn > 0) sceHttpDeleteConnection(conn);
        if (tpl > 0) sceHttpDeleteTemplate(tpl);
    }
};

// ---- conexiones HTTPS reutilizables (keep-alive): evita repetir el saludo TLS en cada miniatura / archivo ----
struct PConn { int tpl = 0, conn = 0; char host[96] = ""; uint64_t last = 0; bool busy = false; };
static PConn g_pc[5];
static std::mutex g_pcMx;
extern "C" int mc_SetRecvTimeOut(int id, uint32_t usec) __asm__("sceHttpSetRecvTimeOut");
extern "C" int mc_SetAutoRedirect(int id, int enable) __asm__("sceHttpSetAutoRedirect");

static bool url_origin(const char *url, char *out, size_t cap) {
    const char *p = strstr(url, "://");
    if (!p) return false;
    p += 3;
    const char *e = strchr(p, '/');
    size_t n = e ? (size_t)(e - url) : strlen(url);
    if (n + 1 > cap) return false;
    memcpy(out, url, n);
    out[n] = 0;
    return true;
}
static void pc_drop(PConn &c) {
    if (c.conn > 0) sceHttpDeleteConnection(c.conn);
    if (c.tpl > 0) sceHttpDeleteTemplate(c.tpl);
    c.tpl = c.conn = 0;
    c.host[0] = 0;
}
static PConn *pc_take(const char *url, bool fresh, bool *reused, char *err, size_t errcap) {
    char host[96];
    if (!url_origin(url, host, sizeof(host))) { snprintf(err, errcap, "URL invalida"); return NULL; }
    std::lock_guard<std::mutex> lk(g_pcMx);
    uint64_t now = sceKernelGetProcessTime() / 1000u;
    for (auto &c : g_pc)
        if (!c.busy && c.conn > 0 && !strcmp(c.host, host)) {
            if (!fresh && now - c.last < 55000) { c.busy = true; *reused = true; return &c; }
            pc_drop(c);
        }
    PConn *slot = NULL;
    for (auto &c : g_pc) if (!c.busy && c.conn <= 0) { slot = &c; break; }
    if (!slot) {
        for (auto &c : g_pc) if (!c.busy && (!slot || c.last < slot->last)) slot = &c;
        if (!slot) { snprintf(err, errcap, "demasiadas conexiones a la vez"); return NULL; }
        pc_drop(*slot);
    }
    slot->tpl = sceHttpCreateTemplate(g_httpCtx, "Mozilla/5.0 (PLAYSTATION 4; 1.00)", ORBIS_HTTP_VERSION_1_1, 1);
    if (slot->tpl < 0) { snprintf(err, errcap, "HTTP: plantilla 0x%08X", (unsigned)slot->tpl); slot->tpl = 0; return NULL; }
    sceHttpsSetSslCallback(slot->tpl, skip_ssl_callback, NULL);
    sceHttpSetResolveTimeOut(slot->tpl, 15 * 1000 * 1000);
    sceHttpSetConnectTimeOut(slot->tpl, 15 * 1000 * 1000);
    sceHttpSetSendTimeOut(slot->tpl, 30 * 1000 * 1000);
    mc_SetRecvTimeOut(slot->tpl, 30 * 1000 * 1000);
    mc_SetAutoRedirect(slot->tpl, 1);  // los PKG de GitHub Releases pasan por una redireccion
    slot->conn = sceHttpCreateConnectionWithURL(slot->tpl, url, 1);
    if (slot->conn < 0) { snprintf(err, errcap, "no se pudo conectar (0x%08X)", (unsigned)slot->conn); slot->conn = 0; pc_drop(*slot); return NULL; }
    snprintf(slot->host, sizeof(slot->host), "%s", host);
    slot->busy = true;
    *reused = false;
    return slot;
}
static void pc_put(PConn *c, bool keep) {
    std::lock_guard<std::mutex> lk(g_pcMx);
    if (!keep) pc_drop(*c);
    c->busy = false;
    c->last = sceKernelGetProcessTime() / 1000u;
}

// Una peticion GET. Devuelve el codigo HTTP; -1 error; -2 = la conexion reutilizada ya no servia (repetir con una nueva).
static int https_get_once(const char *url, char **out_buf, long *out_len, long max_len, FILE *fp,
                          PlatProgressCb cb, void *ctx, char *err, size_t errcap, bool *partial, bool *cancelled, bool fresh) {
    *partial = false; *cancelled = false;
    bool reused = false;
    PConn *c = pc_take(url, fresh, &reused, err, errcap);
    if (!c) return -1;
    int req = sceHttpCreateRequestWithURL(c->conn, ORBIS_METHOD_GET, url, 0);
    if (req < 0) { snprintf(err, errcap, "peticion invalida (0x%08X)", (unsigned)req); pc_put(c, false); return reused ? -2 : -1; }
    int r = sceHttpSendRequest(req, NULL, 0);
    if (r < 0) {
        snprintf(err, errcap, "sin respuesta (0x%08X): revisa tu internet", (unsigned)r);
        sceHttpDeleteRequest(req); pc_put(c, false);
        return reused ? -2 : -1;
    }
    int32_t status = 0;
    if (sceHttpGetStatusCode(req, &status) < 0) { snprintf(err, errcap, "respuesta HTTP invalida"); sceHttpDeleteRequest(req); pc_put(c, false); return reused ? -2 : -1; }
    if (status != 200) { snprintf(err, errcap, "el servidor respondio HTTP %d", (int)status); sceHttpDeleteRequest(req); pc_put(c, false); return status; }

    long total = -1;
    int lenType = 0;
    uint64_t lenVal = 0;
    if (sceHttpGetResponseContentLength(req, &lenType, &lenVal) >= 0 && lenType == ORBIS_HTTP_CONTENTLEN_EXIST) total = (long)lenVal;

    char *buf = NULL;
    long got = 0;
    if (out_buf) {
        long cap = (total > 0 && total < max_len) ? total : max_len;  // reserva lo justo cuando se conoce el tamano
        buf = (char *)malloc((size_t)cap + 1);
        if (!buf) { snprintf(err, errcap, "sin memoria"); sceHttpDeleteRequest(req); pc_put(c, false); return -1; }
        max_len = cap;
    }
    char *chunk = (char *)malloc(256 * 1024);
    if (!chunk) { free(buf); snprintf(err, errcap, "sin memoria"); sceHttpDeleteRequest(req); pc_put(c, false); return -1; }

    bool ok = true;
    long last_cb = 0;
    for (;;) {
        int n = sceHttpReadData(req, chunk, 256 * 1024);
        if (n < 0) { snprintf(err, errcap, "conexion interrumpida (0x%08X)", (unsigned)n); ok = false; break; }
        if (n == 0) break;
        if (buf) {
            if (got + n > max_len) { snprintf(err, errcap, "respuesta demasiado grande"); ok = false; break; }
            memcpy(buf + got, chunk, (size_t)n);
        } else if (fwrite(chunk, 1, (size_t)n, fp) != (size_t)n) {
            snprintf(err, errcap, "error al escribir el archivo (disco lleno?)");
            ok = false;
            break;
        }
        got += n;
        if (fp) *partial = true;
        if (cb && (got - last_cb >= 32768 || (total >= 0 && got >= total))) {
            last_cb = got;
            if (!cb(got, total, ctx)) { snprintf(err, errcap, "descarga cancelada"); ok = false; *cancelled = true; break; }
        }
    }
    free(chunk);
    sceHttpDeleteRequest(req);
    if (ok && total >= 0 && got < total) { snprintf(err, errcap, "descarga incompleta (%ld de %ld bytes)", got, total); ok = false; }
    pc_put(c, ok);  // si algo fallo la conexion se descarta; si fue bien se queda abierta para la siguiente peticion
    if (!ok) { free(buf); return -1; }
    if (out_buf) { buf[got] = 0; *out_buf = buf; *out_len = got; }
    return 200;
}

// raw.githubusercontent.com/<usuario>/<repo>/<rama>/<ruta>  ->  cdn.jsdelivr.net/gh/<usuario>/<repo>@<rama>/<ruta>
static bool github_mirror(const char *url, char *out, size_t cap) {
    const char *pre = "https://raw.githubusercontent.com/";
    if (strncmp(url, pre, strlen(pre))) return false;
    char tmp[700];
    snprintf(tmp, sizeof(tmp), "%s", url + strlen(pre));
    char *u = tmp, *r = strchr(u, '/');
    if (!r) return false;
    *r++ = 0;
    char *b = strchr(r, '/');
    if (!b) return false;
    *b++ = 0;
    char *path = strchr(b, '/');
    if (!path) return false;
    *path++ = 0;
    snprintf(out, cap, "https://cdn.jsdelivr.net/gh/%s/%s@%s/%s", u, r, b, path);
    return true;
}

int plat_https_get(const char *url, char **out_buf, long *out_len, long max_len,
                   FILE *fp, PlatProgressCb cb, void *ctx, char *err, size_t errcap) {
    if (!g_httpOk) { snprintf(err, errcap, "no se pudo iniciar la red HTTPS"); return -1; }
    int rc = -1;
    bool partialAny = false;
    for (int attempt = 0; attempt < 3; attempt++) {
        bool partial = false, canc = false;
        rc = https_get_once(url, out_buf, out_len, max_len, fp, cb, ctx, err, errcap, &partial, &canc, attempt > 0);
        if (rc == -2) rc = https_get_once(url, out_buf, out_len, max_len, fp, cb, ctx, err, errcap, &partial, &canc, true);
        if (rc == 200 || canc) return rc;
        partialAny = partialAny || partial;
        bool transient = rc == -1 || rc == -2 || rc == 429 || rc >= 500;
        if (!transient || (partial && fp)) break;  // 404/403... o un archivo a medias: no se repite
        sceKernelUsleep(attempt == 0 ? 400000u : 1200000u);
    }
    char mirror[800];
    if (rc != 404 && !(partialAny && fp) && github_mirror(url, mirror, sizeof(mirror))) {  // plan B: espejo de GitHub (jsDelivr)
        char e2[160];
        bool p2 = false, c2 = false;
        int rc2 = https_get_once(mirror, out_buf, out_len, max_len, fp, cb, ctx, e2, sizeof(e2), &p2, &c2, true);
        if (rc2 == 200) return 200;
    }
    return rc;
}

// Salir del sandbox de la app para poder leer /app_tmp (donde Minecraft monta sus datos).
// Mismo metodo que Homebrew Store (LightningMods/PS4-Store, GPLv3): se carga Media/jb.prx y se llama jailbreak_me().
static int g_jb = -100;
static void jailbreak_try() {
    int m = sceKernelLoadStartModule("/app0/Media/jb.prx", 0, NULL, 0, 0, 0);
    if (m < 0) { g_jb = m; return; }
    int (*fn)(void) = NULL;
    if (sceKernelDlsym(m, "jailbreak_me", (void **)&fn) < 0 || !fn) { g_jb = -101; return; }
    g_jb = fn();
}
int plat_jb_status() { return g_jb; }

// Oculta la pantalla de inicio del sistema (si el paquete trae pic1.png tapa la app hasta que se pida).
extern "C" int32_t mcs_hide_splash(void) __asm__("sceSystemServiceHideSplashScreen");

static const char *MEDIA_NAMES[4] = {"bg_overworld.bin", "bg_nether.bin", "bg_aether.bin", "bg_end.bin"};
static int g_mediaFd[4] = {-1, -1, -1, -1}, g_mediaErr[4] = {-1, -1, -1, -1};
static void media_open(int k) {
    // Tras el jailbreak /app0 deja de verse: por eso se abren ANTES; si fallara, se prueban las rutas reales del sandbox.
    static const char *FMT[3] = {"/app0/Media/%s", "/mnt/sandbox/MCMD00022_000/app0/Media/%s", "/mnt/sandbox/pfsmnt/MCMD00022-app0/Media/%s"};
    for (int i = 0; i < 3; i++) {
        char p[160];
        snprintf(p, sizeof(p), FMT[i], MEDIA_NAMES[k]);
        int fd = sceKernelOpen(p, 0, 0);
        if (fd >= 0) { g_mediaFd[k] = fd; return; }
        g_mediaErr[k] = fd;
    }
}
int plat_media_fd(int k) {
    if (k < 0 || k > 3) return -1;
    if (g_mediaFd[k] < 0) media_open(k);
    return g_mediaFd[k] >= 0 ? g_mediaFd[k] : g_mediaErr[k];
}

bool plat_init() {
    for (int k = 0; k < 4; k++) media_open(k);  // antes del jailbreak
    jailbreak_try();  // si falla no es fatal: la app sigue, pero no podra instalar en Minecraft
    g_video = sceVideoOutOpen(ORBIS_VIDEO_USER_MAIN, ORBIS_VIDEO_OUT_BUS_MAIN, 0, 0);
    if (g_video < 0) return false;

    if (sceKernelCreateEqueue(&g_eq, "mcstore flip") < 0) return false;
    sceVideoOutAddFlipEvent(g_eq, g_video, 0);

    // Memoria de video: 2 buffers de 1920x1080x4 (~16,6 MB) dentro de 32 MB alineados a 2 MB.
    const size_t fbSize = (size_t)SCREEN_W * SCREEN_H * 4;
    const size_t total = 0x2000000;
    const size_t align = 0x200000;
    off_t off = 0;
    if (sceKernelAllocateDirectMemory(0, sceKernelGetDirectMemorySize(), total, align, 3, &off) < 0) return false;
    void *mem = NULL;
    if (sceKernelMapDirectMemory(&mem, total, 0x33, 0, off, align) < 0) return false;

    g_fb[0] = (uint32_t *)mem;
    g_fb[1] = (uint32_t *)((char *)mem + fbSize);
    {   // lienzo de trabajo alineado a 64 bytes
        void *raw = malloc(fbSize + 64);
        if (!raw) return false;
        g_sw = (uint32_t *)(((uintptr_t)raw + 63) & ~(uintptr_t)63);
        memset(g_sw, 0, fbSize);
    }

    OrbisVideoOutBufferAttribute attr;
    sceVideoOutSetBufferAttribute(&attr, 0x80000000, 1, 0, SCREEN_W, SCREEN_H, SCREEN_W);
    void *addrs[2] = {g_fb[0], g_fb[1]};
    if (sceVideoOutRegisterBuffers(g_video, 0, addrs, 2, &attr) != 0) return false;
    sceVideoOutSetFlipRate(g_video, 0);
    mcs_hide_splash();

    g_httpOk = https_init();  // si falla, solo el modo GitHub queda sin red

    // Mando del usuario principal.
    if (scePadInit() != 0) return false;
    OrbisUserServiceInitializeParams p;
    p.priority = ORBIS_KERNEL_PRIO_FIFO_LOWEST;
    sceUserServiceInitialize(&p);
    int32_t uid = 0;
    sceUserServiceGetInitialUser(&uid);
    g_pad = scePadOpen(uid, 0, 0, NULL);
    return g_pad >= 0;
}

uint32_t plat_buttons() {
    OrbisPadData d;
    if (g_pad < 0 || scePadReadState(g_pad, &d) != 0) return 0;
    uint32_t b = d.buttons, m = 0;
    if (b & ORBIS_PAD_BUTTON_UP) m |= BTN_UP;
    if (b & ORBIS_PAD_BUTTON_DOWN) m |= BTN_DOWN;
    if (b & ORBIS_PAD_BUTTON_LEFT) m |= BTN_LEFT;
    if (b & ORBIS_PAD_BUTTON_RIGHT) m |= BTN_RIGHT;
    if (b & ORBIS_PAD_BUTTON_CROSS) m |= BTN_CROSS;
    if (b & ORBIS_PAD_BUTTON_CIRCLE) m |= BTN_CIRCLE;
    if (b & ORBIS_PAD_BUTTON_SQUARE) m |= BTN_SQUARE;
    if (b & ORBIS_PAD_BUTTON_TRIANGLE) m |= BTN_TRIANGLE;
    if (b & ORBIS_PAD_BUTTON_L1) m |= BTN_L1;
    if (b & ORBIS_PAD_BUTTON_R1) m |= BTN_R1;
    if (b & ORBIS_PAD_BUTTON_OPTIONS) m |= BTN_OPTIONS;
    if (b & ORBIS_PAD_BUTTON_R2) m |= BTN_R2;
    if (b & ORBIS_PAD_BUTTON_L2) m |= BTN_L2;
    if (b & ORBIS_PAD_BUTTON_L3) m |= BTN_L3;
    if (b & ORBIS_PAD_BUTTON_R3) m |= BTN_R3;
    if (b & ORBIS_PAD_BUTTON_TOUCH_PAD) m |= BTN_TOUCH;
    // stick izquierdo como cruceta (zona muerta amplia para que no se mueva solo)
    if (d.leftStick.y < 50) m |= BTN_UP;
    if (d.leftStick.y > 205) m |= BTN_DOWN;
    if (d.leftStick.x < 50) m |= BTN_LEFT;
    if (d.leftStick.x > 205) m |= BTN_RIGHT;
    return m;
}

uint32_t *plat_framebuffer() { return g_sw; }

// Copia el lienzo a la memoria de video con escrituras en bloque (rapido); nunca se lee de la memoria de video.
static void copy_to_video(uint32_t *dst, const uint32_t *src) {
    const size_t bytes = (size_t)SCREEN_W * SCREEN_H * 4;
    const __m128i *sp = (const __m128i *)src;
    __m128i *dp = (__m128i *)dst;
    for (size_t i = 0; i < bytes / 16; i += 4) {
        __m128i a = _mm_load_si128(sp + i), b = _mm_load_si128(sp + i + 1), c = _mm_load_si128(sp + i + 2), e = _mm_load_si128(sp + i + 3);
        _mm_stream_si128(dp + i, a); _mm_stream_si128(dp + i + 1, b); _mm_stream_si128(dp + i + 2, c); _mm_stream_si128(dp + i + 3, e);
    }
    _mm_sfence();
}

void plat_present() {
    copy_to_video(g_fb[g_cur], g_sw);
    static bool splashHidden = false;
    if (!splashHidden) { splashHidden = true; mcs_hide_splash(); }
    sceVideoOutSubmitFlip(g_video, g_cur, ORBIS_VIDEO_OUT_FLIP_VSYNC, g_frame);
    for (;;) {
        OrbisVideoOutFlipStatus st;
        sceVideoOutGetFlipStatus(g_video, &st);
        if (st.flipArg == g_frame) break;
        OrbisKernelEvent evt;
        int count;
        if (sceKernelWaitEqueue(g_eq, &evt, 1, &count, 0) != 0) break;
    }
    g_frame++;
    g_cur ^= 1;
}

void plat_sleep_ms(int ms) { sceKernelUsleep((uint32_t)ms * 1000u); }
uint64_t plat_ms() { return sceKernelGetProcessTime() / 1000u; }
const char *plat_data_dir() { return "/data/mcstore"; }
const char *plat_apptmp_dir() { return "/app_tmp"; }

bool plat_stat(const char *path, bool *isDir, long *size) {
    OrbisKernelStat st;
    if (sceKernelStat(path, &st) < 0) return false;
    *isDir = (st.st_mode & 0170000) == 0040000;
    *size = (long)st.st_size;
    return true;
}

// Listado de carpetas con las llamadas del kernel (la PS4 es FreeBSD 9: struct dirent antigua).
bool plat_listdir(const char *path, PlatDirCb cb, void *ctx) {
    int fd = sceKernelOpen(path, 0x00020000 /* O_RDONLY | O_DIRECTORY */, 0);
    if (fd < 0) return false;
    char *buf = (char *)malloc(8192);
    if (!buf) { sceKernelClose(fd); return false; }
    for (;;) {
        int n = sceKernelGetdents(fd, buf, 8192);
        if (n <= 0) break;
        int off = 0;
        while (off + 8 <= n) {
            // d_fileno (4) | d_reclen (2) | d_type (1) | d_namlen (1) | d_name
            unsigned short reclen = *(unsigned short *)(buf + off + 4);
            unsigned char namlen = *(unsigned char *)(buf + off + 7);
            if (reclen < 8) break;
            char name[256];
            if (namlen > 255) namlen = 255;
            memcpy(name, buf + off + 8, namlen);
            name[namlen] = 0;
            if (strcmp(name, ".") && strcmp(name, "..")) cb(name, ctx);
            off += reclen;
        }
    }
    free(buf);
    sceKernelClose(fd);
    return true;
}

// Declaraciones propias (con nombre de simbolo real) para no depender de la version de la cabecera
// SystemService.h del toolchain: en algunas versiones estas funciones estan declaradas como void.
struct McLncAppParam {
    uint32_t size;
    uint32_t user_id;
    uint32_t app_opt;
    uint64_t crash_report;
    uint32_t flag;
};
extern "C" int32_t mcs_big_app_id(void) __asm__("sceSystemServiceGetAppIdOfBigApp");
extern "C" int32_t mcs_launch_app(const char *title_id, const char *argv[], McLncAppParam *param) __asm__("sceSystemServiceLaunchApp");

// El juego grande (Minecraft) queda suspendido en segundo plano cuando se abre McStore desde el menu.
// mcs_big_app_id devuelve el AppId del juego, o un valor <= 0 si no hay ninguno. SIN PROBAR en consola real.
bool plat_game_in_background() { return mcs_big_app_id() > 0; }

int plat_resume_game(const char *cusa) {
    McLncAppParam p;
    memset(&p, 0, sizeof(p));
    p.size = sizeof(p);
    int32_t uid = 0;
    sceUserServiceGetInitialUser(&uid);
    p.user_id = (uint32_t)uid;
    return mcs_launch_app(cusa, NULL, &p);
}
int plat_big_app_id() { return mcs_big_app_id(); }

extern "C" {
int sceAudioOutInit(void);
int sceAudioOutOpen(int userId, int type, int index, unsigned len, unsigned freq, unsigned param);
int sceAudioOutClose(int handle);
int sceAudioOutOutput(int handle, const void *ptr);
}

// ---------- audio (hilo propio; abre el puerto solo mientras hay sonido) ----------
static bool (*s_auRender)(int16_t *, int) = nullptr;

static void *audio_thread(void *) {
    static int16_t buf[256];
    int h = -1;
    uint64_t idleSince = 0, retryAt = 0;
    sceAudioOutInit();
    for (;;) {
        bool snd = s_auRender ? s_auRender(buf, 256) : false;
        if (!snd) {
            if (h >= 0) {
                if (plat_ms() - idleSince > 1500) { sceAudioOutClose(h); h = -1; }
                else sceAudioOutOutput(h, buf);  // silencio: mantiene el ritmo
            }
            if (h < 0) sceKernelUsleep(15000);
            continue;
        }
        idleSince = plat_ms();
        if (h < 0) {
            if (plat_ms() < retryAt) { sceKernelUsleep(15000); continue; }
            // usuario sistema (0xFF), puerto MAIN (0), formato S16 mono (0)
            h = sceAudioOutOpen(0xFF, 0, 0, 256, 48000, 0);
            if (h < 0) { h = -1; retryAt = plat_ms() + 3000; continue; }
        }
        sceAudioOutOutput(h, buf);
    }
    return nullptr;
}

void plat_audio_start(bool (*render)(int16_t *, int)) {
    if (s_auRender) return;
    s_auRender = render;
    try { std::thread(audio_thread, (void *)nullptr).detach(); } catch (...) { s_auRender = nullptr; }
}

// ---------- PUT https con cabecera Authorization (para publicar packs en GitHub) ----------
// Se enlaza por nombre de simbolo para no depender de como se llame la constante/firma en la cabecera del SDK.
extern "C" int mc_AddReqHeader(int id, const char *name, const char *value, unsigned mode) __asm__("sceHttpAddRequestHeader");

int plat_https_put(const char *url, const char *token, const char *body, long blen, char *resp, size_t respcap, char *err, size_t errcap) {
    if (!g_httpOk) { snprintf(err, errcap, "no se pudo iniciar la red HTTPS"); return -1; }
    if (resp && respcap) resp[0] = 0;
    HttpIds h;
    h.tpl = sceHttpCreateTemplate(g_httpCtx, "McStore/1.0 (PLAYSTATION 4)", ORBIS_HTTP_VERSION_1_1, 1);
    if (h.tpl < 0) { snprintf(err, errcap, "HTTP: plantilla 0x%08X", (unsigned)h.tpl); h.tpl = 0; return -1; }
    sceHttpsSetSslCallback(h.tpl, skip_ssl_callback, NULL);
    sceHttpSetResolveTimeOut(h.tpl, 15 * 1000 * 1000);
    sceHttpSetConnectTimeOut(h.tpl, 15 * 1000 * 1000);
    h.conn = sceHttpCreateConnectionWithURL(h.tpl, url, 1);
    if (h.conn < 0) { snprintf(err, errcap, "no se pudo conectar (0x%08X)", (unsigned)h.conn); h.conn = 0; return -1; }
    h.req = sceHttpCreateRequestWithURL(h.conn, (decltype(ORBIS_METHOD_GET))4 /* PUT */, url, (uint64_t)blen);
    if (h.req < 0) { snprintf(err, errcap, "peticion invalida (0x%08X)", (unsigned)h.req); h.req = 0; return -1; }
    char auth[300];
    snprintf(auth, sizeof(auth), "Bearer %s", token);
    mc_AddReqHeader(h.req, "Authorization", auth, 0);
    mc_AddReqHeader(h.req, "Accept", "application/vnd.github+json", 0);
    mc_AddReqHeader(h.req, "Content-Type", "application/json", 0);
    int r = sceHttpSendRequest(h.req, body, (size_t)blen);
    if (r < 0) { snprintf(err, errcap, "sin respuesta (0x%08X): revisa tu internet", (unsigned)r); return -1; }
    int32_t status = 0;
    if (sceHttpGetStatusCode(h.req, &status) < 0) { snprintf(err, errcap, "respuesta HTTP invalida"); return -1; }
    if (resp && respcap > 1) {
        long got = 0;
        for (;;) {
            char tmp[1024];
            int n = sceHttpReadData(h.req, tmp, sizeof(tmp));
            if (n <= 0) break;
            if (got + n < (long)respcap - 1) { memcpy(resp + got, tmp, (size_t)n); got += n; }
        }
        resp[got] = 0;
    }
    return (int)status;
}

int plat_ro_open(const char *path) { return sceKernelOpen(path, 0 /* O_RDONLY */, 0); }
long plat_ro_pread(int fd, void *buf, long n, long off) {
    long got = 0;
    while (got < n) {  // la lectura puede devolver menos de lo pedido
        size_t r = sceKernelPread(fd, (char *)buf + got, (size_t)(n - got), (off_t)(off + got));
        if ((long)r <= 0 || (long)r > n - got) return got > 0 ? got : -1;
        got += (long)r;
    }
    return got;
}
void plat_ro_close(int fd) { sceKernelClose(fd); }

extern "C" int32_t mcs_load_exec(const char *path, const char *args[]) __asm__("sceSystemServiceLoadExec");
void plat_quit() {
    mcs_load_exec("exit", NULL);
    for (int i = 0; i < 200; i++) sceKernelUsleep(10000);  // si no se cerro, espera un poco y sale
    exit(0);
}

int plat_https_post(const char *url, const char *content_type, const char *body, long blen, char *resp, size_t respcap, char *err, size_t errcap) {
    if (!g_httpOk) { snprintf(err, errcap, "no network"); return -1; }
    if (resp && respcap) resp[0] = 0;
    HttpIds h;
    h.tpl = sceHttpCreateTemplate(g_httpCtx, "McMods/1.0 (PLAYSTATION 4)", ORBIS_HTTP_VERSION_1_1, 1);
    if (h.tpl < 0) { snprintf(err, errcap, "HTTP: template 0x%08X", (unsigned)h.tpl); h.tpl = 0; return -1; }
    sceHttpsSetSslCallback(h.tpl, skip_ssl_callback, NULL);
    sceHttpSetResolveTimeOut(h.tpl, 15 * 1000 * 1000);
    sceHttpSetConnectTimeOut(h.tpl, 15 * 1000 * 1000);
    sceHttpSetSendTimeOut(h.tpl, 20 * 1000 * 1000);
    mc_SetRecvTimeOut(h.tpl, 25 * 1000 * 1000);
    mc_SetAutoRedirect(h.tpl, 0);  // un POST no sigue redirecciones: el servidor ya recibio los datos
    h.conn = sceHttpCreateConnectionWithURL(h.tpl, url, 1);
    if (h.conn < 0) { snprintf(err, errcap, "cannot connect (0x%08X)", (unsigned)h.conn); h.conn = 0; return -1; }
    h.req = sceHttpCreateRequestWithURL(h.conn, (decltype(ORBIS_METHOD_GET))1 /* POST */, url, (uint64_t)blen);
    if (h.req < 0) { snprintf(err, errcap, "bad request (0x%08X)", (unsigned)h.req); h.req = 0; return -1; }
    mc_AddReqHeader(h.req, "Content-Type", content_type, 0);
    mc_AddReqHeader(h.req, "Accept", "application/json", 0);
    int r = sceHttpSendRequest(h.req, body, (size_t)blen);
    if (r < 0) { snprintf(err, errcap, "no answer (0x%08X): check your internet", (unsigned)r); return -1; }
    int32_t status = 0;
    if (sceHttpGetStatusCode(h.req, &status) < 0) { snprintf(err, errcap, "invalid HTTP answer"); return -1; }
    if (resp && respcap > 1) {
        long got = 0;
        for (;;) {
            char tmp[1024];
            int n = sceHttpReadData(h.req, tmp, sizeof(tmp));
            if (n <= 0) break;
            if (got + n < (long)respcap - 1) { memcpy(resp + got, tmp, (size_t)n); got += n; }
        }
        resp[got] = 0;
    }
    return (int)status;
}

void plat_https_prewarm(const char *url) {
    if (!g_httpOk) return;
    bool reused = false;
    char err[120];
    PConn *c = pc_take(url, false, &reused, err, sizeof(err));
    if (!c) return;
    bool keep = false;
    if (!reused) {  // una conexion ya abierta no necesita calentarse
        int req = sceHttpCreateRequestWithURL(c->conn, (decltype(ORBIS_METHOD_GET))2 /* HEAD */, url, 0);
        if (req >= 0) {
            if (sceHttpSendRequest(req, NULL, 0) >= 0) {
                int32_t st = 0;
                if (sceHttpGetStatusCode(req, &st) >= 0 && st < 500) keep = true;
            }
            sceHttpDeleteRequest(req);
        }
    } else keep = true;
    pc_put(c, keep);
}
