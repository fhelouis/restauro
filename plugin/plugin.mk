# FCP RESTAURO - plugin AU e VST3 (incluso dal Makefile principale), dal Makefile di FCP PRECISION
#   make plugins          build/plugins/FCP RESTAURO.component e FCP RESTAURO.vst3
#   make install-plugins  copia in ~/Library/Audio/Plug-Ins (Components e VST3)
#   make plugin-test      prove del nucleo e dell'AU dal bundle (+ validatore VST3 se c'e')

VST3SDK   := ../PRECISION/third_party/vst3sdk
PLUG_OUT  := $(BUILD)/plugins
PLUG_OBJ  := $(BUILD)/obj
AU_BUNDLE := $(PLUG_OUT)/FCP RESTAURO.component
VST_BUNDLE:= $(PLUG_OUT)/FCP RESTAURO.vst3
PLUG_CXX  := $(CXX) $(ARCHS) $(MINOS) -O2 -std=c++17 -fvisibility=hidden -Iengine/include
PLUG_FW   := -framework AudioToolbox -framework AudioUnit -framework CoreAudio -framework CoreFoundation -framework Cocoa -framework WebKit -framework Accelerate
# editor con lo spettro e moduli staccati, dentro Resources/ui/editor (params.json serve solo alle prove nel browser)
ED_FILES  := $(addprefix editor/ui/,index.html style.css guide.js app.js modules.js help.js words.js chains.js plugin.js r.svg)
MINI_FILES:= $(addprefix editor/ui/mini/,index.html mini.css mini.js)
UI_FILES  := ui/index.html ui/style.css ui/guide.js ui/app.js ui/about.js ui/scope.js ui/presets-data.js ui/logo-engraved.svg ui/logo.svg ui/symbol.svg
CORE_SRC  := plugin/core/RestauroCore.cpp plugin/core/Account.cpp plugin/core/Spectrum.cpp editor/service/EditService.cpp
CORE_HDR  := plugin/core/RestauroCore.h plugin/core/Account.h plugin/core/Spectrum.h plugin/core/HostMusic.h editor/service/EditService.h plugin/ui/WebEditor.h $(ENGINE_HDR)

SDK_SRC := \
  $(VST3SDK)/base/source/baseiids.cpp $(VST3SDK)/base/source/fbuffer.cpp $(VST3SDK)/base/source/fdebug.cpp \
  $(VST3SDK)/base/source/fobject.cpp $(VST3SDK)/base/source/fstreamer.cpp $(VST3SDK)/base/source/fstring.cpp \
  $(VST3SDK)/base/source/timer.cpp $(VST3SDK)/base/source/updatehandler.cpp $(VST3SDK)/base/thread/source/flock.cpp \
  $(VST3SDK)/pluginterfaces/base/conststringtable.cpp $(VST3SDK)/pluginterfaces/base/coreiids.cpp \
  $(VST3SDK)/pluginterfaces/base/funknown.cpp $(VST3SDK)/pluginterfaces/base/ustring.cpp \
  $(VST3SDK)/public.sdk/source/common/commoniids.cpp $(VST3SDK)/public.sdk/source/common/pluginview.cpp \
  $(VST3SDK)/public.sdk/source/common/commonstringconvert.cpp \
  $(VST3SDK)/public.sdk/source/main/pluginfactory.cpp $(VST3SDK)/public.sdk/source/main/macmain.cpp \
  $(VST3SDK)/public.sdk/source/main/moduleinit.cpp \
  $(VST3SDK)/public.sdk/source/vst/vstsinglecomponenteffect.cpp $(VST3SDK)/public.sdk/source/vst/vstcomponentbase.cpp \
  $(VST3SDK)/public.sdk/source/vst/vstbus.cpp $(VST3SDK)/public.sdk/source/vst/vstparameters.cpp \
  $(VST3SDK)/public.sdk/source/vst/vstinitiids.cpp $(VST3SDK)/public.sdk/source/vst/utility/stringconvert.cpp \
  $(VST3SDK)/pluginterfaces/base/funknownimpl.cpp
