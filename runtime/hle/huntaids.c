// Hunting aids (1.0.1, the owner's: "everything off by default, so whoever wants it turns it on"), the game's side: once a
// frame, on the game's update thread after its update (runtime/overlay.cpp overlay_frame), from the game's memory alone.
// No hook of the game's code: off, nothing here reads or writes anything. runtime/hunt_aids.h says what each aid is;
// runtime/hunt_overlay.cpp draws the numbers and the bars.
//
// The monsters (main v1.4.0, runtime addresses): sEnemy (*0x1a51fe0) +0x1c, ten slots: the quest's large monsters
// (whatever zone they are in) and the small ones of the hunter's zone. A monster: +0xb5f7 0 a large one (the Target Cam's
// own test, main 0x22194c), +0xb5f9 not 0 while it takes part (the map's test below), +0xb5f4 its em number, +0xb5f5 its
// variant (the monster id, small << 12 | variant << 8 | em number, as runtime/hle/presence.c reads quests), +0x1428 its
// status block (inside it: +0x1440), +0x73e0 / +0x73e1 its state (dead 0xb or 0xe, captured 0xc / 0xff: main 0x27ffb8).
// The status block: +0x40 the place (the feet), +0x370 the health (s32), +0x374 the most (the HP setters 0x29a7b8,
// 0x29a764: health + n, clamped to [0, most]), +0x1c4 the mark's timer below, +0x4f0 where the hit the monster reacts to
// landed (a vec3 the hunters' hits write, 0x371350 .. 0x376ad0, as they register: read by 0x29a828, the damage
// step's end, for the flinch's place). A model's skeleton (mousecam.c): +0x490 the joints, +0x494 their array, 0xa0 bytes
// each, the world place at +0x40, +0x91 the parent (0xff the root, the pelvis: the body's middle).
//
// Monsters always on the map ([Hunting Aids] MonstersOnMap). The quest maps (the minimap, cUIOQuestMap's update 0x819614,
// and the full map) show a monster when 0x81a86c says so: past the map's own checks (+0xb5f9, 0x270824, 0x26ff44, the
// zone's), a large monster shows while 0x2c0940 is true, its status block's +0x1c4 above 0 (or by the Autotracker's
// kind of skill, the map's +0xd8 +4 bits). That float is the mark's timer, in 60 fps frames: the game's mark (0x2c0908,
// the monster's vtable +0x3c0: a paintball's hit, a skill) sets it to 36000 (10 minutes) unless +0x15e9 bit 2 (a monster
// never marked), and the monster's status step counts it down (0x2c8ddc -> 0x272128). Found from the map: the drawing
// (0x81a064) shows the monsters of the map's +0xdc bit mask, which 0x819614 fills from 0x81a86c. Here, in a quest hunted
// alone, each large monster that takes part and is not marked gets the timer kept between KEEP_LOW and KEEP_HIGH: the
// game then draws its own icon, from the quest's first frame (seen: written in the camp, the monster's pink mark in its
// zone of the minimap at once). A mark of the game's own (36000) is left to the game until it runs down to our range.
// Turned off in a quest, our timers go back to 0 at once (a monster the game had marked is left as it is).
// Multiplayer: the mark is shared with the party by the game's own message, not by the timer: 0x2c0908 also sets bit 0
// of the monster's +0x7429, the status events a hunter's game sends (vtable +0x43c, 0x2cbdc0: message 0x3e with that
// byte), which a receiving game turns into its own mark (0x2ccc88: bit 0 -> vtable +0x3c0) before it clears +0x7429.
// Writing the timer alone sets none of that. But whether nothing else ever sends a status block whole could not be
// settled, so with another hunter in the quest (sPlayer's slots, the quest's join count) nothing is written: the map is
// the game's own there, and the menu's help says so.
//
// Damage numbers ([Hunting Aids] DamageNumbers): each frame, each monster's health (large and small: 1.0.2) against the
// last frame's; a drop is a number of that much (any damage: the hunter's, the Palicos', bombs, poison, the other
// hunters' in a party). From 1.0.2 this game's own hits are also read as the game works them out (below, "the hits":
// two hooks, set the first time the numbers are on): a drop goes to the hits that made it, each its own number with what
// it was (a weak point, a hard part, fixed damage, a critical hit, its element's part), for the "By hit" colour and the
// styles (runtime/hunt_overlay.cpp); and a party guest's hits, whose drop the host's game makes, show all the same.
// Its place: the reacting hit's (+0x4f0) when it changed since the monster's last number (and is near it), else the body's
// middle (the root joint, or 100 units above the feet). Only for a monster in the hunter's zone of the map (+0x1054 of
// both: each zone has its own coordinates). Placed on the game's picture every frame with the camera the game
// drew this frame with: sCamera (*0x2326504, sFestaCamera) +0x54 the camera, +0xe0 its view matrix and +0x120 its
// projection (the port's aspect and field of view in: tools/gen.py's patch of 0x21c358), row vectors (clip = p * V * P),
// +y up in clip space. Found by matching the monsters' places with a screenshot.
//
// Monster health bars ([Hunting Aids] MonsterHealthBars): each large monster taking part, alive, with its health and the
// most, whether it is in the hunter's zone of the map (a bar fainter when not, as MH4U's), and its name (the owner: "so
// they are easy to tell apart when there are several"; MH4U's bars have it the same way): the game's own text in the
// game's language (sGameControl *0x1a8ca48 +0xa5: 0 jpn, 1 eng, 2 fre, 3 spa, 4 ger, 5 ita, 6 kor, 7 chT, 8 chS: the
// language index main 0xd359a8 turns into the folders' names), from GUI\06_msg\monsterName_<lang>.gmd by the game's
// tables (presence.c's: the monster id, small << 12 | variant << 8 | em number, to the name's index): none for the
// languages the overlay's font can't draw (Japanese, Korean, Chinese).
//   MHGU_HUNT_LOG=1   (debug) a line per number (the damage, from where, the hit's place or the body's) and per mark
//   MHGU_HUNT_COST=1  (debug) every 10 s: the average and the longest time of this step a frame
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "../config.h"
#include "../hle.h"
#include "../hunt_aids.h"
#include "../kernel.h"
#include "../rt.h"
#include <unistd.h>
#include <fcntl.h>
static int g_equip_class;  // (7 + the weapon model number: the class code the save equipment entries use)
#include "../romfs.h"

#define G_SENEMY      0x1a51fe0u  // sEnemy *: +0x1c the ten monsters
#define G_SCAMERA     0x2326504u  // sCamera * (sFestaCamera)
#define G_GAMECONTROL 0x1a8ca48u  // sGameControl *: +0x4c the town (0xff in a quest), +0x30 our player slot, +0xa5
                                  // the game's language
#define G_SPLAYER     0x1a85b58u  // sPlayer *: +0x1c the four players
#define G_SQUEST      0x1a8ad90u  // sQuest *: +0xa4 the quest being played
#define G_SELECTOR    0x1a8ae38u  // sQuestSelector *: +0xd750 the quest's join count
#define MON_PAIRS     0x1797ea4u  // (monster id, index) x 137: the index is monsterName's string (monster_name)
#define MON_PAIR_COUNT 137
#define CAM_VIEW      0xe0u
#define CAM_PROJ      0x120u
#define EN_INFO       0x1428u
#define EN_JOINTS     0x490u
#define EN_ZONE       0x1054u     // (u8: the zone of the map it is in, a hunter's too)
#define EN_NO_MARK    0x15e9u     // bit 2: never marked
#define EN_STATE      0x73e0u
#define EN_EM         0xb5f4u
#define EN_SMALL      0xb5f7u
#define EN_TAKES_PART 0xb5f9u
#define ST_PLACE      0x40u
#define ST_MARK       0x1c4u
#define ST_HP         0x370u
#define ST_HP_MAX     0x374u
#define ST_HIT        0x4f0u
#define KEEP_LOW      600.0f      // the mark's timer kept between these (10 and 20 s at 60 fps): low, so that turned
#define KEEP_HIGH     1200.0f     // off it can be told from a mark of the game's own (36000, counting down)
#define SLOTS         10

static bool sane(uint32_t a) { return a >= 0x08000000u && a < 0xF0000000u && !(a & 3); }

static struct {
    uint32_t en;       // the monster this slot followed last frame (0: none)
    int hp;            // its health then
    float hit[3];      // its +0x4f0 when it last made a number
    bool marked;       // its mark's timer is ours
    const char *name;  // its name (monster_name), for the game's language name_lang (-1: not looked up yet)
    int name_lang;
    int credit;        // damage of hits shown before the health dropped for them (a party's guest), taken off the
    uint64_t credit_ns;  // next drops until CREDIT_NS after the last such hit
} g_slot[SLOTS];
typedef struct {
    float p[3];
    int value, elem;
    uint32_t id, en;   // (en: the monster, Burst's run)
    uint64_t born, last;
    uint8_t kind, element;
    int8_t crit;
    int hits;
} Num;
static Num g_num[HUNT_NUMBERS];
static int g_nnum;
// ---- the sharpness's colours, from the game's own tables: kireajiData.kad (164 rows of 7 ascending limits: red .. purple) and, per
// weapon type, weaponNNLevelData (a record per (weapon id, level): u32 index, u8 id, u8 level, u8 row ...). The record size is read
// from the file's header (u32 count at +4), so a mod's copy works as the game's. The equipped weapon's (id, level) are in its entry
// the hunter points at (+0x13c4, entry +0x1c: u16 class | level - 1 << 5, u16 id: the save's equipment entry format).
static uint16_t g_kad[256][7];
static int g_kad_n = -1;
static uint8_t *g_lvl;
static size_t g_lvl_n, g_lvl_rec;
static int g_lvl_type = -1;
static uint8_t *file_all(const char *rpath, size_t *len) {
    const char *path = romfs_host_path(rpath);
    FILE *f = path ? fopen(path, "rb") : NULL;
    if (!f) return NULL;
    fseek(f, 0, SEEK_END);
    long size = ftell(f);
    fseek(f, 0, SEEK_SET);
    uint8_t *d = size > 16 && size < (4 << 20) ? malloc((size_t)size) : NULL;
    if (d && fread(d, 1, (size_t)size, f) != (size_t)size) free(d), d = NULL;
    fclose(f);
    if (d) *len = (size_t)size;
    return d;
}
// The 7 limits of the row for (type 0..14, weapon id, level), or NULL
static const uint16_t *sharp_row(int type, int id, int level) {
    if (g_kad_n < 0) {
        size_t n = 0;
        uint8_t *d = file_all("nativeNX/table/kireajiData.kad", &n);
        g_kad_n = 0;
        if (d) {
            uint32_t cnt;
            memcpy(&cnt, d + 4, 4);
            if (cnt > 0 && cnt <= 256 && 8 + (size_t)cnt * 14 <= n) memcpy(g_kad, d + 8, (size_t)cnt * 14), g_kad_n = (int)cnt;
            free(d);
        }
    }
    if (g_kad_n <= 0 || type < 0 || type > 14) return NULL;
    if (g_lvl_type != type) {
        free(g_lvl), g_lvl = NULL, g_lvl_n = g_lvl_rec = 0, g_lvl_type = type;
        char rp[96];
        snprintf(rp, sizeof rp, "nativeNX/table/weapon%02dLevelData.w%02dd", type, type);
        size_t n = 0;
        uint8_t *d = file_all(rp, &n);
        if (d) {
            uint32_t cnt;
            memcpy(&cnt, d + 4, 4);
            if (cnt > 0 && cnt < 20000 && (n - 8) / cnt >= 8) g_lvl = d, g_lvl_n = cnt, g_lvl_rec = (n - 8) / cnt;
            else free(d);
        }
    }
    for (size_t i = 0; g_lvl && i < g_lvl_n; i++) {
        const uint8_t *r = g_lvl + 8 + i * g_lvl_rec;
        if (r[4] == id && r[5] == level && r[6] < g_kad_n) return g_kad[r[6]];
    }
    return NULL;
}

static uint32_t g_next_id = 1;
static HuntView g_view;  // this frame's (huntaids_view)
static bool g_view_any, g_touched;  // (g_touched: something of a quest is remembered, or a timer is ours)
static int g_log = -1;

// ---- the names
typedef struct { char *data; char **str; int n; } Gmd;
static bool gmd_load(Gmd *g, const char *rpath) {  // (presence.c's reader: the GMD's strings in order)
    memset(g, 0, sizeof *g);
    const char *path = romfs_host_path(rpath);
    FILE *f = path ? fopen(path, "rb") : NULL;
    if (!f) return false;
    fseek(f, 0, SEEK_END);
    long size = ftell(f);
    fseek(f, 0, SEEK_SET);
    char *d = size > 0x30 && size < (8 << 20) ? malloc((size_t)size + 1) : NULL;
    bool ok = d && fread(d, 1, (size_t)size, f) == (size_t)size && !memcmp(d, "GMD", 4);
    fclose(f);
    uint32_t n, bytes;
    if (ok) memcpy(&n, d + 0x18, 4), memcpy(&bytes, d + 0x20, 4);
    if (!ok || bytes > (uint32_t)size || n > 0x10000) { free(d); return false; }
    d[size] = 0;
    g->data = d;
    g->str = calloc(n ? n : 1, sizeof *g->str);
    for (char *p = d + size - bytes; g->str && g->n < (int)n && p < d + size; p += strlen(p) + 1) g->str[g->n++] = p;
    return true;
}

