# LiveWall - modular C++17 build
PREFIX ?= $(HOME)/.local
DESTDIR ?=
VERSION := $(shell cat VERSION)
PKGS := gtk+-3.0 webkit2gtk-4.1 json-glib-1.0 libarchive libwnck-3.0 xscrnsaver x11 gio-unix-2.0 gdk-pixbuf-2.0 cairo
PKG_CFLAGS := $(shell pkg-config --cflags $(PKGS))
PKG_LIBS := $(shell pkg-config --libs $(PKGS))

CXX ?= g++
CXXFLAGS ?= -O2 -g
CXXFLAGS += -std=c++17 -fPIC -Wall -Wextra -Wno-unused-parameter -pthread -DLIVEWALL_VERSION=\"$(VERSION)\" -DLIVEWALL_SOURCE_DIR=\"$(CURDIR)\" -Isrc $(PKG_CFLAGS)
LDFLAGS += -pthread

BUILD := build
OBJ := $(BUILD)/obj

CORE_SRCS := $(wildcard src/core/*.cpp)
ENGINE_SRCS := $(wildcard src/engine/*.cpp)
UI_SRCS := $(wildcard src/ui/*.cpp)
CLI_SRCS := $(wildcard src/cli/*.cpp)
APP_SRCS := $(CORE_SRCS) $(ENGINE_SRCS) $(UI_SRCS) $(CLI_SRCS)
APP_OBJS := $(patsubst src/%.cpp,$(OBJ)/%.o,$(APP_SRCS))
UNIT_SRCS := $(wildcard tests/unit/*.cpp)
UNIT_OBJS := $(patsubst tests/unit/%.cpp,$(OBJ)/tests/unit/%.o,$(UNIT_SRCS))
CORE_OBJS := $(patsubst src/%.cpp,$(OBJ)/%.o,$(CORE_SRCS))
# Engine modules with display-independent logic are linked into the unit binary.
UNIT_ENGINE_SRCS := src/engine/desktop_icons.cpp
UNIT_ENGINE_OBJS := $(patsubst src/%.cpp,$(OBJ)/%.o,$(UNIT_ENGINE_SRCS))

.PHONY: all compile test unit smoke dist install uninstall clean

all: compile

compile: $(BUILD)/livewall $(BUILD)/livewall_tests
	@test -f $(BUILD)/livewall && echo "Built $(BUILD)/livewall ($(VERSION))"
	@if grep -RIl --include='*.py' . src >/dev/null 2>&1; then echo "ERROR: python files in src/"; exit 1; fi

$(BUILD)/livewall: $(APP_OBJS)
	@mkdir -p $(dir $@)
	$(CXX) $(CXXFLAGS) $(APP_OBJS) -o $@ $(PKG_LIBS) $(LDFLAGS)

$(OBJ)/%.o: src/%.cpp src/generated/assets.inc
	@mkdir -p $(dir $@)
	$(CXX) $(CXXFLAGS) -MMD -MP -c $< -o $@

$(BUILD)/livewall_tests: $(UNIT_OBJS) $(CORE_OBJS) $(UNIT_ENGINE_OBJS)
	@mkdir -p $(dir $@)
	$(CXX) $(CXXFLAGS) $(UNIT_OBJS) $(CORE_OBJS) $(UNIT_ENGINE_OBJS) -o $@ $(PKG_LIBS) $(LDFLAGS)

$(OBJ)/tests/unit/%.o: tests/unit/%.cpp src/generated/assets.inc
	@mkdir -p $(dir $@)
	$(CXX) $(CXXFLAGS) -MMD -MP -c $< -o $@

src/generated/assets.inc: data/runtime.js data/style.css data/desktop-icons.js scripts/embed_assets.py
	python3 scripts/embed_assets.py

unit: $(BUILD)/livewall_tests
	./$(BUILD)/livewall_tests

test: compile
	./tests/run_all.sh

smoke: compile
	./tests/smoke.sh

dist: compile
	./scripts/make_dist.sh

install: compile
	./install.sh --prefix "$(PREFIX)" $(if $(DESTDIR),--destdir "$(DESTDIR)")

uninstall:
	./install.sh --prefix "$(PREFIX)" --uninstall $(if $(DESTDIR),--destdir "$(DESTDIR)")

clean:
	rm -rf $(BUILD) src/generated/assets.inc

-include $(APP_OBJS:.o=.d) $(UNIT_OBJS:.o=.d)
