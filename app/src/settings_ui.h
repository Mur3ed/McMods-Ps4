// Pantalla de ajustes de McMods: pestanas arriba, categorias a la izquierda y paneles con filas a la derecha.
#pragma once

enum { SK_INF = 0, SK_TOG, SK_SEL, SK_SLD, SK_BTN };
struct SRow { int kind; const char *label; const char *sub; char val[88]; int pct; const char *panel; };
static const char *SET_TAB[6] = {"General", "Interface & Theme", "Downloads & Cache", "Minecraft", "Network & Sources", "Reset & Debug"};
static const char SET_ICON[6] = {'G', 'T', 'D', 'M', 'N', 'R'};

static int set_build(SRow *R) {
    int n = 0;
    auto add = [&](int kind, const char *label, const char *sub, const char *val, int pct, const char *panel) {
        SRow &r = R[n++];
        r.kind = kind; r.label = label; r.sub = sub; snprintf(r.val, sizeof(r.val), "%s", val); r.pct = pct; r.panel = panel;
    };
    char b[88];
    switch (g_setSec) {
    case 0:
        add(SK_SEL, "Language", "Menus language", g_lang == 2 ? "العربية" : g_lang ? "English" : "Espanol", 0, "Language & Sound");
        add(SK_TOG, "Sound effects", "Soft cursor tick, download done, error", g_auSfxOn ? "ON" : "OFF", g_auSfxOn ? 1 : 0, NULL);
        add(SK_TOG, "Background music", "Looping music while you browse", g_auMusic ? "ON" : "OFF", g_auMusic ? 1 : 0, NULL);
        add(SK_BTN, "Own music", "X: import your song (music/musica.wav)   Square: remove it", "Import", 0, NULL);
        add(SK_TOG, "Show item badges", "Version, and OK for downloaded mods, on the cards", g_badges ? "ON" : "OFF", g_badges ? 1 : 0, "Cards");
        break;
    case 1:
        add(SK_SEL, "Background theme", "Includes the Overworld, Nether, Aether and End videos", THEMES[g_theme].name, 0, "Appearance");
        snprintf(b, sizeof(b), "%s (%d%%)", tr(g_glassPct <= 40 ? "Low" : g_glassPct <= 70 ? "Medium" : "High"), g_glassPct);
        add(SK_SLD, "Glass transparency", "How strong the frosted panels look", b, (g_glassPct - 20) * 100 / 80, NULL);
        add(SK_TOG, "Animated background", "Off = a still image (uses less power)", g_animBg ? "ON" : "OFF", g_animBg ? 1 : 0, NULL);
        break;
    case 2: {
        long tot = 0;
        for (int i = 0; i < I.n; i++) tot += I.rows[i].size;
        char sz[24];
        if (tot > 0) fmt_size(tot, sz, sizeof(sz)); else snprintf(sz, sizeof(sz), "0 KB");
        add(SK_BTN, "Installation manager", "Install or delete the packs you downloaded", "Open", 0, "Downloads");
        add(SK_BTN, "Upload packs from your phone", "Send .mcpack / .mcaddon files without GitHub", "Open", 0, NULL);
        add(SK_BTN, "Update downloaded add-ons", "Downloads newer versions of what you already have", "Run", 0, NULL);
        if (g_setConfirm == 3) snprintf(b, sizeof(b), "Press X again to confirm");
        else snprintf(b, sizeof(b), "%s (%d %s, %s)", tr("Delete"), I.n, tr(I.n == 1 ? "file" : "files"), sz);
        add(SK_BTN, "Delete all downloads", "Removes the downloaded files from the PS4", b, 0, "Storage");
        add(SK_BTN, "Clear image & catalog cache", "Saved thumbnails and the saved add-on list (re-downloaded when needed)", g_setConfirm == 4 ? "Press X again to confirm" : "Clear", 0, NULL);
        break; }
    case 3:
        add(SK_BTN, "How to install mods", "Step-by-step guide to inject mods into Minecraft", "Open", 0, "Minecraft");
        add(SK_INF, "Minecraft status", "Minecraft must be open in the background to install", plat_big_app_id() >= 0 ? "Running" : "Not running", 0, NULL);
        add(SK_BTN, "Install packs now", "Opens the installation manager", "Open", 0, NULL);
        break;
    case 4:
        add(SK_INF, "Source", "Where the add-ons come from", A.mode == M_GITHUB ? "Online catalog" : "PC server", 0, "Catalog source");
        snprintf(b, sizeof(b), "%d", A.mode == M_GITHUB ? A.catN : A.n);
        add(SK_INF, "Add-ons loaded", "", b, 0, NULL);
        add(SK_BTN, "Connection settings", "Change between the online catalog and a PC server", "Edit", 0, NULL);
        add(SK_BTN, "Reload catalog", "Downloads the add-on list again", "Run", 0, NULL);
        break;
    default:
        add(SK_BTN, "Sort & Minecraft version", "Choose the sort order and filter by Minecraft version", "Open", 0, "Filters");
        add(SK_BTN, "Send feedback", "Tell the developer what you like or what to fix", "Write", 0, "Support");
        add(SK_BTN, "Send problem report", "Sends the app log (errors, version, device info) to help fix a problem", "Send", 0, NULL);
        add(SK_TOG, "Auto-send error reports", "Only error messages and app info are sent - no personal data", g_autoReport ? "ON" : "OFF", g_autoReport ? 1 : 0, NULL);
        add(SK_BTN, "Check for McMods update", "Looks for a newer version of the app", "Check", 0, "Maintenance");
        add(SK_BTN, "Restore default settings", "Language, theme, sounds and looks", g_setConfirm == 5 ? "Press X again to confirm" : "Reset", 0, NULL);
        add(SK_BTN, "About & Credits", "Developer, thanks and links", "Open", 0, NULL);
        snprintf(b, sizeof(b), "v%s", APP_VERSION);
        add(SK_INF, "App version", "", b, 0, NULL);
        break;
    }
    return n;
}