static const char *monster_name(uint32_t en) {
    static Gmd names;
    static int lang = -1;
    static const char *const folder[] = {NULL, "eng", "fre", "spa", "ger", "ita"};  // (Latin letters: the font has them)
    uint32_t gc = LD32(G_GAMECONTROL);
    int now = sane(gc) ? LD8(gc + 0xa5) : 1;
    if (now != lang) {
        lang = now;
        free(names.data), free(names.str), memset(&names, 0, sizeof names);
        if (now >= 1 && now <= 5) {
            char path[96];
            snprintf(path, sizeof path, "nativeNX/%s/GUI/06_msg/monsterName_%s.gmd", folder[now], folder[now]);
            if (!gmd_load(&names, path)) LOG("[hunt] no monster names: %s\n", path);
        }
    }
    uint32_t id = LD8(en + EN_EM) | (uint32_t)LD8(en + EN_EM + 1) << 8 | (uint32_t)LD8(en + EN_SMALL) << 12;
    // The pair's index is the monster's row of monsterName (the same 137 rows in every language: Basarios 112, Diablos
    // 114, Bloodbath Diablos 115, Giadrome 122, Valstrax 132). Not the UI number the game keeps for that index (0x182e7f8):
    // it is the row for the first 105 monsters only, and from 112 on another one's (Basarios read as Fatalis, Diablos as
    // Congalala, Giadrome as Barroth, the Village's Valstrax past the list), as 1.0.1 to 1.0.2.6 named them. An empty row
    // (0x57's, 133) is no name.
    for (uint32_t i = 0; i < MON_PAIR_COUNT; i++)
        if (LD32(MON_PAIRS + 8 * i) == id) {
            uint32_t index = LD32(MON_PAIRS + 8 * i + 4);
            const char *name = index < MON_PAIR_COUNT && index < (uint32_t)names.n ? names.str[index] : NULL;
            return name && *name ? name : NULL;
        }
    return NULL;
}

// ---- the quest and the monsters
static bool in_quest(void) {
    uint32_t gc = LD32(G_GAMECONTROL), sq = LD32(G_SQUEST);
    return sane(gc) && LD8(gc + 0x4c) == 0xff && sane(sq) && sane(LD32(sq + 0xa4));
}

static bool hunted_alone(void) {
    uint32_t sp = LD32(G_SPLAYER), sel = LD32(G_SELECTOR);
    int n = 0;
    for (int i = 0; sane(sp) && i < 4; i++) n += sane(LD32(sp + 0x1c + 4u * (uint32_t)i));
    uint32_t joined = sane(sel) ? LD32(sel + 0xd750) : 0;
    return n <= 1 && joined <= 1;
}

static bool large(uint32_t en) { return LD8(en + EN_SMALL) == 0 && LD8(en + EN_TAKES_PART) != 0; }

// The zone of the map the local hunter is in (+0x1054, a monster's too: each zone has its own coordinates, so a number
// is only placed for a monster in the hunter's zone); -1 none
static int hunter_zone(void) {
    uint32_t gc = LD32(G_GAMECONTROL), sp = LD32(G_SPLAYER);
    uint32_t slot = sane(gc) ? LD32(gc + 0x30) : 9, pl = sane(sp) && slot < 4 ? LD32(sp + 0x1c + 4u * slot) : 0;
    return sane(pl) ? LD8(pl + EN_ZONE) : -1;
}

static bool down(uint32_t en, uint32_t info) {
    uint32_t st = LD8(en + EN_STATE);
    return (int32_t)LD32(info + ST_HP) <= 0 || st == 0xb || st == 0xe || (st == 0xc && LD8(en + EN_STATE + 1) == 0xff);
}

// The body's middle: the root joint (the pelvis) when the skeleton reads as measured, else 100 units above the feet
static void body_middle(uint32_t en, uint32_t info, float out[3]) {
    out[0] = LDF(info + ST_PLACE), out[1] = LDF(info + ST_PLACE + 4) + 100.0f, out[2] = LDF(info + ST_PLACE + 8);
    uint32_t n = LD32(en + EN_JOINTS), arr = LD32(en + EN_JOINTS + 4);
    if (n < 3 || n > 512 || !sane(arr)) return;
    for (uint32_t i = 0; i < n && i < 8; i++) {
        uint32_t j = arr + i * 0xa0u;
        if (LD32(j) < 0x00200000u || LD32(j) >= 0x02347000u) return;  // (not a joint)
        if (LD8(j + 0x91) != 0xff) continue;
        float p[3] = {LDF(j + 0x40), LDF(j + 0x44), LDF(j + 0x48)};
        if (isfinite(p[0]) && isfinite(p[1]) && isfinite(p[2]) && LDF(j + 0x4c) == 1.0f &&
            fabsf(p[0] - out[0]) + fabsf(p[2] - out[2]) < 3000.0f)
            out[0] = p[0], out[1] = p[1], out[2] = p[2];
        return;
    }
}

// A number: a new one
static void add_number(uint32_t en, int value, int elem, uint8_t kind, int8_t crit, uint8_t element, const float p[3],
                       uint64_t now) {
    if (g_nnum == HUNT_NUMBERS) memmove(g_num, g_num + 1, sizeof g_num[0] * (HUNT_NUMBERS - 1)), g_nnum--;
    Num *n = &g_num[g_nnum++];
    memset(n, 0, sizeof *n);
    n->p[0] = p[0], n->p[1] = p[1], n->p[2] = p[2];
    n->value = value, n->elem = elem, n->id = g_next_id++, n->en = en, n->born = n->last = now;
    n->kind = kind, n->crit = crit, n->element = element, n->hits = 1;
    static int logged;  // (the first numbers are always logged: what a play's log needs to tell a number made but not drawn from one never made)
    if (logged++ < 40) LOG("[hunt] number %d on %08x (kind %d, crit %d, elem %d)\n", value, en, kind, crit, elem);
}

// ---- the hits (1.0.2: the "By hit" colour, small monsters, a party's guest): what the game's damage step worked out
// for each hit on a monster, read as it is worked out. A hit on a monster, every kind of attacker, goes through
// 0x370968(?, attack, monster, &place; on the stack &place2, ?, &hit): attack +0x6d picks the step (1 the hunters':
// 0x376ad0 their weapons, 0x373a24 shells and shots; 2 another monster's, 0x372bf0; 4 the Palicos', 0x374c0c; else
// 0x371350, raw = attack * motion * the hit zone * ... * the critical multiplier, + the element's, no zone without
// attack +0x30's bits: fixed damage). Each ends with the hit's total (an s16) and
// hands it to 0x29d6f8(monster, part, total, ?), which counts it on the part (its flinch and break), once: hooked here,
// that call shows the step's own floats in the callee-saved VFP registers and its frame (PATHS: by its return address,
// which register holds what, found reading each step), and the monster's health drops by the total in the monster's
// next update (0x297ddc, the parts' totals). The hit zone: 0x2bab60(monster, hit +6) the part's zones (cut, impact,
// shot, fire, water, thunder, ice, dragon), the step's own factor (hz / 100) in s18 (0x371350) or at its frame +0x54
// (the hunters' and the Palicos': 0x36dc6c's or 0x3748a8's); the critical multiplier (1.25, 1, 0.75: the affinity and a
// roll of 100) in s24, s26 (0x372bf0) or at the frame +0x4c (0x37885c's). Seen on the PC (quest 206): the Great
// Sword's hits through 0x376ad0, the Palicos' through 0x374c0c, a Maccao's on another through 0x372bf0. attack +0x30
// (0x371350): 0x8000 a cut or an impact, 0x1 a shot (both take a hit zone), 0x200000 a shell's hit, none of them damage
// with no hit zone (fixed); +0x48 the elements (0x10 fire, 0x20 water, 0x200 thunder, 0x40 ice, 0x80 dragon).
// A hit's number waits for its monster's health to drop (up to HIT_WAIT frames) and shows that drop, split among the
// hits it holds; a hit whose drop doesn't come (a party's guest: the host's game works the health out, T04) shows its
// own total, which a later drop of that monster pays back first (credit), so a hit is never shown twice. Only this
// game's hunters, Palicos and shells are hits here: another hunter's hit in a party drops the health with no hit, a
// plain number as before.
#define FN_HIT_DISPATCH 0x370968u
#define FN_PART_DAMAGE  0x29d6f8u
#define AT_FLAGS        0x30u
#define AT_ELEMENTS     0x48u
#define AT_ZONED        0x8001u
#define AT_SHELL        0x200000u
#define HITS            32
#define HIT_WAIT        12  // (frames: a hit stop holds the monster a few frames before its health drops)
#define CREDIT_NS       3000000000ull
#define WEAK_ZONE       45  // (a weak point; under HARD_ZONE a hard part, where a weapon bounces)
#define HARD_ZONE       25

// Each step's call of 0x29d6f8: its return address; the VFP register of the raw damage, of the element's, of the hit
// zone's factor and of the critical multiplier (-1 none), or the frame's offset of the zone and the critical (0 none)
static const struct {
    uint32_t lr;
    int8_t raw, elem, zone, crit;
    uint8_t zone_sp, crit_sp, hunter;
} PATHS[] = {
    {0x371b74u, 16, 22, 18, 24, 0, 0, 1},       // 0x371350: attack +0x6d 0 (no hit zone without its +0x30 bits: fixed)
    {0x3733bcu, -1, -1, -1, 26, 0, 0, 0},       // 0x372bf0: 2, a monster's attack (another monster)
    {0x37420cu, 18, 20, -1, -1, 0x54, 0x4c, 0}, // 0x373a24: 1, the hunters' shells and shots
    {0x375304u, 16, 20, -1, -1, 0x54, 0x4c, 0}, // 0x374c0c: 4, the Palicos'
    {0x377780u, 16, 20, -1, -1, 0x54, 0x4c, 0}, // 0x376ad0: 1, the hunters' weapons (0x36dc6c's zone, 0x37885c's critical)
};

typedef struct {
    uint32_t en, path;
    float p[3];
    int total, elem, zone;  // (zone: the hit zone the raw damage took, -1 not known)
    uint8_t kind, element;
    int8_t crit;
    int frames;
} Hit;
static Hit g_hit[HITS];
static int g_nhit;
static struct {
    uint32_t en, flags, elements;
    float p[3];
    bool place, on;
    uint8_t by;  // (attack +0x6d: the step it takes)
} g_cur;  // (the hit 0x370968 is working out: hit_part reads it)
static bool g_hooked;

static uint8_t element_of(uint32_t e) {
    return e & 0x10u ? 1 : e & 0x20u ? 2 : e & 0x200u ? 3 : e & 0x40u ? 4 : e & 0x80u ? 5 : 0;
}

static unsigned g_n_disp, g_n_part;  // (calls seen: [hunt] hooks lines tell whether the hit hooks fire at all)
static void hit_part(Cpu *c) {
    g_n_part++;
    uint32_t en = c->r[0], lr = c->r[14];
    int total = (int32_t)c->r[2];
    int p = -1;
    for (int i = 0; i < (int)(sizeof PATHS / sizeof PATHS[0]); i++)
        if (PATHS[i].lr == lr) p = i;
    if (p < 0 && total > 0 && g_cur.on && en == g_cur.en) {
        // A call from a place this has no path for (a weapon's mod puts its own step in: the Definitive Edition's came in at 02d5cfec):
        // taken as a hunter's weapon step (0x376ad0's frame) when it looks like one: the raw damage in s16 is the total, the hit zone's
        // factor is at the frame's +0x54
        float raw = c->v.f[16], zf = LDF(c->r[13] + 0x54);
        if (isfinite(raw) && raw > 0 && fabsf(raw - (float)total) <= fmaxf(2.0f, 0.25f * (float)total) && isfinite(zf) && zf > 0 && zf < 4.0f) {
            for (int i = 0; i < (int)(sizeof PATHS / sizeof PATHS[0]); i++)
                if (PATHS[i].lr == 0x377780u) p = i;
            static int shaped;
            if (p >= 0 && shaped++ < 20)
                LOG("[hunt] hit of %d from %08x read as a weapon's step (raw %.1f, zone %.2f, critical slot %g)\n", total, lr, (double)raw, (double)zf,
                    (double)LDF(c->r[13] + 0x4c));
        }
    }
    if (p < 0 && total > 0) {  // (a call of 0x29d6f8 from a place this has no path for: a weapon's mod, say; its numbers show plain)
        static int unknown;
        if (unknown++ < 40) {
            float s0[8];
            for (int i = 0; i < 8; i++) s0[i] = LDF(c->r[13] + 0x40 + 4 * (uint32_t)i);
            LOG("[hunt] hit of %d on %08x from an unknown place, lr %08x, cur.on %d, vfp s16..s26: %g %g %g %g %g %g, sp+0x40..: %g %g %g %g\n", total, en, lr,
                g_cur.on, (double)c->v.f[16], (double)c->v.f[18], (double)c->v.f[20], (double)c->v.f[22], (double)c->v.f[24], (double)c->v.f[26], (double)s0[0], (double)s0[4], (double)s0[5], (double)s0[7]);
        }
    }
    if (g_cur.on && en == g_cur.en && total > 0 && p >= 0 && g_nhit < HITS) {
        float raw = PATHS[p].raw >= 0 ? c->v.f[PATHS[p].raw] : (float)total;
        float elem = PATHS[p].elem >= 0 ? c->v.f[PATHS[p].elem] : 0.0f;
        if (!(raw >= 0 && elem >= 0 && raw + elem > 0) || !isfinite(raw + elem)) raw = (float)total, elem = 0;
        float zone = -1, crit = 1;
        if (PATHS[p].zone >= 0 && (g_cur.flags & AT_ZONED)) zone = c->v.f[PATHS[p].zone] * 100.0f;
        else if (PATHS[p].zone_sp) zone = LDF(c->r[13] + PATHS[p].zone_sp) * 100.0f;
        if (PATHS[p].crit >= 0) crit = c->v.f[PATHS[p].crit];
        else if (PATHS[p].crit_sp) crit = LDF(c->r[13] + PATHS[p].crit_sp);
        Hit *h = &g_hit[g_nhit++];
        memset(h, 0, sizeof *h);
        h->en = en, h->path = lr, h->total = total;
        h->elem = (int)lrintf((float)total * elem / (raw + elem));
        h->zone = zone >= 0 && zone < 400 ? (int)lrintf(zone) : -1;
        if (!(crit >= 0.5f && crit <= 1.5f)) crit = 1;  // (not a multiplier: the frame is not the one read)
        h->crit = crit >= 1.2f && crit <= 1.6f ? 1 : crit >= 0.6f && crit <= 0.8f ? -1 : 0;  // (1.25 a critical, 0.75 a negative affinity's; other values are not either)
        h->element = h->elem > 0 ? element_of(g_cur.elements) : 0;
        h->kind = PATHS[p].hunter && !(g_cur.flags & (AT_ZONED | AT_SHELL)) ? HUNT_HIT_FIXED
                  : PATHS[p].hunter && (g_cur.flags & AT_SHELL)               ? HUNT_HIT_FIXED
                  : h->zone >= WEAK_ZONE                                      ? HUNT_HIT_WEAK
                  : h->zone >= 0 && h->zone < HARD_ZONE                       ? HUNT_HIT_HARD
                                                                              : HUNT_HIT_NORMAL;
        if (g_cur.place) memcpy(h->p, g_cur.p, sizeof h->p);
        else body_middle(en, LD32(en + EN_INFO), h->p);
        static int auto_log;  // (the first hits are always logged: what a play's log needs to tell the critical read from a hit not read)
        if (g_log > 0 || auto_log++ < 80)
            LOG("[hunt] hit on %08x: %d (raw %.1f, element %.1f of %x), zone %d, critical %.2f, flags %08x, kind %d by %08x: %s\n",
                en, total, raw, elem, g_cur.elements, h->zone, crit, g_cur.flags, g_cur.by, lr,
                (const char *[]){"plain", "normal", "a weak point", "hard", "fixed"}[h->kind]);
    }
    fnhook_call_original(c, FN_PART_DAMAGE);
}

