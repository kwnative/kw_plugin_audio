# SPDX-FileCopyrightText: 2026 N.Leiten
# SPDX-License-Identifier: LicenseRef-KW-Game-Plugin
REPO_ROOT := $(patsubst %/,%,$(dir $(abspath $(lastword $(MAKEFILE_LIST)))))
KWMOD_SDK_ROOT ?= $(abspath $(REPO_ROOT)/../kw_modloader)
include $(KWMOD_SDK_ROOT)/mk/plugin.mk
.DEFAULT_GOAL := all
ALL_OBJECTS := $(call objects,src/audio.cpp)
CONFIG_TARGETS := $(CONFIG_DIR)/kw_audio.ini $(CONFIG_DIR)/kw_audio.kwplugin
.PHONY: all config check clean diagnostics
all: $(BIN_DIR)/kw_audio.dll config
config: $(CONFIG_TARGETS)
$(CONFIG_DIR)/%: $(REPO_ROOT)/config/%
	@mkdir -p "$(@D)"
	cp "$<" "$@"
$(BIN_DIR)/kw_audio.dll: $(ALL_OBJECTS)
	@mkdir -p "$(@D)"
	$(WINDOWS_CXX) $(DLL_FLAGS) -s -static-libstdc++ $^ -lole32 -luuid -lcfgmgr32 -o "$@"
check: $(BUILD_DIR)/tests/audio_test.exe $(OUT_DIR)/tests/legacy_property_headers.o
$(OUT_DIR)/tests/legacy_property_headers.o: $(REPO_ROOT)/tests/legacy_property_headers.cpp $(REPO_ROOT)/src/audio.cpp $(REPO_ROOT)/src/capture_policy.hpp $(REPO_ROOT)/src/pe_capture.hpp
	@mkdir -p "$(@D)"
	$(WINDOWS_CXX) $(CPPFLAGS) $(CXXFLAGS) -c "$<" -o "$@"
diagnostics: $(BIN_DIR)/kw_audio_devices.exe
$(BIN_DIR)/kw_audio_devices.exe: $(REPO_ROOT)/src/audio_devices.cpp $(REPO_ROOT)/src/audio.cpp $(REPO_ROOT)/src/capture_policy.hpp $(REPO_ROOT)/src/pe_capture.hpp
	@mkdir -p "$(@D)"
	$(WINDOWS_CXX) $(CPPFLAGS) $(CXXFLAGS) $(EXE_FLAGS) -s "$<" -lole32 -luuid -lcfgmgr32 -o "$@"
$(BUILD_DIR)/tests/audio_test.exe: $(REPO_ROOT)/tests/audio_test.cpp $(REPO_ROOT)/src/audio.cpp $(REPO_ROOT)/src/capture_policy.hpp $(REPO_ROOT)/src/pe_capture.hpp
	@mkdir -p "$(@D)"
	$(WINDOWS_CXX) $(CPPFLAGS) $(CXXFLAGS) $(EXE_FLAGS) "$<" -lole32 -luuid -lcfgmgr32 -o "$@"
clean:
	$(RM) $(BIN_DIR)/kw_audio.dll $(BIN_DIR)/kw_audio_devices.exe $(ALL_OBJECTS) $(ALL_OBJECTS:.o=.d) $(CONFIG_TARGETS) $(BUILD_DIR)/tests/audio_test.exe
-include $(ALL_OBJECTS:.o=.d)
BUNDLE_FILES := $(BIN_DIR)/kw_audio.dll=plugins/kw_audio.dll \
    $(REPO_ROOT)/config/kw_audio.kwplugin=plugins/kw_audio.kwplugin \
    $(REPO_ROOT)/config/kw_audio.ini=plugins/kw_audio.ini
include $(KWMOD_SDK_ROOT)/mk/bundle.mk
