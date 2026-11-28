/* bbnet - couche jeu : accroches dans BEASTS.EXE (en mémoire uniquement, aucun fichier modifié).
 *
 * La DLL s'appelle dsound.dll et se place dans le dossier du jeu : le jeu la charge à la place
 * de la DLL système, elle transmet DirectSoundCreate à la vraie DLL.  Sans fichier
 * mp_session.ini, elle ne fait rien d'autre (le solo est inchangé).
 *
 * Adresses : voir RESEAU.md (analyse de BEASTS.EXE 1997, identiques dans l'exe patché). */
#include "core.h"
#include "win32.h"

void plat_init_win(const char *logpath);
int  plat_read_file(const char *path, u8 **buf, u32 *len);

#define THISCALL __attribute__((thiscall))
#define B(a)  (*(volatile u8  *)(a))
#define D(a)  (*(volatile u32 *)(a))

/* --- adresses du jeu --- */
#define A_SEND    0x4012b0u   /* net.send()  : thiscall */
#define A_READY   0x4012e0u   /* net.ready() : thiscall, renvoie 1 */
#define A_EXEC    0x4012f0u   /* net.execute() */
#define A_DEQ     0x401240u   /* retire une commande de la boîte d'envoi (thiscall, dst) */
#define A_DISP    0x4013d0u   /* répartiteur de commandes (thiscall, msg) */
#define A_TICK    0x40cd60u   /* pas de simulation */
#define A_OBJUPD  0x449c50u   /* mise à jour d'un objet (thiscall) */
#define A_INIT    0x414b70u   /* initialisation au lancement de la partie */
#define A_RAND    0x46be20u
#define A_SRAND   0x46be00u
#define A_SHOWMSG 0x41de40u   /* affiche un message à l'écran (thiscall ecx=0x662c98) */
#define S_TICK    0x40b53fu   /* call 0x40cd60 */
#define S_EXEC    0x40b5b7u   /* call 0x4012f0 */
#define S_OBJ     0x4347bfu   /* call 0x449c50 */
#define S_DISP    0x4013afu   /* call 0x4013d0 */
#define S_INIT    0x40b3edu   /* call 0x414b70 */
#define S_DEL     0x40b55bu   /* call 0x4347e0 : objets en attente (boucle de simulation, hors pas) */
#define A_DEL     0x4347e0u
#define S_BUILD   0x405c02u   /* interface : pose d'un bâtiment, appel direct de 0x42e4e0 (sans commande) */
#define A_BUILD   0x42e4e0u   /* construire (cdecl : joueur, type, x, y, z) */
#define A_CMDBUILD 0x42da90u  /* poste la commande 4 « construire » (stdcall, mêmes arguments) */
#define S_FPSLINE 0x40b794u   /* call sprintf(0x6ad200, "") : ligne de texte en haut de l'ecran, mise a jour chaque seconde */
#define A_SPRINTF 0x46bae0u
#define RET_START       0x40b3edu /* retour de l'envoi initial (0x40b3e8) */
#define RET_SRAND_LOAD  0x41693bu
#define RET_SRAND_START 0x414b80u
#define NETOBJ    0x513458u
#define NPLAYERS  0x20028u
#define INBOX     0x48e758u
#define INCOUNT   0x48e740u
#define LOCALP    0x4843f0u
#define HOMEP     0x4844a4u   /* joueur « propre » du PC : l'affichage y remet 0x4843f0 (0x40c3b0) */
#define SEED      0x48cba4u
#define OBJARR    0x553f90u
#define PLAYERS   0x554fbcu
#define PSTRIDE   0xd00u
#define SELOFF    0x451u      /* sélection : u8 nombre + 32 x u32 */
#define SELLEN    129u
#define LASTFILE  0x5116d0u
#define MSGOBJ    0x662c98u

static bb_cfg CFG;
static char   GAMEDIR[300], SLOT[64];
static int    g_enabled;     /* session trouvée et accroches posées */
static int    g_active;      /* partie multijoueur en cours */
static u8     TEAM[256];     /* équipe de chaque propriétaire (coop) */
static void   team_reset(void) { for (int i = 0; i < 256; i++) TEAM[i] = (u8)i; }
static int    g_cfgready;    /* réglages de l'hôte appliqués (siège, joueurs, mode) */
static int    g_shared;      /* plusieurs sièges dirigent le même village (sélection propre à chaque siège) */
static int    g_ctx;         /* 1 = simulation (hasard partagé), 0 = interface */
static u8     g_my, g_canon;
static u8     g_human[5];
static u8     g_leftp, g_turn_gone, g_gone_seen;  /* villages abandonnés (joueur parti), sièges partis du tour présenté / déjà traités */
static i32    g_leftat[4];
static u8     g_myp;             /* joueur de ce PC, pour l'affichage calculé pendant la simulation */
static u32    g_myblk = PLAYERS; /* son bloc joueur */
static void   fog_mode(void);
static int    g_vis_ok;          /* brouillard : vue actuelle calculée */
static int    g_evinit;          /* catastrophes : sac de joueurs initialisé */
static u32    g_alt = 12345;
static u32    g_waitsince, g_lastwait;
static u8     SEL[BB_MAXS][SELLEN];
static int    g_failed_reason;

/* ------------------------------------------------------------ outils */
static void game_msg(const char *t) {
    typedef void (THISCALL *f_t)(void *, const char *);
    ((f_t)A_SHOWMSG)((void *)MSGOBJ, t);
}
#define UIBLK     0x4844a8u   /* pointeur vers le bloc du joueur de l'interface (sélection…), fixé à joueur 0 */
static void set_local(u8 p) { B(LOCALP) = p; D(UIBLK) = PLAYERS + (u32)p * PSTRIDE; }
static int  lower(int c) { return (c >= 'A' && c <= 'Z') ? c + 32 : c; }
static int  ends_with_ci(const char *s, const char *suf) {
    int a = bb_strlen(s), b = bb_strlen(suf); if (b > a) return 0;
    for (int i = 0; i < b; i++) if (lower(s[a - b + i]) != lower(suf[i])) return 0;
    return 1;
}
static u32 state_hash(void) {
    u32 h = 2166136261u; u32 seed = D(SEED); h = bb_fnv(h, &seed, 4);
    u8 *base = (u8 *)D(OBJARR);
    if (base) for (u32 i = 0; i < 5000; i++) {
        u8 *o = base + i * 0x13a;
        if (!*(u32 *)o) continue;
        u8 k[4] = { o[0xd4], o[0xd8], o[0xd9], o[0xf7] };
        h = bb_fnv(h, &i, 4); h = bb_fnv(h, k, 4); h = bb_fnv(h, o + 0x62, 4); h = bb_fnv(h, o + 0x66, 4);
    }
    for (u32 p = 0; p < 5; p++) h = bb_fnv(h, (u8 *)(PLAYERS + p * PSTRIDE + 0x4a), 4);
    return h;
}

/* ------------------------------------------------------------ hasard */
/* même générateur que le jeu (Microsoft C) ; la simulation garde le sien, le reste en a un autre */
/* diagnostic : appelants du hasard de la simulation, comptés entre deux envois */
static u32 RADDR[96], RCNT[96]; static int g_nr;
static int g_diag;           /* diag=1 dans mp_session.ini : journal détaillé + mp_etat.bin */
static void rand_note(u32 a) {
    for (int i = 0; i < g_nr; i++) if (RADDR[i] == a) { RCNT[i]++; return; }
    if (g_nr < 96) { RADDR[g_nr] = a; RCNT[g_nr] = 1; g_nr++; }
}
#define RET_SNDRAND 0x464d5fu  /* tirage d'un intervalle (0x464d3d), utilisé seulement par le moteur sonore 0x456000-0x45a000 */
static int hk_rand(void) {
    u32 ra = (u32)__builtin_return_address(0);
    /* Les sons (hauteur, volume…) tirent au hasard ; ils ne se jouent que près de la caméra, donc pas
     * sur tous les PC : ils prennent le hasard de l'interface, jamais celui de la simulation. */
    int snd = ra == RET_SNDRAND;
    if (g_active && g_ctx && !snd) rand_note(ra);
    if (!g_active || (g_ctx && !snd)) { u32 s = D(SEED) * 214013u + 2531011u; D(SEED) = s; return (int)((s >> 16) & 0x7fff); }
    g_alt = g_alt * 214013u + 2531011u; return (int)((g_alt >> 16) & 0x7fff);
}
static void hk_srand(u32 v) {
    u32 ret = (u32)__builtin_return_address(0);
    if (!g_active || ret == RET_SRAND_LOAD || ret == RET_SRAND_START) D(SEED) = v; else g_alt = v;
}

/* ------------------------------------------------------------ contextes (enveloppes asm) */
void *p_orig_exec = (void *)A_EXEC, *p_orig_tick = (void *)A_TICK, *p_orig_obj = (void *)A_OBJUPD,
     *p_orig_disp = (void *)A_DISP, *p_orig_init = (void *)A_INIT, *p_orig_del = (void *)A_DEL;
/* ---- sélection : une version « simulation » identique sur tous les PC ----
 * L'interface modifie directement la sélection du bloc joueur (+0x451) et le bit « sélectionné par le
 * joueur p » des objets (+0x12d), que la simulation lit aussi. Pendant la simulation, chaque joueur
 * humain a donc sa sélection SIMSEL (celle transmise avec ses envois, appliquée au même tour partout) ;
 * hors simulation, ce PC retrouve la sélection de son interface (PEND tant qu'elle n'est pas appliquée). */
static int bb_memcmp(const void *a, const void *b, u32 n) { const u8 *x = a, *y = b; for (u32 i = 0; i < n; i++) if (x[i] != y[i]) return 1; return 0; }
static u8 SIMSEL[5][SELLEN], PENDSEL[SELLEN];
static int g_pending;
static u8 *selp(u8 p) { return (u8 *)(PLAYERS + p * PSTRIDE + SELOFF); }
static int sel_alive(u32 id) { u8 *b = (u8 *)D(OBJARR); return b && id < 5000 && *(u32 *)(b + id * 0x13a); }
static void sel_bits(u8 p, const u8 *from, const u8 *to) {      /* bit p : retiré des objets de from, posé sur ceux de to */
    u8 *b = (u8 *)D(OBJARR); if (!b || p >= 8) return;
    for (int i = 0; i < from[0] && i < 32; i++) { u32 id = *(const u32 *)(from + 1 + 4 * i); if (sel_alive(id)) b[id * 0x13a + 0x12d] &= (u8)~(1u << p); }
    for (int i = 0; i < to[0] && i < 32; i++)   { u32 id = *(const u32 *)(to + 1 + 4 * i);   if (sel_alive(id)) b[id * 0x13a + 0x12d] |= (u8)(1u << p); }
}
static void sel_clean(u8 *s) {                                     /* retire les objets disparus */
    int n = 0; for (int i = 0; i < s[0] && i < 32; i++) { u32 id = *(u32 *)(s + 1 + 4 * i); if (sel_alive(id)) *(u32 *)(s + 1 + 4 * n++) = id; }
    s[0] = (u8)n; bb_memset(s + 1 + 4 * n, 0, 4u * (32 - n));
}
/* Départ : personne n'a rien de sélectionné. Une carte enregistrée garde la sélection du joueur 1
 * (souvent ses 6 villageois) ; or un villageois sélectionné attend les ordres et ne suit plus sa
 * routine (0x444431, 0x4442b8). Identique sur tous les PC. */
static void sel_init(void) {
    u8 *b = (u8 *)D(OBJARR);
    if (b) for (u32 i = 0; i < 5000; i++) if (*(u32 *)(b + i * 0x13a)) b[i * 0x13a + 0x12d] = 0;
    for (int p = 0; p < 5; p++) { bb_memset(selp((u8)p), 0, SELLEN); bb_memset(SIMSEL[p], 0, SELLEN); }
    g_pending = 0;
}
static void enter_sim(void) {
    if (!g_active) return;
    g_ctx = 1; set_local(g_canon);
    if (g_cfgready && g_my < 5) {
        u8 *cur = selp(g_my);
        if (bb_memcmp(cur, SIMSEL[g_my], SELLEN)) {               /* l'interface a changé la sélection */
            bb_memcpy(PENDSEL, cur, SELLEN); g_pending = 1;
            sel_bits(g_my, cur, SIMSEL[g_my]); bb_memcpy(cur, SIMSEL[g_my], SELLEN);
        }
    }
}
static void leave_sim(void) {
    if (!g_active) return;
    if (g_cfgready) {
        for (int s = 0; s < CFG.nseats; s++) { u8 p = CFG.seat_player[s]; if (p < 5) bb_memcpy(SIMSEL[p], selp(p), SELLEN); }
        if (g_pending && g_my < 5) {
            sel_clean(PENDSEL);
            if (!bb_memcmp(PENDSEL, SIMSEL[g_my], SELLEN)) g_pending = 0;
            else { sel_bits(g_my, SIMSEL[g_my], PENDSEL); bb_memcpy(selp(g_my), PENDSEL, SELLEN); }
        }
    }
    g_ctx = 0; set_local(g_my);
}
static int g_gold_set;
static void enter_exec(void) {
    if (!g_active) return;
    /* Les villages humains ne doivent pas être dirigés par l'ordinateur : le jeu fait jouer l'IA
     * (0x41B096 -> 0x427BF0) pour tout joueur dont le bloc a +0x44 = 0, ce qui est le cas des
     * joueurs 2 à 4 d'une carte. Identique sur tous les PC (même liste de sièges). */
    for (int s = 0; s < CFG.nseats; s++) { u8 p = CFG.seat_player[s]; if (p < 4) D(PLAYERS + p * PSTRIDE + 0x44) = 1; }
    /* maladies : taux (%) de la carte (réglages, octet 1 ; 0x5E5CC1), remplacé si l'hôte l'a choisi.
     * Appliqué avant chaque tour : la valeur est la même sur tous les PC (reçue de l'hôte). */
    if (g_cfgready && CFG.disease >= 0) B(0x5e5cc1u) = (u8)CFG.disease;
    /* technologie : niveau de la carte (réglages, octet 0 ; 0x5E5CC0), comparé par le menu de construction
     * au niveau requis de chaque bâtiment (table des types, +0x38D). Même valeur partout, à chaque tour. */
    if (g_cfgready && CFG.tech >= 1 && CFG.tech <= 5) B(0x5e5cc0u) = (u8)CFG.tech;
    /* or de départ : posé une seule fois, au premier tour exécuté (le même sur tous les PC) */
    if (g_cfgready && !g_gold_set) { g_gold_set = 1;
        if (CFG.gold > 0) { for (u32 p = 0; p < 4; p++) D(PLAYERS + p * PSTRIDE + 0x4a) = (u32)CFG.gold; bb_logf(TR("or de depart : %d pour chaque village", "starting gold: %d for each village"), CFG.gold); } }
    enter_sim();
}
/* ------------------------------------------------------------ victoire d'équipe (coop) */
/* Victoire commune quand plus aucun village adverse (joueurs 0 à 3 sans siège, présents au début)
 * n'a de villageois ; s'il n'y en avait aucun, quand les créatures (joueur 4) ont toutes disparu.
 * Défaite commune quand aucun joueur humain n'a plus de villageois.
 * Les comptes par type du bloc joueur (+0x7E) sont tenus par la simulation : même décision sur tous
 * les PC, au même tour. La fin passe par 0x428CE0 (celle de l'action de script « fin de mission »),
 * sur le bloc du joueur canonique : pendant la simulation il est le joueur local de chaque PC, et
 * tous affichent le même résultat. Les « fin de mission » des scripts de la carte sont ignorées en coop. */
#define A_ENDMIS  0x428ce0u   /* thiscall(bloc joueur, 1 = victoire, 2 = défaite) */
#define S_SACT    0x422679u   /* exécution d'une action de script : call 0x4013d0 */
static int g_enemy_mask, g_enemy_init, g_ended, g_ended_res;
static u32 pcount(u8 p, u8 t) { return *(volatile u16 *)(PLAYERS + p * PSTRIDE + 0x7e + t * 2); }
static void end_mission(int res) {
    typedef void (THISCALL *end_t)(void *, u32);
    g_ended = 1; g_ended_res = res;
    bb_logf("coop : %s commune", res == 1 ? TR("victoire", "victory") : TR("defaite", "defeat"));
    /* le résultat est noté dans le bloc de chaque joueur humain (+0x450, lu par l'affichage de fin de
       chaque PC) ; seul l'appel du joueur canonique lance la fin de partie (même chose sur tous les PC) */
    ((end_t)A_ENDMIS)((void *)(PLAYERS + g_canon * PSTRIDE), (u32)res);
    for (u8 p = 0; p < 5; p++) if (g_human[p] && p != g_canon) B(PLAYERS + p * PSTRIDE + 0x450) = (u8)res;
}
static void team_check(void) {
    if (!g_cfgready || CFG.mode != MODE_COOP || g_ended) return;
    if (!g_enemy_init) {
        g_enemy_init = 1; g_enemy_mask = 0;
        for (u8 p = 0; p < 4; p++) if (!g_human[p] && pcount(p, 103)) g_enemy_mask |= 1 << p;
        if (!g_enemy_mask && pcount(4, 104)) g_enemy_mask = 0x10;
        bb_logf(TR("coop : adversaires %x (bits : joueurs 1 a 4, 0x10 = creatures)", "coop: opponents %x (bits: players 1 to 4, 0x10 = creatures)"), g_enemy_mask);
    }
    u32 hum = 0; for (u8 p = 0; p < 5; p++) if (g_human[p] && !(g_leftp & (1 << p))) hum += pcount(p, 103);
    if (!hum) { end_mission(2); return; }
    if (!g_enemy_mask) return;                       /* rien à vaincre : partie libre */
    u32 en = 0;
    for (u8 p = 0; p < 4; p++) if (g_enemy_mask & 1 << p) en += pcount(p, 103);
    if (g_enemy_mask & 0x10) en += pcount(4, 104);
    if (!en) end_mission(1);
}
/* ------------------------------------------------------------ victoire et défaite (versus) */
/* Dernier village debout. Participants : les villages humains et les villages de l'ordinateur présents
 * au début (joueurs 1 à 4 ; les créatures du joueur 5 ne comptent pas). Un village sans villageois est
 * éliminé ; quand il ne reste qu'un participant, il gagne. Décidé pendant la simulation, à partir des
 * comptes du bloc joueur : même résultat, au même tour, sur tous les PC (g_res).
 * Chaque PC n'affiche que le sien : 0x428CE0 sur son propre bloc, appelé hors simulation (hk_ready),
 * donc avec le hasard de l'interface. Le résultat (bloc +0x450) n'est lu que par l'affichage de fin. */