static void hit_dispatch(Cpu *c) {
    g_n_disp++;
    __typeof__(g_cur) before = g_cur;
    uint32_t atk = c->r[1], en = c->r[2], at = c->r[3];
    g_cur.on = config_live_damage_numbers() && sane(atk) && sane(en);
    // (tests only: the test save's weapons have no affinity and no element) MHGU_HUNT_TEST_AFFINITY=<-100..100> the
    // hunter's own hits' affinity (attack +0x90; +0x32 bit 1 lets a hit roll it), MHGU_HUNT_TEST_ELEMENT=<the +0x48 bit,
    // hex>:<its attack> (e.g. 10:300 fire 30): the game works them out with these
    static const char *aff = (const char *)-1, *ele;
    if (aff == (const char *)-1) aff = getenv("MHGU_HUNT_TEST_AFFINITY"), ele = getenv("MHGU_HUNT_TEST_ELEMENT");
    if ((aff || ele) && sane(atk) && LD8(atk + 0x6d) == 1) {  // (the hunters')
        if (aff) ST16(atk + 0x90, (uint16_t)atoi(aff)), ST8(atk + 0x32, LD8(atk + 0x32) | 2);
        if (ele && strchr(ele, ':'))
            ST32(atk + AT_ELEMENTS, LD32(atk + AT_ELEMENTS) | (uint32_t)strtoul(ele, NULL, 16)),
                ST16(atk + 0x50, (uint16_t)atoi(strchr(ele, ':') + 1));
    }
    if (g_cur.on) {
        g_cur.en = en, g_cur.flags = LD32(atk + AT_FLAGS), g_cur.elements = LD32(atk + AT_ELEMENTS);
        g_cur.by = LD8(atk + 0x6d);
        g_cur.place = sane(at);
        if (g_cur.place) {
            memcpy(g_cur.p, G2H(at), sizeof g_cur.p);
            g_cur.place = isfinite(g_cur.p[0]) && isfinite(g_cur.p[1]) && isfinite(g_cur.p[2]);
        }
    }
    fnhook_call_original(c, FN_HIT_DISPATCH);
    g_cur = before;
}

// The hits on en waiting for its health: the drop shared among them (by their totals), each a number. Returns what
// of the drop they didn't take (none: they took it all)
static int hits_take(uint32_t en, int drop, uint64_t now) {
    int sum = 0, n = 0;
    for (int i = 0; i < g_nhit; i++)
        if (g_hit[i].en == en) sum += g_hit[i].total, n++;
    if (!n) return drop;
    int left = drop, seen = 0;
    for (int i = 0; i < g_nhit;) {
        Hit *h = &g_hit[i];
        if (h->en != en) { i++; continue; }
        int v = ++seen == n ? left : (int)((int64_t)drop * h->total / sum);
        left -= v;
        int e = h->total > 0 ? (int)((int64_t)v * h->elem / h->total) : 0;
        add_number(en, v - e, e, h->kind, h->crit, h->element, h->p, now);
        if (g_log > 0) LOG("[hunt] monster %08x: -%d for its hit of %d (%d of them)\n", en, v, h->total, n);
        memmove(h, h + 1, sizeof *h * (size_t)(--g_nhit - i));
    }
    return 0;
}

// Hits whose health didn't drop in HIT_WAIT frames (a party's guest): their own totals, owed to the next drops
static void hits_age(uint64_t now) {
    for (int i = 0; i < g_nhit;) {
        Hit *h = &g_hit[i];
        if (++h->frames <= HIT_WAIT) { i++; continue; }
        add_number(h->en, h->total - h->elem, h->elem, h->kind, h->crit, h->element, h->p, now);
        for (int k = 0; k < SLOTS; k++)
            if (g_slot[k].en == h->en) {
                if (now >= g_slot[k].credit_ns + CREDIT_NS) g_slot[k].credit = 0;
                g_slot[k].credit += h->total, g_slot[k].credit_ns = now;
            }
        if (g_log > 0) LOG("[hunt] monster %08x: its hit of %d shown with no drop of its health\n", h->en, h->total);
        memmove(h, h + 1, sizeof *h * (size_t)(--g_nhit - i));
    }
}

static void hits_hook(void) {
    if (g_hooked) return;
    g_hooked = true;
    LOG("[hunt] hit hooks set: dispatch %08x, part damage %08x\n", FN_HIT_DISPATCH, FN_PART_DAMAGE);
    fnhook_set(FN_HIT_DISPATCH, hle_register("huntaids:hit", hit_dispatch));
    fnhook_set(FN_PART_DAMAGE, hle_register("huntaids:part", hit_part));
}

// The mark's timer: ours kept (on), or ours taken back (off)
static void mark(int k, uint32_t en, uint32_t info, bool on) {
    float t = LDF(info + ST_MARK);
    if (on) {
        if (!(t < KEEP_LOW) || (LD8(en + EN_NO_MARK) & 4) || down(en, info)) return;
        STF(info + ST_MARK, KEEP_HIGH);
        if (!g_slot[k].marked && g_log) LOG("[hunt] monster %08x marked on the map (its timer was %.0f)\n", en, t);
        g_slot[k].marked = true;
    } else if (g_slot[k].marked) {
        if (t > 0 && t <= KEEP_HIGH) STF(info + ST_MARK, 0.0f);
        g_slot[k].marked = false;
        if (g_log) LOG("[hunt] monster %08x: our mark taken back (its timer was %.0f)\n", en, t);
    }
}

// Every mark of ours taken back (the option turned off, a party): the slots' monsters, if they are still there
static void unmark_all(void) {
    uint32_t sen = LD32(G_SENEMY);
    for (int k = 0; k < SLOTS; k++) {
        if (!g_slot[k].marked) continue;
        uint32_t en = sane(sen) ? LD32(sen + 0x1c + 4u * (uint32_t)k) : 0, info = sane(en) ? LD32(en + EN_INFO) : 0;
        if (en == g_slot[k].en && sane(info)) mark(k, en, info, false);
        g_slot[k].marked = false;
    }
}

static void forget(void) {
    memset(g_slot, 0, sizeof g_slot);
    g_nnum = g_nhit = 0;
    g_touched = false;
}

// p (world) on the game's picture this frame: x, y 0..1 from its left and top; false behind the camera
static bool project(const float v[16], const float pr[16], const float p[3], float *x, float *y) {
    float e[4], c[4];
    for (int j = 0; j < 4; j++) e[j] = p[0] * v[j] + p[1] * v[4 + j] + p[2] * v[8 + j] + v[12 + j];
    for (int j = 0; j < 4; j++) c[j] = e[0] * pr[j] + e[1] * pr[4 + j] + e[2] * pr[8 + j] + e[3] * pr[12 + j];
    if (!(c[3] > 1.0f)) return false;
    *x = (c[0] / c[3] + 1.0f) * 0.5f, *y = (1.0f - c[1] / c[3]) * 0.5f;
    return isfinite(*x) && isfinite(*y);
}

static float hud_f(uint32_t a) {  // (a float of the hunter's block, -1 when it is not a number)
    float f;
    uint32_t u = LD32(a);
    memcpy(&f, &u, 4);
    return isfinite(f) ? f : -1.f;
}
static int hud_b(uint32_t a) { return (int)LD8(a); }
static float hud_f2(uint32_t u) {
    float f;
    memcpy(&f, &u, 4);
    return f;
}


// ---- the game's table of item icon colours, found in its own memory: the item's colour number (itemData.itm +17) is an index into a table
// of colours the game's bar tints the icon with. Entry 2 is orange (about 230,150,85) and entry 3 lavender (150,180,245) in a recording of
// the bar, so the scan looks for those two next to each other, in a table of bytes (3 or 4 per entry, either order) or of floats, and logs
// where, with the entries round it ([iconcol]). The pages are copied through a pipe: one that is not mapped is skipped, not a crash.
static bool icon_near(const uint8_t *e, int ord, int r, int g, int b, int tol) {  // ord 0: e is r,g,b; 1: b,g,r
    const int x = ord ? e[2] : e[0], y = e[1], z = ord ? e[0] : e[2];
    return abs(x - r) <= tol && abs(y - g) <= tol && abs(z - b) <= tol;
}
static bool icon_nearf(const uint8_t *e, float scale, int r, int g, int b, int tol) {
    float f[3];
    memcpy(f, e, 12);
    for (int i = 0; i < 3; i++)
        if (!(f[i] >= 0.f && f[i] <= 256.f)) return false;
    return fabsf(f[0] * scale - r) <= tol && fabsf(f[1] * scale - g) <= tol && fabsf(f[2] * scale - b) <= tol;
}
__attribute__((unused)) static void iconcol_scan(void) {
    static bool done;
    if (done) return;
    done = true;
    int fds[2];
    if (pipe(fds) != 0) return;
    fcntl(fds[0], F_SETFL, O_NONBLOCK);
    fcntl(fds[1], F_SETFL, O_NONBLOCK);
    enum { PAGE = 4096, WIN = 64, LO = 0x00100000, HI = 0x02900000 };
    static uint8_t buf[WIN * PAGE + 64];
    int found = 0;
    for (uint32_t a = LO; a < HI && found < 12; a += WIN * PAGE) {
        size_t have = 0;
        bool all = true;
        for (int pg = 0; pg < WIN; pg++) {
            uint8_t *dst = buf + (size_t)pg * PAGE;
            ssize_t w = write(fds[1], G2H(a + (uint32_t)pg * PAGE), PAGE);
            size_t got = 0;
            if (w == PAGE)
                while (got < PAGE) {
                    ssize_t n = read(fds[0], dst + got, PAGE - got);
                    if (n <= 0) break;
                    got += (size_t)n;
                }
            if (got != PAGE) memset(dst, 0, PAGE), all = false;
            else have += PAGE;
        }
        (void)all;
        if (!have) continue;
        const size_t len = WIN * PAGE - 64;
        for (size_t o = 0; o < len && found < 12; o += 4) {
            const uint8_t *e = buf + o;
            // bytes, 3 and 4 per entry, entry 2 at e+2*s, entry 3 at e+3*s
            for (int s = 3; s <= 4 && found < 12; s++)
                for (int ord = 0; ord < 2 && found < 12; ord++)
                    if (icon_near(e + 2 * s, ord, 230, 150, 85, 16) && icon_near(e + 3 * s, ord, 150, 180, 245, 16)) {
                        LOG("[iconcol] bytes x%d %s at %08x (entry 0):", s, ord ? "bgr" : "rgb", (unsigned)(a + o));
                        for (int k = 0; k < 12; k++) LOG(" %02x%02x%02x%02x", e[k * s], e[k * s + 1], e[k * s + 2], s == 4 ? e[k * s + 3] : 0);
                        LOG("\n");
                        found++;
                    }
            // floats, 3 (12 bytes), 4 (16 bytes) per entry, 0..1 or 0..255
            if (o + 4 * 16 + 12 < len)
                for (int s = 12; s <= 16 && found < 12; s += 4)
                    for (int sc = 0; sc < 2 && found < 12; sc++) {
                        const float scale = sc ? 1.f : 255.f;
                        if (icon_nearf(e + 2 * s, scale, 230, 150, 85, 16) && icon_nearf(e + 3 * s, scale, 150, 180, 245, 16)) {
                            LOG("[iconcol] floats x%d (%s) at %08x (entry 0):", s / 4, sc ? "0..255" : "0..1", (unsigned)(a + o));
                            for (int k = 0; k < 12; k++) {
                                float f[3];
                                memcpy(f, e + k * s, 12);
                                LOG(" %.3f,%.3f,%.3f", f[0], f[1], f[2]);
                            }
                            LOG("\n");
                            found++;
                        }
                    }
        }
    }
    close(fds[0]);
    close(fds[1]);
    LOG("[iconcol] scan done, %d table(s) found\n", found);
}

