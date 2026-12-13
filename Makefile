# FCP RESTAURO
#   make          build/restauro (riga di comando) e build/restaurod (servizio audio dell'editor)
#   make test     prove del motore
#   make clean

UNAME := $(shell uname)
ifeq ($(UNAME),Darwin)
ARCHS ?= -arch arm64 -arch x86_64
MINOS ?= -mmacosx-version-min=11.0
endif

CXX      ?= clang++
CXXFLAGS := $(ARCHS) $(MINOS) -O2 -Wall -Wextra -std=c++17 -Iengine/include
BUILD    := build

ENGINE_SRC := $(wildcard engine/src/*.cpp)
ifeq ($(UNAME),Darwin)
AUDIOFW  := -framework AudioToolbox -framework CoreAudio -framework CoreFoundation
endif
ENGINE_HDR := $(wildcard engine/include/restauro/*.h) $(wildcard engine/src/*.h)
ifeq ($(UNAME),Darwin)
MATHFW   := -framework Accelerate   # prodotti fra matrici della rete di VOICE ISOLATE
endif

.PHONY: all test clean presets editor-app

all: presets $(BUILD)/restauro $(BUILD)/restaurod

# preset di fabbrica: presets.json -> engine/include/restauro/Presets.h e ui/presets-data.js
presets: engine/include/restauro/Presets.h ui/presets-data.js
engine/include/restauro/Presets.h ui/presets-data.js: presets.json tools/gen-presets.py engine/src/Params.cpp
	python3 -I tools/gen-presets.py

$(BUILD):
	mkdir -p $(BUILD)

$(BUILD)/restauro: tools/restauro.cpp $(ENGINE_SRC) $(ENGINE_HDR) | $(BUILD)
	$(CXX) $(CXXFLAGS) -o $@ tools/restauro.cpp $(ENGINE_SRC) $(MATHFW)

# servizio audio dell'editor
$(BUILD)/restaurod: tools/restaurod.cpp editor/service/EditService.cpp editor/service/EditService.h $(ENGINE_SRC) $(ENGINE_HDR) | $(BUILD)
	$(CXX) $(CXXFLAGS) -Ieditor/service -o $@ tools/restaurod.cpp editor/service/EditService.cpp $(ENGINE_SRC) $(AUDIOFW) $(MATHFW) -lpthread

$(BUILD)/restauro_test: tests/restauro_test.cpp $(ENGINE_SRC) $(ENGINE_HDR) | $(BUILD)
	$(CXX) $(CXXFLAGS) -o $@ tests/restauro_test.cpp $(ENGINE_SRC) $(MATHFW)

# app dell'editor per Mac (universale, firma ad-hoc): editor/dist/mac-universal/FCP RESTAURO.app
ELECTRON := ../VIXER/FCP-VIXER-app/node_modules/electron/dist/Electron.app/Contents/MacOS/Electron
editor-app: $(BUILD)/restaurod
	env -u ELECTRON_RUN_AS_NODE $(ELECTRON) editor/scripts/icon-png.js
	cd editor && ELECTRON_NO_ASAR=1 ELECTRON_RUN_AS_NODE=1 ../$(ELECTRON) scripts/eb.js --mac dir --universal

test: presets $(BUILD)/restauro_test
	./$(BUILD)/restauro_test

clean:
	rm -rf $(BUILD)

include plugin/plugin.mk