SDK_SRC   := $(wildcard $(SDK_SRC))
SDK_FLAGS := -I$(VST3SDK) -DRELEASE=1 -Wno-everything
SDK_OBJ   := $(patsubst $(VST3SDK)/%.cpp,$(PLUG_OBJ)/vst3sdk/%.o,$(SDK_SRC))
ENGINE_OBJ:= $(patsubst engine/src/%.cpp,$(PLUG_OBJ)/engine/%.o,$(ENGINE_SRC))

.PHONY: plugins au vst3 install-plugins plugin-test

plugins: presets au vst3
au: $(PLUG_OUT)/au.stamp
vst3: $(PLUG_OUT)/vst3.stamp

$(PLUG_OBJ)/vst3sdk/%.o: $(VST3SDK)/%.cpp
	@mkdir -p "$(dir $@)"
	$(PLUG_CXX) $(SDK_FLAGS) -c "$<" -o "$@"
$(PLUG_OBJ)/engine/%.o: engine/src/%.cpp $(ENGINE_HDR)
	@mkdir -p "$(dir $@)"
	$(PLUG_CXX) -Wall -Wextra -c "$<" -o "$@"
$(PLUG_OBJ)/core.o: plugin/core/RestauroCore.cpp $(CORE_HDR)
	@mkdir -p "$(dir $@)"
	$(PLUG_CXX) -Wall -Wextra -c plugin/core/RestauroCore.cpp -o "$@"
$(PLUG_OBJ)/spectrum.o: plugin/core/Spectrum.cpp $(CORE_HDR)
	@mkdir -p "$(dir $@)"
	$(PLUG_CXX) -Wall -Wextra -c plugin/core/Spectrum.cpp -o "$@"
$(PLUG_OBJ)/editservice.o: editor/service/EditService.cpp $(CORE_HDR)
	@mkdir -p "$(dir $@)"
	$(PLUG_CXX) -Wall -Wextra -Ieditor/service -c editor/service/EditService.cpp -o "$@"
$(PLUG_OBJ)/editorsize.o: plugin/ui/EditorSize.cpp $(CORE_HDR)
	@mkdir -p "$(dir $@)"
	$(PLUG_CXX) -Wall -Wextra -c plugin/ui/EditorSize.cpp -o "$@"
$(PLUG_OBJ)/account.o: plugin/core/Account.cpp plugin/core/Account.h $(ENGINE_HDR)
	@mkdir -p "$(dir $@)"
	$(PLUG_CXX) -Wall -Wextra -c plugin/core/Account.cpp -o "$@"
$(PLUG_OBJ)/account-net.o: plugin/core/AccountNet.mm plugin/core/Account.h
	@mkdir -p "$(dir $@)"
	$(PLUG_CXX) -fobjc-arc -Wall -c plugin/core/AccountNet.mm -o "$@"
$(PLUG_OBJ)/au/RestauroAU.o: plugin/au/RestauroAU.cpp plugin/au/RestauroAU.h $(CORE_HDR)
	@mkdir -p "$(dir $@)"
	$(PLUG_CXX) -Wall -Wextra -Wno-unused-parameter -c "$<" -o "$@"
$(PLUG_OBJ)/au/RestauroAUView.o: plugin/au/RestauroAUView.mm plugin/au/RestauroAU.h $(CORE_HDR)
	@mkdir -p "$(dir $@)"
	$(PLUG_CXX) -fobjc-arc -Wall -c "$<" -o "$@"
$(PLUG_OBJ)/ui-au.o: plugin/ui/WebEditor.mm $(CORE_HDR)
	@mkdir -p "$(dir $@)"
	$(PLUG_CXX) -fobjc-arc -Wall -DRESTAURO_UI_SUFFIX=_AU -c "$<" -o "$@"
$(PLUG_OBJ)/ui-vst3.o: plugin/ui/WebEditor.mm $(CORE_HDR)
	@mkdir -p "$(dir $@)"
	$(PLUG_CXX) -fobjc-arc -Wall -DRESTAURO_UI_SUFFIX=_VST3 -c "$<" -o "$@"
