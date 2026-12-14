CXX ?= g++
CXXFLAGS ?= -std=c++20 -O2 -g -Wno-deprecated-declarations
AR ?= ar
INC = -Isrc/emu -Isrc/mame -Isrc/board
CORE_SRC = src/emu/emu.cpp \
  src/mame/cpu/tms34010/tms34010.cpp src/mame/cpu/tms34010/34010dsm.cpp \
  src/mame/cpu/m6809/m6809.cpp src/mame/cpu/m6809/6x09dasm.cpp \
  src/mame/cpu/adsp2100/adsp2100.cpp src/mame/cpu/adsp2100/2100dasm.cpp \
  src/mame/sound/okiadpcm.cpp src/mame/ymfm/ymfm_opm.cpp src/mame/ymfm/ymfm_misc.cpp src/mame/ymfm/ymfm_adpcm.cpp src/mame/ymfm/ymfm_ssg.cpp \
  src/board/midway_video.cpp src/board/williams_adpcm.cpp src/board/tunit.cpp src/board/dcs.cpp src/board/wunit.cpp
BUILD ?= build/linux
CORE_OBJ = $(patsubst %.cpp,$(BUILD)/%.o,$(CORE_SRC))

$(BUILD)/%.o: %.cpp
	@mkdir -p $(dir $@)
	$(CXX) $(CXXFLAGS) $(INC) -MMD -MP -c $< -o $@

$(BUILD)/libcore.a: $(CORE_OBJ)
	$(AR) rcs $@ $^

all: $(BUILD)/cattest

-include $(CORE_OBJ:.o=.d)

