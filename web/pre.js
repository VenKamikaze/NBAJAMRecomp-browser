// pre.js - browser build (Emscripten --pre-js): persistent storage and the hooks used by
// shell.html.
//
// /nbajam is an IDBFS folder: the files live in memory while the page runs and FS.syncfs
// copies them to / from the browser's IndexedDB, so uploaded ROM ZIPs, NVRAM (scores, the
// arcade's settings) and nbajam_recomp.ini survive a reload.
//   /nbajam/roms/   ROM ZIPs uploaded from the page (scanned by CRC like roms/ on desktop)
//   /nbajam/saves/  per-game NVRAM
//   /nbajam/nbajam_recomp.ini

var NBA_BASE = '/nbajam';

// ---------------------------------------------------------------------------
// URL parameters
//   ?rom=<url>          a ROM ZIP to download into /nbajam/roms (repeat it, or give
//   ?roms=<url>,<url>   several separated by commas). Relative URLs are relative to the page;
//                       other sites must allow it (CORS). A file already stored in this
//                       browser under the same name is not downloaded again.
//   ?refresh=1          download them again anyway
//   ?game=<id>          start that game straight away (nbajam, nbajamte, nbajamse, nbahangt,
//                       nbamht), like --game on the desktop
//   ?perf=1             time each part (CPUs, blitter, sound, drawing) and show the share of
//                       time each takes, every 2 s, over the picture and on the console
//   ?uilines=N          draw the menus at most N lines high (default 900; 540 with ?tv=1)
//   ?audio=sdl          sound through SDL (on the page's main thread) instead of an AudioWorklet
//   ?idleskip=0         run the CPUs' idle loops instruction by instruction (the default skips
//                       them; the game runs the same either way, this only costs speed)
// ---------------------------------------------------------------------------
var nbaParams = new URLSearchParams(typeof location !== 'undefined' ? location.search : '');
Module['nbaUrlErrors'] = [];
Module['arguments'] = [];
if (nbaParams.get('game')) Module['arguments'].push('--game', nbaParams.get('game'));
// ?host=1: start by hosting a room (for the game of ?game=, else the first one available)
if (nbaParams.get('host') === '1') Module['arguments'].push('--host-room');
if (nbaParams.get('perf') === '1') { Module['preRun'] = Module['preRun'] || []; Module['preRun'].push(function () { ENV['NBA_PERF'] = '1'; }); }
// a TV: the page is 960x540 CSS pixels, so the menu layer (drawn in software every frame) needs
// no more than 540 lines (?uilines=N to choose)
if (nbaParams.get('uilines') || nbaParams.get('tv') === '1') { Module['preRun'] = Module['preRun'] || []; Module['preRun'].push(function () { ENV['NBA_UI_LINES'] = nbaParams.get('uilines') || '540'; }); }
if (nbaParams.get('audio') === 'sdl') { Module['preRun'] = Module['preRun'] || []; Module['preRun'].push(function () { ENV['NBA_AUDIO'] = 'sdl'; }); }
if (nbaParams.get('idleskip') === '0') { Module['preRun'] = Module['preRun'] || []; Module['preRun'].push(function () { ENV['NBA_IDLESKIP'] = '0'; }); }
// ?nettrace=N: log the online game's frame and state hash every N frames (tests; default 300)
if (nbaParams.get('nettrace')) { Module['preRun'] = Module['preRun'] || []; Module['preRun'].push(function () { ENV['NBA_NET_TRACE'] = nbaParams.get('nettrace'); }); }

function nbaRomUrls() {
  var out = [];
  nbaParams.getAll('rom').concat(nbaParams.getAll('roms')).forEach(function (v) {
    v.split(',').forEach(function (u) { u = u.trim(); if (u) out.push(u); });
  });
  return out;
}

function nbaStatus(t) { if (Module['setStatus']) Module['setStatus'](t); }

