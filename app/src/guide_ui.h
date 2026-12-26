// Pantallas "Como instalar mods" (guia) y "Acerca de / Agradecimientos".
#pragma once

static const char *GUIDE_INTRO = "To properly inject mods into Minecraft, follow these steps in order:";
static const char *GUIDE_STEP[5] = {
    "Open Minecraft first so the game initializes its temporary files.",
    "Open McMods from the PS4 home screen.",
    "Choose and download the mods you want (press X to view details or R2 to quick-download from the home page).",
    "Install the mods via the Installation Manager (press L3 on the home page or go to Settings > Downloads & Cache).",
    "Close and reopen Minecraft so the mods are properly injected into Minecraft's temporary files and show up in-game.",
};
static const char *GUIDE_WARN_T = "Important note about restarting your PS4";
static const char *GUIDE_WARN = "Because mods are injected into Minecraft's temporary files, turning your PS4 off and back on may cause those mods to be lost. If that happens, you do not need to re-download them: just open Minecraft, open McMods, go to the Installation Manager, and inject (install) them again.";

static void draw_guide() {
    draw_header("McMods - How to install mods");
    bool rtl = g_lang == 2;
    int x0 = 96, w = SCREEN_W - 192;
    wrap_text(x0, 138, GUIDE_INTRO, 0, 2, 38, mix(C_TEXT, C_DIM, 25), w, 1, true, rtl);
    int y = 196;
    for (int i = 0; i < 5; i++) {
        int tw = w - 150;
        int lines = wrap_text(0, 0, GUIDE_STEP[i], 0, 2, 34, C_TEXT, tw, 3, false);
        int h = lines * 34 + 40;
        if (h < 82) h = 82;
        glass_a(x0, y, w, h, 24, 28, 60);
        int cx = rtl ? x0 + w - 64 : x0 + 64, cy = y + h / 2;
        fcircle(cx, cy, 30, RGB(110, 180, 246));
        fcircle(cx, cy, 25, RGB(70, 138, 212));
        char nb[4];
        snprintf(nb, sizeof(nb), "%d", i + 1);
        int nw = text_wh(nb, 2);
        text_px(cx - nw / 2, cy - 22, nb, 1, 2, 44, C_TEXT, 0);
        int tx = rtl ? x0 + 30 : x0 + 118;
        wrap_text(tx, y + (h - lines * 34) / 2, GUIDE_STEP[i], 0, 2, 34, C_TEXT, tw, 3, true, rtl);
        y += h + 14;
    }
    // aviso importante (ambar)
    int wlines = wrap_text(0, 0, GUIDE_WARN, 0, 1, 31, C_TEXT, w - 150, 5, false);
    int wh = 70 + wlines * 31 + 22;
    if (y + wh > 940) wh = 940 - y;
    rrect_a(x0, y, w, wh, 26, RGB(255, 190, 70), 46);
    ring_a(x0, y, w, wh, 26, 2, RGB(255, 205, 110), 220);
    int ix = rtl ? x0 + w - 70 : x0 + 70;
    for (int i = 0; i < 40; i++) fill(ix - (i / 2 + 1), y + 26 + i, 2 * (i / 2 + 1), 1, RGB(255, 200, 90));  // triangulo de aviso
    text_px(ix - 6, y + 44, "!", 1, 3, 46, RGB(60, 40, 10), 0);
    int tx = rtl ? x0 + 30 : x0 + 130;
    int tw = w - 190;
    {
        const char *t = tr(GUIDE_WARN_T);
        text_px(rtl ? tx + tw - text_wr(t, 1, 2) : tx, y + 12, t, 1, 2, 44, RGB(255, 214, 140), tw);
    }
    wrap_text(tx, y + 62, GUIDE_WARN, 0, 1, 31, C_TEXT, tw, 5, true, rtl);
    g_listFooter = 2;
    draw_footer(g_guideFirst ? "X: Press X to continue" : "Circ: Back");
    g_listFooter = 0;
}

