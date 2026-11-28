/* bbnet - cœur lockstep : hôte-relais en étoile.
 *
 * Principe : l'envoi n°k d'un joueur est la commande du tour k+delay.
 * L'hôte rassemble, pour chaque tour, la commande de chaque siège ; dès qu'un tour est
 * complet il diffuse le « paquet » de ce tour à tous (et se le livre à lui-même).
 * Chaque jeu n'exécute le tour t qu'après avoir reçu le paquet t : tous les PC exécutent
 * donc les mêmes commandes dans le même ordre.  Les tours 0..delay-1 sont vides.
 * Chaque commande porte l'empreinte de l'état du jeu au moment de l'envoi : l'hôte les
 * compare et signale toute désynchronisation. */
#include "core.h"

int bb_lang_en = 1;   /* langue des messages (voir core.h) */

/* ------------------------------------------------------------ utilitaires */
void bb_memcpy(void *d, const void *s, u32 n) { u8 *a = d; const u8 *b = s; while (n--) *a++ = *b++; }
void bb_memset(void *d, int v, u32 n) { u8 *a = d; while (n--) *a++ = (u8)v; }
int  bb_strlen(const char *s) { int n = 0; while (s[n]) n++; return n; }
void bb_strcpy(char *d, const char *s, int max) { int i = 0; for (; i < max - 1 && s[i]; i++) d[i] = s[i]; d[i] = 0; }


static int vfmt(char *o, int max, const char *f, va_list ap) {
    int k = 0;
    #define PUT(c) do { if (k < max - 1) o[k++] = (c); } while (0)
    for (; *f; f++) {
        if (*f != '%') { PUT(*f); continue; }
        f++;
        if (*f == 's') { const char *s = va_arg(ap, const char *); if (!s) s = "(null)"; while (*s) { PUT(*s); s++; } }   /* hors de PUT : sinon boucle sans fin quand le tampon est plein */
        else if (*f == 'd' || *f == 'u' || *f == 'x') {
            char t[12]; int n = 0; u32 v; int neg = 0;
            if (*f == 'd') { i32 x = va_arg(ap, i32); if (x < 0) { neg = 1; v = (u32)(-x); } else v = (u32)x; }
            else v = va_arg(ap, u32);
            u32 base = (*f == 'x') ? 16 : 10;
            do { u32 r = v % base; t[n++] = (char)(r < 10 ? '0' + r : 'a' + r - 10); v /= base; } while (v && n < 11);
            if (neg) PUT('-');
            while (n) { n--; PUT(t[n]); }
        } else if (*f == '%') PUT('%');
        else if (!*f) break;
    }
    o[k] = 0;
    #undef PUT
    return k;
}
int vfmt_pub(char *out, int max, const char *f, va_list ap) { return vfmt(out, max, f, ap); }
int bb_fmt(char *out, int max, const char *f, ...) { va_list ap; va_start(ap, f); int n = vfmt(out, max, f, ap); va_end(ap); return n; }
void bb_logf(const char *f, ...) { char b[512]; va_list ap; va_start(ap, f); vfmt(b, sizeof b, f, ap); va_end(ap); plat_log(b); }

u32 bb_crc32(const u8 *p, u32 n) {
    u32 c = 0xffffffffu;
    while (n--) { c ^= *p++; for (int k = 0; k < 8; k++) c = (c >> 1) ^ (0xedb88320u & (0u - (c & 1))); }
    return ~c;
}
u32 bb_fnv(u32 h, const void *p, u32 n) { const u8 *b = p; while (n--) { h ^= *b++; h *= 16777619u; } return h; }

/* ------------------------------------------------------------ trames */
/* trame : u32 longueur (type + données), u8 type, données */
static void w32(u8 *p, u32 v) { p[0] = (u8)v; p[1] = (u8)(v >> 8); p[2] = (u8)(v >> 16); p[3] = (u8)(v >> 24); }
static u32  r32(const u8 *p) { return p[0] | (p[1] << 8) | (p[2] << 16) | ((u32)p[3] << 24); }
static void w16(u8 *p, u16 v) { p[0] = (u8)v; p[1] = (u8)(v >> 8); }
static u16  r16(const u8 *p) { return (u16)(p[0] | (p[1] << 8)); }

static int send_frame(int s, u8 type, const void *data, u32 n) {
    u8 h[5]; w32(h, n + 1); h[4] = type;
    if (plat_send(s, h, 5)) return -1;
    if (n && plat_send(s, data, (int)n)) return -1;
    return 0;
}

/* tampon de réception par connexion */
#define RXMAX 8192
typedef struct { int sock; int seat; int used; u8 rx[RXMAX]; u32 rxn; u32 last_rx, last_cmd, since; u32 hist_next, hist_end; } conn_t;

/* lit ce qui est disponible ; rappelle cb pour chaque trame complète ; -1 si fermé */
static int pump(conn_t *c, void (*cb)(conn_t *, u8, const u8 *, u32)) {
    int r = plat_recv(c->sock, c->rx + c->rxn, (int)(RXMAX - c->rxn));
    if (r <= 0) return -1;
    c->last_rx = plat_ms();
    c->rxn += (u32)r;
    for (;;) {
        if (c->rxn < 5) break;
        u32 len = r32(c->rx);
        if (len < 1 || len > RXMAX - 4) return -1;           /* trame invalide */
        if (c->rxn < 4 + len) break;
        cb(c, c->rx[4], c->rx + 5, len - 1);
        bb_memcpy(c->rx, c->rx + 4 + len, c->rxn - 4 - len);
        c->rxn -= 4 + len;
    }
    return 0;
}

/* ------------------------------------------------------------ état */
static bb_cfg  CFG;
static int     g_welcomed, g_myseat, g_desync, g_stop;
static char    g_why[96];        /* raison de l'arrêt côté client */

/* Journal de TOUS les paquets de la partie, au format réseau (hôte et invités).
 * Le jeu y lit le tour à exécuter ; l'hôte s'en sert pour renvoyer toute la partie à un joueur
 * qui revient après une coupure : son jeu la rejoue en accéléré jusqu'à rattraper les autres. */
