# NBA JAM Recomp on Android TV

The browser build (`make web`, see `web/README.md`) in a full-screen Android WebView, for an Android TV box such as
the NVIDIA Shield. Sideloaded; no store, no server: the app serves the page itself at
`https://appassets.androidplatform.net/`, a secure origin, so the Gamepad API, IndexedDB and WebTransport work as on
a real site.

No game data is included. The app fetches your ROM ZIPs for the page (below); the page keeps them in its IndexedDB
store as in any browser.

## Build

Needs the Android SDK (platform 35, build-tools 35.0.0) and JDK 17.

```sh
make web                                   # dist/web (Emscripten 7.0.5, see web/README.md)
cd android-tv
echo "sdk.dir=$HOME/Android/Sdk" > local.properties
./gradlew assembleDebug                    # app/build/outputs/apk/debug/app-debug.apk
```

`NBA_WEB=DIR` bundles another browser build.

## ROMs

The page is opened with `?roms=roms/NAME.zip,...` for every ZIP the app knows, and the app answers `/roms/NAME.zip`:

1. **From its folder on the device**, `Android/data/io.github.venkamikaze.nbajamtv/files/roms/`. adb can fill it:

   ```sh
   adb push nbajamte.zip /sdcard/Android/data/io.github.venkamikaze.nbajamtv/files/roms/
   ```

   Every `.zip` there is offered to the page at the next start.
2. **Else downloaded from your own addresses**, built into your APK: put them in `android-tv/rom-urls.txt`, one URL
   per line (`#` comments). That file is **gitignored and must never be committed**; `NBA_ROM_URLS=FILE` reads
   another file instead. The download is passed to the page as it arrives and kept in the folder above once
   complete, so it happens once even if the page's store is cleared. The page and logcat name only the file, never
   the address.

   A server that wants a user name and password (HTTP basic authentication): give them once with adb; they are kept
   in the app's private settings and never logged:

   ```sh
   adb shell am start -n io.github.venkamikaze.nbajamtv/.MainActivity --es rom_user NAME --es rom_pass PASSWORD
   ```

3. The start panel's **Add ROM ZIPs...** opens the system's document picker (the remote's centre button on it), where
   the TV has one.

The page skips a ZIP it already stores (same name), so after the first start nothing is fetched. A download that
fails (off the LAN, say) shows as "Could not download: roms/NAME.zip: HTTP 502" on the start panel; the other ROMs
still load.

## Other settings (adb)

```sh
# a relay for online rooms (its -origins must list https://appassets.androidplatform.net)
adb shell am start -n io.github.venkamikaze.nbajamtv/.MainActivity --es relay wss://relay.example.org/vnet
# boot straight into a game ("" for the launcher)
adb shell am start -n io.github.venkamikaze.nbajamtv/.MainActivity --es game nbajamte
```

### Where the time goes

```sh
adb shell am start -n io.github.venkamikaze.nbajamtv/.MainActivity --es perf 1   # 0 to hide it again
```

Every 2 seconds a box at the bottom of the picture (and `adb logcat -s NbaTv`) shows:

- **game** the emulated frames per second against the board's 54.7, how many were drawn, and how
  often the display called the page;
- **game frame** the milliseconds one emulated frame takes, against the 18.3 it may take, and its
  parts: the main CPU (TMS34010), the sound CPU (M6809), the blitter, the scanlines, sound
  synthesis (YM2151, OKI, DAC), the copy of the picture and the rest;
- **idle loops skipped** the share of each CPU's cycles spent waiting in a loop that was skipped
  (see below);
- **display frame** the milliseconds of drawing the picture (WebGL), the menus and input;
- **browser** the share of time outside the page (between animation frames), and what one clock
  read costs here;
- **sound** the sound queue (below): how full it is, the level it starts playing at, how often it
  ran dry and how much was dropped, since the last report.

Reading the clock is slow in a WebView (microseconds), and 0.2 read it thousands of times a frame:
the readout itself slowed the game a lot. Since 0.3 the parts are timed on one emulated frame in
eight, the clock's own cost is taken off, and the other frames only time their total, so the
game runs at almost its normal speed with the readout on.

### Speed and sound, 0.3

- **Idle loops skipped.** Both CPUs spend much of each frame in loops that wait for an interrupt
  or a value only an interrupt changes. When a pass of such a loop wrote nothing, read nothing but
  RAM and ROM, and came back to the same instruction with the same registers, every further pass
  until the CPU's time slice ends would be the same, so they are counted (cycles included) instead
  of run. The CPU ends at the same instruction and cycle as without the skip: the game, its
  picture and sound are unchanged (a benchmark that waits for interrupts like the game does runs
  2.7x faster, with the same RAM, picture and audio). `--es idleskip 0` turns it off (slower;
  for comparison), `--es idleskip 1` on again.
- **Sound off the page's thread.** SDL's browser audio fills its buffer from the page's main
  thread, so slow frames made it run late and stutter. The game now hands each frame's samples to
  an AudioWorklet, which plays them on the browser's audio thread from its own queue: it starts
  playing at 50 ms, and if it runs dry within a second of starting (uneven frames) it starts at
  25 ms more next time, up to 150 ms. Beyond 100 ms over that the oldest samples are dropped.

## Controls

| Input | In the app |
|---|---|
| Gamepads | straight to the game through the Gamepad API (the app never takes their events), up to 4, as in a browser |
| Back on the remote, or a pad's Back (Share on a DualShock 4) | Escape: the pause menu in a game, back in the menus |
| Hold Back (1 s) | leave the app |
| The remote's Menu or Play/Pause | F1: the pause menu |
| The remote's D-pad and centre | arrow keys and Enter: the launcher and the menus |
| A or Start on the start panel | Play |

The game's pad shortcut for the menu, Back+Start, cannot work on Android: the Back button never reaches the page (see
below). Use Back alone, or set **L3+R3** in Menu > Controls.

