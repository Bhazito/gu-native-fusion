# Changelog

## Unreleased

### Hunting aids: Wilds HUD pieces

- Damage numbers now have three looks: Classic (the port's own, unchanged), Wilds and Rise (recreated from scratch; no art or code of those games or of any mod is used). Both use Inter SemiBold's figures (embedded, cut down to digits and signs; SIL OFL 1.1, see THIRD_PARTY_NOTICES), their own pop-in and fade, and, with the By hit colour, a critical flare (Wilds: a star just under the number; Rise: a slash behind it). The old Outlined, Compact and Burst styles are gone (saved settings naming them map to Wilds and Rise).
- New settings: Damage number scale (50-200 %), Critical flare scale (50-200 %), Monster bar look (Classic plate, Wilds line or Blue, a slanted blue bar with the numbers under the name) and Hunter HUD (off by default: Wilds-style health line with the loss animation; stamina, sharpness and the weapon gauge draw once their memory places are confirmed).
- Monster health bars have a Wilds line look (emerald, gold and red by health, a tick at the fill's end, a chunk that shows the damage just dealt and shortens by itself, bone ornaments).
- Gather everything in one press and the hunting aids are reachable in the menu again (Mods and cheats > Hunting and gathering; Graphics and audio > Screen and HUD).
- Debug: HudLog = 1 (2: also a whole-block dump every 5 s) in [Hunting Aids] of the ini (MHGU_HUD_LOG also works on desktop) logs the changes in the hunter's block and the quest clock, to find the HUD's memory places.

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