static u8  *LG;   static u32 LGcap, LGlen;       /* paquets à la suite : u16 taille + paquet */
static u32 *LIX;  static u32 LIXcap;             /* LIX[t] = position + 1 du paquet du tour t (0 = pas reçu) */
static u32 *HREF; static u32 HREFcap;            /* hôte : empreinte de référence de chaque tour (0 = aucune) */
static u32  g_have;                              /* plus grand tour reçu + 1 */
static int grow(void **pp, u32 *cap, u32 need, u32 unit) {          /* sous verrou ; mémoire neuve à zéro */
    if (need <= *cap) return 1;
    u32 nc = *cap ? *cap : 4096; while (nc < need) nc *= 2;
    void *n = plat_alloc(nc * unit); if (!n) { bb_logf(TR("memoire insuffisante (%u octets)", "not enough memory (%u bytes)"), nc * unit); return 0; }
    if (*pp) { bb_memcpy(n, *pp, *cap * unit); plat_free(*pp); }
    *pp = n; *cap = nc; return 1;
}
static int log_has(u32 t) { return t < LIXcap && LIX[t]; }
static void log_put(u32 t, const u8 *p, u32 n) {
    if (log_has(t) || n > 0xffff) return;
    if (!grow((void **)&LIX, &LIXcap, t + 1, 4) || !grow((void **)&LG, &LGcap, LGlen + 2 + n, 1)) return;
    LG[LGlen] = (u8)n; LG[LGlen + 1] = (u8)(n >> 8); bb_memcpy(LG + LGlen + 2, p, n);
    LIX[t] = LGlen + 1; LGlen += 2 + n;
    if (t + 1 > g_have) g_have = t + 1;
}
static const u8 *log_get(u32 t, u32 *n) {
    if (!log_has(t)) return 0;
    const u8 *q = LG + LIX[t] - 1; *n = (u32)(q[0] | (q[1] << 8)); return q + 2;
}
static void href_put(u32 t, u32 h) { if (grow((void **)&HREF, &HREFcap, t + 1, 4)) HREF[t] = h; }
static u32  href_get(u32 t) { return t < HREFcap ? HREF[t] : 0; }
static u32      g_exec;           /* prochain tour à exécuter */
static u32      g_sendk;          /* nombre d'envois de ce PC */

/* collecte côté hôte */
typedef struct { u32 turn; int used; u8 have; u8 hmask; u32 hash[BB_MAXS]; u16 len[BB_MAXS]; u8 msg[BB_MAXS][BB_MSGMAX]; } col_t;
static col_t   COL[BB_RING];
static u32     g_nextb;           /* prochain tour à diffuser */
static int     seat_state[BB_MAXS]; /* SEAT_FREE, SEAT_ON, SEAT_GONE, SEAT_AWAY (déconnecté, place gardée), SEAT_BACK (revenu, rattrape) */
static u32     AWAY_T[BB_MAXS];   /* hôte : début de la déconnexion */
static u32     ACT_FROM[BB_MAXS]; /* hôte : premier tour où la partie attend de nouveau ce siège (après un retour) */
static u8      AWAY_TOLD[BB_MAXS], RJ_BAD[BB_MAXS];
static u16     PING[BB_MAXS] = { 0, BB_NOPING, BB_NOPING, BB_NOPING }; /* hôte : mesuré ; client : reçu de l'hôte */
static u32     g_lastping;
static conn_t  CONN[8];
static int     g_listen = -1;

/* client */
static conn_t  HOSTC;
static u8      PEND[64][4 + 4 + 2 + BB_MSGMAX];  /* commandes émises avant WELCOME */
static u16     PENDN[64];
static int     g_npend;
/* client : copie des commandes envoyées (si l'hôte part, ce PC continue seul avec elles) */
#define SENTR 64
typedef struct { u32 turn, hash; u16 len; u8 ok; u8 msg[BB_MSGMAX]; } sent_t;
static sent_t  SENTH[SENTR];
static int     g_solo, g_started;
/* attente (hôte : calculée ; client : reçue par F_WAIT) */
static u8      g_waitm; static u32 g_waits, g_waitl, g_waitt, g_nbt;
static u8      g_kick;            /* hôte : sièges à exclure (commande /exclure) */
static u32 silence_ms(void) { return CFG.silence_ms > 0 ? (u32)CFG.silence_ms : BB_SILENCE; }
static u32 stall_ms(void)   { return CFG.stall_ms > 0 ? (u32)CFG.stall_ms : BB_STALL; }
static u32 away_wait(void)  { return CFG.away_wait_ms > 0 ? (u32)CFG.away_wait_ms : BB_AWAY_WAIT; }
static u32 away_keep(void)  { return CFG.away_keep_ms > 0 ? (u32)CFG.away_keep_ms : BB_AWAY_KEEP; }
static u32     g_lost_at;         /* client : connexion à l'hôte perdue depuis (0 = connecté) */
static volatile int g_dbg_drop;
static void sent_keep(u32 turn, u32 hash, const u8 *msg, u16 len) {
    sent_t *e = &SENTH[turn % SENTR]; e->turn = turn; e->hash = hash; e->len = len; bb_memcpy(e->msg, msg, len); e->ok = 1;
}

/* messages à afficher */
static char    NOTE[8][96];
static int     g_nh, g_nt;
static void notice(const char *s) {
    plat_lock(); bb_strcpy(NOTE[g_nt & 7], s, 96); g_nt++; if (g_nt - g_nh > 8) g_nh = g_nt - 8; plat_unlock();
    bb_logf("[note] %s", s);
}

const bb_cfg *core_cfg(void) { return &CFG; }
int  core_welcomed(void) { return g_welcomed; }
int  core_my_seat(void)  { return g_myseat; }
u32  core_exec_turn(void) { return g_exec; }
int  core_desynced(void) { return g_desync; }

int core_notice(char *out, int max) {
    int ok = 0; plat_lock();
    if (g_nh < g_nt) { bb_strcpy(out, NOTE[g_nh & 7], max); g_nh++; ok = 1; }
    plat_unlock(); return ok;
}

/* ------------------------------------------------------------ hôte */
/* paquet : u32 tour, u8 n, puis par siège u16 longueur (BB_GONE = parti) + commande */
static int bundle_parse(const u8 *p, u32 n, u32 *turn, int *ns, u16 *lens, u8 (*msgs)[BB_MSGMAX], u8 *gone) {
    if (n < 5) return 0;
    *turn = r32(p); int k0 = p[4]; u32 k = 5; u8 g = 0;
    if (k0 > BB_MAXS) return 0;
    for (int s = 0; s < k0; s++) {
        if (k + 2 > n) return 0;
        u16 L = r16(p + k); k += 2;
        if (L == BB_GONE) { if (lens) lens[s] = 0; g |= (u8)(1 << s); continue; }
        if (L > BB_MSGMAX || k + L > n) return 0;
        if (lens) { lens[s] = L; bb_memcpy(msgs[s], p + k, L); }
        k += L;
    }
    *ns = k0; if (gone) *gone = g; return 1;
}
static void notify_all(const char *m) {              /* sous verrou : à l'écran de tous les PC */
    notice(m); u8 t[96]; int L = bb_strlen(m); if (L > 95) L = 95; bb_memcpy(t, m, (u32)L); 
    for (int i = 0; i < 8; i++) if (CONN[i].used && CONN[i].seat > 0) send_frame(CONN[i].sock, F_NOTICE, t, (u32)L);
}
/* la partie attend-elle ce siège pour le tour t ? */
static int seat_need(int s, u32 t, u32 now) {
    if (seat_state[s] == SEAT_FREE) return 1;            /* pas encore arrivé : la partie l'attend */
    if (seat_state[s] == SEAT_ON) return t >= ACT_FROM[s];
    if (seat_state[s] == SEAT_AWAY) return now - AWAY_T[s] < away_wait();
    return 0;
}

