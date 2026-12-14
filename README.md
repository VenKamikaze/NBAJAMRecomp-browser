# NBA JAM Recomp

*Castellano: [README.es.md](README.es.md)*

Midway's NBA JAM arcade saga, **rebuilt from its original source code** and played in one
Windows / Linux (SteamOS) application with a launcher and pause menu, CRT shaders, widescreen
modes, online play, cheats and **static recompilation** of each game's TMS34010 program.

Created by **Pocket_lucho** with **Claude** (Anthropic).
If you want to support me, go to https://buymeacoffee.com/pocket_lucho

| Game | Board | Status |
|---|---|---|
| NBA JAM (1993), rev 3.01 | T-Unit | runs from the MAME romset (its source code was never published) |
| NBA JAM Tournament Edition, rev 4.0 | T-Unit | **built from source: program and graphics byte-identical to the original ROM** |
| NBA JAM T.E. Special Edition, rev 5.02 (Asure, 2025) | T-Unit | **built from source: program byte-identical** |
| NBA Hangtime, L1.3 / L1.1 | Wolf Unit | runs from the ROMs |
| NBA Maximum Hangtime, 1.3 | Wolf Unit | **built from source: program byte-identical** (1.03 from MAME also runs) |

## Download

Windows x64 and Linux x64 (SteamOS included) packages: **[Releases](https://github.com/PocketLucho/NBA-JAM---Recompiled/releases/latest)**.
GitHub Actions builds them from this repository on every push to `main`. Unpack, copy your ROMs
into `roms/` (see below) and run `NBAJamRecomp`.

## No game data is included

Midway's code, graphics, sound and music are copyrighted, so neither this repository nor
the releases contain any of them. Each user copies their own files into `roms/`:

* MAME romsets: `nbajam.zip`, `nbajamte.zip`, `nbahangt.zip`, `nbamht.zip`
* and/or the ZIPs of the public source repositories ("Code → Download ZIP"):
  [historicalsource/nba-jam-tournament-edition](https://github.com/historicalsource/nba-jam-tournament-edition),
  [Asure/nba-jam-tournament-edition-SE](https://github.com/Asure/nba-jam-tournament-edition-SE),
  [historicalsource/nba-hangtime](https://github.com/historicalsource/nba-hangtime)

The application scans `roms/` (sub-folders and ZIPs included), recognises every file by
CRC32 and extracts what each game needs when it starts. See `dist/NBAJamRecomp/README.txt`
for the per-game list. Games built from source with `tools/build_roms.sh` (below) go to
`data/<game>/` and are used when the ROMs are not found.

## Features

* **Launcher** (games by release date, online game, settings, about, quit, status card) and a
  **pause menu** while playing (Esc, F1 or a pad shortcut) with tabs: game, cheats, video,
  controls, machine (DIP switches), system. Drawn at the window's resolution (4:3 to 21:9) with
  TrueType fonts; Spanish / English
* Every key (per player, 4 players) and every pad button can be remapped; pad shortcuts for the
  menu (Back+Start, Guide or L3+R3) and to change the filter while playing
* Up to 4 pads, one per player: a new pad takes the first free player, and Menu > Controls >
  Pad of player N gives any pad to any player (left / right trades pads with the next player;
  A, then a button on a pad, hands that pad over). An unplugged pad gets its player back when it
  reconnects
* Cheats: infinite turbo for each player, for every revision (addresses from the source code's
  link maps, checked in the emulator)
* OpenGL 2.1 / GLES 2 shaders: sharp, smooth, scanlines, CRT, curved CRT; integer
  (pixel perfect) scaling; 4:3, 16:9, 16:10 or fill
* Online play for up to 4 players: lockstep with ROM fingerprint and desync detection, over
  [vnet](https://github.com/VenKamikaze/vnet): rooms on a vnet relay (a 6-letter code, no ports
  to open; desktop and browser players together) or direct UDP by IP
* Per-game NVRAM, screenshots (F12), extra ROM folder, `--game <id>` launch option (Steam)

## Static recompilation (from your ROMs)

Besides building three of the games from their source code, the application can run each
game's TMS34010 program **statically recompiled to C++** from the user's own ROMs:

1. `tools/recomp/nbarecomp` reads the program (from `roms/` or `data/`), finds the code (the 32
   vectors, branch and call targets, code pointers stored in the ROM and the addresses the
   program logs in `recomp/<game>.miss`) and writes C++: every instruction is a label;
   branches (JRcc, JAcc, DSJ, DSJS) are native conditions and `goto`s; register instructions
   use the interpreter's own macros with the opcode as a constant; the rest call their handler
   directly, already decoded.
2. That C++ is compiled into `recomp/<game>.dll` (Windows) or `.so` (Linux / SteamOS). Modules
   only use a C interface, so any compiler works: the system's, or Zig, downloaded once when
   there is none.
3. The application loads the module (after checking it was built from those ROMs) and the
   launcher shows **REC**. Anything not recompiled runs in the interpreter and is logged in
   `recomp/<game>.miss` for the next build.

After every instruction the cycle budget and the PC are checked as in the interpreter loop, so
the result is **identical instruction for instruction**: picture, RAM and PC match the
interpreter on every frame for all five games (2,400 frames of attract mode and play), and
after one feedback pass 100% of the executed code runs from the module (~38,700-40,200
recompiled instructions per T-Unit game).

The release packages include it ready to use: `RECOMPILAR_RECOMPILE.bat` (Windows) or
`build_recomp.sh` / `Recompilar - Recompile.desktop` (Linux / SteamOS). A module only holds the
translated code: graphics, sound and the program's data still come from the ROMs (or from the
`data/` folder built from source), so a recompiled game still needs them. From the source code:
`tools/build_recomp.sh <NBAJamRecomp folder> [--windows]`. **The modules come from copyrighted
ROMs: do not share or upload them.**

## Repository layout

| Path | Contents |
|---|---|
| `src/emu` | minimal MAME-compatible device framework |
| `src/mame` | unmodified MAME CPU cores (TMS34010, M6809, ADSP-2105), OKI ADPCM, ymfm |
| `src/board` | Midway T-Unit (DMA blitter, protection, Williams ADPCM sound) and Wolf Unit (security PIC, DCS) |
| `src/app` | SDL2 application: launcher and pause menu (`menu.cpp`, `ui_draw.cpp`), game loop, ROM loading, shaders, netplay, cheats |
| `src/recomp` | interface between the TMS34010 core and the recompiled modules |
| `tools/gspasm` | assembler/linker compatible with TI GSPA/GSPLNK, written for this project |
| `tools/build_roms.sh` | rebuilds the games from the source repositories |
| `tools/lod_palbpp.py`, `fix_narrow.py`, `fix_pwrd.py` | make the 1995 LOAD2 output match the 1994 tools (see below) |
| `tools/irw2gfx*.py`, `imgfile.py` | LOAD2 image file helpers |
| `tools/emu2-ems.patch` | EMS support for [emu2](https://github.com/dmsc/emu2), needed by LOAD2.EXE |
| `tools/recomp`, `tools/build_recomp.sh` | the static recompiler and the developer build script |
| `tools/build_data.sh`, `tools/package.sh` | data/ builder for the packages, release packaging (CI) |
| `tools/headless` | command-line test programs (`cattest`: run a game, compare recompiled vs interpreter, RAM dumps) |
| `dist/NBAJamRecomp` | release folder (docs; the .exe is built here) |

## Building the application

vnet is a git submodule: `git submodule update --init` first (or clone with `--recursive`).

Windows build (cross-compiled from Linux with [llvm-mingw](https://github.com/mstorsjo/llvm-mingw)
and SDL2 2.30 for mingw):

```sh
make BUILD=build/win CXX=x86_64-w64-mingw32-g++ build/win/libcore.a
make win SDL2W=/path/to/SDL2-2.30.x/x86_64-w64-mingw32     # -> dist/NBAJamRecomp/NBAJamRecomp.exe
```

Linux build: `make linux-app SDL2L=/path/to/static-sdl2` → `build/linux/NBAJamRecomp` (SDL2 and
libstdc++ linked statically). The release workflow (`.github/workflows/release.yml`) builds SDL2
with every audio / video back-end on Ubuntu 22.04 (glibc 2.35+), the Windows build with
MinGW-w64, the recompiler for both, a static emu2, and publishes the packages.

## Browser build (WebAssembly)

`make web` (with [emsdk](https://emscripten.org) 7.0.5 active) builds the application with
Emscripten and SDL2 into `dist/web/`: the launcher, menus, shaders and games in a browser, with
up to 4 players on gamepads (Gamepad API) and ROM ZIPs uploaded once and kept in IndexedDB.
Online play works in relay rooms (WebTransport or WebSocket), with desktop players in the same
room; recompiled modules are not part of this build. See [web/README.md](web/README.md).

## Building the games from source

Needs bash, python3 and emu2 with `tools/emu2-ems.patch` (Linux, or WSL on Windows):

```sh
git clone https://github.com/historicalsource/nba-jam-tournament-edition repos/nba-jam-tournament-edition
git clone https://github.com/Asure/nba-jam-tournament-edition-SE        repos/nba-jam-tournament-edition-SE
git clone https://github.com/historicalsource/nba-hangtime              repos/nba-hangtime
tools/build_roms.sh repos /path/to/emu2 dist/NBAJamRecomp/data
```

From a release package it is simpler: copy the three repository ZIPs into `roms/` and run
`tools/build_data.sh` (Linux, SteamOS or WSL); it unpacks them and uses the bundled static emu2.

The script assembles and links every game with `gspasm`, runs Midway's `LOAD2.EXE` to
pack the art, compares the results with the original ROMs and writes `data/<game>/`.

### What it took to get identical ROMs

* **gspasm** reproduces GSPA's quirks: TI operator precedence (`| ^` like `+ -`, `& << >>`
  like `*`), surplus macro arguments folded into the last parameter, and GSPLNK's
  `0x0000FFFF` hole filling.
* **T.E. art packing** - the T.E. was packed in 1994 by an older LOAD2 that gave every
  image the bits per pixel of its palette, while the 1995 LOAD2 in the sources packs to the
  minimum. `lod_palbpp.py` adds `PPP> n` lines to the LOD files (otherwise name plates
  are noise).
* **Narrow images** - the 1995 LOAD2 pads images narrower than 3 pixels; `fix_narrow.py`
  removes the padding column and moves all later image addresses back.
* **Second animation point** - the 1995 LOAD2 writes `-1` to the `PWRD1..3` header fields
  (where the ball is held); `fix_pwrd.py` takes them from the `.IMG` files. Without it the
  ball floats and never bounces.

## Licence

The code of this project is released under the BSD 3-Clause licence (see `LICENSE`).
Third-party code: MAME CPU cores and ymfm (BSD 3-Clause), miniz (MIT / Unlicense),
stb_truetype (public domain / MIT), SDL2 (zlib). Fonts: Bowlby One, Russo One and Oswald under
the SIL Open Font License 1.1 (`src/third_party/fonts`). NBA JAM, NBA Hangtime and Midway are trademarks of
their owners; this is a non-profit fan project not affiliated with them.

## Credits

* Midway Games: the original games and the source code released by
  [historicalsource](https://github.com/historicalsource)
* [Asure](https://github.com/Asure): NBA JAM T.E. Special Edition and its sources
* The MAME team, Aaron Giles (ymfm), dmsc (emu2)
