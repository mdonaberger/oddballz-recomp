<p align="center">
  <img src="oddz.png" alt="Oddballz logo" />
</p>

<h1 align="center">Oddballz Recompiled</h1>

Static recompilation of **Oddballz - Your Wacky Computer Petz** (1996, PF Magic)
from its 16-bit NE modules to native C on macOS / Apple Silicon. The lift runs
the game's own binaries - `ODDBALLZ.WAD` (host shell), `ODDZITRO.DLL`,
`OSNDCLBK.DLL`, `SOSLIBOD.DLL` and the egg module `WALRET.ODD` - against a
Win16 API layer implemented on SDL2/Cocoa. The recomp is built and run locally
from your own copy of the game; nothing derived from the retail binaries is
committed here.

## Status

The game boots and is interactable. The playpen window and cabinet render, all
seven eggs load into the incubator, eggs hatch by dragging them into the
playpen, the hatched Oddballs animate and respond to petting, toys and the
engine's own sounds work, menu bar and dialogs respond, and per-pet settings
persist across runs. The last commit (`1e6a265`) addresses pet body colour via
backend and palette-seeding changes; that change is in the working tree and
awaits a clean verification pass.

- **Zero `unimplemented:` Win16 calls** in verified runs, and zero engine aborts.
- **Audio**: the engine's own WAVs play through SDL at 22050 Hz mono.
- **Input**: clicks, drags and Cmd+Q / window close are delivered to the guest;
  the Cocoa menu bar is built from the game's `RT_MENU` resource.
- **Persistence**: `game/install/ODDBALLZ.INI` and per-pet `.INI` files
  (`Brand New Egg`, `Last Day/Month/Year`) round-trip.

