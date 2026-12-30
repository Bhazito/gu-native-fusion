// Where the game thread's CPU time goes (Application.DetailedLog): a timer of the thread's own CPU time, every millisecond, notes the
// program counter it interrupted; every 10 s the top places are logged. A place in the game's recompiled code is named by the guest address
// of its function; one outside it by its library and symbol (or the 256 bytes it falls in). Android on 64-bit ARM only.
#define _GNU_SOURCE
#include <dlfcn.h>
#include <errno.h>
#include <stdbool.h>
#include <pthread.h>
#include <signal.h>
#include <stdatomic.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/syscall.h>
#include <time.h>
#include <ucontext.h>
#include <unistd.h>

#include "../gamelib.h"

#define LOG(...) fprintf(stderr, __VA_ARGS__)
#define RING 32768u

#if defined(__aarch64__)
static uintptr_t ring[RING];
static _Atomic uint32_t head;

static void on_sample(int sig, siginfo_t *si, void *uc) {
    (void)sig, (void)si;
    uint32_t h = atomic_fetch_add_explicit(&head, 1, memory_order_relaxed);
    ring[h & (RING - 1)] = (uintptr_t)((ucontext_t *)uc)->uc_mcontext.pc;
}

typedef struct { uintptr_t host; uint32_t guest; } Fn;
static Fn *fns;
static size_t nfns;
static uintptr_t game_base;

static int by_host(const void *a, const void *b) {
    uintptr_t x = ((const Fn *)a)->host, y = ((const Fn *)b)->host;
    return x < y ? -1 : x > y;
}

static void build(void) {
    const GameLibTables *g = gamelib_tables();
    if (!g) return;
    size_t nm = *g->main_count, ns = *g->sdk_count;
    fns = malloc((nm + ns) * sizeof *fns);
    if (!fns) return;
    for (size_t i = 0; i < nm; i++) fns[nfns++] = (Fn){(uintptr_t)g->main_fns[i], g->main_addrs[i]};
    for (size_t i = 0; i < ns; i++) fns[nfns++] = (Fn){(uintptr_t)g->sdk_fns[i], g->sdk_addrs[i]};
    qsort(fns, nfns, sizeof *fns, by_host);
    Dl_info di;
    if (nfns && dladdr((void *)fns[0].host, &di)) game_base = (uintptr_t)di.dli_fbase;
}

typedef struct { uint64_t key; uint32_t n; char name[72]; } Bin;
#define MAXBIN 3000
static Bin bins[MAXBIN];

static void *report(void *arg) {
    (void)arg;
    uint32_t last = atomic_load(&head);
    build();
    for (;;) {
        sleep(10);
        uint32_t now = atomic_load(&head), n = now - last;
        if (n > RING) n = RING;
        uint32_t first = now - n;
        last = now;
        int nb = 0;
        uint32_t guest = 0, total = n, c_main = 0, c_libc = 0, c_kern = 0, c_anon = 0, c_other = 0;
        for (uint32_t k = 0; k < n; k++) {
            uintptr_t pc = ring[(first + k) & (RING - 1)];
            uint64_t key;
            char name[72] = "";
            Dl_info di;
            bool ok = dladdr((void *)pc, &di) != 0;
            if (ok && game_base && (uintptr_t)di.dli_fbase == game_base && nfns) {
                size_t lo = 0, hi = nfns;  // (the last function at or below the counter)
                while (hi - lo > 1) {
                    size_t mid = (lo + hi) / 2;
                    if (fns[mid].host <= pc) lo = mid; else hi = mid;
                }
                key = (1ull << 62) | fns[lo].guest;
                snprintf(name, sizeof name, "guest %08x", fns[lo].guest);
                guest++;
            } else if (ok && di.dli_sname) {
                key = (uint64_t)(uintptr_t)di.dli_saddr;
                const char *f = di.dli_fname ? strrchr(di.dli_fname, '/') : NULL;
                snprintf(name, sizeof name, "%s %s", f ? f + 1 : "?", di.dli_sname);
            } else {
                key = (uint64_t)(pc >> 9);
                const char *f = ok && di.dli_fname ? strrchr(di.dli_fname, '/') : NULL;
                snprintf(name, sizeof name, "%s+%lx", f ? f + 1 : "?", ok ? (unsigned long)(pc - (uintptr_t)di.dli_fbase) : (unsigned long)pc);
            }
            if (!(key >> 62)) {
                if (!strncmp(name, "libmain.so", 10)) c_main++;
                else if (!strncmp(name, "libc.so", 7)) c_libc++;
                else if (!strncmp(name, "? ", 2)) c_kern++;
                else if (!strncmp(name, "?+", 2)) c_anon++;
                else c_other++;
            }
            int b = 0;
            while (b < nb && bins[b].key != key) b++;
            if (b == nb) {
                if (nb >= MAXBIN) continue;
                bins[nb].key = key, bins[nb].n = 0;
                memcpy(bins[nb].name, name, sizeof name);
                nb++;
            }
            bins[b].n++;
        }
        if (!total) continue;
        LOG("[prof] 10 s: %u samples of the game thread's CPU: game code %.0f%%, libmain %.0f%%, libc %.0f%%, kernel/clock %.0f%%, other %.0f%%, unmapped %.0f%%\n", total, 100.0 * guest / total, 100.0 * c_main / total, 100.0 * c_libc / total, 100.0 * c_kern / total, 100.0 * c_other / total, 100.0 * c_anon / total);
        for (int t = 0; t < 30; t++) {
            int best = -1;
            for (int b = 0; b < nb; b++) if (bins[b].n && (best < 0 || bins[b].n > bins[best].n)) best = b;
            if (best < 0) break;
            LOG("[prof]   %5.1f%%  %s\n", 100.0 * bins[best].n / total, bins[best].name);
            bins[best].n = 0;
        }
    }
    return NULL;
}

void prof_start_game_thread(void) {
    static _Atomic int started;
    if (atomic_exchange(&started, 1)) return;
    struct sigaction sa;
    memset(&sa, 0, sizeof sa);
    sa.sa_sigaction = on_sample;
    sa.sa_flags = SA_SIGINFO | SA_RESTART;
    sigemptyset(&sa.sa_mask);
    if (sigaction(SIGPROF, &sa, NULL) != 0) return;
    clockid_t clk;
    if (pthread_getcpuclockid(pthread_self(), &clk) != 0) return;
    struct sigevent sev;
    memset(&sev, 0, sizeof sev);
    sev.sigev_notify = SIGEV_THREAD_ID;
    sev.sigev_signo = SIGPROF;
    sev._sigev_un._tid = (pid_t)syscall(SYS_gettid);
    timer_t t;
    if (timer_create(clk, &sev, &t) != 0) {
        LOG("[prof] no timer on the game thread (errno %d)\n", errno);
        return;
    }
    struct itimerspec its = {{0, 1000000}, {0, 1000000}};
    timer_settime(t, 0, &its, NULL);
    pthread_t th;
    if (pthread_create(&th, NULL, report, NULL) == 0) pthread_detach(th);
    LOG("[prof] sampling the game thread's CPU every millisecond\n");
}
#else
void prof_start_game_thread(void) {}
#endif
