# Browser build (Emscripten + SDL2)

The application (launcher, pause menu, shaders, every game) built to WebAssembly and played
in a browser, with up to **4 players on gamepads** through the browser's Gamepad API, and
**online play** in rooms on a [vnet](https://github.com/VenKamikaze/vnet) relay, together with
desktop players (see *Online play* below).

## Build

Needs [emsdk](https://emscripten.org/docs/getting_started/downloads.html). Tested with
**Emscripten 7.0.5** (the release the 7.x ChangeLog recommends: 7.0.2–7.0.4 print a
Binaryen warning or report the wrong version) and the SDL2 port it ships (2.32.10).

```sh
git clone https://github.com/emscripten-core/emsdk.git && cd emsdk
./emsdk install 7.0.5 && ./emsdk activate 7.0.5 && source ./emsdk_env.sh
cd /path/to/NBAJAMRecomp-browser
git submodule update --init   # ext/vnet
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
   up, and a pad keeps its player number until it is disconnected (a toast says which) or
   moved. The start panel lists each pad, its player and whether this browser recognises it.
   **Another player for a pad:** Menu > Controls > **Pad of player N**. Left / right trades
   the pads of player N and the player before / after it (the pad buzzes, where the browser
   allows rumble); **A** / Enter, then a button on any pad, gives that pad to player N, and
   whoever had player N takes the other pad. A pad that is unplugged and plugged back in this
   session (same model) gets its player back if it is still free. In an online game you play
   with player 1's pad and keys.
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

## Online play

The netplay protocol is the desktop one (deterministic lockstep, the host is player 1, up to 3
others, ROM fingerprint check, desync detection). It now travels over **vnet** (`ext/vnet`, a
git submodule pinned at v0.5.0): in the browser through a **vnet relay** room, over
WebTransport (unreliable datagrams) where the browser and the relay have it, else WebSocket.
Desktop players join the same rooms over UDP to the relay, so browser and desktop players mix
in one game (the wasm build computes bit-identical frames, which lockstep needs).

* **Host**: Online game (launcher, or the net key on a game) > *Host a room*, for the game
  highlighted in the launcher. The room code is shown (`K7M2QX`), and the page's **Invite**
  button (top right) copies an invite link (`...?room=K7M2QX`).
* **Join**: open the invite link and press Play, or type the code in the start panel's *Join
  room* box, or in the game: Online game > *Join room*. A desktop player uses *Join room* or
  `--join-room CODE`.
* Everybody needs the same ROMs for that game. Input delay 4-5 frames suits most internet
  connections.

### The relay

The page uses, in order: `?relay=` in the URL, `relay` in `config.js` next to `index.html`
(`web/config.js`, copied by `make web` only if there is none), else the page's own host
(`wss://<host>/vnet`, or `ws://` on http) — a relay behind the same reverse proxy as the page.
WebTransport is tried first when the relay URL is `wss://` (same host, port and path over
https), or at `relayWt` / `?relaywt=`; `certHash` / `?certhash=` pins a development certificate.
Desktop builds take the relay's UDP address from `nbajam_recomp.ini`, `[red]` `relay=host:port`.

Running one (Go, `ext/vnet/relay`, see its README for Docker, certificates and limits):

```sh
cd ext/vnet/relay && go build ./cmd/vnet-relay
./vnet-relay -udp :7777 -http :8080                       # desktop UDP + browser WebSocket
./vnet-relay -udp :7777 -http :8080 -wt :4433 -dev-cert   # + WebTransport, local trials only
```

Put the WebSocket port behind the site's TLS proxy at `/vnet` (Caddy: `reverse_proxy /vnet
127.0.0.1:8080`); WebTransport needs the relay itself to terminate QUIC with a certificate the
browser trusts (`-wt :443 -wt-cert ... -wt-key ...`) and UDP 443 open.

### Hidden tabs

A hidden tab gets no animation frames and its timers run about once a second, and lockstep
holds the whole room to the slowest player. So while the page is hidden and an online game is
under way, the page runs passes of the game from vnet's wake (a datagram arrived: posted
through a `MessageChannel`, which is not throttled), from a small worker ticker every 20 ms (a
dedicated worker's timers are not throttled with the page's), and from a 250 ms timer. A
hidden pass runs the frames that are due, sends at once, and draws and plays nothing; a hidden
single-player game still pauses. `src/app/web_hidden.cpp` has the details; the design follows
the vnet browser ports of Yamagi Quake II and Doom Legacy. While the page is visible, a wake
also reads and answers datagrams at once instead of waiting for the next animation frame.

### URL parameters for online play

| Parameter | Effect |
|---|---|
| `?room=CODE` | invite link: join that room when the start panel is closed |
| `?relay=URL` | the relay's WebSocket URL (`wss://host/vnet`, `ws://...` for local trials) |
| `?relaywt=URL`, `?certhash=HEX` | WebTransport URL / development certificate hash |
| `?host=1` | start by hosting a room (for `?game=`, else the first available game) |
| `?nettrace=N` | log `net: frame N hash ...` every N frames (tests; default 300) |
| `?perf=1` | every 2 s, the emulated fps, the time of an emulated frame and its parts (CPUs, blitter, scanlines, sound, copy; timed on one frame in eight, less the clock's own cost), the idle loops skipped, the display frame's parts, the time outside the page and the sound queue, over the picture and on the console |
| `?idleskip=0` | run the CPUs' idle loops in full instead of skipping them (the same game, slower; for comparison) |
| `?uilines=N` | draw the menus at most N lines high (software, every frame; default 900, 540 with `?tv=1`) |
| `?audio=sdl` | sound through SDL (a ScriptProcessorNode on the page's main thread) instead of the AudioWorklet |

## Android TV

`android-tv/` wraps this build in a sideloaded Android TV app (a full-screen WebView, tested
input handling from the OpenOMF port's Shield spike; `?tv=1` gives the page its TV hints). See
`android-tv/README.md`.

## How it works

| Part | Desktop | Browser |
|---|---|---|
| Main loop | `while (!quit) frame()`, sleeps to pace ~54.7 Hz | `emscripten_set_main_loop`: `frame()` on every `requestAnimationFrame`, never sleeps; emulated frames run when due at the game's rate (catch-up of at most 3) |
| Video | OpenGL 2.1 / GLES 2, GLSL 1.10 or ES 1.00 | WebGL 1 (GLSL ES 1.00); the quad is a buffer object (WebGL has no client-side arrays); same 5 shaders |
| Audio | `SDL_QueueAudio`, 48 kHz mono float | the same, on SDL2's Web Audio backend |
| Input | SDL_GameController | SDL2's Emscripten joystick driver over the Gamepad API; every pad gets SDL's W3C "Standard Gamepad" mapping, which matches the app's button names one to one (triggers arrive as digital buttons, so LT/RT bindings work). Non-standard pads: quirk layer in `web/pre.js` + Pad layout |
| Files | folder next to the program | `/nbajam`, an IDBFS folder (`web/pre.js`) |

All browser-only code is under `#ifdef __EMSCRIPTEN__`; the Windows and Linux builds are
unchanged apart from the pad-to-player assignment, which both builds share.

## Verified

* **Online play** (`tools/nettest`):
  * `nettest`: the netplay protocol between 2-4 peers on vnet's in-process loopback network: 48 KB
    of NVRAM delivered intact, every frame's merged input checked on every peer, with latency,
    jitter, loss up to 20 %, duplication, reordering and burst loss, a client or the host frozen
    3 s (all catch up and agree), a client frozen past the timeout (everybody ends with a message).
    `nettest --relay 127.0.0.1:7777`: 4 peers in a real relay room, clean and lossy.
  * `crossplay.js`, a desktop build (Xvfb) and headless Chromium in one room on a local relay, both
    ways round (desktop host + browser joining by invite link; browser host `?host=1` + desktop
    `--join-room`), over WebSocket and over WebTransport: 54.7 fps on both, the state hashes equal
    at every checkpoint (every 60 frames), no desync. With the browser tab hidden (rAF stopped,
    page timers at least 1 s) the room stays at 54.6-54.8 fps for 20-30 s. With the wake and the
    ticker emptied (`MODE=proof`) it collapses (under 12 fps: one pass a second).
  * Three players (a desktop host, two browser tabs, one hidden): 54.6-54.7 fps, hashes equal.
  * A hidden single-player game gets no hidden passes (it pauses).

* The emulation core built with Emscripten produces **bit-identical frames** to the native
  build (T.E. Special Edition, frames 600-3000, headless runner `tools/headless/cattest`
  under Node).
* Speed of the T-Unit interpreter (same machine, single thread): native 603 fps, wasm (Node /
  V8) 371 fps, about 62 % of native and ~6.8x the 54.7 fps the game needs.
* Direct memory paths: the TMS34010 reads its program ROM and main RAM, and the sound board's
  M6809 its RAM and ROM banks, directly instead of through the board's bus (two virtual calls and
  the address decoding on every access). A synthetic T-Unit benchmark (a TMS34010 loop of field
  moves, calls and register work; a 6809 loop switching ROM banks and writing the YM2151) runs in
  29 % less time per frame natively and in WebAssembly, with the same RAM, picture and audio. Built
  with `-DNBA_VERIFY_DIRECT`, every direct access is checked against the bus.
* Idle-loop skipping (TMS34010 and M6809, interpreter only): a backward branch that comes back
  to the same instruction with the same registers and status, after a pass that wrote nothing and
  read only directly mapped RAM and ROM, is a fixed point: every further pass until the time slice
  ends is the same, so whole passes are counted instead of run and the last partial one runs
  normally. The CPU ends at the same instruction and cycle. A loop survives across slices (a taken
  interrupt writes the stack, so it starts over) and is forgotten every frame (cheats and NVRAM
  change RAM between frames). On a benchmark that waits for interrupts like the game (a main loop
  polling a counter that a display interrupt bumps; a 6809 waiting for YM2151 timer FIRQs) the
  frame takes 63 % less time in WebAssembly (1.37 to 0.51 ms) with the same RAM, picture, audio
  and sound-board state; 92 % of the main CPU's and 72 % of the sound CPU's cycles are skipped.
  Several loop heads are tracked (a loop around a loop); reads the board marks as pure (no side
  effect, a value that moves only with this CPU's writes or between slices: T-Unit VRAM, graphics
  ROM, NVRAM, inputs, palette, DMA registers, the TMS34010's I/O registers but HCOUNT, REFCNT and
  INTPEND; the YM2151's status) and writes that leave memory unchanged do not disturb a loop. A
  benchmark with a nested wait loop polling those (and the 6809 polling the YM2151) gives the same
  RAM, picture, audio and sound-board state with the skip on and off, natively and in
  WebAssembly, and with `-DNBA_VERIFY_DIRECT`; 1.67 to 1.07 ms per frame in WebAssembly.
* Sound: an AudioWorklet (`web/pre.js`) plays each frame's samples from its own queue on the
  browser's audio thread (starts at 50 ms, up to 150 ms if it keeps running dry right after
  starting, oldest dropped beyond 100 ms over that; plays up to 7 % slower below its target and
  2 % faster above, so a game slightly under full speed does not break up); without AudioWorklet, or with `?audio=sdl`,
  SDL's output. Checked headless: chosen by default, SDL with `?audio=sdl`, plays, runs dry and
  grows, stays bounded and clears.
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
* Pad assignment, headless Chromium with two mocked pads: trading P1/P2 and moving a pad to P3
  with left / right, "press a button" hand-over, the menu still answering afterwards, an
  unplugged pad returning to its player, the start panel listing each pad under the right
  player; and with one pad moved to player 2 before the game, its Start joins player 2's panel.

## Not verified yet / known limits

* **Online play over the internet**: tested on one machine with a local relay. Real latency,
  real hidden tabs (Chrome's intensive throttling after 5 minutes is covered by the worker
  ticker in principle), Firefox and Safari, phones and a deployed relay with real certificates
  are not.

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

* **Online play by IP**: a browser has no UDP sockets, so it plays in relay rooms only.
* **Recompiled modules** (`recomp/*.so|.dll`): the interpreter runs everything. The generated
  C++ could in principle be built to a wasm side module and loaded with `dlopen`, but it comes
  from the user's ROMs and the interpreter is already fast enough for T-Unit.
* Quit, the extra ROM folder setting and screenshots to disk (they go to the in-memory FS).