static void broadcast(u8 type, const void *p, u32 n) {
    for (int i = 0; i < 8; i++) if (CONN[i].used && CONN[i].seat > 0) send_frame(CONN[i].sock, type, p, n);
}
/* noms des joueurs de chaque siège : l'hôte les connaît (HELLO) et les diffuse à chaque arrivée */
static char NAMES[BB_MAXS][32];
/* discussion : le texte passe par l'hôte, qui le renvoie à tous avec le siège de l'auteur (hors simulation) */
#define CHATMAX 72
static char CHATQ[16][CHATMAX]; static u8 CHATS[16]; static u32 g_ch, g_ct;
static void chat_push(int seat, const char *t) {          /* sous verrou */
    bb_strcpy(CHATQ[g_ct & 15], t, CHATMAX); CHATS[g_ct & 15] = (u8)seat; g_ct++; if (g_ct - g_ch > 16) g_ch = g_ct - 16;
}
static void chat_relay(int seat, const char *t) {         /* hôte, sous verrou : à tous les invités et à soi */
    u8 f[1 + CHATMAX]; f[0] = (u8)seat; int n = bb_strlen(t); if (n > CHATMAX - 1) n = CHATMAX - 1;
    bb_memcpy(f + 1, t, (u32)n); broadcast(F_CHAT, f, 1 + (u32)n); chat_push(seat, t);
}
void core_chat_send(const char *t) {
    char m[CHATMAX]; bb_strcpy(m, t, CHATMAX); int n = bb_strlen(m); if (!n) return;
    if (m[0] == '/') {                        /* commandes : seul l'hôte peut exclure */
        const char *c = m + 1; const char *w = "exclure";   /* /exclure ou /kick */
        int i = 0; while (w[i] && (c[i] | 32) == w[i]) i++;
        if (w[i]) { w = "kick"; i = 0; while (w[i] && (c[i] | 32) == w[i]) i++; }
        if (!w[i]) {
            const char *d = c + i; while (*d == ' ') d++;
            int seat = *d >= '1' && *d <= '9' ? *d - '1' : -1;
            if (!CFG.is_host) notice(TR("Seul l'hote peut exclure un joueur", "Only the host can kick a player"));
            else if (seat < 1 || seat >= CFG.nseats) notice(TR("Usage : /exclure N (N = numero du joueur, 2 a 4)", "Usage: /kick N (N = player number, 2 to 4)"));
            else if (seat_state[seat] == SEAT_GONE) notice(TR("Ce joueur a deja quitte la partie", "This player has already left the game"));
            else { plat_lock(); g_kick |= (u8)(1 << seat); plat_unlock(); char t[64]; bb_fmt(t, sizeof t, TR("Exclusion du joueur %d...", "Kicking player %d..."), seat + 1); notice(t); }
            return;
        }
    }
    plat_lock();
    if (CFG.is_host) chat_relay(0, m);
    else if (g_welcomed && HOSTC.used) send_frame(HOSTC.sock, F_CHAT, m, (u32)n);
    plat_unlock();
}
int core_chat_poll(int *seat, char *out, int max) {
    int ok = 0; plat_lock();
    if (g_ch != g_ct) { *seat = CHATS[g_ch & 15]; bb_strcpy(out, CHATQ[g_ch & 15], max); g_ch++; ok = 1; }
    plat_unlock(); return ok;
}
void core_seat_name(int s, char *out, int max) {
    plat_lock();
    if (s >= 0 && s < BB_MAXS && NAMES[s][0]) bb_strcpy(out, NAMES[s], max); else bb_fmt(out, max, TR("Joueur %d", "Player %d"), s + 1);
    plat_unlock();
}

/* diffuse tous les tours complets ; appelé sous verrou */
static void host_flush(void) {
    static u8 out[4 + 1 + BB_MAXS * (1 + 2 + BB_MSGMAX)];
    for (;;) {
        col_t *c = &COL[g_nextb % BB_RING];
        u8 need = 0; u32 now = plat_ms();
        for (int s = 0; s < CFG.nseats; s++) if (seat_need(s, g_nextb, now)) need |= (u8)(1 << s);
        if (!(c->used && c->turn == g_nextb && (c->have & need) == need)) {
            if (need == 0 && CFG.nseats) { /* tous partis sauf... ne devrait pas arriver (l'hôte est le siège 0) */ }
            break;
        }
        /* empreintes */
        u32 ref = 0; int refset = 0, bad = 0;
        for (int s = 0; s < CFG.nseats; s++) if (c->hmask & (1 << s)) {
            if (!refset) { ref = c->hash[s]; refset = 1; } else if (c->hash[s] != ref) bad = 1;
        }
        href_put(g_nextb, refset ? ref : 0);
        if (bad && !g_desync) {
            g_desync = 1;
            u8 d[4]; w32(d, g_nextb); broadcast(F_DESYNC, d, 4);
            char m[96]; bb_fmt(m, sizeof m, TR("DESYNCHRONISATION au tour %u", "DESYNC at turn %u"), g_nextb);
            notice(m);
            for (int s = 0; s < CFG.nseats; s++) bb_logf(TR("  siege %d empreinte %x", "  seat %d hash %x"), s, c->hash[s]);
        }
        /* paquet : u32 tour, u8 n, puis par siège u16 longueur + commande */
        u32 k = 0; w32(out, g_nextb); k = 4; out[k++] = (u8)CFG.nseats;
        u16 lens[BB_MAXS]; u8 (*msgs)[BB_MSGMAX] = c->msg; u8 gone = 0; (void)lens;
        for (int s = 0; s < CFG.nseats; s++) {
            if (seat_state[s] == SEAT_GONE) { lens[s] = 0; gone |= (u8)(1 << s); w16(out + k, BB_GONE); k += 2; continue; }
            u16 L = (c->have & (1 << s)) ? c->len[s] : 0;
            lens[s] = L; w16(out + k, L); k += 2; bb_memcpy(out + k, msgs[s], L); k += L;
        }
        broadcast(F_BUNDLE, out, k);
        log_put(g_nextb, out, k); (void)gone;
        c->used = 0;
        g_nextb++; g_nbt = plat_ms();
    }
}