Known gaps and caveats are in [the roadmap](#roadmap-ticket-pipeline) and in
`work/diagnostics/BLOCKER.md` (generated, gitignored).

## Getting started

You need **your own copy of Oddballz** (the ISO
`game/Oddballz - Your Wacky Computer Petz (P.F. Magic).ISO`) and **your own
serial number**. Nothing from the game, nor any lifted C, is shipped here.

Tools: Python 3 with `capstone`, `7z`, CMake/Ninja or `clang`, `sdl2-config`
and `SDL2_ttf`, plus a checkout of
[pcrecomp](https://github.com/mdonaberger/pcrecomp) (override its location with
`PCRECOMP_DIR`; from this repo the default resolves to
`../../pcrecomp`, e.g. `forge.mitch.science/rea-projects/pcrecomp`).
`tools/relift.py` expects `pcrecomp/tools/ne/` and `pcrecomp/tools/assets/`.

```bash
# 1. Extract and verify the disc payload (ODDBALLZ.WAD SHA-1, 14 egg code images)
python tools/relift.py --prepare-only

# 2. Lift the NE modules into work/src, work/runtime and work/mem_image.bin
python tools/relift.py            # pcrecomp's code map; add --ida for IDA 9's maps

# 3. Build build/oddballz (Mach-O arm64)
sh work/diagnostics/build.sh

# 4. Run from the repo root (game data resolves relative to cwd)
./Oddballz.command
```

`Oddballz.command` is the double-click launcher. The engine looks for
`game/install` relative to the working directory, so always launch from the
repo root. Do not wrap runs in `timeout`: SIGTERM becomes `SDL_QUIT`, which the
engine treats as its exit-time "How to Order" dialog rather than a normal quit.
Before relaunching, kill any existing instance (`.omp/rules/kill-oddballz-before-relaunch.md`).

### Supply your own serial

The serial is licence data and is not included. Put it in
`game/install/ODDBALLZ.INI` under `[ODDBALLZ]` as `Serial Number=...`; the
runtime prints a reminder if it is missing. The game writes settings and saves
back into `game/install/`, so keep a copy of anything you care about.

## Layout

```
tools/          relift.py (extract, verify, lift, two lift patches), entry_seeds.json
runtime/        game.c (Oddballz facts for the shared Win16 runtime), win_ini.ini
runtime/macos/  SDL2/Cocoa host, Win16 shims, NE resource loader, audio
Oddballz.command   double-click launcher
work/           generated lift, mem_image.bin, diagnostics (gitignored)
game/           your ISO and extracted install (gitignored)
build/          object files and build/oddballz (gitignored)
```

`tools/relift.py` applies two post-lift patches to `work/src/seg017.c`:
`patch_ball_colours()` swaps the fill/outline source offsets in `seg017_2608`
so balls fill with their breed colour rather than the outline colour, and
`patch_palette_table()` seeds the engine's RGB table at `ds:0x6228` from
`out/pal` (`recomp_game_palette_rgb()` in `runtime/macos/win16_impl.c`), since
the engine's own script parser only populates the blue channel.

## Roadmap - ticket pipeline

There is no ticket-file directory in this repository: no `tickets/`,
`STATUS.md`, or `PLAN.md` has been created for Oddballz. The pipeline below is
reconstructed from `work/diagnostics/BLOCKER.md`, the git history and the
current tree, so the status column reflects evidence on disk rather than a
formal ticket tracker.

| # | Workstream | Status | Evidence / what remains |
|---|-----------|--------|-------------------------|
| 1 | Disc extraction and payload verification | **Done** | `prepare()` in `tools/relift.py`: ISO extraction via 7z, `is3extract.py`, `WAD_SHA1`, 14 `.ODD`/`.ODX` code-image hashes; 14 eggs census. |
| 2 | NE lift and link | **Done** | 5 modules lifted, 23,813 functions, `work/mem_image.bin` 1.0 MB, Borland EH guard at WAD seg 67, 0 unresolved imports. |
| 3 | Boot, modules and resources | **Done** | Boot → C0 → InitTask → InitApp; modules load, ODD/ODX cross-half resource fallback, 22 `[ne] loaded` lines in verified run. |
| 4 | Playpen painting and frame pipeline | **Done** | `SetTimer` posts `WM_TIMER`, `InvalidateRect` queues `WM_PAINT`, `g_present` reaches `g_fb`; cabinet 648×508 / 640×480, 181 colours in captures. |
| 5 | Eggs, hatching and pet behaviour | **Done** | All 7 eggs load; drag-to-hatch (`MUTATE*.WAV`), petting reactions, hatchling and walking Oddballs. |
| 6 | Audio | **Done** | Engine's WAVs through SDL; 550 WAVs queued in a hatch-and-hold run, zero unimplemented Win16 imports. |
| 7 | INI persistence and serial gate | **Done** | `GetPrivateProfileIntA`/`WritePrivateProfileStringA`, per-pet `.INI` round-trip, user's serial respected in `ODDBALLZ.INI`. |
| 8 | macOS window, focus, quit and menu bar | **Done** | `mac_make_key()` fixes non-key SDL window; `request_host_quit()` drains busy-poll shutdown; `mac_build_menu_bar()` builds File / Options / Help from `RT_MENU` 1000 (General Options opens dialog 613). |
| 9 | Pet body colour / palette fidelity | **In progress** | `patch_ball_colours()` + `patch_palette_table()` (uncommitted in `tools/relift.py`, `runtime/macos/win16_impl.c`, `runtime/macos/extra_win16_purges.c`, plus `host_win32.c`/`sdl_backend.c` backend work at `1e6a265`). Purple 95 seen in hatch captures; exact grub density and backdrop quantization (out/pal index 23 vs 24) unconfirmed. Needs clean rebuild + capture verification and commit. |
| 10 | Toy and pet-drag interaction parity | **Partial** | Earlier-session checks show toy drags and `HK_XTRA*` sound lookups; scripted drags at y=266 are not conclusive for specific toy pickup or pet carry, and some drag origins loop the engine. Pin down toy/slot hit rectangles. |
| 11 | Golden-master pixel comparison | **Blocked** | XP SP2 VDI converted to QEMU hangs in NTLDR real-mode boot (`2000:c3b`) under TCG across CPU/machine/icount variants; Parallels CLI Pro-gated. Parity currently checked against the game's own data (`out/pal`, LNZ `[Ballz Info]`, WAVs) rather than a live Win95 capture. |
| 12 | Full UI feature sweep and regression gate | **Not started** | "Create Starter Kit" calls `SETUP.EXE` and reports the engine's own error (expected under the minimal extraction). No automated UI gate or release packaging on macOS yet. |

### Next actions

1. Verify the current working-tree palette fix end to end: `python tools/relift.py`,
   `sh work/diagnostics/build.sh`, then launch once and capture a hatched pet in
   its breed colour; commit the verified change.
2. Resolve the toy/pet-drag hit-test ambiguity with scripted `RECOMP_INPUT`
   drags against measured toy and egg slot rectangles.
3. If pixel-exact parity is required, bring up a working Windows 95/XP host for
   a golden-master capture; otherwise record the current data-derived parity as
   the accepted gate.

## Diagnostics

- `RECOMP_INPUT="DELAY:STEP;..."` - scripted clicks, keys and `Dx1,y1,x2,y2`
  drags (plus `w<dlg>` waits) in `runtime/macos/sdl_backend.c`.
- `RECOMP_DUMP_WIN`, `RECOMP_DUMP_BLIT`, `RECOMP_DUMP`, `RECOMP_WATCHDOG` -
  frame/surface dumps, guest memory dumps and call-ring hang reports.
- Headless runs from `work/*.log` and `work/captures/` are diagnostic artefacts,
  gitignored alongside `work/`.

## Legal

The code in this repository is original work; the game is not included and is
not licensed here. Oddballz is © 1996 PF Magic. Its binaries, artwork, sounds,
data files and your serial number belong to your own copy, and `game/` and
`work/` are gitignored so nothing derived from them is redistributed. You need
a copy you already own for any of this to run.
