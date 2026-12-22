// [Comforts] EndWait, EndWaitHold (1.0.3, "End the wait (held)"; MH4U's, MH3U's and MHXX's ports have the same option and
// name, ZL+ZR held 1 s by default): after a quest, the wait before the return (the carving time) ends at once when those
// buttons are held together that long, as running out of it does. Online it ends once every hunter of the quest with the
// port has asked for it.
//
// The game's path (main v1.4.0; MHXX's, docs/research/mhxx-buttons.md of its port, with sQuest's fields 8 bytes on and
// the area's 0x10): sQuest (*0x1a8ad90) runs a state in its update (0x59f8b8, vtable slot 7: +0x4c, 1 while the quest
// is played). The quest's end (a completion, a failure, the time out) goes through 0x5a24ac: +0x4c = 3 and the wait in
// +0xd0 (the game's rate times 60 s for a completion, 20 for a failure: 3600 and 1200 at 60); the update goes on to 4
// (or 5, a hub's host), which waits for the quest's area. The area's update then runs its end (0x8a11c8, from 0x89fb0c),
// a mode at +0x6: 0 sets it up, 1 counts +0xbc (s32) down a unit each whole unit the frame's step adds to +0xc0 (f32),
// and runs the end's sequence (0x8a1674, its phase at +0x7): 0 the scene of the end until +0xbc is 0, then +0xbc = the
// wait (0x5abbf8, sQuest +0xd0) and 1 until 5 s are left, 2 until it is below 0, 3 the return (mode 2).
// With the buttons held together that long while mode 1 counts a wait, the player asks to end it; once agreed, every wait
// of the end has its +0xbc put to 0 before the area's update, as running out does, until the return. Nothing else is
// touched: the carving, the rewards and what goes on the network are the game's.
//
// Online (the port's own hubs, runtime/net/ldn.c): each game with this option tells the others over the local play link
// (ldn_send_aux) whether its player asks, about once a second while the quest's end runs and at once when it changes; the
// wait is cut once every game that told us (and is at the end of the same quest) has asked too. A game that tells nothing
// (an older version of the port) is not waited for, as the MT ports do with consoles that can't ask; with another hunter
// in the quest, nothing is cut in the first 3 s of the end, so that the others are heard first. With emulators
// (crossplay, net.h ldn_crossplay_vanilla) it ends only for a hunter alone in the quest: the others can't ask.
// MHGU_QUESTEND_LOG=1 logs sQuest's state and the end's mode, phase and wait as they change.
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "../config.h"
#include "../hle.h"
#include "../net/net.h"
#include "../overlay.h"
#include "input.h"

#define FN_SQUEST_UPDATE 0x59f8b8u  // sQuest's update (vtable slot 7): (sQuest)
#define FN_END_UPDATE    0x8a11c8u  // the quest area's end, each update while it runs: (area)
#define G_SQUEST         0x1a8ad90u  // * sQuest
#define G_GAMECONTROL    0x1a8ca48u  // * sGameControl: +0x30 this console's player slot
#define G_SPLAYER        0x1a85b58u  // * sPlayer: +0x1c the 4 player slots
#define SQ_STATE         0x4cu   // u32: 1 the quest played, 3 its end, 4 / 5 waiting for the area
#define SQ_RESULT        0x50u   // u8
#define SQ_WAIT          0xd0u   // s32: the wait the end sets (the game's rate times seconds)
#define SQ_QUEST         0xa4u   // * cQuestData: +0x8 the quest's number
#define AR_MODE          0x6u    // u8: the end's mode, 1 counting
#define AR_PHASE         0x7u    // u8: its sequence's phase
#define AR_WAIT          0xbcu   // s32: the wait left, in units of the game's rate
#define END_GAP_NS       1000000000ull  // (no end's update for this long: the end is over)
#define PEERS_NS         3000000000ull  // (with other hunters: none of the end cut before they are heard)

static bool sane(uint32_t a) { return a >= 0x08000000u && a < 0xF0000000u && !(a & 3); }