/* commande reçue (ou locale) pour le siège s ; appelé sous verrou */
static void host_ingest(int s, u32 turn, u32 hash, int hashed, const u8 *msg, u16 len) {
    if (turn < g_nextb) {                               /* trop tard : un joueur revenu rejoue la partie */
        u32 ref = href_get(turn);
        if (hashed && ref && hash != ref && !RJ_BAD[s]) {
            RJ_BAD[s] = 1; char nm[32]; core_seat_name(s, nm, sizeof nm);
            char m[96]; bb_fmt(m, sizeof m, TR("Rattrapage de %s : etat different au tour %u (desynchronisation)", "Catch-up of %s: different state at turn %u (desync)"), nm, turn); notify_all(m);
            bb_logf(TR("siege %d : empreinte %x au lieu de %x au tour %u", "seat %d: hash %x instead of %x at turn %u"), s + 1, hash, ref, turn);
        }
        return;
    }
    if (seat_state[s] == SEAT_BACK) {                   /* a rattrapé : la partie l'attend de nouveau à partir de ce tour */
        seat_state[s] = SEAT_ON; ACT_FROM[s] = turn;
        char nm[32]; core_seat_name(s, nm, sizeof nm);
        char m[96]; bb_fmt(m, sizeof m, TR("%s (joueur %d) a rattrape la partie", "%s (player %d) has caught up"), nm, s + 1); notify_all(m);
        bb_logf(TR("siege %d actif de nouveau a partir du tour %u", "seat %d active again from turn %u"), s + 1, turn);
    }
    if (turn >= g_nextb + BB_RING - 8) { bb_logf(TR("tour %u hors fenetre", "turn %u outside the window"), turn); return; }
    col_t *c = &COL[turn % BB_RING];
    if (!c->used || c->turn != turn) { bb_memset(c, 0, sizeof *c); c->turn = turn; c->used = 1; }
    if (len > BB_MSGMAX) len = BB_MSGMAX;
    bb_memcpy(c->msg[s], msg, len); c->len[s] = len; c->have |= (u8)(1 << s);
    if (hashed) { c->hash[s] = hash; c->hmask |= (u8)(1 << s); }
    /* premier envoi de ce siège : ses tours 0..delay-1 sont vides */
    if (turn == (u32)CFG.delay) for (u32 t = 0; t < (u32)CFG.delay; t++) {
        col_t *e = &COL[t % BB_RING];
        if (t < g_nextb) continue;
        if (!e->used || e->turn != t) { bb_memset(e, 0, sizeof *e); e->turn = t; e->used = 1; }
        e->len[s] = 0; e->have |= (u8)(1 << s);
    }
    host_flush();
}

static conn_t *conn_of(int seat);
static void host_drop_why(conn_t *c, const char *why, const char *tell, int kick);
static int key_eq(const char *a, const char *b) { for (int i = 0; i < 31; i++) { int x = a[i] | 32, y = b[i] | 32; if (a[i] != b[i] && x != y) return 0; if (!a[i]) return 1; } return 1; }
static void host_frame(conn_t *c, u8 type, const u8 *p, u32 n) {
    if (type == F_HELLO && n >= 4 + 2 + 1 + 32 + 4) {
        u32 magic = r32(p); u16 ver = r16(p + 4); u8 want = p[6];
        char name[33]; bb_memcpy(name, p + 7, 32); name[32] = 0; u32 crc = r32(p + 39);
        u32 from = n >= 47 ? r32(p + 43) : 0; int hint = n >= 48 ? p[47] - 1 : -1; int rejoin = 0;
        if (magic != BB_MAGIC || ver != BB_VERSION) { const char *m = TR("Version du module differente", "Different module version"); send_frame(c->sock, F_REJECT, m, (u32)bb_strlen(m)); c->seat = -1; return; }
        u8 w[160]; bb_memset(w, 0, sizeof w);
        int seat = 0;
        if (want == 1) {
            if (crc != CFG.mapcrc) { const char *m = TR("Carte differente de celle de l'hote", "Map different from the host's"); send_frame(c->sock, F_REJECT, m, (u32)bb_strlen(m)); c->seat = -1; return; }
            plat_lock();
            for (int s = 1; s < CFG.nseats; s++) if (seat_state[s] == SEAT_FREE) { seat = s; break; }
            if (seat) seat_state[seat] = SEAT_ON;
            else if (g_started) {
                /* son ancienne connexion n'est peut-être pas encore vue comme perdue : on la remplace */
                if (hint > 0 && hint < CFG.nseats && (seat_state[hint] == SEAT_ON || seat_state[hint] == SEAT_BACK) && key_eq(NAMES[hint], name)) {
                    conn_t *old = conn_of(hint);
                    if (old && old != c) { bb_logf(TR("siege %d : ancienne connexion remplacee", "seat %d: old connection replaced"), hint + 1); host_drop_why(old, TR("connexion remplacee", "connection replaced"), 0, 0); }
                }
                for (int s = 1; s < CFG.nseats && !seat; s++) if (seat_state[s] == SEAT_AWAY && key_eq(NAMES[s], name)) seat = s;
                for (int s = 1; s < CFG.nseats && !seat; s++) if (seat_state[s] == SEAT_AWAY) seat = s;
                if (seat) {
                    rejoin = 1; seat_state[seat] = SEAT_BACK; ACT_FROM[seat] = 0xffffffffu; RJ_BAD[seat] = 0;
                    c->hist_next = from < g_nextb ? from : g_nextb; c->hist_end = g_nextb;
                }
            }
            plat_unlock();
            int gone = 0; for (int s = 1; s < CFG.nseats; s++) if (seat_state[s] == SEAT_GONE) gone = 1;
            if (!seat && (gone || g_started)) { const char *m = TR("partie deja commencee, et aucune place n'est gardee pour vous", "game already started, and no seat is kept for you"); send_frame(c->sock, F_REJECT, m, (u32)bb_strlen(m)); c->seat = -1; bb_logf(TR("refus de %s : partie deja commencee", "refusing %s: game already started"), name); return; }
            if (!seat) { const char *m = TR("Partie complete", "Game full"); bb_logf(TR("refus de %s : partie complete", "refusing %s: game full"), name); send_frame(c->sock, F_REJECT, m, (u32)bb_strlen(m)); c->seat = -1; return; }
            c->seat = seat; c->since = plat_ms(); c->last_cmd = 0;
            char m[96];
            if (rejoin) { bb_fmt(m, sizeof m, TR("%s revient (joueur %d) : rattrapage de la partie", "%s is back (player %d): catching up"), name, seat + 1); notify_all(m);
                          bb_logf(TR("siege %d revenu : historique des tours %u a %u", "seat %d back: history of turns %u to %u"), seat + 1, c->hist_next, c->hist_end); }
            else { bb_fmt(m, sizeof m, TR("%s a rejoint (siege %d)", "%s joined (seat %d)"), name, seat + 1); notice(m); }
            plat_lock(); bb_strcpy(NAMES[seat], name, 32); bb_strcpy(NAMES[0], CFG.name, 32); plat_unlock();
        }
        int k = 0; w[k++] = (u8)seat; w[k++] = (u8)CFG.nseats;
        for (int s = 0; s < BB_MAXS; s++) w[k++] = CFG.seat_player[s];
        w[k++] = (u8)CFG.delay; w[k++] = (u8)CFG.mode; w32(w + k, CFG.mapcrc); k += 4;
        w32(w + k, want == 0 ? CFG.maplen : 0); k += 4; bb_memcpy(w + k, CFG.mapname, 64); k += 64; w[k++] = (u8)(CFG.disease < 0 ? 255 : CFG.disease); w[k++] = (u8)(CFG.fow ? 1 : 0);
        for (int i = 0; i < 4; i++) w[k++] = CFG.team[i];
        for (int i = 0; i < 4; i++) w[k++] = CFG.occ[i];
        w[k++] = (u8)CFG.ai_level;
        w[k++] = (u8)rejoin; w32(w + k, g_nextb); k += 4;
        w32(w + k, (u32)CFG.gold); k += 4; w[k++] = (u8)CFG.tech;
        send_frame(c->sock, F_WELCOME, w, (u32)k);
        if (want == 1) { u8 nm[BB_MAXS * 32]; plat_lock(); bb_memcpy(nm, NAMES, sizeof nm); plat_unlock(); broadcast(F_NAMES, nm, sizeof nm); }
        if (want == 0) { if (CFG.map) send_frame(c->sock, F_MAP, CFG.map, CFG.maplen); c->seat = -1; } /* simple téléchargement */
    } else if (type == F_PONG && c->seat > 0 && n >= 4) {
        u32 t = plat_hr_tenth_ms(plat_hr() - r32(p));
        u32 ms = (t + 5) / 10; if (ms > 9999) ms = 9999;
        PING[c->seat] = (u16)ms;
    } else if (type == F_CHAT && c->seat > 0 && n >= 1) {
        char t[CHATMAX]; u32 k = n < CHATMAX - 1 ? n : CHATMAX - 1; bb_memcpy(t, p, k); t[k] = 0;
        plat_lock(); chat_relay(c->seat, t); plat_unlock();
    } else if (type == F_CMD && c->seat > 0 && n >= 10) {
        u32 turn = r32(p), hash = r32(p + 4); u16 len = r16(p + 8);
        if (len > n - 10) return;
        c->last_cmd = plat_ms();
        plat_lock(); host_ingest(c->seat, turn, hash, hash != 0, p + 10, len); plat_unlock();
    }
}