static u8 g_res[5], g_res_shown, g_part_init, g_part_mask, g_alive_mask;
static char g_vs_note[96]; static int g_vs_note_n;
static void vs_check(void) {
    if (!g_cfgready || (CFG.mode != MODE_VERSUS && CFG.mode != MODE_TEAMS) || g_ended) return;
    if (!g_part_init) {
        g_part_init = 1; g_part_mask = 0;
        for (u8 p = 0; p < 4; p++) if (g_human[p] || pcount(p, 103)) g_part_mask |= 1 << p;
        g_alive_mask = g_part_mask;
        bb_logf(TR("%s : participants %x (bits : joueurs 1 a 4)", "%s: participants %x (bits: players 1 to 4)"), CFG.mode == MODE_TEAMS ? TR("equipes", "teams") : "versus", g_part_mask);
    }
    u8 alive = 0;
    for (u8 p = 0; p < 4; p++) if ((g_alive_mask & 1 << p) && pcount(p, 103) && !(g_leftp & 1 << p)) alive |= 1 << p;
    for (u8 p = 0; p < 4; p++) if ((g_alive_mask & 1 << p) && !(alive & 1 << p)) {
        int left = (g_leftp & 1 << p) != 0;
        bb_logf(TR("versus : joueur %d %s", "versus: player %d %s"), p + 1, left ? TR("elimine (abandon)", "eliminated (left)") : TR("elimine", "eliminated"));
        if (!left) g_vs_note_n = bb_fmt(g_vs_note, sizeof g_vs_note, TR("Le joueur %d est elimine", "Player %d is eliminated"), p + 1);
    }
    g_alive_mask = alive;
    /* une équipe sans village debout a perdu : tous ses humains (en versus, une équipe = un village) */
    u8 teams_alive[256 / 8]; bb_memset(teams_alive, 0, sizeof teams_alive);
    int nt = 0; u8 lastt = 0;
    for (u8 p = 0; p < 4; p++) if (alive & 1 << p) { u8 t = TEAM[p]; if (!(teams_alive[t >> 3] & 1 << (t & 7))) { teams_alive[t >> 3] |= (u8)(1 << (t & 7)); nt++; lastt = t; } }
    for (u8 p = 0; p < 4; p++) if (g_human[p] && !g_res[p] && !(teams_alive[TEAM[p] >> 3] & 1 << (TEAM[p] & 7)))
        g_res[p] = (g_leftp & 1 << p) ? 3 : 2;
    int nteams0 = 0; u8 seen[256 / 8]; bb_memset(seen, 0, sizeof seen);
    for (u8 p = 0; p < 4; p++) if (g_part_mask & 1 << p) { u8 t = TEAM[p]; if (!(seen[t >> 3] & 1 << (t & 7))) { seen[t >> 3] |= (u8)(1 << (t & 7)); nteams0++; } }
    if (nt == 1 && nteams0 > 1) {
        int any = 0;
        for (u8 p = 0; p < 4; p++) if (g_human[p] && TEAM[p] == lastt && !g_res[p]) { g_res[p] = (g_leftp & 1 << p) ? 3 : 1; any = 1; }
        if (any) bb_logf(TR("%s : victoire de l'equipe des joueurs %s%s%s%s", "%s: victory of the team of players %s%s%s%s"), CFG.mode == MODE_TEAMS ? TR("equipes", "teams") : "versus",
                         TEAM[0] == lastt ? "1 " : "", TEAM[1] == lastt ? "2 " : "", TEAM[2] == lastt ? "3 " : "", TEAM[3] == lastt ? "4" : "");
    }
}
static void vs_show(void) {                     /* hors simulation */
    if (g_vs_note_n) { game_msg(g_vs_note); g_vs_note_n = 0; }
    if (g_res_shown || g_my >= 5 || !g_res[g_my]) return;
    typedef void (THISCALL *end_t)(void *, u32);
    g_res_shown = 1;
    bb_logf(TR("versus : %s affichee pour ce PC (joueur %d)", "versus: %s shown on this PC (player %d)"), g_res[g_my] == 1 ? TR("victoire", "victory") : TR("defaite", "defeat"), g_my + 1);
    ((end_t)A_ENDMIS)((void *)(PLAYERS + (u32)g_my * PSTRIDE), g_res[g_my]);
}
typedef int (THISCALL *disp_t)(void *, u8 *);
static int g_editor_on;
static void game_msg(const char *t);
static int THISCALL hk_sact(void *self, u8 *msg) {
    if (g_editor_on && msg && (msg[0] | msg[1] << 8) == 20) {     /* éditeur : on n'arrête pas la carte en cours d'édition */
        static u32 last; u32 now = plat_ms();
        if (now - last > 10000) { last = now; game_msg(msg[5] == 1 ? TR("Editeur : victoire du script ignoree", "Editor: script victory ignored") : TR("Editeur : fin de mission du script ignoree", "Editor: script end of mission ignored")); }
        bb_logf(TR("editeur : fin de mission du script ignoree (resultat %d, joueur %d)", "editor: script end of mission ignored (result %d, player %d)"), msg[5], msg[4]);
        return 0;
    }
    if (g_active && msg && (msg[0] | msg[1] << 8) == 20) {
        bb_logf(TR("reseau : fin de mission du script ignoree (resultat %d, joueur %d)", "network: script end of mission ignored (result %d, player %d)"), msg[5], msg[4]);
        return 0;
    }
    return ((disp_t)A_DISP)(self, msg);
}
/* ------------------------------------------------------------ statistiques de fin de partie */
/* Relevé toutes les 2048 étapes (≈ 1 min, comme les catastrophes) à partir des comptes que la simulation
 * tient dans chaque bloc joueur : même relevé sur tous les PC. Le fichier mp_stats.txt est réécrit à
 * chaque relevé et à chaque résultat ; le lanceur en fait un rapport HTML quand le jeu se ferme. */
static int code_is(u32 a, const u8 *b, int n);
int plat_append_file(const char *path, const void *p, u32 n, int create);
static void put_jmp(u32 at, void *to);
#define STEPS     0x4842c4u   /* compteur d'étapes de simulation (28 ms) */
#define MAXSMP    480
#include "stats_html.h"
static smp_t SMP[MAXSMP]; static int g_nsmp;
static int g_st_init; static u8 g_st_part, g_st_alive; static u32 g_st_lastk;
static u32 g_gain[4], g_lost[4], g_built[4], g_blost[4], g_cata[4]; static i32 g_elim[4];
static const u8 BLD_T[] = { 1, 2, 47, 51, 53, 54, 66, 69, 73, 75, 76, 81, 86, 135, 136, 145, 150, 152, 154, 157, 207, 221 };
static const u8 SOL_C[] = { 6, 7, 8, 9, 16, 17, 19 };   /* garde, fantassin, chevalier, sorcier, cavalier, artificier, archer */
static int is_bld(u8 t) { for (u32 i = 0; i < sizeof BLD_T; i++) if (BLD_T[i] == t) return 1; return 0; }
static u32 st_minutes10(void) { return D(STEPS) * 28u / 6000u; }   /* dixièmes de minute */
static void st_sample(void) {
    if (g_nsmp >= MAXSMP) return;
    smp_t *m = &SMP[g_nsmp++]; m->dmin = (u16)st_minutes10();
    for (u8 p = 0; p < 4; p++) {
        u32 b = PLAYERS + p * PSTRIDE;
        m->gold[p] = (i32)D(b + 0x4a); m->vil[p] = (u16)pcount(p, 103);
        u32 so = 0; for (u32 i = 0; i < sizeof SOL_C; i++) so += *(volatile u16 *)(b + 0xa00 + SOL_C[i] * 2);
        u32 bl = 0; for (u32 i = 0; i < sizeof BLD_T; i++) bl += pcount(p, BLD_T[i]);
        m->sol[p] = (u16)so; m->bld[p] = (u16)bl; m->cat[p] = (u16)(pcount(p, 110) + pcount(p, 96) + pcount(p, 111));
    }
}
static char g_stbuf[163840];
static void st_write(void) {
    char *o = g_stbuf; int k = 0, max = sizeof g_stbuf;
    u32 dm = st_minutes10();
    k += bb_fmt(o + k, max - k, "BBSTATS 1\r\ncarte;%s\r\nmode;%s\r\n", CFG.mapname[0] ? CFG.mapname : "?", CFG.mode == MODE_COOP ? "coop" : CFG.mode == MODE_TEAMS ? "equipes" : "versus");
    k += bb_fmt(o + k, max - k, "maladies;%d;%d\r\nduree;%u.%u\r\nmoi;%d\r\n", CFG.disease, B(0x5e5cc1u), dm / 10, dm % 10, g_my + 1);
    for (u8 p = 0; p < 4; p++) {
        if (!(g_st_part & 1 << p)) continue;
        char nm[40]; bb_strcpy(nm, TR("Ordinateur", "Computer"), 40);
        if (g_human[p]) for (int s = 0; s < CFG.nseats; s++) if (CFG.seat_player[s] == p) { core_seat_name(s, nm, 32); break; }
        for (char *q = nm; *q; q++) if (*q == ';' || *q < 32) *q = ' ';
        int res = CFG.mode == MODE_COOP ? (g_human[p] ? (g_ended ? (g_ended_res) : 0) : 0) : g_res[p];
        if (g_leftp & 1 << p) res = 3;
        k += bb_fmt(o + k, max - k, "joueur;%d;%d;%s;%d;%d;%u;%u;%u;%u;%u\r\n", p + 1, g_human[p], nm, res,
                    (g_leftp & 1 << p) ? g_leftat[p] : g_elim[p], g_gain[p], g_lost[p], g_built[p], g_blost[p], g_cata[p]);
    }
    for (int i = 0; i < g_nsmp && k < max - 200; i++) for (u8 p = 0; p < 4; p++) if (g_st_part & 1 << p)
        k += bb_fmt(o + k, max - k, "releve;%u.%u;%d;%d;%u;%u;%u;%u\r\n", SMP[i].dmin / 10, SMP[i].dmin % 10, p + 1,
                    SMP[i].gold[p], SMP[i].vil[p], SMP[i].sol[p], SMP[i].bld[p], SMP[i].cat[p]);
    char path[320]; bb_fmt(path, sizeof path, "%smp_stats.txt", GAMEDIR);
    plat_append_file(path, o, (u32)k, 1);
    /* rapport HTML, ouvert par le lanceur à la fermeture du jeu */
    static st_report R; bb_memset(&R, 0, sizeof R);
    bb_strcpy(R.map, CFG.mapname[0] ? CFG.mapname : "?", 64); R.coop = CFG.mode == MODE_COOP ? 1 : CFG.mode == MODE_TEAMS ? 2 : 0; R.disease_set = CFG.disease;
    R.disease_val = B(0x5e5cc1u); R.me = g_my + 1; R.dur10 = dm; R.nsmp = g_nsmp; R.smp = SMP;
    for (u8 p = 0; p < 4; p++) {
        if (!(g_st_part & 1 << p)) continue;
        st_player *q = &R.pl[R.np++]; q->num = p + 1; q->human = g_human[p];
        bb_strcpy(q->name, TR("Ordinateur", "Computer"), 40);
        if (g_human[p]) for (int s = 0; s < CFG.nseats; s++) if (CFG.seat_player[s] == p) { core_seat_name(s, q->name, 32); break; }
        q->res = CFG.mode == MODE_COOP ? (g_human[p] && g_ended ? g_ended_res : 0) : g_res[p];
        q->elim10 = g_elim[p];
        if (g_leftp & 1 << p) { q->res = 3; q->elim10 = g_leftat[p]; } q->gain = g_gain[p]; q->lost = g_lost[p]; q->built = g_built[p]; q->blost = g_blost[p]; q->cata = g_cata[p];
    }
    int n = st_html(g_stbuf, sizeof g_stbuf, &R);
    bb_fmt(path, sizeof path, "%smp_resultats.html", GAMEDIR);
    plat_append_file(path, g_stbuf, (u32)n, 1);
}
static void st_tick(void) {
    if (!g_cfgready) return;
    if (!g_st_init) {
        g_st_init = 1; g_nsmp = 0; g_st_lastk = D(STEPS) / 2048u;
        bb_memset(g_gain, 0, sizeof g_gain); bb_memset(g_lost, 0, sizeof g_lost); bb_memset(g_built, 0, sizeof g_built);
        bb_memset(g_blost, 0, sizeof g_blost); bb_memset(g_cata, 0, sizeof g_cata);
        g_st_part = 0; for (u8 p = 0; p < 4; p++) { g_elim[p] = -1; if (g_human[p] || pcount(p, 103)) g_st_part |= 1 << p; }
        g_st_alive = g_st_part; st_sample(); st_write(); return;
    }
    int changed = 0;
    for (u8 p = 0; p < 4; p++) if ((g_st_alive & 1 << p) && !pcount(p, 103)) { g_st_alive &= ~(1 << p); g_elim[p] = (i32)st_minutes10(); changed = 1; }
    u32 kk = D(STEPS) / 2048u;
    if (kk != g_st_lastk) { g_st_lastk = kk; st_sample(); changed = 1; }
    static int last_end; int endnow = g_ended * 4 + g_res[0] + g_res[1] * 4 + g_res[2] * 16 + g_res[3] * 64 + g_leftp * 256;
    if (endnow != last_end) { last_end = endnow; st_sample(); changed = 1; }
    if (changed) st_write();
}
/* comptes par type : 0x41B0C0 (ajout) et 0x41B130 (retrait), thiscall(0x554FB8 ; joueur, type, métier) */
static void __cdecl st_count(u32 p, u32 t, u32 sign) {
    if (!g_active || !g_st_init || !g_ctx) return;
    p &= 0xff; t &= 0xff; if (p >= 4) return;
    if (t == 103) { if (sign) g_gain[p]++; else g_lost[p]++; }
    else if (is_bld((u8)t)) { if (sign) g_built[p]++; else g_blost[p]++; }
}
void (*p_st_count)(u32, u32, u32) = st_count;
static u8 TR_ADD[16] __attribute__((aligned(16))), TR_DEL[16] __attribute__((aligned(16)));
void *p_tr_add = TR_ADD, *p_tr_del = TR_DEL;
__attribute__((naked)) void w_cnt_add(void) {
    __asm__ volatile("pushal\n\t" "pushl $1\n\t" "pushl 44(%esp)\n\t" "pushl 44(%esp)\n\t" "call *_p_st_count\n\t" "addl $12, %esp\n\t" "popal\n\t" "jmp *_p_tr_add\n\t");
}
__attribute__((naked)) void w_cnt_del(void) {
    __asm__ volatile("pushal\n\t" "pushl $0\n\t" "pushl 44(%esp)\n\t" "pushl 44(%esp)\n\t" "call *_p_st_count\n\t" "addl $12, %esp\n\t" "popal\n\t" "jmp *_p_tr_del\n\t");
}
static void install_stats(void) {
    static const u8 e_add[] = { 0x53, 0x33, 0xc9, 0x8a, 0x4c, 0x24, 0x08 };   /* push ebx ; xor ecx,ecx ; mov cl,[esp+8] */
    static const u8 e_del[] = { 0x53, 0x33, 0xc0, 0x8a, 0x44, 0x24, 0x08 };   /* push ebx ; xor eax,eax ; mov al,[esp+8] */
    DWORD old; VirtualProtect(TR_ADD, 16, 0x40, &old); VirtualProtect(TR_DEL, 16, 0x40, &old);
    if (code_is(0x41b0c0, e_add, 7)) {
        bb_memcpy(TR_ADD, e_add, 7); TR_ADD[7] = 0xe9; u32 r = 0x41b0c7u - ((u32)TR_ADD + 12); bb_memcpy(TR_ADD + 8, &r, 4);
        put_jmp(0x41b0c0, (void *)w_cnt_add);
    } else bb_logf(TR("statistiques : code inattendu a 41b0c0", "statistics: unexpected code at 41b0c0"));
    if (code_is(0x41b130, e_del, 7)) {
        bb_memcpy(TR_DEL, e_del, 7); TR_DEL[7] = 0xe9; u32 r = 0x41b137u - ((u32)TR_DEL + 12); bb_memcpy(TR_DEL + 8, &r, 4);
        put_jmp(0x41b130, (void *)w_cnt_del);
    } else bb_logf(TR("statistiques : code inattendu a 41b130", "statistics: unexpected code at 41b130"));
    FlushInstructionCache(GetCurrentProcess(), TR_ADD, 16); FlushInstructionCache(GetCurrentProcess(), TR_DEL, 16);
}

/* Départ d'un joueur : le paquet du tour porte la marque BB_GONE pour son siège, à partir du même tour
 * sur tous les PC. Son village reste sur la carte, sans plus recevoir d'ordres ; il ne compte plus
 * pour la victoire (versus : il est éliminé) ni pour la défaite commune (coop). */
static u32 st_minutes10(void);
static void apply_left(void) {
    u8 nw = (u8)(g_turn_gone & ~g_gone_seen); if (!nw) return;
    g_gone_seen |= nw;
    for (int s = 0; s < CFG.nseats; s++) if (nw & (1 << s)) {
        u8 p = CFG.seat_player[s]; if (p >= 4) continue;
        int still = 0; for (int o = 0; o < CFG.nseats; o++) if (o != s && CFG.seat_player[o] == p && !(g_gone_seen & (1 << o))) still = 1;
        if (still) { bb_logf(TR("depart : siege %d parti, le village %d reste dirige par un autre siege", "leaving: seat %d left, village %d stays controlled by another seat"), s + 1, p + 1); continue; }
        g_leftp |= (u8)(1 << p); g_leftat[p] = (i32)st_minutes10();
        bb_logf(TR("depart : siege %d parti au tour %u, village du joueur %d abandonne", "leaving: seat %d left at turn %u, village of player %d abandoned"), s + 1, core_exec_turn(), p + 1);
    }
}
/* ------------------------------------------------------------ adversaires ordinateur */
/* Le jeu n'a pas d'intelligence d'escarmouche (dans la campagne, les ennemis sont menés par les
 * scripts). bbnet donne aux villages de l'ordinateur un comportement simple, décidé pendant la
 * simulation à partir de son état seul (compteur d'étapes 0x4842C4, objets) : même décision, au même
 * tour, sur tous les PC. Les ordres passent par le répartiteur de commandes du jeu (0x4013D0 sur
 * 0x513458), comme ceux d'un joueur :
 *  - renforts : toutes les R minutes, un groupe de soldats apparaît près de son drapeau
 *    (commande 4, puis métier fixé par 0x437F30), dans la limite d'une armée maximale ;
 *  - attaque : toutes les A minutes, s'il a assez de soldats, il les envoie sur le villageois ennemi
 *    le plus proche (sélection du joueur + commande 3), puis relance l'assaut toutes les 30 s ;
 *  - ses soldats et villageois se défendent comme d'habitude.
 * Village « absent » : tous ses objets sont retirés au premier tour (0x4342C0 sur 0x553F90). */
#define STEPS_MIN 2143u      /* étapes de 28 ms par minute */
typedef struct { u32 spawn, attack, retarget; u8 on, assault; } ai_t;
static ai_t AI[4]; static int g_ai_init;
static const struct { u32 first_spawn, spawn_every, first_attack, attack_every; u8 group, need, cap; } AIL[4] = {
    { 0, 0, 0, 0, 0, 0, 0 },          /* passif : se défend seulement */
    { 4, 4, 12, 9, 2, 5, 12 },        /* facile (minutes, soldats) */
    { 3, 3, 9, 6, 3, 5, 20 },         /* normal */
    { 2, 2, 6, 4, 4, 5, 30 } };       /* difficile */
