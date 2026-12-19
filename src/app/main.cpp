// main.cpp - NBA JAM Recomp: one application for Midway's NBA JAM arcade saga (NBA JAM,
// Tournament Edition, T.E. Special Edition, NBA Hangtime, Maximum Hangtime). SDL2 video /
// audio / input, the game loop, configuration, per-game NVRAM and the statically recompiled
// program modules. The menus are in menu.cpp.
#include "app.h"
#include "recomp/rc_abi.h"
#include "cpu/tms34010/tms34010.h"
#include "cpu/m6809/m6809.h"
#include "idle_diag.h"
#include "lang.h"
#include "miniz.h"
#include "shaders.h"

#ifdef _WIN32
#define RC_EXT ".dll"
#else
#define RC_EXT ".so"
#endif

#include <algorithm>
#include <cctype>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <ctime>
#include <fstream>
#include <set>
#include <sstream>
#include <thread>
#include "perf.h"
#ifndef _WIN32
#include <unistd.h>
#endif
#ifdef __EMSCRIPTEN__
#include <emscripten.h>
// browser build: everything lives under /nbajam, an IndexedDB-backed folder mounted by
// web/pre.js before main() runs. FS.syncfs copies the in-memory files back to IndexedDB.
static const char *kWebBase = "/nbajam";
static void persist_fs()
{
	EM_ASM({ if (Module.nbaPersist) Module.nbaPersist(); });
}
#endif

// perf readout (perf_report): counts and times since the last report
static struct
{
	long game = 0, sampled = 0, plain = 0, shown = 0, calls = 0;
	double plain_ms = 0, sampled_ms = 0, busy_ms = 0;
} pf;

// ---------------------------------------------------------------------------
// configuration (nbajam_recomp.ini next to the executable)
// ---------------------------------------------------------------------------
static const char *kActKeys[ACT_COUNT] = { "up", "down", "left", "right", "shoot", "pass", "turbo", "start", "coin" };

void config::reset_keys()
{
	static const SDL_Scancode def[4][ACT_COUNT] = {
		// up down left right / shoot pass turbo / start coin
		{ SDL_SCANCODE_UP, SDL_SCANCODE_DOWN, SDL_SCANCODE_LEFT, SDL_SCANCODE_RIGHT, SDL_SCANCODE_Z, SDL_SCANCODE_X, SDL_SCANCODE_C, SDL_SCANCODE_1, SDL_SCANCODE_5 },
		{ SDL_SCANCODE_W, SDL_SCANCODE_S, SDL_SCANCODE_A, SDL_SCANCODE_D, SDL_SCANCODE_F, SDL_SCANCODE_G, SDL_SCANCODE_V, SDL_SCANCODE_2, SDL_SCANCODE_6 },
		{ SDL_SCANCODE_KP_8, SDL_SCANCODE_KP_2, SDL_SCANCODE_KP_4, SDL_SCANCODE_KP_6, SDL_SCANCODE_KP_0, SDL_SCANCODE_KP_PERIOD, SDL_SCANCODE_KP_ENTER, SDL_SCANCODE_3, SDL_SCANCODE_7 },
		{ SDL_SCANCODE_I, SDL_SCANCODE_K, SDL_SCANCODE_J, SDL_SCANCODE_L, SDL_SCANCODE_H, SDL_SCANCODE_SEMICOLON, SDL_SCANCODE_U, SDL_SCANCODE_4, SDL_SCANCODE_8 },
	};
	std::memcpy(keys, def, sizeof(keys));
}

void config::reset_pad()
{
	// A shoot, B pass, X / RB / RT turbo
	static const int def[ACT_COUNT][2] = {
		{ SDL_CONTROLLER_BUTTON_DPAD_UP, PAD_NONE }, { SDL_CONTROLLER_BUTTON_DPAD_DOWN, PAD_NONE },
		{ SDL_CONTROLLER_BUTTON_DPAD_LEFT, PAD_NONE }, { SDL_CONTROLLER_BUTTON_DPAD_RIGHT, PAD_NONE },
		{ SDL_CONTROLLER_BUTTON_A, PAD_NONE }, { SDL_CONTROLLER_BUTTON_B, PAD_NONE }, { SDL_CONTROLLER_BUTTON_X, PAD_RT },
		{ SDL_CONTROLLER_BUTTON_START, PAD_NONE }, { SDL_CONTROLLER_BUTTON_BACK, PAD_NONE },
	};
	std::memcpy(pad, def, sizeof(pad));
}

const char *action_name(int a)
{
	static const char *es[ACT_COUNT] = { "Arriba", "Abajo", "Izquierda", "Derecha", "Tiro / tapon", "Pase / robo", "Turbo", "Start", "Moneda" };
	static const char *en[ACT_COUNT] = { "Up", "Down", "Left", "Right", "Shoot / block", "Pass / steal", "Turbo", "Start", "Coin" };
	a = std::clamp(a, 0, ACT_COUNT - 1);
	return g_lang_en ? en[a] : es[a];
}

const char *pad_input_name(int p)
{
	switch (p)
	{
		case PAD_NONE: return "-";
		case PAD_LT: return "LT";
		case PAD_RT: return "RT";
		case SDL_CONTROLLER_BUTTON_A: return "A";
		case SDL_CONTROLLER_BUTTON_B: return "B";
		case SDL_CONTROLLER_BUTTON_X: return "X";
		case SDL_CONTROLLER_BUTTON_Y: return "Y";
		case SDL_CONTROLLER_BUTTON_BACK: return "Back";
		case SDL_CONTROLLER_BUTTON_GUIDE: return "Guide";
		case SDL_CONTROLLER_BUTTON_START: return "Start";
		case SDL_CONTROLLER_BUTTON_LEFTSTICK: return "L3";
		case SDL_CONTROLLER_BUTTON_RIGHTSTICK: return "R3";
		case SDL_CONTROLLER_BUTTON_LEFTSHOULDER: return "LB";
		case SDL_CONTROLLER_BUTTON_RIGHTSHOULDER: return "RB";
		case SDL_CONTROLLER_BUTTON_DPAD_UP: return g_lang_en ? "D-pad up" : "Cruceta arriba";
		case SDL_CONTROLLER_BUTTON_DPAD_DOWN: return g_lang_en ? "D-pad down" : "Cruceta abajo";
		case SDL_CONTROLLER_BUTTON_DPAD_LEFT: return g_lang_en ? "D-pad left" : "Cruceta izq.";
		case SDL_CONTROLLER_BUTTON_DPAD_RIGHT: return g_lang_en ? "D-pad right" : "Cruceta der.";
		case SDL_CONTROLLER_BUTTON_MISC1: return "Share";
		case SDL_CONTROLLER_BUTTON_PADDLE1: return "P1";
		case SDL_CONTROLLER_BUTTON_PADDLE2: return "P2";
		case SDL_CONTROLLER_BUTTON_PADDLE3: return "P3";
		case SDL_CONTROLLER_BUTTON_PADDLE4: return "P4";
		case SDL_CONTROLLER_BUTTON_TOUCHPAD: return "Touchpad";
	}
	return "?";
}

static int pad_input_from_name(const std::string &n)
{
	for (int p = -1; p < SDL_CONTROLLER_BUTTON_MAX; p++)
		if (n == pad_input_name(p)) return p;
	if (n == "LT") return PAD_LT;
	if (n == "RT") return PAD_RT;
	int v = atoi(n.c_str());     // numeric form, language independent
	return (v >= 0 && v < SDL_CONTROLLER_BUTTON_MAX) || v == PAD_LT || v == PAD_RT ? v : PAD_NONE;
}

const char *shader_name(int i)
{
	static const char *es[] = { "Nitido (pixel perfect)", "Suavizado", "Scanlines", "CRT", "CRT curvo" };
	static const char *en[] = { "Sharp (pixel perfect)", "Smooth", "Scanlines", "CRT", "Curved CRT" };
	i = std::clamp(i, 0, kNumShaders - 1);
	return g_lang_en ? en[i] : es[i];
}

// version = build date (YYYY.MM.DD), taken from the compiler
std::string app_version()
{
	static const char *months = "JanFebMarAprMayJunJulAugSepOctNovDec";
	const char *d = __DATE__;            // "Mmm dd yyyy"
	int mon = int((strstr(months, std::string(d, 3).c_str()) - months) / 3) + 1;
	int day = atoi(d + 4), year = atoi(d + 7);
	char b[32];
	snprintf(b, sizeof(b), "%04d.%02d.%02d", year, mon, day);
	return b;
}

static std::string trim(std::string s)
{
	size_t a = s.find_first_not_of(" \t\r\n"), b = s.find_last_not_of(" \t\r\n");
	return a == std::string::npos ? std::string() : s.substr(a, b - a + 1);
}

