# ReplayLook

**Keeps your own outfit, hair and beard when you replay a story mission in Red Dead Redemption 2.**

[![Platform](https://img.shields.io/badge/platform-Windows%20x64-lightgrey)](#requirements)
[![Game](https://img.shields.io/badge/game-RDR2%20story%20mode-red)](#)
[![Licence](https://img.shields.io/badge/licence-MIT-blue)](LICENSE)

---

## The problem

When you replay a mission, RDR2 does not read your save. It forces Arthur or John into the
mission's own hard-coded look — specific clothes, specific hair, specific beard — and there is no
in-game option to turn that off. Everything you assembled is gone for the duration of the replay.

## What this does

ReplayLook records the appearance you are wearing in free roam and puts it back whenever a mission
swaps it out. No hotkeys, no menus, no trainer.

| Part | Covered | Notes |
|---|---|---|
| Coats, vests, shirts, pants, boots | Yes | MetaPed component + material + palette + tints |
| Hats, masks, neckwear | Yes | same |
| Gun belts, holsters, bandoliers, satchel | Yes | same |
| Hair length, style, colour | Yes | same |
| Beard level, style, colour | Yes | no beard stays no beard |
| Layering state (suspenders on/off, shirt tucked, bandana up/down) | Yes | `_UPDATE_SHOP_ITEM_WEARABLE_STATE` |
| Body weight / physique | No | ped attribute, not MetaPed — use a trainer |

## Requirements

- Red Dead Redemption 2, story mode, Windows x64
- [ScriptHookRDR2](https://www.dev-c.com/rdr2/scripthookrdr2/) by Alexander Blade
  (`ScriptHookRDR2.dll` + `dinput8.dll`, both go next to `RDR2.exe`)

ScriptHookRDR2 is **not** bundled or mirrored here — download it from the author's page.

## Install

1. Copy `ReplayLook.asi` into the folder that contains `RDR2.exe`.
2. Install ScriptHookRDR2 if you do not have it yet.
3. Start the game.

If ScriptHookRDR2 is missing, the plugin does not fail silently: it shows a popup with the download
link and writes `ReplayLook_MISSING_SCRIPT_HOOK.txt` next to `RDR2.exe`.

## Usage

1. In free roam, wear whatever you want.
2. Replay any story mission.

Changing clothes in free roam just refreshes the record; the plugin will not fight you. Player
control being off (wardrobe, shops, pause menu) is **not** treated as a mission override, so
changing your outfit at camp works normally.

## Verify it is running

After entering free roam, `ReplayLook.log` appears next to `RDR2.exe`. It gets a `beat:` line every
10 seconds with a rising `iters` counter. In a replay, a `restore #n` line appears when your look is
put back, and `ok=1 fixes=0` means it is stable and idle.

## How it works

RDR2 describes the whole character appearance with MetaPed data, so clothing, hair and beard can be
captured and re-applied as one set:

```
GET_META_PED_ASSET_GUIDS             -> drawable / albedo / normal / material
GET_META_PED_ASSET_TINT              -> palette / tint0..2
_GET_SHOP_ITEM_COMPONENT_AT_INDEX    -> shop item + wearable state
_GET_PED_COMPONENT_CATEGORY_BY_INDEX -> component category
GET_ENTITY_MODEL                     -> which ped the snapshot belongs to
```

Restore path:

```
_RESET_PED_COMPONENTS      drop everything the mission added
_APPLY_SHOP_ITEM_TO_PED    re-dress with whole shop items
_UPDATE_SHOP_ITEM_WEARABLE_STATE  put the layering states back
_SET_META_PED_TAG          fallback: apply the components one by one
_UPDATE_PED_VARIATION      rebuild the ped
```

Design details worth knowing:

- **Change detection is an existence check**, not a hash comparison: "are all of my drawables
  present, and is there any foreign category on the ped". Component ordering cannot cause false
  triggers.
- **Debounced adoption.** A new look is only recorded after it stays unchanged for two scans, so
  wardrobe previews are not captured halfway through.
- **Exponential backoff.** Restores wait 2s / 4s / 8s / 16s / 20s, max 20 attempts per mission, so
  there is no per-frame rebuild and no measurable frame cost once the look is stable.
- **Model guard.** The snapshot records the ped model. If a replay puts you in the other protagonist
  (replaying an Arthur mission while playing the epilogue as John), the restore is skipped instead of
  forcing mismatched component hashes onto that model.
- **ScriptHookRDR2 runs registered scripts as coroutines.** The entry function must loop forever and
  call `scriptWait(0)` once per frame; a function that returns is finished and never called again.

## Compatibility with other clothing mods

**Not tested yet.** The plugin stores whatever the ped is actually wearing at runtime, so modded
clothing should be captured and restored the same way vanilla clothing is — but this has not been
verified with any clothing pack.

- Items registered through the shop / MetaPed systems (how LML clothing packs expose their items)
  should resolve like vanilla items.
- Loose `.ydd` components without a shop entry: the drawable can still be read, but the wearable
  state may not resolve, so a few layered pieces could intersect.
- Texture or model replacements of vanilla items should be unaffected — the hashes do not change.

If something looks wrong, post the log line starting with `base[` — it names the drawable and
category.

## Limitations

- The record lives in memory for the session; it is captured again automatically next time you are
  in free roam.
- Replays of the other protagonist's missions are intentionally left alone (see model guard).
- If a mod replaces the entire player ped model, look restoration is out of scope.
- Story mode only. ScriptHookRDR2 does not run in Red Dead Online.

## Building from source

No SDK required — the plugin resolves the ScriptHookRDR2 exports at runtime with `GetProcAddress`.

MSVC (x64 Native Tools Command Prompt):

```cmd
cl /nologo /O2 /EHsc /MT /LD ReplayLook.cpp /link /OUT:ReplayLook.asi
```

MinGW-w64:

```sh
g++ -O2 -Wall -Wextra -Wno-cast-function-type -shared -static -o ReplayLook.asi ReplayLook.cpp
```

Output is a 64-bit PE DLL that imports only `KERNEL32.dll`, `USER32.dll` and `msvcrt.dll`.

## Uninstall

Delete `ReplayLook.asi`. No game files are modified, no save data is touched.

## Licence

MIT — see [LICENSE](LICENSE).

## Credits

- **Alexander Blade** — ScriptHookRDR2
- **alloc8or** — [rdr3-nativedb-data](https://github.com/alloc8or/rdr3-nativedb-data) (native hashes and signatures)
- **Rockstar Games** — the game

No game assets are redistributed. This project ships no Rockstar or Take-Two content.
