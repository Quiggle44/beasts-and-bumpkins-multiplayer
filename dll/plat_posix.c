/* Couche plate-forme POSIX : uniquement pour les tests sous Linux. */
#define _GNU_SOURCE
#include "core.h"
#include <pthread.h>
#include <sys/socket.h>
#include <sys/select.h>
#include <netinet/in.h>
#include <netinet/tcp.h>
#include <arpa/inet.h>
#include <unistd.h>
#include <stdio.h>
#include <stdlib.h>
#include <time.h>
#include <string.h>
static pthread_mutex_t M;
static int inited;
static FILE *LOG;
void plat_set_log(const char *p) { LOG = fopen(p, "w"); }
int plat_net_init(void) { return 0; }
int plat_listen(u16 port) {
    int s = socket(AF_INET, SOCK_STREAM, 0), one = 1;
    setsockopt(s, SOL_SOCKET, SO_REUSEADDR, &one, sizeof one);
    struct sockaddr_in a = {0}; a.sin_family = AF_INET; a.sin_port = htons(port); a.sin_addr.s_addr = INADDR_ANY;
    if (bind(s, (void *)&a, sizeof a) || listen(s, 8)) { close(s); return -1; }
    return s;
}
int plat_accept(int ls) { int s = accept(ls, 0, 0), one = 1; if (s >= 0) setsockopt(s, IPPROTO_TCP, TCP_NODELAY, &one, sizeof one); return s; }
int plat_connect(const char *h, u16 port) {
    int s = socket(AF_INET, SOCK_STREAM, 0), one = 1;
    struct sockaddr_in a = {0}; a.sin_family = AF_INET; a.sin_port = htons(port); a.sin_addr.s_addr = inet_addr(h);
    if (connect(s, (void *)&a, sizeof a)) { close(s); return -1; }
    setsockopt(s, IPPROTO_TCP, TCP_NODELAY, &one, sizeof one);
    return s;
}
int plat_send(int s, const void *p, int n) { const char *b = p; while (n > 0) { int r = (int)send(s, b, n, MSG_NOSIGNAL); if (r <= 0) return -1; b += r; n -= r; } return 0; }
int plat_recv(int s, void *p, int n) { return (int)recv(s, p, n, 0); }
int plat_select(const int *socks, int n, int ms, int *rd) {
    fd_set f; FD_ZERO(&f); int mx = 0;
    for (int i = 0; i < n; i++) { FD_SET(socks[i], &f); if (socks[i] > mx) mx = socks[i]; }
    struct timeval tv = { ms / 1000, (ms % 1000) * 1000 };
    int r = select(mx + 1, &f, 0, 0, &tv);
    for (int i = 0; i < n; i++) rd[i] = r > 0 && FD_ISSET(socks[i], &f);
    return r;
}
void plat_close(int s) { close(s); }
struct th { void (*fn)(void *); void *a; };
static void *tr(void *p) { struct th t = *(struct th *)p; free(p); t.fn(t.a); return 0; }
void plat_thread(void (*fn)(void *), void *a) {
    if (!inited) { pthread_mutexattr_t at; pthread_mutexattr_init(&at); pthread_mutexattr_settype(&at, PTHREAD_MUTEX_RECURSIVE); pthread_mutex_init(&M, &at); inited = 1; }
    struct th *t = malloc(sizeof *t); t->fn = fn; t->a = a; pthread_t id; pthread_create(&id, 0, tr, t); pthread_detach(id);
}
void plat_lock(void) { pthread_mutex_lock(&M); }
void plat_unlock(void) { pthread_mutex_unlock(&M); }
void plat_sleep(int ms) { usleep(ms * 1000); }
u32 plat_hr(void) { struct timespec t; clock_gettime(CLOCK_MONOTONIC, &t); return (u32)(t.tv_sec * 1000000 + t.tv_nsec / 1000); }
u32 plat_hr_tenth_ms(u32 d) { return d / 100; }
u32 plat_ms(void) { struct timespec t; clock_gettime(CLOCK_MONOTONIC, &t); return (u32)(t.tv_sec * 1000 + t.tv_nsec / 1000000); }
void plat_log(const char *l) { if (LOG) { fprintf(LOG, "%s\n", l); fflush(LOG); } }
void *plat_alloc(u32 n) { return calloc(1, n); }
void  plat_free(void *p) { free(p); }