# ---------------- vnet (ext/vnet, a git submodule: git submodule update --init) ----------------
# Online play goes through vnet: direct UDP natively, and rooms on a vnet relay (UDP natively,
# WebTransport or WebSocket in the browser). All of its src/*.c, as C11 with its platform macros
# (ext/vnet/doco/integration.md, "Vendoring without CMake").
VNET_DIR = ext/vnet
VNET_SRC = $(wildcard $(VNET_DIR)/src/*.c)
VNET_INC = -I$(VNET_DIR)/include
VNET_CFLAGS = -std=c11 -O2 -I$(VNET_DIR)/include -I$(VNET_DIR)/src
VNET_OBJ = $(patsubst %.c,$(BUILD)/%.o,$(VNET_SRC))
VNET_DEFINES ?= -D_POSIX_C_SOURCE=200809L
$(BUILD)/$(VNET_DIR)/src/%.o: $(VNET_DIR)/src/%.c
	@test -f $(VNET_DIR)/include/vnet.h || { echo "ext/vnet is not checked out: git submodule update --init"; exit 1; }
	@mkdir -p $(dir $@)
	$(CC) $(VNET_CFLAGS) $(VNET_DEFINES) -c $< -o $@
$(BUILD)/libvnet.a: $(VNET_OBJ)
	$(AR) rcs $@ $^


# ---------------- application (Windows: MSYS2 MinGW64 or llvm-mingw cross) ----------------
SDL2W ?= /home/claude/deps/SDL2-2.30.9/x86_64-w64-mingw32
WINCC ?= x86_64-w64-mingw32-gcc
WINCXX ?= x86_64-w64-mingw32-g++
APP_SRC = src/app/main.cpp src/app/menu.cpp src/app/ui_draw.cpp src/app/cheats.cpp src/app/games.cpp src/app/romload.cpp src/app/netplay.cpp src/app/gl_present.cpp src/app/padlayout.cpp src/app/web_hidden.cpp src/third_party/miniz/miniz.c
WIN_OUT ?= dist/NBAJamRecomp
win:
	@mkdir -p $(WIN_OUT)
	$(WINCC) -O2 -c src/third_party/miniz/miniz.c -o build/win/miniz.o
	$(MAKE) BUILD=build/win CC=$(WINCC) AR=x86_64-w64-mingw32-ar VNET_DEFINES="-D_WIN32_WINNT=0x0601 -DWIN32_LEAN_AND_MEAN" build/win/libvnet.a
	$(WINCXX) -std=c++20 -O2 -Isrc/emu -Isrc/mame -Isrc/board -Isrc/app -Isrc/third_party/miniz -Isrc $(VNET_INC) -I$(SDL2W)/include/SDL2 \
	  src/app/main.cpp src/app/menu.cpp src/app/ui_draw.cpp src/app/cheats.cpp src/app/games.cpp src/app/romload.cpp src/app/netplay.cpp src/app/gl_present.cpp src/app/padlayout.cpp src/app/web_hidden.cpp build/win/miniz.o build/win/libcore.a build/win/libvnet.a \
	  -L$(SDL2W)/lib -lmingw32 -lSDL2main -lSDL2 -mwindows -static -lwinmm -lsetupapi -loleaut32 -lole32 -limm32 -lversion -lgdi32 -luser32 -lshell32 -luuid -ladvapi32 -lcfgmgr32 -lws2_32 -lwinpthread \
	  -o $(WIN_OUT)/NBAJamRecomp.exe

# ---------------- application (Linux, for testing) ----------------
SDL2L ?= /home/claude/deps/sdl2linux2
# static SDL2 by default; LINUX_SDL='-lSDL2' links the system library instead
LINUX_SDL ?= -Wl,-Bstatic -lSDL2 -Wl,-Bdynamic
APP_INC = -Isrc/emu -Isrc/mame -Isrc/board -Isrc/app -Isrc/third_party/miniz -Isrc $(VNET_INC)
$(BUILD)/miniz.o: src/third_party/miniz/miniz.c
	$(CC) -O2 -c $< -o $@
linux-app: $(BUILD)/libcore.a $(BUILD)/miniz.o $(BUILD)/libvnet.a
	$(CXX) $(CXXFLAGS) $(APP_INC) -I$(SDL2L)/include/SDL2 src/app/main.cpp src/app/menu.cpp src/app/ui_draw.cpp src/app/cheats.cpp src/app/games.cpp src/app/romload.cpp src/app/netplay.cpp src/app/gl_present.cpp src/app/padlayout.cpp src/app/web_hidden.cpp \
	  $(BUILD)/miniz.o $(BUILD)/libcore.a $(BUILD)/libvnet.a -L$(SDL2L)/lib $(LINUX_SDL) -static-libstdc++ -static-libgcc -lm -ldl -lpthread -o $(BUILD)/NBAJamRecomp
$(BUILD)/cattest: tools/headless/cattest.cpp src/app/games.cpp src/app/romload.cpp src/app/cheats.cpp $(BUILD)/libcore.a $(BUILD)/miniz.o
	$(CXX) $(CXXFLAGS) $(APP_INC) -Isrc $< src/app/games.cpp src/app/romload.cpp src/app/cheats.cpp $(BUILD)/miniz.o $(BUILD)/libcore.a -ldl -o $@
# netplay over vnet's in-process loopback network: 2-4 peers, loss, bursts (no SDL, no ROMs)
$(BUILD)/nettest: tools/nettest/nettest.cpp src/app/netplay.cpp $(BUILD)/libvnet.a
	$(CXX) $(CXXFLAGS) $(APP_INC) $< src/app/netplay.cpp $(BUILD)/libvnet.a -o $@
nettest: $(BUILD)/nettest
	$(BUILD)/nettest
.PHONY: win linux-app nettest

# ---------------- static recompiler (tools/recomp) ----------------
$(BUILD)/nbarecomp: tools/recomp/nbarecomp.cpp src/app/games.cpp src/app/romload.cpp $(BUILD)/libcore.a $(BUILD)/miniz.o
	$(CXX) $(CXXFLAGS) $(APP_INC) -Isrc $< src/app/games.cpp src/app/romload.cpp $(BUILD)/miniz.o $(BUILD)/libcore.a -o $@

# ---------------- application (browser: Emscripten + its SDL2 port) ----------------
# source <emsdk>/emsdk_env.sh first, then: make web  ->  dist/web/index.html (+ .js, .wasm)
# Serve dist/web over https or http://localhost (the Gamepad API needs a secure context),
# e.g. python3 -m http.server -d dist/web 8080
WEB_BUILD ?= build/web
WEB_OUT ?= dist/web
EMXX ?= em++
EMCC ?= emcc
EMAR ?= emar
WEB_OPT ?= -O3
WEB_LDFLAGS = -sUSE_SDL=2 -sALLOW_MEMORY_GROWTH=1 -sINITIAL_MEMORY=128MB -sSTACK_SIZE=1MB \
  -sGL_ENABLE_GET_PROC_ADDRESS=1 -sMIN_WEBGL_VERSION=1 -sMAX_WEBGL_VERSION=2 \
  -sFORCE_FILESYSTEM=1 -lidbfs.js -sENVIRONMENT=web \
  -sDEFAULT_LIBRARY_FUNCS_TO_INCLUDE='$$addRunDependency,$$removeRunDependency' -lwebsocket.js \
  --pre-js web/pre.js --shell-file web/shell.html
web:
	$(MAKE) BUILD=$(WEB_BUILD) CXX=$(EMXX) CC=$(EMCC) AR=$(EMAR) CXXFLAGS="-std=c++20 $(WEB_OPT) -Wno-deprecated-declarations" $(WEB_BUILD)/libcore.a $(WEB_BUILD)/libvnet.a
	@mkdir -p $(WEB_OUT)
	$(EMCC) $(WEB_OPT) -c src/third_party/miniz/miniz.c -o $(WEB_BUILD)/miniz.o
	$(EMXX) -std=c++20 $(WEB_OPT) -Wno-deprecated-declarations -sUSE_SDL=2 $(APP_INC) $(APP_SRC:src/third_party/miniz/miniz.c=) \
	  $(WEB_BUILD)/miniz.o $(WEB_BUILD)/libcore.a $(WEB_BUILD)/libvnet.a $(WEB_LDFLAGS) -o $(WEB_OUT)/index.html
	@test -f $(WEB_OUT)/config.js || cp web/config.js $(WEB_OUT)/config.js   # the site's own: never overwritten
.PHONY: web
