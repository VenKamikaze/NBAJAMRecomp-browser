// nettest - the netplay protocol (src/app/netplay.cpp) between 2-4 peers in one process.
//
// No emulator and no ROMs: each peer runs a stand-in "machine" whose state is a hash of the
// merged inputs it was given. The test checks what lockstep promises:
//   * every peer receives the host's start description and the NVRAM intact;
//   * every peer runs every frame with exactly the same merged input, and that input is what
//     each player pressed `delay` frames earlier (0 before that);
//   * the state hashes the peers exchange never disagree (no desync is reported).
//
// Networks:
//   default         vnet's in-process loopback network (virtual time stepped with real time),
//                   optionally impaired: loss, duplication, reordering, latency, bursts
//   --relay ADDR    a running vnet relay at ADDR (host:port of its UDP listener): the host
//                   creates a room, the others join it with the code (relay-udp transport)
//
//   nettest                        all loopback scenarios
//   nettest --relay 127.0.0.1:7777 [--players N] [--frames F]
#include "netplay.h"
#include "vnet.h"
#include "lang.h"

#include <chrono>
#include <cstdio>
#include <cstring>
#include <memory>
#include <string>
#include <thread>
#include <vector>

static u32 mix(u32 h, u32 v) { h ^= v + 0x9e3779b9u + (h << 6) + (h >> 2); return h * 0x01000193u; }
static u16 gen_input(int slot, u32 f) { return u16(mix(mix(0x1234567u, u32(slot)), f) & 0x1ff); }

struct peer_sim
{
	netplay net;
	int slot = -1;
	u32 state = 0;
	u32 frames = 0;
	bool started = false;
	bool frozen = false;
	std::string failure;
	std::vector<u64> merged;     // merged input used for each frame
};

static u64 pack_all(const cabinet_inputs &in)
{
	u64 m = 0;
	for (int s = 0; s < 4; s++) m |= u64(net_pack_input(in.p[s])) << (16 * s);
	return m;
}

struct scenario
{
	const char *name;
	int players = 2;
	int frames = 600;
	std::string impair;          // applied to every peer (each gets its own seed)
	int freeze_peer = -1;        // this peer stops polling ...
	u32 freeze_at = 0, freeze_ms = 0;   // ... at this frame, for this long
	bool expect_drop = false;    // the freeze outlasts the timeout: the game must end with a message
	std::string relay;           // run over a relay instead of the loopback network
};

