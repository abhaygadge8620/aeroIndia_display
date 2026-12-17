SHELL := /bin/sh
.DEFAULT_GOAL := all

CC ?= cc
CXX ?= c++
AR ?= ar
PKG_CONFIG ?= pkg-config
CPPFLAGS += -Iinclude -D_DEFAULT_SOURCE -D_POSIX_C_SOURCE=200809L
CFLAGS ?= -O2 -g
CFLAGS += -std=c11 -Wall -Wextra -Wpedantic -pthread
CXXFLAGS ?= -O2 -g
CXXFLAGS += -std=c++11 -Wall -Wextra -pthread
LDLIBS += -lm -ldl -pthread
PREFIX ?= /usr/local
LIBDIR ?= $(PREFIX)/lib
INCLUDEDIR ?= $(PREFIX)/include/main-display
VERSION ?= 0.1.18

# These modules use OpenCV's C API, whose OpenCV 4 headers require C++.
VISION_SOURCES := camera_Selecter.c missile_manager.c
GUI_SOURCES := gui.c hud.c context_menu.c window_manager.c gui_tracking.c hud_overlays.c
SOURCES := $(filter-out main_port_test.c $(VISION_SOURCES) $(GUI_SOURCES),$(notdir $(wildcard src/*.c)))
CXX_SOURCES := $(notdir $(wildcard src/*.cpp))
OBJECTS := $(SOURCES:%.c=build/%.o) $(CXX_SOURCES:%.cpp=build/%.o) $(VISION_SOURCES:%.c=build/%.o) build/legacy/context_menu.o build/legacy/window_manager.o
LIBRARY := build/libmain-display.a
APPLICATION := build/main_display
GUI_OBJECTS := $(GUI_SOURCES:%.c=build/%.o)
PACKAGES := opencv4 freetype2
GUI_PACKAGES := gtk+-3.0 pangocairo fontconfig
TEST_SOURCES := $(wildcard tests/test_*.c)
TEST_BINARIES := $(TEST_SOURCES:tests/%.c=build/tests/%)
GUI_TEST_BINARIES := $(filter build/tests/test_gui%,$(TEST_BINARIES))

.PHONY: all clean check check-deps install deb help tests
all: $(APPLICATION) $(LIBRARY)

check-deps:
	@$(PKG_CONFIG) --exists $(PACKAGES) $(GUI_PACKAGES) || { echo "Install libopencv-dev libfreetype-dev libgtk-3-dev libpango1.0-dev libfontconfig1-dev and pkg-config." >&2; exit 1; }

build:
	mkdir -p build

build/%.o: src/%.c | build
	$(CC) $(CPPFLAGS) $(CFLAGS) -MMD -MP -c $< -o $@

build/main.o: main.c | build
	$(CC) $(CPPFLAGS) $(CFLAGS) -MMD -MP -c $< -o $@

$(GUI_OBJECTS): build/%.o: src/%.c | build check-deps
	$(CC) $(CPPFLAGS) $(CFLAGS) $$($(PKG_CONFIG) --cflags $(GUI_PACKAGES)) -MMD -MP -c $< -o $@

$(APPLICATION): build/main.o $(GUI_OBJECTS) $(LIBRARY)
	$(CXX) $(LDFLAGS) -Wl,-Map=build/main_display.map -o $@ build/main.o $(GUI_OBJECTS) $(LIBRARY) $$($(PKG_CONFIG) --libs $(PACKAGES) $(GUI_PACKAGES)) $(LDLIBS)

# Native C++ adapters (OpenCV cv::VideoCapture behind a C ABI).
$(CXX_SOURCES:%.cpp=build/%.o): build/%.o: src/%.cpp | build check-deps
	$(CXX) $(CPPFLAGS) $(CXXFLAGS) $$($(PKG_CONFIG) --cflags $(PACKAGES)) -MMD -MP -c $< -o $@

# Preload library headers outside extern C, preserving C linkage for module APIs.
$(VISION_SOURCES:%.c=build/%.o): build/%.o: src/%.c | build check-deps
	{ printf '%s\n' '#include <opencv2/core/core_c.h>' '#include <opencv2/imgproc/imgproc_c.h>' '#include <opencv2/highgui/highgui_c.h>' '#include <opencv2/videoio/videoio_c.h>' '#include <ft2build.h>' '#include FT_FREETYPE_H' '#include FT_GLYPH_H' '#include FT_STROKER_H' 'extern "C" {' '#include "../$<"' '}'; } > build/$*.cpp
	$(CXX) $(CPPFLAGS) $(CXXFLAGS) $$($(PKG_CONFIG) --cflags $(PACKAGES)) -MMD -MP -c build/$*.cpp -o $@

build/legacy/window_manager.o: src/legacy/window_manager.c | build
	mkdir -p build/legacy
	$(CC) $(CPPFLAGS) $(CFLAGS) -MMD -MP -c $< -o $@

build/legacy/context_menu.o: src/legacy/context_menu.c | build check-deps
	mkdir -p build/legacy
	{ printf '%s\n' '#include <opencv2/core/core_c.h>' '#include <opencv2/imgproc/imgproc_c.h>' '#include <opencv2/highgui/highgui_c.h>' '#include <opencv2/videoio/videoio_c.h>' '#include <ft2build.h>' '#include FT_FREETYPE_H' '#include FT_GLYPH_H' '#include FT_STROKER_H' 'extern "C" {' '#include "../../src/legacy/context_menu.c"' '}'; } > build/legacy/context_menu.cpp
	$(CXX) $(CPPFLAGS) $(CXXFLAGS) $$($(PKG_CONFIG) --cflags $(PACKAGES)) -MMD -MP -c build/legacy/context_menu.cpp -o $@

$(LIBRARY): $(OBJECTS)
	rm -f $@
	$(AR) rcs $@ $^

# main_port_test #includes main_runtime.c; the runtime services it contains
# resolve against the library.
build/main_port_test: src/main_port_test.c src/main_runtime.c src/config_loader.c $(wildcard include/*.h) $(LIBRARY) | build
	$(CC) $(CPPFLAGS) $(CFLAGS) -c src/main_port_test.c -o build/main_port_test.o
	$(CXX) $(LDFLAGS) -o $@ build/main_port_test.o $(LIBRARY) $$($(PKG_CONFIG) --libs $(PACKAGES)) $(LDLIBS)

build/tests:
	mkdir -p build/tests

# Module tests: each tests/test_*.c is a standalone program (exit 0 = pass).
$(filter-out $(GUI_TEST_BINARIES),$(TEST_BINARIES)): build/tests/%: tests/%.c $(LIBRARY) | build/tests
	$(CC) $(CPPFLAGS) $(CFLAGS) -c $< -o $@.o
	$(CXX) $(LDFLAGS) -o $@ $@.o $(LIBRARY) $$($(PKG_CONFIG) --libs $(PACKAGES)) $(LDLIBS)

$(GUI_TEST_BINARIES): build/tests/%: tests/%.c $(GUI_OBJECTS) $(LIBRARY) | build/tests
	$(CC) $(CPPFLAGS) $(CFLAGS) $$($(PKG_CONFIG) --cflags $(GUI_PACKAGES)) -c $< -o $@.o
	$(CXX) $(LDFLAGS) -o $@ $@.o $(GUI_OBJECTS) $(LIBRARY) $$($(PKG_CONFIG) --libs $(PACKAGES) $(GUI_PACKAGES)) $(LDLIBS)

tests: $(TEST_BINARIES)

check: build/main_port_test $(APPLICATION) $(TEST_BINARIES)
	./build/main_port_test
	@set -e; for test in $(TEST_BINARIES); do echo "== $$test"; ./$$test; done
	@if [ -f tests/check_exclusions.sh ]; then sh tests/check_exclusions.sh; else echo "SKIP: tests/check_exclusions.sh not present"; fi
	./$(APPLICATION) --check-config
	./$(APPLICATION) --render build/gui-preview.png
	@if [ -f tests/integration/run_live.sh ]; then sh tests/integration/run_live.sh 150 build/live-snapshot.png; else echo "SKIP: tests/integration/run_live.sh not present"; fi

install: all
	install -d "$(DESTDIR)$(LIBDIR)" "$(DESTDIR)$(INCLUDEDIR)" "$(DESTDIR)$(PREFIX)/share/main-display/config" "$(DESTDIR)$(PREFIX)/bin"
	install -m 755 $(APPLICATION) "$(DESTDIR)$(PREFIX)/bin/"
	install -m 644 $(LIBRARY) "$(DESTDIR)$(LIBDIR)/"
	install -d "$(DESTDIR)$(INCLUDEDIR)/legacy"
	install -m 644 include/legacy/*.h "$(DESTDIR)$(INCLUDEDIR)/legacy/"
	install -m 644 include/*.h "$(DESTDIR)$(INCLUDEDIR)/"
	install -m 644 config/config.ini "$(DESTDIR)$(PREFIX)/share/main-display/config/"
	install -d "$(DESTDIR)$(PREFIX)/share/main-display/assets/fonts"
	install -m 644 assets/background.png assets/mockup.png "$(DESTDIR)$(PREFIX)/share/main-display/assets/"
	cp -R assets/fonts/. "$(DESTDIR)$(PREFIX)/share/main-display/assets/fonts/"

deb: all
	$(MAKE) install DESTDIR="$(CURDIR)/build/debian-stage" PREFIX=/usr LIBDIR=/usr/lib
	sh packaging/build-deb.sh "$(VERSION)"

clean:
	rm -rf build

help:
	@printf '%s\n' 'make: build build/main_display and build/libmain-display.a' 'Run: ./build/main_display' 'make check: run tests, validate config and render GUI preview' 'make deb: create Debian development library package' 'make install DESTDIR=...: stage executable, library, headers and configuration' 'make clean: remove build outputs and packages'

-include $(OBJECTS:.o=.d) build/main.d $(GUI_OBJECTS:.o=.d)