static void seat_gone(int seat, const char *why) {      /* sous verrou */
    seat_state[seat] = SEAT_GONE; PING[seat] = BB_NOPING;
    char nm[32]; core_seat_name(seat, nm, sizeof nm);
    char m[96]; bb_fmt(m, sizeof m, TR("%s (joueur %d) a quitte la partie%s%s", "%s (player %d) left the game%s%s"), nm, seat + 1, why ? " : " : "", why ? why : ""); notice(m);
    u8 t[96]; int L = bb_strlen(m); bb_memcpy(t, m, (u32)L); broadcast(F_NOTICE, t, (u32)L);
    bb_logf(TR("siege %d parti a partir du tour %u", "seat %d left from turn %u"), seat + 1, g_nextb);
    host_flush();
}
/* déconnecté en cours de partie : la partie l'attend away_wait, puis continue sans lui ; place gardée away_keep */
static void seat_away(int seat, const char *why, int nopause) {   /* sous verrou */
    /* reparti pendant son rattrapage : le délai court toujours depuis la première coupure (un jeu figé
     * qui se reconnecte en boucle finit donc par libérer sa place) */
    if (seat_state[seat] != SEAT_BACK) AWAY_T[seat] = plat_ms() - (nopause ? away_wait() : 0);
    seat_state[seat] = SEAT_AWAY; PING[seat] = BB_NOPING; AWAY_TOLD[seat] = (u8)nopause;
    char nm[32]; core_seat_name(seat, nm, sizeof nm); char m[96];
    u32 el = plat_ms() - AWAY_T[seat], rest = el < away_keep() ? (away_keep() - el) / 1000 : 0;
    if (nopause) bb_fmt(m, sizeof m, TR("%s (joueur %d) est deconnecte : place gardee %u s", "%s (player %d) is disconnected: seat kept %u s"), nm, seat + 1, rest);
    else bb_fmt(m, sizeof m, TR("%s (joueur %d) est deconnecte%s%s : la partie l'attend %u s", "%s (player %d) is disconnected%s%s: the game waits %u s"), nm, seat + 1, why ? " - " : "", why ? why : "", away_wait() / 1000);
    notify_all(m);
    bb_logf(TR("siege %d deconnecte au tour %u (%s), place gardee %u s", "seat %d disconnected at turn %u (%s), seat kept %u s"), seat + 1, g_nextb, why ? why : "-", away_keep() / 1000);
    host_flush();
}
static void host_drop_why(conn_t *c, const char *why, const char *tell, int kick) {
    plat_lock();
    if (tell && c->used && c->seat > 0) {     /* exclu alors que son PC répond encore : il le saura (sinon il continuerait seul) */
        send_frame(c->sock, F_REJECT, tell, (u32)bb_strlen(tell));
    }
    int seat = c->seat; c->seat = 0;
    plat_close(c->sock); c->used = 0; c->hist_next = c->hist_end = 0;
    if (seat > 0 && (seat_state[seat] == SEAT_ON || seat_state[seat] == SEAT_BACK)) {
        if (kick == 1 || !g_started) seat_gone(seat, why);
        else seat_away(seat, why, seat_state[seat] == SEAT_BACK || kick == 2);   /* 2 : bloqué, déjà attendu longtemps */
    }
    plat_unlock();
}
static void host_drop(conn_t *c) { host_drop_why(c, 0, 0, 0); }
static conn_t *conn_of(int seat) { for (int i = 0; i < 8; i++) if (CONN[i].used && CONN[i].seat == seat) return &CONN[i]; return 0; }
/* surveillance (fil réseau de l'hôte, sous verrou) : connexions muettes, joueurs bloqués, exclusions */
static void host_watch(u32 now) {
    col_t *c = &COL[g_nextb % BB_RING];
    u8 have = (c->used && c->turn == g_nextb) ? c->have : 0, wait = 0;
    u32 left = 0xffffffffu, waited = g_nbt ? (now - g_nbt) / 1000 : 0;
    for (int s = 1; s < CFG.nseats; s++) {
        conn_t *k = conn_of(s);
        if (g_kick & (1 << s)) {
            g_kick &= (u8)~(1 << s);
            if (k) { bb_logf(TR("siege %d exclu par l'hote", "seat %d kicked by the host"), s + 1); host_drop_why(k, TR("exclu par l'hote", "kicked by the host"), TR("l'hote vous a exclu", "the host kicked you"), 1); }
            else if (seat_state[s] == SEAT_FREE || seat_state[s] == SEAT_AWAY) { bb_logf(TR("siege %d libre : la partie ne l'attend plus", "seat %d free: the game no longer waits for it"), s + 1); seat_gone(s, TR("place liberee par l'hote", "seat freed by the host")); }
            continue;
        }
        if (seat_state[s] == SEAT_AWAY) {                 /* déconnecté : pause, puis la partie continue sans lui, puis abandon */
            u32 el = now - AWAY_T[s];
            if (el >= away_keep()) { bb_logf(TR("siege %d : absent depuis %u s", "seat %d: absent for %u s"), s + 1, el / 1000); char w2[48]; bb_fmt(w2, sizeof w2, TR("absent depuis %u s", "absent for %u s"), el / 1000); seat_gone(s, w2); continue; }
            if (el >= away_wait()) {
                if (!AWAY_TOLD[s]) { AWAY_TOLD[s] = 1; char nm[32]; core_seat_name(s, nm, sizeof nm); char m[96];
                    bb_fmt(m, sizeof m, TR("La partie continue sans %s ; sa place est gardee %u s", "The game goes on without %s; their seat is kept %u s"), nm, (away_keep() - el) / 1000); notify_all(m); host_flush(); }
                continue;
            }
            if (!(have & (1 << s))) { wait |= (u8)(1 << s); u32 l = (away_wait() - el) / 1000; if (l < left) left = l; }
            continue;
        }
        if ((seat_state[s] != SEAT_ON && seat_state[s] != SEAT_BACK) || !k) continue;
        if (now - k->last_rx > silence_ms()) {
            bb_logf(TR("siege %d : aucune nouvelle depuis %u s", "seat %d: no news for %u s"), s + 1, (now - k->last_rx) / 1000);
            host_drop_why(k, TR("connexion perdue", "connection lost"), 0, 0); continue;
        }
        if (seat_state[s] == SEAT_BACK) {                 /* revenu : il doit rejouer la partie (commandes en retard) ; figé = déconnecté */
            u32 ref = k->last_cmd > k->since ? k->last_cmd : k->since;
            if (now - ref > stall_ms()) { bb_logf(TR("siege %d : aucun rattrapage depuis %u s", "seat %d: no catch-up for %u s"), s + 1, (now - ref) / 1000); host_drop_why(k, TR("ne repond plus", "no longer answers"), 0, 2); }
            continue;
        }
        if (seat_state[s] != SEAT_ON || g_nextb < ACT_FROM[s] || (have & (1 << s))) continue;
        wait |= (u8)(1 << s);
        /* bloqué : la partie l'attend, alors que ce PC a déjà joué (sinon il charge encore la carte) */
        if (k->last_cmd && g_sendk && g_nbt) {
            u32 ref = k->last_cmd > g_nbt ? k->last_cmd : g_nbt, el = now - ref;
            if (el > stall_ms()) { bb_logf(TR("siege %d : aucune commande depuis %u s", "seat %d: no command for %u s"), s + 1, el / 1000); host_drop_why(k, TR("ne repond plus", "no longer answers"), 0, 2); wait &= (u8)~(1 << s); continue; }
            u32 l = (stall_ms() - el) / 1000; if (l < left) left = l;
        }
    }
    if (left == 0xffffffffu) left = 0;
    g_waitm = waited >= 2 ? wait : 0; g_waits = waited; g_waitl = left; g_waitt = now;
    if (g_waitm || waited < 4) { u8 f[5]; f[0] = g_waitm; w16(f + 1, (u16)(waited > 65535 ? 65535 : waited)); w16(f + 3, (u16)left); broadcast(F_WAIT, f, 5); }
}

