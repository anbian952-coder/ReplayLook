# ReplayLook

**Keep your own outfit, hair and beard when replaying a story mission in Red Dead Redemption 2.**

RDR2 replays a mission with the mission's hard-coded look: it does not read your save, and there is
no in-game option to disable that. ReplayLook captures the player's MetaPed appearance in free roam
and puts it back automatically whenever a mission swaps it out. No hotkeys, no menus.

## What it covers

- coats, vests, shirts, pants, boots
- hats, masks, neckwear
- gun belts, holsters, bandoliers, satchel
- hair length / style / colour
- beard level / style / colour
- layering states (suspenders on/off, shirt tucked, bandana up/down)
- palette and all three tints

Not covered: body weight / physique - that is a ped attribute, not MetaPed data.

## Build

Requirements: an x64 C++ compiler. Tested with MinGW-w64 GCC 16.2 and MSVC 19.

MSVC (x64 Native Tools Command Prompt):

```cmd
build.bat
```

MinGW-w64 / MSYS2:

```sh
g++ -O2 -Wall -Wextra -Wno-cast-function-type -shared -static -o ReplayLook.asi ReplayLook.cpp
```

Output: `ReplayLook.asi` (x64 PE DLL). No SDK is needed: the plugin resolves the ScriptHookRDR2
exports at runtime with `GetProcAddress`.

## Install

1. Install [ScriptHookRDR2](https://www.dev-c.com/rdr2/scripthookrdr2/) - copy `ScriptHookRDR2.dll`
   and `dinput8.dll` into the folder that contains `RDR2.exe`.
2. Copy `ReplayLook.asi` into the same folder.
3. Start the game.

## How it works

RDR2 describes the whole character appearance with MetaPed data, so clothing, hair and beard can be
read and re-applied as one set:

```
GET_META_PED_ASSET_GUIDS             -> drawable / albedo / normal / material
GET_META_PED_ASSET_TINT              -> palette / tint0..2
_GET_SHOP_ITEM_COMPONENT_AT_INDEX    -> shop item + wearable state
_GET_PED_COMPONENT_CATEGORY_BY_INDEX -> component category
```

Restore: `_RESET_PED_COMPONENTS` -> re-apply shop items -> write wearable states ->
`_UPDATE_PED_VARIATION`.

The "did it change" test is an existence check (are all of the player's drawables present, is there
a foreign category), not a hash comparison, so component ordering cannot cause false triggers.
Restores back off exponentially (2s / 4s / 8s / 16s / 20s, max 20 attempts per mission), and only a
running mission (`MISC::GET_MISSION_FLAG`) counts as an override - opening the wardrobe disables
player control too, and treating that as an override would revert your outfit changes.

ScriptHookRDR2 runs registered scripts as coroutines: the entry function must loop forever and call
`scriptWait(0)` once per frame, otherwise the script ends after the first call.

## Log

`ReplayLook.log` is written next to `RDR2.exe`, rotates at 512 KB. Every 10 seconds a `beat:` line
shows a rising `iters` counter - that is how you confirm the plugin is alive.

## Licence

MIT, see LICENSE.
