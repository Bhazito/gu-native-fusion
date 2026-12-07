// Crossplay research (docs/research/crossplay.md): MHGU_XTRACE=<file> logs the calls of the guest functions the file
// lists, with their arguments and what they return, to map the engine's interface to its network platform objects.
//
// The file: one function a line, "<hex address> <name> [options]", '#' starts a comment. Options:
//   d<r>:<n>  at entry, the first n bytes (up to 256) at the address register r holds
//   s<n>      at entry, the first n words of the stack arguments
//   l<n>      log the first n calls (default 30), then one in 512
//   m<r>:<off>:<len>  the words at [r + off, + len) (hex, up to 0x4000) compared before and after: the changed ones logged
//                     (up to 4 such windows a function)
// Every 20 s a [xt] count line lists the calls of each function since the last one.
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

#include "../hle.h"
#include "net.h"

#define XT_MAX 400

typedef struct {
    uint32_t addr, detour;
    char name[40];
    int dreg[3], dlen[3], ndump, stk, limit;
    int nm, mreg[4]; uint32_t moff[4], mlen[4];
    volatile uint32_t calls, since;
} XtFn;

static XtFn xt[XT_MAX];
static int xt_n;
static time_t xt_last;

static XtFn *xt_of(uint32_t detour) {
    for (int i = 0; i < xt_n; i++)
        if (xt[i].detour == detour) return &xt[i];
    return NULL;
}

static void xt_hex(char *out, size_t cap, uint32_t a, int n) {
    size_t o = 0;
    if (a < 0x200000u || a >= 0xfff00000u) {
        snprintf(out, cap, "(bad %x)", a);
        return;
    }
    for (int i = 0; i < n && o + 3 < cap; i++) o += snprintf(out + o, cap - o, "%02x", LD8(a + i));
}

static void xt_counts(void) {
    time_t now = time(NULL);
    if (now - xt_last < 20) return;
    xt_last = now;
    char line[2048];
    size_t o = snprintf(line, sizeof line, "[xt] count");
    for (int i = 0; i < xt_n; i++) {
        uint32_t s = xt[i].since;
        if (!s) continue;
        xt[i].since = 0;
        if (o + 64 < sizeof line) o += snprintf(line + o, sizeof line - o, " %s=%u", xt[i].name, s);
    }
    LOG("%s\n", line);
}

static void xt_hook(Cpu *c) {
    XtFn *f = xt_of(c->pc);
    if (!f) FATAL("xtrace: unknown detour %x\n", c->pc);
    uint32_t n = ++f->calls;
    f->since++;
    bool log = (int)n <= f->limit || !(n & 511);
    uint32_t a0 = c->r[0], a1 = c->r[1], a2 = c->r[2], a3 = c->r[3], lr = c->r[14], sp = c->r[13];
    if (log) {
        char buf[1200];
        size_t o = snprintf(buf, sizeof buf, "[xt] t%x > %s #%u lr=%x r0=%x r1=%x r2=%x r3=%x",
                            kernel_current_thread_handle(), f->name, n, lr, a0, a1, a2, a3);
        for (int k = 0; k < f->stk && o + 16 < sizeof buf; k++) o += snprintf(buf + o, sizeof buf - o, " s%d=%x", k, LD32(sp + 4 * k));
        for (int k = 0; k < f->ndump && o + 20 < sizeof buf; k++) {
            o += snprintf(buf + o, sizeof buf - o, " [r%d]=", f->dreg[k]);
            xt_hex(buf + o, sizeof buf - o, c->r[f->dreg[k]], f->dlen[k]);
            o += strlen(buf + o);
        }
        LOG("%s\n", buf);
    }
    uint32_t *snap[4] = {0}, mbase[4] = {0}, mwords[4] = {0};
    for (int w = 0; w < f->nm; w++) {
        mbase[w] = c->r[f->mreg[w]] + f->moff[w];
        mwords[w] = f->mlen[w] / 4;
        if (mbase[w] < 0x200000u || mbase[w] >= 0xfff00000u) mwords[w] = 0;
        if (mwords[w]) snap[w] = malloc(4 * mwords[w]);
        if (!snap[w]) mwords[w] = 0;
        for (uint32_t k = 0; k < mwords[w]; k++) snap[w][k] = LD32(mbase[w] + 4 * k);
    }
    fnhook_call_original(c, f->addr);
    for (int w = 0; w < f->nm; w++) {
        if (!mwords[w]) continue;
        char buf[6000];
        size_t o = 0;
        int nd = 0;
        for (uint32_t k = 0; k < mwords[w] && o + 40 < sizeof buf; k++) {
            uint32_t v = LD32(mbase[w] + 4 * k);
            if (v != snap[w][k]) { o += snprintf(buf + o, sizeof buf - o, " +%x:%x>%x", f->moff[w] + 4 * k, snap[w][k], v); nd++; }
        }
        if (nd) LOG("[xt] t%x = %s #%u mem%s\n", kernel_current_thread_handle(), f->name, n, buf);
        free(snap[w]);
    }
    if (log) LOG("[xt] t%x < %s #%u = %x %x\n", kernel_current_thread_handle(), f->name, n, c->r[0], c->r[1]);
    xt_counts();
}

