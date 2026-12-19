// idle_diag.h - what the idle-loop skip sees, for the perf readout: the loops a CPU spends its
// cycles in (by the PC a backward jump goes to) and, for each, why its passes were not skipped.
// Collected only while 'on' (the readout is on); cleared by the readout every report.
#pragma once
#include <cstdint>
#include <cstdio>
#include <string>

namespace idle_diag {

inline bool on = false;

enum kind : uint8_t { none, write, read, fetch, other };
inline const char *kind_name(uint8_t k)
{
	switch (k) { case write: return "write"; case read: return "read"; case fetch: return "fetch"; case other: return "access"; default: return "?"; }
}

struct loop
{
	uint32_t pc = ~0u;
	uint64_t cycles = 0;              // cycles of the passes seen (and skipped)
	uint64_t skipped = 0;             // of which skipped
	uint32_t passes = 0, dirty = 0, changed = 0;
	uint32_t last_addr = 0;           // the last access that made a pass not idle
	uint8_t last_kind = none;
};

// a small table of the loops a CPU ran, by PC (a busy loop pushes a quiet one out)
struct table
{
	static constexpr int size = 64;
	loop e[size];
	uint64_t total = 0;               // cycles the CPU ran in the window (set by the reader)

	void clear() { for (auto &l : e) l = loop(); }
	// a pass of the loop at pc took k cycles: 'dirty' with the access that disturbed it, else
	// 'changed' (the registers moved on) or idle; s cycles were skipped after it
	void note(uint32_t pc, uint64_t k, bool dirty, bool changed, uint32_t addr, uint8_t kind, uint64_t s)
	{
		loop &l = e[(pc ^ (pc >> 7)) % size];
		if (l.pc != pc)
		{
			if (l.pc != ~0u && l.cycles > k * 64) { l.cycles -= l.cycles / 64; return; }   // keep a busier loop, ageing it
			l = loop();
			l.pc = pc;
		}
		l.cycles += k + s;
		l.skipped += s;
		l.passes++;
		if (dirty) { l.dirty++; l.last_addr = addr; l.last_kind = kind; }
		else if (changed) l.changed++;
	}
	// the n busiest loops, as text: "ff8123a0 31% (skipped 2%; 90% read 01d00000)"
	std::string top(int n, int addr_hex_digits) const
	{
		bool used[size] = {};
		std::string out;
		for (int i = 0; i < n; i++)
		{
			int best = -1;
			for (int j = 0; j < size; j++)
				if (!used[j] && e[j].pc != ~0u && e[j].passes && (best < 0 || e[j].cycles > e[best].cycles)) best = j;
			if (best < 0 || !total) break;
			used[best] = true;
			const loop &l = e[best];
			char b[160];
			int share = int(100.0 * double(l.cycles) / double(total) + 0.5);
			if (share < 2) break;
			int len = std::snprintf(b, sizeof b, "%s%0*x %d%% (skipped %d%%", out.empty() ? "" : ", ", addr_hex_digits, l.pc, share,
			                        int(100.0 * double(l.skipped) / double(l.cycles) + 0.5));
			int dirty = int(100.0 * l.dirty / l.passes + 0.5), changed = int(100.0 * l.changed / l.passes + 0.5);
			if (dirty)
				len += std::snprintf(b + len, sizeof b - size_t(len), "; %d%% %s %0*x", dirty, kind_name(l.last_kind), addr_hex_digits, l.last_addr);
			if (changed)
				len += std::snprintf(b + len, sizeof b - size_t(len), "; %d%% registers moved", changed);
			std::snprintf(b + len, sizeof b - size_t(len), ")");
			out += b;
		}
		return out.empty() ? "none" : out;
	}
};

} // namespace idle_diag
