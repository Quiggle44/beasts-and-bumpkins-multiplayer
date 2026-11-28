/* bbnet - lockstep multijoueur pour Beasts & Bumpkins
 * Cœur portable : protocole, hôte-relais, anneau de tours, empreintes.
 * Compile en C freestanding (Windows, sans CRT) ou avec la libc (tests Linux). */
#ifndef BBNET_CORE_H
#define BBNET_CORE_H

typedef unsigned char  u8;
typedef unsigned short u16;
typedef unsigned int   u32;
typedef int            i32;

#define BB_MAXS    4      /* sièges humains */
#define BB_MSGMAX  256    /* taille max d'une commande du jeu */
#define BB_RING    512    /* tours gardés en mémoire */
#define BB_MAGIC   0x504D4242u /* 'BBMP' */
#define BB_VERSION 31   /* protocol version, checked when a player connects */
#define BB_RELEASE 1     /* public release number, shown in the game */

enum { MODE_VERSUS = 0, MODE_COOP = 1, MODE_TEAMS = 2 };
enum { OCC_HUMAN = 0, OCC_AI = 1, OCC_ABSENT = 2 };   /* occupant de chaque village (joueurs 1 à 4 de la carte) */
enum { F_HELLO = 1, F_WELCOME = 2, F_MAP = 3, F_CMD = 4, F_BUNDLE = 5, F_NOTICE = 6, F_DESYNC = 7, F_REJECT = 8, F_PING = 9, F_PONG = 10, F_PINGS = 11, F_NAMES = 12, F_CHAT = 13, F_WAIT = 14 };
#define BB_GONE    0xffff  /* longueur d'une commande dans un paquet : ce siège a quitté la partie */
#define BB_SILENCE 20000   /* ms sans aucune trame : connexion perdue */
#define BB_STALL   60000   /* ms sans commande alors que la partie l'attend : joueur bloqué */
#define BB_AWAY_WAIT 60000 /* joueur déconnecté : la partie l'attend (pause) */
#define BB_AWAY_KEEP 120000 /* ... puis continue sans lui ; sa place reste gardée jusque-là */
enum { SEAT_FREE = 0, SEAT_ON = 1, SEAT_GONE = 2, SEAT_AWAY = 3, SEAT_BACK = 4 };  /* BACK : revenu, rattrape la partie */
#define BB_NOPING 0xffff

typedef struct {
    int  is_host;
    char addr[64];
    u16  port;
    char name[32];
    /* fixés par l'hôte (copiés chez le client à la réception de WELCOME) */
    int  nseats;
    u8   seat_player[BB_MAXS];
    int  delay;
    int  mode;
    u32  mapcrc;
    char mapname[64];
    int  fow;           /* brouillard « non surveillé » : 1 activé (choix de l'hôte) */
    int  disease;       /* maladies en % imposées par l'hôte (0 à 100), -1 = réglage de la carte */
    u8   team[4];       /* mode équipes : équipe de chaque village (0 à 3) */
    u8   occ[4];        /* OCC_HUMAN / OCC_AI / OCC_ABSENT (villages sans joueur humain) */
    int  ai_level;      /* adversaires ordinateur : 0 passif, 1 facile, 2 normal, 3 difficile */
    int  gold;          /* or de départ de chaque village (0 = celui de la carte) */
    int  tech;          /* niveau de technologie 1 à 5 (0 = celui de la carte) */
    int  silence_ms, stall_ms; /* délais (0 = BB_SILENCE / BB_STALL) ; réglables pour les tests */
    int  away_wait_ms, away_keep_ms; /* 0 = BB_AWAY_WAIT / BB_AWAY_KEEP */
    /* hôte : fichier carte à distribuer */
    u8  *map;
    u32  maplen;
} bb_cfg;