void xtrace_init(void) {
    const char *path = getenv("MHGU_XTRACE");
    if (!path || !*path) return;
    FILE *fp = fopen(path, "r");
    if (!fp) {
        LOG("[xt] cannot open %s\n", path);
        return;
    }
    char line[256];
    while (fgets(line, sizeof line, fp) && xt_n < XT_MAX) {
        char *h = strchr(line, '#');
        if (h) *h = 0;
        char *tok = strtok(line, " \t\r\n");
        if (!tok) continue;
        XtFn *f = &xt[xt_n];
        memset(f, 0, sizeof *f);
        f->addr = (uint32_t)strtoul(tok, NULL, 16);
        f->limit = 30;
        tok = strtok(NULL, " \t\r\n");
        snprintf(f->name, sizeof f->name, "%s", tok ? tok : "?");
        while ((tok = strtok(NULL, " \t\r\n"))) {
            if (tok[0] == 'd' && f->ndump < 3) {
                f->dreg[f->ndump] = atoi(tok + 1);
                const char *col = strchr(tok, ':');
                int len = col ? atoi(col + 1) : 32;
                f->dlen[f->ndump++] = len > 256 ? 256 : len;
            } else if (tok[0] == 's') {
                f->stk = atoi(tok + 1);
            } else if (tok[0] == 'm' && f->nm < 4) {
                int w = f->nm++;
                f->mreg[w] = atoi(tok + 1);
                char *c1 = strchr(tok, ':');
                char *c2 = c1 ? strchr(c1 + 1, ':') : NULL;
                f->moff[w] = c1 ? (uint32_t)strtoul(c1 + 1, NULL, 16) : 0;
                f->mlen[w] = c2 ? (uint32_t)strtoul(c2 + 1, NULL, 16) : 0x100;
                if (f->mlen[w] > 0x4000) f->mlen[w] = 0x4000;
            } else if (tok[0] == 'l') {
                f->limit = atoi(tok + 1);
            }
        }
        bool dup = false;
        for (int i = 0; i < xt_n; i++) dup |= xt[i].addr == f->addr;
        if (dup || !fnhook_room(f->addr, false)) continue;
        char reg[64];
        snprintf(reg, sizeof reg, "xtrace:%x", f->addr);
        f->detour = hle_register(reg, xt_hook);
        xt_n++;
        fnhook_set(f->addr, f->detour);
    }
    fclose(fp);
    xt_last = time(NULL);
    LOG("[xt] tracing %d functions from %s\n", xt_n, path);
}
