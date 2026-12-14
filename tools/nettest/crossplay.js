// crossplay.js - a desktop peer and a browser peer in one vnet relay room (tools/nettest/README.md).
//
// Checks: the room code, joining (invite link / --join-room), both running the same game in step
// (state hashes at the same frames, NBA_NET_TRACE / ?nettrace=), then the browser tab "hidden"
// (requestAnimationFrame stopped, page timers at least 1 s, as a real hidden tab) while the room
// keeps its rate. MODE=proof empties the hidden page's wake and ticker: the rate must collapse.
//
// Needs: a vnet relay (UDP for the desktop, WebSocket / WebTransport for the browser), the page
// served over http://127.0.0.1 with the ROM ZIP next to it, a desktop build in NATIVE_DIR with
// roms/ and an nbajam_recomp.ini whose [red] relay= is the relay's UDP address, Xvfb, Playwright.
// env: NATIVE_DIR, PAGE (http://127.0.0.1:8080/index.html), ROM (se_roms.zip, served next to the page),
//      GAME (nbajamse), ROLE=native-host | browser-host, MODE=normal | proof,
//      RELAY (ws://127.0.0.1:8090/vnet), RELAYWT + CERTHASH (WebTransport, -dev-cert), HIDE_S (30)
const { chromium } = require('playwright');
const { spawn } = require('child_process');
const fs = require('fs');
const N = process.env.NATIVE_DIR || 'native';
const PAGE = process.env.PAGE || 'http://127.0.0.1:8080/index.html';
const ROM = process.env.ROM || 'se_roms.zip';
const GAME = process.env.GAME || 'nbajamse';
const SHOTS = process.env.SHOTS || '';
const RELAY = process.env.RELAY || 'ws://127.0.0.1:8090/vnet';
const HIDE_S = +(process.env.HIDE_S || 30);
const MODE = process.env.MODE || 'normal';
const ROLE = process.env.ROLE || 'native-host';
const TRACE = 60;
const sleep = ms => new Promise(r => setTimeout(r, ms));
const t0 = Date.now();
const now = () => Date.now() - t0;

function startNative(args, script) {
  const nlog = [];
  try { fs.unlinkSync(N + '/nbajam_recomp.log'); } catch (e) {}
  const env = Object.assign({}, process.env, { SDL_AUDIODRIVER: 'dummy', NBA_NET_TRACE: String(TRACE) });
  if (script) env.NBA_UI_SCRIPT = script;
  const proc = spawn('xvfb-run', ['-a', '-s', '-screen 0 960x600x24', './NBAJamRecomp', ...args], { cwd: N, env });
  let seen = 0;
  // the desktop build writes stderr to nbajam_recomp.log (line buffered): follow it
  const timer = setInterval(() => {
    let txt = '';
    try { txt = fs.readFileSync(N + '/nbajam_recomp.log', 'utf8'); } catch (e) { return; }
    const lines = txt.split('\n');
    for (; seen < lines.length - 1; seen++) nlog.push([now(), lines[seen]]);
  }, 50);
  return { log: nlog, stop() { clearInterval(timer); proc.kill('SIGTERM'); } };
}

const frames = log => log.filter(([, l]) => /net: frame/.test(l)).map(([t, l]) => {
  const m = /frame (\d+) hash (\w+) players (\d) (\S+)(.*)/.exec(l);
  const w = /waited (\d+)/.exec(l);
  return { t, f: +m[1], h: m[2], players: +m[3], tr: m[4], desync: /DESYNC/.test(m[5]), waited: w ? +w[1] : 0 };
});
const waited = (log, a, b) => { const fr = frames(log).filter(x => x.t >= a && x.t <= b); if (fr.length < 2) return 0; return fr[fr.length - 1].waited - fr[0].waited; };
const rate = (log, a, b) => { const fr = frames(log).filter(x => x.t >= a && x.t <= b); if (fr.length < 2) return 0; const x = fr[0], y = fr[fr.length - 1]; return (y.f - x.f) / ((y.t - x.t) / 1000); };
async function waitFor(fn, ms) { for (let i = 0; i < ms / 100; i++) { const v = fn(); if (v) return v; await sleep(100); } return null; }
const roomIn = log => { for (const [, l] of log) { const m = /net: room (\w{6})/.exec(l); if (m) return m[1]; } return ''; };

