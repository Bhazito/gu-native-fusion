// Hunting aids (1.0.1, the owner's; MH4U for Android has the first two with the same names and texts), each off unless
// the player turns it on (Graphics & Audio > Screen and HUD; [Hunting Aids] in the settings file):
//   - Monsters always on the map: in a quest hunted alone, the large monsters show on the game's maps from the start, as
//     if marked (the game draws its own icons);
//   - Damage numbers: each hit on a large monster shows its damage as a number over the monster, which rises and fades
//     in a second; their size and colour;
//   - Monster health bars: a bar a large monster at the top of the screen in a quest, with its name and its health
//     (MH4U for Android's look), moved and sized in the HUD editors.
// The game's side (runtime/hle/huntaids.c) reads and writes the game's memory once a frame, on the game's update thread,
// after the game's update: no hook of the game's code, the game library is the same. The drawing (runtime/hunt_overlay.cpp)
// is the overlay's, over the game's picture and under the touch controls: frame generation and the upscalers never touch it.
#pragma once
#include <stdbool.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

#define HUNT_NUMBERS 24      // damage numbers kept at once (the oldest goes first)
#define HUNT_BARS 5          // monsters with a bar at once
#define HUNT_NUMBER_NS 1000000000ull  // how long a number shows (it rises and fades meanwhile)

// What a hit was (1.0.2, the "By hit" colour): read from the game's damage step as the hit is worked out
// (runtime/hle/huntaids.c, hit_part); PLAIN a drop of health with no hit of this game's read for it (poison, another
// hunter's hit in a party, a bomb the step doesn't go through)
enum { HUNT_HIT_PLAIN, HUNT_HIT_NORMAL, HUNT_HIT_WEAK, HUNT_HIT_HARD, HUNT_HIT_FIXED };
// [Hunting Aids] DamageNumberStyle: the numbers' own looks (none of another game's)
enum { HUNT_STYLE_CLASSIC, HUNT_STYLE_WILDS, HUNT_STYLE_RISE };
#define HUNT_COLOUR_BY_HIT 5  // [Hunting Aids] DamageNumberColour = ByHit
#define HUNT_BURST_NS 1200000000ull  // (Burst) a hit within this of the last one adds to its number

typedef struct {
    float x, y;        // where its hit is on the game's picture this frame: 0..1 from its left and top edges
    bool shown;        // in front of the camera (else not drawn this frame)
    int value;         // the damage (By hit: its raw part, elem the rest)
    uint32_t id;       // its own number (a steady sideways offset for numbers at one place)
    uint64_t born_ns;  // when it was dealt (plat_now_ns)
    uint64_t last_ns;  // the last hit it holds (Burst: a number sums a run of hits; else born_ns)
    uint8_t kind;      // HUNT_HIT_*
    int8_t crit;       // 1 a critical hit, -1 a negative one (an affinity below 0), 0 neither
    uint8_t element;   // the weapon's element: 0 none, 1 fire, 2 water, 3 thunder, 4 ice, 5 dragon
    int elem;          // the element's part of the damage (By hit: drawn as a second, smaller number)
    int hits;          // how many hits it holds (Burst; 1 for the others)
} HuntNumber;

typedef struct {
    int hp, max;
    bool here;         // in the hunter's zone of the map (else drawn fainter, as MH4U's)
    unsigned state;    // dots over its name (HUNT_ST_*: rage and tiredness are read; the ailments are not yet)
    float stam;        // its stamina left, 0..1 (the thin line under its bar); -1 not known
    char name[48];     // its name in the game's own language ("" when the game's text has none the overlay can draw)
} HuntBar;

// The hunter's own figures (HunterHud): a part whose `_ok` is false has none yet and is not drawn
// What shows as a dot over a monster's name (HuntBar.state)
enum { HUNT_ST_POISON = 1, HUNT_ST_PARALYSIS = 2, HUNT_ST_SLEEP = 4, HUNT_ST_STUN = 8, HUNT_ST_BLAST = 16, HUNT_ST_RAGE = 32, HUNT_ST_TIRED = 64 };

