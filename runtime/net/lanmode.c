// Crossplay research (docs/research/crossplay.md): MHGU_NET_LAN=1 makes the game's multiplayer use the engine's own LAN
// driver, network service 0x19 (the network objects of 0xa47484 / 0xa4edac / 0xa430a8: plain sockets, no P2P library),
// instead of the service the multiplayer menu starts for local play (0xf: the console's P2P library over nn::ldn).
//
// The game's choice (lifted code of v1.4.0):
// - sFestaNetwork (vtable 0x1945274, the object at *0x1a843f0) keeps a connection type at +0x644: 0 -> service 0xf,
//   1 -> 0x13, 2 -> 4, 3 -> 0x19 (the table at 0x43145c). Its state step 0x43121c starts the service the type names
//   (sNetwork 0xda8174, from 0x43142c). Only a debug flow sets the type to 3 (0x22f09c); the multiplayer menu sets it to
//   0 before it starts local play.
// - sNetwork's service decides which network objects the engine makes (the factory at 0xa42dac / 0xa42e28 / 0xa42e9c):
//   0xf the P2P library's, 0x19 the LAN driver's.
//
// Seen (PC, 2026-11-30): with the type at 3 the multiplayer menu makes the LAN driver's context (0xa4edac), then
// Create ends in "the connection was interrupted" before the driver makes its session (0xa47484) or opens a socket:
// in this release the LAN driver does not run by itself. Kept as a research switch.
//
// Hooked here: 0x43121c. While MHGU_NET_LAN is on, the type is 3 before each step. Nothing else changes; nn::nifm and
// the sockets (offline.c, vsock.c) give the LAN driver an address and a network of its own then (lanmode_on()).
#include <stdlib.h>

#include "../hle.h"
#include "net.h"

#define FN_FESTA_NET_STEP 0x43121cu   // sFestaNetwork's state step (r0: sFestaNetwork, r1: the request)
#define VT_FESTA_NETWORK  0x1945274u  // sFestaNetwork's vtable
#define FESTA_NET_TYPE    0x644u      // u32: the connection type (3: the engine's LAN driver)

bool lanmode_on(void) {
    static int on = -1;
    if (on < 0) {
        const char *e = getenv("MHGU_NET_LAN");
        on = e && atoi(e) ? 1 : 0;
    }
    return on;
}

static void festa_step(Cpu *c) {
    uint32_t s = c->r[0];
    if (s >= 0x08000000u && !(s & 3) && LD32(s) == VT_FESTA_NETWORK && LD32(s + FESTA_NET_TYPE) != 3) {
        LOG("[lan] sFestaNetwork connection type %u -> 3: the engine's LAN driver (MHGU_NET_LAN)\n",
            LD32(s + FESTA_NET_TYPE));
        ST32(s + FESTA_NET_TYPE, 3);
    }
    fnhook_call_original(c, FN_FESTA_NET_STEP);
}

void lanmode_init(void) {
    if (!lanmode_on()) return;
    fnhook_set(FN_FESTA_NET_STEP, hle_register("lanmode:festa_step", festa_step));
    LOG("[lan] MHGU_NET_LAN: multiplayer through the engine's LAN driver (research)\n");
}