static void input_guide(uint32_t p) {
    if (p & (BTN_CIRCLE | BTN_CROSS | BTN_OPTIONS)) {
        if (g_guideFirst) { g_guideFirst = false; splash_done(); }
        else A.scr = g_guideBack == S_PREFS ? S_PREFS : S_LIST;
    }
}

static void draw_about() {
    draw_header("McMods - About & Credits");
    int cw = 1300, cx = (SCREEN_W - cw) / 2, y = 150;
    glass_a(cx, y, cw, 800, 34, 28, 62);
    draw_sprite(SCREEN_W / 2 - LOGO_L_W / 2 + 0, y + 36, LOGO_L, LOGO_L_W, LOGO_L_H);
    char v[48];
    snprintf(v, sizeof(v), tr("Version %s"), APP_VERSION);
    int vw = text_wr(v, 2, 2);
    text_px(SCREEN_W / 2 - vw / 2, y + 36 + LOGO_L_H + 14, v, 2, 2, 40, mix(C_TEXT, C_DIM, 40), 0);
    const char *mb = tr("Made by Mur3ed");
    int mw = text_wr(mb, 1, 2);
    text_px(SCREEN_W / 2 - mw / 2, y + 36 + LOGO_L_H + 58, mb, 1, 2, 44, C_TEXT, 0);
    bool rtl = g_lang == 2;
    int py = y + 36 + LOGO_L_H + 112, px = cx + 44, pw = cw - 88;
    // agradecimiento a Y4LL
    int th = wrap_text(0, 0, "Y4LL created the original McStore and built the add-on catalog that this app is based on. McMods exists thanks to his work and inspiration. Thank you!", 0, 1, 33, C_TEXT, pw - 110, 4, false);
    int bh = 66 + th * 33 + 22;
    glass_a(px, py, pw, bh, 26, 34, 70);
    draw_heart(rtl ? px + pw - 64 : px + 64, py + 52, 4, RGB(255, 140, 170));
    const char *ty = tr("Special thanks to Y4LL");
    int tx = rtl ? px + 30 : px + 110, tw = pw - 140;
    text_px(rtl ? tx + tw - text_wr(ty, 1, 2) : tx, py + 12, ty, 1, 2, 44, RGB(255, 190, 210), tw);
    wrap_text(tx, py + 62, "Y4LL created the original McStore and built the add-on catalog that this app is based on. McMods exists thanks to his work and inspiration. Thank you!", 0, 1, 33, C_TEXT, tw, 4, true, rtl);
    py += bh + 22;
    // enlaces
    glass_a(px, py, pw, 150, 26, 30, 62);
    const char *lk[2][2] = {{"GitHub", "github.com/Mur3ed/McMods-Ps4"}, {"PKG-Zone", "pkg-zone.com/details/MCMD00022"}};
    for (int i = 0; i < 2; i++) {
        int ly = py + 20 + i * 56;
        int lw = text_wr(lk[i][0], 2, 1) + 28;
        rrect(px + 30, ly + 4, lw, 40, 12, RGB(110, 180, 246), RGB(74, 142, 214));
        text_px(px + 44, ly + 4, lk[i][0], 2, 1, 40, C_TEXT, 0);
        text_px(px + 30 + lw + 26, ly, lk[i][1], 2, 1, 48, C_TEXT, pw - lw - 100);
    }
    py += 160;
    wrap_text(px, py, "New versions are published on GitHub. Check them from Settings, then Reset & Debug, then Check for McMods update.", 0, 0, 30, mix(C_TEXT, C_DIM, 40), pw, 2, true, rtl);
    wrap_text(px, py + 64, "Error reports and feedback contain only the app version, error messages and recent app log lines, never personal data. You can turn them off in Settings, then Reset & Debug.", 0, 0, 30, mix(C_TEXT, C_DIM, 40), pw, 2, true, rtl);
    g_listFooter = 2;
    draw_footer("Circ: Back");
    g_listFooter = 0;
}

static void input_about(uint32_t p) {
    if (p & (BTN_CIRCLE | BTN_CROSS | BTN_OPTIONS)) A.scr = S_PREFS;
}