// ---- the item bag, for the radial menu: the pouch's (id, quantity) u16 pairs at +0x1a of the object that 0x01a584b8 points at (its
// first word is the vtable 0x0193f5f8; found by the log's [bag] search, checked by [bagnow]); the pair's index is the pouch slot the
// item bar selects (hunter + 0x3298). itemData.itm (44-byte records) says what is usable (byte 12) and a whetstone (icon 0x2a);
// the names are the item text's (nativeNX/<lang>/table/itemData_<lang>.gmd, the name of item n at string 2n)
static HuntBagItem g_bag[10];
static int g_bag_n, g_bag_sel = -1;
static uint8_t *g_itm;
static size_t g_itm_n;
static Gmd g_item_names;
static int g_item_lang = -1;
int hunt_bag_items(HuntBagItem out[10]) {
    memcpy(out, g_bag, sizeof g_bag);
    return g_bag_n;
}
int hunt_bag_selected(void) { return g_bag_sel; }
// the item bar (ItemBarHud): the usable items in pouch order, the selected one and its neighbours (the bar's left end is the empty place)
static HuntBagItem g_bar[3];
static int g_bar_on;
int hunt_bar_items(HuntBagItem out[3]) {  // prev, current, next; slot -1 where none; returns 1 when the bar is to be drawn
    memcpy(out, g_bar, sizeof g_bar);
    return g_bar_on;
}
static void bag_update(uint64_t now) {
    static uint64_t next;
    if (!config_live_item_radial() && !config_live_item_bar_hud()) {
        g_bag_n = 0, g_bar_on = 0;
        return;
    }
    if (now < next) return;
    next = now + 100000000ull;
    HuntBagItem b[10], all[24];
    for (int i = 0; i < 10; i++) b[i].slot = -1, b[i].id = b[i].qty = b[i].icon = b[i].colour = 0, b[i].name[0] = 0;
    for (int i = 0; i < 24; i++) all[i].slot = -1;
    int n = 0;
    bool bar = false;
    g_bag_sel = -1;
    if (in_quest()) {
        uint32_t pw = LD32(0x2326f48u), hunter = sane(pw) ? LD32(pw + 0x58) : 0;
        if (sane(hunter)) {
            const uint32_t sel = LD16(hunter + 0x3298);
            g_bag_sel = sel < 24 ? (int)sel : -1;
        }
        if (!g_itm) {
            size_t len = 0;
            g_itm = file_all("nativeNX/table/itemData.itm", &len);
            g_itm_n = g_itm ? len : 0;
        }
        uint32_t gc = LD32(G_GAMECONTROL);
        int lang = sane(gc) ? LD8(gc + 0xa5) : 1;
        if (lang != g_item_lang) {
            static const char *const folder[] = {NULL, "eng", "fre", "spa", "ger", "ita"};
            g_item_lang = lang;
            free(g_item_names.data), free(g_item_names.str), memset(&g_item_names, 0, sizeof g_item_names);
            if (lang >= 1 && lang <= 5) {
                char path[96];
                snprintf(path, sizeof path, "nativeNX/%s/table/itemData_%s.gmd", folder[lang], folder[lang]);
                if (!gmd_load(&g_item_names, path)) LOG("[bag] no item names: %s\n", path);
            }
        }
        uint32_t o = LD32(0x01a584b8u);
        const uint32_t count = g_itm ? (uint32_t)((g_itm_n - 8) / 44) : 0;
        if (sane(o) && LD32(o) == 0x0193f5f8u && count) {
            int whet = -1;
            for (int i = 0; i < 24; i++) {
                const uint32_t id = LD16(o + 0x1a + 4u * (uint32_t)i), qty = LD16(o + 0x1c + 4u * (uint32_t)i);
                if (!id || !qty || id >= count) continue;
                const uint8_t *r = g_itm + 8 + (size_t)id * 44;
                if (r[12] != 1) continue;  // (not usable: a map, a material)
                all[i].slot = i, all[i].id = (int)id, all[i].qty = (int)qty, all[i].icon = r[16], all[i].colour = r[17];
                snprintf(all[i].name, sizeof all[i].name, "%s", 2 * id < (uint32_t)g_item_names.n ? g_item_names.str[2 * id] : "?");
                for (char *c = all[i].name; *c; c++)
                    if (*c == '\r' || *c == '\n') *c = ' ';
                const bool stone = r[16] == 0x2a;
                HuntBagItem *d = stone ? (whet < 0 ? &b[9] : NULL) : (n < 9 ? &b[n] : NULL);
                if (!d) continue;
                d->slot = i, d->id = (int)id, d->qty = (int)qty, d->icon = r[16], d->colour = r[17];
                snprintf(d->name, sizeof d->name, "%s", 2 * id < (uint32_t)g_item_names.n ? g_item_names.str[2 * id] : "?");
                for (char *c = d->name; *c; c++)
                    if (*c == '\r' || *c == '\n') *c = ' ';
                if (stone) whet = i;
                else n++;
            }
        }
    }
    {  // the item bar: not for a bow or a bowgun (their bar holds the ammo and coatings list too: the game's stays)
        HuntBagItem br[3];
        for (int i = 0; i < 3; i++) br[i].slot = -1, br[i].name[0] = 0;
        bool ranged = false;
        uint32_t pw = LD32(0x2326f48u), hunter = in_quest() && sane(pw) ? LD32(pw + 0x58) : 0;
        if (sane(hunter)) {
            const uint32_t sp = LD32(hunter + 0x2708);
            if (sane(sp)) {
                char nm[24];
                for (int i = 0; i < 23; i++) nm[i] = (char)LD8(sp + 8 + (uint32_t)i);
                nm[23] = 0;
                const char *q = strrchr(nm, 'w');
                if (q && q[1] >= '0' && q[1] <= '9' && q[2] >= '0' && q[2] <= '9') {
                    const int t = (q[1] - '0') * 10 + (q[2] - '0');
                    ranged = t == 4 || t == 6 || t == 10;
                }
            }
            bar = config_live_item_bar_hud() && !ranged && g_bag_sel >= -1 && g_itm;
            if (g_bag_sel >= 0 && all[g_bag_sel].slot >= 0) br[1] = all[g_bag_sel];
            for (int i = g_bag_sel - 1; i >= 0; i--)
                if (all[i].slot >= 0) { br[0] = all[i]; break; }
            for (int i = g_bag_sel + 1; i < 24; i++)
                if (all[i].slot >= 0) { br[2] = all[i]; break; }
            if (g_bag_sel < 0)  // (on the empty place at the left end: the first item is next)
                for (int i = 0; i < 24; i++)
                    if (all[i].slot >= 0) { br[2] = all[i]; break; }
        }
        memcpy(g_bar, br, sizeof br);
        g_bar_on = bar;
    }
    memcpy(g_bag, b, sizeof b);
    g_bag_n = 0;
    for (int i = 0; i < 10; i++) g_bag_n += b[i].slot >= 0;
}

// ---- the map (MapHud). The game reads each map's picture (HD_map_NNdn) and each area's (HD_mNNaMMdn) from its romfs when a quest loads:
// the storage service tells here which file it reads (hunt_note_file, the service's thread); the last map read is the quest's. The hunter's place
// is the hunter block's (+0x190 east, +0x198 south, in the game's units), his direction taken from how he moves. The picture is a sketch, not to
// scale: where it lies on it is the hunter's place within the box of every place seen on that map (at least MAP_MIN_SPAN wide), until the game's own
// per-map data is read ("[mappos]" in the log keeps the boxes for that)
#define MAP_MIN_SPAN 5200.0f
static uint64_t g_mon_t0;  // (the monster log's clock, below)
static volatile int g_map_file = -1, g_map_area_file = -1;
static volatile uint64_t g_map_file_ns;
// Which map a quest is on: the game reads that map's files when it loads the quest. Any of them says it: the stage's archive (arc/stage/m02d/a03.arc),
// its picture (HD_map_02dn, HD_m02a03dn) or its layout (GUI/01_quest/map/m02/...). The last read wins; the log shows what was read (a few lines a quest)
static int two_digits(const char *p) { return p[0] >= '0' && p[0] <= '9' && p[1] >= '0' && p[1] <= '9' ? (p[0] - '0') * 10 + (p[1] - '0') : -1; }
void hunt_note_file(const char *path) {
    int map = -1, area = -1;
    if (strstr(path, "HD_load") || strstr(path, "HD_download")) {  // (the loading screens' pictures: when the game reads them says when a loading screen begins)
        static int shown;
        if (shown++ < 60) LOG("[load] t=%.1f the game reads %s\n", (double)plat_now_ns() / 1e9, path);
    }
    const char *m;
    if ((m = strstr(path, "arc/stage/")) && !strstr(path, "map_com") && !strstr(path, "table/")) {
        m += 10;
        if (!strncmp(m, "mapUI/", 6)) m += 6;
        if (m[0] == 'm' && (map = two_digits(m + 1)) >= 0 && (m[3] == 'd' || m[3] == 'n') && m[4] == '/' && m[5] == 'a') area = two_digits(m + 6);
        else map = -1;
    } else if ((m = strstr(path, "HD_map_")) && m[9] == 'd' && m[10] == 'n' && !strstr(m + 11, "_t0")) {
        map = two_digits(m + 7);
    } else if ((m = strstr(path, "HD_m")) && m[4] >= '0' && m[4] <= '9' && m[6] == 'a' && m[9] == 'd') {
        map = two_digits(m + 4), area = two_digits(m + 7);
    } else if ((m = strstr(path, "01_quest/map/m")) && (map = two_digits(m + 14)) >= 0 && m[16] == '/' && !strncmp(m + 17, "m", 1) && m[20] == 'a')
        area = two_digits(m + 21);
    if (map < 1 || map > 40) return;
    if (map != g_map_file || (area >= 0 && area != g_map_area_file)) {
        LOG("[mapfile] t=%.2f map %d area %d (%s)\n", g_mon_t0 ? (double)(plat_now_ns() - g_mon_t0) / 1e9 : -1.0, map, area, path);
    }
    g_map_file = map, g_map_file_ns = plat_now_ns();
    if (area >= 0) g_map_area_file = area;
}
// Where the hunter lies on an area's picture is his place within the area's box. A box only grown by walking puts him in the middle of the picture
// on arrival and shifts him as it grows, so each area starts from the extent seen in the logs ([mappos]: the entrance to the exit and what lay in
// between) and from what earlier plays learned (mhgu-mapbox.txt next to the settings file: the boxes, saved when they grow).
static const struct { int8_t map, area; int16_t x0, x1, z0, z1; } MAP_SEED[] = {  // (the game's units; east, south)
    {1, 0, 700, 2260, -1520, 800},   {1, 1, -150, 4820, 1820, 3990}, {1, 2, -3460, 4720, -2310, 470},
    {1, 4, -2950, 180, -3720, 1030}, {9, 0, -740, 1300, -1300, 470}, {9, 1, -1990, 3410, -2100, 4280},
};
static float g_box[100][16][4];  // per map and area: min/max of the east and south seen (the game's positions are each area's own)
static bool g_box_ready, g_box_dirty;
static uint64_t g_box_saved_ns;
static float g_box_saved[100][16][4];
static bool box_file(char *path, size_t n) {
    char ini[512];
    config_path(ini, sizeof ini);
    const char *slash = strrchr(ini, '/');
    if (!slash) slash = strrchr(ini, '\\');
    size_t dir = slash ? (size_t)(slash - ini) + 1 : 0;
    if (dir + 20 >= n) return false;
    memcpy(path, ini, dir);
    strcpy(path + dir, "mhgu-mapbox.txt");
    return true;
}
static void box_load(void) {
    g_box_ready = true;
    for (size_t i = 0; i < sizeof MAP_SEED / sizeof MAP_SEED[0]; i++) {
        float *b = g_box[MAP_SEED[i].map][MAP_SEED[i].area];
        b[0] = MAP_SEED[i].x0, b[1] = MAP_SEED[i].x1, b[2] = MAP_SEED[i].z0, b[3] = MAP_SEED[i].z1;
    }
    char path[640];
    FILE *f = box_file(path, sizeof path) ? fopen(path, "r") : NULL;
    if (f) {
        int m, a, n = 0;
        float x0, x1, z0, z1;
        while (fscanf(f, "%d %d %f %f %f %f", &m, &a, &x0, &x1, &z0, &z1) == 6) {
            if (m < 0 || m >= 100 || a < 0 || a >= 16 || !(x1 >= x0 && z1 >= z0) || x1 - x0 > 20000.f || z1 - z0 > 20000.f) continue;
            float *b = g_box[m][a];  // (the saved one only widens a seed: a box never shrinks)
            if (b[0] == 0.f && b[1] == 0.f && b[2] == 0.f && b[3] == 0.f) b[0] = x0, b[1] = x1, b[2] = z0, b[3] = z1;
            else b[0] = fminf(b[0], x0), b[1] = fmaxf(b[1], x1), b[2] = fminf(b[2], z0), b[3] = fmaxf(b[3], z1);
            n++;
        }
        fclose(f);
        LOG("[mappos] %d saved area boxes read from %s\n", n, path);
    }
    memcpy(g_box_saved, g_box, sizeof g_box);
}
static void box_save(uint64_t now) {
    if (!g_box_dirty || now < g_box_saved_ns + 30000000000ull) return;
    g_box_dirty = false, g_box_saved_ns = now;
    char path[640];
    FILE *f = box_file(path, sizeof path) ? fopen(path, "w") : NULL;
    if (!f) return;
    for (int m = 0; m < 100; m++)
        for (int a = 0; a < 16; a++) {
            const float *b = g_box[m][a];
            if (b[0] != 0.f || b[1] != 0.f || b[2] != 0.f || b[3] != 0.f) fprintf(f, "%d %d %.0f %.0f %.0f %.0f\n", m, a, b[0], b[1], b[2], b[3]);
        }
    fclose(f);
    memcpy(g_box_saved, g_box, sizeof g_box);
}
static void map_update(HuntView *v, uint64_t now) {
    if (!g_box_ready) box_load();
    float(*box_)[16][4] = g_box;
    static float px, pz, dir_x, dir_z, heading;
    static uint64_t log_next, combat_until;
    memset(&v->map, 0, sizeof v->map);
    if (!config_live_map_hud() || g_map_file < 0 || g_map_file >= 100) return;
    uint32_t pw = LD32(0x2326f48u), hunter = sane(pw) ? LD32(pw + 0x58) : 0;
    if (!sane(hunter)) return;
    float e, so;
    uint32_t be = LD32(hunter + 0x190), bs = LD32(hunter + 0x198);
    memcpy(&e, &be, 4), memcpy(&so, &bs, 4);
    if (!(fabsf(e) < 20000.f && fabsf(so) < 20000.f)) return;
    // The area he is in: the game reads an area's archive before he gets there (the next area is loaded while he walks the last metres), so the
    // last archive read is where he goes next; he is there when his position jumps (each area has its own coordinates, he appears at its entrance)
    static int cur_area = -1, cur_map = -1;
    static float last_e, last_so;
    static uint64_t jump_ns;  // (when his position jumped with no new archive read yet: the read can come a little after the jump)
    if (cur_map != g_map_file) cur_map = g_map_file, cur_area = g_map_area_file, last_e = e, last_so = so, jump_ns = 0;
    const bool jumped = (e - last_e) * (e - last_e) + (so - last_so) * (so - last_so) > 1800.f * 1800.f;
    if (jumped) jump_ns = now;
    if (jump_ns && g_map_area_file != cur_area) {
        LOG("[mapfile] he changes area: %d -> %d (position %.0f %.0f -> %.0f %.0f)\n", cur_area, g_map_area_file, last_e, last_so, e, so);
        cur_area = g_map_area_file, jump_ns = 0;
    } else if (jump_ns && now > jump_ns + 12000000000ull) jump_ns = 0;  // (no new area came: a fast move within the area)
    last_e = e, last_so = so;
    if (jump_ns) {  // (waiting for the new area's archive: nothing is drawn or learned from this place yet)
        v->map.ok = false;
        return;
    }
    const int ar = cur_area >= 0 && cur_area < 16 ? cur_area : 0;
    float *b = box_[g_map_file][ar];
    if (b[0] == 0.f && b[1] == 0.f && b[2] == 0.f && b[3] == 0.f) b[0] = b[1] = e, b[2] = b[3] = so;
    float was[4] = {b[0], b[1], b[2], b[3]};
    b[0] = fminf(b[0], e), b[1] = fmaxf(b[1], e), b[2] = fminf(b[2], so), b[3] = fmaxf(b[3], so);
    if (b[0] < was[0] - 40.f || b[1] > was[1] + 40.f || b[2] < was[2] - 40.f || b[3] > was[3] + 40.f) g_box_dirty = true;  // (grown enough to keep)
    box_save(now);
    const float dx = e - px, dz = so - pz;
    if (dx * dx + dz * dz > 4.0f) {  // (moved: the direction he walks, smoothed)
        dir_x += (dx - dir_x) * .35f, dir_z += (dz - dir_z) * .35f;
        heading = atan2f(dir_x, -dir_z);
        px = e, pz = so;
    }
    float cx = (b[0] + b[1]) * .5f, cz = (b[2] + b[3]) * .5f;
    // (the area's picture is square and keeps the scale of both ways, so one span for both: the longer side of the box)
    float sx = fmaxf(fmaxf((b[1] - b[0]) * 1.08f, (b[3] - b[2]) * 1.08f), MAP_MIN_SPAN), sz = sx;
    bool fight = false;
    for (int i = 0; i < v->nbar; i++) fight = fight || (v->bar[i].here && (v->bar[i].state & HUNT_ST_RAGE));
    if (fight || v->nnum) combat_until = now + 8000000000ull;
    v->map.ok = true, v->map.id = g_map_file, v->map.area = cur_area;
    v->map.u = fminf(fmaxf(.5f + (e - cx) / sx, 0.f), 1.f), v->map.v = fminf(fmaxf(.5f + (so - cz) / sz, 0.f), 1.f);
    v->map.heading = heading, v->map.combat = now < combat_until;
    if (now >= log_next) {
        log_next = now + 10000000000ull;
        LOG("[mappos] map %d area %d (file %d) pos %.1f %.1f box x %.0f..%.0f z %.0f..%.0f\n", g_map_file, cur_area, g_map_area_file, e, so, b[0], b[1], b[2], b[3]);
    }
}

