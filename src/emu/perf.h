// perf.h - optional timing of where the time goes (?perf=1 in the browser, NBA_PERF=1 natively).
//
// Exclusive times: entering a part pauses the one it interrupts (a blit started by a CPU write
// counts as the blitter, not the CPU). Reading the clock is not free (in an Android WebView it
// can cost microseconds, and a frame has thousands of part changes), so the parts are timed
// only while 'active': one emulated frame in eight (main.cpp). Each interval also holds about one
// clock read, measured at start-up ('clock_cost') and taken off in the report. Off, every hook
// is one test of a bool.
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
	count
};

inline bool on = false;       // the readout is wanted
inline bool active = false;   // the parts are being timed now
inline int cur = other;
inline double acc[count] = {};
inline long intervals[count] = {};
inline double last = 0;
inline double clock_cost = 0;  // ms per clock read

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
	intervals[cur]++;
	last = t;
	int prev = cur;
	cur = p;
	return prev;
}

// the time of one clock read, in ms
inline double measure_clock()
{
	double t0 = now(), t = t0;
	for (int i = 0; i < 2000; i++) t = now();
	return (t - t0) / 2000;
}

// parts of a display frame (input, drawing the picture, the menu layer), timed on one display
// frame in eight ('disp_sample')
enum disp_part : int { d_events, d_present, d_ui, d_count };
inline bool disp_sample = false;
inline double disp[d_count] = {};
inline long disp_n[d_count] = {};
struct disp_timer
{
	int p;
	double t;
	explicit disp_timer(int part) : p(part), t(disp_sample ? now() : -1) {}
	~disp_timer() { if (t >= 0) { disp[p] += now() - t; disp_n[p]++; } }
	disp_timer(const disp_timer &) = delete;
	disp_timer &operator=(const disp_timer &) = delete;
};

struct scope
{
	int prev = -1;
	explicit scope(int p) { if (active) prev = enter(p); }
	~scope() { if (prev >= 0) enter(prev); }
	scope(const scope &) = delete;
	scope &operator=(const scope &) = delete;
};

}
