// Plataforma de PRUEBA en PC: sirve el catalogo desde disco y vuelca capturas a PPM.
#include "../app/src/platform.h"
#include <string.h>
#include <stdlib.h>
#include <stdio.h>
#include <unistd.h>
#include <sys/stat.h>
#include <dirent.h>
#include <time.h>
#include <fcntl.h>
#include <errno.h>
static uint32_t FB[SCREEN_W * SCREEN_H];
static int g_frame = 0;
bool plat_init() { mkdir("/tmp/mcdata", 0777); return true; }
static uint32_t script_mask(int f) {
    const char *s = getenv("MCS_SCRIPT"); if (!s) return 0;
    uint32_t m = 0; char *c = strdup(s), *tok = strtok(c, ",");
    while (tok) { int a, b; unsigned mk; if (sscanf(tok, "%d-%d:%u", &a, &b, &mk) == 3 && f >= a && f <= b) m |= mk; tok = strtok(NULL, ","); }
    free(c); return m;
}
uint32_t plat_buttons() { return script_mask(g_frame); }
uint32_t *plat_framebuffer() { return FB; }
void plat_present() {
    g_frame++;
    const char *sh = getenv("MCS_SHOTS");
    if (sh) { char *c = strdup(sh), *tok = strtok(c, ","); while (tok) { if (atoi(tok) == g_frame) {
        char fn[64]; snprintf(fn, sizeof(fn), "/tmp/shot_%d.ppm", g_frame); FILE *f = fopen(fn, "wb");
        fprintf(f, "P6\n%d %d\n255\n", SCREEN_W, SCREEN_H);
        for (int i = 0; i < SCREEN_W * SCREEN_H; i++) { unsigned char p[3] = {(unsigned char)(FB[i] >> 16), (unsigned char)(FB[i] >> 8), (unsigned char)FB[i]}; fwrite(p, 1, 3, f); }
        fclose(f); } tok = strtok(NULL, ","); } free(c); }
    const char *e = getenv("MCS_END"); if (e && g_frame >= atoi(e)) exit(0);
    if (!getenv("MCS_NOSLEEP")) usleep(4000);
}
void plat_sleep_ms(int ms) { usleep(ms * 1000); }
void plat_audio_start(bool (*)(int16_t *, int)) {}
uint64_t plat_ms() { struct timespec t; clock_gettime(CLOCK_MONOTONIC, &t); return (uint64_t)t.tv_sec * 1000 + t.tv_nsec / 1000000; }
const char *plat_data_dir() { return "/tmp/mcdata"; }
const char *plat_apptmp_dir() { return "/tmp/mcapptmp"; }
bool plat_stat(const char *p, bool *d, long *sz) { struct stat st; if (stat(p, &st)) return false; if (d) *d = S_ISDIR(st.st_mode); if (sz) *sz = st.st_size; return true; }
bool plat_listdir(const char *p, PlatDirCb cb, void *ctx) { DIR *d = opendir(p); if (!d) return false; while (dirent *e = readdir(d)) if (strcmp(e->d_name, ".") && strcmp(e->d_name, "..")) cb(e->d_name, ctx); closedir(d); return true; }
int plat_https_get(const char *url, char **out_buf, long *out_len, long max_len, FILE *fp, PlatProgressCb, void *, char *err, size_t errcap) {
    const char *k = strstr(url, "/main/"); if (!k) { snprintf(err, errcap, "no local"); return -1; }
    char path[500]; snprintf(path, sizeof(path), "/home/claude/Store-Mods-Ps4/%s", k + 6);
    FILE *f = fopen(path, "rb"); if (!f) { snprintf(err, errcap, "404 %s", path); return 404; }
    fseek(f, 0, SEEK_END); long n = ftell(f); fseek(f, 0, SEEK_SET);
    if (fp) { char b[8192]; size_t r; while ((r = fread(b, 1, sizeof(b), f)) > 0) fwrite(b, 1, r, fp); }
    else { if (max_len && n > max_len) n = max_len; *out_buf = (char *)malloc(n + 1); fread(*out_buf, 1, n, f); (*out_buf)[n] = 0; *out_len = n; }
    fclose(f); return 200;
}
int plat_https_put(const char *, const char *, const char *, long, char *, size_t, char *, size_t) { return -1; }
bool plat_game_in_background() { return false; }
int plat_resume_game(const char *) { return -1; }
int plat_big_app_id() { return -1; }
int plat_jb_status() { return 0; }
int plat_ro_open(const char *path) { int fd = open(path, O_RDONLY); return fd < 0 ? -errno : fd; }
long plat_ro_pread(int fd, void *buf, long n, long off) { return (long)pread(fd, buf, (size_t)n, (off_t)off); }
void plat_ro_close(int fd) { close(fd); }
void plat_quit() { exit(0); }
#ifndef APP0_DIR
#define APP0_DIR "/app0"
#endif
int plat_media_fd(int k) {
    static const char *N[4] = {"bg_overworld.bin", "bg_nether.bin", "bg_aether.bin", "bg_end.bin"};
    static int fd[4] = {-1, -1, -1, -1};
    if (fd[k] < 0) { char p[300]; snprintf(p, sizeof(p), "%s/Media/%s", APP0_DIR, N[k]); int f = open(p, O_RDONLY); if (f < 0) return -errno; fd[k] = f; }
    return fd[k];
}
int plat_https_post(const char *url, const char *, const char *body, long blen, char *resp, size_t respcap, char *, size_t) {
    FILE *f = fopen("/tmp/mc_feedback.txt", "ab"); if (f) { fprintf(f, "POST %s\n", url); fwrite(body, 1, (size_t)blen, f); fputs("\n----\n", f); fclose(f); }
    if (resp && respcap) snprintf(resp, respcap, "{\"success\":\"true\"}");
    return 200;
}
void plat_https_prewarm(const char *) {}
