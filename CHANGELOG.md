## Unreleased (HUD)

- Room for four times as many loaded files (from MHGUXX-Relink): large mod sets such as Definitive Edition no longer run out (hunters without a body, black areas). The game code library must be built again.
- Mods load faster (idea from MHGUXX-Relink): one mod's archive merges are made on up to six threads, and merged archives that no start has used for two starts are removed from cache/arcmerge instead of piling up.
- Bigger subsdk mods (from MHGUXX-Relink): up to about 7.9 MB instead of 2.7 MB, so newer versions of large mods such as Definitive Edition fit.
- Village quests in the Hub (from MHGUXX-Relink): L / R no longer leaves the old list loaded, which with Definitive Edition could end in hunters without a body or black areas; L / R is ignored while the Target panel is open.
- Forge overlays (from MHGUXX-Relink): they no longer vanish after hours of play, once the table of ImGui objects filled up.
- Hunters and Palicos no longer stay dark after an area change (from MHGUXX-Relink).
- Forge (from gu-native 1.2): hooks from plugins outside the old address window go through a thunk inside it, so plugins that chain another plugin's hook accept them.
- Vulkan compatibility mode (from gu-native 1.2), Graphics > Advanced, off by default: for drivers that crash or draw wrongly; costs memory and performance.
- From gu-native 1.2: the renderer reuses the last shader program and the stand-in vertex data instead of finding and copying them on every draw.
- From gu-native 1.2: the layout editor sets each button's opacity (Opacity - / +; Reset puts it back).
- From gu-native 1.2: "Right stick by holding R3" (Touch controls; off by default): hold R3 and drag the same thumb to turn with the right stick; a tap still clicks R3.
- From gu-native 1.2: two mods changing the same entry of an ARC archive are listed on the Mods page, and you choose which one is used; trimmed (partial) archives are merged over the game's, without the Partial Archives plugin.
- From gu-native 1.2: "Fix village walking animation" (Graphics, Advanced; on by default) removes the lurch once every stride in the village.
- From gu-native 1.2: ASTC textures decode on up to three worker threads, straight into the final image; BC and tightly packed textures skip a copy. Fewer stalls while textures load.
- Detailed log: the JIT says how many blocks it rebuilt because their code changed, and where.
- Performance: the JIT's block table per thread goes from 8192 to 131072 slots. In a hunt with the Definitive Edition mod the log showed 150000 blocks built every 10 s (a measured 15% of the game thread in JIT code and 27% in the runtime): the interpreted code's blocks evicted each other from the small table and were built again.

- Diagnostics: with Application.DetailedLog on, the game thread's CPU time is sampled every millisecond and the top places are logged every 10 s (`[prof]`): the guest function of the recompiled code, or the runtime's own function.

