// padlayout.cpp - "pad layout" (controls page): set up the buttons of a pad that SDL or the
// browser does not know. The player presses each button in turn; the result is an SDL game
// controller mapping, stored in nbajam_recomp.ini ([pad_layouts]) and given to SDL at start-up,
// so every pad of that model gets it.
//
// Why: in the browser every pad gets SDL's W3C "standard gamepad" layout, which is only right
// when the browser recognised the pad (Gamepad.mapping == "standard"). Unknown pads report raw
// button / axis numbers that differ between browsers and systems (Firefox on Linux, generic USB
// pads in Chrome, HID pads in Safari...). On the desktop SDL's own database covers most pads,
// and this fixes the rest.
#include "app.h"
#include "lang.h"
#ifdef __EMSCRIPTEN__
#include <emscripten.h>
#endif
#include <cstdlib>

namespace {

enum { LK_BUTTON, LK_TRIGGER, LK_STICK };
struct lay_step { const char *field; int kind; const char *es, *en; };
const lay_step kSteps[] = {
	{ "a", LK_BUTTON, "A (boton de abajo): tiro", "A (bottom face button): shoot" },
	{ "b", LK_BUTTON, "B (boton derecho): pase", "B (right face button): pass" },
	{ "x", LK_BUTTON, "X (boton izquierdo): turbo", "X (left face button): turbo" },
	{ "y", LK_BUTTON, "Y (boton de arriba)", "Y (top face button)" },
	{ "dpup", LK_BUTTON, "Cruceta: ARRIBA", "D-pad: UP" },
	{ "dpdown", LK_BUTTON, "Cruceta: ABAJO", "D-pad: DOWN" },
	{ "dpleft", LK_BUTTON, "Cruceta: IZQUIERDA", "D-pad: LEFT" },
	{ "dpright", LK_BUTTON, "Cruceta: DERECHA", "D-pad: RIGHT" },
	{ "leftshoulder", LK_BUTTON, "LB / L1 (boton superior izquierdo)", "LB / L1 (left bumper)" },
	{ "rightshoulder", LK_BUTTON, "RB / R1 (boton superior derecho)", "RB / R1 (right bumper)" },
	{ "lefttrigger", LK_TRIGGER, "LT / L2 (gatillo izquierdo)", "LT / L2 (left trigger)" },
	{ "righttrigger", LK_TRIGGER, "RT / R2 (gatillo derecho)", "RT / R2 (right trigger)" },
	{ "back", LK_BUTTON, "Back / Select / Share", "Back / Select / Share" },
	{ "start", LK_BUTTON, "Start / Options", "Start / Options" },
	{ "leftx", LK_STICK, "Stick izquierdo: empujalo a la DERECHA", "Left stick: push it RIGHT" },
	{ "lefty", LK_STICK, "Stick izquierdo: empujalo hacia ABAJO", "Left stick: push it DOWN" },
};
constexpr int kNumSteps = int(sizeof(kSteps) / sizeof(kSteps[0]));
constexpr u32 kStepMs = 8000;            // no input for this long skips the step
constexpr int kAxisMove = 20000;         // how far an axis must move from rest

#ifdef __EMSCRIPTEN__
// SDL's layout for every browser pad (SDL_gamecontrollerdb.h, SDL_JOYSTICK_EMSCRIPTEN)
const char *kWebDefault = "a:b0,b:b1,back:b8,dpdown:b13,dpleft:b14,dpright:b15,dpup:b12,guide:b16,leftshoulder:b4,leftstick:b10,"
                          "lefttrigger:b6,leftx:a0,lefty:a1,rightshoulder:b5,rightstick:b11,righttrigger:b7,rightx:a2,righty:a3,start:b9,x:b2,y:b3,";

// Gamepad.mapping of the browser pad behind an SDL joystick. SDL rewrites the browser's id
// into its own name and does not expose the pad's index, so match on the button / axis count
// and, if that is not enough, on the name (letters and digits only).
EM_JS(int, js_pad_mapping, (const char *name, int nbuttons, int naxes), {
	const pads = Module.nbaFixedGamepads ? Module.nbaFixedGamepads() : navigator.getGamepads ? navigator.getGamepads() : [];
	const norm = s => String(s).toLowerCase().replace(/[^a-z0-9]/g, "");
	const want = norm(UTF8ToString(name));
	const cands = [];
	for (const p of pads) if (p && p.connected && p.buttons.length === nbuttons && p.axes.length === naxes) cands.push(p);
	if (!cands.length) return -1;
	const std = p => p.mapping === 'standard' ? 1 : 0;
	if (cands.every(p => std(p) === std(cands[0]))) return std(cands[0]);
	for (const p of cands) { const id = norm(p.id); if (id.includes(want) || want.includes(id)) return std(p); }
	return -1;
});

// the browser's current axis values for that pad (16-bit like SDL); 0 = not found. SDL reports
// 0 for an axis until it first changes, but triggers often rest at -1 on non-standard pads.
EM_JS(int, js_pad_axes, (const char *name, int nbuttons, int naxes, int *out), {
	const pads = Module.nbaFixedGamepads ? Module.nbaFixedGamepads() : navigator.getGamepads ? navigator.getGamepads() : [];
	const norm = s => String(s).toLowerCase().replace(/[^a-z0-9]/g, "");
	const want = norm(UTF8ToString(name));
	let best = null;
	for (const p of pads) {
		if (!p || !p.connected || p.buttons.length !== nbuttons || p.axes.length !== naxes) continue;
		const id = norm(p.id);
		if (!best || id.includes(want) || want.includes(id)) best = p;
	}
	if (!best) return 0;
	for (let i = 0; i < naxes; i++) HEAP32[(out >> 2) + i] = Math.round(Math.max(-1, Math.min(1, best.axes[i] || 0)) * 32767);
	return 1;
});
#endif

// axis values of a joystick, 16-bit. In the browser they come from the Gamepad API itself:
// SDL reports 0 for an axis until it first changes, and then may treat that first value as
// the resting one, while the setup must compare real values with real resting values.
void read_axes(SDL_Joystick *j, std::vector<int> &out)
{
	out.assign(size_t(std::max(0, SDL_JoystickNumAxes(j))), 0);
#ifdef __EMSCRIPTEN__
	const char *n = SDL_JoystickName(j);
	if (!out.empty() && js_pad_axes(n ? n : "", SDL_JoystickNumButtons(j), int(out.size()), out.data())) return;
#endif
	for (size_t i = 0; i < out.size(); i++) out[i] = SDL_JoystickGetAxis(j, int(i));
}

std::string clean_name(const char *n)
{
	std::string s = n ? n : "Pad";
	for (char &c : s) if (c == ',' || c == '=' || c == '\n' || c == '\r') c = ' ';
	return s;
}

// "+a3" / "-a3" / "a3~" -> "a3"
std::string axis_base(std::string s)
{
	if (!s.empty() && (s[0] == '+' || s[0] == '-')) s.erase(0, 1);
	if (!s.empty() && s.back() == '~') s.pop_back();
	return s;
}

} // namespace