static void step(uint64_t now) {
    bool map = config_live_monsters_on_map(), numbers = config_live_damage_numbers(), bars = config_live_monster_bars();
    const bool hud = config_live_hunter_hud() != 0;
    g_view_any = false;
    bag_update(now);
    if (!map && !numbers && !bars && !hud) {
        if (g_touched) {  // (all turned off: our marks back, the rest forgotten, once)
            unmark_all();
            forget();
        }
        return;
    }
    if (!in_quest()) {
        if (g_touched) forget();
        return;
    }
    g_touched = true;
    if (g_log < 0) g_log = getenv("MHGU_HUNT_LOG") ? atoi(getenv("MHGU_HUNT_LOG")) : 0;
    bool alone = map && hunted_alone();
    int zone = numbers || bars ? hunter_zone() : -1;
    uint32_t gc = LD32(G_GAMECONTROL);
    int lang = sane(gc) ? LD8(gc + 0xa5) : 1;  // (the game's language: the names looked up again when it changes)
    uint32_t sen = LD32(G_SENEMY);
    HuntView *v = &g_view;
    v->nnum = v->nbar = 0;
    memset(&v->hunter, 0, sizeof v->hunter);
    v->hunter.sh_level = -1;
    v->clock_left = v->clock_total = -1.f;
    if (hud) {  // the quest's clock: sQuest + 0x1c counts the frames left down (60 a second: 180000 at the start of a 50 minute quest)
        static uint32_t qmost;
        const uint32_t sq = LD32(G_SQUEST);
        const uint32_t fr = sane(sq) ? LD32(sq + 0x1c) : 0;
        if (fr > 0 && fr <= 0x400000u) {
            if (fr > qmost || qmost - fr > 0x400000u) qmost = fr;
            v->clock_left = (float)fr / 60.f, v->clock_total = (float)qmost / 60.f;
        } else
            qmost = 0;
    }
    if (hud) {  // (the hunter's block: the places were found in a play's log, see hud_log)
        uint32_t pw = LD32(0x2326f48u), obj = sane(pw) ? LD32(pw + 0x58) : 0;
        HuntHunter *H = &v->hunter;
        if (sane(obj)) {
            const int hp = (int16_t)LD16(obj + 0x13D6), most = (int16_t)LD16(obj + 0x13D8), red = (int16_t)LD16(obj + 0x13DA);
            if (most > 0 && most <= 400 && hp >= 0 && hp <= most) H->hp_ok = true, H->hp = hp, H->hp_max = most, H->hp_red = red >= hp && red <= most ? red : hp;
            float st, stm;
            uint32_t w = LD32(obj + 0x13E0), wm = LD32(obj + 0x13E4);
            memcpy(&st, &w, 4), memcpy(&stm, &wm, 4);
            if (stm >= 100.f && stm <= 3000.f && st >= 0.f && st <= stm * 1.01f) H->st_ok = true, H->st = st, H->st_max = stm;
            const int sh = (int32_t)LD32(obj + 0x2774), shm = (int32_t)LD32(obj + 0x2778);
            if (shm > 0 && shm <= 800 && sh >= 0 && sh <= shm) {  // (the level from the colours' usual 50 a piece: red .. blue .. white)
                H->sh_ok = true, H->sh = sh, H->sh_max = shm;
                H->sh_level = sh <= 0 ? 0 : (sh - 1) / 50 > 6 ? 6 : (sh - 1) / 50;
            }
            // the weapon's type: its model's name, "player\\am\\w\\wNN\\wNN" (NN = 00 Great Sword .. 14 Charge Blade, no 05), is
            // what the hunter's +0x2708 points at (a play's log shows w01, w03, w07, w09 for the Sword and Shield, Lance, Long
            // Sword, Gunlance)
            static int wt_last = 2;
            {
                uint32_t sp = LD32(obj + 0x2708);
                if (sane(sp)) {
                    char nm[24];
                    for (int i = 0; i < 23; i++) nm[i] = (char)LD8(sp + 8 + (uint32_t)i);
                    nm[23] = 0;
                    const char *q = strrchr(nm, 'w');
                    static const signed char by_type[15] = {1, 3, 5, 7, 14, 0, 13, 2, 9, 8, 12, 4, 6, 11, 10};
                    if (q && q[1] >= '0' && q[1] <= '9' && q[2] >= '0' && q[2] <= '9') {
                        int t = (q[1] - '0') * 10 + (q[2] - '0');
                        if (t >= 0 && t < 15 && by_type[t] > 0) wt_last = by_type[t], g_equip_class = 7 + t;
                    }
                }
            }
            int wt = wt_last;
            H->weapon = wt;
            {  // the colours from the game's table (the equipped weapon's row); without it the usual 50 a piece stays
                static uint32_t last_w0;
                const uint32_t ep = LD32(obj + 0x13c4);
                if (sane(ep) && g_equip_class >= 7) {
                    const uint32_t w0 = LD32(ep + 0x1c);
                    const int cls = (int)(w0 & 31), id = (int)(w0 >> 16), lv = (int)((w0 >> 5) & 31) + 1;
                    const uint16_t *row = cls == g_equip_class ? sharp_row(cls - 7, id, lv) : NULL;
                    if (w0 != last_w0) {
                        last_w0 = w0;
                        LOG("[equip] hunter+13c4 -> %08x: class %d id %d level %d, row %s", ep, cls, id, lv, row ? "found" : "none");
                        for (int k = 0; row && k < 7; k++) LOG(" %d", row[k]);
                        LOG("\n");
                        // (what the equipment's structure holds around the weapon: to find the item pouch, the armor, the sets)
                        for (uint32_t o = 0; o < 0x400; o += 0x20) {
                            LOG("[equip] %+d:", (int)o - 0x40);
                            for (uint32_t j = 0; j < 0x20; j += 4) LOG(" %08x", LD32(ep - 0x40 + o + j));
                            LOG("\n");
                        }
                    }
                    if (row && H->sh_ok) {
                        int k = 0;
                        while (k < 6 && H->sh > (int)row[k]) k++;
                        H->sh_level = k;
                    }
                }
            }
            // each weapon's gauge: the places are the cheat codes' for this version (a byte or a float at these offsets)
            switch (wt) {
            case 1: H->wg = hud_f(obj + 0x2B74), H->wg_max = 154.f, H->wg_ok = H->wg >= 0 && H->wg <= 400; break;           // Great Sword charge
            case 2: H->wg = (float)hud_b(obj + 0x2780), H->wg_max = 100.f, H->wlevel = hud_b(obj + 0xBB0), H->wg_ok = H->wg <= 100; break;  // Long Sword spirit
            case 4: H->wg = (float)hud_b(obj + 0x2780), H->wg_max = 100.f, H->wg_ok = H->wg <= 100; break;                // Dual Blades demon
            case 5: H->wg = hud_f(obj + 0x2B74), H->wg_max = 160.f, H->wg_ok = H->wg >= 0 && H->wg <= 400; break;         // Hammer charge
            case 8: H->pips = hud_b(obj + 0x2B84), H->pips_max = 7, H->wg = hud_f(obj + 0x3328), H->wg_max = 100.f, H->wg_ok = H->pips <= 7; break;  // Gunlance shells
            case 9: H->wg = (float)hud_b(obj + 0x332C), H->wg_max = 100.f, H->wg_ok = H->wg <= 100; break;                // Switch Axe
            case 10: {  // Charge Blade (the places found in a play's log): the sword's energy +0x2780 (its colour level +0x3338: 0 none, 1 yellow,
                        // 2 red), the phials loaded +0x2B82 of 5, the shield's charged-time float +0x332C counting down from 9000. The shield's
                        // colour is the energy's level at the moment the phials were filled (the charge it was made with)
                static int last_level, prev_pips, shield_col;
                const int lvl = hud_b(obj + 0x3338), ph = hud_b(obj + 0x2B82);
                if (lvl > 0 && lvl <= 2) last_level = lvl;
                if (ph > prev_pips && last_level > 0) shield_col = last_level;
                prev_pips = ph;
                H->wg = (float)hud_b(obj + 0x2780), H->wg_max = 100.f, H->wlevel = lvl <= 2 ? lvl : 0;
                H->pips = ph, H->pips_max = 5, H->wg2 = hud_f(obj + 0x332C), H->wg2_max = 9000.f, H->ex[0] = (float)shield_col;
                H->wg_ok = H->wg <= 100 && ph <= 10;
                break;
            }
            case 11: H->wg = (float)hud_b(obj + 0x3340), H->wg_max = 150.f, H->wg_ok = H->wg <= 150; for (int k = 0; k < 3; k++) H->ex[k] = hud_f(obj + 0x3328 + 4u * (uint32_t)k) / 5000.f; break;  // Insect Glaive
            case 12: H->wg = hud_f(obj + 0x2B74), H->wg_max = 300.f, H->wg_ok = H->wg >= 0 && H->wg <= 400; break;        // Bow charge
            default: H->wg_ok = false; break;  // (Sword and Shield, Hunting Horn, Lance, bowguns: no gauge of ours)
            }
            if (H->wg_ok && H->wg < 0) H->wg = 0;
        }
    }
    if (numbers) {
        hits_hook();
        static uint64_t next_say;
        if (now >= next_say) {
            next_say = now + 30000000000ull;
            LOG("[hunt] hit hooks so far: %u dispatches, %u part damages\n", g_n_disp, g_n_part);
        }
    }
    static int trace_tick;  // (MHGU_HUNT_LOG=2: each monster's health and place once a second, as MHXX's hunt trace)
    trace_tick = (trace_tick + 1) % 60;
    for (int k = 0; sane(sen) && k < SLOTS; k++) {
        uint32_t en = LD32(sen + 0x1c + 4u * (uint32_t)k), info = sane(en) ? LD32(en + EN_INFO) : 0;
        // (the numbers are every monster's, large or small: 1.0.2, T40; the mark and the bars a large one's)
        bool big = sane(info) && large(en);
        if (!sane(info) || (!big && !numbers)) {
            g_slot[k].en = 0, g_slot[k].marked = false;  // (a monster gone takes its timer with it)
            continue;
        }
        if (g_slot[k].en != en) {  // (another monster in this slot: nothing of the one before)
            g_slot[k].en = en, g_slot[k].hp = (int32_t)LD32(info + ST_HP), g_slot[k].marked = false;
            g_slot[k].name = NULL, g_slot[k].name_lang = -1, g_slot[k].credit = 0;
            memcpy(g_slot[k].hit, G2H(info + ST_HIT), sizeof g_slot[k].hit);
        }
        if (big) mark(k, en, info, alone);
        int hp = (int32_t)LD32(info + ST_HP), most = (int32_t)LD32(info + ST_HP_MAX);
        if (g_log >= 2 && trace_tick == 0) {
            float pos[3];
            body_middle(en, info, pos);
            const char *nm = big ? monster_name(en) : NULL;
            LOG("[hunt] monster %08x em %u%s (%s) zone %d health %d/%d at %.0f %.0f %.0f\n", en, LD16(en + EN_EM),
                big ? "" : " small", nm ? nm : "-", LD8(en + EN_ZONE), hp, most, pos[0], pos[1], pos[2]);
        }
        int drop = numbers && hp < g_slot[k].hp && g_slot[k].hp - hp <= most ? g_slot[k].hp - hp : 0;
        if (drop) drop = hits_take(en, drop, now);  // (this game's own hits on it take the drop)
        if (drop && g_slot[k].credit) {  // (hits shown before it: their part of the drop was shown)
            int owed = now < g_slot[k].credit_ns + CREDIT_NS ? g_slot[k].credit : 0, paid = owed < drop ? owed : drop;
            g_slot[k].credit = owed - paid, drop -= paid;
            if (g_log > 0 && paid) LOG("[hunt] monster %08x: -%d already shown by its hits\n", en, paid);
        }
        if (drop && zone >= 0 && LD8(en + EN_ZONE) == zone) {
            float hit[3], at[3];
            memcpy(hit, G2H(info + ST_HIT), sizeof hit);
            body_middle(en, info, at);
            bool fresh = memcmp(hit, g_slot[k].hit, sizeof hit) && isfinite(hit[0]) && isfinite(hit[1]) && isfinite(hit[2]) &&
                         fabsf(hit[0] - at[0]) + fabsf(hit[1] - at[1]) + fabsf(hit[2] - at[2]) < 2500.0f;
            if (fresh) memcpy(at, hit, sizeof at), memcpy(g_slot[k].hit, hit, sizeof hit);
            add_number(en, drop, 0, HUNT_HIT_PLAIN, 0, 0, at, now);
            if (g_log)
                LOG("[hunt] monster %08x: -%d (%d of %d left) at the %s %.0f %.0f %.0f\n", en, drop, hp, most,
                    fresh ? "hit" : "body", at[0], at[1], at[2]);
        }
        g_slot[k].hp = hp;
        if (big && bars && v->nbar < HUNT_BARS && most > 0 && !down(en, info)) {
            HuntBar *b = &v->bar[v->nbar++];
            b->hp = hp, b->max = most, b->here = zone >= 0 && LD8(en + EN_ZONE) == zone;
            {  // its stamina, its rage and its tiredness, found in the logs of a fight (the marks of rage and tiredness lined up with them):
               // +0x508 (u16) its stamina and +0x506 its most (1000), +0x505 a stage (0 none, 1 stamina gone, 2 and 3 tired till it recovers),
               // +0x510 (u16) a gauge that fills to 400 and stays there while it rages, back to 0 when the rage ends
                const int sm = (int)LD16(info + 0x506), sc = (int)LD16(info + 0x508), stage = (int)LD8(info + 0x505), rg = (int)LD16(info + 0x510);
                b->stam = sm >= 100 && sm <= 5000 && sc <= sm ? (float)sc / (float)sm : -1.f;
                b->state = (stage >= 2 && stage <= 3 ? HUNT_ST_TIRED : 0u) | (rg >= 400 && rg < 1000 ? HUNT_ST_RAGE : 0u);
            }
            if (g_slot[k].name_lang != lang) g_slot[k].name = monster_name(en), g_slot[k].name_lang = lang;
            snprintf(b->name, sizeof b->name, "%s", g_slot[k].name ? g_slot[k].name : "");
        }
    }
    hits_age(now);
    for (int i = 0; i < g_nnum;)  // (a number goes a while after its last hit: Burst's runs last longer)
        if (now >= g_num[i].last + HUNT_NUMBER_NS) memmove(g_num + i, g_num + i + 1, sizeof g_num[0] * (size_t)(--g_nnum - i));
        else i++;
    if (!numbers) g_nnum = g_nhit = 0;
    uint32_t cam = LD32(G_SCAMERA);
    if (g_nnum && sane(cam)) {
        float view[16], proj[16];
        memcpy(view, G2H(cam + CAM_VIEW), sizeof view);
        memcpy(proj, G2H(cam + CAM_PROJ), sizeof proj);
        for (int i = 0; i < g_nnum; i++) {
            HuntNumber *n = &v->num[v->nnum++];
            n->shown = project(view, proj, g_num[i].p, &n->x, &n->y);
            {  // (the first looks at a number's place: where it was put on the screen, or why not)
                static int seen;
                if (seen < 40 && now - g_num[i].born < 100000000ull) {
                    seen++;
                    LOG("[hunt] number %d at world %.1f %.1f %.1f -> screen %.3f %.3f, %s\n", g_num[i].value, g_num[i].p[0], g_num[i].p[1], g_num[i].p[2], (double)n->x, (double)n->y, n->shown ? "in front of the camera" : "NOT shown (behind the camera or not a number)");
                }
            }
            n->value = g_num[i].value, n->id = g_num[i].id, n->born_ns = g_num[i].born, n->last_ns = g_num[i].last;
            n->kind = g_num[i].kind, n->crit = g_num[i].crit, n->element = g_num[i].element, n->elem = g_num[i].elem;
            n->hits = g_num[i].hits;
        }
    }
    v->number_size = config_live_number_size(), v->number_colour = config_live_number_colour();
    v->number_style = config_live_number_style();
    v->number_scale = config_live_number_scale(), v->flare_scale = config_live_flare_scale();
    v->bar_style = config_live_bar_style(), v->hunter_hud = config_live_hunter_hud();
    v->hunter_retract = config_live_hunter_retract(), v->hunter_clock = config_live_hunter_clock();
    map_update(v, now);
    g_view_any = v->nnum || v->nbar || v->hunter.hp_ok || v->map.ok;
}


