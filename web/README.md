# Browser build (Emscripten + SDL2)

The application (launcher, pause menu, shaders, every game) built to WebAssembly and played
in a browser, with up to **4 players on gamepads** through the browser's Gamepad API.
Online play is left out of this build (see *Not in the browser build* below).

## Build

Needs [emsdk](https://emscripten.org/docs/getting_started/downloads.html). Tested with
**Emscripten 7.0.5** (the release the 7.x ChangeLog recommends: 7.0.2–7.0.4 print a
Binaryen warning or report the wrong version) and the SDL2 port it ships (2.32.10).

```sh
git clone https://github.com/emscripten-core/emsdk.git && cd emsdk
./emsdk install 7.0.5 && ./emsdk activate 7.0.5 && source ./emsdk_env.sh
cd /path/to/NBAJAMRecomp-browser
make web                      # -> dist/web/index.html, index.js, index.wasm
python3 -m http.server -d dist/web 8080   # then open http://localhost:8080
```

The first build downloads and compiles the SDL2 port into the emsdk cache. Without access
to GitHub's archive downloads, clone `https://github.com/libsdl-org/SDL` at tag
`release-2.32.10` and build with `EMCC_LOCAL_PORTS=sdl2=/path/to/SDL`.

Serve the files over **https or `http://localhost`**: the Gamepad API is only available in a
secure context. When the page is put in an `<iframe>`, the iframe needs `allow="gamepad;
fullscreen"`.

## Using it

1. The page opens with a panel: **Add ROM ZIPs** (or drop them on the page). They are kept in
   the browser's IndexedDB, so this is done once per browser. They are scanned by CRC exactly
   like `roms/` on the desktop (MAME sets or the ZIPs of the public source repositories).
2. **Press a button on each pad.** Browsers only report a gamepad to a page after one of its
   buttons is pressed while the page has focus. Pads take players 1-4 in the order they show
   up, and a pad keeps its player number until it is disconnected (a toast says which). The
   start panel lists each pad and whether this browser recognises it.
   If a pad is **not recognised** (buttons in the wrong place, the d-pad does nothing), set it
   up once: Menu > Controls > Player N > **Pad layout**, then press each button it asks for
   (wait or Backspace to skip one, Esc to cancel). The layout is saved for that pad model.
3. Click **Play** (or press Enter, or **A** / **Start** on a pad; on a pad the browser does not
   recognise, any button). While the panel is open the game does not see the pads, and the panel
   closes when the button is *released*, so the press does not also reach the launcher.
   Browsers do not count a gamepad button as the user gesture that unlocks audio: if the panel
   was closed with a pad, a banner says so and the first click or key turns the sound on.

### Menus with a controller

All the game's menus work with any of the four pads: the launcher, Settings, the pause menu
(Back+Start) and the arcade's own operator menus. D-pad or left stick moves, **A** accepts,
**B** goes back, **LB / RB** switch tabs. Pad layout runs from a pad too (Esc cancels it; or
let each step time out). What a pad cannot do, because browsers only allow these after a click
or a key: go fullscreen, open the file picker to add ROMs, unlock sound.

### URL parameters

| Parameter | Effect |
|---|---|
| `?rom=URL` | Download a ROM ZIP into the browser's store before starting. Repeat it, or use `?roms=a.zip,b.zip`. Relative URLs are taken from the page's folder. Files already stored (same name) are not downloaded again. |
| `?refresh=1` | Download the `rom` files again even if they are stored. |
| `?game=ID` | Skip the launcher and boot that game: `nbajam`, `nbajamte`, `nbajamse`, `nbahangt`, `nbamht` (the same IDs as `--game` on the desktop). |

Example: `index.html?rom=roms/nbajamte.zip&game=nbajamte`. A ROM on another site downloads only
if that server allows it (CORS: `Access-Control-Allow-Origin`); serving the ZIPs next to the page
avoids that. A failed download is shown in the start panel and the rest still loads. Only point
these at ROMs you are entitled to use: no game data is included or downloaded by default.

NVRAM (high scores, the arcade's own settings) and `nbajam_recomp.ini` are saved to IndexedDB
when leaving a game and whenever the tab is hidden or closed.

## Gamepads in different browsers

Every browser exposes pads through the same Gamepad API, but what a pad looks like depends on
the browser, the system and the connection (USB / Bluetooth). The one thing that matters is
`Gamepad.mapping`:

* **`"standard"`**: the browser recognised the pad and reports it in the W3C layout (A B X Y,
  d-pad as buttons 12-15, triggers as buttons 6-7). SDL's default layout is then right and the
  pad works with nothing to set up. This is the common case for Xbox, PlayStation and Switch Pro
  pads on current Chrome / Edge, Firefox and Safari.
* **`""` (not recognised)**: raw buttons and axes in whatever order the browser and driver
  chose. Face buttons may be swapped, the d-pad may be on axes or missing, triggers may be axes
  that rest at -1.

| Browser | What to expect |
|---|---|
| Chrome / Edge (Chromium) | Per-device mapping tables on every system, so most known pads are "standard". Generic DirectInput / HID pads it has no table for are not; their d-pad (hat switch) arrives on one axis with values outside -1..1. `getGamepads()` always has 4 slots, which is exactly the 4 players. |
| Firefox | Its own remapping for known pads. On Linux it reads evdev (Firefox 123+), and pads without a mapping report the d-pad on axes and triggers as axes; Mozilla has long-running bugs about d-pads and swapped buttons there. No fixed limit on the number of pads. With `privacy.resistFingerprinting` the API reports no pads at all. |
| Safari (macOS / iOS) | Uses Apple's GameController framework: MFi, Xbox, PlayStation and Switch Pro pads come through as "standard". Other HID pads on the Mac get an empty mapping (a few have special HID mappings), and generic HID pads are generally not available on iOS. |

All of them need a secure context (https or localhost), only report a pad after one of its
buttons is pressed, and do not count a gamepad button as the gesture that unlocks sound.

What this build does about it:

* Recognised pads: passed through untouched, SDL's standard layout.
* Not recognised: `web/pre.js` fixes what SDL cannot express (a d-pad on one axis becomes 4
  extra buttons; axes are clamped to -1..1), the game shows a warning when the pad connects, and
  **Pad layout** (`src/app/padlayout.cpp`) records the pad's real buttons as an SDL mapping. It
  is stored in `nbajam_recomp.ini` (`[pad_layouts]`, in IndexedDB in the browser) and applied
  every time that model connects. The same setup works in the desktop builds for pads missing
  from SDL's database.

## How it works

| Part | Desktop | Browser |
|---|---|---|
| Main loop | `while (!quit) frame()`, sleeps to pace ~54.7 Hz | `emscripten_set_main_loop`: `frame()` on every `requestAnimationFrame`, never sleeps; emulated frames run when due at the game's rate (catch-up of at most 3) |
| Video | OpenGL 2.1 / GLES 2, GLSL 1.10 or ES 1.00 | WebGL 1 (GLSL ES 1.00); the quad is a buffer object (WebGL has no client-side arrays); same 5 shaders |
| Audio | `SDL_QueueAudio`, 48 kHz mono float | the same, on SDL2's Web Audio backend |
| Input | SDL_GameController | SDL2's Emscripten joystick driver over the Gamepad API; every pad gets SDL's W3C "Standard Gamepad" mapping, which matches the app's button names one to one (triggers arrive as digital buttons, so LT/RT bindings work). Non-standard pads: quirk layer in `web/pre.js` + Pad layout |
| Files | folder next to the program | `/nbajam`, an IDBFS folder (`web/pre.js`) |

All browser-only code is under `#ifdef __EMSCRIPTEN__`; the Windows and Linux builds are
unchanged apart from the fixed player slots for pads.

## Verified

* The emulation core built with Emscripten produces **bit-identical frames** to the native
  build (T.E. Special Edition, frames 600-3000, headless runner `tools/headless/cattest`
  under Node).
* Speed of the T-Unit interpreter (same machine, single thread): native 603 fps, wasm (Node /
  V8) 371 fps, about 62 % of native and ~6.8x the 54.7 fps the game needs.
* Headless Chromium with two mocked **non-standard** pads (a generic USB pad as Chrome reports
  it on Windows, with reordered face buttons and the d-pad on one axis; an Xbox 360 pad as
  Firefox on Linux reports it without a mapping, with the d-pad on axes 6/7 and triggers resting
  at -1): the start panel and the game flag both as not recognised, Pad layout produces the
  correct mapping for each, the launcher is then driven with the decoded d-pad, both players
  join with their remapped Start buttons, and after a reload the layouts are applied again.
* Headless Chromium, URL parameters and the start panel: `?rom=se_roms.zip&rom=missing.zip`
  stores the first and shows the 404 for the second; holding A keeps the panel open with no pad
  visible to the game, releasing it closes the panel with the launcher untouched; the ROMs button
  reopens it and Start closes it again; `?game=nbajamse` boots straight into the game without
  downloading the stored ZIP again.
* Headless Chromium with four mocked "standard" gamepads: launcher navigation with the d-pad,
  game start, four players joining with Start (and two players with pads 1 and 3 only: slots 2
  and 4 still show "PRESS START"), the pause menu with Back+Start on pad 3, and ROMs + NVRAM
  still there after a reload.

## Not verified yet / known limits

* **Wolf Unit games (NBA Hangtime, Maximum Hangtime)** were not run: they also emulate the
  ADSP-2105 DCS sound board, so they need more CPU than T-Unit. Measure them on target hardware.
* Real controllers in real browsers: the browser behaviour above comes from browser bug trackers
  and documentation, and the tests use mocked pads that reproduce it. The one-axis d-pad
  decoding follows the values Chrome is commonly reported to use; check it on a real generic pad.
* Pad layout identifies a model by SDL's GUID, which in the browser is built from the pad's
  name: two different pads with the same name share a layout, and the same pad can need setting
  up again in another browser (the names differ).
* Frame pacing on a 60 Hz display: the game runs at ~54.7 Hz, so about one display frame in 11
  repeats the previous picture (the same as the desktop build without vsync).
* The "sound is off" banner could not be tested headless (headless Chromium never suspends
  audio).
* Audio uses SDL2's `ScriptProcessorNode` backend (deprecated in browsers, but still works). An
  AudioWorklet backend would need SDL3 or a custom output.
* The menu layer is drawn in software at the canvas' full resolution, so on high-DPI screens
  menus cost more than the game itself. Untested on low-end devices and phones.
* Keyboard: Esc also leaves fullscreen in browsers, and the browser may keep some function keys
  (F5, F11, F12). F1 or P also opens the menu.

## Not in the browser build

* **Online play**: the UDP lockstep code cannot run in a browser (no raw UDP). Hidden from the
  launcher; a WebRTC / WebSocket transport (e.g. vnet) could replace it later.
* **Recompiled modules** (`recomp/*.so|.dll`): the interpreter runs everything. The generated
  C++ could in principle be built to a wasm side module and loaded with `dlopen`, but it comes
  from the user's ROMs and the interpreter is already fast enough for T-Unit.
* Quit, the extra ROM folder setting and screenshots to disk (they go to the in-memory FS).