static void host_thread(void *arg) {
    (void)arg;
    plat_net_init();
    g_listen = plat_listen(CFG.port);
    if (g_listen < 0) { char m[96]; bb_fmt(m, sizeof m, TR("Impossible d'ecouter sur le port %u", "Cannot listen on port %u"), (u32)CFG.port); notice(m); return; }
    bb_logf(TR("hote : ecoute sur le port %u, %d sieges, mode %d, delai %d", "host: listening on port %u, %d seats, mode %d, delay %d"), (u32)CFG.port, CFG.nseats, CFG.mode, CFG.delay);
    while (!g_stop) {
        int socks[9], idx[9], rd[9], n = 0;
        socks[n] = g_listen; idx[n++] = -1;
        for (int i = 0; i < 8; i++) if (CONN[i].used) { socks[n] = CONN[i].sock; idx[n++] = i; }
        u32 now = plat_ms();
        if (now - g_lastping >= 1000) {          /* mesure du ping, et diffusion du tableau */
            g_lastping = now;
            u8 st[4]; w32(st, plat_hr());
            u8 tab[1 + 2 * BB_MAXS]; tab[0] = (u8)CFG.nseats;
            plat_lock();
            for (int i = 0; i < 8; i++) if (CONN[i].used && CONN[i].seat > 0) send_frame(CONN[i].sock, F_PING, st, 4);
            for (int s = 0; s < BB_MAXS; s++) w16(tab + 1 + 2 * s, PING[s]);
            broadcast(F_PINGS, tab, sizeof tab);
            host_watch(now);
            plat_unlock();
        }
        if (g_kick) { plat_lock(); host_watch(now); plat_unlock(); }
        int streaming = 0;
        for (int i = 0; i < 8; i++) if (CONN[i].used && CONN[i].seat > 0 && CONN[i].hist_next < CONN[i].hist_end) {
            plat_lock();
            conn_t *c = &CONN[i];
            for (int q = 0; q < 200 && c->used && c->hist_next < c->hist_end; q++, c->hist_next++) {
                u32 L; const u8 *b = log_get(c->hist_next, &L);
                if (b && send_frame(c->sock, F_BUNDLE, b, L)) { host_drop(c); break; }
            }
            if (c->used && c->hist_next >= c->hist_end) bb_logf(TR("siege %d : historique envoye (%u tours)", "seat %d: history sent (%u turns)"), c->seat + 1, c->hist_end);
            if (c->used && c->hist_next < c->hist_end) streaming = 1;
            plat_unlock();
        }
        if (plat_select(socks, n, streaming ? 0 : 100, rd) <= 0) continue;
        for (int j = 0; j < n; j++) if (rd[j]) {
            if (idx[j] < 0) {
                int s = plat_accept(g_listen); if (s < 0) continue;
                int i = 0; while (i < 8 && CONN[i].used) i++;
                if (i == 8) { plat_close(s); continue; }
                bb_memset(&CONN[i], 0, sizeof CONN[i]); CONN[i].used = 1; CONN[i].sock = s; CONN[i].seat = 0; CONN[i].last_rx = CONN[i].since = plat_ms();
            } else {
                conn_t *c = &CONN[idx[j]];
                if (!c->used) continue;
                plat_lock();                                 /* une seule écriture à la fois par connexion */
                if (pump(c, host_frame) < 0 || c->seat < 0) {
                    if (c->seat < 0) c->seat = 0;            /* téléchargement fini / refus */
                    host_drop(c);
                }
                plat_unlock();
            }
        }
    }
}