// ---- (debug) [Hunting Aids] HudLog = 1 (or the environment's MHGU_HUD_LOG=1): what the hunter's block holds, to find where the health, stamina, sharpness and the weapon's
// gauge are (the Wilds HUD, [Hunting Aids] HunterHud). From the cheat codes for this version (their offsets are the
// runtime's minus 0x200000): the hunter is [0x2326f48] + 0x58 (a pointer), in it +0x13d6 the most health, +0x13d8 its cap,
// +0x13da the health (s16), +0x13e0 the most stamina, +0x13e4 its cap (floats), +0x2774 and +0x2778 the sharpness (s32), the
// weapons' gauges at +0x2780, +0x2b74, +0x2b82, +0x3328, +0x332c, +0x3340; the quest's clock sQuest + 0x1c (a float).
// Each frame in a quest the words of those places that changed are logged (seconds into the quest, offset, old -> new, as
// two s16 and as a float); MHGU_HUD_LOG=2 also dumps the whole block every 5 s. Nothing is written to the game.
static uint64_t g_stat_until;   // (after a mark of what the hunter suffers: the hunter block's changes are logged until then, "[stat]")
#define G_PLAYERWORK 0x2326f48u
#define HUD_BLOCK    0x3360u
static void hud_log(uint64_t now) {
    static int shown = -1;
    int mode = config_live_hud_log();  // ([Hunting Aids] HudLog in the ini, or the environment's MHGU_HUD_LOG)
    if (mode <= 0 && getenv("MHGU_HUD_LOG")) mode = atoi(getenv("MHGU_HUD_LOG"));
    const bool auto_on = false;  // (the Hunter HUD on: the log runs by itself, so one ordinary play leaves what is needed)
    if (auto_on) mode = 1;
    if (mode + (auto_on ? 10 : 0) != shown) shown = mode + (auto_on ? 10 : 0), LOG("[hud] log mode %d (%s)\n", mode, auto_on ? "automatic with the Hunter HUD: changes in the hunter's block, and a dump every 30 s" : mode ? "on: it writes while in a quest" : "off");
    if (mode <= 0) return;
    static const struct { uint32_t lo, hi; } WIN[] = {{0x13c0, 0x1440}, {0x2740, 0x27c0}, {0x2b40, 0x2bc0}, {0x3300, 0x3360}};
    static uint32_t prev[HUD_BLOCK / 4], last_obj;
    static uint64_t t0, next_dump, next_clock, sec_start;
    static int lines, dumps;
    if (!in_quest()) {
        last_obj = 0, t0 = 0;
        return;
    }
    uint32_t pw = LD32(G_PLAYERWORK), obj = sane(pw) ? LD32(pw + 0x58) : 0;
    uint32_t sp = LD32(G_SPLAYER), gc = LD32(G_GAMECONTROL);
    uint32_t slot = sane(gc) ? LD32(gc + 0x30) : 9, pl = sane(sp) && slot < 4 ? LD32(sp + 0x1c + 4u * slot) : 0;
    if (!t0) t0 = now, next_dump = now + 4000000000ull, next_clock = now, dumps = 0;
    if (obj != last_obj) {
        LOG("[hud] hunter block %08x (via %08x + 0x58); sPlayer slot %u: %08x%s\n", obj, G_PLAYERWORK, slot, pl,
            obj == pl ? " (the same)" : "");
        memset(prev, 0, sizeof prev);
        last_obj = obj;
        if (!sane(obj)) return;
        for (uint32_t o = 0; o < HUD_BLOCK; o += 4) prev[o / 4] = LD32(obj + o);
    }
    if (!sane(obj)) return;
    const double t = (double)(now - t0) / 1e9;
    if (now - sec_start >= 1000000000ull) sec_start = now, lines = 0;
    for (unsigned w = 0; w < sizeof WIN / sizeof WIN[0]; w++)
        for (uint32_t o = WIN[w].lo; o < WIN[w].hi; o += 4) {
            uint32_t v = LD32(obj + o);
            if (v == prev[o / 4]) continue;
            if (lines++ < 60) {
                float f;
                uint32_t pv = prev[o / 4];
                memcpy(&f, &v, 4);
                LOG("[hud] t=%.2f +%04x %08x -> %08x  (s16 %d,%d | s32 %d | float %g)\n", t, o, pv, v, (int)(int16_t)(v & 0xffff),
                    (int)(int16_t)(v >> 16), (int)v, (double)f);
            }
            prev[o / 4] = v;
        }
    {  // the rest of the block: only the words that change while a mark of what the hunter suffers is fresh ("[stat]"); the others are just kept up
        static int slines;
        static uint64_t sline_t;
        const bool on = now < g_stat_until;
        if (now - sline_t >= 1000000000ull) sline_t = now, slines = 0;
        for (uint32_t o = 0; o < HUD_BLOCK; o += 4) {
            bool inwin = false;
            for (unsigned w = 0; w < sizeof WIN / sizeof WIN[0]; w++) inwin |= o >= WIN[w].lo && o < WIN[w].hi;
            if (inwin) continue;
            const uint32_t v = LD32(obj + o);
            if (v == prev[o / 4]) continue;
            if (on && slines++ < 120) {
                float f;
                memcpy(&f, &v, 4);
                LOG("[stat] t=%.2f +%04x %08x -> %08x  (s16 %d,%d | s32 %d | float %g)\n", t, o, prev[o / 4], v, (int)(int16_t)(v & 0xffff), (int)(int16_t)(v >> 16), (int)v, (double)f);
            }
            prev[o / 4] = v;
        }
    }
    uint32_t sq = LD32(G_SQUEST);
    if (sane(sq) && now >= next_clock) {  // (the quest's clock and its neighbours, every 2 s)
        next_clock = now + 2000000000ull;
        float f[4];
        for (int i = 0; i < 4; i++) {
            uint32_t v = LD32(sq + 0x18 + 4u * (uint32_t)i);
            memcpy(&f[i], &v, 4);
        }
        LOG("[hud] t=%.2f quest +0x18..0x24: %g %g %g %g (0x1c is the clock)\n", t, (double)f[0], (double)f[1], (double)f[2], (double)f[3]);
    }
    {  // (once per quest, a few seconds in) what the pointers around the sharpness point at: the weapon's own data, where its
       // sharpness bar's segments are (the game's bar colours come from there), "[wep]" lines
        static uint32_t wep_obj;
        static uint64_t wep_at;
        if (wep_obj != obj) wep_obj = obj, wep_at = now + 6000000000ull;
        if (wep_at && now >= wep_at) {
            wep_at = 0;
            for (uint32_t o = 0x2700; o < 0x2800; o += 4) {
                uint32_t pt = LD32(obj + o);
                if (!sane(pt) || (pt & 3)) continue;
                LOG("[wep] hunter+%04x -> %08x:", o, pt);
                for (uint32_t k = 0; k < 0x60; k += 4) LOG(" %08x", LD32(pt + k));
                LOG("\n");
            }
        }
    }
    if ((mode >= 2 || (auto_on && dumps < 8)) && now >= next_dump) {
        next_dump = now + (mode >= 2 ? 5000000000ull : 30000000000ull), dumps++;
        LOG("[hud] t=%.2f dump of the block %08x:\n", t, obj);
        for (uint32_t o = 0; o < HUD_BLOCK; o += 32) {
            uint32_t v[8];
            bool any = false;
            for (int i = 0; i < 8; i++) any |= (v[i] = LD32(obj + o + 4u * (uint32_t)i)) != 0;
            if (any)
                LOG("[hud] %04x: %08x %08x %08x %08x %08x %08x %08x %08x\n", o, v[0], v[1], v[2], v[3], v[4], v[5], v[6], v[7]);
        }
    }
}

