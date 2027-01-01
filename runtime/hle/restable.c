// More room for loaded files than the game has (#573).
//
// The game's resource manager (0x2326a64) finds a loaded file by its path and type in a table inside the manager, +0x4034:
// 3072 buckets of 5. A file goes into the first free slot of up to 33 buckets, and where all of them are taken it isn't
// put in at all, without a word: the file loads, but nothing ever finds it. A hunter or Palico then has no body and can't
// move, areas miss parts, and more of the same. The game itself stays far below its 15360 (a Hub's quests take 8 each,
// up to 864 quests), but Definitive Edition loads 1106 quests in the Hub, 8848 files, next to the 2400 of any town:
// whatever else a set of mods loads, or never lets go, has what is left.
//
// So the table is 12288 buckets of 5 (61440 files), behind the manager's own data: the manager is made larger for it
// (0x2c458 bytes, now 0x69000), and the code that uses the table, all of it in 0xdc6b44 - 0xdcbbf0, has the new offset
// and size (restable.inc). The old table's place in the manager stays empty.
//
// (From MHGUXX-Relink, MulanPSL-2.0, see THIRD_PARTY_NOTICES; without its report of what fills the table.)
#include "../hle.h"
#include "../mods.h"

typedef struct { uint32_t at, was, is; } Word;
static const Word words[] = {
#define R(at, was, is) {at, was, is},
#include "restable.inc"
#undef R
};

void restable_init(void) {
    for (size_t i = 0; i < sizeof words / sizeof *words; i++)
        if (LD32(words[i].at) != words[i].was) {
            LOG("[load] the table of loaded files: %08x at %x, not the game's %08x\n", LD32(words[i].at), words[i].at,
                words[i].was);
            return;
        }
    for (size_t i = 0; i < sizeof words / sizeof *words; i++) ST32(words[i].at, words[i].is);
    LOG("[load] table of loaded files: room for 61440 (the game's own has 15360)\n");
}
