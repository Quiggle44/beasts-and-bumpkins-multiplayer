/* Rapport de fin de partie (HTML autonome, graphiques SVG) écrit par le module à partir du relevé.
 * Sans dépendance : utilisable dans la DLL comme dans un test sous Linux.
 * Le texte est en UTF-8. */
typedef struct { u16 dmin; i32 gold[4]; u16 vil[4], sol[4], bld[4], cat[4]; } smp_t;
typedef struct {
    int  num, human, res, elim10;          /* res : 0 en jeu, 1 victoire, 2 défaite */
    char name[40];
    u32  gain, lost, built, blost, cata;
} st_player;
typedef struct {
    char map[64]; int coop, disease_set, disease_val, me; u32 dur10;
    int np; st_player pl[4];               /* pl[i].num = 1..4 */
    int nsmp; const smp_t *smp;
} st_report;

typedef struct { char *o; int k, max; } sbuf;
static void sb_put(sbuf *b, const char *s) { while (*s && b->k < b->max - 1) b->o[b->k++] = *s++; b->o[b->k] = 0; }
static void sb_fmt(sbuf *b, const char *f, ...) {
    va_list ap; va_start(ap, f); int n = vfmt_pub(b->o + b->k, b->max - b->k, f, ap); va_end(ap); b->k += n;
}
static void sb_esc(sbuf *b, const char *s) {
    for (; *s; s++) {
        if (*s == '<') sb_put(b, "&lt;"); else if (*s == '>') sb_put(b, "&gt;"); else if (*s == '&') sb_put(b, "&amp;");
        else if (*s == '"') sb_put(b, "&quot;"); else { char c[2] = { *s, 0 }; sb_put(b, c); }
    }
}
static const char *const PCOLS[5] = { "#e04a3a", "#4a7fe0", "#b25ae0", "#4cc46a", "#8a8378" };
static void sb_min(sbuf *b, u32 d10) { sb_fmt(b, "%u", d10 / 10); if (d10 % 10) sb_fmt(b, ",%u", d10 % 10); sb_put(b, TR(" min", " min")); }
static i32 smp_val(const smp_t *s, int p, int what) {
    switch (what) { case 0: return s->vil[p]; case 1: return s->sol[p]; case 2: return s->bld[p]; case 3: return s->gold[p]; default: return s->cat[p]; }
}
static i32 nice_top(i32 v) {           /* graduation haute : 1, 2, 5 × 10^n */
    if (v <= 0) return 10;
    i32 p = 1; while (p * 10 <= v) p *= 10;
    if (v <= p) return p; if (v <= 2 * p) return 2 * p; if (v <= 5 * p) return 5 * p; return 10 * p;
}
static void st_chart(sbuf *b, const st_report *r, int what, const char *title, const char *unit) {
    const int W = 560, H = 230, L = 52, R = 14, T = 16, Bm = 34;
    int pw = W - L - R, ph = H - T - Bm;
    i32 vmax = 0, vmin = 0;
    for (int i = 0; i < r->nsmp; i++) for (int j = 0; j < r->np; j++) {
        i32 v = smp_val(&r->smp[i], r->pl[j].num - 1, what); if (v > vmax) vmax = v; if (v < vmin) vmin = v;
    }
    i32 step = nice_top((vmax - vmin + 3) / 4), bot = 0, top;
    for (;;) {                                     /* 4 graduations rondes couvrant [vmin, vmax] */
        bot = vmin < 0 ? -((-vmin + step - 1) / step) * step : 0; top = bot + 4 * step;
        if (top >= vmax) break; step = nice_top(step + 1);
    }
    u32 xmax = r->dur10 ? r->dur10 : 1;
    sb_fmt(b, "<figure class=\"chart\"><figcaption>%s <span>%s</span></figcaption>", title, unit);
    sb_fmt(b, "<svg viewBox=\"0 0 %d %d\" role=\"img\" aria-label=\"%s\">", W, H, title);
    for (int g = 0; g <= 4; g++) {
        i32 v = bot + (top - bot) * g / 4; int y = T + ph - ph * g / 4;
        sb_fmt(b, "<line class=\"grid\" x1=\"%d\" x2=\"%d\" y1=\"%d\" y2=\"%d\"/>", L, L + pw, y, y);
        sb_fmt(b, "<text class=\"ax\" x=\"%d\" y=\"%d\" text-anchor=\"end\">%d</text>", L - 6, y + 4, v);
    }
    for (int g = 0; g <= 4; g++) {
        u32 m10 = xmax * (u32)g / 4; int x = L + pw * g / 4;
        sb_fmt(b, "<text class=\"ax\" x=\"%d\" y=\"%d\" text-anchor=\"middle\">%u</text>", x, T + ph + 18, (m10 + 5) / 10);
    }
    sb_fmt(b, TR("<text class=\"ax\" x=\"%d\" y=\"%d\" text-anchor=\"end\">min</text>", "<text class=\"ax\" x=\"%d\" y=\"%d\" text-anchor=\"end\">min</text>"), L + pw, T + ph + 32);
    for (int j = 0; j < r->np; j++) {
        int p = r->pl[j].num - 1;
        sb_fmt(b, "<polyline fill=\"none\" stroke=\"%s\" stroke-width=\"%d\" stroke-linejoin=\"round\" points=\"", PCOLS[p], r->pl[j].num == r->me ? 3 : 2);
        for (int i = 0; i < r->nsmp; i++) {
            i32 v = smp_val(&r->smp[i], p, what);
            int x = L + (int)((u32)pw * r->smp[i].dmin / xmax);
            int y = T + ph - (int)((i32)ph * (v - bot) / (top - bot));
            sb_fmt(b, "%d,%d ", x, y);
        }
        sb_put(b, "\"/>");
    }
    sb_put(b, "</svg></figure>");
}
static const smp_t *st_last(const st_report *r) { return r->nsmp ? &r->smp[r->nsmp - 1] : 0; }
static i32 st_peak(const st_report *r, int p, int what) {
    i32 m = 0; for (int i = 0; i < r->nsmp; i++) { i32 v = smp_val(&r->smp[i], p, what); if (v > m) m = v; } return m;
}
static int st_html(char *out, int max, const st_report *r) {
    sbuf b = { out, 0, max }; out[0] = 0;
    sb_put(&b, TR("<!doctype html><html lang=\"fr\">", "<!doctype html><html lang=\"en\">")); sb_put(&b, "<head><meta charset=\"utf-8\"><meta name=\"viewport\" content=\"width=device-width,initial-scale=1\">");
    sb_put(&b, TR("<title>R\xc3\xa9sultats de la partie</title><style>"
        ":root{--bg:#f3efe6;--card:#fffdf8;--fg:#2b2620;--mut:#776d60;--line:#d9d0bf;--acc:#8a5a2b}"
        "@media (prefers-color-scheme:dark){:root{--bg:#1d1a16;--card:#27231e;--fg:#ece5d8;--mut:#a89d8c;--line:#3d362d;--acc:#d9a35f}}"
        "body{margin:0;background:var(--bg);color:var(--fg);font:15px/1.45 Georgia,'Times New Roman',serif}"
        "main{max-width:1180px;margin:0 auto;padding:28px max(16px,3vw) 48px}"
        "h1{font-size:28px;margin:0 0 4px;letter-spacing:.01em}h2{font-size:18px;margin:32px 0 10px;color:var(--acc)}"
        ".meta{color:var(--mut);font:14px/1.5 system-ui,sans-serif;display:flex;flex-wrap:wrap;gap:6px 22px}"
        ".tw{overflow-x:auto;background:var(--card);border:1px solid var(--line);border-radius:6px}"
        "table{border-collapse:collapse;width:100%;font:14px/1.4 system-ui,sans-serif;font-variant-numeric:tabular-nums}"
        "th,td{padding:8px 12px;border-bottom:1px solid var(--line);text-align:right;white-space:nowrap}"
        "th:first-child,td:first-child{text-align:left}thead th{font-size:12px;text-transform:uppercase;letter-spacing:.06em;color:var(--mut);font-weight:600}"
        "tr.me td{background:color-mix(in srgb,var(--acc) 10%,transparent)}tr:last-child td{border-bottom:0}"
        ".dot{display:inline-block;width:11px;height:11px;border-radius:50%;margin-right:8px;vertical-align:-1px}"
        ".res{font-weight:600}.win{color:#2e8b4a}.lose{color:#c0392b}.small{color:var(--mut);font-size:12px}"
        ".charts{display:grid;grid-template-columns:repeat(auto-fit,minmax(min(100%,520px),1fr));gap:16px}"
        ".chart{margin:0;background:var(--card);border:1px solid var(--line);border-radius:6px;padding:12px 12px 4px}"
        ".chart figcaption{font:600 14px system-ui,sans-serif;margin:0 0 4px}.chart figcaption span{color:var(--mut);font-weight:400}"
        ".chart svg{width:100%;height:auto;display:block}.grid{stroke:var(--line);stroke-width:1}.ax{fill:var(--mut);font:11px system-ui,sans-serif}"
        ".legend{display:flex;flex-wrap:wrap;gap:6px 18px;font:13px system-ui,sans-serif;margin:0 0 12px}"
        "footer{margin-top:28px;color:var(--mut);font:12px system-ui,sans-serif}"
        "</style></head><body><main>", "<title>Game results</title><style>" ":root{--bg:#f3efe6;--card:#fffdf8;--fg:#2b2620;--mut:#776d60;--line:#d9d0bf;--acc:#8a5a2b}" "@media (prefers-color-scheme:dark){:root{--bg:#1d1a16;--card:#27231e;--fg:#ece5d8;--mut:#a89d8c;--line:#3d362d;--acc:#d9a35f}}" "body{margin:0;background:var(--bg);color:var(--fg);font:15px/1.45 Georgia,'Times New Roman',serif}" "main{max-width:1180px;margin:0 auto;padding:28px max(16px,3vw) 48px}" "h1{font-size:28px;margin:0 0 4px;letter-spacing:.01em}h2{font-size:18px;margin:32px 0 10px;color:var(--acc)}" ".meta{color:var(--mut);font:14px/1.5 system-ui,sans-serif;display:flex;flex-wrap:wrap;gap:6px 22px}" ".tw{overflow-x:auto;background:var(--card);border:1px solid var(--line);border-radius:6px}" "table{border-collapse:collapse;width:100%;font:14px/1.4 system-ui,sans-serif;font-variant-numeric:tabular-nums}" "th,td{padding:8px 12px;border-bottom:1px solid var(--line);text-align:right;white-space:nowrap}" "th:first-child,td:first-child{text-align:left}thead th{font-size:12px;text-transform:uppercase;letter-spacing:.06em;color:var(--mut);font-weight:600}" "tr.me td{background:color-mix(in srgb,var(--acc) 10%,transparent)}tr:last-child td{border-bottom:0}" ".dot{display:inline-block;width:11px;height:11px;border-radius:50%;margin-right:8px;vertical-align:-1px}" ".res{font-weight:600}.win{color:#2e8b4a}.lose{color:#c0392b}.small{color:var(--mut);font-size:12px}" ".charts{display:grid;grid-template-columns:repeat(auto-fit,minmax(min(100%,520px),1fr));gap:16px}" ".chart{margin:0;background:var(--card);border:1px solid var(--line);border-radius:6px;padding:12px 12px 4px}" ".chart figcaption{font:600 14px system-ui,sans-serif;margin:0 0 4px}.chart figcaption span{color:var(--mut);font-weight:400}" ".chart svg{width:100%;height:auto;display:block}.grid{stroke:var(--line);stroke-width:1}.ax{fill:var(--mut);font:11px system-ui,sans-serif}" ".legend{display:flex;flex-wrap:wrap;gap:6px 18px;font:13px system-ui,sans-serif;margin:0 0 12px}" "footer{margin-top:28px;color:var(--mut);font:12px system-ui,sans-serif}" "</style></head><body><main>"));
    sb_put(&b, TR("<h1>R\xc3\xa9sultats de la partie</h1><div class=\"meta\"><span>Carte : <b>", "<h1>Game results</h1><div class=\"meta\"><span>Map: <b>")); sb_esc(&b, r->map);
    sb_fmt(&b, TR("</b></span><span>Mode : <b>%s</b></span><span>Dur\xc3\xa9" "e : <b>", "</b></span><span>Mode: <b>%s</b></span><span>Duration" ": <b>"), r->coop == 1 ? "coop" : r->coop == 2 ? TR("\xc3\xa9" "quipes", "" "teams") : "versus");
    sb_min(&b, r->dur10); sb_put(&b, TR("</b></span><span>Maladies : <b>", "</b></span><span>Diseases: <b>"));
    if (r->disease_set >= 0) sb_fmt(&b, TR("%d %%</b> (choix de l'h\xc3\xb4te)", "%d %%</b> (host's choice)"), r->disease_set); else sb_fmt(&b, TR("%d %%</b> (r\xc3\xa9glage de la carte)", "%d %%</b> (map setting)"), r->disease_val);
    sb_put(&b, "</span></div>");

    const smp_t *last = st_last(r);
    sb_put(&b, TR("<h2>Classement</h2><div class=\"tw\"><table><thead><tr><th>Joueur</th><th>R\xc3\xa9sultat</th><th>Villageois</th><th>Soldats</th>"
               "<th>B\xc3\xa2timents</th><th>B\xc3\xa9tail</th><th>Or</th><th>Villageois gagn\xc3\xa9s / perdus</th><th>B\xc3\xa2timents construits / perdus</th><th>Catastrophes</th></tr></thead><tbody>", "<h2>Ranking</h2><div class=\"tw\"><table><thead><tr><th>Player</th><th>Result</th><th>Villagers</th><th>Soldiers</th>" "<th>Buildings</th><th>Cattle</th><th>Gold</th><th>Villagers gained / lost</th><th>Buildings built / lost</th><th>Disasters</th></tr></thead><tbody>"));
    for (int j = 0; j < r->np; j++) {
        const st_player *pl = &r->pl[j]; int p = pl->num - 1;
        sb_fmt(&b, "<tr%s><td><span class=\"dot\" style=\"background:%s\"></span>", pl->num == r->me ? " class=\"me\"" : "", PCOLS[p]);
        sb_esc(&b, pl->name); sb_fmt(&b, TR(" <span class=\"small\">J%d%s</span></td>", " <span class=\"small\">P%d%s</span></td>"), pl->num, pl->num == r->me ? " \xc2\xb7 vous" : "");
        if (pl->res == 1) sb_put(&b, r->coop == 1 ? TR("<td class=\"res win\">Victoire commune</td>", "<td class=\"res win\">Shared victory</td>") : r->coop == 2 ? TR("<td class=\"res win\">Victoire d'\xc3\xa9" "quipe</td>", "<td class=\"res win\">Team victory" "</td>") : TR("<td class=\"res win\">Victoire</td>", "<td class=\"res win\">Victory</td>"));
        else if (pl->res == 3) { sb_put(&b, "<td class=\"res lose\">Abandon"); if (pl->elim10 >= 0) { sb_put(&b, " \xc2\xb7 "); sb_min(&b, (u32)pl->elim10); } sb_put(&b, "</td>"); }
        else if (pl->res == 2) { sb_put(&b, r->coop ? TR("<td class=\"res lose\">D\xc3\xa9" "faite commune", "<td class=\"res lose\">Shared" " defeat") : TR("<td class=\"res lose\">D\xc3\xa9" "faite", "<td class=\"res lose\">Def" "eat")); if (pl->elim10 >= 0) { sb_put(&b, " \xc2\xb7 "); sb_min(&b, (u32)pl->elim10); } sb_put(&b, "</td>"); }
        else if (pl->elim10 >= 0) { sb_put(&b, TR("<td class=\"res lose\">\xc3\x89limin\xc3\xa9 \xc2\xb7 ", "<td class=\"res lose\">Eliminated \xc2\xb7 ")); sb_min(&b, (u32)pl->elim10); sb_put(&b, "</td>"); }
        else sb_put(&b, TR("<td class=\"res\">En jeu</td>", "<td class=\"res\">Playing</td>"));
        if (last) sb_fmt(&b, "<td>%u <span class=\"small\">max %d</span></td><td>%u <span class=\"small\">max %d</span></td><td>%u</td><td>%u</td><td>%d <span class=\"small\">max %d</span></td>",
                         last->vil[p], st_peak(r, p, 0), last->sol[p], st_peak(r, p, 1), last->bld[p], last->cat[p], last->gold[p], st_peak(r, p, 3));
        else sb_put(&b, "<td></td><td></td><td></td><td></td><td></td>");
        sb_fmt(&b, "<td>%u / %u</td><td>%u / %u</td><td>%u</td></tr>", pl->gain, pl->lost, pl->built, pl->blost, pl->cata);
    }
    sb_put(&b, "</tbody></table></div>");

    sb_put(&b, TR("<h2>\xc3\x89volution</h2><div class=\"legend\">", "<h2>Evolution</h2><div class=\"legend\">"));
    for (int j = 0; j < r->np; j++) { sb_fmt(&b, "<span><span class=\"dot\" style=\"background:%s\"></span>", PCOLS[r->pl[j].num - 1]); sb_esc(&b, r->pl[j].name); sb_put(&b, "</span>"); }
    sb_put(&b, "</div><div class=\"charts\">");
    st_chart(&b, r, 0, TR("Villageois", "Villagers"), "nombre");
    st_chart(&b, r, 1, TR("Soldats", "Soldiers"), TR("tous m\xc3\xa9tiers militaires", "all military trades"));
    st_chart(&b, r, 2, TR("B\xc3\xa2timents", "Buildings"), TR("termin\xc3\xa9s", "finished"));
    st_chart(&b, r, 3, TR("Or", "Gold"), TR("r\xc3\xa9serve", "reserve"));
    sb_put(&b, TR("</div><footer>Relev\xc3\xa9 environ toutes les minutes de jeu par le module r\xc3\xa9seau, identique sur tous les PC. "
               "\xc2\xab Villageois gagn\xc3\xa9s \xc2\xbb compte les naissances et les villageois capturés ; \xc2\xab perdus \xc2\xbb, les morts et les captures subies. "
               "\xc2\xab Catastrophes \xc2\xbb compte les tirages qui visaient ce village (tous types d'\xc3\xa9v\xc3\xa9nements).</footer></main></body></html>", "</div><footer>Recorded about every minute of play by the network module, identical on all PCs. " "\xc2\xab Villagers gained \xc2\xbb counts births and captured villagers; \xc2\xab lost \xc2\xbb, deaths and captures suffered. " "\xc2\xab Disasters \xc2\xbb counts the draws that targeted this village (all kinds of events).</footer></main></body></html>"));
    return b.k;
}
