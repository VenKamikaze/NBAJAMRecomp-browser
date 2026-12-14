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
   up, and a pad keeps its player number until it is disconnected (a toast says which).
3. Click **Play**. The click also lets the page play sound: browsers do not count a gamepad
   button as the user gesture that unlocks audio.

NVRAM (high scores, the arcade's own settings) and `nbajam_recomp.ini` are saved to IndexedDB
when leaving a game and whenever the tab is hidden or closed.

## How it works

| Part | Desktop | Browser |
|---|---|---|
| Main loop | `while (!quit) frame()`, sleeps to pace ~54.7 Hz | `emscripten_set_main_loop`: `frame()` on every `requestAnimationFrame`, never sleeps; emulated frames run when due at the game's rate (catch-up of at most 3) |
| Video | OpenGL 2.1 / GLES 2, GLSL 1.10 or ES 1.00 | WebGL 1 (GLSL ES 1.00); the quad is a buffer object (WebGL has no client-side arrays); same 5 shaders |
| Audio | `SDL_QueueAudio`, 48 kHz mono float | the same, on SDL2's Web Audio backend |
| Input | SDL_GameController | SDL2's Emscripten joystick driver over the Gamepad API; every pad gets SDL's W3C "Standard Gamepad" mapping, which matches the app's button names one to one (triggers arrive as digital buttons, so LT/RT bindings work) |
| Files | folder next to the program | `/nbajam`, an IDBFS folder (`web/pre.js`) |

All browser-only code is under `#ifdef __EMSCRIPTEN__`; the Windows and Linux builds are
unchanged apart from the fixed player slots for pads.

## Verified

* The emulation core built with Emscripten produces **bit-identical frames** to the native
  build (T.E. Special Edition, frames 600-3000, headless runner `tools/headless/cattest`
  under Node).
* Speed of the T-Unit interpreter (same machine, single thread): native 603 fps, wasm (Node /
  V8) 371 fps, about 62 % of native and ~6.8x the 54.7 fps the game needs.
* Headless Chromium with four mocked "standard" gamepads: launcher navigation with the d-pad,
  game start, four players joining with Start (and two players with pads 1 and 3 only: slots 2
  and 4 still show "PRESS START"), the pause menu with Back+Start on pad 3, and ROMs + NVRAM
  still there after a reload.

## Not verified yet / known limits

* **Wolf Unit games (NBA Hangtime, Maximum Hangtime)** were not run: they also emulate the
  ADSP-2105 DCS sound board, so they need more CPU than T-Unit. Measure them on target hardware.
* Real controllers in real browsers. The Gamepad API differs between browsers and systems:
  pads the browser does not report with `mapping: "standard"` (some controllers in Firefox on
  Linux, some 8BitDo / generic pads) still get the standard layout and may have buttons in the
  wrong place. Chrome exposes at most 4 gamepads, which is enough for 4 players.
* Frame pacing on a 60 Hz display: the game runs at ~54.7 Hz, so about one display frame in 11
  repeats the previous picture (the same as the desktop build without vsync).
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