static int run(const scenario &sc)
{
	using clk = std::chrono::steady_clock;
	vnet_loopback_network *ln = sc.relay.empty() ? vnet_loopback_network_create() : nullptr;
	std::vector<std::unique_ptr<peer_sim>> peers;
	std::string err;
	auto endpoint = [&](int i) {
		net_endpoint e;
		if (ln)
		{
			e.kind = net_endpoint::use_loopback;
			e.loopback_net = ln;
			e.loopback_host = "127.1.0." + std::to_string(i + 1);
		}
		else
		{
			e.kind = net_endpoint::use_relay;
			e.relay = sc.relay;
		}
		if (!sc.impair.empty()) e.impair = sc.impair + ",seed=" + std::to_string(i + 1);
		return e;
	};
	auto step_all = [&](int ms) {
		if (ln) vnet_loopback_network_step(ln, u64(ms));
		for (auto &p : peers) if (!p->frozen) p->net.poll();
	};

	for (int i = 0; i < sc.players; i++) peers.push_back(std::make_unique<peer_sim>());
	if (!peers[0]->net.host(endpoint(0), err)) { printf("  host: %s\n", err.c_str()); return 1; }
	std::string room;
	if (!ln)
	{
		auto t0 = clk::now();
		while (room.empty() && peers[0]->net.active() && clk::now() - t0 < std::chrono::seconds(10))
		{
			step_all(5);
			room = peers[0]->net.room_code();
			std::this_thread::sleep_for(std::chrono::milliseconds(5));
		}
		if (room.empty()) { printf("  no room: %s\n", peers[0]->net.error().c_str()); return 1; }
		printf("  room %s over %s\n", room.c_str(), peers[0]->net.transport().c_str());
	}
	for (int i = 1; i < sc.players; i++)
	{
		net_endpoint e = endpoint(i);
		e.room = room;
		if (!peers[size_t(i)]->net.join(e, "127.1.0.1", err)) { printf("  join %d: %s\n", i, err.c_str()); return 1; }
	}

	// lobby: wait until every client has a slot
	auto t0 = clk::now();
	auto timed_out = [&](int s) { return clk::now() - t0 > std::chrono::seconds(s); };
	while (peers[0]->net.players() < sc.players)
	{
		step_all(2);
		std::this_thread::sleep_for(std::chrono::milliseconds(2));
		for (auto &p : peers) if (!p->net.active()) { printf("  lobby: %s\n", p->net.error().c_str()); return 1; }
		if (timed_out(20)) { printf("  lobby: only %d players\n", peers[0]->net.players()); return 1; }
	}

	// start: game id, fingerprint, dips, 48 KB of NVRAM (Wolf Unit's size: 48 chunks)
	std::vector<u8> nv(0x6000 * 2);
	for (size_t k = 0; k < nv.size(); k++) nv[k] = u8(mix(u32(k), 77));
	dip_settings dips;
	dips.country = 2;
	const int delay = 4;
	peers[0]->net.host_start("nbajamte", 0xC0FFEEu, dips, nv, delay);
	peers[0]->started = true;
	while (true)
	{
		step_all(2);
		std::this_thread::sleep_for(std::chrono::milliseconds(2));
		bool all = true;
		for (int i = 1; i < sc.players; i++)
		{
			auto &p = *peers[size_t(i)];
			if (!p.net.active()) { printf("  transfer: %s\n", p.net.error().c_str()); return 1; }
			if (!p.started && p.net.start_received())
			{
				bool ok = p.net.start_game_id() == "nbajamte" && p.net.start_fingerprint() == 0xC0FFEEu && p.net.start_nvram() == nv && p.net.start_dips().country == 2;
				if (!ok) { printf("  peer %d: start description damaged\n", i); return 1; }
				p.net.client_ready(true, "");
				p.started = true;
			}
			all = all && p.started;
		}
		if (all && peers[0]->net.all_ready() && peers[0]->net.stage() == netplay::phase::running) break;
		if (timed_out(30)) { printf("  transfer timed out\n"); return 1; }
	}
	for (auto &p : peers) p->slot = p->net.local_slot();

	// running: every peer steps at most one frame per 4 ms (~250 Hz) when it has the merged input
	auto run_start = clk::now();
	auto freeze_until = clk::time_point::min();
	u32 max_stall = 0;
	while (true)
	{
		step_all(1);
		bool done = true;
		for (size_t i = 0; i < peers.size(); i++)
		{
			auto &p = *peers[i];
			if (int(i) == sc.freeze_peer && !p.frozen && p.frames == sc.freeze_at && freeze_until == clk::time_point::min())
			{
				p.frozen = true;
				freeze_until = clk::now() + std::chrono::milliseconds(sc.freeze_ms);
			}
			if (p.frozen && clk::now() >= freeze_until) p.frozen = false;
			if (p.frozen) { done = false; continue; }
			if (!p.net.active())
			{
				if (p.failure.empty()) p.failure = p.net.error().empty() ? "(ended)" : p.net.error();
				continue;
			}
			max_stall = std::max(max_stall, p.net.stall_ms());
			if (p.frames < u32(sc.frames)) done = false;
			if (p.frames >= u32(sc.frames) + 40) continue;     // keep sending a little after the end
			for (int k = 0; k < 2 && p.net.can_run(); k++)
			{
				cabinet_inputs::player local{};
				net_unpack_input(gen_input(p.slot, p.frames), local);
				cabinet_inputs in = p.net.frame_inputs(local);
				u64 m = pack_all(in);
				p.merged.push_back(m);
				p.state = mix(mix(p.state, u32(m)), u32(m >> 32));
				p.net.frame_done(p.state);
				p.frames++;
			}
		}
		if (sc.expect_drop)
		{
			bool all_ended = true;
			for (auto &p : peers) if (p->failure.empty()) all_ended = false;
			if (all_ended) break;
		}
		if (done) break;
		if (timed_out(sc.expect_drop ? 60 : 90)) { printf("  running timed out (frames:"); for (auto &p : peers) printf(" %u", p->frames); printf(")\n"); return 1; }
		std::this_thread::sleep_for(std::chrono::milliseconds(1));
	}
	double secs = std::chrono::duration<double>(clk::now() - run_start).count();

	int bad = 0;
	if (sc.expect_drop)
	{
		// the frozen peer's partner(s) must end with a message, and nobody may have diverged before that
		for (size_t i = 0; i < peers.size(); i++)
			printf("  peer %zu: %u frames, %s\n", i, peers[i]->frames, peers[i]->failure.empty() ? "still running" : peers[i]->failure.c_str());
		for (size_t i = 0; i < peers.size(); i++)
			if (peers[i]->failure.empty()) { printf("  FAIL: peer %zu did not end the game\n", i); bad++; }
	}
	// every peer: the merged input of frame f is each player's input of frame f - delay
	size_t common = peers[0]->merged.size();
	for (auto &p : peers) common = std::min(common, p->merged.size());
	for (size_t i = 0; i < peers.size(); i++)
	{
		auto &p = *peers[i];
		if (p.net.desynced()) { printf("  FAIL: peer %zu reports a desync\n", i); bad++; }
		for (size_t f = 0; f < common; f++)
		{
			u64 want = 0;
			if (f >= size_t(delay))
				for (int s = 0; s < sc.players; s++) want |= u64(gen_input(s, u32(f - size_t(delay)))) << (16 * s);
			if (p.merged[f] != want) { printf("  FAIL: peer %zu frame %zu input %016llx, want %016llx\n", i, f, (unsigned long long)p.merged[f], (unsigned long long)want); bad++; break; }
		}
	}
	if (!sc.expect_drop)
		for (auto &p : peers) if (!p->failure.empty()) { printf("  FAIL: ended: %s\n", p->failure.c_str()); bad++; }
	printf("  %zu frames checked on %d peers, %.1f s (%.0f frames/s), longest stall %u ms\n", common, sc.players, secs, double(common) / secs, max_stall);
	for (auto &p : peers) p->net.stop();
	peers.clear();
	if (ln) vnet_loopback_network_destroy(ln);
	return bad ? 1 : 0;
}