static const u8 AI_UNITS[8] = { 7, 19, 6, 7, 19, 8, 17, 16 };   /* fantassin, archer, piquier, …, chevalier, artificier, cavalier */
static int is_soldier(u8 c) { return c == 6 || c == 7 || c == 8 || c == 16 || c == 17 || c == 19; }
static u8 *obj_n(u32 i) { u8 *b = (u8 *)D(OBJARR); if (!b) return 0; u8 *o = b + i * 0x13a; return *(u32 *)o ? o : 0; }
static int flag_of(u8 p, int *x, int *y) {
    for (u32 i = 0; i < 5000; i++) { u8 *o = obj_n(i); if (o && o[0xd4] == 98 && o[0xf7] == p) { *x = o[0xd8]; *y = o[0xd9]; return 1; } }
    for (u32 i = 0; i < 5000; i++) { u8 *o = obj_n(i); if (o && o[0xd4] == 103 && o[0xf7] == p) { *x = o[0xd8]; *y = o[0xd9]; return 1; } }
    return 0;
}
static void ai_disp(u8 p, u8 *msg) {
    set_local(p);
    ((disp_t)A_DISP)((void *)0x513458u, msg);
    set_local(g_canon);
}
static int cell_free(int x, int y) {
    if (x < 2 || y < 2 || x > 189 || y > 189) return 0;
    u8 *c = (u8 *)(0x559b60u + (u32)(y * 192 + x) * 12);
    u8 t = c[0];
    if ((t >= 6 && t <= 26) || (t >= 98 && t <= 113) || t == 200 || t == 201 || (t >= 225 && t <= 231)) return 0;
    if (c[6]) return 0;
    for (u32 i = 0; i < 5000; i++) { u8 *o = obj_n(i); if (o && o[0xd8] == x && o[0xd9] == y) return 0; }
    return 1;
}
static void ai_spawn(u8 p, u8 cls) {
    int fx, fy; if (!flag_of(p, &fx, &fy)) return;
    for (int r = 2; r <= 7; r++) for (int dy = -r; dy <= r; dy++) for (int dx = -r; dx <= r; dx++) {
        if (dx > -r && dx < r && dy > -r && dy < r) continue;          /* anneau de rayon r */
        int x = fx + dx, y = fy + dy; if (!cell_free(x, y)) continue;
        u8 z = *(u8 *)(0x559b60u + (u32)(y * 192 + x) * 12 + 5);
        u8 m[16] = { 4, 0, 10, 0, p, 103, (u8)x, (u8)y, z, 0 };
        ai_disp(p, m);
        for (u32 i = 0; i < 5000; i++) { u8 *o = obj_n(i);
            if (o && o[0xd4] == 103 && o[0xf7] == p && o[0xd8] == x && o[0xd9] == y && !is_soldier(o[0xf4])) {
                typedef void (THISCALL *cl_t)(void *, u32); ((cl_t)0x437f30u)(o, cls); return; } }
        return;
    }
}
static int army_of(u8 p, u32 *ids, int max, int *cx, int *cy) {
    int n = 0; i32 sx = 0, sy = 0;
    for (u32 i = 0; i < 5000; i++) { u8 *o = obj_n(i);
        if (o && o[0xd4] == 103 && o[0xf7] == p && is_soldier(o[0xf4])) { if (n < max) ids[n] = i; sx += o[0xd8]; sy += o[0xd9]; n++; } }
    if (n) { *cx = sx / n; *cy = sy / n; }
    return n;
}
static int ai_target(u8 p, int x, int y) {
    int best = -1; u32 bd = 0xffffffffu;
    for (u32 i = 0; i < 5000; i++) { u8 *o = obj_n(i);
        if (!o || o[0xd4] != 103) continue;
        u8 q = o[0xf7]; if (q >= 4 || q == p || TEAM[q] == TEAM[p] || (g_leftp & 1 << q)) continue;
        i32 dx = o[0xd8] - x, dy = o[0xd9] - y; u32 d = (u32)(dx * dx + dy * dy);
        if (d < bd) { bd = d; best = (int)i; } }
    return best;
}
static void ai_attack(u8 p) {
    u32 ids[32]; int cx = 0, cy = 0, n = army_of(p, ids, 32, &cx, &cy); if (n > 32) n = 32;
    if (!n) { AI[p].assault = 0; return; }
    int t = ai_target(p, cx, cy); if (t < 0) { AI[p].assault = 0; return; }
    u8 *sel = selp(p), nw[SELLEN]; bb_memset(nw, 0, SELLEN); nw[0] = (u8)n; bb_memcpy(nw + 1, ids, 4u * (u32)n);
    sel_bits(p, sel, nw); bb_memcpy(sel, nw, SELLEN);
    u8 m[16] = { 3, 0, 10, 0, p, 0 }; u32 id = (u32)t; bb_memcpy(m + 6, &id, 4);
    ai_disp(p, m);
    u8 none[SELLEN]; bb_memset(none, 0, SELLEN); sel_bits(p, sel, none); bb_memcpy(sel, none, SELLEN);
    u8 *o = obj_n((u32)t);
    if (!AI[p].assault) bb_logf(TR("ordinateur : le village %d attaque avec %d soldat(s) (cible : villageois du joueur %d en %d,%d)", "computer: village %d attacks with %d soldier(s) (target: villagers of player %d at %d,%d)"), p + 1, n, o ? o[0xf7] + 1 : 0, o ? o[0xd8] : 0, o ? o[0xd9] : 0);
    AI[p].assault = 1;
}
static void ai_tick(void) {
    if (!g_cfgready) return;
    u32 st = D(STEPS);
    if (!g_ai_init) {
        g_ai_init = 1;
        for (u8 p = 0; p < 4; p++) {
            AI[p].on = 0;
            if (g_human[p]) continue;
            if (CFG.occ[p] == OCC_ABSENT) {
                typedef void (THISCALL *del_t)(void *, void *); int n = 0;
                for (u32 i = 0; i < 5000; i++) { u8 *o = obj_n(i); if (o && o[0xf7] == p) { ((del_t)0x4342c0u)((void *)0x553f90u, o); n++; } }
                bb_logf(TR("village %d absent : %d objet(s) retires", "village %d absent: %d object(s) removed"), p + 1, n);
                continue;
            }
            if (!pcount(p, 103) || CFG.ai_level <= 0) continue;
            int L = CFG.ai_level; AI[p].on = 1; AI[p].assault = 0;
            AI[p].spawn = st + AIL[L].first_spawn * STEPS_MIN; AI[p].attack = st + AIL[L].first_attack * STEPS_MIN + p * 300u;
            bb_logf(TR("ordinateur : village %d actif (niveau %d)", "computer: village %d active (level %d)"), p + 1, L);
        }
        return;
    }
    for (u8 p = 0; p < 4; p++) {
        if (!AI[p].on) continue;
        if (!pcount(p, 103)) { AI[p].on = 0; bb_logf(TR("ordinateur : village %d vaincu", "computer: village %d defeated"), p + 1); continue; }
        int L = CFG.ai_level;
        /* or : sans réserve, ses soldats (payés par le village) désertent ; on la maintient (même valeur partout) */
        { i32 lo = 3000, hi = 6000;                 /* proportionnel à l'or de départ choisi (8000 -> 3000 / 6000) */
          if (CFG.gold > 0) { lo = CFG.gold * 3 / 8; hi = CFG.gold * 3 / 4; if (lo < 500) lo = 500; if (hi < 1000) hi = 1000; }
          i32 *g = (i32 *)(PLAYERS + (u32)p * PSTRIDE + 0x4a); if (*g < lo) *g = hi; }
        if (st >= AI[p].spawn) {
            AI[p].spawn = st + AIL[L].spawn_every * STEPS_MIN;
            u32 ids[1]; int cx, cy, n = army_of(p, ids, 0, &cx, &cy);
            int k = 0; for (; k < AIL[L].group && n + k < AIL[L].cap; k++) ai_spawn(p, AI_UNITS[(st / 7 + (u32)k + p) % (L >= 3 ? 8 : L == 2 ? 5 : 3)]);
            if (k) bb_logf(TR("ordinateur : village %d, %d renfort(s) (armee %d)", "computer: village %d, %d reinforcement(s) (army %d)"), p + 1, k, n + k);
        }
        if (st >= AI[p].attack) {
            u32 ids[1]; int cx, cy, n = army_of(p, ids, 0, &cx, &cy);
            if (n >= AIL[L].need) { ai_attack(p); AI[p].attack = st + AIL[L].attack_every * STEPS_MIN; AI[p].retarget = st + STEPS_MIN / 2; }
            else AI[p].attack = st + STEPS_MIN;
        }
        if (AI[p].assault && st >= AI[p].retarget) {
            AI[p].retarget = st + STEPS_MIN / 2;
            u32 ids[1]; int cx, cy; if (army_of(p, ids, 0, &cx, &cy) < 2) AI[p].assault = 0; else ai_attack(p);
        }
    }
}
static void leave_exec(void) {
    if (!g_active) return;
    core_done();                  /* le tour présenté par hk_ready est maintenant exécuté */
    apply_left();
    ai_tick();
    team_check();
    vs_check();
    st_tick();
    leave_sim();
}
static void pre_obj(u8 *obj) {
    if (g_active && g_ctx) { u8 ow = obj[0xf7]; set_local(ow < 5 && g_human[ow] ? ow : g_canon); }
}
static void post_obj(void) { if (g_active && g_ctx) set_local(g_canon); }
static int seat_of(u8 *msg) { u32 a = (u32)msg; if (a < INBOX || a >= INBOX + BB_MAXS * 0x10000u) return -1; return (int)((a - INBOX) >> 16); }
/* Chaque commande est exécutée « au nom » du joueur qui l'a envoyée : le répartiteur vérifie que les
 * objets visés appartiennent au joueur local (0x4843f0). Sans cela, les ordres de l'invité seraient
 * jugés avec le joueur de l'hôte et refusés. Identique sur tous les PC : on suit le siège émetteur. */
static void log_cmd(const char *who, int s, const u8 *m, int len);
static u32 g_dumpk;
/* Sélection : le jeu la garde dans le bloc du joueur (+0x451) et l'interface la modifie directement,
 * sans commande (le constructeur de la commande 7 « fixer la sélection » a disparu avec le réseau).
 * Chaque envoi transporte donc, après la commande, la sélection de son auteur : 'S' 'L' n + n x u32.
 * Elle est posée dans le bloc du joueur juste avant d'exécuter sa commande, sur tous les PC ; la
 * sélection affichée par ce PC est remise après le tour (enter_exec / leave_exec). */
/* Coop : un ordre « sur un objet » (commande 3 : u32 objet en +6) visant une unité, une bête ou un bâtiment
 * d'un allié lancerait une attaque. Il devient un simple déplacement vers sa case (commande 2 : x en +5,
 * y en +6). Le décor (arbres, caisses…) appartient souvent au joueur 0 : il n'est pas concerné.
 * Le message est modifié avant exécution, de la même façon sur tous les PC. */
static int protected_type(u8 t) {
    static const u8 P[] = { 103, 104, 96, 110, 111, 98, 1, 2, 29, 47, 51, 53, 54, 66, 69, 73, 75, 76, 81, 86, 113, 114, 115, 117, 118, 119,
        123, 124, 126, 127, 129, 135, 136, 137, 145, 146, 150, 151, 152, 153, 154, 155, 157, 158, 169, 170, 207, 208, 219, 221, 225, 226 };
    for (u32 i = 0; i < sizeof P; i++) if (P[i] == t) return 1;
    return 0;
}
static void ally_guard(u8 *msg, u8 pl) {
    if ((msg[0] | msg[1] << 8) != 3) return;
    u32 id = (u32)msg[6] | (u32)msg[7] << 8 | (u32)msg[8] << 16 | (u32)msg[9] << 24;
    u8 *base = (u8 *)D(OBJARR); if (!base || id >= 5000) return;
    u8 *o = base + id * 0x13a; if (!*(u32 *)o) return;
    u8 ow = o[0xf7];
    if (ow == pl || ow >= 5 || pl >= 5 || TEAM[ow] != TEAM[pl] || !protected_type(o[0xd4])) return;
    msg[0] = 2; msg[1] = 0; msg[5] = o[0xd8]; msg[6] = o[0xd9];
    bb_logf(TR("coop : ordre du joueur %d sur l'objet %u (allie %d, type %d) change en deplacement", "coop: order of player %d on object %u (ally %d, type %d) changed into a move"), pl, id, ow, o[0xd4]);
}
static int msg_len(const u8 *m) { int L = (m[0] | m[1] << 8) ? (m[2] | m[3] << 8) : 6; if (L < 6) L = 6; return L; }
static void pre_disp(u8 *msg) {
    if (!g_active) return;
    int s = seat_of(msg);
    if (s < 0 || s >= CFG.nseats || CFG.seat_player[s] >= 5) return;
    u8 pl = CFG.seat_player[s];
    set_local(pl);
    int L = msg_len(msg);
    if (L + 3 <= BB_MSGMAX && msg[L] == 'S' && msg[L + 1] == 'L' && msg[L + 2] <= 32 && L + 3 + 4 * msg[L + 2] <= BB_MSGMAX) {
        u8 *sel = selp(pl), nw[SELLEN];
        bb_memset(nw, 0, SELLEN); nw[0] = msg[L + 2]; bb_memcpy(nw + 1, msg + L + 3, 4u * msg[L + 2]);
        sel_clean(nw);
        if (bb_memcmp(nw, sel, SELLEN)) { sel_bits(pl, sel, nw); bb_memcpy(sel, nw, SELLEN); }
    }
    {   /* pause / reprise (commandes 10 / 11) : en solo, ouvrir certains panneaux (finances…) met le jeu en
         * pause en envoyant la commande 10. En réseau, cela arrêterait la partie de tous les joueurs : la
         * commande devient une commande vide (type 0, ignorée par le répartiteur), sur tous les PC à la fois. */
        u16 t = (u16)(msg[0] | msg[1] << 8);
        if (t == 10 || t == 11) {
            static int told;
            if (!told++) bb_logf(TR("pause ignoree en multijoueur (commande %d du joueur %d)", "pause ignored in multiplayer (command %d of player %d)"), t, pl);
            msg[0] = 0; msg[1] = 0;
            return;
        }
    }
    if (CFG.mode != MODE_VERSUS) ally_guard(msg, pl);
    log_cmd("execution", s, msg, 16);
}
static void post_disp(u8 *msg) {
    (void)msg;
    if (!g_active) return;
    set_local(g_canon);
}
void (*p_enter_sim)(void) = enter_sim, (*p_leave_sim)(void) = leave_sim, (*p_enter_exec)(void) = enter_exec, (*p_leave_exec)(void) = leave_exec, (*p_pre_obj)(u8 *) = pre_obj,
     (*p_post_obj)(void) = post_obj, (*p_pre_disp)(u8 *) = pre_disp, (*p_post_disp)(u8 *) = post_disp;

/* call 0x4012f0 (thiscall, sans argument) */
__attribute__((naked)) void w_exec(void) {
    __asm__ volatile(
        "pushl %ecx\n\t" "call *_p_enter_exec\n\t" "popl %ecx\n\t"
        "call *_p_orig_exec\n\t"
        "pushl %eax\n\t" "call *_p_leave_exec\n\t" "popl %eax\n\t" "ret\n\t");
}
/* call 0x40cd60 et call 0x414b70 (sans argument) */
__attribute__((naked)) void w_tick(void) {
    __asm__ volatile(
        "pushl %ecx\n\t" "pushl %edx\n\t" "call *_p_enter_sim\n\t" "popl %edx\n\t" "popl %ecx\n\t"
        "call *_p_orig_tick\n\t"
        "pushl %eax\n\t" "call *_p_leave_sim\n\t" "popl %eax\n\t" "ret\n\t");
}
__attribute__((naked)) void w_del(void) {
    __asm__ volatile(
        "pushl %ecx\n\t" "pushl %edx\n\t" "call *_p_enter_sim\n\t" "popl %edx\n\t" "popl %ecx\n\t"
        "call *_p_orig_del\n\t"
        "pushl %eax\n\t" "call *_p_leave_sim\n\t" "popl %eax\n\t" "ret\n\t");
}
__attribute__((naked)) void w_init(void) {
    __asm__ volatile(
        "pushl %ecx\n\t" "pushl %edx\n\t" "call *_p_enter_sim\n\t" "popl %edx\n\t" "popl %ecx\n\t"
        "call *_p_orig_init\n\t"
        "pushl %eax\n\t" "call *_p_leave_sim\n\t" "popl %eax\n\t" "ret\n\t");
}
/* call 0x449c50 (thiscall ecx=objet, sans argument) */
__attribute__((naked)) void w_obj(void) {
    __asm__ volatile(
        "pushl %ecx\n\t" "pushl %ecx\n\t" "call *_p_pre_obj\n\t" "addl $4, %esp\n\t" "popl %ecx\n\t"
        "call *_p_orig_obj\n\t"
        "pushl %eax\n\t" "call *_p_post_obj\n\t" "popl %eax\n\t" "ret\n\t");
}
/* call 0x4013d0 (thiscall ecx=objet réseau, 1 argument = commande, ret 4) */
__attribute__((naked)) void w_disp(void) {
    __asm__ volatile(
        "pushl %ecx\n\t" "pushl 8(%esp)\n\t" "call *_p_pre_disp\n\t" "addl $4, %esp\n\t" "popl %ecx\n\t"
        "pushl 4(%esp)\n\t" "call *_p_orig_disp\n\t"
        "pushl %eax\n\t" "pushl 8(%esp)\n\t" "call *_p_post_disp\n\t" "addl $4, %esp\n\t" "popl %eax\n\t"
        "ret $4\n\t");
}

/* ------------------------------------------------------------ envoi / attente */
typedef int (THISCALL *deq_t)(void *, u8 *);

static void orig_send(u8 *self) {          /* comportement d'origine : bouclage local */
    u32 idx = D(self + 0xc), cnt = D(INCOUNT + idx * 4);
    ((deq_t)A_DEQ)(self, (u8 *)(INBOX + (idx * 256 + cnt) * 256));
    D(INCOUNT + idx * 4) = cnt + 1;
}


/* caméra sur le drapeau de propriété du village de ce PC (globales 1 à 6 de la carte :
 * trois paires x, y en coordonnées écran isométriques, comme l'Atelier de cartes les écrit) */
static void focus_village(u8 player) {
    u8 *base = (u8 *)D(OBJARR);
    if (!base || player >= 4) return;
    for (u32 i = 0; i < 5000; i++) {
        u8 *o = base + i * 0x13a;
        if (!*(u32 *)o || o[0xd4] != 98 || o[0xf7] != player) continue;
        i32 x = o[0xd8], y = o[0xd9], cx = (x - y) * 38, cy = (x + y) * 19;
        D(0x6024b8u) = (u32)cx; D(0x602484u) = (u32)cy;
        D(0x5fe288u) = (u32)cx; D(0x5fe290u) = (u32)cy;
        D(0x6a8f28u) = (u32)cx; D(0x6a8f24u) = (u32)cy;
        bb_logf(TR("camera sur le village du joueur %d (case %d,%d)", "camera on the village of player %d (tile %d,%d)"), player, x, y);
        return;
    }
    bb_logf(TR("pas de drapeau pour le joueur %d sur cette carte", "no flag for player %d on this map"), player);
}

/* applique les réglages reçus de l'hôte ; possible seulement une fois accueilli */
static int apply_cfg(void) {
    if (g_cfgready) return 1;
    if (!core_welcomed()) return 0;
    const bb_cfg *c = core_cfg();
    CFG.nseats = c->nseats; CFG.mode = c->mode; CFG.delay = c->delay; CFG.disease = c->disease; CFG.fow = c->fow; CFG.gold = c->gold; CFG.tech = c->tech;
    for (int i = 0; i < 4; i++) { CFG.team[i] = c->team[i] & 3; CFG.occ[i] = c->occ[i]; } CFG.ai_level = c->ai_level;
    for (int s = 0; s < BB_MAXS; s++) CFG.seat_player[s] = c->seat_player[s];
    bb_memset(g_human, 0, 5);
    for (int s = 0; s < CFG.nseats; s++) if (CFG.seat_player[s] < 5) g_human[CFG.seat_player[s]] = 1;
    g_my = CFG.seat_player[core_my_seat()]; g_canon = CFG.seat_player[0];
    g_shared = 0;
    for (int a = 0; a < CFG.nseats; a++) for (int b = a + 1; b < CFG.nseats; b++) if (CFG.seat_player[a] == CFG.seat_player[b]) g_shared = 1;
    if (g_shared) for (int s = 0; s < BB_MAXS; s++)
        bb_memcpy(SEL[s], (u8 *)(PLAYERS + CFG.seat_player[s] * PSTRIDE + SELOFF), SELLEN);
    g_myp = g_my; g_myblk = PLAYERS + (u32)g_my * PSTRIDE;
    fog_mode();
    B(HOMEP) = g_my;            /* sinon l'affichage remet le joueur local à 0 : l'invité dirigerait le village de l'hôte */
    if (!g_ctx) set_local(g_my);
    sel_init();
    team_reset();
    if (CFG.mode == MODE_COOP) {                   /* humains ensemble, villages de l'ordinateur ensemble */
        for (u8 p = 0; p < 4; p++) TEAM[p] = g_human[p] ? 20 : 10;
        bb_logf(TR("coop : les villages humains sont allies, les villages de l'ordinateur aussi", "coop: the human villages are allied, and so are the computer villages"));
    } else if (CFG.mode == MODE_TEAMS) {
        for (u8 p = 0; p < 4; p++) TEAM[p] = (u8)(20 + CFG.team[p]);
        bb_logf(TR("equipes : villages 1 a 4 -> equipes %d %d %d %d", "teams: villages 1 to 4 -> teams %d %d %d %d"), CFG.team[0] + 1, CFG.team[1] + 1, CFG.team[2] + 1, CFG.team[3] + 1);
    }
    for (u8 p = 0; p < 4; p++) if (!g_human[p]) bb_logf(TR("village %d : %s", "village %d: %s"), p + 1, CFG.occ[p] == OCC_ABSENT ? TR("absent (retire au depart)", "absent (removed at start)") : TR("ordinateur", "computer"));
    bb_logf(TR("ordinateur : niveau %d (0 passif, 1 facile, 2 normal, 3 difficile)", "computer: level %d (0 passive, 1 easy, 2 normal, 3 hard)"), CFG.ai_level);
    bb_logf(TR("brouillard non surveille : %s", "unwatched fog: %s"), CFG.fow ? "active" : "desactive");
    if (CFG.disease >= 0) bb_logf(TR("maladies : %d %% (choix de l'hote)", "diseases: %d %% (host's choice)"), CFG.disease); else bb_logf(TR("maladies : reglage de la carte (%d %%)", "diseases: map setting (%d %%)"), B(0x5e5cc1u));
    if (CFG.tech >= 1 && CFG.tech <= 5) bb_logf(TR("technologie : niveau %d (choix de l'hote, carte : %d)", "technology: level %d (host's choice, map: %d)"), CFG.tech, B(0x5e5cc0u)); else bb_logf(TR("technologie : reglage de la carte (niveau %d)", "technology: map setting (level %d)"), B(0x5e5cc0u));
    if (CFG.gold > 0) bb_logf(TR("or de depart : %d (choix de l'hote)", "starting gold: %d (host's choice)"), CFG.gold); else bb_logf(TR("or de depart : celui de la carte", "starting gold: the map's own"));
    g_cfgready = 1;
    focus_village(g_my);
    bb_logf(TR("partie multijoueur : siege %d, village du joueur %d, %d sieges, mode %s, delai %d%s", "multiplayer game: seat %d, village of player %d, %d seats, mode %s, delay %d%s"), core_my_seat() + 1, g_my, CFG.nseats, CFG.mode == MODE_COOP ? "coop" : CFG.mode == MODE_TEAMS ? TR("equipes", "teams") : "versus", CFG.delay, g_shared ? TR(", village partage", ", shared village") : "");
    game_msg(CFG.mode == MODE_COOP ? TR("Partie cooperative en reseau", "Cooperative network game") : CFG.mode == MODE_TEAMS ? TR("Partie par equipes en reseau (chat equipe : /a message)", "Team network game (team chat: /a message)") : TR("Partie versus en reseau", "Versus network game"));
    return 1;
}

