// web_hidden.cpp - the browser build only: keeping an online game going in a hidden tab.
//
// A tab in the background gets no animation frames, so Emscripten's main loop (app::frame via
// requestAnimationFrame) stops, and the page's timers run about once a second (Chrome: about once
// a minute after five minutes hidden). Lockstep holds every player to the slowest one, so one
// hidden tab would freeze the whole room. While the page is hidden and an online game is under
// way, the page therefore runs passes of the game itself (app::web_hidden_pass), from:
//   * vnet's wake (net_endpoint::wake = nbarc_web_wake): the browser event that queued a datagram,
//     or changed the transport's state, posts a message through a MessageChannel (messages are not
//     throttled; one waits at a time), and the message runs a pass. The callback itself must not
//     call vnet;
//   * a ticker: a small dedicated worker posts a message every TICK_MS (a worker's timers are not
//     throttled with the page's), so frames and vnet's own deadlines go on when no datagram comes;
//     it is made from a blob: URL, and a page whose content security policy refuses that just
//     goes without it (the wake and the timer remain);
//   * a 250 ms timer (which the browser stretches) as the last resort.
// A hidden pass runs the lockstep frames that are due (and that the room allows), sends at once,
// and draws and plays nothing. A hidden page without an online game gets no passes: it pauses as
// before. Module.nbaHidden.stat counts what happened, for the tests.
//
// The design follows the vnet browser ports of Yamagi Quake II and Doom Legacy (the wake through
// a MessageChannel, the worker ticker, the counters); the code is this project's own.
#include "app.h"

#ifdef __EMSCRIPTEN__
#include <emscripten.h>

static constexpr int TICK_MS = 20;      // the ticker: about one pass per arcade frame (18.3 ms at 54.7 Hz)

EM_JS(void, web_hidden_install, (int tick_ms), {
	if (Module.nbaHidden) return;
	var s = Module.nbaHidden = {
		stat: { wakes: 0, wakesLet: 0, passes: 0, byWake: 0, byTick: 0, byTimer: 0, idle: 0, maxGapMs: 0, ticker: "", netPasses: 0 },
		posted: false, timer: 0, worker: null, url: "", last: 0, tickerFailed: false
	};
	var chan = new MessageChannel();
	var TICKER = "var t=0;onmessage=function(e){clearInterval(t);t=setInterval(function(){postMessage(0);},+e.data||20);};";
	function stopTicker() {
		if (s.worker) { s.worker.terminate(); s.worker = null; }
		if (s.url) { URL.revokeObjectURL(s.url); s.url = ""; }
	}
	function startTicker() {
		if (s.worker || s.tickerFailed || Module.nbaNoTicker) return;
		try {
			s.url = URL.createObjectURL(new Blob([TICKER], { type: "text/javascript" }));
			var w = new Worker(s.url);
			w.onmessage = function () { if (s.worker === w) pass("byTick"); };
			w.onerror = function (e) { if (e && e.preventDefault) e.preventDefault(); s.tickerFailed = true; s.stat.ticker = "failed"; stopTicker(); };
			w.postMessage(tick_ms);
			s.worker = w;
			s.stat.ticker = "worker";
		} catch (e) {
			s.tickerFailed = true;
			s.stat.ticker = "none: " + (e && e.message ? e.message : e);
			stopTicker();
		}
	}
	// one pass, if the page is hidden: the game says whether an online game is under way
	function pass(why) {
		if (!document.hidden) return;
		var t0 = performance.now(), r = 0;
		try {
			r = _nbarc_hidden_pass();
		} catch (e) {
			if (e !== 'unwind') throw e;
		}
		if (r) {
			s.stat.passes++;
			s.stat[why]++;
			if (s.last && t0 - s.last > s.stat.maxGapMs) s.stat.maxGapMs = t0 - s.last;
			s.last = t0;
			startTicker();
		} else {
			s.stat.idle++;
			stopTicker();
		}
	}
	function timer() {
		s.timer = 0;
		pass("byTimer");
		if (document.hidden) s.timer = setTimeout(timer, 250);
	}
	document.addEventListener("visibilitychange", function () {
		if (document.hidden) {
			if (!s.timer) s.timer = setTimeout(timer, 250);
			pass("byTimer");
		} else {
			stopTicker();
			clearTimeout(s.timer);
			s.timer = 0;
			s.last = 0;
		}
	});
	// visible: a datagram is read, merged and answered at once (no frame runs), not at the next
	// animation frame; hidden: a whole pass
	chan.port1.onmessage = function () {
		s.posted = false;
		if (document.hidden) { pass("byWake"); return; }
		s.stat.netPasses++;
		_nbarc_net_pass();
	};
	// vnet's wake: from a browser event; must not call vnet, so it only posts a message
	s.wake = function () {
		s.stat.wakes++;
		var every = Module.nbaWakeEvery;          // test knob: only every Nth wake (0: none)
		if (typeof every === "number" && (every <= 0 || s.stat.wakes % every !== 0)) return;
		s.stat.wakesLet++;
		if (!s.posted) { s.posted = true; chan.port2.postMessage(0); }
	};
});

EM_JS(int, web_doc_hidden, (void), { return document.hidden ? 1 : 0; });
EM_JS(void, web_wake_js, (void), { if (Module.nbaHidden) Module.nbaHidden.wake(); });

extern "C" void nbarc_web_wake(void *) { web_wake_js(); }
extern "C" EMSCRIPTEN_KEEPALIVE int nbarc_hidden_pass() { extern app *g_app; return g_app && g_app->web_hidden_pass() ? 1 : 0; }
extern "C" EMSCRIPTEN_KEEPALIVE void nbarc_net_pass() { extern app *g_app; if (g_app) g_app->web_net_pass(); }

void web_hidden_init() { web_hidden_install(TICK_MS); }

bool app::web_hidden_pass()
{
	if (!web_doc_hidden()) return false;
	bool online = m_net.active() || m_net_game;
	if (!online) return false;
	m_hidden = true;
	poll_events();
	if (m_screen == screen::net) net_lobby_step();
	if (m_screen == screen::game && m_mach && m_net_game)
	{
		double now = double(SDL_GetPerformanceCounter()) / double(SDL_GetPerformanceFrequency());
		double hz = m_mach->refresh_hz();
		if (hz < 30 || hz > 120) hz = 60;
		// a pass can come late (a throttled timer): catch up to a second of frames, as far as the
		// room's merged input goes (game_step stops at the first frame that is not available)
		if (m_next_frame <= 0 || now - m_next_frame > 1.0) m_next_frame = now;
		for (int n = 0; n < 60 && (now >= m_next_frame || m_net.buffered() > m_net.delay() + 1); n++)
		{
			if (!game_step()) break;
			if (m_screen != screen::game || !m_mach) break;
			m_next_frame += 1.0 / hz;
		}
	}
	m_net.flush();     // this machine's inputs go out now, not at the next pass
	m_hidden = false;
	return true;
}

// a datagram came while the page is visible: receive and answer it now. The client's lobby
// (start of the game) and the frames stay with the animation frame.
void app::web_net_pass()
{
	if (m_net.active()) m_net.poll();
}

#else
void web_hidden_init() {}
bool app::web_hidden_pass() { return false; }
void app::web_net_pass() {}
#endif