int layout_step_count() { return kNumSteps; }
const char *layout_step_prompt(int step) { const lay_step &s = kSteps[std::clamp(step, 0, kNumSteps - 1)]; return g_lang_en ? s.en : s.es; }

std::string pad_guid(SDL_GameController *c)
{
	char b[64] = {};
	if (c) SDL_JoystickGetGUIDString(SDL_JoystickGetGUID(SDL_GameControllerGetJoystick(c)), b, sizeof b);
	return b;
}

int app::pad_browser_mapping(SDL_GameController *c) const
{
#ifdef __EMSCRIPTEN__
	if (!c) return -1;
	SDL_Joystick *j = SDL_GameControllerGetJoystick(c);
	const char *n = SDL_JoystickName(j);
	return js_pad_mapping(n ? n : "", SDL_JoystickNumButtons(j), SDL_JoystickNumAxes(j));
#else
	(void)c;
	return -1;
#endif
}

void app::apply_pad_layouts()
{
	for (auto &[guid, map] : m_cfg.pad_layouts)
	{
		if (!m_orig_layouts.count(guid))
		{
			char *o = SDL_GameControllerMappingForGUID(SDL_JoystickGetGUIDFromString(guid.c_str()));
			m_orig_layouts[guid] = o ? o : "";
			SDL_free(o);
		}
		if (SDL_GameControllerAddMapping(map.c_str()) < 0) SDL_Log("pad layout %s: %s", guid.c_str(), SDL_GetError());
	}
}

std::string app::pad_layout_state(int slot) const
{
	SDL_GameController *c = m_pads[std::clamp(slot, 0, 3)];
	if (!c) return tr("(sin mando)", "(no pad)");
	const char *jn = SDL_JoystickName(SDL_GameControllerGetJoystick(c));
	std::string s = jn ? jn : "?";
	if (s.size() > 28) s = s.substr(0, 26) + "..";
	if (m_cfg.pad_layouts.count(pad_guid(c))) return s + tr("  ·  propia", "  ·  own layout");
	int m = pad_browser_mapping(c);
	if (m == 0) return s + tr("  ·  SIN RECONOCER", "  ·  NOT RECOGNISED");
	if (m == 1) return s + tr("  ·  estandar", "  ·  standard");
	return s;
}