static void save_config(const std::string &path, config &c)
{
	std::ofstream f(path);
	f << "# NBA JAM Recomp - configuration / configuracion (also from the menu: Esc / Back+Start)\n[general]\n"
	     "# language: es = castellano, en = English, auto\nlanguage="
	  << (c.lang == 1 ? "en" : c.lang == 0 ? "es" : "auto")
	  << "\n# extra folder with ROMs (roms/ next to the program is always searched)\nrom_dir=" << c.rom_dir
	  << "\n\n[video]\nscale=" << c.scale << "\nfullscreen=" << c.fullscreen
	  << "\n# shader: 0 nitido, 1 suavizado, 2 scanlines, 3 CRT, 4 CRT curvo\nshader=" << c.shader
	  << "\n# aspect: 0 = 4:3 original, 1 = 16:9, 2 = 16:10, 3 = llenar ventana\naspect=" << c.aspect << "\ninteger_scale=" << c.integer_scale
	  << "\nscanline_strength=" << c.scan_strength << "\n# opengl=0 usa el renderizador SDL basico (sin shaders)\nopengl=" << c.use_opengl
	  << "\n\n[audio]\nvolume=" << c.volume
	  << "\n\n[red]\nport=" << c.net_port << "\ninput_delay=" << c.net_delay << "\nlast_host=" << c.net_host
	  << "\n# vnet relay for rooms (host:port of its UDP listener, e.g. relay.example.org:7777)\nrelay=" << c.net_relay << "\nlast_room=" << c.net_room
	  << "\n\n[dips]\nfree_play=" << c.dips.free_play << "\nfour_players=" << c.dips.four_players
	  << "\n# country: 0 USA, 1 French, 2 German\ncountry=" << c.dips.country << "\nvideo_clips=" << c.dips.video_clips
	  << "\n\n[cheats]\n";
	for (auto &[g, ids] : c.cheats) if (!ids.empty()) f << "cheats_" << g << "=" << ids << "\n";
	f << "\n[pad]\n# shared by every pad: SDL button names (A B X Y LB RB LT RT Back Start L3 R3 Guide...) or numbers\n";
	for (int i = 0; i < ACT_COUNT; i++)
		f << "pad_" << kActKeys[i] << "=" << c.pad[i][0] << "," << c.pad[i][1] << "\n";
	f << "# menu: 0 Back+Start, 1 Guide, 2 L3+R3   shader: 0 none, 1 R3, 2 L3, 3 Back+RB, 4 Back+LB\nhotkey_menu=" << c.hk_menu
	  << "\nhotkey_shader=" << c.hk_shader
	  << "\n\n[pad_layouts]\n# pads set up in the menu (Controls > Pad layout): SDL mappings, one per pad model\n";
	for (auto &[guid, map] : c.pad_layouts) f << "layout=" << map << "\n";
	f << "\n[keys]\n# nombres de tecla SDL (https://wiki.libsdl.org/SDL2/SDL_Scancode)\n";
	for (int p = 0; p < 4; p++)
		for (int i = 0; i < ACT_COUNT; i++)
			f << "p" << (p + 1) << "_" << kActKeys[i] << "=" << SDL_GetScancodeName(c.keys[p][i]) << "\n";
}

static void load_config(const std::string &path, config &c)
{
	std::ifstream f(path);
	if (!f) { save_config(path, c); return; }
	std::string line;
	while (std::getline(f, line))
	{
		line = trim(line);
		if (line.empty() || line[0] == '#' || line[0] == '[') continue;
		auto eq = line.find('=');
		if (eq == std::string::npos) continue;
		std::string k = trim(line.substr(0, eq)), v = trim(line.substr(eq + 1));
		int iv = atoi(v.c_str());
		if (k == "language") c.lang = v == "en" ? 1 : v == "es" ? 0 : -1;
		else if (k == "rom_dir") c.rom_dir = v;
		else if (k == "scale") c.scale = std::clamp(iv, 1, 8);
		else if (k == "fullscreen") c.fullscreen = iv != 0;
		else if (k == "shader") c.shader = std::clamp(iv, 0, kNumShaders - 1);
		else if (k == "aspect") c.aspect = std::clamp(iv, 0, 3);
		else if (k == "integer_scale") c.integer_scale = iv != 0;
		else if (k == "scanline_strength") c.scan_strength = std::clamp(float(atof(v.c_str())), 0.0f, 1.0f);
		else if (k == "opengl") c.use_opengl = iv != 0;
		else if (k == "port") c.net_port = std::clamp(iv, 1024, 65535);
		else if (k == "input_delay") c.net_delay = std::clamp(iv, 1, 10);
		else if (k == "last_host") c.net_host = v;
		else if (k == "relay") c.net_relay = v;
		else if (k == "last_room") c.net_room = v;
		else if (k == "volume") c.volume = std::clamp(float(atof(v.c_str())), 0.0f, 1.0f);
		else if (k == "free_play") c.dips.free_play = iv != 0;
		else if (k == "four_players") c.dips.four_players = iv != 0;
		else if (k == "video_clips") c.dips.video_clips = iv != 0;
		else if (k == "country") c.dips.country = std::clamp(iv, 0, 2);
		else if (k == "hotkey_menu") c.hk_menu = std::clamp(iv, 0, HKM_COUNT - 1);
		else if (k == "hotkey_shader") c.hk_shader = std::clamp(iv, 0, HKS_COUNT - 1);
		else if (k.rfind("cheats_", 0) == 0) c.cheats[k.substr(7)] = v;
		else if (k == "layout") { if (v.size() > 33 && v[32] == ',') c.pad_layouts[v.substr(0, 32)] = v; }
		else if (k.rfind("pad_", 0) == 0)
		{
			for (int i = 0; i < ACT_COUNT; i++)
				if (k.substr(4) == kActKeys[i])
				{
					auto comma = v.find(',');
					c.pad[i][0] = pad_input_from_name(trim(v.substr(0, comma)));
					c.pad[i][1] = comma == std::string::npos ? PAD_NONE : pad_input_from_name(trim(v.substr(comma + 1)));
				}
		}
		else if (k.size() > 3 && k[0] == 'p' && k[2] == '_')
		{
			int p = k[1] - '1';
			if (p < 0 || p > 3) continue;
			for (int i = 0; i < ACT_COUNT; i++)
				if (k.substr(3) == kActKeys[i])
				{
					SDL_Scancode sc = SDL_GetScancodeFromName(v.c_str());
					if (sc != SDL_SCANCODE_UNKNOWN || v.empty()) c.keys[p][i] = sc;
				}
		}
	}
}

// ---------------------------------------------------------------------------
// statically recompiled programs: recomp/<game>.dll (Windows) or .so (Linux), built on the
// user's machine from their own ROMs (build_recomp.sh / RECOMPILAR_RECOMPILE.bat)
// ---------------------------------------------------------------------------
std::string app::rc_path(const game_info &g, const char *ext) const
{
	return path_join(path_join(m_base, "recomp"), std::string(g.id) + ext);
}

void app::attach_recomp(const game_info &g)
{
#ifdef __EMSCRIPTEN__
	(void)g;
	return;                              // browser: no native modules, the interpreter runs everything
#endif
	std::string path = rc_path(g, RC_EXT);
	if (!file_exists(path)) return;
	void *lib = m_rc_libs.count(path) ? m_rc_libs[path] : nullptr;
	if (!lib)
	{
		lib = SDL_LoadObject(path.c_str());
		if (!lib) { std::fprintf(stderr, "recomp: %s\n", SDL_GetError()); message(tr("Modulo recompilado no valido: ", "Invalid recompiled module: ") + std::string(g.id) + RC_EXT, 5000); return; }
		m_rc_libs[path] = lib;
	}
	auto get = reinterpret_cast<rc_get_module_fn>(SDL_LoadFunction(lib, RC_ENTRY_NAME));
	std::string r = get ? m_mach->attach_recomp(get()) : "no entry point";
	std::fprintf(stderr, "recomp %s: %s\n", g.id, r.empty() ? "attached" : r.c_str());
	if (!r.empty())
		message(r == "ROM" ? tr("El modulo recompilado es de otras ROMs: vuelve a generarlo", "The recompiled module was built from other ROMs: build it again")
		                   : tr("Modulo recompilado de otra version del programa: vuelve a generarlo", "Recompiled module from another program version: build it again"), 6000);
}

// program addresses the module did not cover go to recomp/<game>.miss for the next build
void app::save_recomp_misses(const game_info &g)
{
	auto *c = m_mach ? dynamic_cast<tms34010_device *>(m_mach->maincpu()) : nullptr;
	if (!c || !c->recompiled() || c->rc_misses.empty()) return;
	std::string path = rc_path(g, ".miss");
	std::set<u32> all(c->rc_misses.begin(), c->rc_misses.end());
	std::vector<u8> old;
	if (read_whole_file(path, old))
	{
		std::istringstream in(std::string(old.begin(), old.end()));
		std::string line;
		while (std::getline(in, line)) if (!line.empty()) all.insert(u32(std::strtoul(line.c_str(), nullptr, 16)));
	}
	std::string txt;
	char b[16];
	for (u32 a : all) { std::snprintf(b, sizeof b, "%08x\n", a); txt += b; }
	write_whole_file(path, std::vector<u8>(txt.begin(), txt.end()));
}

// ---------------------------------------------------------------------------
void app::refresh_availability()
{
	m_cat = std::make_unique<game_catalog>(m_base, m_cfg.rom_dir);
	m_avail.clear();
	m_why.clear();
	m_has_rc.clear();
	for (const auto &g : game_list())
	{
		std::string why;
		m_avail.push_back(m_cat->available(g, why));
		m_why.push_back(why);
		m_has_rc.push_back(file_exists(rc_path(g, RC_EXT)));
		// a recompiled module only holds the translated code: graphics, sound and the program's
		// data still come from the ROMs (and the module is checked against them)
		if (!m_avail.back() && m_has_rc.back())
			m_why.back() += tr("\nEl modulo REC solo contiene el codigo traducido: los graficos, el sonido y los datos del juego "
			                   "siguen saliendo de las ROMs, asi que tambien hacen falta.",
			                   "\nThe REC module only holds the translated code: the game's graphics, sound and data still "
			                   "come from the ROMs, so they are needed too.");
	}
}