int main(int argc, char **argv)
{
	g_lang_en = true;
	std::string relay;
	int players = 4, frames = 600;
	for (int i = 1; i < argc; i++)
	{
		if (!strcmp(argv[i], "--relay") && i + 1 < argc) relay = argv[++i];
		else if (!strcmp(argv[i], "--players") && i + 1 < argc) players = atoi(argv[++i]);
		else if (!strcmp(argv[i], "--frames") && i + 1 < argc) frames = atoi(argv[++i]);
	}
	std::vector<scenario> list;
	if (!relay.empty())
	{
		scenario s{ "relay" };
		s.players = players; s.frames = frames; s.relay = relay;
		list.push_back(s);
		scenario l{ "relay, lossy" };
		l.players = players; l.frames = frames; l.relay = relay; l.impair = "lat=20,jit=10,loss=5,dup=1,reorder=3";
		list.push_back(l);
	}
	else
	{
		scenario a{ "2 players" }; list.push_back(a);
		scenario b{ "4 players" }; b.players = 4; list.push_back(b);
		scenario c{ "4 players, lat 40 jit 15 loss 5 dup 2 reorder 3" }; c.players = 4; c.impair = "lat=40,jit=15,loss=5,dup=2,reorder=3"; list.push_back(c);
		scenario d{ "4 players, burst loss" }; d.players = 4; d.impair = "lat=20,loss=2,burst=3,blen=8"; list.push_back(d);
		scenario e{ "3 players, 20% loss" }; e.players = 3; e.impair = "lat=10,loss=20"; list.push_back(e);
		scenario f{ "4 players, a client frozen 3 s" }; f.players = 4; f.freeze_peer = 2; f.freeze_at = 200; f.freeze_ms = 3000; list.push_back(f);
		scenario g{ "4 players, the host frozen 3 s" }; g.players = 4; g.freeze_peer = 0; g.freeze_at = 300; g.freeze_ms = 3000; list.push_back(g);
		scenario h{ "2 players, a client frozen past the timeout" }; h.players = 2; h.frames = 400; h.freeze_peer = 1; h.freeze_at = 100; h.freeze_ms = 12000; h.expect_drop = true; list.push_back(h);
	}
	int fails = 0;
	for (auto &s : list)
	{
		printf("%s\n", s.name);
		int r = run(s);
		printf("  %s\n", r ? "FAIL" : "ok");
		fails += r;
	}
	printf("%d of %zu scenarios failed\n", fails, list.size());
	return fails ? 1 : 0;
}