/* ------------------------------------------------------------ client */
static void client_frame(conn_t *c, u8 type, const u8 *p, u32 n) {
    (void)c;
    if (type == F_WELCOME && n >= 4 + BB_MAXS + 2 + 8 + 64 - 2) {
        int k = 0; int seat = p[k++]; int ns = p[k++];
        plat_lock();
        CFG.nseats = ns; for (int s = 0; s < BB_MAXS; s++) CFG.seat_player[s] = p[k++];
        CFG.delay = p[k++]; CFG.mode = p[k++]; k += 4 + 4; bb_memcpy(CFG.mapname, p + k, 64); CFG.mapname[63] = 0; k += 64; CFG.disease = (u32)k < n && p[k] != 255 ? p[k] : -1; k++; CFG.fow = (u32)k < n ? p[k] : 1;
        k++; if ((u32)k + 9 <= n) { for (int i = 0; i < 4; i++) CFG.team[i] = p[k++]; for (int i = 0; i < 4; i++) CFG.occ[i] = p[k++]; CFG.ai_level = p[k++]; }
        int rejoin = 0; u32 cur = 0; if ((u32)k + 5 <= n) { rejoin = p[k]; cur = r32(p + k + 1); k += 5; }
        if ((u32)k + 5 <= n) { CFG.gold = (int)r32(p + k); CFG.tech = p[k + 4]; k += 5; }
        g_myseat = seat; g_welcomed = 1;
        if (rejoin) { g_lost_at = 0; char m2[96]; bb_fmt(m2, sizeof m2, TR("Reprise de la partie : rattrapage de %u tours", "Resuming the game: catching up %u turns"), cur > g_exec ? cur - g_exec : 0); notice(m2);
                      bb_logf(TR("client : retour accepte (siege %d), partie au tour %u, ce PC au tour %u", "client: return accepted (seat %d), game at turn %u, this PC at turn %u"), seat + 1, cur, g_exec); }
        /* commandes émises avant d'être accueilli : leur numéro d'envoi devient un tour avec le délai de l'hôte */
        for (int i = 0; i < g_npend; i++) {
            w32(PEND[i], r32(PEND[i]) + (u32)CFG.delay); send_frame(HOSTC.sock, F_CMD, PEND[i], PENDN[i]);
            sent_keep(r32(PEND[i]), r32(PEND[i] + 4), PEND[i] + 10, r16(PEND[i] + 8));
        }
        if (g_npend) bb_logf(TR("client : %d commande(s) en attente envoyee(s), delai %d", "client: %d waiting command(s) sent, delay %d"), g_npend, CFG.delay);
        g_npend = 0;
        plat_unlock();
        if (!rejoin) { char m[96]; bb_fmt(m, sizeof m, TR("Connecte a l'hote : siege %d sur %d", "Connected to the host: seat %d of %d"), seat + 1, ns); notice(m); }
    } else if (type == F_BUNDLE && n >= 5) {
        u32 t; int ns;
        if (!bundle_parse(p, n, &t, &ns, 0, 0, 0)) return;
        plat_lock(); log_put(t, p, n); if (g_have > g_nextb) g_nextb = g_have; plat_unlock();
    } else if (type == F_PING && n >= 4) {
        send_frame(HOSTC.sock, F_PONG, p, 4);    /* réponse immédiate : l'hôte mesure l'aller-retour */
    } else if (type == F_PINGS && n >= 1 + 2 * BB_MAXS) {
        for (int s = 0; s < BB_MAXS; s++) PING[s] = r16(p + 1 + 2 * s);
    } else if (type == F_CHAT && n >= 2) {
        char t[CHATMAX]; u32 k = n - 1 < CHATMAX - 1 ? n - 1 : CHATMAX - 1; bb_memcpy(t, p + 1, k); t[k] = 0;
        plat_lock(); chat_push(p[0], t); plat_unlock();
    } else if (type == F_NAMES && n >= BB_MAXS * 32) {
        plat_lock(); bb_memcpy(NAMES, p, BB_MAXS * 32); for (int s = 0; s < BB_MAXS; s++) NAMES[s][31] = 0; plat_unlock();
    } else if (type == F_WAIT && n >= 5) {
        plat_lock(); g_waitm = p[0]; g_waits = r16(p + 1); g_waitl = r16(p + 3); g_waitt = plat_ms(); plat_unlock();
    } else if (type == F_NOTICE) {
        char m[96]; u32 L = n < 95 ? n : 95; bb_memcpy(m, p, L); m[L] = 0; notice(m);
    } else if (type == F_DESYNC && n >= 4) {
        g_desync = 1; char m[96]; bb_fmt(m, sizeof m, TR("DESYNCHRONISATION au tour %u", "DESYNC at turn %u"), r32(p)); notice(m);
    } else if (type == F_REJECT) {
        char m[96]; u32 L = n < 80 ? n : 80; char r[81]; bb_memcpy(r, p, L); r[L] = 0;
        bb_fmt(m, sizeof m, g_started ? TR("Fin de partie : %s", "End of game: %s") : TR("Refuse par l'hote : %s", "Refused by the host: %s"), r); notice(m); bb_strcpy(g_why, m, sizeof g_why); g_stop = 1;
    }
}

/* l'hôte est parti : ce PC devient son propre hôte, les autres sièges sont partis au prochain tour
 * non reçu ; ses commandes déjà envoyées (et pas encore revenues dans un paquet) sont reprises. */
static void go_solo(const char *why) {                    /* sous verrou */
    g_solo = 1;
    { u32 t0 = g_exec; while (log_has(t0)) t0++; g_nextb = t0; }   /* premier tour non reçu */
    for (int s = 0; s < CFG.nseats; s++) { seat_state[s] = s == g_myseat ? 1 : 2; if (s != g_myseat) PING[s] = BB_NOPING; }
    bb_memset(COL, 0, sizeof COL);
    u32 last = g_sendk + (u32)CFG.delay, n = 0;
    for (u32 t = g_nextb; t < last; t++) {
        sent_t *e = &SENTH[t % SENTR];
        if (e->ok && e->turn == t) { host_ingest(g_myseat, t, e->hash, e->hash != 0, e->msg, e->len); n++; }
    }
    host_flush();
    g_waitm = 0;
    char m[96]; bb_fmt(m, sizeof m, TR("%s : vous continuez seul", "%s: you continue alone"), why); notice(m);
    bb_logf(TR("client : partie seule a partir du tour %u (%u commande(s) reprises, %u envoi(s))", "client: playing alone from turn %u (%u command(s) taken over, %u send(s))"), g_nextb, n, g_sendk);
}
/* une connexion à l'hôte : HELLO, puis réception ; renvoie la raison de la coupure */
static const char *client_session(int s) {
    bb_memset(&HOSTC, 0, sizeof HOSTC); HOSTC.sock = s; HOSTC.used = 1;
    u8 h[48]; bb_memset(h, 0, sizeof h);
    w32(h, BB_MAGIC); w16(h + 4, BB_VERSION); h[6] = 1; bb_strcpy((char *)h + 7, CFG.name, 32); w32(h + 39, CFG.mapcrc);
    plat_lock(); w32(h + 43, g_have); h[47] = (u8)(g_welcomed ? g_myseat + 1 : 0); plat_unlock();   /* retour : tours déjà reçus, ancien siège */
    send_frame(s, F_HELLO, h, sizeof h);
    bb_logf("client : connecte a %s:%u", CFG.addr, (u32)CFG.port);
    HOSTC.last_rx = plat_ms();
    const char *lost = TR("Connexion avec l'hote perdue", "Connection with the host lost");
    while (!g_stop) {
        int rd = 0;
        int r = plat_select(&s, 1, 200, &rd);
        if (r < 0) break;
        if (r > 0 && rd) { plat_lock(); int e = pump(&HOSTC, client_frame); plat_unlock(); if (e < 0) break; }
        if (g_welcomed && plat_ms() - HOSTC.last_rx > silence_ms()) { bb_logf(TR("client : aucune nouvelle de l'hote depuis %u s", "client: no news from the host for %u s"), (plat_ms() - HOSTC.last_rx) / 1000); lost = TR("L'hote ne repond plus", "The host no longer answers"); break; }
        if (g_dbg_drop) { g_dbg_drop = 0; lost = TR("coupure de test", "test disconnection"); break; }
    }
    plat_lock(); plat_close(s); HOSTC.used = 0; plat_unlock();
    return lost;
}
static void client_thread(void *arg) {
    (void)arg;
    plat_net_init();
    int warned = 0; const char *lost = TR("Connexion avec l'hote perdue", "Connection with the host lost");
    while (!g_stop) {
        int s = plat_connect(CFG.addr, CFG.port);
        if (s < 0) {
            if (g_lost_at) {                                  /* coupure en cours de partie : nouvel essai, puis seul */
                if (plat_ms() - g_lost_at > away_keep()) { plat_lock(); go_solo(lost); plat_unlock(); g_stop = 1; break; }
                plat_sleep(2000); continue;
            }
            if (!warned) { notice(TR("Connexion a l'hote...", "Connecting to the host...")); warned = 1; }
            plat_sleep(1000); continue;
        }
        const char *why = client_session(s);
        if (g_stop) break;                                    /* refusé par l'hôte (raison déjà notée) */
        if (g_welcomed && g_started) {
            lost = why;
            if (!g_lost_at) { g_lost_at = plat_ms(); if (!g_lost_at) g_lost_at = 1;
                char m[96]; bb_fmt(m, sizeof m, TR("%s : reconnexion en cours (%u s au plus)", "%s: reconnecting (%u s at most)"), why, away_keep() / 1000); notice(m); }
            if (plat_ms() - g_lost_at > away_keep()) { plat_lock(); go_solo(lost); plat_unlock(); g_stop = 1; break; }
            plat_sleep(1000); continue;
        }
        plat_lock(); notice(why); bb_strcpy(g_why, why, sizeof g_why); plat_unlock();
        g_stop = 1;
    }
}

