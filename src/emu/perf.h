// perf.h - optional timing of where the time goes (?perf=1 in the browser, NBA_PERF=1 natively).
//
// Exclusive times: entering a part pauses the one it interrupts (a blit started by a CPU write
// counts as the blitter, not the CPU). Off, every hook is one test of a bool.
#pragma once
#ifdef __EMSCRIPTEN__
#include <emscripten.h>
#else
#include <chrono>
#endif

namespace perf {

enum part : int
{
	other,      // the scheduler, timers, the app's own work in a game frame
	cpu0,       // main CPU (TMS34010)
	cpu1,       // sound CPU (M6809 / ADSP-2105)
	blit,       // the DMA blitter
	lines,      // scanlines from VRAM into the bitmap
	synth,      // sound chips (YM2151, OKI, DAC) and the mixer
	copy,       // bitmap to RGB at vblank
	present,    // drawing the picture (GL)
	ui,         // the menu layer, drawn in software
	events,     // input, SDL events
	idle,       // outside the program: the browser between animation frames
	count
};

inline bool on = false;
inline int cur = idle;
inline double acc[count] = {};
inline double last = 0;

inline double now()
{
#ifdef __EMSCRIPTEN__
	return emscripten_get_now();
#else
	return std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now().time_since_epoch()).count();
#endif
}

// switch to part p, returns the part that was running
inline int enter(int p)
{
	double t = now();
	acc[cur] += t - last;
	last = t;
	int prev = cur;
	cur = p;
	return prev;
}

struct scope
{
	int prev = -1;
	explicit scope(int p) { if (on) prev = enter(p); }
	~scope() { if (prev >= 0) enter(prev); }
	scope(const scope &) = delete;
	scope &operator=(const scope &) = delete;
};

}
