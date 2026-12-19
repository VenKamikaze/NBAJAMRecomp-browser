// machine.h - common interface for the emulated boards (T-unit, Wolf-unit)
#pragma once
#include "emu.h"
#include <string>
#include <vector>

// Player/cabinet inputs, active-high booleans from the frontend
struct cabinet_inputs
{
	struct player { bool up, down, left, right, shoot, pass, turbo, start, coin; } p[4] = {};
	bool service = false;     // service credit
	bool test = false;        // test switch (dip)
	bool volume_up = false, volume_down = false;
};

struct dip_settings
{
	bool free_play = true;
	bool four_players = true;
	int country = 0;          // 0=USA 1=French 2=German
	bool video_clips = true;
	bool powerup_test = false;
	bool test_switch = false;
};

inline u32 fnv1a(const void *d, size_t n, u32 h = 2166136261u)
{
	const u8 *p = static_cast<const u8 *>(d);
	for (size_t i = 0; i < n; i++) { h ^= p[i]; h *= 16777619u; }
	return h;
}

class arcade_machine
{
public:
	virtual ~arcade_machine() = default;
	virtual void reset() = 0;
	virtual void run_frame() = 0;                       // run one video frame
	virtual int width() const = 0;
	virtual int height() const = 0;
	virtual const u32 *frame() const = 0;               // XRGB8888, width*height
	virtual double refresh_hz() const = 0;
	virtual void set_inputs(const cabinet_inputs &in) = 0;
	virtual void set_dips(const dip_settings &d) = 0;
	virtual int audio_rate() const { return 48000; }
	virtual void take_audio(std::vector<float> &out) = 0;  // mono samples since last call
	virtual std::vector<u8> nvram() const = 0;
	virtual void set_nvram(const std::vector<u8> &d) = 0;
	virtual std::string status() const { return {}; }
	virtual u32 pc() const { return 0; }
	virtual cpu_device *maincpu() { return nullptr; }
	virtual cpu_device *soundcpu() { return nullptr; }
	// cycles charged for idle loops without running them, and all cycles, per CPU (perf readout)
	virtual void idle_cycles(u64 &main_skipped, u64 &main_total, u64 &sound_skipped, u64 &sound_total) { main_skipped = main_total = sound_skipped = sound_total = 0; }
	// the loops the CPUs spent the last cycles_* cycles in, and what kept them from being skipped
	// (perf readout, idle_diag::on); clears the tables
	virtual std::string idle_loops(u64 main_cycles, u64 sound_cycles) { (void)main_cycles; (void)sound_cycles; return {}; }
	virtual u32 state_hash() const { return 0; }        // main RAM hash (netplay desync check)
	virtual u32 fingerprint() const { return 0; }       // ROM identity (netplay)
	// statically recompiled main CPU program (tools/recomp); "" on success, else the reason
	virtual std::string attach_recomp(const struct rc_module *) { return "not supported"; }
	virtual bool recompiled() const { return false; }
	virtual u64 interpreted_instructions() const { return 0; }
	// cheats: 16-bit access to work RAM and CMOS only (bit addresses); false outside them
	virtual bool cheat_read(u32 bitaddr, u16 &v) { (void)bitaddr; (void)v; return false; }
	virtual bool cheat_write(u32 bitaddr, u16 data, u16 mask) { (void)bitaddr; (void)data; (void)mask; return false; }
};