/* ------------------------------------------------------------ API jeu */
void core_start(bb_cfg *cfg) {
    bb_memcpy(&CFG, cfg, sizeof CFG);
    if (CFG.nseats < 1) CFG.nseats = 1;
    if (CFG.nseats > BB_MAXS) CFG.nseats = BB_MAXS;
    if (CFG.delay < 1) CFG.delay = 4;
    if (CFG.delay > 32) CFG.delay = 32;
    if (CFG.is_host) { g_myseat = 0; g_welcomed = 1; seat_state[0] = 1; plat_thread(host_thread, 0); }
    else plat_thread(client_thread, 0);
}

void core_game_start(void) {
    plat_lock(); g_sendk = 0; g_exec = 0; g_started = 1; g_nbt = plat_ms(); plat_unlock();
    bb_logf(TR("debut de partie (siege %d)", "start of game (seat %d)"), g_myseat);
}

void core_send(const u8 *msg, int len, u32 hash) {
    if (len < 0) len = 0;
    if (len > BB_MSGMAX) len = BB_MSGMAX;
    plat_lock();
    u32 k = g_sendk++;
    if (CFG.is_host || g_solo) host_ingest(g_myseat, k + (u32)CFG.delay, hash, hash != 0, msg, (u16)len);
    else {
        u8 f[10 + BB_MSGMAX]; w32(f + 4, hash); w16(f + 8, (u16)len); bb_memcpy(f + 10, msg, (u32)len);
        if (g_welcomed && HOSTC.used) { w32(f, k + (u32)CFG.delay); send_frame(HOSTC.sock, F_CMD, f, 10 + (u32)len); sent_keep(k + (u32)CFG.delay, hash, msg, (u16)len); }
        else if (g_welcomed) sent_keep(k + (u32)CFG.delay, hash, msg, (u16)len);   /* hôte perdu, bascule en cours */
        else if (g_npend < 64) { w32(f, k); bb_memcpy(PEND[g_npend], f, 10 + (u32)len); PENDN[g_npend] = (u16)(10 + len); g_npend++; }
        else bb_logf(TR("client : file d'attente pleine avant connexion", "client: queue full before connecting"));
    }
    plat_unlock();
}

int core_ready(u8 msgs[BB_MAXS][BB_MSGMAX], u16 lens[BB_MAXS], int *n, u8 *gone) {
    int ok = 0;
    plat_lock();
    u32 L; const u8 *b = log_get(g_exec, &L); u32 t;
    if (b && bundle_parse(b, L, &t, n, lens, msgs, gone)) ok = 1;   /* pas consommé : le jeu peut redemander avant d'exécuter */
    plat_unlock();
    return ok;
}

void core_done(void) {
    plat_lock();
    if (log_has(g_exec)) g_exec++;
    plat_unlock();
}

int core_failed(char *out, int max) {
    plat_lock(); int f = g_stop && !CFG.is_host && !g_solo; if (f && out) bb_strcpy(out, g_why[0] ? g_why : TR("Connexion avec l'hote perdue", "Connection with the host lost"), max); plat_unlock();
    return f;
}

int core_solo(void) { return g_solo; }
int core_wait_info(u8 *mask, u32 *waited_s, u32 *left_s) {
    plat_lock(); int ok = g_waitm && plat_ms() - g_waitt < 3000 && !g_solo;
    if (mask) *mask = g_waitm;
    if (waited_s) *waited_s = g_waits;
    if (left_s) *left_s = g_waitl;
    plat_unlock(); return ok;
}
/* état lisible pour le journal (attente) */
void core_status(char *out, int max) {
    plat_lock();
    if (CFG.is_host || g_solo) {
        col_t *c = &COL[g_nextb % BB_RING];
        char seats[64]; int k = 0;
        for (int s = 0; s < CFG.nseats && k < 56; s++) {
            int have = c->used && c->turn == g_nextb && (c->have & (1 << s));
            const char *st = seat_state[s] == SEAT_GONE ? TR("parti", "left") : seat_state[s] == SEAT_FREE ? TR("absent", "absent") : seat_state[s] == SEAT_AWAY ? TR("deconnecte", "disconnected") : seat_state[s] == SEAT_BACK ? TR("rattrape", "catching up") : have ? "ok" : TR("attendu", "awaited");
            k += bb_fmt(seats + k, 64 - k, " %d:%s", s + 1, st);
        }
        bb_fmt(out, max, TR("%s : tour a diffuser", "%s: turn to broadcast"), g_solo ? TR("seul", "alone") : TR("hote", "host"));
        int q = bb_strlen(out); bb_fmt(out + q, max - q, TR(" %u, tour a executer %u, envois %u, sieges%s", " %u, turn to execute %u, sends %u, seats%s"), g_nextb, g_exec, g_sendk, seats);
    } else
        bb_fmt(out, max, TR("client : connecte %d, accueilli %d, siege %d, tour a executer %u, recus %u, envois %u, en file %d", "client: connected %d, welcomed %d, seat %d, turn to execute %u, received %u, sends %u, queued %d"),
               HOSTC.used, g_welcomed, g_myseat + 1, g_exec, g_have, g_sendk, g_npend);
    plat_unlock();
}

int core_backlog(u32 *exec, u32 *have) {
    plat_lock(); u32 e = g_exec, h = g_have; plat_unlock();
    if (exec) *exec = e;
    if (have) *have = h;
    return h > e ? (int)(h - e) : 0;
}
int core_reconnecting(u32 *secs) {
    plat_lock(); u32 t = g_lost_at; int ok = t && !g_stop && !g_solo; plat_unlock();
    if (secs) *secs = ok ? (plat_ms() - t) / 1000 : 0;
    return ok;
}
void core_debug_drop(void) { g_dbg_drop = 1; }
int core_pings(u16 ms[BB_MAXS]) {
    plat_lock(); for (int s = 0; s < BB_MAXS; s++) ms[s] = PING[s]; int n = CFG.nseats; plat_unlock();
    return n;
}