void app::set_language(int lang)
{
	m_cfg.lang = lang;
	if (lang < 0)
	{
		// follow the system language (Spanish -> castellano, anything else -> English)
		g_lang_en = true;
		if (SDL_Locale *loc = SDL_GetPreferredLocales())
		{
			if (loc[0].language && std::string(loc[0].language) == "es") g_lang_en = false;
			SDL_free(loc);
		}
	}
	else g_lang_en = lang == 1;
	if (m_cat) refresh_availability();
}

void app::apply_fullscreen()
{
	SDL_SetWindowFullscreen(m_win, m_cfg.fullscreen ? SDL_WINDOW_FULLSCREEN_DESKTOP : 0);
}

void app::next_shader(int d)
{
	m_cfg.shader = (m_cfg.shader + d + kNumShaders) % kNumShaders;
	message(std::string("Video: ") + shader_name(m_cfg.shader) + (m_gl.ok() ? "" : tr(" (sin OpenGL: aproximado)", " (no OpenGL: approximate)")), 1800);
}

void app::open_window()
{
	int w = 400 * m_cfg.scale, h = 300 * m_cfg.scale;
	Uint32 fs = m_cfg.fullscreen ? SDL_WINDOW_FULLSCREEN_DESKTOP : 0;
	if (m_cfg.use_opengl)
	{
		SDL_GL_SetAttribute(SDL_GL_CONTEXT_MAJOR_VERSION, 2);
		SDL_GL_SetAttribute(SDL_GL_CONTEXT_MINOR_VERSION, 1);
		SDL_GL_SetAttribute(SDL_GL_DOUBLEBUFFER, 1);
		m_win = SDL_CreateWindow("NBA JAM Recomp", SDL_WINDOWPOS_CENTERED, SDL_WINDOWPOS_CENTERED, w, h,
			SDL_WINDOW_RESIZABLE | SDL_WINDOW_OPENGL | SDL_WINDOW_ALLOW_HIGHDPI | fs);
		std::string err;
		if (m_win && m_gl.init(m_win, err)) return;
		if (m_win) SDL_DestroyWindow(m_win);
		m_win = nullptr;
		message(tr("OpenGL no disponible: sin shaders (", "OpenGL not available: no shaders (") + err.substr(0, 60) + ")", 8000);
		SDL_Log("OpenGL: %s", err.c_str());
	}
	m_win = SDL_CreateWindow("NBA JAM Recomp", SDL_WINDOWPOS_CENTERED, SDL_WINDOWPOS_CENTERED, w, h, SDL_WINDOW_RESIZABLE | fs);
	m_ren = SDL_CreateRenderer(m_win, -1, SDL_RENDERER_ACCELERATED);
	if (!m_ren) m_ren = SDL_CreateRenderer(m_win, -1, SDL_RENDERER_SOFTWARE);
}

// the game picture (with the shader) and the menu layer on top; either may be missing
void app::present(const u32 *px, int w, int h, const ui_canvas *ui)
{
	perf::disp_timer pt(perf::d_present);
	if (px) pf.shown++;
	if (m_shot && ui && getenv("NBA_SHOT_UI")) save_screenshot(ui->px.data(), ui->w, ui->h);   // tests: the menu layer
	else if (m_shot && px) save_screenshot(px, w, h);
	else if (m_shot && ui) save_screenshot(ui->px.data(), ui->w, ui->h);
	if (m_gl.ok())
	{
		m_gl.present(px, w, h, m_cfg.shader, m_cfg.integer_scale, m_cfg.scan_strength, aspect_value(),
		             ui ? ui->px.data() : nullptr, ui ? ui->w : 0, ui ? ui->h : 0);
		return;
	}
	int ww, wh;
	SDL_GetRendererOutputSize(m_ren, &ww, &wh);
	SDL_SetRenderDrawColor(m_ren, 0, 0, 0, 255);
	SDL_RenderClear(m_ren);
	if (px)
	{
		bool smooth = m_cfg.shader == 1;
		if (!m_tex || w != m_texw || h != m_texh)
		{
			if (m_tex) SDL_DestroyTexture(m_tex);
			SDL_SetHint(SDL_HINT_RENDER_SCALE_QUALITY, smooth ? "1" : "0");
			m_tex = SDL_CreateTexture(m_ren, SDL_PIXELFORMAT_ARGB8888, SDL_TEXTUREACCESS_STREAMING, w, h);
			m_texw = w; m_texh = h;
		}
		SDL_UpdateTexture(m_tex, nullptr, px, w * 4);
		SDL_Rect dst;
		output_rect(ww, wh, w, h, m_cfg.integer_scale, aspect_value(), dst.x, dst.y, dst.w, dst.h);
		SDL_RenderCopy(m_ren, m_tex, nullptr, &dst);
		if (m_cfg.shader >= 2 && dst.h >= h * 2)
		{
			SDL_SetRenderDrawBlendMode(m_ren, SDL_BLENDMODE_BLEND);
			SDL_SetRenderDrawColor(m_ren, 0, 0, 0, Uint8(140 * m_cfg.scan_strength));
			for (int y = 0; y < h; y++)
			{
				int yy = dst.y + (y * dst.h) / h + (dst.h / h) - 1;
				SDL_RenderDrawLine(m_ren, dst.x, yy, dst.x + dst.w, yy);
			}
		}
	}
	if (ui)
	{
		if (!m_uitex || ui->w != m_uiw || ui->h != m_uih)
		{
			if (m_uitex) SDL_DestroyTexture(m_uitex);
			SDL_SetHint(SDL_HINT_RENDER_SCALE_QUALITY, "1");
			m_uitex = SDL_CreateTexture(m_ren, SDL_PIXELFORMAT_ARGB8888, SDL_TEXTUREACCESS_STREAMING, ui->w, ui->h);
			// premultiplied alpha
			SDL_SetTextureBlendMode(m_uitex, SDL_ComposeCustomBlendMode(SDL_BLENDFACTOR_ONE, SDL_BLENDFACTOR_ONE_MINUS_SRC_ALPHA, SDL_BLENDOPERATION_ADD,
			                                                            SDL_BLENDFACTOR_ONE, SDL_BLENDFACTOR_ONE_MINUS_SRC_ALPHA, SDL_BLENDOPERATION_ADD));
			m_uiw = ui->w; m_uih = ui->h;
		}
		SDL_UpdateTexture(m_uitex, nullptr, ui->px.data(), ui->w * 4);
		SDL_RenderCopy(m_ren, m_uitex, nullptr, nullptr);
	}
	SDL_RenderPresent(m_ren);
}

void app::save_screenshot(const u32 *px, int w, int h)
{
	m_shot = false;
	std::vector<u8> rgb(size_t(w) * h * 3);
	for (size_t i = 0; i < size_t(w) * h; i++)
	{
		rgb[i * 3] = u8(px[i] >> 16); rgb[i * 3 + 1] = u8(px[i] >> 8); rgb[i * 3 + 2] = u8(px[i]);
	}
	size_t len = 0;
	void *png = tdefl_write_image_to_png_file_in_memory(rgb.data(), w, h, 3, &len);
	if (!png) { message(tr("No se pudo crear la captura", "Could not create the screenshot"), 3000); return; }
	std::time_t t = std::time(nullptr);
	char stamp[32];
	std::strftime(stamp, sizeof(stamp), "%Y%m%d_%H%M%S", std::localtime(&t));
	std::string name = std::string(m_cur_game >= 0 ? game_list()[size_t(m_cur_game)].id : "menu") + "_" + stamp;
	std::string dir = path_join(m_base, "screenshots"), path;
	for (int n = 0; n < 100; n++)
	{
		path = path_join(dir, name + (n ? "_" + std::to_string(n) : std::string()) + ".png");
		if (!file_exists(path)) break;
	}
	bool ok = write_whole_file(path, std::vector<u8>(static_cast<u8 *>(png), static_cast<u8 *>(png) + len));
	mz_free(png);
	message(ok ? std::string(tr("Captura guardada: screenshots/", "Screenshot saved: screenshots/")) + path.substr(dir.size() + 1)
	           : std::string(tr("No se pudo guardar ", "Could not save ")) + path, 3000);
}

// ---------------------------------------------------------------------------
// input
// ---------------------------------------------------------------------------
bool app::pad_input_down(SDL_GameController *c, int p) const
{
	if (p == PAD_NONE) return false;
	if (p == PAD_LT) return SDL_GameControllerGetAxis(c, SDL_CONTROLLER_AXIS_TRIGGERLEFT) > 12000;
	if (p == PAD_RT) return SDL_GameControllerGetAxis(c, SDL_CONTROLLER_AXIS_TRIGGERRIGHT) > 12000;
	return SDL_GameControllerGetButton(c, SDL_GameControllerButton(p)) != 0;
}

#ifdef __EMSCRIPTEN__
// for the page's pad list: the pad of each player, one name per line ("" = none)
EM_JS(void, js_pad_slots, (const char *names), { Module.nbaPadSlots = UTF8ToString(names).split('\n'); });
#endif

std::string app::pad_name(int slot) const
{
	SDL_GameController *c = m_pads[std::clamp(slot, 0, 3)];
	if (!c) return {};
	const char *n = SDL_JoystickName(SDL_GameControllerGetJoystick(c));   // the device, not the mapping's name
	std::string s = n && *n ? n : "?";
	for (char &ch : s) if (ch == '\n' || ch == '\r') ch = ' ';
	return s;
}

