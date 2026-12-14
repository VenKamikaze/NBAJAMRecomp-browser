# Online play tests

## nettest (no SDL, no ROMs)

`make nettest` builds and runs `build/linux/nettest`: the netplay protocol (`src/app/netplay.cpp`)
between 2-4 peers in one process, on vnet's in-process loopback network with impairment
(latency, jitter, loss, duplication, reordering, burst loss), frozen peers and a peer frozen past
the timeout. Each peer runs a stand-in machine whose state is a hash of its merged inputs; the
test checks the start description and 48 KB of NVRAM arrive intact, that every frame's merged
input on every peer is what each player pressed `delay` frames earlier, and that no desync is
reported.

Against a running vnet relay (`ext/vnet/relay`: `go build ./cmd/vnet-relay && ./vnet-relay`):

```sh
build/linux/nettest --relay 127.0.0.1:7777 [--players 4] [--frames 600]
```

## crossplay.js (desktop + browser)

A desktop build under Xvfb and headless Chromium (Playwright) in one relay room: the room code,
the invite link or `--join-room`, the state hashes of both at the same frames, and the browser
tab hidden while the room keeps its rate (`MODE=proof` empties the hidden page's wake and ticker,
and the rate must then collapse). The header of the script lists what it needs and its settings.

```sh
./vnet-relay -udp 127.0.0.1:7777 -http 127.0.0.1:8090 [-wt 127.0.0.1:4433 -dev-cert]
cp your_roms.zip dist/web/ && python3 -m http.server -d dist/web --bind 127.0.0.1 8080
NATIVE_DIR=/path/to/desktop-build ROM=your_roms.zip GAME=nbajamse node tools/nettest/crossplay.js
ROLE=browser-host node tools/nettest/crossplay.js
RELAYWT=https://127.0.0.1:4433/vnet CERTHASH=<hash the relay printed> node tools/nettest/crossplay.js
```

`NATIVE_DIR` holds `NBAJamRecomp`, `roms/` with the same ROMs, and an `nbajam_recomp.ini` with
`[red]` `relay=127.0.0.1:7777`.

Both print `net: frame N hash H players P transport ... waited W ms` every `NBA_NET_TRACE`
(desktop, environment) or `?nettrace=` (browser) frames: the frame, the state hash, and the time
spent waiting for the network so far.
