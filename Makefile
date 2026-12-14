# MegaChess - Sega Mega Drive chess, built with SGDK (https://github.com/Stephane-D/SGDK).
#
#   make          build out/rom.bin
#   make run      build + launch in BlastEm
#   make test     host-side tests: rules (perft) and computer opponent
#   make sfx      render the sound effects to out/sfx/*.wav (see SOUND.md)
#   make sfx-edit open the visual sound-effect editor in your browser (see SOUND.md)
#   make gfx      regenerate src/gfx_data.c / inc/gfx_data.h from tools/gen_gfx.py
#   make clean    remove the game build (keeps the cached SGDK library)
#   make distclean  also remove the cached SGDK library + helper tools
#
# Needs: m68k-elf-gcc + m68k-elf-binutils (brew install m68k-elf-gcc), java, python3, and SGDK at $(GDK).
#
# SGDK ships Windows-only binaries and a prebuilt libmd.a built by a different GCC (its LTO bytecode is
# rejected by newer compilers), so on macOS/Linux we build the SGDK library with the local toolchain into
# out/sgdk/ (nothing under $(GDK) is modified), plus the two helper tools SGDK needs (sjasm, bintos).

GDK      ?= $(HOME)/Workspace/SGDK
SGDK_OUT := $(CURDIR)/out/sgdk
TOOLS    := $(CURDIR)/.tools
export PATH := $(TOOLS)/bin:$(PATH)

# NOTE on flags: SGDK's stock release flags use -flto and -O3. With the Homebrew toolchain (GCC 16) that
# combination produces a ROM that hangs at boot (the Z80/VDP go haywire in the emulator: BlastEm logs
# "Read from VDP data port ... CPU is now frozen"). Bisected: LTO breaks boot outright, and the SGDK
# *library* itself misbehaves at -O2/-O3 but is fine at -O1. So: no LTO, library at -O1, game at -O2.
# These are command-line overrides, SGDK's own makefiles stay untouched.
LIB_OPT  ?= -O1 -fomit-frame-pointer
GAME_OPT ?= -O2 -fno-web -fno-gcse -fno-tree-loop-ivcanon -fomit-frame-pointer
LIB_OVERRIDES  := FLAGS_LIB='$$(DEFAULT_FLAGS_LIB) $(LIB_OPT)'
GAME_OVERRIDES := FLAGS='$$(INCS) $$(DEFAULT_FLAGS) $(GAME_OPT)' LIB=$(SGDK_OUT)/lib OUT_DIR_LIB=$(SGDK_OUT)/obj

.PHONY: all run test gfx sfx sfx-edit clean distclean
all: $(SGDK_OUT)/lib/libmd.a
	$(MAKE) -f $(GDK)/makefile.gen release $(GAME_OVERRIDES)

run: all
	blastem out/rom.bin

test:
	@mkdir -p out
	cc -O2 -Wall -Wextra -Iinc test/perft.c src/chess.c -o out/perft && out/perft
	cc -O2 -Wall -Wextra -Wno-unused-function -Iinc test/ai_test.c src/ai.c src/chess.c -o out/ai_test && out/ai_test

sfx:
	@mkdir -p out
	cc -O1 -w -Itest/shim -Iinc tools/sfx_preview.c src/sfx.c -o out/sfx_preview -lm
	out/sfx_preview

sfx-edit:
	python3 tools/sfx_editor.py

gfx:
	python3 tools/gen_gfx.py

clean:
	rm -rf out/release out/rom.bin out/rom_header.bin out/perft out/ai_test out/sfx out/sfx_preview

distclean: clean
	rm -rf out $(TOOLS)

# --- SGDK library + helper tools (built once) ---
$(TOOLS)/bin/sjasm:
	mkdir -p $(TOOLS)/bin
	c++ -O2 -std=c++14 -w -DMAX_PATH=1024 $(GDK)/tools/sjasm/src/*.cpp -o $@

$(TOOLS)/bin/bintos:
	mkdir -p $(TOOLS)/bin
	cc -O2 -w $(GDK)/tools/bintos/src/bintos.c -o $@

$(SGDK_OUT)/lib/libmd.a: $(TOOLS)/bin/sjasm $(TOOLS)/bin/bintos
	mkdir -p $(SGDK_OUT)/lib
	cd $(GDK) && $(MAKE) -f makelib.gen release OUT_DIR=$(SGDK_OUT)/obj LIB=$(SGDK_OUT)/lib $(LIB_OVERRIDES)

# --- host-side visual/flow test: runs main.c against a mock VDP and renders PNGs (see test/) ---
.PHONY: sim
sim:
	@mkdir -p out/sim
	cc -O1 -g -w -Itest/shim -Iinc -c src/main.c -o out/sim/main.o -Dmain=game_main
	cc -O1 -g -w -Itest/shim -Iinc -c src/gfx_data.c -o out/sim/gfx_data.o
	cc -O1 -g -w -Itest/shim -Iinc test/shim/shim.c out/sim/main.o out/sim/gfx_data.o src/chess.c src/ai.c src/sfx.c -o out/sim/sim
	@echo "built out/sim/sim  (usage: out/sim/sim script.txt; python3 test/render.py dump.bin out.png)"