// Chrome: "DualSense Wireless Controller (STANDARD GAMEPAD Vendor: 054c Product: 0ce6)";
// Firefox: "054c-0ce6-DualSense Wireless Controller"
std::string app::pad_label(int slot) const
{
	std::string s = pad_name(slot);
	size_t k = s.find(" (");
	if (k != std::string::npos && k > 0 && (s.find("STANDARD GAMEPAD", k) != std::string::npos || s.find("Vendor:", k) != std::string::npos))
		s.erase(k);
	auto hex4 = [&](size_t at) { if (s.size() < at + 5 || s[at + 4] != '-') return false; for (size_t i = at; i < at + 4; i++) if (!isxdigit((unsigned char)s[i])) return false; return true; };
	if (s.size() > 10 && hex4(0) && hex4(5)) s.erase(0, 10);
	return s;
}

void app::pad_slots_changed()
{
	for (int i = 0; i < 4; i++)
		if (m_pads[i]) SDL_GameControllerSetPlayerIndex(m_pads[i], i);   // player LEDs, where the pad has them
#ifdef __EMSCRIPTEN__
	std::string names;
	for (int i = 0; i < 4; i++) names += (i ? "\n" : "") + pad_name(i);
	js_pad_slots(names.c_str());
#endif
}

// a new pad takes the player it had before it was unplugged (same model, this session) when that
// one is free, else the first free player; it keeps it until it is disconnected or moved
void app::pad_added(int device_index)
{
	SDL_JoystickID id = SDL_JoystickGetDeviceInstanceID(device_index);
	for (auto *c : m_pads)
		if (c && SDL_JoystickInstanceID(SDL_GameControllerGetJoystick(c)) == id) return;   // already open
	if (pad_count() == 4) return;         // 4 pads already: this one waits for a free slot
	SDL_GameController *c = SDL_GameControllerOpen(device_index);
	if (!c) return;
	int slot = -1;
	std::string guid = pad_guid(c);
	for (size_t k = m_pad_return.size(); k-- > 0 && slot < 0;)
		if (m_pad_return[k].first == guid && !m_pads[m_pad_return[k].second])
		{
			slot = m_pad_return[k].second;
			m_pad_return.erase(m_pad_return.begin() + std::ptrdiff_t(k));
		}
	for (int i = 0; i < 4 && slot < 0; i++) if (!m_pads[i]) slot = i;
	m_pads[slot] = c;
	pad_slots_changed();
	std::string who = tr("Mando conectado: jugador ", "Pad connected: player ") + std::to_string(slot + 1) + "  (" + pad_label(slot) + ")";
	// browser: a pad the browser has no layout for gets SDL's standard one, probably wrong
	if (pad_browser_mapping(c) == 0 && !m_cfg.pad_layouts.count(guid))
		message(who + tr(".\nEl navegador no conoce los botones de este mando: configuralos en Menu > Controles > Distribucion del mando.",
		                 ".\nThe browser does not know this pad's buttons: set them up in Menu > Controls > Pad layout."), 8000);
	else
		message(who + tr(".  Otro jugador: Menu > Controles.", ".  Another player: Menu > Controls."), 3500);
}

void app::pad_removed(SDL_JoystickID id)
{
	for (int i = 0; i < 4; i++)
		if (m_pads[i] && SDL_JoystickInstanceID(SDL_GameControllerGetJoystick(m_pads[i])) == id)
		{
			m_pad_return.emplace_back(pad_guid(m_pads[i]), i);
			if (m_pad_return.size() > 8) m_pad_return.erase(m_pad_return.begin());
			SDL_GameControllerClose(m_pads[i]);
			m_pads[i] = nullptr;
			if (m_assign_slot >= 0) m_assign_slot = -1;
			message(tr("Mando desconectado: jugador ", "Pad disconnected: player ") + std::to_string(i + 1), 3000);
			// a pad that found no free slot takes this one
			for (int d = 0; d < SDL_NumJoysticks(); d++)
				if (SDL_IsGameController(d)) pad_added(d);
			pad_slots_changed();
			return;
		}
}

void app::pad_swap(int a, int b)
{
	a = std::clamp(a, 0, 3); b = std::clamp(b, 0, 3);
	if (a == b || (!m_pads[a] && !m_pads[b])) return;
	std::swap(m_pads[a], m_pads[b]);
	pad_slots_changed();
	// a short buzz on each pad that moved, so the players can tell which pad is theirs now
	for (int s : { a, b })
		if (m_pads[s]) SDL_GameControllerRumble(m_pads[s], 0x5000, 0x9000, 180);
	std::string m;
	for (int s : { a, b })
		if (m_pads[s]) m += (m.empty() ? "" : "   ") + std::string(tr("J", "P")) + std::to_string(s + 1) + ": " + pad_label(s);
	message(m, 2500);
}

void app::pad_assign_press(SDL_GameController *c)
{
	int slot = m_assign_slot;
	m_assign_slot = -1;
	for (int i = 0; i < 4; i++)
		if (m_pads[i] == c)
		{
			if (i == slot) { SDL_GameControllerRumble(c, 0x5000, 0x9000, 180); message(std::string(tr("Ya es el mando del jugador ", "Already the pad of player ")) + std::to_string(slot + 1), 2000); }
			else pad_swap(i, slot);
			return;
		}
}