$(PLUG_OBJ)/vst3/RestauroVST3.o: plugin/vst3/RestauroVST3.cpp $(CORE_HDR)
	@mkdir -p "$(dir $@)"
	$(PLUG_CXX) $(SDK_FLAGS) -c "$<" -o "$@"

# il modello YAMNet (Google, Apache 2.0) per l'assistente: dalla cartella di FCP PRECISION, che lo ha gia'
MODELS := ../PRECISION/models
define plug_resources
	@mkdir -p "$(1)/Contents/Resources/ui"
	cp $(UI_FILES) "$(1)/Contents/Resources/ui/"
	@mkdir -p "$(1)/Contents/Resources/ui/editor/mini"
	cp $(ED_FILES) "$(1)/Contents/Resources/ui/editor/"
	cp $(MINI_FILES) "$(1)/Contents/Resources/ui/editor/mini/"
	cp LICENSE.txt "$(1)/Contents/Resources/LICENSE.txt"
	cp $(MODELS)/yamnet.fcpm $(MODELS)/yamnet-classes.txt "$(1)/Contents/Resources/"
	cp $(MODELS)/LICENSE-APACHE-2.0.txt "$(1)/Contents/Resources/LICENSE-YAMNET-APACHE-2.0.txt"
endef

# Logic tiene in memoria il nome dell'AU finche' l'intero "version" di AudioComponents non cambia (12/12/2026): la build si
# ferma se quell'intero (maggiore*65536 + minore*256 + correzione), in tutti i componenti, o gli Info.plist non seguono
# kRestauroVersion. Per rifarli: python3 tools/gen-au-plist.py (il VST3 usa gia' kRestauroVersion)
.PHONY: au-version
au-version:
	@v=$$(sed -n 's/.*kRestauroVersion = "\([0-9.]*\)".*/\1/p' plugin/core/RestauroCore.h | head -1); \
	want=$$(echo "$$v" | awk -F. 'NF==3 {print $$1*65536 + $$2*256 + $$3}'); P=/usr/libexec/PlistBuddy; err=0; n=0; \
	[ -n "$$want" ] || { echo "ERRORE: versione non trovata in plugin/core/RestauroCore.h"; exit 1; }; \
	dice() { [ "$$2" = "$$3" ] || { echo "ERRORE: $$1 e' $$2, deve essere $$3 (versione $$v): python3 tools/gen-au-plist.py"; err=1; }; }; \
	for f in plugin/au/Info.plist plugin/vst3/Info.plist; do for k in CFBundleShortVersionString CFBundleVersion; do \
	  dice "$$f $$k" "$$($$P -c "Print $$k" $$f)" "$$v"; done; done; \
	while x=$$($$P -c "Print AudioComponents:$$n:version" plugin/au/Info.plist 2>/dev/null); do \
	  dice "$$($$P -c "Print AudioComponents:$$n:name" plugin/au/Info.plist) version" "$$x" "$$want"; n=$$((n+1)); done; \
	[ $$n -gt 0 ] || { echo "ERRORE: nessun componente in plugin/au/Info.plist"; err=1; }; \
	exit $$err

AU_OBJ := $(PLUG_OBJ)/au/RestauroAU.o $(PLUG_OBJ)/au/RestauroAUView.o $(PLUG_OBJ)/ui-au.o $(PLUG_OBJ)/core.o $(PLUG_OBJ)/spectrum.o $(PLUG_OBJ)/editservice.o $(PLUG_OBJ)/editorsize.o $(PLUG_OBJ)/account.o $(PLUG_OBJ)/account-net.o $(ENGINE_OBJ)
$(PLUG_OUT)/au.stamp: $(AU_OBJ) plugin/au/Info.plist plugin/au/exports.txt $(UI_FILES) $(ED_FILES) $(MINI_FILES) | au-version
	@mkdir -p "$(AU_BUNDLE)/Contents/MacOS"
	cp plugin/au/Info.plist "$(AU_BUNDLE)/Contents/Info.plist"
	printf 'BNDL????' > "$(AU_BUNDLE)/Contents/PkgInfo"
	$(call plug_resources,$(AU_BUNDLE))
	$(PLUG_CXX) -bundle -o "$(AU_BUNDLE)/Contents/MacOS/FCP RESTAURO" $(AU_OBJ) $(PLUG_FW) -exported_symbols_list plugin/au/exports.txt
	codesign --force --sign - "$(AU_BUNDLE)"
	touch $@