static void ring_reset(void);
/* Certains patchs de modernisation de BEASTS.EXE (« mode développeur », 0x40B190 -> 0x71F250) mettent
 * l'état « Ctrl enfoncé » (0x484738) à 1 au démarrage : le curseur d'attaque s'affiche alors sur tout.
 * On relâche ce Ctrl fantôme au début de chaque partie gérée par le module. */
static void release_ctrl(void) {
    if (D(0x484738u)) { D(0x484738u) = 0; bb_logf(TR("touche Ctrl relachee (bloquee par un patch du jeu)", "Ctrl key released (held down by a game patch)")); }
}

static void start_game(void) {
    const char *f = (const char *)LASTFILE;
    g_active = 0; g_cfgready = 0; g_enemy_init = 0; g_ended = 0; g_part_init = 0; g_res_shown = 0; g_evinit = 0; g_st_init = 0; g_vis_ok = 0; g_vs_note_n = 0; bb_memset(g_res, 0, sizeof g_res); g_waitsince = 0; g_lastwait = 0; g_leftp = 0; g_turn_gone = 0; g_gone_seen = 0; g_ai_init = 0; g_gold_set = 0; for (int i = 0; i < 4; i++) g_leftat[i] = -1; team_reset(); B(HOMEP) = 0; D(UIBLK) = PLAYERS; g_dumpk = 0; g_nr = 0; ring_reset();
    if (!g_enabled) return;
    if (!ends_with_ci(f, SLOT)) { bb_logf(TR("partie hors multijoueur (fichier charge : %s)", "non-multiplayer game (file loaded: %s)"), f); return; }
    /* Partie réseau même si la connexion à l'hôte n'est pas encore établie : le jeu attendra. */
    for (int s = 0; s < 5; s++) D(INCOUNT + s * 4) = 0;
    g_active = 1; g_ctx = 0; g_canon = 0;
    release_ctrl();
    core_game_start();
    if (!apply_cfg()) { bb_logf(TR("carte chargee avant la connexion a l'hote : attente", "map loaded before connecting to the host: waiting")); game_msg(TR("Connexion a l'hote en cours...", "Connecting to the host...")); }
}

/* ---- diagnostic de désynchronisation : état de la simulation aux premiers envois ----
 * mp_etat.bin : pour chaque envoi k < 32 : 'ETAT' k graine nb, puis nb x (u16 emplacement + 0x13a o),
 * puis les 5 blocs joueur. Comparer les fichiers des deux PC donne le premier objet qui diverge. */
int plat_append_file(const char *path, const void *p, u32 n, int create);
static void dump_state(void) {
    u32 k = g_dumpk++;
    if (!g_diag || k >= 32) return;
    char path[320]; bb_fmt(path, sizeof path, "%smp_etat.bin", GAMEDIR);
    u8 *base = (u8 *)D(OBJARR); u32 n = 0;
    if (base) for (u32 i = 0; i < 5000; i++) if (*(u32 *)(base + i * 0x13a)) n++;
    u32 hd[4] = { 0x41544554u, k, D(SEED), n };
    plat_append_file(path, hd, 16, k == 0);
    if (base) for (u32 i = 0; i < 5000; i++) { u8 *o = base + i * 0x13a; if (!*(u32 *)o) continue; u16 s = (u16)i; plat_append_file(path, &s, 2, 0); plat_append_file(path, o, 0x13a, 0); }
    plat_append_file(path, (u8 *)PLAYERS, 5 * PSTRIDE, 0);
}
/* ---- mémoire des derniers tours, écrite seulement en cas de désynchronisation ----
 * Pour chaque envoi : graine, empreinte, appelants du hasard ; et l'état des objets pour les 12 derniers.
 * Les deux PC l'écrivent quand la désynchronisation est signalée (mp_log.txt et mp_desync.bin). */
#define RING 64
#define NSNAP 12
#define SNAPOBJ 1500
#define SNAPSZ (16 + SNAPOBJ * (2 + 0x13a) + 5 * PSTRIDE)
typedef struct { u32 k, seed, hash; u16 n, pad; u32 a[40]; u16 c[40]; } ring_t;
static ring_t RINGB[RING];
static u8 *g_snap; static u32 SNAPLEN[NSNAP];
static int g_dsdone;
static void ring_note(u32 k, u32 hash) {
    ring_t *r = &RINGB[k % RING]; r->k = k; r->seed = D(SEED); r->hash = hash; r->n = (u16)(g_nr < 40 ? g_nr : 40);
    for (int i = 0; i < r->n; i++) { r->a[i] = RADDR[i]; r->c[i] = (u16)RCNT[i]; }
    if (!g_snap) g_snap = plat_alloc(NSNAP * SNAPSZ);
    if (!g_snap) return;
    u8 *s = g_snap + (k % NSNAP) * SNAPSZ, *base = (u8 *)D(OBJARR); u32 n = 0, o = 16;
    if (base) for (u32 i = 0; i < 5000 && n < SNAPOBJ; i++) { u8 *ob = base + i * 0x13a; if (!*(u32 *)ob) continue; *(u16 *)(s + o) = (u16)i; bb_memcpy(s + o + 2, ob, 0x13a); o += 2 + 0x13a; n++; }
    bb_memcpy(s + o, (u8 *)PLAYERS, 5 * PSTRIDE); o += 5 * PSTRIDE;
    u32 hd[4] = { 0x41544554u, k, D(SEED), n }; bb_memcpy(s, hd, 16); SNAPLEN[k % NSNAP] = o;
}
static void ring_reset(void) { g_dsdone = 0; for (int i = 0; i < RING; i++) RINGB[i].k = 0xffffffffu; for (int i = 0; i < NSNAP; i++) SNAPLEN[i] = 0; }
static void desync_dump(void) {
    if (g_dsdone || !core_desynced()) return;
    g_dsdone = 1;
    u32 last = g_dumpk;                      /* envois déjà faits */
    bb_logf(TR("desynchronisation : ecriture des %d derniers tours", "desync: writing the last %d turns"), RING);
    for (u32 k = last > RING ? last - RING : 0; k < last; k++) {
        ring_t *r = &RINGB[k % RING]; if (r->k != k) continue;
        char t[480]; int q = bb_fmt(t, sizeof t, TR("tour envoye %u : graine %x empreinte %x hasard", "turn sent %u: seed %x hash %x random"), k, r->seed, r->hash);
        for (int i = 0; i < r->n && q < 460; i++) q += bb_fmt(t + q, sizeof t - q, " %x*%u", r->a[i], (u32)r->c[i]);
        bb_logf("%s", t);
    }
    if (!g_snap) return;
    char path[320]; bb_fmt(path, sizeof path, "%smp_desync.bin", GAMEDIR); int first = 1;
    for (u32 k = last > NSNAP ? last - NSNAP : 0; k < last; k++) {
        u8 *s = g_snap + (k % NSNAP) * SNAPSZ; if (*(u32 *)(s + 4) != k || !SNAPLEN[k % NSNAP]) continue;
        plat_append_file(path, s, SNAPLEN[k % NSNAP], first); first = 0;
    }
    bb_logf(TR("etat des %d derniers tours ecrit dans mp_desync.bin", "state of the last %d turns written to mp_desync.bin"), NSNAP);
}

static void log_cmd(const char *who, int s, const u8 *m, int len) {
    static int nlog; u16 ty = (u16)(m[0] | m[1] << 8);
    if (!ty || nlog >= (g_diag ? 150 : 10)) return; nlog++;
    char hx[64]; int k = 0; for (int i = 0; i < len && i < 16 && k < 60; i++) { const char *H = "0123456789abcdef"; hx[k++] = H[m[i] >> 4]; hx[k++] = H[m[i] & 15]; if (i % 4 == 3) hx[k++] = ' '; } hx[k] = 0;
    u8 pl = m[4] < 5 ? m[4] : 0;
    bb_logf(TR("%s siege %d tour %u : type %d joueur %d [%s] local %d propre %d selection %d", "%s seat %d turn %u: type %d player %d [%s] local %d own %d selection %d"), who, s + 1, core_exec_turn(), ty, m[4], hx, B(LOCALP), B(HOMEP), B(PLAYERS + pl * PSTRIDE + SELOFF));
}

static void THISCALL hk_send(u8 *self) {
    if ((u32)__builtin_return_address(0) == RET_START) start_game();
    if (!g_active) { orig_send(self); return; }
    apply_cfg();
    if (!g_ctx && g_cfgready) set_local(g_my);
    { static u32 warned; u32 q = D(0x48e754u); if (q > 24 && q > warned + 8) { bb_logf(TR("file d'ordres locale : %u en attente", "local order queue: %u waiting"), q); warned = q; } }
    u8 m[BB_MSGMAX]; bb_memset(m, 0, sizeof m);
    ((deq_t)A_DEQ)(self, m);
    int len = (m[0] | (m[1] << 8)) ? (m[2] | (m[3] << 8)) : 6;
    if (len < 6) len = 6; if (len > BB_MSGMAX) len = BB_MSGMAX;
    if (!g_cfgready) { bb_memset(m, 0, sizeof m); len = 6; }   /* siège encore inconnu : ordre ignoré */
    if (g_cfgready && g_my < 5) {                          /* sélection de l'auteur, après la commande */
        const u8 *sel = (const u8 *)(PLAYERS + g_my * PSTRIDE + SELOFF);
        int n = sel[0] <= 32 ? sel[0] : 32;
        while (n && len + 3 + 4 * n > BB_MSGMAX) n--;
        if (len + 3 <= BB_MSGMAX) { m[len] = 'S'; m[len + 1] = 'L'; m[len + 2] = (u8)n; bb_memcpy(m + len + 3, sel + 1, 4u * n); len += 3 + 4 * n; }
    }
    log_cmd("envoi", core_my_seat(), m, len);
    u32 h = state_hash(); ring_note(g_dumpk, h); dump_state();
    /* fin de partie affichée sur ce PC (0x428CE0 lance sa séquence de fin, propre à ce PC) : son état
     * n'est plus comparé (empreinte 0 = absente), il reste spectateur sans fausse alerte */
    if (g_res_shown || g_ended) { if (h) { static int said; if (!said) { said = 1; bb_logf(TR("fin de partie sur ce PC : empreintes plus comparees", "end of game on this PC: hashes no longer compared")); } } h = 0; }
    desync_dump();
    if (g_diag && g_dumpk <= 120) bb_logf(TR("etat envoi %u : graine %x empreinte %x", "state sent %u: seed %x hash %x"), g_dumpk - 1, D(SEED), h);
    if (g_diag && g_dumpk <= 60) {
        char t[400]; int q = bb_fmt(t, sizeof t, TR("hasard envoi %u :", "random sent %u:"), g_dumpk - 1);
        for (int i = 0; i < g_nr && q < 380; i++) q += bb_fmt(t + q, sizeof t - q, " %x*%u", RADDR[i], RCNT[i]);
        bb_logf("%s", t);
    }
    g_nr = 0;
    core_send(m, len, h);
}


/* ------------------------------------------------------------ extraction de modèles d'objets (dump=1) */
/* Le jeu crée lui-même un exemplaire de chaque type demandé (0x433ba0), et on copie ses 0x13a octets :
   l'éditeur de cartes s'en sert comme modèles pour les types absents des missions. */
static int  g_dump; static char g_dumpf[320]; static int g_dumpdone, g_dumpwait;
static const u8 DUMP_TYPES[] = { 2, 0, 9, 16, 25, 39, 40, 50, 55, 63, 64, 70, 72, 73, 74, 76, 77, 79, 81, 82, 85, 91, 92, 95, 108,
    113, 116, 119, 122, 124, 126, 127, 128, 130, 131, 135, 136, 137, 141, 142, 146, 147, 148, 150, 151, 153, 155, 158, 164,
    166, 170, 173, 177, 192, 201, 205, 206, 208, 225, 228, 229, 26, 33, 80, 84, 132, 149, 194 };
static void run_dump(void) {
    u8 *b = (u8 *)D(OBJARR); if (!b) return;
    if (++g_dumpwait < 40) return;                    /* laisser la carte finir de se charger */
    g_dumpdone = 1;
    u32 x = 0, y = 0, z = 0;                          /* position d'un objet existant : forcément sur la carte */
    for (u32 i = 0; i < 5000; i++) { u8 *o = b + i * 0x13a; if (*(u32 *)o && o[0xf7] == 0) { x = *(u32 *)(o + 0x62); y = *(u32 *)(o + 0x66); z = *(u32 *)(o + 0x6a); break; } }
    if (!x && !y) { game_msg(TR("Extraction : aucun objet du joueur trouve", "Extraction: no object of the player found")); return; }
    bb_logf(TR("extraction vers %s, position %x %x %x", "extraction to %s, position %x %x %x"), g_dumpf, x, y, z);
    plat_append_file(g_dumpf, "BBTP", 4, 1);
    typedef u8 *(THISCALL *mk_t)(void *, u32, u32, u32, u32, u32);
    int ok = 0;
    for (u32 k = 0; k < sizeof DUMP_TYPES; k++) {
        u32 t = DUMP_TYPES[k]; bb_logf(TR("creation du type %u", "creating type %u"), t);
        u8 *o = ((mk_t)0x433ba0)((void *)OBJARR, 4, t, x + (k % 8) * 0x20000u, y + (k / 8) * 0x20000u, z);
        if (!o) { bb_logf("  type %u : echec", t); continue; }
        u8 rec[4 + 0x13a]; rec[0] = (u8)t; rec[1] = 0; rec[2] = 0x3a; rec[3] = 1; bb_memcpy(rec + 4, o, 0x13a);
        plat_append_file(g_dumpf, rec, sizeof rec, 0); ok++;
    }
    char m[96]; bb_fmt(m, sizeof m, TR("Extraction terminee : %d types. Vous pouvez quitter.", "Extraction done: %d types. You can quit."), ok); game_msg(m);
    bb_logf(TR("extraction terminee : %d types", "extraction done: %d types"), ok);
}

static int THISCALL hk_ready(u8 *self) {
    if (g_dump && !g_dumpdone) run_dump();
    if (!g_active) return 1;
    apply_cfg();
    if (g_cfgready && !g_ctx && B(LOCALP) != g_my) set_local(g_my);   /* l'interface dirige toujours le village de ce PC */
    if (g_cfgready && !g_ctx) vs_show();
    char note[96];
    while (core_notice(note, sizeof note)) game_msg(note);
    static u8 msgs[BB_MAXS][BB_MSGMAX]; u16 lens[BB_MAXS]; int n = 0; u8 gone = 0;
    if (!core_ready(msgs, lens, &n, &gone)) {
        u32 now = plat_ms();
        if (!g_waitsince) g_waitsince = now;
        if (now - g_waitsince > 1500 && now - g_lastwait > 5000) {
            apply_cfg();
            char why[96]; u8 wm = 0; u32 ws = 0, wl = 0;
            u32 rs;
            if (core_failed(why, sizeof why)) game_msg(why);
            else if (core_reconnecting(&rs)) { char t[120]; bb_fmt(t, sizeof t, TR("Connexion a l'hote perdue : reconnexion en cours depuis %u s", "Connection to the host lost: reconnecting for %u s"), rs); game_msg(t); }
            else if (g_cfgready && core_wait_info(&wm, &ws, &wl)) {
                char t[160]; int k = bb_fmt(t, sizeof t, TR("En attente de", "Waiting for"));
                int first = 1;
                for (int s = 0; s < CFG.nseats; s++) if (wm & (1 << s)) { char nm[32]; core_seat_name(s, nm, sizeof nm); k += bb_fmt(t + k, sizeof t - k, TR("%s %s (joueur %d)", "%s %s (player %d)"), first ? "" : ",", nm, s + 1); first = 0; }
                k += bb_fmt(t + k, sizeof t - k, " depuis %u s", ws);
                if (wl) k += bb_fmt(t + k, sizeof t - k, TR(", la partie continue sans lui dans %u s", ", the game goes on without them in %u s"), wl);
                game_msg(t);
                if (CFG.is_host && ws >= 10) { int s1 = 0; while (s1 < CFG.nseats && !(wm & (1 << s1))) s1++;
                    char h[96]; bb_fmt(h, sizeof h, TR("Pour ne plus l'attendre : tapez /exclure %d dans le chat (Entree)", "To stop waiting: type /kick %d in the chat (Enter)"), s1 + 1); game_msg(h); }
            }
            else game_msg(g_cfgready ? TR("En attente des autres joueurs...", "Waiting for the other players...") : TR("Connexion a l'hote en cours...", "Connecting to the host..."));
            char st[200]; core_status(st, sizeof st); bb_logf(TR("attente : %s", "waiting: %s"), st);
            g_lastwait = now;
        }
        return 0;
    }
    g_waitsince = 0; g_turn_gone = gone;
    for (int s = 0; s < n; s++) {
        u8 *dst = (u8 *)(INBOX + (u32)s * 0x10000u);
        bb_memset(dst, 0, 256); bb_memcpy(dst, msgs[s], lens[s]);
        D(INCOUNT + s * 4) = 1;
    }
    D(self + NPLAYERS) = (u32)n;
    return 1;
}

/* ------------------------------------------------------------ affichage du ping */
/* Le jeu affiche à chaque image la chaîne 0x6ad200 en haut de l'écran (police WHITFONT : majuscules,
 * chiffres, quelques signes). En version normale il la vide chaque seconde ; on y met le ping. */
static int put_s(char *d, int k, int max, const char *s) { while (*s && k < max - 1) d[k++] = *s++; d[k] = 0; return k; }
static int put_u(char *d, int k, int max, u32 v) { char t[12]; int n = 0; do { t[n++] = (char)('0' + v % 10); v /= 10; } while (v); while (n && k < max - 1) d[k++] = t[--n]; d[k] = 0; return k; }
/* Le texte du ping est préparé ici (chaque seconde) puis dessiné en bas à droite par hk_fpsdraw ;
 * la ligne du haut reste vide. */
static char g_pingtxt[96]; static int g_ping_dirty;
static int ping_text(char *dst);

/* ------------------------------------------------------------ rattrapage après une coupure (bbnet 29)
 * Un joueur revenu reçoit tous les tours de la partie et les rejoue. La boucle du jeu n'exécute qu'un
 * tour par passage, quand son horloge (0x484740, relue à chaque passage par timeGetTime en 0x40B364)
 * a avancé d'un tour. Pendant le rattrapage, l'horloge rendue au jeu avance d'un tour à chaque passage,
 * et les minuteries d'affichage (28 ms), d'interface (14 ms) et d'animation (111 ms) sont tenues à
 * jour pour ne pas redessiner : on n'affiche que 4 images par seconde. Rien de cela ne touche la
 * simulation (elle ne dépend que des tours). À la fin, toutes les minuteries sont ramenées à l'heure réelle. */