static void rm_cb(const char *name, void *ctx) {
    char p[420];
    snprintf(p, sizeof(p), "%s/%s", (const char *)ctx, name);
    remove(p);
}
static void clear_caches() {
    char d[300], f[300];
    snprintf(d, sizeof(d), "%s/thumbs", plat_data_dir());
    plat_listdir(d, rm_cb, d);
    snprintf(f, sizeof(f), "%s/catalog_cache.json", plat_data_dir());
    remove(f);
    snprintf(f, sizeof(f), "%s/catalog_cache.src", plat_data_dir());
    remove(f);
}

static void set_restore_defaults() {
    g_lang = 1; g_auSfxOn = 1; g_auMusic = 0; g_animBg = true; g_glassPct = 60; g_badges = 1; g_autoReport = true;
    apply_theme(0);
    ui_save();
    prefs_save();
}

static void set_default(int row) {
    if (g_setSec == 0) {
        if (row == 0) g_lang = 1;
        else if (row == 1) g_auSfxOn = 1;
        else if (row == 2) g_auMusic = 0;
        else if (row == 3) { audio_own_unload(); remove(g_auOwnPath); set_status(C_OK, "Your own music was removed."); }
        else if (row == 4) g_badges = 1;
    } else if (g_setSec == 1) {
        if (row == 0) { apply_theme(0); ui_save(); }
        else if (row == 1) g_glassPct = 60;
        else if (row == 2) g_animBg = true;
    }
}