// The monster's block too, to find where its state (poison, paralysis, sleep, stun, rage, tiredness) is: of the biggest monster
// in the quest the words that change in the places its state lives are logged as the hunter's are, but a word that changes
// more than 40 times is left out from then on (what moves with every frame), "[mon]" lines
static uint64_t g_mon_t0;      // (the monster log's clock, the [mark] lines' too)
static volatile int g_mon_reset;  // (a mark was pressed: every word may log its changes again, and more of them at once)
static volatile uint64_t g_mon_burst;

// Menu action "Log: search the equipped weapon": the save's equipment entry is a u16 (class in bits 0-4, level - 1 in bits 5-9) then a
// u16 id. Scans the guest heap (each page copied through a pipe, so an unmapped one is skipped, not a crash) for entries of the weapon's
// class and logs each (id, level)'s count and the addresses of the rare ones: the equipped weapon is among them. "[equip]" in the log.
void hunt_find_equip(void) {
    int pf[2];
    if (g_equip_class < 7 || pipe(pf) != 0) { LOG("[equip] weapon class unknown (%d): start a quest first\n", g_equip_class); return; }
    fcntl(pf[0], F_SETFL, O_NONBLOCK), fcntl(pf[1], F_SETFL, O_NONBLOCK);
    static unsigned cnt[400][11];
    static uint32_t first[400][11][3];
    memset(cnt, 0, sizeof cnt), memset(first, 0, sizeof first);
    static uint8_t page[4096];
    const uint32_t heap = kernel_heap_size(), end = HEAP_BASE + (heap < 0x30000000u ? heap : 0x30000000u);
    unsigned pages = 0, bad = 0;
    for (uint32_t a = HEAP_BASE; a + 4096 <= end; a += 4096) {
        ssize_t w = write(pf[1], (const void *)(GUEST_BASE + (uintptr_t)a), 4096);
        if (w != 4096) { bad++; if (w > 0) { static uint8_t tmp[4096]; (void)!read(pf[0], tmp, (size_t)w); } continue; }
        if (read(pf[0], page, 4096) != 4096) continue;
        pages++;
        for (int o = 0; o + 12 <= 4096; o += 4) {
            const uint32_t w0 = (uint32_t)page[o] | (uint32_t)page[o + 1] << 8 | (uint32_t)page[o + 2] << 16 | (uint32_t)page[o + 3] << 24;
            const uint32_t id = w0 >> 16, lv = (w0 >> 5) & 31;
            if ((w0 & 31) != (uint32_t)g_equip_class || id == 0 || id >= 400 || lv > 10) continue;
            if (page[o + 4] || page[o + 5]) continue;  // (a weapon has no transmog id)
            unsigned c = cnt[id][lv]++;
            if (c < 3) first[id][lv][c] = a + (uint32_t)o;
        }
    }
    close(pf[0]), close(pf[1]);
    LOG("[equip] class %d: %u pages read, %u skipped, heap %#x\n", g_equip_class, pages, bad, heap);
    for (int id = 1; id < 400; id++)
        for (int lv = 0; lv <= 10; lv++)
            if (cnt[id][lv]) {
                LOG("[equip] id %d level %d: %u hit(s)", id, lv + 1, cnt[id][lv]);
                if (cnt[id][lv] <= 3)
                    for (unsigned k = 0; k < cnt[id][lv]; k++) LOG(" %08x", first[id][lv][k]);
                LOG("\n");
            }
}

// Menu action "Log: search the item bag": looks in the guest heap for the first eight slots' quantities as the owner saw them in the
// bag's first page (1 3 1 3 4 2 2 3), as bytes at a fixed stride (2..16) and as the save's 19-bit packed slots (either field order),
// and logs up to 40 hits with 64 bytes around each ("[bag]"). Pages go through a pipe, so an unmapped one is skipped.
static uint32_t g_bag_hit;  // (where the (id,qty) u16 pairs start: the first hit of stride 4)
static void bag_check(const uint8_t *b, size_t avail, uint32_t addr, int *hits) {
    static const uint8_t q[8] = {1, 3, 1, 3, 4, 2, 2, 3};
    for (int stride = 2; stride <= 16; stride += (stride < 4 ? 2 : 4)) {
        if ((size_t)stride * 7 + stride > avail) continue;
        for (int k = 0; k < stride && k < 4; k++) {
            int ok = 1;
            for (int i = 0; i < 8 && ok; i++) ok = b[(size_t)k + (size_t)i * (size_t)stride] == q[i];
            if (ok && stride == 4 && k == 2 && !g_bag_hit) g_bag_hit = addr;
            if (ok && *hits < 40) {
                (*hits)++;
                LOG("[bag] bytes stride %d byte %d at %08x:", stride, k, addr);
                for (int j = 0; j < 64 && (size_t)j < avail; j++) LOG("%s%02x", j % 16 ? " " : "\n[bag]  ", b[j]);
                LOG("\n");
            }
        }
    }
    if (avail < 24) return;
    for (int order = 0; order < 2; order++) {  // 19-bit slots from bit 0, little-endian: qty in the low 8 bits, or the high 8 of the 19
        int ok = 1;
        for (int i = 0; i < 8 && ok; i++) {
            const size_t bit = (size_t)i * 19, by = bit >> 3;
            const uint32_t v = ((uint32_t)b[by] | (uint32_t)b[by + 1] << 8 | (uint32_t)b[by + 2] << 16 | (uint32_t)b[by + 3] << 24) >> (bit & 7);
            const uint32_t f = v & 0x7ffff, qv = order ? (f >> 11) & 0xff : f & 0xff;
            ok = qv == q[i];
        }
        if (ok && *hits < 40) {
            (*hits)++;
            LOG("[bag] 19-bit packed (qty %s) at %08x:", order ? "high" : "low", addr);
            for (int j = 0; j < 64; j++) LOG("%s%02x", j % 16 ? " " : "\n[bag]  ", b[j]);
            LOG("\n");
        }
    }
}
void hunt_find_bag(void) {
    int pf[2];
    if (pipe(pf) != 0) return;
    fcntl(pf[0], F_SETFL, O_NONBLOCK), fcntl(pf[1], F_SETFL, O_NONBLOCK);
    static uint8_t prev[4096 + 128], cur[4096];
    bool have = false;
    uint32_t prev_addr = 0;
    int hits = 0;
    unsigned pages = 0;
    const uint32_t heap = kernel_heap_size(), end = HEAP_BASE + (heap < 0x30000000u ? heap : 0x30000000u);
    for (uint32_t a = HEAP_BASE; a + 4096 <= end; a += 4096) {
        ssize_t w = write(pf[1], (const void *)(GUEST_BASE + (uintptr_t)a), 4096);
        bool ok = w == 4096 && read(pf[0], cur, 4096) == 4096;
        if (w > 0 && w != 4096) { static uint8_t tmp[4096]; (void)!read(pf[0], tmp, (size_t)w); }
        if (have) {  // (the previous page with the first 128 bytes of this one, so a match across the border is found)
            memcpy(prev + 4096, ok ? cur : (const uint8_t[128]){0}, ok ? 128 : 128);
            for (int o = 0; o + 24 <= 4096 + 128 && hits < 40; o++) bag_check(prev + o, (size_t)(4096 + 128 - o), prev_addr + (uint32_t)o, &hits);
        }
        if (ok) memcpy(prev, cur, 4096), prev_addr = a, have = true, pages++;
        else have = false;
    }
    close(pf[0]), close(pf[1]);
    LOG("[bag] %u pages read, %d hit(s)\n", pages, hits);
    if (!g_bag_hit) return;
    // Who points at the bag? Every aligned word in [start-0x400, start] in the data area and the heap ("[bagref]").
    const uint32_t lo = g_bag_hit - 0x400, hi = g_bag_hit;
    static uint8_t pg[4096];
    int refs = 0;
    if (pipe(pf) != 0) return;
    fcntl(pf[0], F_SETFL, O_NONBLOCK), fcntl(pf[1], F_SETFL, O_NONBLOCK);
    for (int pass = 0; pass < 2; pass++) {
        const uint32_t from = pass ? HEAP_BASE : 0x200000u, to = pass ? end : 0x2800000u;
        for (uint32_t a = from; a + 4096 <= to && refs < 40; a += 4096) {
            ssize_t w = write(pf[1], (const void *)(GUEST_BASE + (uintptr_t)a), 4096);
            bool ok = w == 4096 && read(pf[0], pg, 4096) == 4096;
            if (w > 0 && w != 4096) { static uint8_t tmp[4096]; (void)!read(pf[0], tmp, (size_t)w); }
            if (!ok) continue;
            for (int o = 0; o < 4096 && refs < 40; o += 4) {
                uint32_t v;
                memcpy(&v, pg + o, 4);
                if (v >= lo && v <= hi) {
                    refs++;
                    LOG("[bagref] %08x holds %08x (bag start %08x, -%x); around:", a + (uint32_t)o, v, g_bag_hit, g_bag_hit - v);
                    for (int j = -8; j < 8; j++) {
                        uint32_t x = 0;
                        if (o + j * 4 >= 0 && o + j * 4 + 4 <= 4096) memcpy(&x, pg + o + j * 4, 4);
                        LOG(" %08x", x);
                    }
                    LOG("\n");
                }
            }
        }
    }
    close(pf[0]), close(pf[1]);
    LOG("[bagref] %d reference(s)\n", refs);
    // the 64 bytes before the pairs, in case the pouch has a header
    LOG("[bag] before the pairs:");
    for (int j = -32; j < 0; j += 2) LOG(" %04x", (unsigned)(LD32(g_bag_hit + (uint32_t)j) & 0xffff));
    LOG("\n");
}

// Does a mod change the weapons' interface? Any of the hunt's HUD layouts (GUI/01_quest/hud/hud*.gui) or HUD picture sheets that comes from a mod's
// folder says so (the merged RomFS remembers each file's host path). The Hunter HUD then leaves the game's own sharpness and weapon gauges in place,
// so what the mod changes or adds (a bar, a bottle, an ammo) shows as its author made it; health, stamina and the clock stay Wilds-style
int hunt_mod_changes_weapon_hud(void) {
    static int cached = -1;
    if (cached >= 0) return cached;
    static const char *const FILES[] = {"hud0.gui", "hud2_bullet.gui", "hud4_t_sword.gui", "hud5_l_sword.gui", "hud6_scope.gui", "hud7_bowgun.gui", "hud8_bow.gui",
        "hud9_g_lance.gui", "hud10_other_g.gui", "hud11_s_axe.gui", "hud12_i_club.gui", "hud13_flute.gui", "hud17_barrel.gui"};
    static const char *const LANG[] = {"eng", "spa", "fre", "ger", "ita"};
    int found = 0;
    char rp[160];
    for (size_t l = 0; l < sizeof LANG / sizeof *LANG && !found; l++) {
        for (size_t i = 0; i < sizeof FILES / sizeof *FILES && !found; i++) {
            snprintf(rp, sizeof rp, "nativeNX/%s/GUI/01_quest/hud/%s", LANG[l], FILES[i]);
            const char *h = romfs_host_path(rp);
            if (h && strstr(h, "/mods/")) found = 1, LOG("[hunt] a mod changes the weapons' interface (%s): the game's weapon gauges stay\n", h);
        }
        static const char *const SHEETS[] = {"HD_hud00_BM_NOMIP.tex", "HD_hud01_BM_NOMIP.tex", "HD_hud02_BM_NOMIP.tex", "HD_hud_icon_BM_MQ_NOMIP.tex"};
        for (size_t i = 0; i < 4 && !found; i++) {
            snprintf(rp, sizeof rp, "nativeNX/%s/GUI/99_texture/%s", LANG[l], SHEETS[i]);
            const char *h = romfs_host_path(rp);
            if (h && strstr(h, "/mods/")) found = 1, LOG("[hunt] a mod changes the HUD pictures (%s): the game's weapon gauges stay\n", h);
        }
    }
    return cached = found;
}