#define S_CLOCK   0x40b364u   /* call [timeGetTime] -> 0x484740 */
#define IAT_TGT   0x6ca378u
#define GCLOCK    0x484740u
static const u32 TIMERS[] = { 0x5f9124u /* simulation */, 0x60228cu /* tours */, 0x6b0850u /* affichage */, 0x63f084u /* 14 ms */, 0x6a9890u /* 111 ms */, 0x63f094u /* seconde */ };
static void write_code(u32 a, const u8 *b, int n);
typedef u32 (WINAPI *tgt_t)(void);
static u32 g_clk_off, g_clk_last, g_cu_draw, g_cu_t0, g_cu_from, g_cu_have, g_cu_exec; static int g_cu;
static u32 __cdecl hk_clock(void) {
    u32 t = ((tgt_t)D(IAT_TGT))();
    u32 v = t + g_clk_off;
    if (g_active && g_cfgready) {
        u32 ex = 0, hv = 0; int bl = core_backlog(&ex, &hv);
        if (bl > CFG.delay + 8) {
            u32 step = (u32)B(0x4842b8u) * 28u + 2u; if (step < 30u) step = 58u;
            if ((i32)(v - (g_clk_last + step)) < 0) { g_clk_off += g_clk_last + step - v; v = g_clk_last + step; }
            if (!g_cu) { g_cu = 1; g_cu_t0 = t; g_cu_from = ex; bb_logf(TR("rattrapage : tour %u, %u tours a rejouer", "catching up: turn %u, %u turns to replay"), ex, (u32)bl); }
            g_cu_have = hv; g_cu_exec = ex;
            if (t - g_cu_draw < 250u) { D(0x6b0850u) = v; D(0x63f084u) = v; D(0x6a9890u) = v; }   /* pas d'image cette fois */
            else g_cu_draw = t;
        } else if (g_cu) {
            g_cu = 0;
            u32 off = g_clk_off;                                       /* retour à l'heure réelle */
            for (u32 i = 0; i < sizeof TIMERS / sizeof TIMERS[0]; i++) D(TIMERS[i]) -= off;
            g_clk_off = 0; v -= off; g_clk_last -= off;
            bb_logf(TR("rattrapage termine en %u s (tours %u a %u)", "catch-up done in %u s (turns %u to %u)"), (t - g_cu_t0) / 1000, g_cu_from, ex);
            game_msg(TR("Partie rattrapee : a vous de jouer !", "Game caught up: your turn to play!"));
        }
    }
    if ((i32)(v - g_clk_last) < 0 && !g_cu && g_clk_off) v = g_clk_last;   /* jamais en arrière pendant un décalage */
    g_clk_last = v;
    return v;
}
static void install_clock(void) {
    static const u8 e[] = { 0xff, 0x15, 0x78, 0xa3, 0x6c, 0x00 };
    if (!code_is(S_CLOCK, e, 6)) { bb_logf(TR("horloge : code inattendu a 40b364 (pas de rattrapage accelere)", "clock: unexpected code at 40b364 (no accelerated catch-up)")); return; }
    u8 b[6] = { 0xe8, 0, 0, 0, 0, 0x90 }; u32 r = (u32)hk_clock - (S_CLOCK + 5); bb_memcpy(b + 1, &r, 4); write_code(S_CLOCK, b, 6);
}
static int __cdecl hk_fpsline(char *dst, const char *fmt) {
    (void)fmt; dst[0] = 0;
    char t[96]; ping_text(t);
    if (bb_strlen(t) != bb_strlen(g_pingtxt) || bb_memcmp(t, g_pingtxt, (u32)bb_strlen(t))) g_ping_dirty = 1;
    bb_strcpy(g_pingtxt, t, sizeof g_pingtxt);
    return 0;
}
static int ping_text(char *dst) {
    int k = 0, max = 96; dst[0] = 0;
    if (!g_active) return 0;
    k = put_s(dst, k, max, "RELEASE V"); k = put_u(dst, k, max, BB_RELEASE); k = put_s(dst, k, max, ".0"); k = put_s(dst, k, max, "   ");
    if (core_desynced()) k = put_s(dst, k, max, "DESYNC! ");
    if (core_solo()) return put_s(dst, k, max, TR("SEUL : HOTE PARTI", "ALONE: HOST LEFT"));
    if (g_cu) { u32 tot = g_cu_have > g_cu_from ? g_cu_have - g_cu_from : 1, done = g_cu_exec > g_cu_from ? g_cu_exec - g_cu_from : 0;
        k = put_s(dst, k, max, TR("RATTRAPAGE ", "CATCHING UP ")); k = put_u(dst, k, max, done * 100u / tot); return put_s(dst, k, max, TR(" SUR 100", " PERCENT")); }
    { u32 rs; if (core_reconnecting(&rs)) { k = put_s(dst, k, max, "RECONNEXION "); k = put_u(dst, k, max, rs); return put_s(dst, k, max, " S"); } }
    k = put_s(dst, k, max, "PING");
    u16 ms[BB_MAXS]; int n = core_pings(ms);
    if (!g_cfgready || n < 2) return put_s(dst, k, max, " -");
    for (int s = 1; s < n; s++) {
        k = put_s(dst, k, max, " J"); k = put_u(dst, k, max, (u32)s + 1); k = put_s(dst, k, max, ":");
        if (ms[s] == BB_NOPING) k = put_s(dst, k, max, "-");
        else { if (ms[s] == 0) k = put_s(dst, k, max, "<1"); else k = put_u(dst, k, max, ms[s]); k = put_s(dst, k, max, "MS"); }
    }
    return k;
}

/* ------------------------------------------------------------ équipes (coop) */
/* Le jeu tient pour ennemis tous les objets de propriétaires différents (comparaison de l'octet +0xF7).
 * Aux 14 endroits où il ignore un objet « parce qu'il est du même propriétaire » (recherche de cible,
 * alerte « ennemi en vue », pièges, réactions au contact), on compare des équipes à la place :
 * en coop, tous les villages humains forment une seule équipe. Ailleurs (bâtiments, réserves,
 * comptes du joueur), la propriété reste exacte. Hors coop, TEAM est l'identité : rien ne change. */
static void write_code(u32 a, const u8 *b, int n);
static const u32 TEAM_SITES[] = { 0x445cbe, 0x445da0, 0x446e14, 0x4473d0, 0x4474c8, 0x448fc8, 0x449092,
                                  0x44911a, 0x44955d, 0x449599, 0x44d508, 0x44d6c3, 0x44db8a, 0x455381,
                                  /* recherche de proie des métiers 18 à 31 (0x446ee0, 0x446ff0, 0x447120, 0x447260) :
                                     « propriétaire différent -> cible » (jne) */
                                  0x446f5d, 0x447077, 0x4471a8, 0x4472e8 };
#define NTEAM (sizeof TEAM_SITES / sizeof TEAM_SITES[0])
static u8 STUBS[NTEAM][64] __attribute__((aligned(16)));
static u8 SLOTS[NTEAM][2];
#include "team_stub.h"
/* site : mov r1,[a+0xf7] (6 o) ; mov r2,[b+0xf7] (6 o) ; cmp r8,r8 (2 o) ; je ...  */
static int team_site_ok(u32 a) {
    if (B(a) != 0x8a || B(a + 6) != 0x8a || D(a + 2) != 0xf7 || D(a + 8) != 0xf7) return 0;
    if ((B(a + 1) & 0xc0) != 0x80 || (B(a + 7) & 0xc0) != 0x80 || (B(a + 1) & 7) == 4 || (B(a + 7) & 7) == 4) return 0;
    if ((B(a + 12) != 0x38 && B(a + 12) != 0x3a) || (B(a + 13) & 0xc0) != 0xc0) return 0;
    return B(a + 14) == 0x74 || B(a + 14) == 0x75 || (B(a + 14) == 0x0f && (B(a + 15) == 0x84 || B(a + 15) == 0x85));   /* je / jne : seul ZF compte */
}
static int install_teams(void) {
    team_reset();
    for (u32 i = 0; i < NTEAM; i++) if (!team_site_ok(TEAM_SITES[i])) { bb_logf(TR("equipes : code inattendu a %x, coop sans alliance", "teams: unexpected code at %x, coop without alliance"), TEAM_SITES[i]); return 0; }
    DWORD old; VirtualProtect(STUBS, sizeof STUBS, 0x40 /*PAGE_EXECUTE_READWRITE*/, &old);
    for (u32 i = 0; i < NTEAM; i++) {
        u32 a = TEAM_SITES[i]; u8 *b = STUBS[i];
        team_stub(b, (const u8 *)a, SLOTS[i], TEAM);
    }
    FlushInstructionCache(GetCurrentProcess(), STUBS, sizeof STUBS);
    for (u32 i = 0; i < NTEAM; i++) {
        u8 c[14]; u32 a = TEAM_SITES[i], r = (u32)STUBS[i] - (a + 5);
        c[0] = 0xe8; bb_memcpy(c + 1, &r, 4); for (int j = 5; j < 14; j++) c[j] = 0x90;
        write_code(a, c, 14);
    }
    return 1;
}

/* ------------------------------------------------------------ pose d'un bâtiment */
/* En solo, l'interface crée le chantier immédiatement. En réseau, on poste la commande 4 à la place :
 * elle part avec l'envoi suivant et le chantier apparaît au même tour sur tous les PC. */
typedef void (__attribute__((stdcall)) *cmdbuild_t)(u32, u32, u32, u32, u32);
typedef void (*build_t)(u32, u32, u32, u32, u32);
static void hk_build(u32 p, u32 t, u32 x, u32 y, u32 z) {
    if (g_active) { ((cmdbuild_t)A_CMDBUILD)(p, t, x, y, z); bb_logf(TR("construction demandee : joueur %u, type %u, case %u,%u", "build requested: player %u, type %u, tile %u,%u"), p & 0xff, t & 0xff, x & 0xff, y & 0xff); }
    else ((build_t)A_BUILD)(p, t, x, y, z);
}

/* ------------------------------------------------------------ pose des accroches */
static int code_is(u32 a, const u8 *b, int n) { for (int i = 0; i < n; i++) if (B(a + i) != b[i]) return 0; return 1; }
static int call_target_is(u32 site, u32 target) { return B(site) == 0xe8 && site + 5 + D(site + 1) == target; }
static void write_code(u32 a, const u8 *b, int n) {
    DWORD old; VirtualProtect((void *)a, (DWORD)n, 0x40, &old);
    for (int i = 0; i < n; i++) B(a + i) = b[i];
    VirtualProtect((void *)a, (DWORD)n, old, &old);
    FlushInstructionCache(GetCurrentProcess(), (void *)a, (DWORD)n);
}
static void put_jmp(u32 at, void *to) { u8 b[5] = { 0xe9 }; u32 r = (u32)to - (at + 5); bb_memcpy(b + 1, &r, 4); write_code(at, b, 5); }
static void put_call(u32 site, void *to) { u8 b[5] = { 0xe8 }; u32 r = (u32)to - (site + 5); bb_memcpy(b + 1, &r, 4); write_code(site, b, 5); }

/* ------------------------------------------------------------ affichage : valeurs du joueur de ce PC */
/* Une partie de l'affichage est calculée pendant la simulation, où le joueur local vaut le joueur
 * canonique (ou le propriétaire de l'objet mis à jour) : l'invité voyait l'or et les conseils de l'hôte.
 * Ces lectures-là, sans effet sur la partie, sont redirigées vers le joueur de ce PC :
 *   0x40CEA2  or affiché (0x484720 rattrape l'or du bloc de l'interface, pas à pas)
 *   0x41CED0  conseils (« Mauvaise nouvelle… ») : file de messages du bloc du joueur concerné
 *   0x41A9EF  affichage du conseil (bloc de l'interface +0x2BE)
 *   0x4409CF, 0x44225C  chiffres flottants (impôts, ventes) au-dessus de ses propres bâtiments
 *   0x433CA9  son « objet créé » pour ses propres créations
 * Aucune de ces branches ne tire au hasard de la simulation ni ne touche à l'état comparé entre PC. */
static void patch_addr(u32 site, int off, const u8 *expect, int n, u32 newaddr) {
    for (int i = 0; i < n; i++) if (B(site + i) != expect[i]) { bb_logf(TR("affichage : code inattendu a %x", "display: unexpected code at %x"), site); return; }
    write_code(site + off, (const u8 *)&newaddr, 4);
}
/* Brouillard : 0x447A80 dévoile les cases autour de chaque objet du joueur local (bits 0x800 « exploré »
 * et 0x4000 « dans le noir » de l'u32 en +8 de la case, minicarte). Pendant la simulation, le joueur
 * local est le propriétaire de l'objet mis à jour : chaque PC dévoilait la carte de tous les humains.
 * Ces bits ne servent qu'à l'affichage (rendu 0x40C860, minicarte 0x421760) ; la simulation ne les lit pas.
 * Versus : on compare au joueur de ce PC, chacun ne voit que ce qu'il a exploré.
 * Coop : comparaison d'origine, les alliés partagent ce qu'ils voient. */
/* Équipes : chaque PC découvre ce que voient les villages de son équipe. 0x447A83 (12 octets :
 * mov al,[0x4843F0] ; mov dl,[ecx+0xF7] ; nop) -> call w_fogcmp : dl = propriétaire, al = dl si son
 * équipe est celle de ce PC, sinon une autre valeur (le cmp dl,al qui suit décide). */
static u32 __cdecl fog_al(u32 dl) { u8 o = (u8)dl; return (o < 4 && g_myp < 4 && TEAM[o] == TEAM[g_myp]) ? o : (u8)(o ^ 0x80); }
u32 (*p_fog_al)(u32) = fog_al;
__attribute__((naked)) void w_fogcmp(void) {
    __asm__ volatile(
        "movb 0xf7(%ecx), %dl\n\t" "pushl %ecx\n\t" "pushl %edx\n\t" "pushl %edx\n\t" "call *_p_fog_al\n\t" "addl $4, %esp\n\t"
        "popl %edx\n\t" "popl %ecx\n\t" "ret\n\t");
}
static void fog_mode(void) {
    static const u8 e_orig[] = { 0xa0, 0xf0, 0x43, 0x48, 0x00 };
    if (CFG.mode == MODE_TEAMS) {
        static const u8 e_full[] = { 0xa0, 0xf0, 0x43, 0x48, 0x00, 0x8a, 0x91, 0xf7, 0x00, 0x00, 0x00, 0x90 };
        if (!code_is(0x447a83, e_full, 12)) { bb_logf(TR("brouillard : code inattendu a 447a83 (equipes)", "fog: unexpected code at 447a83 (teams)")); return; }
        u8 c[12] = { 0xe8 }; u32 r = (u32)w_fogcmp - (0x447a83u + 5); bb_memcpy(c + 1, &r, 4); for (int i = 5; i < 12; i++) c[i] = 0x90;
        write_code(0x447a83, c, 12);
        bb_logf(TR("brouillard : partage dans chaque equipe", "fog: shared within each team"));
        return;
    }
    u32 want = CFG.mode == MODE_VERSUS ? (u32)&g_myp : 0x4843f0u;
    if (B(0x447a83) != 0xa0) { bb_logf(TR("brouillard : code inattendu a 447a83", "fog: unexpected code at 447a83")); return; }
    if (D(0x447a84) != 0x4843f0u && D(0x447a84) != (u32)&g_myp) { bb_logf(TR("brouillard : code inattendu a 447a83", "fog: unexpected code at 447a83")); return; }
    (void)e_orig;
    write_code(0x447a84, (const u8 *)&want, 4);
    bb_logf(TR("brouillard : %s", "fog: %s"), CFG.mode == MODE_VERSUS ? TR("propre a chaque joueur", "own to each player") : TR("partage entre allies", "shared between allies"));
}
/* Voix et messages des unités : le jeu ne les joue que pour les unités du joueur local ; pendant la
 * simulation, c'est le propriétaire de l'unité, donc chaque PC entendait les villageois de tous les
 * humains. La décision (état de l'unité, hasard) reste celle d'origine sur tous les PC ; seul l'appel
 * qui joue le son ou écrit le message est sauté quand l'unité appartient à un autre humain. */
static int mine(const u8 *o) {
    if (!g_active || !g_cfgready || !o) return 1;
    u8 ow = o[0xf7];
    return ow >= 5 || !g_human[ow] || ow == g_myp;
}
static int __cdecl voice_ok(const u8 *o) { return o[0xd4] != 0x67 || mine(o); }
static int __cdecl obj_mine(const u8 *o) { return mine(o); }
int (*p_voice_ok)(const u8 *) = voice_ok, (*p_obj_mine)(const u8 *) = obj_mine;
void *p_snd_at = (void *)0x415740, *p_msg = (void *)0x41e310, *p_snd = (void *)0x415860;
/* call 0x415740 (cdecl : son, x, y) dans 0x453A00 ; esi = unité qui parle */
__attribute__((naked)) void w_voice(void) {
    __asm__ volatile(
        "pushl %ecx\n\t" "pushl %esi\n\t" "call *_p_voice_ok\n\t" "addl $4, %esp\n\t" "popl %ecx\n\t"
        "testl %eax, %eax\n\t" "jz 1f\n\t" "jmp *_p_snd_at\n\t" "1: ret\n\t");
}
/* call 0x41e310 (thiscall ecx = ligne de messages ; texte, drapeau ; ret 8) ; esi = unité concernée */
__attribute__((naked)) void w_msg_esi(void) {
    __asm__ volatile(
        "pushl %ecx\n\t" "pushl %esi\n\t" "call *_p_obj_mine\n\t" "addl $4, %esp\n\t" "popl %ecx\n\t"
        "testl %eax, %eax\n\t" "jz 1f\n\t" "jmp *_p_msg\n\t" "1: ret $8\n\t");
}
/* call 0x415860 (cdecl : son) ; esi = unité concernée */
__attribute__((naked)) void w_snd_esi(void) {
    __asm__ volatile(
        "pushl %ecx\n\t" "pushl %esi\n\t" "call *_p_obj_mine\n\t" "addl $4, %esp\n\t" "popl %ecx\n\t"
        "testl %eax, %eax\n\t" "jz 1f\n\t" "jmp *_p_snd\n\t" "1: ret\n\t");
}
/* ------------------------------------------------------------ catastrophes aléatoires */
/* Toutes les 2048 étapes (0x40CDEB), 0x4202C0 tire un événement (incendie, épidémie…) près du drapeau du
 * joueur local, qui vaut le joueur 1 pendant la simulation : seul son village était frappé.
 * Chaque événement vise maintenant un joueur humain, tiré dans un sac mélangé (chacun son tour, ordre
 * au hasard, sac rempli à nouveau quand il est vide). Le mélange utilise un générateur propre à bbnet,
 * initialisé avec l'empreinte de la carte : même suite sur tous les PC, sans toucher au hasard du jeu.
 * Pendant l'événement, le joueur local (et le bloc d'interface) vaut le joueur visé, puis revient. */
static u32 g_evrng; static u8 g_bag[4]; static int g_bagn;
static u32 ev_rand(void) { g_evrng = g_evrng * 1103515245u + 12345u; return (g_evrng >> 16) & 0x7fff; }
static void __cdecl ev_pre(void) {
    if (!g_active || !g_cfgready || !g_ctx) return;
    if (!g_evinit) { g_evinit = 1; g_evrng = CFG.mapcrc ^ 0x9e3779b9u; g_bagn = 0; }
    if (!g_bagn) {
        for (int s = 0; s < CFG.nseats; s++) { u8 p = CFG.seat_player[s]; int dup = 0;
            for (int i = 0; i < g_bagn; i++) if (g_bag[i] == p) dup = 1;
            if (p < 4 && !dup && g_bagn < 4) g_bag[g_bagn++] = p; }
        for (int i = g_bagn - 1; i > 0; i--) { int j = (int)(ev_rand() % (u32)(i + 1)); u8 t = g_bag[i]; g_bag[i] = g_bag[j]; g_bag[j] = t; }
        if (!g_bagn) return;
    }
    u8 p = g_bag[--g_bagn];
    bb_logf(TR("catastrophe : tirage pres du village du joueur %d", "disaster: draw near the village of player %d"), p + 1);
    if (p < 4) g_cata[p]++;
    set_local(p);
}
static void __cdecl ev_post(void) { if (g_active && g_cfgready && g_ctx) set_local(g_canon); }
void (*p_ev_pre)(void) = ev_pre, (*p_ev_post)(void) = ev_post;
void *p_events = (void *)0x4202c0;
__attribute__((naked)) void w_events(void) {
    __asm__ volatile(
        "call *_p_ev_pre\n\t"
        "call *_p_events\n\t"
        "pushl %eax\n\t" "call *_p_ev_post\n\t" "popl %eax\n\t" "ret\n\t");
}
/* ------------------------------------------------------------ discussion */
/* Entrée ouvre la ligne de saisie (en bas de l'écran), Entrée envoie, Échap annule, Retour efface.
 * Les touches sont prises dans la procédure de fenêtre du jeu (0x403B40, détournée en tête) : pendant
 * la saisie, le jeu ne les reçoit pas. Le texte part par le réseau du module (hors simulation) et
 * s'affiche chez tous, au-dessus de la ligne de saisie, avec la police des messages du jeu (MESSAGE :
 * minuscules et lettres accentuées, pas de majuscules accentuées). */