void app::poll_events()
{
	SDL_Event e;
	bool in_game = m_screen == screen::game && !m_menu_open;
	while (SDL_PollEvent(&e))
	{
		if (ui_layout() && layout_event(e)) continue;      // pad layout setup takes the raw input
		switch (e.type)
		{
			case SDL_QUIT: m_quit = true; break;
			case SDL_CONTROLLERDEVICEADDED: pad_added(e.cdevice.which); break;
			case SDL_CONTROLLERDEVICEREMOVED: pad_removed(e.cdevice.which); break;
			case SDL_CONTROLLERAXISMOTION:
				if (ui_capturing() && e.caxis.value > 20000)
				{
					if (e.caxis.axis == SDL_CONTROLLER_AXIS_TRIGGERLEFT) ui_capture_pad(PAD_LT);
					if (e.caxis.axis == SDL_CONTROLLER_AXIS_TRIGGERRIGHT) ui_capture_pad(PAD_RT);
				}
				break;
			case SDL_CONTROLLERBUTTONDOWN:
			{
				int b = e.cbutton.button;
				SDL_GameController *gc = SDL_GameControllerFromInstanceID(e.cbutton.which);
				auto held = [&](SDL_GameControllerButton x) { return gc && SDL_GameControllerGetButton(gc, x); };
				if (ui_assigning()) { if (gc) pad_assign_press(gc); break; }
				if (ui_capturing()) { ui_capture_pad(b); break; }
				// shortcuts (also while playing)
				bool menu_combo = (m_cfg.hk_menu == HKM_BACK_START && (b == SDL_CONTROLLER_BUTTON_START || b == SDL_CONTROLLER_BUTTON_BACK) &&
				                   held(SDL_CONTROLLER_BUTTON_START) && held(SDL_CONTROLLER_BUTTON_BACK)) ||
				                  (m_cfg.hk_menu == HKM_GUIDE && b == SDL_CONTROLLER_BUTTON_GUIDE) ||
				                  (m_cfg.hk_menu == HKM_L3_R3 && (b == SDL_CONTROLLER_BUTTON_LEFTSTICK || b == SDL_CONTROLLER_BUTTON_RIGHTSTICK) &&
				                   held(SDL_CONTROLLER_BUTTON_LEFTSTICK) && held(SDL_CONTROLLER_BUTTON_RIGHTSTICK));
				bool shader_combo = (m_cfg.hk_shader == HKS_R3 && b == SDL_CONTROLLER_BUTTON_RIGHTSTICK && !held(SDL_CONTROLLER_BUTTON_LEFTSTICK)) ||
				                    (m_cfg.hk_shader == HKS_L3 && b == SDL_CONTROLLER_BUTTON_LEFTSTICK && !held(SDL_CONTROLLER_BUTTON_RIGHTSTICK)) ||
				                    (m_cfg.hk_shader == HKS_BACK_RB && b == SDL_CONTROLLER_BUTTON_RIGHTSHOULDER && held(SDL_CONTROLLER_BUTTON_BACK)) ||
				                    (m_cfg.hk_shader == HKS_BACK_LB && b == SDL_CONTROLLER_BUTTON_LEFTSHOULDER && held(SDL_CONTROLLER_BUTTON_BACK));
				if (in_game)
				{
					if (menu_combo) open_pause_menu();
					else if (shader_combo) next_shader(1);
					break;
				}
				if (menu_combo && m_screen == screen::game) { close_menu(); break; }
				if (shader_combo && m_screen == screen::game) { next_shader(1); break; }
				// menu navigation
				switch (b)
				{
					case SDL_CONTROLLER_BUTTON_DPAD_UP: ui_key(UK_UP); break;
					case SDL_CONTROLLER_BUTTON_DPAD_DOWN: ui_key(UK_DOWN); break;
					case SDL_CONTROLLER_BUTTON_DPAD_LEFT: ui_key(UK_LEFT); break;
					case SDL_CONTROLLER_BUTTON_DPAD_RIGHT: ui_key(UK_RIGHT); break;
					case SDL_CONTROLLER_BUTTON_A: ui_key(UK_OK); break;
					case SDL_CONTROLLER_BUTTON_START: if (!held(SDL_CONTROLLER_BUTTON_BACK)) ui_key(UK_OK); break;
					case SDL_CONTROLLER_BUTTON_B: case SDL_CONTROLLER_BUTTON_GUIDE: ui_key(UK_BACK); break;
					case SDL_CONTROLLER_BUTTON_LEFTSHOULDER: ui_key(UK_PREV); break;
					case SDL_CONTROLLER_BUTTON_RIGHTSHOULDER: ui_key(UK_NEXT); break;
					case SDL_CONTROLLER_BUTTON_Y: ui_key(UK_NET); break;
				}
				break;
			}
			case SDL_TEXTINPUT:
				if (ui_editing())
					for (const char *c = e.text.text; *c; c++)
						if (m_edit.size() < 200 && (unsigned char)*c >= 32) m_edit += *c;
				break;
			case SDL_KEYDOWN:
			{
				SDL_Keycode k = e.key.keysym.sym;
				bool alt = (e.key.keysym.mod & KMOD_ALT) != 0;
				if (ui_assigning()) { if (k == SDLK_ESCAPE || k == SDLK_BACKSPACE) m_assign_slot = -1; break; }
				if (ui_capturing()) { if (!e.key.repeat) ui_capture_key(e.key.keysym.scancode); break; }
				if (ui_editing())
				{
					if (k == SDLK_BACKSPACE && !m_edit.empty())
					{
						m_edit.pop_back();
						while (!m_edit.empty() && (static_cast<unsigned char>(m_edit.back()) & 0xc0) == 0x80) m_edit.pop_back();
					}
					if (k == SDLK_v && (e.key.keysym.mod & KMOD_CTRL))
						if (char *t = SDL_GetClipboardText()) { for (char *c = t; *c && m_edit.size() < 200; c++) if (*c != '\n' && *c != '\r') m_edit += *c; SDL_free(t); }
					if (k == SDLK_RETURN || k == SDLK_KP_ENTER) ui_key(UK_OK);
					if (k == SDLK_ESCAPE) ui_key(UK_BACK);
					break;
				}
				if (k == SDLK_F11 || (k == SDLK_RETURN && alt)) { m_cfg.fullscreen = !m_cfg.fullscreen; apply_fullscreen(); break; }
				if (k == SDLK_F12 || k == SDLK_PRINTSCREEN) { m_shot = true; break; }
				if (k == SDLK_F4) { next_shader((e.key.keysym.mod & KMOD_SHIFT) ? -1 : 1); break; }
				if (k == SDLK_F5) { m_cfg.integer_scale = !m_cfg.integer_scale; message(m_cfg.integer_scale ? tr("Escalado entero: SI", "Integer scaling: ON") : tr("Escalado entero: NO", "Integer scaling: OFF")); break; }
				if (k == SDLK_F7) { m_cfg.aspect = (m_cfg.aspect + 1) % 4; message(tr("Aspecto cambiado (menu > Video)", "Aspect changed (menu > Video)"), 1500); break; }
				if (k == SDLK_MINUS || k == SDLK_KP_MINUS) { m_cfg.volume = std::max(0.0f, m_cfg.volume - 0.1f); message(tr("Volumen ", "Volume ") + std::to_string(int(m_cfg.volume * 100 + 0.5f)) + "%", 1200); break; }
				if (k == SDLK_EQUALS || k == SDLK_PLUS || k == SDLK_KP_PLUS) { m_cfg.volume = std::min(1.0f, m_cfg.volume + 0.1f); message(tr("Volumen ", "Volume ") + std::to_string(int(m_cfg.volume * 100 + 0.5f)) + "%", 1200); break; }
				if (in_game)
				{
					if (k == SDLK_ESCAPE || k == SDLK_F1 || k == SDLK_p || k == SDLK_PAUSE) open_pause_menu();
					if (m_mach && !m_net_game)
					{
						if (k == SDLK_F2) { m_test = !m_test; message(m_test ? tr("Interruptor TEST: ON (menu de servicio)", "TEST switch: ON (service menu)") : tr("Interruptor TEST: OFF", "TEST switch: OFF"), 2000); }
						if (k == SDLK_F3) { m_mach->reset(); message("Reset", 1500); }
					}
					break;
				}
				if (k == SDLK_F1 && m_screen == screen::game) { close_menu(); break; }
				switch (k)
				{
					case SDLK_UP: ui_key(UK_UP); break;
					case SDLK_DOWN: ui_key(UK_DOWN); break;
					case SDLK_LEFT: ui_key(UK_LEFT); break;
					case SDLK_RIGHT: ui_key(UK_RIGHT); break;
					case SDLK_RETURN: case SDLK_KP_ENTER: case SDLK_SPACE: ui_key(UK_OK); break;
					case SDLK_ESCAPE: case SDLK_BACKSPACE: ui_key(UK_BACK); break;
					case SDLK_TAB: ui_key((e.key.keysym.mod & KMOD_SHIFT) ? UK_PREV : UK_NEXT); break;
					case SDLK_PAGEUP: case SDLK_q: ui_key(UK_PREV); break;
					case SDLK_PAGEDOWN: case SDLK_e: ui_key(UK_NEXT); break;
					case SDLK_n: ui_key(UK_NET); break;
				}
				break;
			}
		}
	}
	layout_tick();
	// menus: the left stick moves like the d-pad, with repeat
	if (!in_game && !ui_capturing() && !ui_assigning() && !ui_layout())
	{
		int dir = -1;
		for (auto *c : m_pads)
		{
			if (!c) continue;
			int ax = SDL_GameControllerGetAxis(c, SDL_CONTROLLER_AXIS_LEFTX), ay = SDL_GameControllerGetAxis(c, SDL_CONTROLLER_AXIS_LEFTY);
			if (ay < -20000) dir = UK_UP;
			else if (ay > 20000) dir = UK_DOWN;
			else if (ax < -20000) dir = UK_LEFT;
			else if (ax > 20000) dir = UK_RIGHT;
		}
		u32 now = SDL_GetTicks();
		if (dir < 0) m_stick_dir = -1;
		else if (m_stick_dir == -2) {}       // after the pad layout setup: wait until the stick is centred
		else if (dir != m_stick_dir) { m_stick_dir = dir; m_stick_next = now + 380; ui_key(dir); }
		else if (now >= m_stick_next) { m_stick_next = now + 110; ui_key(dir); }
	}
}

cabinet_inputs app::gather_inputs()
{
	cabinet_inputs in{};
	if (m_menu_open) return in;          // the menu has the controls
	const Uint8 *ks = SDL_GetKeyboardState(nullptr);
	for (int p = 0; p < 4; p++)
	{
		bool v[ACT_COUNT] = {};
		for (int a = 0; a < ACT_COUNT; a++) v[a] = m_cfg.keys[p][a] != SDL_SCANCODE_UNKNOWN && ks[m_cfg.keys[p][a]];
		if (SDL_GameController *c = m_pads[p])
		{
			for (int a = 0; a < ACT_COUNT; a++) v[a] = v[a] || pad_input_down(c, m_cfg.pad[a][0]) || pad_input_down(c, m_cfg.pad[a][1]);
			int ax = SDL_GameControllerGetAxis(c, SDL_CONTROLLER_AXIS_LEFTX), ay = SDL_GameControllerGetAxis(c, SDL_CONTROLLER_AXIS_LEFTY);
			v[ACT_UP] |= ay < -12000; v[ACT_DOWN] |= ay > 12000; v[ACT_LEFT] |= ax < -12000; v[ACT_RIGHT] |= ax > 12000;
			// the menu shortcut is not a coin + start
			if (m_cfg.hk_menu == HKM_BACK_START && SDL_GameControllerGetButton(c, SDL_CONTROLLER_BUTTON_BACK) && SDL_GameControllerGetButton(c, SDL_CONTROLLER_BUTTON_START))
				v[ACT_START] = v[ACT_COIN] = false;
		}
		auto &q = in.p[p];
		q.up = v[ACT_UP]; q.down = v[ACT_DOWN]; q.left = v[ACT_LEFT]; q.right = v[ACT_RIGHT];
		q.shoot = v[ACT_SHOOT]; q.pass = v[ACT_PASS]; q.turbo = v[ACT_TURBO];
		q.start = v[ACT_START]; q.coin = v[ACT_COIN];
	}
	in.test = m_test;
	in.service = ks[SDL_SCANCODE_9] != 0;
	return in;
}

// ---------------------------------------------------------------------------
// games
// ---------------------------------------------------------------------------
bool app::start_game(int index, bool net_client)
{
	const game_info &g = game_list()[size_t(index)];
	std::string err;
	SDL_SetWindowTitle(m_win, (std::string(tr("NBA JAM Recomp - cargando ", "NBA JAM Recomp - loading ")) + g.title + "...").c_str());
	m_mach = m_cat->create(g, err);
	if (!m_mach)
	{
		message("Error: " + err, 5000);
		SDL_SetWindowTitle(m_win, "NBA JAM Recomp");
		return false;
	}
	m_version = m_cat->version_label(g);
	if (!net_client)
	{
		std::vector<u8> nv;
		if (read_whole_file(nv_path(g), nv)) m_mach->set_nvram(nv);
		m_mach->set_dips(m_cfg.dips);
	}
	m_mach->reset();
	attach_recomp(g);
	m_cur_game = index;
	m_test = false;
	m_menu_open = false;
	m_screen = screen::game;
	m_next_frame = 0;
	SDL_SetWindowTitle(m_win, (std::string("NBA JAM Recomp - ") + g.title + (m_net_game ? tr("   [EN RED]", "   [ONLINE]") : "")).c_str());
	audio_clear();
	if (!m_net_game)
		message(!pad_count() ? tr("Esc: menu (controles, video, trucos)", "Esc: menu (controls, video, cheats)")
		                       : tr("Esc o Back+Start: menu (controles, video, trucos)", "Esc or Back+Start: menu (controls, video, cheats)"), 3500);
	return true;
}

