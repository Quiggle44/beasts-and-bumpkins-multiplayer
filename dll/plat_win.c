/* Couche plate-forme Windows (sans bibliothèque C). */
#include "core.h"
#include "win32.h"

void *memcpy(void *d, const void *s, unsigned n) { bb_memcpy(d, s, n); return d; }
void *memset(void *d, int v, unsigned n) { bb_memset(d, v, n); return d; }

static u8   CS[64];              /* CRITICAL_SECTION (24 o en 32 bits) */
static int  cs_init;
static char LOGPATH[300];

void plat_init_win(const char *logpath) {
    if (!cs_init) { InitializeCriticalSection(CS); cs_init = 1; }
    bb_strcpy(LOGPATH, logpath, sizeof LOGPATH);
    /* garde le journal de la session précédente (utile si le jeu s'est fermé tout seul) */
    char old[320]; int n = bb_strlen(LOGPATH); bb_strcpy(old, LOGPATH, sizeof old);
    if (n > 4) bb_strcpy(old + n - 4, "_precedent.txt", (int)sizeof old - (n - 4));
    MoveFileExA(LOGPATH, old, 1 /*MOVEFILE_REPLACE_EXISTING*/);
    HANDLE h = CreateFileA(LOGPATH, 0x40000000, 3, 0, 2 /*CREATE_ALWAYS*/, 0x80, 0);
    if (h != INVALID_HANDLE_VALUE) CloseHandle(h);
}

int plat_net_init(void) { static u8 wsa[512]; static int done; if (!done) { done = 1; return WSAStartup(0x0202, wsa); } return 0; }

static void nodelay(SOCKET s) { int one = 1; setsockopt(s, 6 /*IPPROTO_TCP*/, 1 /*TCP_NODELAY*/, (const char *)&one, 4); }

int plat_listen(u16 port) {
    SOCKET s = socket(2, 1, 6); if (s == INVALID_SOCKET) return -1;
    int one = 1; setsockopt(s, 0xffff, 4 /*SO_REUSEADDR*/, (const char *)&one, 4);
    struct sockaddr_in_ a; bb_memset(&a, 0, sizeof a); a.sin_family = 2; a.sin_port = htons(port); a.sin_addr.s_addr = 0;
    if (bind(s, &a, sizeof a) || listen(s, 8)) { closesocket(s); return -1; }
    return (int)s;
}
int plat_accept(int ls) { SOCKET s = accept((SOCKET)ls, 0, 0); if (s == INVALID_SOCKET) return -1; nodelay(s); return (int)s; }
int plat_connect(const char *host, u16 port) {
    unsigned long ip = inet_addr(host);
    if (ip == 0xffffffffu) { struct hostent_ *he = gethostbyname(host); if (!he || !he->h_addr_list || !he->h_addr_list[0]) return -1; bb_memcpy(&ip, he->h_addr_list[0], 4); }
    SOCKET s = socket(2, 1, 6); if (s == INVALID_SOCKET) return -1;
    struct sockaddr_in_ a; bb_memset(&a, 0, sizeof a); a.sin_family = 2; a.sin_port = htons(port); a.sin_addr.s_addr = ip;
    if (connect(s, &a, sizeof a)) { closesocket(s); return -1; }
    nodelay(s); return (int)s;
}
int plat_send(int s, const void *p, int n) { const char *b = p; while (n > 0) { int r = send((SOCKET)s, b, n, 0); if (r <= 0) return -1; b += r; n -= r; } return 0; }
int plat_recv(int s, void *p, int n) { return recv((SOCKET)s, p, n, 0); }
int plat_select(const int *socks, int n, int ms, int *rd) {
    fd_set_ f; f.fd_count = 0;
    for (int i = 0; i < n && i < 64; i++) f.fd_array[f.fd_count++] = (SOCKET)socks[i];
    struct timeval_ tv = { ms / 1000, (ms % 1000) * 1000 };
    int r = select(0, &f, 0, 0, &tv);
    for (int i = 0; i < n; i++) { rd[i] = 0; for (unsigned k = 0; r > 0 && k < f.fd_count; k++) if (f.fd_array[k] == (SOCKET)socks[i]) rd[i] = 1; }
    return r;
}
void plat_close(int s) { closesocket((SOCKET)s); }