VST_OBJ := $(PLUG_OBJ)/vst3/RestauroVST3.o $(PLUG_OBJ)/ui-vst3.o $(PLUG_OBJ)/core.o $(PLUG_OBJ)/spectrum.o $(PLUG_OBJ)/editservice.o $(PLUG_OBJ)/editorsize.o $(PLUG_OBJ)/account.o $(PLUG_OBJ)/account-net.o $(ENGINE_OBJ) $(SDK_OBJ)
$(PLUG_OUT)/vst3.stamp: $(VST_OBJ) plugin/vst3/Info.plist $(UI_FILES) $(ED_FILES) $(MINI_FILES)
	@mkdir -p "$(VST_BUNDLE)/Contents/MacOS"
	cp plugin/vst3/Info.plist "$(VST_BUNDLE)/Contents/Info.plist"
	printf 'BNDL????' > "$(VST_BUNDLE)/Contents/PkgInfo"
	$(call plug_resources,$(VST_BUNDLE))
	cp $(VST3SDK)/LICENSE.txt "$(VST_BUNDLE)/Contents/Resources/LICENSE-VST3SDK.txt"
	$(PLUG_CXX) -bundle -o "$(VST_BUNDLE)/Contents/MacOS/FCP RESTAURO" $(VST_OBJ) $(PLUG_FW) -exported_symbols_list $(VST3SDK)/public.sdk/source/main/macexport.exp
	codesign --force --sign - "$(VST_BUNDLE)"
	touch $@

install-plugins: plugins
	mkdir -p "$(HOME)/Library/Audio/Plug-Ins/Components" "$(HOME)/Library/Audio/Plug-Ins/VST3"
	rm -rf "$(HOME)/Library/Audio/Plug-Ins/Components/FCP RESTAURO.component" "$(HOME)/Library/Audio/Plug-Ins/VST3/FCP RESTAURO.vst3"
	cp -R "$(AU_BUNDLE)" "$(HOME)/Library/Audio/Plug-Ins/Components/"
	cp -R "$(VST_BUNDLE)" "$(HOME)/Library/Audio/Plug-Ins/VST3/"
	# la rete di Voice Isolate (HTDemucs, MIT, 84 MB): una copia sola per tutti i plugin, non dentro ogni bundle
	mkdir -p "$(HOME)/Library/Application Support/FCP RESTAURO"
	cp $(MODELS)/demucs-vocals.fcpm "$(HOME)/Library/Application Support/FCP RESTAURO/"
	cp $(MODELS)/LICENSE-MIT-demucs.txt "$(HOME)/Library/Application Support/FCP RESTAURO/LICENSE-DEMUCS-MIT.txt"
	killall -9 AudioComponentRegistrar 2>/dev/null || true
	@echo "Installati. Prova AU: auval -v aufx Rstr Fcpl"

$(BUILD)/plugin_test: tests/plugin_test.cpp $(CORE_SRC) $(CORE_HDR) $(ENGINE_SRC) plugin/core/AccountNet.mm | $(BUILD)
	$(CXX) $(CXXFLAGS) -Ieditor/service -fobjc-arc -o $@ tests/plugin_test.cpp $(CORE_SRC) plugin/core/AccountNet.mm $(ENGINE_SRC) -framework Foundation $(AUDIOFW) $(MATHFW)
plugin-test: $(BUILD)/plugin_test
	./$(BUILD)/plugin_test

# installer .pkg (Apple Silicon e Intel) con plugin, leggimi e FCP Factory
.PHONY: pkg
pkg: plugins editor-app
	installer/build-pkg.sh $(shell sed -n 's/.*kRestauroVersion = "\([^"]*\)".*/\1/p' plugin/core/RestauroCore.h)