static int g_log;  // MHGU_QUESTEND_LOG=1

// ---- the vote: u8 magic, version, the player's slot, asks (0 / 1); u32 the quest's number
typedef struct { uint8_t magic, version, slot, vote; uint32_t quest; } Vote;
#define VOTE_MAGIC 0xE7u  // (emsync.c's claims are 0xE5, hpscale.c's settings 0xE6)
#define VOTE_EVERY_NS 1000000000ull
#define VOTE_STALE_NS 3500000000ull
static struct { volatile uint64_t at; volatile uint32_t quest; volatile uint8_t vote; } g_votes[4];

void questend_aux_received(const void *data, uint32_t len) {
    Vote m;
    if (len < sizeof m) return;
    memcpy(&m, data, sizeof m);
    if (m.magic != VOTE_MAGIC || m.slot > 3) return;
    g_votes[m.slot].quest = m.quest, g_votes[m.slot].vote = m.vote;
    __atomic_store_n(&g_votes[m.slot].at, plat_now_ns(), __ATOMIC_RELEASE);
}

// ---- the end of one quest (the game's thread)
static struct {
    uint32_t area;         // the area whose end runs (0: none)
    uint64_t last, began;  // its last update, and the first
    uint64_t held_since;   // the buttons held together since (0: not held)
    bool asked, cut;       // this player asked; a wait was cut
    uint64_t sent;         // the vote last sent
    int told;              // the waiting notice's count last shown (-1 none)
    uint32_t logged;       // (MHGU_QUESTEND_LOG) mode, phase and sign of the wait last logged
} E;

static int my_slot(void) {
    uint32_t gc = LD32(G_GAMECONTROL);
    uint32_t slot = sane(gc) ? LD32(gc + 0x30) : 9;
    return slot < 4 ? (int)slot : -1;
}

static int hunters(void) {  // the players in this quest (sPlayer's slots)
    uint32_t sp = LD32(G_SPLAYER);
    int n = 0;
    for (int i = 0; sane(sp) && i < 4; i++) n += sane(LD32(sp + 0x1c + 4u * (uint32_t)i));
    return n;
}

static uint32_t quest_no(void) {
    uint32_t q = LD32(G_SQUEST), qd = sane(q) ? LD32(q + SQ_QUEST) : 0;
    return sane(qd) ? LD32(qd + 8) : 0;
}

// Whether the wait may be cut now: asked here, and by every other game of this quest's end that told us. *asked, *of: how
// many of the others heard have asked, of how many
static bool agreed(uint64_t now, int me, uint32_t quest, int *asked, int *of) {
    *asked = *of = 0;
    if (!ldn_net_up()) return true;
    int n = hunters();
    if (ldn_crossplay_vanilla()) return n <= 1;
    if (n > 1 && now - E.began < PEERS_NS) return false;
    for (int i = 0; i < 4; i++) {
        uint64_t at = __atomic_load_n(&g_votes[i].at, __ATOMIC_ACQUIRE);
        if (i == me || !at || now - at > VOTE_STALE_NS || g_votes[i].quest != quest) continue;
        (*of)++;
        *asked += g_votes[i].vote != 0;
    }
    return *asked == *of;
}

static void send_vote(uint64_t now, int me, uint32_t quest, bool force) {
    if (!ldn_net_up() || ldn_crossplay_vanilla() || me < 0) return;
    if (!force && now - E.sent < VOTE_EVERY_NS) return;
    Vote m = {VOTE_MAGIC, 1, (uint8_t)me, E.asked, quest};
    ldn_send_aux(&m, sizeof m);
    E.sent = now;
}