// What the hunter suffers (HuntHunter.ail): the health line takes the colour of the worst one
enum { HUNT_HA_POISON = 1, HUNT_HA_PARALYSIS = 2, HUNT_HA_SLEEP = 4, HUNT_HA_STUN = 8, HUNT_HA_FIRE = 16, HUNT_HA_WATER = 32, HUNT_HA_THUNDER = 64,
       HUNT_HA_ICE = 128, HUNT_HA_DEFDOWN = 256, HUNT_HA_FRENZY = 512 };

typedef struct {
    bool hp_ok, st_ok, sh_ok, wg_ok;
    unsigned ail;              // HUNT_HA_* (not read yet: the log's marks 13..20 decode where they are)
    int hp, hp_max, hp_red;    // health, its most, and the red part above it (what is still recoverable)
    float st, st_max;          // stamina
    int sh, sh_max, sh_level;  // sharpness left, its most, the level's colour (0 red .. 6 purple; -1 not known)
    int weapon;                // 1 Great Sword .. 14 Heavy Bowgun (the setting, or the Long Sword's when Auto)
    float wg, wg_max;          // the weapon's own main gauge
    float wg2, wg2_max;        // its second one (the Charge Blade's shield, the Insect Glaive's kinsect)
    int wlevel, pips, pips_max;  // a level (charge, spirit), a count (shells, phials)
    float ex[3];               // the Insect Glaive's three extracts, 0..1
} HuntHunter;

typedef struct {
    int nnum, nbar;
    HuntHunter hunter;
    HuntNumber num[HUNT_NUMBERS];
    HuntBar bar[HUNT_BARS];
    int number_size, number_colour;  // [Hunting Aids] DamageNumberSize (0 Medium, 1 Small, 2 Large), DamageNumberColour
    int number_style;                // [Hunting Aids] DamageNumberStyle (HUNT_STYLE_*)
    int number_scale, flare_scale;   // [Hunting Aids] DamageNumberScale, FlareScale (percent)
    int bar_style;                   // [Hunting Aids] MonsterBarStyle (0 Classic, 1 Wilds)
    int hunter_retract, hunter_clock;  // [Hunting Aids] HunterHudRetract, HunterHudClock
    float clock_left, clock_total;    // the quest's time left and the most it had, in seconds (-1: not known)
    int hunter_hud;                  // [Hunting Aids] HunterHud
    // The map (MapHud): the game's own picture of the quest's map, in a circle round the hunter. Needs where the game keeps the map's number
    // and the hunter's place (log marks 21/22); until then `ok` stays false and nothing is drawn
    struct {
        bool ok;
        int id;           // the map's number (HD_map_NNdn)
        int area;         // the area's number (HD_mNNaMMdn), -1 not known
        float u, v;       // the hunter's place on that picture, 0..1 from its left and top edges
        float heading;    // where he looks, radians from up, clockwise
        bool combat;      // a monster has noticed him (the red vignette)
    } map;
} HuntView;