async function nbaDownload(url, refresh) {
  var abs = new URL(url, location.href);
  var name = decodeURIComponent(abs.pathname.split('/').pop() || 'rom').replace(/[\/\\:*?"<>|]/g, '_') || 'rom';
  var known = function (n) { try { FS.stat(NBA_BASE + '/roms/' + n); return true; } catch (e) { return false; } };
  if (!refresh && (known(name) || known(name + '.zip'))) return;
  var resp = await fetch(abs.href);
  if (!resp.ok) throw new Error('HTTP ' + resp.status);
  var total = +resp.headers.get('Content-Length') || 0, got = 0, parts = [];
  var reader = resp.body.getReader();
  for (;;) {
    var r = await reader.read();
    if (r.done) break;
    parts.push(r.value); got += r.value.length;
    nbaStatus('Downloading ' + name + '  ' + (got / 1048576).toFixed(1) + (total ? ' / ' + (total / 1048576).toFixed(1) : '') + ' MB');
  }
  var data = new Uint8Array(got), pos = 0;
  parts.forEach(function (p) { data.set(p, pos); pos += p.length; });
  // the ROM scanner recognises ZIPs by their extension
  if (data[0] === 0x50 && data[1] === 0x4b && !/\.zip$/i.test(name)) name += '.zip';
  FS.writeFile(NBA_BASE + '/roms/' + name, data);
}

Module['preRun'] = Module['preRun'] || [];
Module['preRun'].push(function () {
  FS.mkdir(NBA_BASE);
  FS.mount(IDBFS, {}, NBA_BASE);
  addRunDependency('nbajam-idbfs');
  FS.syncfs(true, function (err) {
    if (err) console.warn('NBA JAM Recomp: could not read IndexedDB', err);
    ['roms', 'saves'].forEach(function (d) {
      try { FS.mkdir(NBA_BASE + '/' + d); } catch (e) { /* exists */ }
    });
    // ROMs named in the URL are fetched before main() starts, so ?game= finds them
    var urls = nbaRomUrls(), refresh = nbaParams.get('refresh') === '1';
    (async function () {
      for (var i = 0; i < urls.length; i++) {
        try { await nbaDownload(urls[i], refresh); }
        catch (e) { console.warn('NBA JAM Recomp: ' + urls[i] + ': ' + e); Module['nbaUrlErrors'].push(urls[i] + ': ' + (e.message || e)); }
      }
      if (urls.length) { nbaStatus(''); Module['nbaPersist'](); }
      removeRunDependency('nbajam-idbfs');
    })();
  });
});

// memory -> IndexedDB; one sync at a time, a request made meanwhile runs afterwards
var nbaPersistBusy = false, nbaPersistAgain = false;
Module['nbaPersist'] = function () {
  if (nbaPersistBusy) { nbaPersistAgain = true; return; }
  nbaPersistBusy = true;
  FS.syncfs(false, function (err) {
    nbaPersistBusy = false;
    if (err) console.warn('NBA JAM Recomp: could not write IndexedDB', err);
    if (nbaPersistAgain) { nbaPersistAgain = false; Module['nbaPersist'](); }
  });
};

// set by main() once the application is running (Module.calledRun is not exported)
function nbaReady() { return !!Module['nbaRunning']; }

Module['nbaListRoms'] = function () {
  try { FS.stat(NBA_BASE + '/roms'); } catch (e) { return []; }
  return FS.readdir(NBA_BASE + '/roms')
    .filter(function (n) { return n !== '.' && n !== '..'; })
    .map(function (n) { return { name: n, size: FS.stat(NBA_BASE + '/roms/' + n).size }; });
};

Module['nbaListSaves'] = function () {
  try { return FS.readdir(NBA_BASE + '/saves').filter(function (n) { return n[0] !== '.'; }); } catch (e) { return []; }
};

// File objects from an <input type=file> or a drop
Module['nbaAddRoms'] = async function (files) {
  for (const f of files) {
    const name = f.name.replace(/[\/\\]/g, '_');
    FS.writeFile(NBA_BASE + '/roms/' + name, new Uint8Array(await f.arrayBuffer()));
  }
  Module['nbaPersist']();
  if (nbaReady()) _nbarc_rescan();
};

Module['nbaRemoveRom'] = function (name) {
  try { FS.unlink(NBA_BASE + '/roms/' + name); } catch (e) { return; }
  Module['nbaPersist']();
  if (nbaReady()) _nbarc_rescan();
};

// ---------------------------------------------------------------------------
// Online play: the vnet relay (rooms). In order:
//   ?relay=wss://host/vnet (or ws://...), ?relaywt=https://host:port/vnet, ?certhash=<sha-256 hex>
//   window.NBA_CONFIG = { relay, relayWt, certHash } (config.js next to the page)
//   else the page's own host: wss://<host>/vnet (ws:// when the page is http)
// WebTransport is used when the browser and the relay have it (derived from a wss:// relay URL
// or given as relaywt), else the WebSocket.
// ?room=CODE (an invite link) joins that room once the start panel is closed.
// ---------------------------------------------------------------------------
Module['nbaRelayConfig'] = function () {
  var c = (typeof window !== 'undefined' && window.NBA_CONFIG) || {};
  var relay = nbaParams.get('relay') || c.relay || '';
  if (!relay && typeof location !== 'undefined' && location.host)
    relay = (location.protocol === 'https:' ? 'wss://' : 'ws://') + location.host + '/vnet';
  return { relay: relay, relayWt: nbaParams.get('relaywt') || c.relayWt || '', certHash: nbaParams.get('certhash') || c.certHash || '' };
};
Module['nbaInviteRoom'] = (nbaParams.get('room') || '').toUpperCase().replace(/[^A-Z0-9]/g, '').slice(0, 6);
// join a room: the code (an invite link's, or typed in the page)
Module['nbaJoin'] = function (code) {
  Module['nbaPendingJoin'] = code;
  if (nbaReady()) _nbarc_net_join();
};
// the invite link for a room: this page with ?room=, keeping the relay settings but no ROM URLs
Module['nbaInviteLink'] = function (code) {
  var u = new URL(location.href), keep = ['relay', 'relaywt', 'certhash'];
  Array.from(u.searchParams.keys()).forEach(function (k) { if (keep.indexOf(k) < 0) u.searchParams.delete(k); });
  u.searchParams.set('room', code);
  return u.toString();
};

// save NVRAM and settings when the tab is hidden or closed (beforeunload cannot wait for
// IndexedDB; visibilitychange comes earlier and is more reliable, also on mobile)
document.addEventListener('visibilitychange', function () {
  if (document.visibilityState === 'hidden' && nbaReady()) _nbarc_flush();
});
window.addEventListener('pagehide', function () { if (nbaReady()) _nbarc_flush(); });

// ---------------------------------------------------------------------------
// Gamepad quirks. Pads the browser recognises (mapping "standard") pass through untouched.
// For the others SDL sees the raw buttons / axes, and the in-game "Pad layout" setup maps
// them; two things are fixed here first because SDL cannot express them:
//  * Chrome reports the hat switch (d-pad) of DirectInput / HID pads it has no layout for
//    on ONE axis: -1 up, -5/7 up-right, -3/7 right, -1/7 down-right, 1/7 down, 3/7 down-left,
//    5/7 left, 1 up-left and about 1.29 when centred. It becomes 4 extra buttons
//    (up, right, down, left) after the pad's own ones, and the axis reads 0.
//  * axes are clamped to -1..1 (SDL converts them to 16 bits without a check).
// Every non-standard pad gets the 4 extra buttons, so its button count does not depend on
// whether the hat axis had been seen yet when it connected.
// ---------------------------------------------------------------------------
(function () {
  if (typeof navigator === 'undefined' || !navigator.getGamepads) return;
  var origGetGamepads = navigator.getGamepads.bind(navigator);
  var hatAxis = {};                    // "index|id" -> axis used as a hat switch

  function hatDirs(v) {                // [up, right, down, left]
    if (!(Math.abs(v) <= 1.05)) return [false, false, false, false];
    var k = Math.round((Math.max(-1, Math.min(1, v)) + 1) * 3.5) % 8;   // 0 up, 1 up-right ... 7 up-left
    return [k === 7 || k <= 1, k >= 1 && k <= 3, k >= 3 && k <= 5, k >= 5 && k <= 7];
  }

  function fixPad(p) {
    if (!p || p.mapping === 'standard') return p;
    var key = p.index + '|' + p.id, axes = Array.prototype.slice.call(p.axes), hat = hatAxis[key];
    if (hat === undefined)
      for (var i = 0; i < axes.length; i++) if (Math.abs(axes[i]) > 1.05) { hat = hatAxis[key] = i; break; }
    var buttons = Array.prototype.map.call(p.buttons, function (b) {
      return typeof b === 'number' ? { pressed: b > 0.5, value: b } : { pressed: b.pressed, value: b.value };
    });
    var dirs = hat === undefined ? [false, false, false, false] : hatDirs(axes[hat]);
    if (hat !== undefined) axes[hat] = 0;
    dirs.forEach(function (on) { buttons.push({ pressed: on, value: on ? 1 : 0 }); });
    for (var a = 0; a < axes.length; a++) axes[a] = Math.max(-1, Math.min(1, axes[a] || 0));
    return { id: p.id, index: p.index, connected: p.connected, mapping: p.mapping, timestamp: p.timestamp, axes: axes, buttons: buttons };
  }

  // while the page's start panel is open the game sees no pad input (it would otherwise move
  // through the launcher behind the panel); the panel reads the pads itself (nbaRawGamepads)
  var held = !!Module['nbaStartHeld'];
  Module['nbaHoldPads'] = function (on) { held = !!on; };
  Module['nbaRawGamepads'] = function () { return origGetGamepads(); };
  // the game's own checks (padlayout.cpp): fixed pads, whether or not they are held
  Module['nbaFixedGamepads'] = function () { return Array.prototype.map.call(origGetGamepads(), fixPad); };
  navigator.getGamepads = function () {
    var pads = origGetGamepads();
    var out = [];
    for (var i = 0; i < pads.length; i++) out.push(held ? null : fixPad(pads[i]));
    return out;
  };
  // SDL learns the button / axis count from the connection event: give it the fixed pad too
  // (this listener is registered before SDL's, and capture listeners run first)
  window.addEventListener('gamepadconnected', function (e) {
    try { Object.defineProperty(e, 'gamepad', { value: fixPad(e.gamepad) }); } catch (x) { /* keep the original */ }
  }, true);

  // for the page: what the browser reports about each pad
  Module['nbaPadInfo'] = function () {
    var pads = origGetGamepads(), out = [];
    for (var i = 0; i < pads.length; i++)
      if (pads[i] && pads[i].connected)
        out.push({ index: pads[i].index, id: pads[i].id, standard: pads[i].mapping === 'standard',
                   hat: hatAxis[pads[i].index + '|' + pads[i].id] !== undefined });
    return out;
  };
})();

// ---------------------------------------------------------------------------
// Sound through an AudioWorklet. SDL's browser audio fills its buffer from a ScriptProcessorNode,
// on the page's main thread, between animation frames: when an emulated frame is slow (a TV box)
// the callback runs late and the sound stutters. Here the game posts each frame's samples to a
// worklet, which plays them on the browser's audio thread from its own queue. The queue starts
// playing at 'target' samples (50 ms) and, when it runs dry within a second of starting (uneven
// frames, not a pause), grows that by 25 ms, up to 150 ms; beyond target + 100 ms the oldest
// samples are dropped, keeping the delay bounded. Below the target it plays up to 7 % slower and
// above it up to 2 % faster, so a game running a little under full speed sounds a little lower
// rather than breaking up. Without AudioWorklet (an old browser, a page
// that is not https or localhost) the game keeps SDL's output.
// ---------------------------------------------------------------------------
Module['nbaAudio'] = (function () {
  var RATE = 48000;
  var ctx = null, node = null, ready = false;
  var proc = [
    "class NbaOut extends AudioWorkletProcessor {",
    "  constructor() {",
    "    super();",
    "    this.buf = new Float32Array(1 << 15); this.r = 0; this.n = 0; this.f = 0; this.rateSum = 0; this.rateN = 0;",
    "    this.target = 2400; this.playing = false; this.run = 0; this.under = 0; this.dropped = 0;",
    "    this.port.onmessage = (e) => {",
    "      const d = e.data;",
    "      if (d === 'clear') { this.n = 0; this.f = 0; this.playing = false; return; }",
    "      if (d === 'stats') { const st = { queued: this.n, target: this.target, underruns: this.under, dropped: this.dropped, rate: this.rateN ? this.rateSum / this.rateN : 1 }; this.rateSum = 0; this.rateN = 0; this.port.postMessage(st); return; }",
    "      const m = this.buf.length;",
    "      for (let i = 0; i < d.length; i++) {",
    "        if (this.n === m) { this.r = (this.r + 1) % m; this.n--; this.dropped++; }",
    "        this.buf[(this.r + this.n) % m] = d[i]; this.n++;",
    "      }",
    "      const max = this.target + 4800;",
    "      if (this.n > max) { const k = this.n - this.target; this.r = (this.r + k) % m; this.n -= k; this.dropped += k; }",
    "    };",
    "  }",
    "  process(inputs, outputs) {",
    "    const out = outputs[0][0], m = this.buf.length;",
    "    if (!this.playing && this.n >= this.target) { this.playing = true; this.run = 0; }",
    "    let i = 0;",
    "    if (this.playing) {",
    "      // below its target the queue plays up to 7 % slower (a game a little under full speed",
    "      // sounds a little lower instead of breaking up), above it up to 2 % faster",
    "      const rate = Math.min(1.02, Math.max(0.93, 1 + 0.1 * (this.n - this.target) / this.target));",
    "      this.rateSum += rate; this.rateN++;",
    "      for (; i < out.length && this.n > 1; i++) {",
    "        const a = this.buf[this.r], b = this.buf[(this.r + 1) % m];",
    "        out[i] = a + (b - a) * this.f;",
    "        this.f += rate;",
    "        while (this.f >= 1 && this.n > 1) { this.f -= 1; this.r = (this.r + 1) % m; this.n--; }",
    "      }",
    "      this.run += i;",
    "      if (i < out.length) { this.playing = false; this.f = 0; this.under++; if (this.run < 48000) this.target = Math.min(this.target + 1200, 7200); }",
    "    }",
    "    for (; i < out.length; i++) out[i] = 0;",
    "    return true;",
    "  }",
    "}",
    "registerProcessor('nba-out', NbaOut);"
  ].join('\n');
  return {
    // true when the worklet will be used (it loads in the background; samples posted before it is
    // ready are dropped)
    start: function () {
      try {
        if (typeof AudioWorkletNode === 'undefined' || !window.isSecureContext) return false;
        var AC = window.AudioContext || window.webkitAudioContext;
        ctx = new AC({ sampleRate: RATE, latencyHint: 'interactive' });
        if (!ctx.audioWorklet) { ctx = null; return false; }
        var url = URL.createObjectURL(new Blob([proc], { type: 'application/javascript' }));
        ctx.audioWorklet.addModule(url).then(function () {
          node = new AudioWorkletNode(ctx, 'nba-out', { numberOfInputs: 0, numberOfOutputs: 1, outputChannelCount: [1] });
          node.connect(ctx.destination);
          ready = true;
        }).catch(function (e) { console.warn('sound: the audio worklet did not load: ' + e); });
        return true;
      } catch (e) { console.warn('sound: no audio worklet: ' + e); ctx = null; return false; }
    },
    push: function (samples) {
      if (ready && ctx.state === 'running') node.port.postMessage(samples, [samples.buffer]);
    },
    clear: function () { if (ready) node.port.postMessage('clear'); },
    context: function () { return ctx; },
    // the queue's state, for tests: calls back with {queued, target, underruns, dropped}
    // (samples at 48 kHz; the last two counted since the start)
    stats: function (cb) {
      if (!ready) { cb(null); return; }
      node.port.onmessage = function (e) { cb(e.data); };
      node.port.postMessage('stats');
    },
    // the perf readout's sound line (every 2 s): what happened since the last one
    report: function (show) {
      var self = this;
      this.stats(function (st) {
        if (!st) return;
        var p = self.prev || { underruns: 0, dropped: 0 };
        self.prev = st;
        var ms = function (n) { return Math.round(n / RATE * 1000); };
        var line = 'sound: queue ' + ms(st.queued) + ' ms, plays from ' + ms(st.target) + ' ms, speed ' +
          Math.round(st.rate * 1000) / 10 + '%, ran dry ' + (st.underruns - p.underruns) + 'x, dropped ' + ms(st.dropped - p.dropped) + ' ms';
        console.log('perf: ' + line);
        if (show) show(line);
      });
    }
  };
})();
