/* Faux jeu pour tester le cœur : chaque processus est un PC.
 * Le « jeu » exécute les commandes de chaque siège dans l'ordre du paquet, fait évoluer un
 * état déterministe, puis envoie une commande aléatoire (générateur propre à chaque PC). */
#include "core.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
void plat_set_log(const char *p);
int main(int argc, char **argv) {
    /* test_game host|client port nseats turns [desync_turn] [quit_turn] */
    bb_cfg c; memset(&c, 0, sizeof c);
    c.is_host = !strcmp(argv[1], "host"); strcpy(c.addr, "127.0.0.1"); c.port = (u16)atoi(argv[2]);
    c.nseats = atoi(argv[3]); int turns = atoi(argv[4]);
    int desync_at = argc > 5 ? atoi(argv[5]) : -1, quit_at = argc > 6 ? atoi(argv[6]) : -1;
    c.delay = getenv("DELAY") ? atoi(getenv("DELAY")) : 3; c.mode = MODE_VERSUS; for (int s = 0; s < 4; s++) c.seat_player[s] = (u8)s;
    c.mapcrc = 0xC0FFEE; c.silence_ms = getenv("SILENCE") ? atoi(getenv("SILENCE")) : 0; c.stall_ms = getenv("STALL") ? atoi(getenv("STALL")) : 0;
    c.away_wait_ms = getenv("AWAY_WAIT") ? atoi(getenv("AWAY_WAIT")) : 0; c.away_keep_ms = getenv("AWAY_KEEP") ? atoi(getenv("AWAY_KEEP")) : 0;
    strcpy(c.name, argv[1]); if (getenv("NAME")) strcpy(c.name, getenv("NAME"));
    c.gold = getenv("GOLD") ? atoi(getenv("GOLD")) : 0; c.tech = getenv("TECH") ? atoi(getenv("TECH")) : 0;
    char lp[64]; snprintf(lp, sizeof lp, "/tmp/bbt_%s_%d.log", argv[1], (int)getpid()); plat_set_log(lp);
    if (getenv("HOST_LATE") && c.is_host) usleep(atoi(getenv("HOST_LATE")) * 1000);  /* l'hôte tarde (pare-feu) */
    core_start(&c);
    if (!getenv("START_EARLY")) { int w = 0; char why[96];
        while (!core_welcomed()) { if (core_failed(why, sizeof why)) { fprintf(stderr, "[%s] REFUSE : %s\n", argv[1], why); printf("%s refuse : %s\n", argv[1], why); return 3; }
                                   if (++w > 20000) { fprintf(stderr, "[%s] pas d'hote\n", argv[1]); return 4; } usleep(1000); } }
    int me = core_my_seat();
    srand(1234 + me * 777 + getpid());
    u32 state = 2166136261u; int sent_total = 0;
    if (getenv("SHOWCFG")) fprintf(stderr, "[%s] or %d, technologie %d\n", argv[1], core_cfg()->gold, core_cfg()->tech);
    core_game_start();
    u8 m[BB_MAXS][BB_MSGMAX]; u16 L[BB_MAXS]; int n;
    /* envoi n°0 (comme le jeu au démarrage) */
    u8 cmd[64]; int cl = 6; memset(cmd, 0, sizeof cmd);
    core_send(cmd, cl, state);
    unsigned long waited = 0;
    for (u32 t = 0; t < (u32)turns; ) {
        char note[96]; while (core_notice(note, sizeof note)) fprintf(stderr, "[%s siege %d] %s\n", argv[1], me, note);
        u8 gone = 0; static u8 seen;
        if (!core_ready(m, L, &n, &gone)) { { static unsigned long lw; u8 wm; u32 ws, wl; if (core_wait_info(&wm, &ws, &wl) && ++lw % 2000 == 0) fprintf(stderr, "[%s] attente %x %us reste %us\n", argv[1], wm, ws, wl); } usleep(500); if (++waited > (getenv("WAITMAX") ? atoi(getenv("WAITMAX")) : 40000)) { fprintf(stderr, "[%s] BLOQUE au tour %u\n", argv[1], t); return 2; } continue; }
        waited = 0;
        if (gone != seen) { fprintf(stderr, "[%s siege %d] tour %u : partis %x%s\n", argv[1], me, t, gone, core_solo() ? " (seul)" : ""); seen = gone; }
        /* comme BEASTS.EXE (0x40B572) : « prêt » est demandé à chaque image, mais le tour n'est exécuté
         * que si son créneau de temps est arrivé ; sinon on redemandera à l'image suivante */
        if (rand() % 4 == 0) { usleep(200); continue; }
        core_done();
        if (t == 0) me = core_my_seat();                     /* siège connu une fois accueilli */
        for (int s = 0; s < n; s++) { state = bb_fnv(state, &s, 4); state = bb_fnv(state, m[s], L[s]); }   /* « exécuter » */
        if ((int)t == desync_at) state ^= 0x1234;                                                         /* corruption volontaire */
        if (getenv("FREEZE_AT") && (int)t == atoi(getenv("FREEZE_AT")) && me == 1) { fprintf(stderr, "[%s siege %d] jeu fige au tour %u\n", argv[1], me, t); for (;;) sleep(10); }
        if (getenv("KICK_AT") && (int)t == atoi(getenv("KICK_AT")) && c.is_host) core_chat_send("/Exclure 2");
        if (getenv("BLIP_AT") && (int)t == atoi(getenv("BLIP_AT")) && !c.is_host) { fprintf(stderr, "[%s siege %d] coupure reseau au tour %u\n", argv[1], me, t); core_debug_drop(); }
        { u32 ex, hv; int bl = core_backlog(&ex, &hv); static int caught; if (bl > 20) caught = 0; else if (!caught && t > 50) { caught = 1; }
          if (getenv("PACE") && bl < 10) usleep(atoi(getenv("PACE"))); }
        if ((int)t == quit_at) { fprintf(stderr, "[%s siege %d] quitte au tour %u\n", argv[1], me, t); _exit(0); }
        /* commande aléatoire du joueur (type, taille, joueur) */
        int len = 6 + rand() % 40; cmd[0] = (u8)(1 + rand() % 25); cmd[1] = 0; cmd[2] = (u8)len; cmd[3] = 0; cmd[4] = (u8)me;
        for (int i = 5; i < len; i++) cmd[i] = (u8)rand();
        if (rand() % 3 == 0) { len = 6; memset(cmd, 0, 6); }                                              /* souvent rien */
        core_send(cmd, len, state); sent_total++;
        if (rand() % 50 == 0) usleep(rand() % 20000);                                                    /* PC inégaux */
        t++;
    }
    { u16 pg[BB_MAXS]; int np = core_pings(pg); fprintf(stderr, "[%s] pings :", argv[1]); for (int s = 0; s < np; s++) fprintf(stderr, " %d", pg[s]); fprintf(stderr, "\n"); }
    printf("%s siege %d : etat final %08x apres %d tours, desync=%d\n", argv[1], me, state, turns, core_desynced());
    fflush(stdout);
    usleep(getenv("END_WAIT") ? atoi(getenv("END_WAIT")) * 1000 : 300000);
    return 0;
}