void app::layout_start(int slot)
{
	SDL_GameController *c = m_pads[std::clamp(slot, 0, 3)];
	if (!c) { message(tr("No hay mando en el jugador ", "No pad on player ") + std::to_string(slot + 1), 2500); return; }
	SDL_Joystick *j = SDL_GameControllerGetJoystick(c);
	m_lay_slot = slot;
	m_lay_step = 0;
	m_lay_bind.assign(kNumSteps, "");
	read_axes(j, m_lay_rest);
	u32 now = SDL_GetTicks();
	m_lay_until = now + kStepMs;
	m_lay_ignore = now + 150;            // the button that opened the setup
}

// a moved axis -> SDL input for the current step ("" = not usable here)
static std::string axis_input(int axis, int v, int rest, int kind)
{
	if (std::abs(v - rest) < kAxisMove) return "";
	bool at_min = rest < -24000;          // trigger-style axis resting at one end (Firefox, many HID pads)
	std::string n = std::to_string(axis);
	if (kind == LK_STICK) return at_min ? "" : v > rest ? "a" + n : "a" + n + "~";
	// half an axis: d-pad directions on axes, and triggers. A trigger resting at -1 also takes
	// the positive half only, so it reads "released" whether SDL already saw it at -1 or still
	// says 0 (SDL reports 0 until an axis first moves)
	if (at_min) return v > rest ? "+a" + n : "";
	return (v > rest ? "+a" : "-a") + n;
}

// one input, one job; the two halves of an axis may be two d-pad directions
static bool layout_taken(const std::vector<std::string> &binds, const std::string &in)
{
	for (const std::string &b : binds)
	{
		if (b.empty()) continue;
		if (b == in) return true;
		bool whole = b[0] == 'a' || in[0] == 'a';
		if (whole && axis_base(b) == axis_base(in)) return true;
	}
	return false;
}

void app::layout_tick()
{
	if (!ui_layout()) return;
	SDL_GameController *gc = m_pads[m_lay_slot];
	if (!gc) { m_lay_slot = -1; return; }                    // pad disconnected
	u32 now = SDL_GetTicks();
	if (now > m_lay_until) { layout_next(""); return; }      // skipped
	if (now < m_lay_ignore) return;
	// Axes are polled, not taken from SDL_JOYAXISMOTION: SDL's Emscripten driver only reports
	// changes, and SDL then treats the first value of an axis as its resting value, so a jump
	// straight to full deflection (and the return) can arrive without any event (read_axes).
	static std::vector<int> now_axes;
	read_axes(SDL_GameControllerGetJoystick(gc), now_axes);
	int n = int(std::min(now_axes.size(), m_lay_rest.size()));
	for (int a = 0; a < n; a++)
	{
		std::string in = axis_input(a, now_axes[size_t(a)], m_lay_rest[size_t(a)], kSteps[m_lay_step].kind);
		if (!in.empty() && !layout_taken(m_lay_bind, in)) { layout_next(in); return; }
	}
}

void app::layout_next(const std::string &input)
{
	m_lay_bind[size_t(m_lay_step)] = input;
	// no dead time after a capture: a button press is a single event, and the same input is
	// refused for a second step anyway
	m_lay_until = SDL_GetTicks() + kStepMs;
	if (++m_lay_step >= kNumSteps) layout_finish();
}