// (game's update thread, once a frame, after the game's update: runtime/overlay.cpp overlay_frame) both sides' step:
// the marks kept, the numbers made and placed for this frame, the bars read
void huntaids_frame(void);
// (game thread, the overlay's frame) what to draw now; false: nothing (every aid off, or none to show). huntaids_any:
// only whether there is anything
bool huntaids_view(HuntView *out);
bool huntaids_any(void);
// (game thread, inside the overlay's ImGui frame: runtime/hunt_overlay.cpp) the numbers and the bars, display pixels; and
// (MHGU_PERF_OVERLAY_REUSE) whether the frame built last drew just what they would draw now (bars alone that didn't
// change, or nothing: a number moves every frame)
void hunt_overlay_draw(float display_w, float display_h);
bool hunt_overlay_unchanged(float display_w, float display_h);
// (any thread) where the monster health bars were drawn last (display pixels: x0, y0, x1, y1), in a quest or as their
// stand-in in an editor; false while they aren't drawn. The editors frame them by it, and move and size them
// (runtime/touch.cpp: the layout's monster_bars line), which touch_bars_place hands back (x, y: the bars' top middle in
// the screen's width and height, < 0 their own place; k: their size, 1 the default)
bool hunt_bars_rect(float r[4]);
void touch_bars_place(float *x, float *y, float *k);
// (tests: the control file's "huntaids <map> <numbers> <bars> [size] [colour]", runtime/host_input.c) the three aids, the
// numbers' size and colour from now on, as if the menu had saved them (not saved); config_live_hunt_* read them
void config_huntaids_test(int map, int numbers, int bars, int size, int colour, int style);
int config_live_monsters_on_map(void);  // [Hunting Aids] MonstersOnMap
int config_live_damage_numbers(void);   // [Hunting Aids] DamageNumbers
int config_live_number_size(void);      // [Hunting Aids] DamageNumberSize: 0 Medium, 1 Small, 2 Large
int config_live_number_colour(void);    // [Hunting Aids] DamageNumberColour: 0 White, 1 Yellow, 2 Red, 3 Light blue, 4 Green,
                                        // 5 By hit
int config_live_number_style(void);     // [Hunting Aids] DamageNumberStyle: 0 Classic, 1 Outlined, 2 Compact, 3 Burst
int config_live_number_scale(void);     // [Hunting Aids] DamageNumberScale (percent)
int config_live_flare_scale(void);      // [Hunting Aids] FlareScale (percent)
int config_live_bar_style(void);        // [Hunting Aids] MonsterBarStyle: 0 Classic, 1 Wilds
int config_live_hunter_retract(void);  // [Hunting Aids] HunterHudRetract
int config_live_hunter_clock(void);    // [Hunting Aids] HunterHudClock
int config_live_item_bar_hud(void);   // [Hunting Aids] ItemBarHud
int hunt_mod_changes_weapon_hud(void); // (hle/huntaids.c) a mod's folder holds a hunt HUD layout or sheet
int config_live_keep_weapon_hud(void); // [Hunting Aids] KeepWeaponHud
int config_live_map_hud(void);        // [Hunting Aids] MapHud
int config_live_item_radial(void);    // [Hunting Aids] ItemRadial
int config_live_radial_size(void);    // [Hunting Aids] ItemRadialSize (percent, 100 when not set)
int config_live_hunter_hud(void);       // [Hunting Aids] HunterHud
// The item bar's radial menu (ItemRadial): the pouch's usable items as the game keeps them (see huntaids.c), read while it is on
typedef struct {
    int slot;       // the pouch slot (the game's selected-item number); -1: nothing in this place
    int id, qty;    // the item's number and how many
    int icon;       // the item's picture: its cell in the game's HD_cmn_icon sheet (itemData.itm +16)
    int colour;     // the picture's tint number (itemData.itm +17)
    char name[40];  // its name, in the game's language
} HuntBagItem;
// Fills ten places: the first nine usable items of the pouch (not whetstones), then the first whetstone; returns how many hold one
int hunt_bag_items(HuntBagItem out[10]);
int hunt_bar_items(HuntBagItem out[3]);  // the item bar (ItemBarHud): previous, selected, next item (slot -1: none); 1 when to be drawn
int hunt_bag_selected(void);  // the pouch slot the item bar has selected now, -1 none
void hunt_mark(int n);
void hunt_find_bag(void);    // (menu action: searches the heap for the item bag, "[bag]")
void hunt_find_equip(void);  // (menu action: logs where the save equipment entries of the weapon class are: [equip])                 // (the menu's marks for the monster log: 1 rage starts .. 12)
int config_live_hud_log(void);          // [Hunting Aids] HudLog (debug): 0 off, 1 changes, 2 + dumps
int config_live_monster_bars(void);     // [Hunting Aids] MonsterHealthBars

#ifdef __cplusplus
}
#endif