typedef struct { void (*fn)(void *); void *arg; } thr_t;
static thr_t TH[4]; static int nth;
static DWORD WINAPI thr_entry(void *p) { thr_t *t = p; t->fn(t->arg); return 0; }
void plat_thread(void (*fn)(void *), void *arg) {
    if (!cs_init) { InitializeCriticalSection(CS); cs_init = 1; }
    thr_t *t = &TH[nth++ & 3]; t->fn = fn; t->arg = arg;
    DWORD id; CreateThread(0, 0, thr_entry, t, 0, &id);
}
void plat_lock(void) { EnterCriticalSection(CS); }      /* réentrant sous Windows */
void plat_unlock(void) { LeaveCriticalSection(CS); }
void plat_sleep(int ms) { Sleep((DWORD)ms); }
u32  plat_ms(void) { return GetTickCount(); }
/* horloge fine : compteur de performance (repli : GetTickCount en ms) */
static u32 g_hrdiv;            /* ticks par 0,1 ms ; 0 = repli */
static void hr_init(void) {
    static int done; if (done) return; done = 1;
    u32 f[2] = { 0, 0 };
    if (QueryPerformanceFrequency(f) && f[1] == 0 && f[0] >= 10000) g_hrdiv = f[0] / 10000;
}
u32 plat_hr(void) {
    hr_init();
    if (!g_hrdiv) return GetTickCount();
    u32 c[2]; QueryPerformanceCounter(c); return c[0];
}
u32 plat_hr_tenth_ms(u32 diff) { hr_init(); return g_hrdiv ? diff / g_hrdiv : diff * 10; }
void *plat_alloc(u32 n) { return HeapAlloc(GetProcessHeap(), 8 /*HEAP_ZERO_MEMORY*/, n); }
void  plat_free(void *p) { if (p) HeapFree(GetProcessHeap(), 0, p); }

void plat_log(const char *line) {
    if (!LOGPATH[0]) return;
    if (cs_init) EnterCriticalSection(CS);
    HANDLE h = CreateFileA(LOGPATH, 0x40000000, 3, 0, 4 /*OPEN_ALWAYS*/, 0x80, 0);
    if (h != INVALID_HANDLE_VALUE) {
        DWORD w; char t[16]; int n = bb_fmt(t, sizeof t, "%u ", GetTickCount());
        SetFilePointer(h, 0, 0, 2 /*FILE_END*/);
        WriteFile(h, t, (DWORD)n, &w, 0); WriteFile(h, line, (DWORD)bb_strlen(line), &w, 0); WriteFile(h, "\r\n", 2, &w, 0);
        CloseHandle(h);
    }
    if (cs_init) LeaveCriticalSection(CS);
}

int plat_read_file(const char *path, u8 **buf, u32 *len) {
    HANDLE h = CreateFileA(path, 0x80000000, 1, 0, 3 /*OPEN_EXISTING*/, 0x80, 0);
    if (h == INVALID_HANDLE_VALUE) return -1;
    DWORD n = GetFileSize(h, 0), r = 0;
    u8 *b = plat_alloc(n + 1);
    if (!b || !ReadFile(h, b, n, &r, 0) || r != n) { CloseHandle(h); return -1; }
    CloseHandle(h); b[n] = 0; *buf = b; *len = n; return 0;
}

/* ajoute des octets à un fichier (create = 1 : le vide d'abord) */
int plat_append_file(const char *path, const void *p, u32 n, int create) {
    HANDLE h = CreateFileA(path, 0x40000000, 1, 0, create ? 2 : 4, 0x80, 0);
    if (h == INVALID_HANDLE_VALUE) return -1;
    SetFilePointer(h, 0, 0, 2); DWORD w = 0; if (n) WriteFile(h, p, n, &w, 0); CloseHandle(h); return w == n ? 0 : -1;
}