/* ---- plate-forme (implémentée par plat_win.c ou plat_posix.c) ---- */
int   plat_net_init(void);
int   plat_listen(u16 port);
int   plat_accept(int ls);
int   plat_connect(const char *host, u16 port);
int   plat_send(int s, const void *p, int n);        /* envoie tout, 0 = ok */
int   plat_recv(int s, void *p, int n);              /* <=0 : fermé */
int   plat_select(const int *socks, int n, int ms, int *rd); /* rd[i]=1 si lisible */
void  plat_close(int s);
void  plat_thread(void (*fn)(void *), void *arg);
void  plat_lock(void);
void  plat_unlock(void);
void  plat_sleep(int ms);
u32   plat_ms(void);
u32   plat_hr(void);                 /* horloge fine (unités libres, 32 bits bas) */
u32   plat_hr_tenth_ms(u32 diff);    /* écart d'horloge fine -> dixièmes de ms */
void  plat_log(const char *line);
void *plat_alloc(u32 n);
void  plat_free(void *p);

/* ---- utilitaires ---- */
void  bb_memcpy(void *d, const void *s, u32 n);
void  bb_memset(void *d, int v, u32 n);
int   bb_strlen(const char *s);
void  bb_strcpy(char *d, const char *s, int max);
#ifndef va_start
typedef __builtin_va_list va_list;
#define va_start(v, l) __builtin_va_start(v, l)
#define va_end(v)      __builtin_va_end(v)
#define va_arg(v, t)   __builtin_va_arg(v, t)
/* Langue des messages : 1 = anglais (par défaut), 0 = français (lang=fr dans mp_session.ini / mp_editeur.ini). */
extern int bb_lang_en;
#define TR(fr, en) (bb_lang_en ? (en) : (fr))

#endif
int   vfmt_pub(char *out, int max, const char *f, va_list ap);
int   bb_fmt(char *out, int max, const char *fmt, ...);
void  bb_logf(const char *fmt, ...);
u32   bb_crc32(const u8 *p, u32 n);
u32   bb_fnv(u32 h, const void *p, u32 n);

/* ---- API du cœur (appelée par la couche jeu, sur le fil du jeu) ---- */
void  core_start(bb_cfg *cfg);                 /* lance le fil réseau */
int   core_welcomed(void);                     /* siège connu ? */
int   core_my_seat(void);
const bb_cfg *core_cfg(void);
void  core_game_start(void);                   /* 1er envoi d'une partie */
void  core_send(const u8 *msg, int len, u32 hash); /* envoi n°k -> tour k+delay */
int   core_ready(u8 msgs[BB_MAXS][BB_MSGMAX], u16 lens[BB_MAXS], int *n, u8 *gone); /* 1 si le tour suivant est complet (sans le consommer) ; gone = sièges partis */
void  core_done(void);                         /* le tour présenté par core_ready a été exécuté */
int   core_failed(char *out, int max);         /* client : refusé ou déconnecté (raison) */
int   core_solo(void);                         /* client : l'hôte est parti, la partie continue sur ce PC seul */
int   core_wait_info(u8 *mask, u32 *waited_s, u32 *left_s); /* 1 si la partie attend des sièges (masque, durée, avant exclusion) */
int   core_notice(char *out, int max);         /* 1 si un message est à afficher */
u32   core_exec_turn(void);
int   core_desynced(void);
void  core_status(char *out, int max);
void  core_chat_send(const char *text);       /* message texte à tous les joueurs */
int   core_chat_poll(int *seat, char *out, int max); /* 1 si un message est arrivé (siège de l'auteur) */
void  core_seat_name(int s, char *out, int max);  /* nom du joueur d'un siège (diffusé par l'hôte) */
int   core_backlog(u32 *exec, u32 *have);        /* tours reçus et pas encore exécutés (rattrapage) */
int   core_reconnecting(u32 *secs);                /* client : connexion perdue, reconnexion en cours (durée) */
void  core_debug_drop(void);                   /* tests : coupe la connexion à l'hôte */
int   core_pings(u16 ms[BB_MAXS]);            /* ping de chaque siège vers l'hôte (ms, BB_NOPING inconnu) ; renvoie nb sièges */         /* état lisible pour le journal */

#endif