- Damage numbers with weapon mods: a hit that reaches the damage step from a place this had no path for (the Definitive Edition's own step, 02d5cfec) is read as a weapon's step when its frame looks like one, so its hit zone (weak/hard colour) and critical multiplier are read and the critical effects can show. The critical is only a 1.2-1.6 (or 0.6-0.8) multiplier.

- Performance: the generator now emits the shared NEON functions for the two-register, three-different-length, scalar and shift groups (morerokk 2108b849, 2668dbe4, ff9c689e), so compiled game code takes the fast path too. This changes the game code's id: the app asks to build it again once.

- Performance: on phones with two big and six little cores (Unisoc T606, Helio G80/G85...) the game thread and the translating thread are kept to the big cores (`[perf] big cores` in the log; MHGU_PERF_BIGCORES=0 turns it off).

- Foveated shading: left off on ARM Mali GPUs. A Mali-G57 (driver r40p0) crashed inside the driver right after the first density-map pass (log of 2026-12-28); the guard file remains for other GPUs.

- Foveated shading: crash guard. If the last run closed while using it, it stays off in that build (fdm_state.txt in the player's folder); a new build tries again.

- Damage numbers: kept inside the picture (a hit above the top edge was drawn off screen); the first draws are logged (`[hunt] number … drawn`).

- Item icons: the bar now draws the game's own icon cell (same one as the pouch wheel) tinted by its colour; the hand-drawn shapes are only a fallback.

- Hunter HUD, reactive touches (the behaviours described in the "Pulso" notes a friend shared, a modified version of ZaxParra22's bars module for another engine; written here from the description, none of its code is in this repo): the five lights of the emblem change together on a 1.01 s cycle when health is low; after a hard hit that leaves him under 25% a red wave runs over the empty part of the line after 0.49 s, with a halo at the emblem; a heal to full in one jump (40% or more) sends a green ring out of the emblem; the stamina's refill done flashes gold at the line's end. Not seen in game from here.
- New: Foveated shading ([Performance] Foveated = Off / Low / Medium / High, Graphics menu, needs a restart): the 3D scene's passes use VK_EXT_fragment_density_map (Mali G57 has it, Adreno 6xx too) and are shaded in full at the middle and 1/2 and 1/4 towards the edges, so a higher RenderScale or upscaler quality holds 30 FPS. Off by default; nothing changes in the device or the passes while it is Off. Written without a GPU to run it on: the log's [vk] foveated lines say what happened.
- The weapon gauges of the Hunter HUD are no longer drawn at all (the Bow's and the one of weapon 10 were still): the game's own stay. The damage numbers log where each of the first 40 was put on the screen ([hunt] number ... -> screen x y), to tell a wrong place from a number never drawn.
- Fix (morerokk cca88bf7): the pipeline table grows instead of stopping at 8192 entries; with it full, draws needing another pipeline were skipped (scenery and models missing), also after a restart from the saved cache. Not built here (Vulkan).
- Speed (morerokk 2108b849, 2668dbe4, ff9c689e): the NEON groups (two registers misc, three registers of different lengths, same length, by scalar, shift by immediate) run from runtime/neon.c, one shared implementation instead of the interpreter's slower per-lane code. Not run in game from here.
- Multiplayer with morerokk's players: with Server set to morerokk-mhgurecomp-ldnserver.duckdns.org (Multiplayer > Server > Custom) the link says protocol 3, which their hub server pools with 4 and 5, so your hubs show in their search and theirs in yours; a host takes hellos and LAN probes of 2 to 5. Any other server keeps protocol 2 as before. In that mode the small monster sync (different rules in the two ports) stays off. Not tested against their server from here.
- Round map: the area's picture is square, so the hunter's place now uses one scale for both ways (before, a long area was stretched); a move to another area whose archive is read a little after the jump no longer fills the old area's box (nothing is drawn for those seconds).
- Items: the radial and the item bar draw their own pictures per kind of item (bottle, flask, meat, herb, mushroom, fish, bug, web, berries, ore, claw, bone, egg, dung, net, pickaxe, trap, barrel, bomb, boomerang, knife, binoculars, book, ammo...), in the item's colour; a kind not drawn keeps the game's own glyph.
- Logs: the monster and Hunter HUD dumps ([mon], [ui]) only run when HudLog is above 0, not with the Hunter HUD on. What the log keeps by itself now is what the HUD still lacks: [place], [load] (when the loading screens' pictures are read and when a pause ends), [mapfile]/[mappos] and the first damage numbers.
- App icon: the mantis picture the project's author made, cut to the launcher's shapes (rounded square for old Android, a picture inside the safe area for adaptive).
- Logs: the weapon and bag logs are gone ([hud] hunter block dumps, [hudw] status layer changes, [bagnow], the item-colour scan); a [load] marker says when a loading screen ended (a gap between frames) and when the quest scene comes and goes.
- Round map: a map with no picture in the game's files (a mod's own map, e.g. Definitive Edition's) shows parchment with a sliding grid and the trail of where the hunter has been, instead of an empty disc.
- Hunter HUD: the weapons' own gauges stay as the game draws them (the redrawn weapon gauges are off); the health, stamina and clock keep the Wilds look.
- Damage numbers: the first numbers made are logged ([hunt] number ...) so a log can tell a number made but not drawn from one never made.
- App icon: the paw now has curved ivory claws on its four toes.
- Hunter HUD clock: put your own picture inside the clock's ring. Save a PNG (8-bit, not interlaced) as mhgu-clock.png next to the settings file (or as nativeNX/image/Picture 1.png in the game's folder); the picture is cropped to a circle, the ring keeps running out and the time shows under it. Own PNG reader (runtime/user_png.h); nothing of anyone's art is in the repository.
- New app icon: a gold Palico paw in a bronze ring over leather with deep red claw cuts (own artwork, drawn for this project; adaptive and legacy launcher icons).
- Hunter HUD, health and stamina set to the reference video: three wave strands whose swing breathes and whose wavelength swells and tightens, rising from nothing at the emblem, with a soft fill to the axis; the emblem redrawn (bronze ring, cream spiral, five pips that light with the health, chevron and tick, arc, bracket with diamond, hooked flourish); the stamina mark is five diamonds in a V that light with the stamina, with its own chevron, bracket and flourish. Not tested in game.
- Item icon colours: a one-time scan of the game's memory for its own colour table (log lines [iconcol]) so the radial and bar can use the game's colours instead of a copy.
- Item bar and radial: the icons' colours now follow the game's own bar (colour 2 orange, 3 lavender read off a recording; the other numbers are estimates) instead of an arbitrary hue ramp.
- Map: the hunter's place on an area's picture no longer starts in the middle and drifts as the area is explored: each area starts from a box taken from the logs (map 1 and 9 so far), the boxes learned in play are saved (mhgu-mapbox.txt, next to the settings file) and loaded the next time, and the picture has a small margin. Other maps still learn from zero the first time.
- Mods (Definitive Edition and other code mods), from morerokk f8d96a16, 9feec747, a08fbae0: a patched function calling another patched one now runs the port's hook on it (Village quests in the Hub went all on the 7-star board); a plugin's hook inside a function plus another at its entry no longer recurses until the stack runs out at startup; room for 2048 hooks and 2048 code ranges (it was 1024: a full table failed silently, now logged as [interp]); the Hub counter no longer adds a Village quest while the quest list is still loading. Not tested with the mod here.
- From morerokk: tall grass (Marshlands) no longer shades the blades hidden behind the front one in the main pass (the shadow pass already wrote their depth); same picture, less GPU work. Not tested in game.
- Touch controls: the Rise skin is gone, every control draws its own look (bronze and gold; Hunter: wine and yellow). New "Interface colour" (System > This menu: Default / Blue / Green / Crimson / Violet / Silver) tints the menu and the touch controls.
- From morerokk: SGSR 2 upscaler (Android, Upscaler row: FSR 3.1 / SGSR 2; works on Vulkan 1.1 such as Mali; needs a restart; falls back to plain scaling if it cannot start) and the game's FXAA written by hand (only when FXAA is on). Not tested in game.

- From khorne, ported by hand: Low-end HUD (Screen / 720 lines / With the 3D) in Graphics when Low-end mode is on; Camera on the right half only (Touch); 3D resolution up to 200% (red above 100%, at your own risk); FPS limit up to 240 on phones with the list 15/20/30/60/90/120/144/240; Comforts: B cancels sharpening, No time limit on rewards, End the wait (held) after a quest. The thermal-status change is out again (not wanted).
- Third batch from khorne (ported by hand where our files differ): Supply Box without the wait between items, the screen's frame-rate vote follows the FPS limit (Android), "Fade leaves at the camera" (Graphics, off by default; helps FPS with the camera inside a bush), a severe thermal reading with a cool battery is no longer a pause. Not taken: crossplay with MHXX, End the wait, comforts, 3D resolution 200%, GPU driver row, Camera on the right half (they touch settings files we changed; ask if you want any one).
- More from morerokk: Vulkan vertex copies shared between draws, extra NVN command memory past 20 MB, 1024 interpreted functions for mods, faster hook/interpreter address lookups, movie decoder register fix, custom window size capped to the screen. Left out: cheat overlap warnings, return checks, title exit, hub listing (they need code we do not have).

- From khorne's 1.0.2 to 1.2.1 (picked one by one, only what applied without touching our HUD, touch or map code): fixes for monster names, controller mapping and rumble, touch run and training advice, crossplay and chat text (UTF-8/CJK), 256 public rooms, pipeline cache, PowerVR/Android robustness, settings file negative numbers, and more. From morerokk: FSR 3.1.6 reprojection fix, keyboard state size, menu pointer, ImGui cursors. Left out: heat limit, item wheel, weapon tree (ours stays).

- Colours: the settings menu's three themes and the touch controls are back to the game's own palette (bronze and gold on dark leather; Hunter: wine red and yellow) instead of the monochrome grey; the same structure.

- Map: the area he is in is taken from where his position jumps (the game reads the next area's archive before he gets there), so each area's bounds stay its own.

- [hudw] log reworked: pieces of the status layer are compared as a set per frame ("+" new, "-" gone, the draw order moves), each with its picture handles and the other constant blocks.

- The Hunter HUD now leaves the game's weapon gauges alone by itself when a mod's folder changes the hunt HUD layouts or sheets (logged as [hunt] a mod changes…); KeepWeaponHud forces it.

- KeepWeaponHud (off by default): the Hunter HUD leaves the game's own sharpness and weapon gauges in place, so mods that change a weapon's interface show as made.

- HUD log: the status layer's pieces are watched all the time (with the Hunter HUD or HudLog on); each change in a piece (colour, picture window, size) goes to the log as [hudw], so a weapon's gauge states can be read with no marks.

- Log marks 23..29 for the weapon HUD (states, full/empty, ammo change, extra bottles); each also logs the game's HUD pieces of the next frame ([hud] lines), to read what each weapon gauge draws.

- Map: uses each area's own picture (HD_mNNaMMdn) with its own bounds, since the game's positions restart in every area; fewer fog rings (lighter to draw).

- Map: now sepia and gold like Wilds, orange arrow; the quest's map is found from the stage archives the game reads (and logged as [mapfile]). The item bar's touch arrows are hidden while the Wilds item bar is on.
- Map (MapHud, off by default): round Wilds-style map that takes the game's map place and size (move/size it in the HUD editor), teal-graded game map art, view cone, compass ring, red breathing vignette in combat. Fixes: stray red circle in villages (uninitialised view), radial menu dying with the Wilds item bar.
- The game's own HUD pieces (HD_hud00, read at run time like the item icons): the radial menu's places and the item bar's use the game's dark octagon plate, its Y / L button badges replace the drawn letters. A sprite helper (game_sprite) draws any rectangle of any sheet for the weapons' HUD to come.
- The map in a circle, Wilds-style (map_draw): the game's picture of the quest's map (HD_map_NNdn) inside a disc round the hunter, his arrow, a compass ring and, when a monster has noticed him, a breathing red vignette along the rim. Drawn only once the map's number and the hunter's place are read from the game: not yet (log marks 21 "I walk" and 22 "I change area" record the hunter block meanwhile).
- Item pictures: the radial menu and the Wilds item bar draw the game's own item icons (HD_cmn_icon_GSM_NOMIP.tex, read from the player's game files at run time, nothing of the art is in the repository; tinted by the item's colour number). The reader (gametex_decode.h) understands the Switch build's .tex: 24-byte header, block-linear pixels, RGBA8 / BC3 / BC1. An item whose cell is empty (the whetstones) keeps the drawn picture. Log: "[hunt] picture sheet ...".
- Item bar: an optional Wilds-style bar in the game's own place (ItemBarHud): the selected item in a yellow-edged octagon with its count and the L / Y labels, its neighbours beside it, a name strip under it. Not with a bow or a bowgun (their bar also holds the ammo and coatings list).
- Hunter health line: it takes the colour of what the hunter suffers (poison, paralysis, sleep, stun, the element blights, defense down, the frenzy virus). The colours are in; where the game keeps each status is not decoded yet: marks 13..20 in the log tools write the hunter block's changes ("[stat]") for 12 s after each.
- Item bar: an optional radial menu (Mods > Item bar and radial menu: ItemRadial, ItemRadialSize). A long press on the item bar opens ten octagonal places on a circle round the bar's own place (the nine first usable items of the pouch and a whetstone in the tenth, with their counts); slide to one, a stroke points at it, and let go to select and use it (the pouch slot is chosen as the wheel does, hle/itembar.c itembar_select, then R + Y). The pouch is read through the pointer found by the log (itemData.itm says what is usable, the item text the names).
- Monsters: the coloured dots over the names are gone; when a monster gets angry or tired a notice with the word (ENFURECIDO / AGOTADO, English too) opens under the bars, holds a few seconds and fades.
- Monster names: a thinner outline, so the letters read on any scenery.
- Damage numbers: the critical effects (Wilds' flare, Rise's slash, the classic spark) were only drawn with the colour set to "By hit"; now with any colour. Wilds' flare is redrawn, over the figures: a four-point star, streaks, rays, a halo and twinkling sparkles.
- Hunter HUD: with a menu of the game open (pause menu, pouch, a chest) the game's own status no longer comes back: the Hunter HUD stays drawn (no monster bars or numbers over the windows), and the game's status pieces are taken by their region in the menu as well.
- Log: "[bagnow]" every 10 s in a quest: the item bag read through its pointer (to check it is the same place in every play).
- Log tools: "search the item bag" also looks for the pointers to the bag ("[bagref]") now that its layout is known: u16 item id + u16 quantity pairs.

- Log tools: new action "Log: search the item bag" scans the guest heap for the bag's first quantities and logs `[bag]` hits (diagnostic for the item bar / radial menu).
- Menu: the hunting aids are sorted into their own pages under Mods: Hunter HUD, Monsters (bars and map), Damage numbers, and Log tools; they no longer sit in the middle of Graphics > Screen and HUD.
- Log: the equipment structure around the equipped weapon is dumped once per change ("[equip] -64:" ...), to find the item pouch for the item bar and its radial menu.
- Hunter HUD sharpness: the colour comes from the game's own tables (kireajiData.kad and weaponNNLevelData, read from the romfs, mods included) for the equipped weapon (its entry at hunter+0x13c4 -> +0x1c), for any weapon; the old 50-a-piece guess stays only if the weapon can't be read. "[equip] hunter+13c4" in the log tells what was read.
- Settings: "Log: search the equipped weapon" scans the guest heap for the save's equipment entries of the weapon's class and logs them as [equip] (to find where the equipped weapon's id and level are, for the exact sharpness).
- Hunter HUD: low health only zigzags the health line (up and down), as Wilds; the stamina line is 150 units long too (600 = 100) with the dashed boost track, and out of combat it alone comes out under 35% stamina.
- Hunter HUD: the weapon is read from the game (the model's name the hunter points at), so the "weapon gauge" menu choice is gone. New chamfered gauges for the Great Sword/Hammer/Bow charge, Long Sword spirit, Dual Blades demon (ring and flame), Gunlance shells and heat, Switch Axe, Insect Glaive.
- Hunter HUD bars out of combat: only the emblem shows; the bars come out with a monster in the zone or while L is held, and hide again 3 s after (immediately on releasing L with no monster).
- Hunter HUD: health line is 150 units long (100 base, dashed surplus), tremble below 50% health that grows as it drops, hides to just the emblem out of combat (setting), Wilds-style clock replacing the game's, monster stamina line and tired/rage state on the bar.

# Changelog

## Unreleased

- Menu (Hunting Aids): eight "Log mark" rows (rage, tired, poison, paralysis, sleep, stun) that note the time in the log and record every change in the monster for the next seconds, to find where each state lives.
- Share log from the settings restarts the log afterwards (log_reset.flag), so the next share holds only the next play.
- `[wep]` log lines: what the pointers around the sharpness in the hunter's block point at, to find the weapon's sharpness segments.

- Share log from the settings (the game not crashed): the share screen closes itself once the list of apps opens, so coming back from the app lands in the game and nothing has to be closed.

- env.txt (MHGU_ lines, in the app's files folder) is now read in every build, to test driver workarounds on a phone.

- Hunter HUD: low health now makes the health line and the emblem tremble (harder the lower it is), as in Wilds.
- Hunter HUD, Charge Blade: sword energy bar coloured by level (yellow, red), five phial vials, and a shield icon tinted by the charge used with a ring for the time left. Reads the CB values decoded from the logs.
- Log: `[hunt] hit hooks` lines say whether the damage hooks are running.

### Hunting aids: Wilds HUD pieces

- Damage numbers now have three looks: Classic (the port's own, unchanged), Wilds and Rise (recreated from scratch; no art or code of those games or of any mod is used). Both use Inter SemiBold's figures (embedded, cut down to digits and signs; SIL OFL 1.1, see THIRD_PARTY_NOTICES), their own pop-in and fade, and, with the By hit colour, a critical flare (Wilds: a star just under the number; Rise: a slash behind it). The old Outlined, Compact and Burst styles are gone (saved settings naming them map to Wilds and Rise).
- New settings: Damage number scale (50-200 %), Critical flare scale (50-200 %), Monster bar look (Classic plate, Wilds line or Blue, a slanted blue bar with the numbers under the name) and Hunter HUD (off by default: Wilds-style health line with the loss animation; stamina, sharpness and the weapon gauge draw once their memory places are confirmed).
- Monster health bars have a Wilds line look (emerald, gold and red by health, a tick at the fill's end, a chunk that shows the damage just dealt and shortens by itself, bone ornaments).
- Hunter HUD: it now takes the place of the game's health, stamina, sharpness and weapon gauge (the game's are not drawn while it draws) and reads them from the hunter's block (health +0x13d6, most +0x13d8, red part +0x13da; stamina +0x13e0 of +0x13e4; sharpness +0x2774 of +0x2778). New setting Hunter HUD: weapon gauge, with a design for each weapon (Great Sword, Long Sword, Dual Blades, Hammer, Gunlance, Switch Axe, Charge Blade, Insect Glaive, Bow). Monsters' bars can show coloured dots over the name for their state once the places are read (the log's [mon] lines).
- Damage numbers: the log now always carries the first 80 hits read ([hunt] hit ... critical) and the hits from a place with no path (a weapon's mod), to find why their critical flare is missing.
- Log: with the Hunter HUD on, the log also carries [ui] lines (the hunter's whole block, the other players' and Palicos' objects, the game's control block and the quest's: the item bar, hunting arts, map and Palico health places). Monsters' names and figures have a dark outline so they read over any scene.
- Adreno on a Vulkan 1.1 driver: the 2x MSAA floor now holds at 720 lines too (a Redmi 23076RA4BC drew the game's glyph sheet as a grid over the hub at 1640x720 with MSAA off). [Performance] AdrenoFix Off lifts it.
- Gather everything in one press and the hunting aids are reachable in the menu again (Mods and cheats > Hunting and gathering; Graphics and audio > Screen and HUD).
- Debug: with the Hunter HUD or the monster bars on the log also gets the monster's block ([mon] lines). HudLog = 1 (2: also a whole-block dump every 5 s) in [Hunting Aids] of the ini (MHGU_HUD_LOG also works on desktop) logs the changes in the hunter's block and the quest clock, to find the HUD's memory places.

## 1.0.1.5 — 2026-12-04

### ReShade Build 2 and HUD protection

- Added the opt-in pre-HUD ReShade path for both colour-only and depth-dependent effects.
- Added scene-depth pairing for pre-HUD execution so compatible depth effects, including ADOF/DOF, can run before later HUD draws.
- Kept the pre-HUD depth lookup non-consuming until the colour/depth pair is validated, preserving the normal presentation fallback when pre-HUD setup cannot start.
- Prevented a second ReShade execution at presentation after the pre-HUD executor has started, avoiding duplicate FRAMECOUNT and persistent effect-state updates in the same frame.
- Added diagnostics for pre-HUD depth pairing, depth-technique execution/skips/failures, and pre-HUD fallback reasons.
- Added Full Purple and qUINT ADOF HUD-protection example presets and expanded the root README and ReShade user guide with preset-authoring and troubleshooting instructions.

### Compatibility notes

- HUD protection remains opt-in and is off by default.
- The pre-HUD path requires FSR and the PS1 colour filter to be disabled. Frame generation and HDR10 presentation bypass the native ReShade executor and should remain disabled while validating this path.
- If pre-HUD setup fails before ReShade execution starts, that frame may use the ordinary present-time path, where the presented image can already contain the HUD.
- Depth-dependent effects still require a valid scene-depth attachment; unavailable depth causes those techniques to be skipped rather than supplied with fabricated depth.

### Build and validation

- Version metadata updated to 1.0.1.5 (versionCode 20).
- APK release build and on-device validation are pending; this version bump did not trigger a GitHub Actions build.

## 1.0.1.4 — 2026-11-27

### Memory layout and diagnostics

- Expanded the Forge plugin image region from 12 MiB to 50 MiB.
- Kept the existing 1 MiB trampoline region and 1 MiB Forge-stub region.
- Rebalanced the fixed guest address-space span before the game's heap: HLE Heap is now 26 MiB, with HEAP_BASE unchanged at 0x08000000.
- Derived the plugin, trampoline, stub and HLE boundaries from shared layout macros and added a compile-time minimum-size guard.
- Added plugin-region usage/free-space and HLE-heap startup usage logs.
- Improved the HLE heap-exhaustion message to report used capacity and configured limit.

### Build and validation

- Android Release build and on-device runtime validation have not yet been performed for this version.