void app::stop_game()
{
	// a netplay client never overwrites its own NVRAM with the host's
	bool save = !(m_net_game && m_net.role() == netplay::mode::client);
	if (m_mach && m_cur_game >= 0 && save)
		write_whole_file(nv_path(game_list()[size_t(m_cur_game)]), m_mach->nvram());
	if (m_mach && m_cur_game >= 0) save_recomp_misses(game_list()[size_t(m_cur_game)]);
	m_mach.reset();
	m_cur_game = -1;
	m_menu_open = false;
	if (m_net_game)
	{
		std::string err = m_net.error();
		m_net.stop();
		m_net_game = false;
		if (!err.empty()) message(tr("Red: ", "Network: ") + err, 6000);
	}
	m_screen = screen::launcher;
	audio_clear();
	SDL_SetWindowTitle(m_win, "NBA JAM Recomp");
	save_config(m_cfgpath, m_cfg);
#ifdef __EMSCRIPTEN__
	persist_fs();
#endif
}

// browser hooks (web/pre.js): new ROMs uploaded, or the page is being hidden / closed
void app::web_rescan()
{
	refresh_availability();
	int found = 0;
	for (bool a : m_avail) found += a;
	message(tr("ROMs: ", "ROMs: ") + std::to_string(found) + " / " + std::to_string(m_avail.size()) + tr(" juegos disponibles", " games available"), 3000);
}

void app::web_join(const std::string &code)
{
	if (m_net_game || m_net.active()) return;
	if (m_screen == screen::game && m_mach) stop_game();
	m_menu_open = false;
	m_screen = screen::net;
	m_net_row = 0;
	net_join_room(code);
}

void app::web_flush()
{
	bool save = !(m_net_game && m_net.role() == netplay::mode::client);
	if (m_mach && m_cur_game >= 0 && save)
		write_whole_file(nv_path(game_list()[size_t(m_cur_game)]), m_mach->nvram());
	save_config(m_cfgpath, m_cfg);
#ifdef __EMSCRIPTEN__
	persist_fs();
#endif
}

// ---------------------------------------------------------------------------
// online play: how to reach the others (vnet)
// ---------------------------------------------------------------------------
#ifdef __EMSCRIPTEN__
// the page's relay (web/pre.js: ?relay=, web/config.js or the page's own host): which = 0 the
// WebSocket URL, 1 the WebTransport URL, 2 a development certificate's SHA-256
EM_JS(char *, js_relay, (int which), {
	var r = Module.nbaRelayConfig ? Module.nbaRelayConfig() : {};
	var v = (which == 0 ? r.relay : which == 1 ? r.relayWt : r.certHash) || "";
	return stringToNewUTF8(v);
});
EM_JS(void, js_net_room, (const char *code), { if (Module.nbaNetRoom) Module.nbaNetRoom(UTF8ToString(code)); });
EM_JS_DEPS(nbarc_net, "$stringToNewUTF8,$UTF8ToString");
static std::string js_relay_str(int which) { char *p = js_relay(which); std::string s = p ? p : ""; free(p); return s; }
extern "C" void nbarc_web_wake(void *);   // web_hidden.cpp
extern "C" void nbarc_net_join();
void web_hidden_init();
#endif

bool app::relay_configured()
{
#ifdef __EMSCRIPTEN__
	return !js_relay_str(0).empty();
#else
	return !m_cfg.net_relay.empty();
#endif
}

net_endpoint app::make_endpoint(bool relay, const std::string &room)
{
	net_endpoint e;
	if (const char *imp = getenv("NBA_NET_IMPAIR")) e.impair = imp;   // tests: "lat=40,loss=5,seed=1"
	if (!relay)
	{
		e.kind = net_endpoint::use_direct;
		e.port = u16(m_cfg.net_port);
		return e;
	}
	e.kind = net_endpoint::use_relay;
	e.room = room;
#ifdef __EMSCRIPTEN__
	e.relay = js_relay_str(0);
	e.relay_wt = js_relay_str(1);
	e.relay_cert = js_relay_str(2);
	e.wake = nbarc_web_wake;
#else
	e.relay = m_cfg.net_relay;
#endif
	return e;
}

void app::net_host_room()
{
	std::string err;
	m_room_announced.clear();
	if (!relay_configured()) message(tr("Red: no hay relay configurado (relay= en nbajam_recomp.ini, [red])", "Network: no relay is configured (relay= in nbajam_recomp.ini, [red])"), 7000);
	else if (!m_net.host(make_endpoint(true), err)) message(tr("Red: ", "Network: ") + err, 6000);
}

void app::net_join_room(const std::string &code_in)
{
	std::string code;
	for (char ch : code_in) if (isalnum((unsigned char)ch)) code += char(toupper((unsigned char)ch));
	std::string err;
	m_cfg.net_room = code;
	if (!relay_configured()) message(tr("Red: no hay relay configurado (relay= en nbajam_recomp.ini, [red])", "Network: no relay is configured (relay= in nbajam_recomp.ini, [red])"), 7000);
	else if (!m_net.join(make_endpoint(true, code), "", err)) message(tr("Red: ", "Network: ") + err, 6000);
}

// netplay lobby: the host starts the game, the client follows
void app::net_lobby_step()
{
	m_net.poll();
	if (!m_net.active())
	{
		if (m_net_was_active && !m_net.error().empty()) message(tr("Red: ", "Network: ") + m_net.error(), 7000);
		m_net_was_active = false;
		return;
	}
	m_net_was_active = true;
	if (std::string code = m_net.room_code(); !code.empty() && code != m_room_announced && m_net.role() == netplay::mode::host)
	{
		m_room_announced = code;
		SDL_Log("net: room %s (%s)", code.c_str(), m_net.transport().c_str());
#ifdef __EMSCRIPTEN__
		js_net_room(code.c_str());
#endif
	}
	bool host = m_net.role() == netplay::mode::host;
	if (host || !m_net.start_received()) return;
	int idx = -1;
	for (size_t i = 0; i < game_list().size(); i++) if (m_net.start_game_id() == game_list()[i].id) idx = int(i);
	std::string why;
	if (idx < 0) why = tr("juego desconocido: ", "unknown game: ") + m_net.start_game_id();
	else if (!m_avail[size_t(idx)]) why = std::string(tr("no tienes ", "you don't have ")) + game_list()[size_t(idx)].title;
	if (why.empty())
	{
		m_net_game = true;
		if (!start_game(idx, true)) why = tr("no se pudo cargar el juego", "the game could not be loaded");
		else if (m_mach->fingerprint() != m_net.start_fingerprint()) why = tr("tus ROMs no coinciden con las del anfitrion", "your ROMs are not the same as the host's");
	}
	if (!why.empty())
	{
		m_net.client_ready(false, why);
		m_net.poll();
		m_mach.reset();
		m_net_game = false;
		m_net.stop(why.c_str());
		message(tr("Red: ", "Network: ") + why, 6000);
		m_screen = screen::net;
		return;
	}
	m_mach->set_nvram(m_net.start_nvram());
	m_mach->set_dips(m_net.start_dips());
	m_mach->reset();
	m_net.client_ready(true, "");
}