## What Android TV does with input (learned on a Shield with OpenOMF's spike)

These were measured with the OpenOMF browser port's TV spike on an NVIDIA SHIELD (Android 11, WebView 159) with a
DualShock 4 over Bluetooth and the Shield remote (openomf-browser, `tools/android-tv-spike/README.md`), and are why
the app is built the way it is:

- **Gamepads reach the page only through the Gamepad API**, with `mapping: "standard"`: their buttons make no DOM key
  events at all. The activity must pass every gamepad event on to the WebView (`super.dispatchKeyEvent` /
  motion events): an activity that consumes them, to turn them into keys say, hides them from the Gamepad API.
- **A DualShock 4's D-pad is a hat** (motion events). The WebView takes them for the Gamepad API (buttons 12-15), so
  Android synthesises no DPAD keys from it.
- **Share is `KEYCODE_BACK`**, and PS goes to the system: neither is ever in the Gamepad API (buttons 8 and 16 are
  never pressed). Clicking the touchpad is `BUTTON_SELECT` from a separate "Touchpad" device.
- **Fallback keys:** a key the page leaves unhandled comes back from Android as a fallback (`FLAG_FALLBACK`): an
  unhandled Escape becomes Back, a pad's A becomes DPAD_CENTER. The spike sent Escape for Back, the WebView left it
  unhandled, Android made a Back of it, and the app sent Escape again: about 110 times a second, for good, and the
  game took Escape as held. This app drops every fallback key.
- **Sound** starts without a click with `setMediaPlaybackRequiresUserGesture(false)` (48 kHz, 5 ms base latency).
- **The platform is all there:** WebGL2 (GLSL ES 3.00, max texture 4096), WebAssembly, IndexedDB with a large
  quota, WebTransport, a steady 59.9 fps. The page is 960x540 CSS pixels at density 2 on a 1080p UI.
- **Full screen** needs nothing: the activity is full screen (immersive), and the canvas fills the page. The page's
  own Fullscreen button is hidden in TV mode (`?tv=1`).

From the same work, in OpenOMF's own code (worth checking in any port's input code):

- **A pad announced twice.** SDL can send `SDL_CONTROLLERDEVICEADDED` for a pad already open; keep it once
  (`pad_added` here already does), or every press acts twice.
- **One debounce for keyboard and pads.** OpenOMF's menus kept one "was it down last frame" state for the keyboard and
  all pads together, so a key stuck down made every pad press look like a repeat. NBA JAM's menus take SDL events, not
  polled state, so they do not have that problem.
- **A player with a pad that is not there.** OpenOMF gave a player a gamepad controller even when its pad could not be
  opened (a saved pad name that never matched: SDL has two different names for a pad, the joystick name and the game
  controller name, and the settings mixed them), and that controller reported "closed" at its first poll. Look a pad
  up by the same kind of name it was saved with, and fall back to something that works.

## Not known yet

- **Speed.** The browser build runs every game on the T-Unit interpreter in WebAssembly (the recompiled modules are
  not loaded, see `web/README.md`). 0.1 was too slow on a Shield in single player. 0.2 has the CPUs read their ROM
  and RAM directly instead of through the board's bus (29 % less time per frame in a benchmark, natively and in
  WebAssembly; the emulation is unchanged) and the timing above. On a Shield it ran about 15 fps in a match with
  the readout on (most of that the readout's own clock reads) and almost normally without it, with the sound
  stuttering. 0.3 skips idle loops, moves the sound to an AudioWorklet and makes the readout cheap (above).
- The document picker on a Shield, and the remote's Menu key (not in the spike's log).

## Debugging

```sh
adb logcat -s NbaTv          # the page's console, ROM downloads, settings changes
```

Chrome on a computer (on the same adb connection): `chrome://inspect` shows the WebView's page and its console.