static void end_update(Cpu *c) {
    uint32_t area = c->r[0];
    int mode_cfg = config_live_end_wait();
    bool on = mode_cfg == END_WAIT_ZL_ZR || mode_cfg == END_WAIT_L_R;  // (off: still told to the others, who wait for us)
    if (!sane(area)) {
        fnhook_call_original(c, FN_END_UPDATE);
        return;
    }
    uint64_t now = plat_now_ns();
    if (area != E.area || now - E.last > END_GAP_NS) {  // (a new end)
        memset(&E, 0, sizeof E);
        E.area = area, E.began = now, E.told = -1;
    }
    E.last = now;
    int me = my_slot();
    uint32_t quest = quest_no();
    uint8_t mode = LD8(area + AR_MODE), phase = LD8(area + AR_PHASE);
    int32_t left = (int32_t)LD32(area + AR_WAIT);
    if (g_log > 0) {
        uint32_t k = (uint32_t)mode << 16 | (uint32_t)phase << 8 | (left > 0);
        if (k != E.logged) {
            LOG("[questend] the end: mode %u, phase %u, wait %d\n", mode, phase, left);
            E.logged = k;
        }
    }
    // the buttons held together, while a wait is counted
    if (on && mode == 1 && left > 0 && !E.asked) {
        uint64_t buttons;
        int32_t sticks[4];
        input_get(&buttons, sticks);
        uint64_t combo = mode_cfg == END_WAIT_L_R ? (1ull << BTN_L | 1ull << BTN_R) : (1ull << BTN_ZL | 1ull << BTN_ZR);
        float hold = config_live_end_wait_hold();
        if (!(hold >= END_WAIT_HOLD_MIN && hold <= END_WAIT_HOLD_MAX)) hold = 1.0f;
        if ((buttons & combo) == combo) {
            if (!E.held_since) E.held_since = now;
            if ((now - E.held_since) / 1e9 >= hold) {
                E.asked = true;
                LOG("[questend] %s held %.1f s: asking to end the wait (%d left, phase %u; %d hunter(s) in the quest%s)\n",
                    mode_cfg == END_WAIT_L_R ? "L+R" : "ZL+ZR", (double)hold, (int)left, phase, hunters(),
                    ldn_net_up() ? ", online" : "");
                send_vote(now, me, quest, true);
            }
        } else {
            E.held_since = 0;
        }
    }
    send_vote(now, me, quest, false);
    if (on && E.asked && mode == 1) {
        int asked = 0, of = 0;
        if (agreed(now, me, quest, &asked, &of)) {
            if (left > 0) {
                ST32(area + AR_WAIT, 0);  // (as running out: the sequence goes on at this update)
                LOG("[questend] %sthe wait ended with %d left (phase %u)\n",
                    E.cut ? "" : of ? "everyone asked: " : "", (int)left, phase);
                E.cut = true;
            }
        } else if (of && asked != E.told) {  // (a notice while the others are waited for)
            bool es = config_language() == 1;
            char text[160];
            snprintf(text, sizeof text,
                     es ? "Esperando a los otros cazadores: %d de %d lo pidieron." : "Waiting for the other hunters: %d of %d asked.",
                     asked, of);
            overlay_notice(es ? "Terminar la espera" : "End the wait", text);
            E.told = asked;
        }
    }
    fnhook_call_original(c, FN_END_UPDATE);
}

static void squest_update(Cpu *c) {
    uint32_t q = c->r[0];
    static uint32_t last[4];
    if (sane(q)) {
        uint32_t now[4] = {LD32(q + SQ_STATE), LD8(q + SQ_RESULT), LD8(q + SQ_RESULT + 1), LD32(q + SQ_WAIT)};
        if (memcmp(now, last, sizeof now)) {
            memcpy(last, now, sizeof now);
            LOG("[questend] %llu: sQuest state %u, result %u / %u, wait %d\n", (unsigned long long)g_present_count,
                now[0], now[1], now[2], (int)now[3]);
        }
    }
    fnhook_call_original(c, FN_SQUEST_UPDATE);
}

void questend_init(void) {
    g_log = ENV("MHGU_QUESTEND_LOG") && atoi(ENV("MHGU_QUESTEND_LOG")) > 0;
    fnhook_set(FN_END_UPDATE, hle_register("questend:end_update", end_update));
    if (g_log)  // (sQuest's states: only for the log, tests)
        fnhook_set(FN_SQUEST_UPDATE, hle_register("questend:squest_update", squest_update));
}