// ---------------------------------------------------------------------------
// performance report (?perf=1 in the browser, NBA_PERF=1 natively), every 2 s: the emulated
// frame rate, what one emulated frame costs and its parts (timed on one frame in eight, less the
// clock reads, scaled to the untimed frames' average), the share of idle loops the CPUs skipped,
// the display frame's parts and the time outside the program ("browser")
// ---------------------------------------------------------------------------
static void perf_report(arcade_machine *m, double hz)
{
	static double t0 = 0;
	static u64 idle0[4] = {};
	double t = perf::now();
	u64 idle[4] = {};
	if (m) m->idle_cycles(idle[0], idle[1], idle[2], idle[3]);
	if (t0 == 0 || t - t0 < 2000)
	{
		if (t0 == 0) { t0 = t; std::copy(idle, idle + 4, idle0); }
		return;
	}
	double span = t - t0;
	// what timing a part costs, measured here: the timed frames' extra time over the untimed ones,
	// per part change (a clock read at startup is no guide: a WebView's clock gets faster once warm)
	long changes = 0;
	for (int p = perf::other; p <= perf::copy; p++) changes += perf::intervals[p];
	double cost = perf::clock_cost;
	if (pf.sampled && pf.plain && changes)
		cost = std::max(0.0, pf.sampled_ms / pf.sampled - pf.plain_ms / pf.plain) / (double(changes) / pf.sampled);
	double part[perf::count] = {}, sampled = 0;
	for (int p = perf::other; p <= perf::copy; p++)
	{
		part[p] = std::max(0.0, perf::acc[p] - perf::intervals[p] * cost);
		sampled += part[p];
	}
	double frame_ms = pf.plain ? pf.plain_ms / pf.plain : pf.sampled ? sampled / pf.sampled : 0;
	auto ms = [&](int p) { return sampled > 0 ? part[p] / sampled * frame_ms : 0.0; };
	auto dms = [&](int p) { return perf::disp_n[p] ? std::max(0.0, perf::disp[p] / perf::disp_n[p] - perf::clock_cost) : 0.0; };
	double timed_ms = pf.sampled ? pf.sampled_ms / pf.sampled : 0;
	auto skip = [&](int i) { u64 tot = idle[i + 1] - idle0[i + 1]; return tot ? int(100.0 * double(idle[i] - idle0[i]) / double(tot) + 0.5) : 0; };
	std::string loops = m ? m->idle_loops(idle[1] - idle0[1], idle[3] - idle0[3]) : std::string();
	char line[1536];
	snprintf(line, sizeof line,
	         "perf: game %.1f/%.1f fps, %d drawn, display %.0f Hz"
	         " | game frame %.1f ms of %.1f: main cpu %.1f, sound cpu %.1f, blitter %.1f, scanlines %.1f, sound %.1f, copy %.1f, other %.1f"
	         " | idle loops skipped: main cpu %d%%, sound cpu %d%%"
	         " | display frame: draw %.1f ms, menus %.1f, input %.1f"
	         " | browser %d%% (timing: %.1f us a change, %.0f changes, timed frame %.1f ms)%s%s",
	         pf.game * 1000.0 / span, hz, int(pf.shown * 1000.0 / span + 0.5), pf.calls * 1000.0 / span,
	         frame_ms, 1000.0 / hz, ms(perf::cpu0), ms(perf::cpu1), ms(perf::blit), ms(perf::lines), ms(perf::synth), ms(perf::copy), ms(perf::other),
	         skip(0), skip(2),
	         dms(perf::d_present), dms(perf::d_ui), dms(perf::d_events),
	         std::max(0, int(100 - pf.busy_ms * 100 / span + 0.5)), cost * 1000, pf.sampled ? double(changes) / pf.sampled : 0.0, timed_ms,
	         loops.empty() ? "" : " | ", loops.c_str());
	SDL_Log("%s", line);
#ifdef __EMSCRIPTEN__
	EM_ASM({ if (Module.nbaPerf) Module.nbaPerf(UTF8ToString($0)); }, line);
#endif
	t0 = t;
	std::copy(idle, idle + 4, idle0);
	pf = {};
	std::fill(std::begin(perf::acc), std::end(perf::acc), 0.0);
	std::fill(std::begin(perf::intervals), std::end(perf::intervals), 0L);
	std::fill(std::begin(perf::disp), std::end(perf::disp), 0.0);
	std::fill(std::begin(perf::disp_n), std::end(perf::disp_n), 0L);
}

// one emulated frame; with the readout on, its parts are timed on one frame in eight
static void perf_run_frame(arcade_machine &m)
{
	if (!perf::on) { m.run_frame(); return; }
	if (pf.game++ % 8 == 0)
	{
		double t = perf::now();
		perf::cur = perf::other;
		perf::last = t;
		perf::active = true;
		m.run_frame();
		perf::enter(perf::other);
		perf::active = false;
		pf.sampled_ms += perf::now() - t;
		pf.sampled++;
	}
	else
	{
		double t = perf::now();
		m.run_frame();
		pf.plain_ms += perf::now() - t;
		pf.plain++;
	}
}

// runs one emulated frame when it is due; true when it ran
bool app::game_step()
{
	bool ran = false;
	if (m_net_game)
	{
		m_net.poll();
		if (!m_net.active()) { stop_game(); return false; }
		if (m_net.can_run())
		{
			cabinet_inputs local = gather_inputs();
			cabinet_inputs in = m_net.frame_inputs(local.p[0]);
			m_mach->set_inputs(in);
			perf_run_frame(*m_mach);
			u32 h = m_mach->state_hash();
			m_net.frame_done(h);
			ran = true;
			// a trace to compare machines (the console; the browser's devtools)
			static const u32 trace_every = std::max(1, getenv("NBA_NET_TRACE") ? atoi(getenv("NBA_NET_TRACE")) : 300);
			if (m_net.frame() % trace_every == 0)
				SDL_Log("net: frame %u hash %08x players %d %s%s waited %u ms", m_net.frame(), h, m_net.players(), m_net.transport().c_str(), m_net.desynced() ? " DESYNC" : "", m_net.stall_total_ms());
		}
	}
	else if (!m_menu_open)
	{
		m_mach->set_inputs(gather_inputs());
		for (auto *c : current_cheats())
			if (c->kind == cheat_kind::hold && cheat_on(*c)) cheat_hold(*m_mach, *c);
		perf_run_frame(*m_mach);
		ran = true;
	}
	if (ran)
	{
		m_abuf.clear();
		m_mach->take_audio(m_abuf);
		if ((m_audio || m_worklet) && !m_abuf.empty() && !m_hidden)
		{
			for (float &v : m_abuf) v = std::clamp(v * m_cfg.volume * 1.6f, -1.0f, 1.0f);
			audio_push(m_abuf);
		}
	}
	return ran;
}

void app::audio_push(const std::vector<float> &s)
{
#ifdef __EMSCRIPTEN__
	if (m_worklet)
	{
		EM_ASM({ Module.nbaAudio.push(HEAPF32.slice($0 >> 2, ($0 >> 2) + $1)); }, s.data(), int(s.size()));
		return;
	}
#endif
	// keep latency bounded (about 120 ms)
	if (m_audio && SDL_GetQueuedAudioSize(m_audio) < 48000 * 4 / 8)
		SDL_QueueAudio(m_audio, s.data(), Uint32(s.size() * sizeof(float)));
}

void app::audio_clear()
{
#ifdef __EMSCRIPTEN__
	if (m_worklet) EM_ASM({ Module.nbaAudio.clear(); });
#endif
	if (m_audio) SDL_ClearQueuedAudio(m_audio);
}

// ---------------------------------------------------------------------------
// main loop
// ---------------------------------------------------------------------------
void app::frame()
{
	// the readout: the time spent in here (the rest is the browser's, or sleeping natively)
	struct busy_timer
	{
		double t = perf::on ? perf::now() : -1;
		~busy_timer() { if (t >= 0) pf.busy_ms += perf::now() - t; }
	} busy;
	if (perf::on)
	{
		perf_report(m_mach.get(), m_screen == screen::game && m_mach ? m_mach->refresh_hz() : 60.0);
		perf::disp_sample = pf.calls++ % 8 == 0;
	}
	{
		perf::disp_timer pt(perf::d_events);
		poll_events();
	}
	// NBA_UI_SCRIPT: automated menu walk for tests, e.g. "size1280x800,wait30,shot,down,ok,wait90,shot,quit"
	if (static const char *script = getenv("NBA_UI_SCRIPT"); script)
	{
		static std::vector<std::string> steps;
		static size_t pos = 0;
		static int wait = 0;
		if (steps.empty()) { std::stringstream ss(script); std::string t; while (std::getline(ss, t, ',')) steps.push_back(t); }
		if (wait > 0) wait--;
		else if (pos < steps.size())
		{
			std::string st = steps[pos++];
			static const std::map<std::string, int> keys = { { "up", UK_UP }, { "down", UK_DOWN }, { "left", UK_LEFT }, { "right", UK_RIGHT },
			                                                 { "ok", UK_OK }, { "back", UK_BACK }, { "prev", UK_PREV }, { "next", UK_NEXT }, { "net", UK_NET } };
			if (keys.count(st)) ui_key(keys.at(st));
			else if (st.rfind("wait", 0) == 0) wait = atoi(st.c_str() + 4);
			else if (st == "shot") m_shot = true;
			else if (st == "menu") open_pause_menu();
			else if (st == "quit") m_quit = true;
			else if (st.rfind("size", 0) == 0) { int w = atoi(st.c_str() + 4), h = atoi(st.c_str() + st.find('x') + 1); SDL_SetWindowSize(m_win, w, h); }
		}
	}
	if (m_quit) return;
	double now = double(SDL_GetPerformanceCounter()) / double(SDL_GetPerformanceFrequency());
	bool show_ui = m_screen != screen::game || m_menu_open || (!m_message.empty() && SDL_GetTicks() < m_message_until) || m_net_game;
	if (m_screen == screen::net && (m_net.active() || m_net_was_active)) net_lobby_step();
#ifdef __EMSCRIPTEN__
	// browser: frame() is called once per display refresh (requestAnimationFrame) and must
	// never sleep. Emulated frames run when due at the game's own rate (~54.7 Hz), catching
	// up by at most 3 frames; a hidden tab gets no callbacks and simply resumes.
	if (m_quit) { m_quit = false; message(tr("Cierra la pestana para salir", "Close the tab to quit"), 2500); }
	if (m_screen == screen::game && m_mach)
	{
		double hz = m_mach->refresh_hz();
		if (hz < 30 || hz > 120) hz = 60;
		if (m_next_frame <= 0 || now - m_next_frame > 0.25) m_next_frame = now;
		bool ran = false;
		// online: a machine that fell behind (more merged frames than the delay) catches up
		for (int n = 0; n < 3 && (now >= m_next_frame || (m_net_game && m_net.buffered() > m_net.delay() + 1)); n++)
		{
			if (!game_step()) break;
			if (m_screen != screen::game || !m_mach) return;
			ran = true;
			m_next_frame += 1.0 / hz;
		}
		if (m_net_game && ran && m_net.active()) m_net.flush();   // this frame's input goes out now
		if (m_menu_open) m_next_frame = now;
		if (ran || m_menu_open)
		{
			const ui_canvas *ui = nullptr;
			if (show_ui) { ui_draw(m_ui); ui = &m_ui; }
			present(m_mach->frame(), m_mach->width(), m_mach->height(), ui);
		}
		return;
	}
	ui_draw(m_ui);
	present(nullptr, 0, 0, &m_ui);
	return;
#endif
	if (m_screen == screen::game && m_mach)
	{
		bool ran = game_step();
		if (m_screen != screen::game || !m_mach) return;
		if (m_net_game && !ran)
		{
			std::this_thread::sleep_for(std::chrono::milliseconds(1));
			return;
		}
		// online: a machine more than a frame late skips drawing (up to 3 frames in a row) to catch up,
		// as lockstep holds every player to the slowest one
		double late = m_next_frame > 0 && m_mach->refresh_hz() > 0 ? double(SDL_GetPerformanceCounter()) / double(SDL_GetPerformanceFrequency()) - m_next_frame : 0;
		bool skip = m_net_game && ran && !m_menu_open && late > 1.0 / m_mach->refresh_hz() && m_skip_run < 3;
		m_skip_run = skip ? m_skip_run + 1 : 0;
		if ((ran || m_menu_open) && !skip)
		{
			const ui_canvas *ui = nullptr;
			if (show_ui) { ui_draw(m_ui); ui = &m_ui; }
			present(m_mach->frame(), m_mach->width(), m_mach->height(), ui);
		}
		// pace to the game's own refresh rate (~54.7 Hz on these boards); menus at ~60 Hz
		double hz = m_menu_open && !m_net_game ? 60.0 : m_mach->refresh_hz();
		if (hz < 30 || hz > 120) hz = 60;
		if (m_next_frame <= 0) m_next_frame = now;
		m_next_frame += 1.0 / hz;
		double wait = m_next_frame - double(SDL_GetPerformanceCounter()) / double(SDL_GetPerformanceFrequency());
		bool behind = m_net_game && m_net.buffered() > m_net.delay() + 1;
		if (wait > 0 && !behind) { if (busy.t >= 0) { pf.busy_ms += perf::now() - busy.t; busy.t = -1; } std::this_thread::sleep_for(std::chrono::duration<double>(wait)); }
		else if (wait < -0.1) m_next_frame = now;
		return;
	}
	ui_draw(m_ui);
	present(nullptr, 0, 0, &m_ui);
	SDL_Delay(m_screen == screen::net ? 10 : 15);
}

