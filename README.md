# TLOU1 Trainer (single-player, Windows x64)

External trainer + DirectX 11 / ImGui overlay for *The Last of Us Part I* (PC, **offline single-player only**).

> **Read this first**
> * No game offsets, patterns or weapon ids are shipped. They change with every game patch, and
>   guessing them would corrupt memory. `config.json` ships **fully unconfigured**; each feature
>   shows *"(needs offset)"* and does nothing until you fill it in.
> * The code was written without access to a Windows compiler, so expect to fix a typo or two on the
>   first build. Please report compiler errors and I will fix them.
> * Run the game in **Borderless Windowed**. An exclusive-fullscreen game cannot be overlaid.
> * Back up your saves before using inventory / patch cheats.

## Build (Visual Studio 2022, x64)

Requirements: Windows 10/11, Visual Studio 2022 (Desktop C++ workload), CMake >= 3.20, Git, internet
(first configure downloads Dear ImGui v1.91.5 and nlohmann/json 3.11.3).

```bat
cd TLOU1_Trainer
cmake -S . -B build -G "Visual Studio 17 2022" -A x64
cmake --build build --config Release
```

Output: `build\Release\TLOU1_Trainer.exe` (+ `config.json` copied next to it).
Use `-DTRAINER_REQUIRE_ADMIN=OFF` if you do not want the UAC prompt (the trainer needs admin only if
the game itself runs elevated).

## Use

1. Start `TLOU1_Trainer.exe`, then the game (Borderless Windowed). Process name defaults to `tlou-i.exe`
   (change `"process"` in `config.json` if yours differs).
2. Hotkeys (global while the game or overlay is focused; NumLock must be ON for numpad keys):

| Key | Action |
|---|---|
| `Alt+W` | Main overlay (fade/scale animation, click-through when closed) |
| `Alt+E` | Infected (crimson/orange glow) and Human (cyan glow) highlight |
| `Alt+G` | Weapon menu (rebind in Settings tab) |
| Numpad 1-9,0 / Decimal / `Numpad +` | Player cheats, exactly as in the spec |
| `Ctrl+Numpad 1/2/3`, `F1`..`F9` (`Shift+Fn` = decrease) | Inventory cheats / adjusters |
| `Alt+Numpad 4` / `Ctrl+Numpad 4` | Damage multiplier up / down |

Modifiers are matched exactly, so `Numpad 4`, `Alt+Numpad 4` and `Ctrl+Numpad 4` never collide. Hotkeys
fire once per press (edge detection) and are ignored while typing in a search box.

## Filling in `config.json`

Pointer chain: `addr = moduleBase + base`, then for each offset `addr = *(u64*)addr + offset`.
Hex strings (`"0x1A2B"`) or decimal are accepted; `//` comments are allowed.

1. **Freeze cheats** (health, ammo, stamina...): find the value in Cheat Engine, run "pointer scan" for the
   address, restart the game to confirm the chain survives, write it as `base` (static part relative to
   `tlou-i.exe`) + `offsets`.
2. **Patch cheats** (no recoil, no reload, rapid fire, one-hit kill, ignore crafting): use "Find out what
   writes/accesses", copy a stable byte signature around the instruction into `pattern` (`??` = wildcard,
   first byte must be concrete), set `patchOffset` to reach the instruction, put the exact current bytes
   in `original` and the replacement in `patched` (same length, e.g. `90 90 90`). If the bytes in memory
   do not equal `original`, nothing is written (this is what protects you after a game update).
3. **Adjusters** (`edit_*`): chain to the item count (int32) + `min/max/step`.
4. **ESP**: needs an entity pointer array, per-entity position / type id offsets, the type ids that mean
   *infected* vs *human*, and the 16-float view matrix (`columnMajor` if needed). Player position is used
   for distance.
5. **Weapons**: set each weapon's game id in `weapons[]`. `spawn.giveSlot` is where the equipped-weapon id
   is stored. *Drop in front* additionally needs `player.forward` (or `player.yaw`) and the experimental
   `spawn.functionRva`: the trainer runs that function in the game with `rcx = weaponId`,
   `rdx = &float[4]{x,y,z,1}`. Only enable it if you have reverse-engineered a function with that shape,
   because calling the wrong function can crash the game.

## Crash safety

* All reads/writes validate range, size and success; failed reads simply pause that cheat ("Waiting for
  game data...") and resume automatically after loading screens / cutscenes.
* Code patches verify the original bytes first and are restored on disable and on exit.
* Handles are RAII-wrapped; the trainer survives the game closing and re-attaches when it restarts.

## Layout

```
src/process.*   attach, ASLR base, validated RPM/WPM, pattern scan, remote call
src/offsets.*   config.json model + parser
src/cheats.*    cheat catalogue, hotkeys (debounced), write engine
src/esp.*       entity reading, world-to-screen, glow drawing
src/spawner.*   give / drop-in-front
src/overlay.*   DX11 transparent window, ImGui UI, animations, toasts
src/main.cpp    loop
```