// raw joystick input while the setup runs; everything else from the pads and keyboard is kept
// away from the menus
bool app::layout_event(const SDL_Event &e)
{
	SDL_GameController *gc = m_pads[m_lay_slot];
	if (!gc) { m_lay_slot = -1; return false; }
	SDL_JoystickID id = SDL_JoystickInstanceID(SDL_GameControllerGetJoystick(gc));
	const lay_step &st = kSteps[m_lay_step];
	std::string in;
	switch (e.type)
	{
		case SDL_KEYDOWN:
			if (e.key.keysym.sym == SDLK_ESCAPE) { m_lay_slot = -1; message(tr("Distribucion cancelada", "Layout setup cancelled"), 1800); }
			else if (!e.key.repeat && (e.key.keysym.sym == SDLK_BACKSPACE || e.key.keysym.sym == SDLK_DELETE)) layout_next("");
			return true;
		case SDL_KEYUP: case SDL_TEXTINPUT:
		case SDL_CONTROLLERBUTTONDOWN: case SDL_CONTROLLERBUTTONUP: case SDL_CONTROLLERAXISMOTION:
		case SDL_JOYBUTTONUP: case SDL_JOYAXISMOTION:          // axes: see layout_tick()
			return true;
		case SDL_JOYBUTTONDOWN:
			if (e.jbutton.which != id || st.kind == LK_STICK) return true;
			in = "b" + std::to_string(e.jbutton.button);
			break;
		case SDL_JOYHATMOTION:
		{
			int v = e.jhat.value;
			if (e.jhat.which != id || st.kind == LK_STICK || (v != 1 && v != 2 && v != 4 && v != 8)) return true;
			in = "h" + std::to_string(e.jhat.hat) + "." + std::to_string(v);
			break;
		}
		default:
			return false;
	}
	if (SDL_GetTicks() < m_lay_ignore || layout_taken(m_lay_bind, in)) return true;
	layout_next(in);
	return true;
}

// SDL_GameControllerAddMapping() only refreshes open controllers that already use that
// mapping entry; a pad open with SDL's default layout keeps it until it is opened again
void app::reopen_pads(const std::string &guid)
{
	for (int i = 0; i < 4; i++)
	{
		if (!m_pads[i] || pad_guid(m_pads[i]) != guid) continue;
		SDL_JoystickID id = SDL_JoystickInstanceID(SDL_GameControllerGetJoystick(m_pads[i]));
		for (int d = 0; d < SDL_NumJoysticks(); d++)
			if (SDL_JoystickGetDeviceInstanceID(d) == id)
			{
				// close first: opening an open controller only returns the same object again
				SDL_GameControllerClose(m_pads[i]);
				SDL_GameController *c = SDL_GameControllerOpen(d);
				if (c) SDL_GameControllerSetPlayerIndex(c, i);
				m_pads[i] = c;
				break;
			}
	}
}

void app::layout_finish()
{
	SDL_GameController *c = m_pads[m_lay_slot];
	m_lay_slot = -1;
	m_stick_dir = -2;                     // the stick is probably still pushed (last step): no menu move
	if (!c) return;
	SDL_Joystick *j = SDL_GameControllerGetJoystick(c);
	std::string guid = pad_guid(c), map = guid + "," + clean_name(SDL_JoystickName(j)) + ",";
	int n = 0;
	for (int i = 0; i < kNumSteps; i++)
		if (!m_lay_bind[size_t(i)].empty()) { map += std::string(kSteps[i].field) + ":" + m_lay_bind[size_t(i)] + ","; n++; }
	if (n < 3) { message(tr("Muy pocos botones: distribucion no guardada", "Too few buttons: layout not saved"), 3000); return; }
	if (!m_orig_layouts.count(guid))
	{
		char *o = SDL_GameControllerMappingForGUID(SDL_JoystickGetGUID(j));
		m_orig_layouts[guid] = o ? o : "";
		SDL_free(o);
	}
	if (SDL_GameControllerAddMapping(map.c_str()) < 0) { message(std::string("SDL: ") + SDL_GetError(), 4000); return; }
	m_cfg.pad_layouts[guid] = map;
	SDL_Log("pad layout saved: %s", map.c_str());
	reopen_pads(guid);
	web_flush();                          // ini (+ IndexedDB in the browser)
	message(tr("Distribucion guardada: la usaran todos los mandos de este modelo", "Layout saved: every pad of this model will use it"), 3500);
}

void app::layout_forget(int slot)
{
	SDL_GameController *c = m_pads[std::clamp(slot, 0, 3)];
	if (!c) return;
	std::string guid = pad_guid(c);
	if (!m_cfg.pad_layouts.erase(guid)) return;
	std::string orig = m_orig_layouts.count(guid) ? m_orig_layouts[guid] : "";
#ifdef __EMSCRIPTEN__
	if (orig.empty()) orig = guid + "," + clean_name(SDL_JoystickName(SDL_GameControllerGetJoystick(c))) + "," + kWebDefault;
#endif
	if (!orig.empty()) SDL_GameControllerAddMapping(orig.c_str());
	reopen_pads(guid);
	web_flush();
	message(orig.empty() ? tr("Distribucion borrada (se aplica al reiniciar)", "Layout removed (applies after a restart)")
	                     : tr("Distribucion borrada", "Layout removed"), 2500);
}