int app::run()
{
	SDL_SetHint(SDL_HINT_JOYSTICK_ALLOW_BACKGROUND_EVENTS, "1");
	if (SDL_Init(SDL_INIT_VIDEO | SDL_INIT_GAMECONTROLLER) != 0)
	{
		std::fprintf(stderr, "SDL_Init: %s\n", SDL_GetError());
		SDL_ShowSimpleMessageBox(SDL_MESSAGEBOX_ERROR, "NBA JAM Recomp", SDL_GetError(), nullptr);
		return 1;
	}
	// no sound is not fatal (e.g. a system without a supported audio server)
	if (SDL_InitSubSystem(SDL_INIT_AUDIO) != 0) std::fprintf(stderr, "audio: %s\n", SDL_GetError());
	if (const char *p = getenv("NBA_PERF")) perf::on = atoi(p) != 0;
	idle_diag::on = perf::on;
	if (perf::on) { perf::clock_cost = perf::measure_clock(); SDL_Log("perf: a clock read takes %.2f us", perf::clock_cost * 1000); }
	if (const char *p = getenv("NBA_UI_LINES")) m_ui_lines = std::clamp(atoi(p), 240, 2160);
	// idle-loop skipping (on by default; the emulation is the same either way): NBA_IDLESKIP=0 turns it off
	if (const char *p = getenv("NBA_IDLESKIP")) tms34010_device::idle_skip = m6809_base_device::idle_skip = atoi(p) != 0;
	std::fprintf(stderr, "NBA JAM Recomp %s - video: %s, audio: %s\n", app_version().c_str(), SDL_GetCurrentVideoDriver(),
	             SDL_GetCurrentAudioDriver() ? SDL_GetCurrentAudioDriver() : "none");
#ifdef __EMSCRIPTEN__
	m_base = kWebBase;
#else
	char *bp = SDL_GetBasePath();
	m_base = bp ? bp : ".";
	SDL_free(bp);
#endif
	m_cfgpath = path_join(m_base, "nbajam_recomp.ini");
	load_config(m_cfgpath, m_cfg);
	set_language(m_cfg.lang);
	apply_pad_layouts();

	open_window();
	SDL_StopTextInput();
#ifdef __EMSCRIPTEN__
	// the AudioWorklet unless the browser has none (or NBA_AUDIO=sdl, ?audio=sdl)
	{
		const char *a = getenv("NBA_AUDIO");
		if (!(a && !strcmp(a, "sdl"))) m_worklet = EM_ASM_INT({ return Module.nbaAudio && Module.nbaAudio.start() ? 1 : 0; }) != 0;
		SDL_Log("sound: %s", m_worklet ? "audio worklet" : "SDL");
	}
#endif
	SDL_AudioSpec want{}, have{};
	want.freq = 48000;
	want.format = AUDIO_F32SYS;
	want.channels = 1;
	want.samples = 1024;
	if (!m_worklet) m_audio = SDL_OpenAudioDevice(nullptr, 0, &want, &have, 0);
	if (m_audio) SDL_PauseAudioDevice(m_audio, 0);
	else if (!m_worklet) std::fprintf(stderr, "audio device: %s\n", SDL_GetError());

	refresh_availability();
	// start on the first available game
	for (size_t i = 0; i < m_avail.size(); i++) if (m_avail[i]) { m_sel = int(i); break; }
	// --game <id> (e.g. a Steam launch option): straight into that game
	for (size_t i = 0; i < game_list().size(); i++)
		if (m_start_game == game_list()[i].id && m_avail[i]) { m_sel = int(i); if (m_start_room.empty()) start_game(int(i)); }
	// --host-room / --join-room <code>: straight into the online screen
	if (!m_start_room.empty())
	{
		m_screen = screen::net;
		if (m_start_room == "+") net_host_room(); else net_join_room(m_start_room);
	}

#ifdef __EMSCRIPTEN__
	// never returns: the browser calls frame() on every animation frame
	EM_ASM({ Module.nbaRunning = true; });   // web/pre.js: nbarc_* may be called from now on
	web_hidden_init();
	nbarc_net_join();   // a room asked for before the game was running (the page's invite link)
	emscripten_set_main_loop_arg([](void *a) { static_cast<app *>(a)->frame(); }, this, 0, true);
#endif
	while (!m_quit) frame();

	if (m_screen == screen::game) stop_game();
	m_net.stop();
	save_config(m_cfgpath, m_cfg);
	for (auto *c : m_pads) if (c) SDL_GameControllerClose(c);
	if (m_audio) SDL_CloseAudioDevice(m_audio);
	if (m_tex) SDL_DestroyTexture(m_tex);
	if (m_uitex) SDL_DestroyTexture(m_uitex);
	m_gl.shutdown();
	if (m_ren) SDL_DestroyRenderer(m_ren);
	SDL_DestroyWindow(m_win);
	SDL_Quit();
	return 0;
}

app *g_app = nullptr;   // also web_hidden.cpp

#ifdef __EMSCRIPTEN__
extern "C" EMSCRIPTEN_KEEPALIVE void nbarc_rescan() { if (g_app) g_app->web_rescan(); }
extern "C" EMSCRIPTEN_KEEPALIVE void nbarc_flush() { if (g_app) g_app->web_flush(); }
// the page's invite link: Module.nbaPendingJoin holds the room code
EM_JS(char *, js_pending_join, (void), { var c = Module.nbaPendingJoin || ""; Module.nbaPendingJoin = ""; return stringToNewUTF8(c); });
extern "C" EMSCRIPTEN_KEEPALIVE void nbarc_net_join()
{
	char *p = js_pending_join();
	std::string code = p ? p : "";
	free(p);
	if (g_app && !code.empty()) g_app->web_join(code);
}
#endif

int main(int argc, char **argv)
{
	SDL_SetMainReady();
#if !defined(_WIN32) && !defined(__EMSCRIPTEN__)
	// started from a file manager or Steam: keep the messages in a log next to the program
	if (!isatty(2))
		if (char *bp = SDL_GetBasePath())
		{
			std::string log = std::string(bp) + "nbajam_recomp.log";
			SDL_free(bp);
			if (std::freopen(log.c_str(), "w", stderr)) std::setvbuf(stderr, nullptr, _IOLBF, 0);
		}
#endif
	try
	{
#ifdef __EMSCRIPTEN__
		// lives for the whole page: run() never returns in the browser
		static app a;
		g_app = &a;
#else
		app a;
#endif
		for (int i = 1; i + 1 < argc; i++)
		{
			if (std::string(argv[i]) == "--game") a.m_start_game = argv[i + 1];
			if (std::string(argv[i]) == "--join-room") a.m_start_room = argv[i + 1];
		}
		for (int i = 1; i < argc; i++)
			if (std::string(argv[i]) == "--host-room") a.m_start_room = "+";
		return a.run();
	}
	catch (const std::exception &e)
	{
		SDL_ShowSimpleMessageBox(SDL_MESSAGEBOX_ERROR, "NBA JAM Recomp", e.what(), nullptr);
		return 1;
	}
}