#define FONT_MSG  0x5cd7d0u   /* police MESSAGE */
#define A_TEXT    0x430560u   /* thiscall(police ; texte, x, y, alignement 0/1/2) */
#define SCR_W     0x484444u
#define SCR_H     0x484448u
static int  g_chat_open, g_chat_len; static char g_chat_buf[64];
static char g_chl[6][96]; static u32 g_chl_t[6]; static int g_chl_n;
static void chat_send_line(const char *t);
static u8 chat_char(u32 c) {
    static const char *ok = "`!\"^&*()[];'#:@~|\\<>,.?/-";
    if (c == ' ' || (c >= '0' && c <= '9') || (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z')) return (u8)c;
    for (const char *q = ok; *q; q++) if ((u8)*q == c) return (u8)c;
    if ((c >= 0xdf && c <= 0xef && c != 0xf0) || (c >= 0xf1 && c <= 0xf6) || (c >= 0xf8 && c <= 0xfc) || c == 0xfe || c == 0xff
        || c == 0xbf || c == 0xa1 || c == 0xdc || c == 0xd9 || c == 0xc8 || c == 0xd6 || c == 0xc4) return (u8)c;
    if (c >= 0xc0 && c <= 0xc5) return 'A'; if (c == 0xc7) return 'C'; if (c >= 0xc9 && c <= 0xcb) return 'E';
    if (c >= 0xcc && c <= 0xcf) return 'I'; if (c == 0xd1) return 'N'; if (c >= 0xd2 && c <= 0xd5) return 'O'; if (c == 0xd8) return 'O';
    if (c >= 0xda && c <= 0xdb) return 'U'; if (c == 0xdd) return 'Y'; if (c == 0xc6) return 0xe6;
    return 0;
}
static void chat_line(const char *t) {
    if (g_chl_n == 6) { for (int i = 1; i < 6; i++) { bb_memcpy(g_chl[i - 1], g_chl[i], 96); g_chl_t[i - 1] = g_chl_t[i]; } g_chl_n = 5; }
    bb_strcpy(g_chl[g_chl_n], t, 96); g_chl_t[g_chl_n] = plat_ms(); g_chl_n++;
}
typedef long (WINAPI *wndproc_t)(void *, u32, u32, long);
static u8 TR_WND[16] __attribute__((aligned(16)));
static void editor_save(void);
static int pal_input(u32 msg, u32 wp, long lp);
static long WINAPI hk_wndproc(void *hw, u32 msg, u32 wp, long lp) {
    if (g_editor_on && msg == 0x100 && wp == 0x78) { editor_save(); return 0; }   /* F9 : enregistrer la carte */
    if (g_editor_on && pal_input(msg, wp, lp)) return 0;
    if (g_active && g_cfgready) {
        if (msg == 0x100 && !g_chat_open && wp == 0x0d) { g_chat_open = 1; g_chat_len = 0; g_chat_buf[0] = 0; return 0; }
        if (g_chat_open) {
            if (msg == 0x100) {
                if (wp == 0x0d) { if (g_chat_len) chat_send_line(g_chat_buf); g_chat_open = 0; }
                else if (wp == 0x1b) g_chat_open = 0;
                else if (wp == 0x08 && g_chat_len) g_chat_buf[--g_chat_len] = 0;
                return 0;
            }
            if (msg == 0x101) return 0;
            if (msg == 0x102) {
                u8 c = chat_char(wp & 0xff);
                if (c && g_chat_len < 60) { g_chat_buf[g_chat_len++] = (char)c; g_chat_buf[g_chat_len] = 0; }
                return 0;
            }
        }
    }
    return ((wndproc_t)(void *)TR_WND)(hw, msg, wp, lp);
}
typedef void (THISCALL *text_t)(void *, const char *, u32, u32, u32);
/* « /a message » (mode équipes) : envoyé à tous, précédé de 0x1D ; seuls les PC de la même équipe
 * que l'auteur l'affichent (tous connaissent les équipes). */
static void chat_send_line(const char *t) {
    if ((t[0] == '/') && (t[1] == 'a' || t[1] == 'A') && (t[2] == ' ' || !t[2])) {
        if (CFG.mode != MODE_TEAMS) { chat_line(TR("(/a : seulement en mode equipes)", "(/a: only in teams mode)")); return; }
        char m[80]; m[0] = 0x1d; bb_strcpy(m + 1, t[2] ? t + 3 : "", sizeof m - 1); if (m[1]) core_chat_send(m); return;
    }
    core_chat_send(t);
}
static void chat_draw(void) {
    int seat; char t[80];
    while (core_chat_poll(&seat, t, sizeof t)) {
        char nm[40], line[96]; core_seat_name(seat, nm, 32);
        for (char *q = nm; *q; q++) { u8 c = chat_char((u8)*q); *q = c ? (char)c : ' '; }
        int team = t[0] == 0x1d;
        if (team) {
            u8 sp = seat >= 0 && seat < CFG.nseats ? CFG.seat_player[seat] : 255;
            if (sp >= 4 || g_my >= 4 || TEAM[sp] != TEAM[g_my]) continue;
            bb_fmt(line, sizeof line, TR("(equipe) %s : %s", "(team) %s: %s"), nm, t + 1);
        } else bb_fmt(line, sizeof line, "%s : %s", nm, t);
        chat_line(line);
        bb_logf("discussion : %s", line);
        if (seat != core_my_seat()) { typedef void (__cdecl *snd_t)(u32); u32 smp = D(0x4842e0u); if (smp) ((snd_t)0x415860)(smp); }
    }
    i32 h = (i32)D(SCR_H); if (h < 200 || h > 4000) h = 480;
    u32 now = plat_ms(); int y = h - 26;
    if (g_chat_open) {
        char in[96]; bb_fmt(in, sizeof in, "Message : %s%s", g_chat_buf, (now / 400) & 1 ? "_" : " ");
        ((text_t)A_TEXT)((void *)FONT_MSG, in, 12, (u32)y, 0);
    }
    y -= 18;
    for (int i = g_chl_n - 1; i >= 0; i--) {
        if (!g_chat_open && now - g_chl_t[i] > 20000) continue;
        ((text_t)A_TEXT)((void *)FONT_MSG, g_chl[i], 12, (u32)y, 0); y -= 16;
    }
}
#define REDRAW    0x5d19e0u
#define A_DIRTY   0x418900u
typedef void (THISCALL *dirty_t)(void *, i32, i32, i32, i32, u32);
static void pal_draw(void);
static int pal_input(u32 msg, u32 wp, long lp);
static void THISCALL hk_fpsdraw(void *font, const char *s, u32 x, u32 y, u32 al) {
    ((text_t)A_TEXT)(font, s, x, y, al);
    if (g_active && g_pingtxt[0]) {   /* ping en bas à droite */
        i32 W = (i32)D(SCR_W), H = (i32)D(SCR_H); if (W < 320 || W > 8000) W = 640; if (H < 200 || H > 5000) H = 480;
        if (g_ping_dirty) { ((dirty_t)A_DIRTY)((void *)REDRAW, W - 330, H - 20, W - 1, H - 1, 2); g_ping_dirty = 0; }
        ((text_t)A_TEXT)(font, g_pingtxt, (u32)(W - 8), (u32)(H - 16), 2);
    }
    if (g_active && g_cfgready) chat_draw();
    pal_draw();
}
/* ------------------------------------------------------------ brouillard de guerre (vue actuelle) */
/* Le jeu n'a que « noir » et « découvert ». bbnet ajoute « découvert mais plus surveillé » :
 *  - VIS : cases vues en ce moment par les unités et bâtiments de ce joueur (et de ses alliés en coop),
 *    même règle que le jeu (0x449BE9 : objets dont le type a un rayon de vue, rayon = objet +0x12C) ;
 *    recalculée hors simulation, chaque PC a la sienne (affichage seulement, rien n'est synchronisé).
 *  - Dessin des objets (0x418FEF → 0x4384B0) et points de la minicarte (0x42AD5F) : les unités, bêtes et
 *    machines des autres joueurs ne sont montrées que sur les cases surveillées.
 *  - Les cases découvertes mais non surveillées sont assombries d'une trame (un pixel sur deux en noir),
 *    posée dans la surface de dessin juste après le décor et les objets (0x40BB81 → 0x419070), seulement
 *    dans les rectangles que le jeu vient de redessiner ; quand la vue change, les cases concernées sont
 *    marquées à redessiner (0x418900). */
#define REDRAW    0x5d19e0u   /* liste des rectangles à redessiner */
#define A_DIRTY   0x418900u   /* thiscall(REDRAW ; x0, y0, x1, y1, nb d'images) */
#define A_WORLD   0x419070u   /* thiscall(REDRAW ; 3 args) : redessine les rectangles */
#define A_OBJDRAW 0x4384b0u
#define VIDEO     0x4eebc8u   /* rectangle de la vue (x, y, l, h), surfaces +0x34 / +0x38 */
#define CAMX      0x6024b8u
#define CAMY      0x602484u
#define OFFX      0x5db014u
#define OFFY      0x6a9078u
#define TYPEVIEW  0x663578u   /* table des types (pas de 0x392 octets) : non nul = l'objet dévoile la carte */
static u8  VIS[192 * 192], VISP[192 * 192]; static u32 g_vis_t;
static int fow_on(void) { return g_active && g_cfgready && CFG.fow; }
static int team_mine(u8 ow) { return ow < 5 && (ow == g_my || (ow < 4 && g_my < 4 && CFG.mode != MODE_VERSUS && TEAM[ow] == TEAM[g_my] && (CFG.mode == MODE_TEAMS || g_human[ow]))); }
static int mobile_type(u8 t) {
    static const u8 M[] = { 103, 104, 110, 111, 96, 108, 92, 95, 132, 84, 91, 166 };
    for (u32 i = 0; i < sizeof M; i++) if (M[i] == t) return 1; return 0;
}
static int fow_hidden(const u8 *o) {
    if (!fow_on() || !g_vis_ok || !o) return 0;
    if (!mobile_type(o[0xd4]) || team_mine(o[0xf7])) return 0;
    u32 x = o[0xd8], y = o[0xd9]; if (x >= 192 || y >= 192) return 0;
    return !VIS[y * 192 + x];
}
static void cell_center(int x, int y, i32 *cx, i32 *cy) {
    u8 h = B(0x559b60u + (u32)(y * 192 + x) * 12 + 5);
    *cx = (x - y) * 39 - (i32)D(CAMX) + (i32)D(OFFX);
    *cy = (x + y + 1) * 20 - (i32)h * 11 - (i32)D(CAMY) + (i32)D(OFFY) - 1;
}
/* rectangle de la vue du monde : 0x419070 réduit VIDEO (0x4EEBC8) au dernier rectangle redessiné,
 * la vraie vue est dans 0x484494 / 0x484498 / 0x604638 / 0x513440 (x, y, largeur, hauteur). */
static void view_rect(i32 *x, i32 *y, i32 *w, i32 *h) {
    *x = (i32)D(0x484494u); *y = (i32)D(0x484498u); *w = (i32)D(0x604638u); *h = (i32)D(0x513440u);
}
typedef void (THISCALL *dirty_t)(void *, i32, i32, i32, i32, u32);
static void vis_update(void) {
    u32 now = plat_ms();
    if (g_vis_ok && now - g_vis_t < 200) return;
    g_vis_t = now;
    u8 *base = (u8 *)D(OBJARR); if (!base) return;
    bb_memcpy(VISP, VIS, sizeof VIS); bb_memset(VIS, 0, sizeof VIS);
    for (u32 i = 0; i < 5000; i++) {
        u8 *o = base + i * 0x13a;
        if (!*(u32 *)o || !team_mine(o[0xf7])) continue;
        u8 t = o[0xd4];
        if (t != 0x67 && t != 0x68 && t != 0xdf && !D(TYPEVIEW + (u32)t * 0x392)) continue;   /* comme 0x449BC8 */
        int r = o[0x12c]; if (r < 2) r = 2; if (r > 24) r = 24;
        int cx = o[0xd8], cy = o[0xd9];
        for (int dy = -r; dy <= r; dy++) {
            int y = cy + dy; if (y < 0 || y >= 192) continue;
            for (int dx = -r; dx <= r; dx++) {
                int x = cx + dx; if (x < 0 || x >= 192 || dx * dx + dy * dy > r * r) continue;
                VIS[y * 192 + x] = 1;
            }
        }
    }
    { static u32 lastlog; if (!g_vis_ok || now - lastlog > 60000) { lastlog = now; u32 n = 0, ex = 0;
        for (u32 c = 0; c < 192 * 192; c++) { n += VIS[c]; if (D(0x559b68u + c * 12) & 0x800) ex++; }
        bb_logf(TR("brouillard : %u cases surveillees, %u decouvertes (joueur %d)", "fog: %u tiles watched, %u discovered (player %d)"), n, ex, g_my + 1); } }
    if (!g_vis_ok) { g_vis_ok = 1; return; }
    /* cases dont la surveillance a changé : un seul rectangle à redessiner */
    i32 vx, vy, vw, vh; view_rect(&vx, &vy, &vw, &vh);
    i32 x0 = 1 << 30, y0 = 1 << 30, x1 = -(1 << 30), y1 = -(1 << 30);
    for (int y = 0; y < 192; y++) for (int x = 0; x < 192; x++) {
        if (VIS[y * 192 + x] == VISP[y * 192 + x]) continue;
        i32 cx, cy; cell_center(x, y, &cx, &cy);
        if (cx < vx - 40 || cx > vx + vw + 40 || cy < vy - 22 || cy > vy + vh + 90) continue;
        if (cx - 40 < x0) x0 = cx - 40; if (cx + 40 > x1) x1 = cx + 40;
        if (cy - 90 < y0) y0 = cy - 90; if (cy + 22 > y1) y1 = cy + 22;
    }
    if (x1 > x0) {
        if (x0 < vx) x0 = vx; if (y0 < vy) y0 = vy; if (x1 > vx + vw) x1 = vx + vw; if (y1 > vy + vh) y1 = vy + vh;
        if (x1 > x0 && y1 > y0) ((dirty_t)A_DIRTY)((void *)REDRAW, x0, y0, x1, y1, 2);
    }
}
/* trame sur les cases découvertes non surveillées, dans un rectangle de l'écran */
typedef long (WINAPI *lock_t)(void *, void *, void *, u32, void *);
typedef long (WINAPI *unlock_t)(void *, void *);
static void fow_dither(const i32 (*rc)[4], int nrc) {
    void *surf = (void *)D(VIDEO + 0x38); if (!surf || !nrc) return;
    u32 desc[27]; bb_memset(desc, 0, sizeof desc); desc[0] = 108;
    void **vt = *(void ***)surf;
    long hr = ((lock_t)vt[25])(surf, 0, desc, 1 /*DDLOCK_WAIT*/, 0);
    static u32 lastlog; u32 now = plat_ms(), ncell = 0;
    if (hr != 0) { if (now - lastlog > 60000) { lastlog = now; bb_logf(TR("brouillard : verrouillage de la surface refuse (%08x)", "fog: surface lock refused (%08x)"), (u32)hr); } return; }
    u8 *px = (u8 *)desc[9]; i32 pitch = (i32)desc[4], sh = (i32)desc[2], sw = (i32)desc[3];
    if (px && desc[21] == 8) {
        i32 vx, vy, vw, vh; view_rect(&vx, &vy, &vw, &vh);
        for (int y = 0; y < 192; y++) for (int x = 0; x < 192; x++) {
            u32 c = (u32)(y * 192 + x);
            if (VIS[c] || !(D(0x559b68u + c * 12) & 0x800)) continue;
            i32 cx, cy; cell_center(x, y, &cx, &cy);
            if (cx < vx - 40 || cx > vx + vw + 40 || cy < vy - 21 || cy > vy + vh + 21) continue;
            for (int k = 0; k < nrc; k++) {
                i32 X0 = rc[k][0], Y0 = rc[k][1], X1 = rc[k][2], Y1 = rc[k][3];
                if (k == 0) ncell++;
                if (X0 < vx) X0 = vx; if (Y0 < vy) Y0 = vy; if (X1 > vx + vw) X1 = vx + vw; if (Y1 > vy + vh) Y1 = vy + vh;
                if (X1 > sw) X1 = sw; if (Y1 > sh) Y1 = sh; if (X0 < 0) X0 = 0; if (Y0 < 0) Y0 = 0;
                i32 ya = cy - 20 > Y0 ? cy - 20 : Y0, yb = cy + 20 < Y1 ? cy + 20 : Y1;
                for (i32 py = ya; py < yb; py++) {
                    i32 dy = py - cy; if (dy < 0) dy = -dy;
                    i32 half = (20 - dy) * 39 / 20;               /* demi-largeur du losange sur cette ligne */
                    i32 xa = cx - half, xb = cx + half; if (xa < X0) xa = X0; if (xb > X1) xb = X1;
                    u8 *row = px + py * pitch;
                    for (i32 qx = xa + ((xa + py) & 1); qx < xb; qx += 2) row[qx] = 0;
                }
            }
        }
    }
    ((unlock_t)vt[32])(surf, 0);
    if (now - lastlog > 60000) { lastlog = now;
        bb_logf(TR("brouillard : trame %u bits, pas %d, %d rectangles, %u cases assombries", "fog: pattern %u bits, step %d, %d rectangles, %u tiles darkened"), desc[21], (i32)desc[4], nrc, ncell); }
}
typedef void (THISCALL *world_t)(void *, u32, u32, u32);
static void THISCALL hk_world(void *self, u32 a, u32 b, u32 c) {
    static i32 rc[64][4]; int nrc = 0;
    if (fow_on()) {
        vis_update();
        u8 *s = (u8 *)self; u32 idx = D(s + 0x9610), n = D(s + 0x9600 + idx * 4);
        for (u32 i = 0; i < n && i < 512 && nrc < 64; i++) {
            u8 *e = s + 0x600 + (idx * 0x200 + i) * 24;
            if (!D(e + 0x10)) continue;
            rc[nrc][0] = (i32)D(e); rc[nrc][1] = (i32)D(e + 4); rc[nrc][2] = (i32)D(e + 8) + 1; rc[nrc][3] = (i32)D(e + 12) + 1; nrc++;
        }
    }
    ((world_t)A_WORLD)(self, a, b, c);
    if (fow_on() && g_vis_ok && nrc) fow_dither((const i32 (*)[4])rc, nrc);
}
static void THISCALL hk_objdraw(u8 *o) {
    if (fow_hidden(o)) return;
    typedef void (THISCALL *od_t)(u8 *); ((od_t)A_OBJDRAW)(o);
}
static u32 __cdecl mm_mask(const u8 *o) { return fow_hidden(o) ? 0x4000u : 0; }
u32 (*p_mm_mask)(const u8 *) = mm_mask;
/* 0x42AD5F : mov eax,[edx*4+0x559B68] (7 octets) -> call w_mm ; nop ; nop */
__attribute__((naked)) void w_mm(void) {
    __asm__ volatile(
        "pushl %ecx\n\t" "pushl %edx\n\t" "pushl %ecx\n\t" "call *_p_mm_mask\n\t" "addl $4, %esp\n\t" "popl %edx\n\t" "popl %ecx\n\t"
        "orl 0x559b68(,%edx,4), %eax\n\t" "ret\n\t");
}
/* Mini-carte 0x41D670 : les points des unités cachées ne sont pas dessinés, et les cases découvertes
 * non surveillées reçoivent la même trame que la vue (avant le déverrouillage en 0x41D914). */
static u32 __cdecl mm_skip(const u8 *o) { return (u32)fow_hidden(o); }
u32 (*p_mm_skip)(const u8 *) = mm_skip;
/* 0x41D94A : test [ebp*4+0x559B68],ebx (7 octets) -> call w_mmdot ; nop ; nop  (ZF=0 => objet ignoré) */
__attribute__((naked)) void w_mmdot(void) {
    __asm__ volatile(
        "pushal\n\t" "pushl %esi\n\t" "call *_p_mm_skip\n\t" "addl $4, %esp\n\t" "testl %eax, %eax\n\t" "popal\n\t"
        "jnz 1f\n\t" "testl %ebx, 0x559b68(,%ebp,4)\n" "1:\n\t" "ret\n\t");
}
static void __cdecl mm_dim(u8 *sp) {   /* sp = esp à l'entrée de w_mmun */
    if (!fow_on() || !g_vis_ok) return;
    u8 *px = (u8 *)D(sp + 0x80); i32 pitch = (i32)D(sp + 0x6c); if (!px || pitch <= 0) return;
    i32 X0 = (i32)D(sp + 0xd0), Y0 = (i32)D(sp + 0xd4), cx = (i32)D(sp + 0xd8), cy = (i32)D(sp + 0xdc);
    i32 l = (i32)D(sp + 0x44), t = (i32)D(sp + 0x48), r = (i32)D(sp + 0x4c), b = (i32)D(sp + 0x50);
    for (int dy = -64; dy < 64; dy++) {
        int y = cy + dy; if (y <= 0 || y >= 191) continue;
        for (int dx = -64; dx < 64; dx++) {
            int x = cx + dx; if (x <= 0 || x >= 191) continue;
            u32 c = (u32)(y * 192 + x);
            if (VIS[c] || !(D(0x559b68u + c * 12) & 0x800)) continue;
            i32 X = X0 + 2 * (dx - dy), Y = Y0 - 2 + dx + dy;
            if (X < l || X > r || Y < t || Y > b) continue;
            static const signed char P[4][2] = { { 0, -1 }, { -1, 0 }, { 0, 0 }, { 1, 0 } };
            for (int k = 0; k < 4; k++) { i32 qx = X + P[k][0], qy = Y + P[k][1];
                if (((qx + qy) & 1) == 0 && qy >= 0) px[qy * pitch + qx] = 0; }
        }
    }
}
void (*p_mm_dim)(u8 *) = mm_dim;
/* 0x41D914 : call [ebx+0x80] (Unlock, 6 octets) -> call w_mmun ; nop */
__attribute__((naked)) void w_mmun(void) {
    __asm__ volatile(
        "pushal\n\t" "leal 32(%esp), %eax\n\t" "pushl %eax\n\t" "call *_p_mm_dim\n\t" "addl $4, %esp\n\t" "popal\n\t"
        "jmp *0x80(%ebx)\n\t");
}
static void install_fow(void) {
    static const u8 e_dot[] = { 0x85, 0x1c, 0xad, 0x68, 0x9b, 0x55, 0x00, 0x0f, 0x85 };
    static const u8 e_un[] = { 0xff, 0x93, 0x80, 0x00, 0x00, 0x00, 0x8b, 0x35 };
    if (code_is(0x41d94a, e_dot, sizeof e_dot)) { u8 c[7] = { 0xe8, 0, 0, 0, 0, 0x90, 0x90 }; u32 r = (u32)w_mmdot - (0x41d94au + 5); bb_memcpy(c + 1, &r, 4); write_code(0x41d94a, c, 7); }
    else bb_logf(TR("brouillard : code inattendu a 41d94a", "fog: unexpected code at 41d94a"));
    if (code_is(0x41d914, e_un, sizeof e_un)) { u8 c[6] = { 0xe8, 0, 0, 0, 0, 0x90 }; u32 r = (u32)w_mmun - (0x41d914u + 5); bb_memcpy(c + 1, &r, 4); write_code(0x41d914, c, 6); }
    else bb_logf(TR("brouillard : code inattendu a 41d914", "fog: unexpected code at 41d914"));
    static const u8 e_mm[] = { 0x8b, 0x04, 0x95, 0x68, 0x9b, 0x55, 0x00, 0xf6, 0xc4, 0x40 };
    if (call_target_is(0x418fef, A_OBJDRAW)) put_call(0x418fef, (void *)hk_objdraw); else bb_logf(TR("brouillard : appel inattendu a 418fef", "fog: unexpected call at 418fef"));
    if (call_target_is(0x40bb81, A_WORLD)) put_call(0x40bb81, (void *)hk_world); else bb_logf(TR("brouillard : appel inattendu a 40bb81", "fog: unexpected call at 40bb81"));
    if (code_is(0x42ad5f, e_mm, 10)) { u8 c[7] = { 0xe8, 0, 0, 0, 0, 0x90, 0x90 }; u32 r = (u32)w_mm - (0x42ad5fu + 5); bb_memcpy(c + 1, &r, 4); write_code(0x42ad5f, c, 7); }
    else bb_logf(TR("brouillard : code inattendu a 42ad5f", "fog: unexpected code at 42ad5f"));
}

static int install_wndproc(void) {
    static int done; if (done) return 1;
    static const u8 e_wnd[] = { 0x83, 0xec, 0x48, 0x53, 0x56 };   /* sub esp,0x48 ; push ebx ; push esi */
    DWORD old; VirtualProtect(TR_WND, 16, 0x40, &old);
    if (!code_is(0x403b40, e_wnd, 5)) { bb_logf(TR("fenetre : code inattendu a 403b40", "window: unexpected code at 403b40")); return 0; }
    bb_memcpy(TR_WND, e_wnd, 5); TR_WND[5] = 0xe9; u32 r = 0x403b45u - ((u32)TR_WND + 10); bb_memcpy(TR_WND + 6, &r, 4);
    FlushInstructionCache(GetCurrentProcess(), TR_WND, 16);
    put_jmp(0x403b40, (void *)hk_wndproc);
    done = 1; return 1;
}
static void install_chat(void) {
    install_wndproc();
    if (call_target_is(0x40bfd6, A_TEXT)) put_call(0x40bfd6, (void *)hk_fpsdraw); else bb_logf(TR("discussion : appel inattendu a 40bfd6", "chat: unexpected call at 40bfd6"));
}

static void install_voices(void) {
    if (call_target_is(0x40cdeb, 0x4202c0)) put_call(0x40cdeb, (void *)w_events); else bb_logf(TR("catastrophes : appel inattendu a 40cdeb", "disasters: unexpected call at 40cdeb"));
    if (call_target_is(0x453a52, 0x415740)) put_call(0x453a52, (void *)w_voice); else bb_logf(TR("voix : appel inattendu a 453a52", "voices: unexpected call at 453a52"));
    if (call_target_is(0x45319e, 0x41e310)) put_call(0x45319e, (void *)w_msg_esi); else bb_logf(TR("messages : appel inattendu a 45319e", "messages: unexpected call at 45319e"));
    if (call_target_is(0x4531a9, 0x415860)) put_call(0x4531a9, (void *)w_snd_esi); else bb_logf(TR("messages : appel inattendu a 4531a9", "messages: unexpected call at 4531a9"));
    if (call_target_is(0x455139, 0x41e310)) put_call(0x455139, (void *)w_msg_esi); else bb_logf(TR("messages : appel inattendu a 455139", "messages: unexpected call at 455139"));
    /* branches qui ne font qu'afficher ou jouer un son (les deux chemins se rejoignent) */
    static const u8 e_a0[] = { 0xa0, 0xf0, 0x43, 0x48, 0x00 }, e_cl[] = { 0x8a, 0x0d, 0xf0, 0x43, 0x48, 0x00 };
    patch_addr(0x4423a0, 1, e_a0, 5, (u32)&g_myp);    /* messages de récolte */
    patch_addr(0x45509d, 1, e_a0, 5, (u32)&g_myp);    /* message d'achat */
    patch_addr(0x4551b3, 1, e_a0, 5, (u32)&g_myp);    /* chiffres flottants */
    patch_addr(0x4534ef, 2, e_cl, 6, (u32)&g_myp);    /* chiffres flottants */
    patch_addr(0x445dba, 2, e_cl, 6, (u32)&g_myp);    /* alerte sonore « ennemi en vue » */
}
static void install_display(void) {
    static const u8 e_moval[] = { 0xa0, 0xf0, 0x43, 0x48, 0x00 };
    static const u32 adv[] = { 0x41cef8, 0x41d162, 0x41d1d3, 0x41d21b, 0x41d2f3, 0x41d337, 0x41d37b, 0x41d49d, 0x41d4e1, 0x41d647 };
    for (u32 i = 0; i < sizeof adv / sizeof adv[0]; i++) patch_addr(adv[i], 1, e_moval, 5, (u32)&g_myp);
    static const u8 e_gold[] = { 0xa1, 0xa8, 0x44, 0x48, 0x00 };          patch_addr(0x40cea2, 1, e_gold, 5, (u32)&g_myblk);
    static const u8 e_advshow[] = { 0x8b, 0x1d, 0xa8, 0x44, 0x48, 0x00 };  patch_addr(0x41a9ef, 2, e_advshow, 6, (u32)&g_myblk);
    static const u8 e_f1[] = { 0x3a, 0x15, 0xf0, 0x43, 0x48, 0x00 };       patch_addr(0x4409cf, 2, e_f1, 6, (u32)&g_myp);
    static const u8 e_f2[] = { 0x3a, 0x0d, 0xf0, 0x43, 0x48, 0x00 };       patch_addr(0x44225c, 2, e_f2, 6, (u32)&g_myp);
    static const u8 e_snd[] = { 0x8a, 0x0d, 0xf0, 0x43, 0x48, 0x00 };      patch_addr(0x433ca9, 2, e_snd, 6, (u32)&g_myp);
}

/* ------------------------------------------------------------ lancement direct */
/* Partie lancée par le lanceur : les vidéos d'introduction (0x40B1A9 « ealogo », 0x40B1D1 « intro »,
 * 0x432DF0 thiscall(vidéo ; nom)) sont passées, puis, dès que le menu principal est affiché
 * (état 0x48426C = 1, menu 0x5CA308 page +6 = 1, 0x484274 = 2), on choisit pour le joueur l'entrée
 * « charger » de l'emplacement de la carte : page 13, ligne +0xA = n° d'emplacement, puis 0x41F810
 * (activation de la ligne choisie, comme un clic). Une seule fois par lancement. */
#define A_VIDEO   0x432df0u
#define A_MENUUPD 0x41e700u
#define A_MENUACT 0x41f810u
#define MENU      0x5ca308u
static int g_auto = 1, g_autodone, g_editor; static u32 g_menu_seen;
static void THISCALL hk_video(void *self, const char *name) {
    if ((g_enabled && g_auto) || g_editor) { bb_logf(TR("lancement direct : video %s passee", "direct launch: video %s skipped"), name ? name : "?"); return; }
    typedef void (THISCALL *v_t)(void *, const char *); ((v_t)A_VIDEO)(self, name);
}
static void THISCALL hk_menu(void *self) {
    typedef void (THISCALL *m_t)(void *); ((m_t)A_MENUUPD)(self);
    if (!(g_enabled || g_editor) || !g_auto || g_autodone) return;
    if (D(0x48426cu) != 1 || !D(MENU) || D(MENU + 6) != 1 || D(0x484274u) != 2) { g_menu_seen = 0; return; }
    u32 now = plat_ms(); if (!g_menu_seen) { g_menu_seen = now; return; }
    if (now - g_menu_seen < 400) return;
    g_autodone = 1;
    int slot = 0; for (const char *q = SLOT; *q; q++) if (*q >= '0' && *q <= '9') slot = slot * 10 + (*q - '0');
    bb_logf(TR("lancement direct : chargement de l'emplacement %d (%s)", "direct launch: loading slot %d (%s)"), slot + 1, SLOT);
    D(MENU + 6) = 13; D(MENU + 0xa) = (u32)slot; if ((i32)D(MENU + 0x16) < slot + 2) D(MENU + 0x16) = (u32)(slot + 2);
    ((m_t)A_MENUACT)((void *)MENU);
}
/* ------------------------------------------------------------ éditeur d'origine */
/* mp_editeur.ini (écrit par Editeur-d-origine.ps1) : le jeu reste en solo, sans réseau ; on lève
 * le drapeau de compilation 0x4842A0 (« CHEAT », jamais écrit par le code), qui autorise F11 :
 * Jeu -> Edit Map -> Edit Script (0x4843E8). Clé slot=savegamN.sav : la carte est chargée directement. */
static int is_sp(char c); static int key_is(const char *a, const char *b);
static char g_ed_name[65];
/* Carte entièrement visible dans l'éditeur. Une case non découverte porte 0x4000 (le décor n'y est pas
 * dessiné, 0x40C9FF) et pas 0x800 ; la grille est relue toutes les 250 ms (appel du voile 0x419063) et
 * tout est découvert. Les cases d'origine sont notées : avant chaque enregistrement (0x4159C0 appelé
 * en 0x414B5A SAVE MISSION, 0x41FF22 sauvegarde, F9), elles redeviennent non découvertes, pour que la
 * carte se joue normalement ; puis tout est de nouveau découvert. */
#define GRIDF 0x559b68u
static u8  ED_DARK[36864 / 8], ED_ADD8[36864 / 8];
static u32 g_ed_steps, g_ed_scan;
static void ed_reveal(int force) {
    u32 now = plat_ms(); if (!force && now - g_ed_scan < 250) return; g_ed_scan = now;
    if (D(0x48426cu) != 2) return;
    u32 st = D(0x4842c4u); if (st < g_ed_steps) { bb_memset(ED_DARK, 0, sizeof ED_DARK); bb_memset(ED_ADD8, 0, sizeof ED_ADD8); } g_ed_steps = st;
    u32 n = 0; for (u32 c = 0; c < 36864; c++) if (D(GRIDF + c * 12) & 0x4000) n++;
    if (!n) return;
    bb_memset(ED_DARK, 0, sizeof ED_DARK); bb_memset(ED_ADD8, 0, sizeof ED_ADD8);   /* nouvelle carte chargée */
    for (u32 c = 0; c < 36864; c++) {
        u32 f = D(GRIDF + c * 12);
        if (!(f & 0x4000)) continue;
        ED_DARK[c >> 3] |= (u8)(1 << (c & 7));
        if (!(f & 0x800)) ED_ADD8[c >> 3] |= (u8)(1 << (c & 7));
        D(GRIDF + c * 12) = (f & ~0x4000u) | 0x800u;
    }
    i32 vx, vy, vw, vh; view_rect(&vx, &vy, &vw, &vh);
    ((dirty_t)A_DIRTY)((void *)REDRAW, vx, vy, vx + vw - 1, vy + vh - 1, 2);
    bb_logf(TR("editeur : %u case(s) non decouverte(s) rendues visibles", "editor: %u undiscovered tile(s) made visible"), n);
}
static void ed_hide(void) {
    for (u32 c = 0; c < 36864; c++) if (ED_DARK[c >> 3] & (1 << (c & 7))) {
        u32 f = D(GRIDF + c * 12) | 0x4000u;
        if (ED_ADD8[c >> 3] & (1 << (c & 7))) f &= ~0x800u;
        D(GRIDF + c * 12) = f;
    }
}
static u32 __cdecl w_save(const char *file, const char *name) {
    typedef u32 (*save_t)(const char *, const char *);
    ed_hide(); u32 r = ((save_t)0x4159c0u)(file, name); ed_reveal(1);
    return r;
}
static void pal_pending(void);
static void THISCALL hk_shroud(void *self) {
    if (g_editor_on) { pal_pending(); ed_reveal(0); }
    typedef void (THISCALL *s_t)(void *); ((s_t)0x429ac0u)(self);
}
/* F9 en éditeur : la carte en cours est écrite par la routine d'enregistrement du jeu (0x4159C0,
 * celle de SAVE MISSION et des sauvegardes : cdecl (fichier, nom)) dans editeur_N.mis. */
static void editor_save(void) {
    if (D(0x48426cu) != 2) { bb_logf(TR("F9 : aucune carte en cours", "F9: no map loaded")); return; }
    char path[340]; int k = 1;
    for (; k < 1000; k++) { bb_fmt(path, sizeof path, "%sediteur_%d.mis", GAMEDIR, k); if (GetFileAttributesA(path) == 0xffffffffu) break; }
    u32 ok = w_save(path, g_ed_name[0] ? g_ed_name : TR("Carte de l'editeur", "Editor map"));
    char m[96]; bb_fmt(m, sizeof m, ok ? TR("Carte enregistree : editeur_%d.mis", "Map saved: editeur_%d.mis") : TR("Echec de l'enregistrement (editeur_%d.mis)", "Saving failed (editeur_%d.mis)"), k);
    bb_logf("F9 : %s", m); game_msg(m);
}
/* ---- palette : poser des objets et des unités en un geste (mode Edit Map) */
#include "palette.h"
#define NPALC ((int)(sizeof PALC / sizeof PALC[0]))
#define EDMODE   0x4843e8u   /* 0 jeu, 1 Edit Map, 2 Edit Script */
#define EDPLAYER 0x4843f0u   /* joueur choisi par P (0-3, 4 = neutre) */
#define CURX 0x4846d0u
#define CURY 0x4846d4u
#define CURZ 0x4846d8u
#define OBJHEAD 0x554f98u
static int g_pc, g_pi[8], g_pal_show = 1, g_pal_dirty = 1; static char g_pal_note[96]; static u32 g_pal_note_t;
typedef struct { u8 t, x, y, p, c; u32 until; u32 pre[24]; int npre; } pend_t;
static pend_t PEND_U[16]; static int g_npend_u;
static const signed char KIT[9][3] = {   /* mission 1, autour du drapeau : type 0 = 98, puis feu, caisse, villageois (métier) */
    { 0, 0, 0 }, { -2, 3, 0 }, { -3, 5, 0 }, { 0, 2, 14 }, { -5, 0, 13 }, { -5, 2, 1 }, { -1, 3, 2 }, { -5, -1, 2 }, { -2, -1, 1 } };
static const u8 KITT[9] = { 98, 143, 144, 103, 103, 103, 103, 103, 103 };
static void pal_note(const char *t) { bb_strcpy(g_pal_note, t, sizeof g_pal_note); g_pal_note_t = plat_ms(); g_pal_dirty = 1; }
static int obj_at(u8 t, u8 x, u8 y, u8 p, u32 *out, int max) {
    int n = 0; u32 o = D(OBJHEAD);
    for (int g = 0; o && g < 6000; g++, o = D(o + 4))
        if (B(o + 0xd4) == t && B(o + 0xd8) == x && B(o + 0xd9) == y && B(o + 0xf7) == p) { if (n < max) out[n] = o; n++; }
    return n;
}
static void pal_create(u8 p, u8 t, i32 x, i32 y, u8 cls) {
    if (x < 1 || y < 1 || x > 190 || y > 190) return;
    if (cls && g_npend_u < 16) {   /* le métier est fixé quand l'objet existe (la création passe par la file de commandes) */
        pend_t *e = &PEND_U[g_npend_u++]; e->t = t; e->x = (u8)x; e->y = (u8)y; e->p = p; e->c = cls; e->until = plat_ms() + 3000;
        e->npre = obj_at(t, (u8)x, (u8)y, p, e->pre, 24);
    }
    typedef void (THISCALL *mk_t)(void *, u32, u32, u32, u32, u32);
    ((mk_t)0x42da90u)((void *)(0x554fbcu + (u32)p * 0xd00u), p, t, (u32)x, (u32)y, D(CURZ));
}
static void pal_pending(void) {
    u32 now = plat_ms();
    for (int i = 0; i < g_npend_u; ) {
        pend_t *e = &PEND_U[i]; u32 l[24]; int n = obj_at(e->t, e->x, e->y, e->p, l, 24), done = 0;
        for (int k = 0; k < n && k < 24 && !done; k++) {
            int old = 0; for (int j = 0; j < e->npre; j++) if (e->pre[j] == l[k]) old = 1;
            if (!old) { typedef void (THISCALL *cl_t)(void *, u32); ((cl_t)0x437f30u)((void *)l[k], e->c); done = 1; }
        }
        if (done || (i32)(now - e->until) > 0) { if (!done) bb_logf(TR("palette : unite introuvable en %u,%u", "palette: unit not found at %u,%u"), e->x, e->y); PEND_U[i] = PEND_U[--g_npend_u]; }
        else i++;
    }
}
static void pal_place(void) {
    const pal_item *it = &PALC[g_pc].it[g_pi[g_pc]];
    u8 p = B(EDPLAYER); if (p > 4) p = 0;
    i32 x = (i32)D(CURX), y = (i32)D(CURY);
    char m[96];
    if (it->t == 255) {
        for (int k = 0; k < 9; k++) pal_create(p, KITT[k], x + KIT[k][0], y + KIT[k][1], (u8)KIT[k][2]);
        bb_fmt(m, sizeof m, TR("Camp de depart pose pour %s%d en %d,%d", "Starting camp placed for %s%d at %d,%d"), p == 4 ? TR("le neutre ", "neutral ") : TR("le joueur ", "player "), p == 4 ? 0 : p + 1, x, y);
        if (p == 4) bb_fmt(m, sizeof m, TR("Camp de depart pose pour le neutre en %d,%d", "Starting camp placed for neutral at %d,%d"), x, y);
    } else {
        pal_create(p, it->t, x, y, it->c);
        if (p == 4) bb_fmt(m, sizeof m, TR("%s pose(e) (neutre) en %d,%d", "%s placed (neutral) at %d,%d"), TR(it->n, it->e), x, y);
        else bb_fmt(m, sizeof m, TR("%s pose(e) (joueur %d) en %d,%d", "%s placed (player %d) at %d,%d"), TR(it->n, it->e), p + 1, x, y);
    }
    pal_note(m);
}
static int pal_input(u32 msg, u32 wp, long lp) {
    if (B(EDMODE) != 1 || D(0x48426cu) != 2) return 0;
    int k = PALC[g_pc].k;
    if (msg == 0x20a) { int d = (short)(wp >> 16) > 0 ? -1 : 1; g_pi[g_pc] = (g_pi[g_pc] + d + k) % k; g_pal_dirty = 1; return 1; }   /* molette */
    if (msg == 0x207) { pal_place(); return 1; }                                                                                 /* clic du milieu */
    if (msg != 0x100) return 0;
    switch (wp) {
    case 0x21: g_pi[g_pc] = (g_pi[g_pc] + k - 1) % k; g_pal_dirty = 1; return 1;   /* Page précédente */
    case 0x22: g_pi[g_pc] = (g_pi[g_pc] + 1) % k; g_pal_dirty = 1; return 1;       /* Page suivante */
    case 0x51: g_pc = (g_pc + 1) % NPALC; g_pal_dirty = 1; return 1;               /* Q : catégorie suivante */
    case 0x57: g_pc = (g_pc + NPALC - 1) % NPALC; g_pal_dirty = 1; return 1;       /* W : catégorie précédente */
    case 0x58: pal_place(); return 1;                                             /* X : poser */
    case 0x59: g_pal_show = !g_pal_show; g_pal_dirty = 1; return 1;               /* Y : afficher / cacher */
    }
    return 0;
}
static void pal_text(const char *t, i32 x, i32 y) { ((text_t)A_TEXT)((void *)FONT_MSG, t, (u32)x, (u32)y, 0); }
static void pal_draw(void) {
    if (!g_editor_on || D(0x48426cu) != 2) return;
    static int was; int on = B(EDMODE) == 1;
    i32 W = (i32)D(SCR_W), H = (i32)D(SCR_H); if (W < 320 || W > 8000) W = 640; if (H < 200 || H > 5000) H = 480;
    i32 x0 = W - 300, y0 = 56, h = 16 * 17;
    if (g_pal_dirty || on != was) {   /* faire effacer l'ancien texte : le décor y sera redessiné */
        ((dirty_t)A_DIRTY)((void *)REDRAW, x0 - 4, y0 - 2, W - 1, y0 + h + 2, 2);
        ((dirty_t)A_DIRTY)((void *)REDRAW, 8, H - 30, W - 310, H - 8, 2);
        g_pal_dirty = 0; was = on;
    }
    if (!on) return;
    u32 now = plat_ms();
    if (g_pal_note[0] && now - g_pal_note_t < 5000) pal_text(g_pal_note, 12, H - 26);
    else if (g_pal_note[0]) { g_pal_note[0] = 0; g_pal_dirty = 1; }
    if (!g_pal_show) { pal_text("Palette : touche Y", x0, y0); return; }
    char t[120]; u8 p = B(EDPLAYER);
    if (p == 4) bb_fmt(t, sizeof t, TR("PALETTE - neutre (P : changer)", "PALETTE - neutral (P: change)")); else bb_fmt(t, sizeof t, TR("PALETTE - joueur %d (P : changer)", "PALETTE - player %d (P: change)"), p + 1);
    pal_text(t, x0, y0);
    bb_fmt(t, sizeof t, "Q/W  %s  (%d/%d)", TR(PALC[g_pc].n, PALC[g_pc].e), g_pc + 1, NPALC); pal_text(t, x0, y0 + 18);
    int k = PALC[g_pc].k, cur = g_pi[g_pc], first = cur - 5; if (first > k - 11) first = k - 11; if (first < 0) first = 0;
    for (int i = 0; i < 11 && first + i < k; i++) {
        bb_fmt(t, sizeof t, "%s %s", first + i == cur ? ">" : "  ", TR(PALC[g_pc].it[first + i].n, PALC[g_pc].it[first + i].e));
        pal_text(t, x0, y0 + 40 + 16 * i);
    }
    pal_text(TR("molette : choisir    X / clic milieu : poser", "wheel: choose    X / middle click: place"), x0, y0 + 40 + 16 * 11 + 6);
    pal_text("Y : cacher    F9 : enregistrer", x0, y0 + 40 + 16 * 12 + 6);
}
static void editor_start(void) {
    char path[320]; bb_fmt(path, sizeof path, "%smp_editeur.ini", GAMEDIR);
    u8 *t; u32 n; if (plat_read_file(path, &t, &n)) return;
    char logp[320]; bb_fmt(logp, sizeof logp, "%smp_editeur_log.txt", GAMEDIR);
    plat_init_win(logp);
    bb_logf(TR("bbnet release %d : editeur d'origine", "bbnet release %d: original editor"), BB_RELEASE);
    SLOT[0] = 0; g_auto = 0;
    char *p = (char *)t, *end = p + n;
    while (p < end) {
        char *ln = p; while (p < end && *p != '\n') p++; if (p < end) *p++ = 0;
        while (is_sp(*ln)) ln++;
        char *eq = ln; while (*eq && *eq != '=') eq++; if (!*eq) continue;
        *eq = 0; char *v = eq + 1; int L = bb_strlen(v); while (L && is_sp(v[L - 1])) v[--L] = 0;
        if (key_is(ln, "slot") && *v) { bb_strcpy(SLOT, v, sizeof SLOT); g_auto = 1; }
        else if (key_is(ln, "lang")) bb_lang_en = !key_is(v, "fr");
    }
    static const u8 e_flag[] = { 0x00, 0x00, 0x00, 0x00 };
    if (!code_is(0x4842a0, e_flag, 4) || !call_target_is(0x40b2c7, A_MENUUPD)) { bb_logf(TR("version de BEASTS.EXE non reconnue : editeur non active", "BEASTS.EXE version not recognized: editor not enabled")); return; }
    D(0x4842a0u) = 1;
    g_editor = 1;
    release_ctrl();
    if (g_auto) {   /* nom de la carte (en-tête du fichier de l'emplacement) */
        char sp[340]; bb_fmt(sp, sizeof sp, "%s%s", GAMEDIR, SLOT); u8 *h; u32 hn;
        if (!plat_read_file(sp, &h, &hn) && hn >= 72) { bb_memcpy(g_ed_name, h + 8, 64); g_ed_name[64] = 0; }
    }
    if (install_wndproc()) g_editor_on = 1;
    if (call_target_is(S_SACT, A_DISP)) { put_call(S_SACT, (void *)hk_sact); g_editor_on = 1; } else bb_logf(TR("editeur : appel des scripts introuvable", "editor: script call not found"));
    if (g_editor_on && call_target_is(0x419063, 0x429ac0) && call_target_is(0x414b5a, 0x4159c0) && call_target_is(0x41ff22, 0x4159c0)) {
        put_call(0x419063, (void *)hk_shroud); put_call(0x414b5a, (void *)w_save); put_call(0x41ff22, (void *)w_save);
    } else bb_logf(TR("editeur : carte visible non activee (appels inattendus)", "editor: visible map not enabled (unexpected calls)"));
    if (call_target_is(0x40bfd6, A_TEXT)) put_call(0x40bfd6, (void *)hk_fpsdraw); else bb_logf(TR("editeur : palette non affichable (40bfd6)", "editor: palette cannot be shown (40bfd6)"));
    if (call_target_is(0x40b1a9, A_VIDEO)) put_call(0x40b1a9, (void *)hk_video);
    if (call_target_is(0x40b1d1, A_VIDEO)) put_call(0x40b1d1, (void *)hk_video);
    if (g_auto) put_call(0x40b2c7, (void *)hk_menu);
    bb_logf(TR("editeur active (F11, F9 = enregistrer)%s%s", "editor enabled (F11, F9 = save)%s%s"), g_auto ? TR(", carte : ", ", map: ") : "", g_auto ? SLOT : "");
}
static int install_hooks(void) {
    static const u8 e_send[]  = { 0x56, 0x8b, 0x41, 0x0c, 0x8b, 0xf1 };
    static const u8 e_ready[] = { 0xb8, 0x01, 0x00, 0x00, 0x00, 0xc3 };
    static const u8 e_rand[]  = { 0x55, 0x8b, 0xec, 0x53, 0x56, 0x57, 0xa1, 0xa4, 0xcb, 0x48, 0x00 };
    static const u8 e_srand[] = { 0x55, 0x8b, 0xec, 0x53, 0x56, 0x57, 0x8b, 0x45, 0x08, 0xa3, 0xa4, 0xcb, 0x48, 0x00 };
    if (!code_is(A_SEND, e_send, 6))  { bb_logf(TR("code inattendu a 0x4012b0", "unexpected code at 0x4012b0")); return 0; }
    if (!code_is(A_READY, e_ready, 6)) { bb_logf(TR("code inattendu a 0x4012e0", "unexpected code at 0x4012e0")); return 0; }
    if (!code_is(A_RAND, e_rand, 11)) { bb_logf(TR("code inattendu a 0x46be20", "unexpected code at 0x46be20")); return 0; }
    if (!code_is(A_SRAND, e_srand, 14)) { bb_logf(TR("code inattendu a 0x46be00", "unexpected code at 0x46be00")); return 0; }
    if (!call_target_is(S_TICK, A_TICK) || !call_target_is(S_EXEC, A_EXEC) || !call_target_is(S_OBJ, A_OBJUPD) ||
        !call_target_is(S_DISP, A_DISP) || !call_target_is(S_INIT, A_INIT)) { bb_logf(TR("appels inattendus dans la boucle", "unexpected calls in the loop")); return 0; }
    if (call_target_is(S_FPSLINE, A_SPRINTF) && D(S_FPSLINE - 4) == 0x6ad200u) put_call(S_FPSLINE, (void *)hk_fpsline);
    else bb_logf(TR("ligne d'etat introuvable : pas d'affichage du ping", "status line not found: no ping display"));
    install_teams();
    install_display();
    install_voices();
    install_stats();
    install_chat();
    install_fow();
    install_clock();
    if (call_target_is(0x40b1a9, A_VIDEO)) put_call(0x40b1a9, (void *)hk_video);
    if (call_target_is(0x40b1d1, A_VIDEO)) put_call(0x40b1d1, (void *)hk_video);
    if (call_target_is(0x40b2c7, A_MENUUPD)) put_call(0x40b2c7, (void *)hk_menu); else bb_logf(TR("lancement direct : appel inattendu a 40b2c7", "direct launch: unexpected call at 40b2c7"));
    put_jmp(A_SEND, (void *)hk_send);
    put_jmp(A_READY, (void *)hk_ready);
    put_jmp(A_RAND, (void *)hk_rand);
    put_jmp(A_SRAND, (void *)hk_srand);
    put_call(S_TICK, (void *)w_tick);
    put_call(S_EXEC, (void *)w_exec);
    put_call(S_OBJ, (void *)w_obj);
    put_call(S_DISP, (void *)w_disp);
    put_call(S_INIT, (void *)w_init);
    if (call_target_is(S_DEL, A_DEL)) put_call(S_DEL, (void *)w_del); else bb_logf(TR("appel 0x4347e0 introuvable", "call 0x4347e0 not found"));
    if (call_target_is(S_SACT, A_DISP)) put_call(S_SACT, (void *)hk_sact); else bb_logf(TR("appel 0x4013d0 des scripts introuvable", "call 0x4013d0 of the scripts not found"));
    if (call_target_is(S_BUILD, A_BUILD)) put_call(S_BUILD, (void *)hk_build); else bb_logf(TR("appel 0x42e4e0 (construction) introuvable", "call 0x42e4e0 (building) not found"));
    return 1;
}

/* ------------------------------------------------------------ session */
static int is_sp(char c) { return c == ' ' || c == '\t' || c == '\r' || c == '\n'; }
static int to_int(const char *s) { int v = 0; while (*s >= '0' && *s <= '9') v = v * 10 + (*s++ - '0'); return v; }
static int key_is(const char *a, const char *b) { while (*b) if (lower(*a++) != *b++) return 0; return *a == 0; }

static int load_session(void) {
    char path[320]; bb_fmt(path, sizeof path, "%smp_session.ini", GAMEDIR);
    u8 *t; u32 n; if (plat_read_file(path, &t, &n)) return 0;
    bb_memset(&CFG, 0, sizeof CFG);
    CFG.port = 47621; CFG.delay = 4; CFG.disease = -1; CFG.fow = 1; CFG.ai_level = 2; for (int i = 0; i < 4; i++) CFG.team[i] = (u8)i; CFG.nseats = 2; bb_strcpy(SLOT, "savegam9.sav", sizeof SLOT); bb_strcpy(CFG.name, TR("Joueur", "Player"), 32);
    for (int s = 0; s < BB_MAXS; s++) CFG.seat_player[s] = (u8)s;
    char mapfile[300] = { 0 };
    char *p = (char *)t, *end = p + n;
    while (p < end) {
        char *ln = p; while (p < end && *p != '\n') p++; if (p < end) *p++ = 0;
        while (is_sp(*ln)) ln++;
        char *eq = ln; while (*eq && *eq != '=') eq++; if (!*eq) continue;
        *eq = 0; char *v = eq + 1; int L = bb_strlen(v); while (L && is_sp(v[L - 1])) v[--L] = 0;
        char *k = ln; L = bb_strlen(k); while (L && is_sp(k[L - 1])) k[--L] = 0;
        if (key_is(k, "role")) CFG.is_host = key_is(v, "host");
        else if (key_is(k, "lang")) bb_lang_en = !key_is(v, "fr");
        else if (key_is(k, "host")) bb_strcpy(CFG.addr, v, 64);
        else if (key_is(k, "port")) CFG.port = (u16)to_int(v);
        else if (key_is(k, "name")) bb_strcpy(CFG.name, v, 32);
        else if (key_is(k, "seats")) CFG.nseats = to_int(v);
        else if (key_is(k, "delay")) CFG.delay = to_int(v);
        else if (key_is(k, "diag")) g_diag = to_int(v);
        else if (key_is(k, "mode")) CFG.mode = key_is(v, "coop") ? MODE_COOP : key_is(v, "equipes") ? MODE_TEAMS : MODE_VERSUS;
        else if (key_is(k, "teams")) { int i = 0; for (char *q = v; *q && i < 4; ) { CFG.team[i++] = (u8)(to_int(q) & 3); while (*q && *q != ',') q++; if (*q) q++; } }
        else if (key_is(k, "villages")) { int i = 0; for (char *q = v; *q && i < 4; q++) { if (*q == ',' || is_sp(*q)) continue; CFG.occ[i++] = (u8)(lower(*q) == 'a' ? OCC_ABSENT : lower(*q) == 'o' ? OCC_AI : OCC_HUMAN); } }
        else if (key_is(k, "ai")) CFG.ai_level = to_int(v) > 3 ? 3 : to_int(v);
        else if (key_is(k, "players")) { int s = 0; for (char *q = v; *q && s < BB_MAXS; ) { CFG.seat_player[s++] = (u8)to_int(q); while (*q && *q != ',') q++; if (*q) q++; } }
        else if (key_is(k, "map")) bb_strcpy(mapfile, v, sizeof mapfile);
        else if (key_is(k, "mapcrc")) { u32 c = 0; for (char *q = v; *q; q++) { int d = (*q >= '0' && *q <= '9') ? *q - '0' : (lower(*q) >= 'a' && lower(*q) <= 'f') ? lower(*q) - 'a' + 10 : -1; if (d < 0) break; c = c * 16 + (u32)d; } CFG.mapcrc = c; }
        else if (key_is(k, "slot")) bb_strcpy(SLOT, v, sizeof SLOT);
        else if (key_is(k, "fow")) CFG.fow = to_int(v) ? 1 : 0;
        else if (key_is(k, "auto")) g_auto = to_int(v) ? 1 : 0;
        else if (key_is(k, "gold")) CFG.gold = (*v >= '0' && *v <= '9') ? to_int(v) : 0;
        else if (key_is(k, "tech")) CFG.tech = (*v >= '1' && *v <= '5') ? to_int(v) : 0;
        else if (key_is(k, "disease")) CFG.disease = (*v >= '0' && *v <= '9') ? (to_int(v) > 100 ? 100 : to_int(v)) : -1;
        else if (key_is(k, "dump")) { g_dump = 1; bb_fmt(g_dumpf, sizeof g_dumpf, "%smodeles_objets.bin", GAMEDIR); }
    }
    if (g_dump) { bb_logf(TR("mode extraction des modeles d'objets", "object template extraction mode")); return 1; }
    if (CFG.is_host) {
        if (plat_read_file(mapfile, &CFG.map, &CFG.maplen)) { bb_logf(TR("carte introuvable : %s", "map not found: %s"), mapfile); return 0; }
        CFG.mapcrc = bb_crc32(CFG.map, CFG.maplen);
        if (CFG.maplen > 72) { bb_memcpy(CFG.mapname, CFG.map + 8, 63); CFG.mapname[63] = 0; }
    }
    bb_logf("session : %s, %s:%u, nom %s, sieges %d, mode %d, delai %d, crc %x, emplacement %s",
            CFG.is_host ? TR("hote", "host") : "client", CFG.addr, (u32)CFG.port, CFG.name, CFG.nseats, CFG.mode, CFG.delay, CFG.mapcrc, SLOT);
    return 1;
}

/* ------------------------------------------------------------ DirectSound (relais) */
typedef long (WINAPI *dsc_t)(void *, void *, void *);
static dsc_t real_dsc;
long WINAPI DirectSoundCreate(void *guid, void *pp, void *outer) {
    if (!real_dsc) {
        char p[300]; unsigned n = (unsigned)GetSystemDirectoryA(p, 260);
        bb_strcpy(p + n, "\\dsound.dll", 300 - (int)n);
        HMODULE h = LoadLibraryA(p);
        if (h) real_dsc = (dsc_t)GetProcAddress(h, "DirectSoundCreate");
        /* Wine : avec WINEDLLOVERRIDES="dsound=n,b", le chargeur peut rendre ce module-ci au lieu du dsound
         * du système ; s'appeler soi-même bouclerait sans fin : le jeu tourne alors sans son. */
        if ((void *)real_dsc == (void *)DirectSoundCreate) {
            real_dsc = 0;
            bb_logf(TR("son : le dsound du systeme est introuvable (Wine ?), jeu sans son", "sound: system dsound not found (Wine?), game without sound"));
        }
    }
    return real_dsc ? real_dsc(guid, pp, outer) : (long)0x88780078; /* DSERR_NODRIVER */
}

/* plantage : noter où, et l'état du réseau, avant que Windows ferme le jeu */
static long WINAPI on_crash(void *ep) {
    u32 *rec = *(u32 **)ep;                 /* EXCEPTION_RECORD : code, drapeaux, suivant, adresse */
    char st[200]; core_status(st, sizeof st);
    bb_logf(TR("PLANTAGE du jeu : code %x a l'adresse %x (ctx %d, actif %d)", "GAME CRASH: code %x at address %x (ctx %d, active %d)"), rec[0], rec[3], g_ctx, g_active);
    bb_logf("  etat : %s", st);
    return 0;                               /* EXCEPTION_CONTINUE_SEARCH */
}

BOOL WINAPI DllMain(HINSTANCE inst, DWORD reason, void *res) {
    (void)res;
    if (reason != 1) return 1;
    DisableThreadLibraryCalls(inst);
    char exe[300]; DWORD n = GetModuleFileNameA(0, exe, 300);
    while (n && exe[n - 1] != '\\' && exe[n - 1] != '/') n--;
    exe[n] = 0; bb_strcpy(GAMEDIR, exe, sizeof GAMEDIR);
    char sess[320]; bb_fmt(sess, sizeof sess, "%smp_session.ini", GAMEDIR);
    HANDLE h = CreateFileA(sess, 0x80000000, 1, 0, 3, 0x80, 0);
    if (h == INVALID_HANDLE_VALUE) { editor_start(); return 1; }   /* pas de session réseau : éditeur d'origine, ou simple relais DirectSound */
    CloseHandle(h);
    char logp[320]; bb_fmt(logp, sizeof logp, "%smp_log.txt", GAMEDIR);
    plat_init_win(logp);
    bb_logf(TR("bbnet release %d (protocole %d) charge", "bbnet release %d (protocol %d) loaded"), BB_RELEASE, BB_VERSION);
    SetUnhandledExceptionFilter((void *)on_crash);
    if (!load_session()) { g_failed_reason = 1; return 1; }
    if (!install_hooks()) { MessageBoxA(0, TR("Cette version de BEASTS.EXE n'est pas reconnue : multijoueur desactive.", "This version of BEASTS.EXE is not recognized: multiplayer disabled."), TR("Beasts & Bumpkins - reseau", "Beasts & Bumpkins - network"), 0x30); return 1; }
    if (g_dump) return 1;                               /* extraction seule : pas de réseau, le jeu reste en solo */
    g_enabled = 1;
    core_start(&CFG);
    return 1;
}