static void set_act(int row, int dir, bool press) {
    int d = dir ? dir : 1;
    if (g_setSec == 0) {
        if (row == 0 && (dir || press)) { static const int ord[3] = {1, 0, 2}; int k = 0; for (int q = 0; q < 3; q++) if (ord[q] == g_lang) k = q; g_lang = ord[(k + d + 3) % 3]; }
        else if (row == 1 && (dir || press)) { g_auSfxOn = !g_auSfxOn; sfx(SFX_SELECT); }
        else if (row == 2 && (dir || press)) g_auMusic = !g_auMusic;
        else if (row == 3 && press) music_import();
        else if (row == 4 && (dir || press)) g_badges = !g_badges;
    } else if (g_setSec == 1) {
        if (row == 0 && (dir || press)) { apply_theme((g_theme + d + NTHEMES) % NTHEMES); ui_save(); }
        else if (row == 1 && dir) g_glassPct = clampi(g_glassPct + dir * 10, 20, 100);
        else if (row == 2 && (dir || press)) g_animBg = !g_animBg;
    } else if (g_setSec == 2 && press) {
        if (row == 0) { I.modal = MD_NONE; install_rescan(); I.top = 0; set_status(C_DIM, "Pick a pack and press X (Minecraft open)."); A.scr = S_INSTALL; }
        else if (row == 1) { up_start(); A.scr = S_UPLOAD; }
        else if (row == 2) { A.scr = S_LIST; start_bulk(); }
        else if (row == 3) {
            if (g_setConfirm == 3) { delete_downloads(true); install_rescan(); g_setConfirm = -1; set_status(C_OK, "All downloads were deleted."); }
            else { g_setConfirm = 3; set_status(C_ERR, "Press X again to delete every downloaded file."); }
        } else if (row == 4) {
            if (g_setConfirm == 4) { clear_caches(); g_setConfirm = -1; set_status(C_OK, "Cache cleared."); }
            else { g_setConfirm = 4; set_status(C_DIM, "Press X again to clear the cache."); }
        }
    } else if (g_setSec == 3 && press) {
        if (row == 0) { g_guideFirst = false; g_guideBack = S_PREFS; A.scr = S_GUIDE; }
        else if (row == 2) { I.modal = MD_NONE; install_rescan(); I.top = 0; set_status(C_DIM, "Pick a pack and press X (Minecraft open)."); A.scr = S_INSTALL; }
    } else if (g_setSec == 4 && press) {
        if (row == 2) { A.edit = A.srv; A.editMode = A.mode; A.field = 0; A.scr = S_SETTINGS; }
        else if (row == 3) { A.scr = S_LIST; start_search(true); }
    } else if (g_setSec == 5 && row == 3 && (dir || press)) {
        g_autoReport = !g_autoReport;
    } else if (g_setSec == 5 && press) {
        if (row == 0) { g_fRow = 0; A.scr = S_FILTER; }
        else if (row == 1) { g_kbMode = 1; g_fbBuf[0] = 0; A.kr = 1; A.kc = 0; A.scr = S_KEYBOARD; }
        else if (row == 2) {
            if (report_send("problem report", "Sent by the user from Settings.", true)) set_status(C_TEXT, "Sending the problem report...");
            else set_status(C_DIM, "Another report is still being sent, try again in a moment.");
        }
        else if (row == 4) { check_app_update(); }
        else if (row == 5) {
            if (g_setConfirm == 5) { set_restore_defaults(); g_setConfirm = -1; set_status(C_OK, "Settings restored to their defaults."); }
            else { g_setConfirm = 5; set_status(C_DIM, "Press X again to restore the default settings."); }
        } else if (row == 6) { A.scr = S_ABOUT; }
    }
    if (dir || press) prefs_save();
}

#define SET_ROW_H 66
#define SET_PANEL_HEAD 58

static void draw_set_control(const SRow &r, int xr, int y, bool sel) {
    int cy = y + SET_ROW_H / 2;
    if (r.kind == SK_TOG) {
        int w = 108, h = 46, x = xr - w;
        bool on = r.pct != 0;
        if (on) rrect(x, cy - h / 2, w, h, h / 2, RGB(110, 180, 246), RGB(70, 140, 214));
        else rrect_a(x, cy - h / 2, w, h, h / 2, C_TEXT, 60);
        int kx = on ? x + w - h / 2 : x + h / 2;
        fcircle(kx, cy, h / 2 - 5, C_TEXT);
        text_px(on ? x + 18 : x + w - 18 - text_wr(r.val, 2, 0), cy - 16, r.val, 2, 0, 32, on ? C_TEXT : mix(C_TEXT, C_DIM, 60), 0);
    } else if (r.kind == SK_SEL) {
        int w = 400, h = 48, x = xr - w;
        glass_a(x, cy - h / 2, w, h, 14, 36, 90);
        int tx = x + 20;
        if (!strcmp(r.label, "Background theme")) { rrect(tx, cy - 14, 40, 28, 7, RGB(THEMES[g_theme].acc[0], THEMES[g_theme].acc[1], THEMES[g_theme].acc[2]), RGB(THEMES[g_theme].acc2[0], THEMES[g_theme].acc2[1], THEMES[g_theme].acc2[2])); tx += 54; }
        text_px(tx, cy - h / 2, r.val, 0, 1, h, C_TEXT, w - (tx - x) - 56);
        for (int i = 0; i < 9; i++) fill(x + w - 40 + i, cy - 4 + i / 2, 18 - 2 * i, 2, mix(C_TEXT, C_DIM, 40));  // flecha hacia abajo
    } else if (r.kind == SK_SLD) {
        int tw = 400, x = xr - tw;
        int vw = text_wr(r.val, 0, 1);
        text_px(x - vw - 26, y, r.val, 0, 1, SET_ROW_H, mix(C_TEXT, C_DIM, 40), 0);
        rrect_a(x, cy - 4, tw, 8, 4, C_TEXT, 60);
        int fw = tw * r.pct / 100;
        if (fw > 8) rrect(x, cy - 4, fw, 8, 4, RGB(110, 180, 246), RGB(80, 150, 224));
        fcircle(x + fw, cy, 15, C_TEXT);
        fcircle(x + fw, cy, 10, RGB(80, 150, 224));
    } else if (r.kind == SK_BTN) {
        int tw = text_wr(r.val, 0, 1), w = tw + 52, h = 46, x = xr - w;
        if (sel) rrect(x, cy - h / 2, w, h, 14, RGB(110, 180, 246), RGB(70, 140, 214));
        else glass_a(x, cy - h / 2, w, h, 14, 36, 90);
        text_px(x + 26, cy - h / 2, r.val, 0, 1, h, C_TEXT, 0);
    } else {
        int tw = text_wr(r.val, 0, 1);
        text_px(xr - tw, y, r.val, 0, 1, SET_ROW_H, mix(C_TEXT, C_DIM, 35), 0);
    }
}