(async () => {
  const browser = await chromium.launch({ args: ['--use-gl=angle', '--use-angle=swiftshader', '--autoplay-policy=no-user-gesture-required'] });
  const page = await browser.newPage({ viewport: { width: 640, height: 400 }, deviceScaleFactor: 1 });
  const blog = [];
  page.on('console', m => blog.push([now(), m.text()]));
  page.on('pageerror', e => blog.push([now(), 'PAGEERROR: ' + e.message]));
  // the hidden-tab imitation (headless Chromium never hides a page): document.hidden, no rAF,
  // page timers at least 1 s; network events, MessageChannel and workers untouched
  await page.addInitScript(() => {
    let hidden = false;
    const rafs = [];
    const realRaf = window.requestAnimationFrame.bind(window), realST = window.setTimeout.bind(window), realSI = window.setInterval.bind(window);
    Object.defineProperty(Document.prototype, 'hidden', { get() { return hidden; }, configurable: true });
    Object.defineProperty(Document.prototype, 'visibilityState', { get() { return hidden ? 'hidden' : 'visible'; }, configurable: true });
    window.requestAnimationFrame = cb => { if (hidden) { rafs.push(cb); return 0; } return realRaf(cb); };
    window.setTimeout = (f, ms, ...a) => realST(f, hidden ? Math.max(1000, ms || 0) : ms, ...a);
    window.setInterval = (f, ms, ...a) => realSI(f, hidden ? Math.max(1000, ms || 0) : ms, ...a);
    window.__hide = on => {
      hidden = on;
      document.dispatchEvent(new Event('visibilitychange'));
      if (!on) rafs.splice(0).forEach(cb => realRaf(cb));
    };
  });
  const q = `relay=${encodeURIComponent(RELAY)}&nettrace=${TRACE}&rom=${encodeURIComponent(ROM)}` +
    (process.env.RELAYWT ? `&relaywt=${encodeURIComponent(process.env.RELAYWT)}` : '') + (process.env.CERTHASH ? `&certhash=${process.env.CERTHASH}` : '');
  let nat, room;
  if (ROLE === 'native-host') {
    // Online (the net key) on the selected game (the first available), Host a room, wait, start
    nat = startNative([], 'size960x600,wait60,net,wait30,ok,wait1400,ok');
    room = await waitFor(() => roomIn(nat.log), 20000);
    if (!room) { console.log('no room from the native host:\n' + nat.log.map(x => x[1]).join('\n')); nat.stop(); process.exit(1); }
    console.log('native host: room', room, 'at', now() / 1000, 's');
    await page.goto(`${PAGE}?${q}&room=${room}`);
    await page.waitForFunction(() => Module.nbaRunning, null, { timeout: 60000 });
    if (MODE === 'proof') await page.evaluate(() => { Module.nbaWakeEvery = 0; Module.nbaNoTicker = true; });
    await page.click('#b-play');          // the invite link joins the room
    console.log('browser: joined at', now() / 1000, 's');
  } else {
    await page.goto(`${PAGE}?${q}&host=1&game=${GAME}`);
    await page.waitForFunction(() => Module.nbaRunning, null, { timeout: 60000 });
    room = await waitFor(() => roomIn(blog), 20000);
    if (!room) { console.log('no room from the browser host:\n' + blog.map(x => x[1]).join('\n')); process.exit(1); }
    console.log('browser host: room', room, 'at', now() / 1000, 's', '(invite button shown:', await page.isVisible('#b-invite'), ')');
    if (MODE === 'proof') await page.evaluate(() => { Module.nbaWakeEvery = 0; Module.nbaNoTicker = true; });
    await page.click('#b-play');
    nat = startNative(['--game', GAME, '--join-room', room], process.env.NATIVE_BIG ? '' : 'size960x600');
    await sleep(10000);                     // the native peer starts and joins
    if (SHOTS) await page.screenshot({ path: `${SHOTS}/w5_lobby.png` });
    await page.keyboard.press('Enter');     // start (the host's net screen)
    console.log('browser host: started at', now() / 1000, 's');
  }

  const started = await waitFor(() => frames(blog).length >= 3 && frames(nat.log).length >= 3, 120000);
  if (!started) { console.log('the game did not start\nnative:\n' + nat.log.slice(-15).map(x => x[1]).join('\n') + '\nbrowser:\n' + blog.slice(-15).map(x => x[1]).join('\n')); }
  if (SHOTS) await page.screenshot({ path: `${SHOTS}/w5_running.png` });
  await sleep(8000);
  const tv = now();
  console.log('  waited for the network in those 8 s: native', waited(nat.log, tv - 8000, tv), 'ms, browser', waited(blog, tv - 8000, tv), 'ms');
  console.log('visible: native', rate(nat.log, tv - 8000, tv).toFixed(1), 'fps, browser', rate(blog, tv - 8000, tv).toFixed(1), 'fps; transport', (frames(blog).slice(-1)[0] || {}).tr, '/', (frames(nat.log).slice(-1)[0] || {}).tr);

  await page.evaluate(() => __hide(true));
  const th = now();
  await sleep(HIDE_S * 1000);
  const te = now();
  const stat = await page.evaluate(() => Module.nbaHidden && Module.nbaHidden.stat);
  // the rate from 3 s after the hide
  console.log(`hidden ${HIDE_S} s: native`, rate(nat.log, th + 3000, te).toFixed(1), 'fps, browser', rate(blog, th + 3000, te).toFixed(1), 'fps');
  console.log('hidden stats', JSON.stringify(stat));
  console.log('  waited while hidden: native', waited(nat.log, th + 3000, te), 'ms, browser', waited(blog, th + 3000, te), 'ms');
  await page.evaluate(() => __hide(false));
  await sleep(8000);
  const tf = now();
  console.log('visible again: native', rate(nat.log, tf - 6000, tf).toFixed(1), 'fps, browser', rate(blog, tf - 6000, tf).toFixed(1), 'fps');
  if (SHOTS) await page.screenshot({ path: `${SHOTS}/w5_after.png` });

  // agreement: the same hash at every frame both logged
  const nf = new Map(frames(nat.log).map(x => [x.f, x.h])), bf = frames(blog);
  let same = 0, diff = 0;
  for (const x of bf) if (nf.has(x.f)) { if (nf.get(x.f) === x.h) same++; else { diff++; if (diff < 4) console.log('  differs at frame', x.f, nf.get(x.f), x.h); } }
  const desync = frames(nat.log).some(x => x.desync) || bf.some(x => x.desync);
  console.log(`hash checkpoints: ${same} equal, ${diff} different; desync flagged: ${desync}; last frame native ${(frames(nat.log).slice(-1)[0] || {}).f} browser ${(bf.slice(-1)[0] || {}).f}`);
  const errs = blog.filter(x => /PAGEERROR|rror/.test(x[1]) && !/GL Driver/.test(x[1]));
  if (errs.length) console.log('browser errors:\n  ' + errs.slice(0, 5).map(x => x[1]).join('\n  '));
  nat.stop();
  await browser.close();
  spawn('pkill', ['-x', 'NBAJamRecomp']);
})();