extern volatile int g_hudtrace_request;
void hunt_mark(int n) {  // (the menu's marks: "[mark]" in the log, at the clock the [mon] lines use)
    static const char *const NAME[] = {"", "rage starts", "rage ends", "tired starts", "tired ends", "poison", "paralysis", "sleep", "stun", "blast", "item bar", "hunting art", "palico hurt",
        "hunter poisoned", "hunter paralyzed", "hunter asleep", "hunter stunned", "hunter blight (fire/water/thunder/ice)", "hunter defense down", "hunter frenzy virus", "hunter status ends", "map: I walk", "map: I change area", "weapon HUD: first state", "weapon HUD: second state", "weapon HUD: full", "weapon HUD: empty", "weapon HUD: ammo / coating changed", "weapon HUD: extra bottles/gauge of a skill shown", "weapon HUD: nothing special"};
    uint64_t now = plat_now_ns();
    LOG("[mark] t=%.2f %d %s\n", g_mon_t0 ? (double)(now - g_mon_t0) / 1e9 : -1.0, n, n > 0 && n < 30 ? NAME[n] : "?");
    g_mon_reset = 1, g_mon_burst = now + 4000000000ull;
    if (n >= 23) g_hudtrace_request = 1;  // (the weapon HUD's marks: the game's HUD pieces of the next frame go to the log, [hud] lines: what each gauge draws)
    if (n >= 13) g_stat_until = now + 12000000000ull;  // (the hunter's whole block is logged for a while: where the status lies)
}

static void mon_log(uint64_t now) {
    if (config_live_hud_log() <= 0) return;  // (only when the log is asked for: the Hunter HUD alone no longer fills the log)
    static uint32_t last_en, prev[0x2000 / 4], prevn[0x800 / 4];
    static uint16_t cnt[0x2000 / 4 + 0x800 / 4];
    static uint64_t sec_start, next_dump;
    static int lines, dumps;
    if (!in_quest()) {
        last_en = 0, g_mon_t0 = 0;
        return;
    }
    uint32_t sen = LD32(G_SENEMY), best = 0, binfo = 0;
    int bmax = 0;
    for (int k = 0; sane(sen) && k < SLOTS; k++) {
        uint32_t en = LD32(sen + 0x1c + 4u * (uint32_t)k), info = sane(en) ? LD32(en + EN_INFO) : 0;
        if (!sane(info)) continue;
        int most = (int32_t)LD32(info + ST_HP_MAX);
        if (most > bmax) bmax = most, best = en, binfo = info;
    }
    if (!best || bmax < 600) return;
    if (!g_mon_t0) g_mon_t0 = now, next_dump = now + 5000000000ull;
    const double t = (double)(now - g_mon_t0) / 1e9;
    if (g_mon_reset) g_mon_reset = 0, memset(cnt, 0, sizeof cnt);
    if (best != last_en) {
        LOG("[mon] monster block %08x, info %08x, most health %d\n", best, binfo, bmax);
        last_en = best, memset(cnt, 0, sizeof cnt);
        for (uint32_t o = 0; o < 0x2000; o += 4) prev[o / 4] = LD32(binfo + o);  // (info: its 0x2000 first bytes)
        for (uint32_t o = 0; o < 0x800; o += 4) prevn[o / 4] = LD32(best + 0x7000 + o);
        return;
    }
    if (now - sec_start >= 1000000000ull) sec_start = now, lines = 0;
    const int cap = now < g_mon_burst ? 400 : 40;  // (the seconds after a mark: all the changes)
    for (uint32_t o = 0; o < 0x2000; o += 4) {
        uint32_t v = LD32(binfo + o);
        if (v == prev[o / 4]) continue;
        prev[o / 4] = v;
        if (cnt[o / 4]++ < 40 && lines++ < cap) LOG("[mon] t=%.2f info+%04x -> %08x (s16 %d,%d | float %g)\n", t, o, v, (int)(int16_t)(v & 0xffff), (int)(int16_t)(v >> 16), (double)hud_f2(v));
    }
    for (uint32_t o = 0; o < 0x800; o += 4) {
        uint32_t v = LD32(best + 0x7000 + o);
        if (v == prevn[o / 4]) continue;
        prevn[o / 4] = v;
        if (cnt[0x2000 / 4 + o / 4]++ < 40 && lines++ < cap) LOG("[mon] t=%.2f en+%04x -> %08x (s16 %d,%d | float %g)\n", t, 0x7000 + o, v, (int)(int16_t)(v & 0xffff), (int)(int16_t)(v >> 16), (double)hud_f2(v));
    }
    if (now >= next_dump && dumps < 6) {
        next_dump = now + 30000000000ull, dumps++;
        LOG("[mon] t=%.2f dump of the monster %08x (info %08x), what is not zero:\n", t, best, binfo);
        for (uint32_t o = 0x300; o < 0x700; o += 32) {
            uint32_t w[8];
            bool any = false;
            for (int i = 0; i < 8; i++) any |= (w[i] = LD32(binfo + o + 4u * (uint32_t)i)) != 0;
            if (any) LOG("[mon] info+%04x: %08x %08x %08x %08x %08x %08x %08x %08x\n", o, w[0], w[1], w[2], w[3], w[4], w[5], w[6], w[7]);
        }
        for (uint32_t o = 0x73c0; o < 0x7500; o += 32) {
            uint32_t w[8];
            bool any = false;
            for (int i = 0; i < 8; i++) any |= (w[i] = LD32(best + o + 4u * (uint32_t)i)) != 0;
            if (any) LOG("[mon] en+%04x: %08x %08x %08x %08x %08x %08x %08x %08x\n", o, w[0], w[1], w[2], w[3], w[4], w[5], w[6], w[7]);
        }
    }
}

// The rest of the HUD's sources, "[ui]" lines: the hunter's whole block (the item bar's selection, the hunting arts, the map's
// own place), the other players' and the Palicos' objects (their health), the game's control block and the quest's. A word that
// changes more than 20 times is left out from then on (what moves with every frame); each changed word is logged with the
// offsets, so a play of the quest that uses the item bar, a hunting art, a Palico and the map shows where each lives
typedef struct {
    uint32_t base, prev[0x3400 / 4];
    uint8_t cnt[0x3400 / 4];
} UiWatch;

static void ui_watch(UiWatch *w, const char *tag, uint32_t base, uint32_t lo, uint32_t hi, double t, int *budget) {
    if (!sane(base)) return;
    if (w->base != base) {
        w->base = base;
        memset(w->cnt, 0, sizeof w->cnt);
        for (uint32_t o = lo; o < hi; o += 4) w->prev[o / 4] = LD32(base + o);
        LOG("[ui] %s at %08x\n", tag, base);
        return;
    }
    for (uint32_t o = lo; o < hi; o += 4) {
        uint32_t v = LD32(base + o);
        if (v == w->prev[o / 4]) continue;
        w->prev[o / 4] = v;
        if (w->cnt[o / 4] < 20 && (*budget)-- > 0) {
            w->cnt[o / 4]++;
            LOG("[ui] t=%.2f %s+%04x -> %08x (s16 %d,%d | float %g)\n", t, tag, o, v, (int)(int16_t)(v & 0xffff), (int)(int16_t)(v >> 16), (double)hud_f2(v));
        }
    }
}

static void ui_log(uint64_t now) {
    if (config_live_hud_log() <= 0) return;  // (only when the log is asked for: the Hunter HUD alone no longer fills the log)
    static UiWatch hunter, quest, ctrl, slot[8];
    static uint64_t t0, sec_start, next_dump;
    static int budget, dumps;
    if (!in_quest()) {
        t0 = 0;
        hunter.base = quest.base = ctrl.base = 0;
        for (int k = 0; k < 8; k++) slot[k].base = 0;
        return;
    }
    if (!t0) t0 = now, next_dump = now + 6000000000ull, dumps = 0;
    if (now - sec_start >= 1000000000ull) sec_start = now, budget = 50;
    const double t = (double)(now - t0) / 1e9;
    uint32_t pw = LD32(G_PLAYERWORK), obj = sane(pw) ? LD32(pw + 0x58) : 0, gc = LD32(G_GAMECONTROL), sp = LD32(G_SPLAYER), sq = LD32(G_SQUEST);
    ui_watch(&hunter, "hunter", obj, 0, 0x3360, t, &budget);
    ui_watch(&ctrl, "control", gc, 0, 0x100, t, &budget);
    ui_watch(&quest, "quest", sq, 0, 0x200, t, &budget);
    for (int k = 0; k < 8 && sane(sp); k++) {
        uint32_t o = LD32(sp + 0x1c + 4u * (uint32_t)k);
        char tag[16];
        snprintf(tag, sizeof tag, "player%d", k);
        if (sane(o) && o != obj) ui_watch(&slot[k], tag, o, 0x1380, 0x1440, t, &budget);
    }
    if (dumps < 6 && now >= next_dump) {
        next_dump = now + 30000000000ull, dumps++;
        LOG("[ui] t=%.2f players of sPlayer %08x:", t, sp);
        for (int k = 0; k < 8 && sane(sp); k++) LOG(" %08x", LD32(sp + 0x1c + 4u * (uint32_t)k));
        LOG("\n");
        struct { const char *n; uint32_t b, lo, hi; } D[] = {{"control", gc, 0, 0x100}, {"quest", sq, 0, 0x200}};
        for (unsigned d = 0; d < 2; d++) {
            if (!sane(D[d].b)) continue;
            for (uint32_t o = D[d].lo; o < D[d].hi; o += 32) {
                uint32_t v[8];
                bool any = false;
                for (int i = 0; i < 8; i++) any |= (v[i] = LD32(D[d].b + o + 4u * (uint32_t)i)) != 0;
                if (any) LOG("[ui] %s+%04x: %08x %08x %08x %08x %08x %08x %08x %08x\n", D[d].n, o, v[0], v[1], v[2], v[3], v[4], v[5], v[6], v[7]);
            }
        }
        for (int k = 0; k < 8 && sane(sp); k++) {
            uint32_t pl = LD32(sp + 0x1c + 4u * (uint32_t)k);
            if (!sane(pl) || pl == obj) continue;
            for (uint32_t o = 0x1380; o < 0x1440; o += 32) {
                uint32_t v[8];
                bool any = false;
                for (int i = 0; i < 8; i++) any |= (v[i] = LD32(pl + o + 4u * (uint32_t)i)) != 0;
                if (any) LOG("[ui] player%d+%04x: %08x %08x %08x %08x %08x %08x %08x %08x\n", k, o, v[0], v[1], v[2], v[3], v[4], v[5], v[6], v[7]);
            }
        }
    }
}

// The loading screens' marker: a gap between two frames (the game is not presenting while it loads) and the quest's scene coming and going, each
// as a "[load]" line at the log's clock, so a log says when a loading screen began and ended and what the game was in
static void load_log(uint64_t now) {
    static uint64_t prev;
    static int scene = -1;
    if (prev && now - prev > 400000000ull)
        LOG("[load] a loading screen of about %.1f s ended at t=%.1f (the quest scene %s)\n", (double)(now - prev) / 1e9, (double)now / 1e9, in_quest() ? "on" : "off");
    prev = now;
    const int sc = in_quest() ? 1 : 0;
    if (sc != scene) scene = sc, LOG("[load] t=%.1f the quest scene is %s\n", (double)now / 1e9, sc ? "on" : "off");
}

void huntaids_frame(void) {
    load_log(plat_now_ns());
    hud_log(plat_now_ns());
    mon_log(plat_now_ns());
    ui_log(plat_now_ns());
    static int cost = -1;
    if (cost < 0) cost = getenv("MHGU_HUNT_COST") && atoi(getenv("MHGU_HUNT_COST")) > 0;
    uint64_t t0 = plat_now_ns();
    step(t0);
    if (cost) {
        static uint64_t sum, most, since, frames;
        uint64_t t = plat_now_ns() - t0;
        sum += t, frames++, most = t > most ? t : most;
        if (!since) since = t0;
        if (t0 - since >= 10000000000ull) {
            LOG("[hunt] cost: %.2f us a frame on average, %.1f at most (%llu frames, %d numbers, %d bars now)\n",
                sum / 1e3 / (double)frames, most / 1e3, (unsigned long long)frames, g_view.nnum, g_view.nbar);
            sum = most = frames = 0, since = t0;
        }
    }
}

bool huntaids_view(HuntView *out) {
    if (!g_view_any) return false;
    *out = g_view;
    return true;
}

bool huntaids_any(void) { return g_view_any || g_bar_on; }
