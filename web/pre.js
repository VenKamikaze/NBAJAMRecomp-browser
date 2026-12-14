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
// ---------------------------------------------------------------------------
var nbaParams = new URLSearchParams(typeof location !== 'undefined' ? location.search : '');
Module['nbaUrlErrors'] = [];
if (nbaParams.get('game')) Module['arguments'] = ['--game', nbaParams.get('game')];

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