static void draw_prefs() {
    char info[240];
    snprintf(info, sizeof(info), "%s v%s   |   %d %s   |   %s", tr("App Version"), APP_VERSION, A.mode == M_GITHUB ? A.catN : A.n, tr("add-ons"), tr(A.mode == M_GITHUB ? "Online catalog" : "PC server"));
    g_hdrRight = info;
    draw_header("McMods - Settings");
    g_hdrRight = NULL;
    // miga de pan
    for (int i = 0; i < 14; i++) fill(98 + (i < 7 ? 7 - i : i - 7), 22 + i, 2, 2, mix(C_TEXT, C_DIM, 50));
    fill(98, 28, 20, 2, mix(C_TEXT, C_DIM, 50));
    text_px(132, 14, "Store  /  Settings", 0, 1, 36, mix(C_TEXT, C_DIM, 50), 0);
    // pestanas
    int tx0 = 96, ty = 148, tw = SCREEN_W - 192, th = 68;
    glass_a(tx0, ty, tw, th, 28, 28, 62);
    int seg = tw / 6;
    for (int i = 0; i < 6; i++) {
        int x = tx0 + i * seg;
        if (i == g_setSec) rrect(x + 8, ty + 8, seg - 16, th - 16, 22, RGB(112, 182, 246), RGB(76, 146, 218));
        int w = text_wr(SET_TAB[i], 1, 1);
        text_px(x + (seg - w) / 2, ty, SET_TAB[i], 1, 1, th, i == g_setSec ? C_TEXT : mix(C_TEXT, C_DIM, 55), seg - 24);
    }
    // barra lateral
    int sx = 96, sy = 244, sw = 484, sh = 676;
    glass_a(sx, sy, sw, sh, 28, 22, 52);
    for (int i = 0; i < 6; i++) {
        int y = sy + 22 + i * 90, x = sx + 22, w = sw - 44, h = 76;
        bool on = i == g_setSec;
        if (on) { rrect_a(x, y, w, h, 20, RGB(120, 190, 250), 90); ring_a(x, y, w, h, 20, 2, RGB(160, 214, 255), 220); rrect(x, y + 14, 6, h - 28, 3, RGB(130, 196, 255), RGB(130, 196, 255)); }
        else glass_a(x, y, w, h, 20, 30, 50);
        rrect(x + 26, y + 16, 44, 44, 12, on ? RGB(130, 196, 255) : mix(C_PANEL, C_TEXT, 30), on ? RGB(90, 156, 226) : mix(C_PANEL, C_TEXT, 14));
        char ic[2] = {SET_ICON[i], 0};
        text_px(x + 26 + (44 - text_wh(ic, 2)) / 2, y + 16, ic, 1, 1, 44, C_TEXT, 0);
        text_px(x + 90, y, SET_TAB[i], 0, 2, h, C_TEXT, w - 110);
    }
    // contenido
    SRow R[16];
    int n = set_build(R);
    if (g_setRow >= n) g_setRow = n - 1;
    if (g_setRow < 0) g_setRow = 0;
    int cx = 612, cw = SCREEN_W - 96 - cx, top = 244, bottom = 924;
    // posiciones
    int ypos[16], panelOf[16], y = 0, pi = -1;
    int pStart[8], pCnt[8], pY[8];
    for (int i = 0; i < n; i++) {
        if (R[i].panel) { pi++; pStart[pi] = i; pCnt[pi] = 0; if (pi) y += 22; pY[pi] = y; y += SET_PANEL_HEAD; }
        panelOf[i] = pi < 0 ? 0 : pi;
        if (pi < 0) { pi = 0; pStart[0] = 0; pCnt[0] = 0; pY[0] = 0; y = SET_PANEL_HEAD; }
        ypos[i] = y;
        pCnt[pi]++;
        y += SET_ROW_H;
    }
    int total = y + 8;
    int selTop = ypos[g_setRow], target = g_setScroll;
    if (selTop - target < 0) target = selTop - SET_PANEL_HEAD - 4;
    if (selTop + SET_ROW_H - target > bottom - top) target = selTop + SET_ROW_H - (bottom - top) + 10;
    if (target < 0) target = 0;
    if (target > total - (bottom - top)) target = total > bottom - top ? total - (bottom - top) : 0;
    g_setScroll += (target - g_setScroll + (target > g_setScroll ? 2 : -2)) / 3;
    if (abs(target - g_setScroll) < 3) g_setScroll = target;
    g_clipT = top - 4; g_clipB = bottom;
    for (int p = 0; p <= pi; p++) {
        int py = top + pY[p] - g_setScroll, ph = SET_PANEL_HEAD + pCnt[p] * SET_ROW_H + 6;
        glass_a(cx, py, cw, ph, 24, 26, 58);
        text_px(cx + 28, py, R[pStart[p]].panel ? R[pStart[p]].panel : "", 1, 1, SET_PANEL_HEAD, C_TEXT, cw - 60);
        fill(cx + 20, py + SET_PANEL_HEAD - 2, cw - 40, 1, mix(C_BG, C_TEXT, 22));
    }
    for (int i = 0; i < n; i++) {
        int ry = top + ypos[i] - g_setScroll;
        bool sel = i == g_setRow;
        if (sel) { rrect_a(cx + 10, ry + 2, cw - 20, SET_ROW_H - 4, 16, RGB(120, 190, 250), 56); ring_a(cx + 10, ry + 2, cw - 20, SET_ROW_H - 4, 16, 2, RGB(160, 214, 255), 220); }
        else if (i + 1 < n && !R[i + 1].panel) fill(cx + 28, ry + SET_ROW_H - 1, cw - 56, 1, mix(C_BG, C_TEXT, 14));
        text_px(cx + 36, ry + (R[i].sub[0] ? 6 : 0), R[i].label, 0, 2, R[i].sub[0] ? 34 : SET_ROW_H, C_TEXT, 560);
        if (R[i].sub[0]) text_px(cx + 36, ry + 36, R[i].sub, 0, 0, 26, mix(C_TEXT, C_DIM, 55), 640);
        draw_set_control(R[i], cx + cw - 36, ry, sel);
    }
    g_clipT = 0; g_clipB = 100000;
    if (total > bottom - top) {
        int h = bottom - top, bh = h * (bottom - top) / total;
        if (bh < 40) bh = 40;
        int by = top + (h - bh) * g_setScroll / (total - (bottom - top));
        rrect_a(SCREEN_W - 70, top, 4, h, 2, C_TEXT, 30);
        rrect_a(SCREEN_W - 70, by, 4, bh, 2, C_TEXT, 150);
    }
    g_listFooter = 2;
    draw_footer("X: Select / Change | Circ: Back to Catalog | Cuad: Default Value | L1/R1: Switch Tab | Opt: Save & Close");
    g_listFooter = 0;
}

static void input_prefs(uint32_t p) {
    SRow R[16];
    int n = set_build(R);
    int old = g_setRow;
    if (p & BTN_R1) { g_setSec = (g_setSec + 1) % 6; g_setRow = 0; g_setScroll = 0; g_setConfirm = -1; }
    if (p & BTN_L1) { g_setSec = (g_setSec + 5) % 6; g_setRow = 0; g_setScroll = 0; g_setConfirm = -1; }
    if (p & BTN_DOWN) g_setRow = g_setRow + 1 >= n ? n - 1 : g_setRow + 1;
    if (p & BTN_UP) g_setRow = g_setRow - 1 < 0 ? 0 : g_setRow - 1;
    if (g_setRow != old) g_setConfirm = -1;
    if (p & BTN_LEFT) set_act(g_setRow, -1, false);
    if (p & BTN_RIGHT) set_act(g_setRow, 1, false);
    if (p & BTN_CROSS) set_act(g_setRow, 0, true);
    if (p & BTN_SQUARE) { set_default(g_setRow); prefs_save(); }
    if (p & (BTN_OPTIONS | BTN_CIRCLE)) {
        prefs_save();
        ui_save();
        if (A.scr == S_PREFS) A.scr = S_LIST;
    }
}
