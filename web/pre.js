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
    removeRunDependency('nbajam-idbfs');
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
