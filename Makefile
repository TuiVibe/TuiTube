CC ?= gcc
WAYLAND_SCANNER ?= wayland-scanner
TT_VERSION ?= $(shell git describe --tags --always 2>/dev/null || echo dev)
VERSION_FILE := build/version.h

ifndef TARGET_OS
UNAME_S := $(shell uname -s 2>/dev/null)
ifeq ($(OS),Windows_NT)
TARGET_OS := windows
else ifeq ($(OS),windows)
TARGET_OS := windows
else ifneq (,$(filter MINGW% MSYS% CYGWIN%,$(UNAME_S)))
TARGET_OS := windows
else
TARGET_OS := linux
endif
endif

CORE_SRCS := src/util.c src/config.c src/model.c src/history_store.c src/http.c src/innertube.c src/image.c src/player.c src/sponsorblock.c
TEST_SRCS := $(CORE_SRCS) tests/test_runner.c

.PHONY: all release plugin debug test lint clean FORCE

all: release

ifeq ($(TARGET_OS),windows)

WINDRES ?= windres

WIN_PKG_DEPS := cairo pangocairo glib-2.0 libcurl yyjson libjpeg libpng sqlite3
WIN_PKG_CFLAGS := $(shell pkg-config --cflags $(WIN_PKG_DEPS))
WIN_PKG_LIBS := $(shell pkg-config --libs $(WIN_PKG_DEPS))
WIN_SYS_LIBS := -lgdi32 -luser32 -ladvapi32 -limm32 -ldwmapi -lshell32 -lole32 -luuid -lm

WIN_CFLAGS_BASE := -std=c17 -DWIN32_LEAN_AND_MEAN -DNOMINMAX -DUNICODE -D_UNICODE -D_WIN32_WINNT=0x0A00 -D_CRT_SECURE_NO_WARNINGS -Isrc -Ibuild $(WIN_PKG_CFLAGS) -Wall -Wextra -Wpedantic
WIN_CFLAGS_RELEASE := $(WIN_CFLAGS_BASE) -Os -flto=auto -ffunction-sections -fdata-sections -fvisibility=hidden
WIN_CFLAGS_DEBUG := $(WIN_CFLAGS_BASE) -g -O1
WIN_PLUGIN_CFLAGS := $(WIN_CFLAGS_BASE) -Os -flto=auto -ffunction-sections -fdata-sections -DMPV_CPLUGIN_DYNAMIC_SYM

GUI_SRCS_WIN := src/app.c src/win32.c src/ui.c src/main.c
ALL_SRCS_WIN := $(CORE_SRCS) $(GUI_SRCS_WIN)
PLUGIN_SRCS_WIN := $(CORE_SRCS) src/app.c src/ui.c src/mpv_plugin.c

REL_OBJS_WIN := $(patsubst %.c,build/win-release/%.o,$(ALL_SRCS_WIN))
DBG_OBJS_WIN := $(patsubst %.c,build/win-debug/%.o,$(ALL_SRCS_WIN))
PLG_OBJS_WIN := $(patsubst %.c,build/win-plugin/%.o,$(PLUGIN_SRCS_WIN))
TST_OBJS_WIN := $(patsubst %.c,build/win-debug/%.o,$(CORE_SRCS)) build/win-test/tests/test_runner.o
WIN_RESOURCE_OBJ := build/win-resources/tuitube.o

release: tuitube.exe tuitube.dll tuitube-plugin.dll

plugin: tuitube.dll tuitube-plugin.dll

debug: tuitube-debug.exe

tuitube.exe: $(REL_OBJS_WIN) $(WIN_RESOURCE_OBJ)
	$(CC) $(WIN_CFLAGS_RELEASE) -flto=auto -Wl,--gc-sections -s -mwindows -o $@ $^ $(WIN_PKG_LIBS) $(WIN_SYS_LIBS)

tuitube.dll: src/mpv_plugin_win_loader.c src/mpv_cplugin.h
	$(CC) $(WIN_PLUGIN_CFLAGS) -flto=auto -Wl,--gc-sections -s -shared -static-libgcc -o $@ $<

tuitube-plugin.dll: $(PLG_OBJS_WIN)
	$(CC) $(WIN_PLUGIN_CFLAGS) -flto=auto -Wl,--gc-sections -s -shared -o $@ $^ $(WIN_PKG_LIBS) $(WIN_SYS_LIBS)

tuitube-debug.exe: $(DBG_OBJS_WIN) $(WIN_RESOURCE_OBJ)
	$(CC) $(WIN_CFLAGS_DEBUG) -o $@ $^ $(WIN_PKG_LIBS) $(WIN_SYS_LIBS)

build/test_runner.exe: $(TST_OBJS_WIN)
	$(CC) $(WIN_CFLAGS_DEBUG) -o $@ $^ $(WIN_PKG_LIBS) $(WIN_SYS_LIBS)

build/test_idle_wait.exe: build/win-test/tests/test_idle_wait.o
	$(CC) $(WIN_CFLAGS_DEBUG) -UNDEBUG -o $@ $^

build/win-test/tests/test_idle_wait.o: tests/test_idle_wait.c src/wayland_wait.inc src/win32_wait.inc
	@mkdir -p $(dir $@)
	$(CC) $(WIN_CFLAGS_DEBUG) -UNDEBUG -MMD -MP -c -o $@ $<

test: build/test_runner.exe build/test_idle_wait.exe tuitube.dll tuitube-plugin.dll tuitube.exe tuitube-debug.exe
	./build/test_runner.exe
	./build/test_idle_wait.exe
	objdump -p ./tuitube.dll | grep -qE '\bmpv_open_cplugin\b'
	objdump -p ./tuitube.dll | grep -qE '\bpfn_mpv_wait_event\b'
	objdump -p ./tuitube-plugin.dll | grep -qE '\bmpv_open_cplugin\b'
	objdump -p ./tuitube-plugin.dll | grep -qE '\bpfn_mpv_wait_event\b'
	! objdump -p ./tuitube.dll | grep -qiE 'DLL Name:.*(tuitube-plugin|libcurl|libcairo|libpango)'
	! objdump -p ./tuitube-plugin.dll | grep -qiE 'DLL Name:.*(mpv|wayland|fontconfig|xkbcommon)'

lint: $(VERSION_FILE)
	$(CC) $(WIN_CFLAGS_BASE) -UNDEBUG -Werror -fsyntax-only tests/test_idle_wait.c
	$(CC) $(WIN_CFLAGS_BASE) -Werror -fsyntax-only $(ALL_SRCS_WIN) tests/test_runner.c
	$(CC) $(WIN_CFLAGS_BASE) -DMPV_CPLUGIN_DYNAMIC_SYM -Werror -fsyntax-only src/mpv_plugin.c src/mpv_plugin_win_loader.c

$(WIN_RESOURCE_OBJ): src/tuitube.rc src/win32_resources.h assets/icons/tuitube.ico
	@mkdir -p $(dir $@)
	$(WINDRES) -I src -I . -O coff -i $< -o $@

build/win-release/%.o: %.c | $(VERSION_FILE)
	@mkdir -p $(dir $@)
	$(CC) $(WIN_CFLAGS_RELEASE) -MMD -MP -c -o $@ $<

build/win-debug/%.o: %.c | $(VERSION_FILE)
	@mkdir -p $(dir $@)
	$(CC) $(WIN_CFLAGS_DEBUG) -MMD -MP -c -o $@ $<

build/win-plugin/%.o: %.c | $(VERSION_FILE)
	@mkdir -p $(dir $@)
	$(CC) $(WIN_PLUGIN_CFLAGS) -MMD -MP -c -o $@ $<

build/win-test/%.o: %.c | $(VERSION_FILE)
	@mkdir -p $(dir $@)
	$(CC) $(WIN_CFLAGS_DEBUG) -MMD -MP -c -o $@ $<

-include $(REL_OBJS_WIN:.o=.d) $(DBG_OBJS_WIN:.o=.d) $(PLG_OBJS_WIN:.o=.d) $(TST_OBJS_WIN:.o=.d)
-include build/win-test/tests/test_idle_wait.d
build/win-release/src/win32.o build/win-debug/src/win32.o: src/win32_wait.inc

else

PKG_DEPS := wayland-client wayland-cursor xkbcommon cairo pangocairo fontconfig glib-2.0 libcurl yyjson libjpeg libpng sqlite3
PKG_CFLAGS := $(shell pkg-config --cflags $(PKG_DEPS))
PKG_LIBS := $(shell pkg-config --libs $(PKG_DEPS)) -lpthread -lm

PLUGIN_PKG_DEPS := xkbcommon cairo pangocairo fontconfig glib-2.0 libcurl yyjson libjpeg libpng sqlite3
PLUGIN_CFLAGS := -std=c17 -D_POSIX_C_SOURCE=200809L -Isrc $(shell pkg-config --cflags $(PLUGIN_PKG_DEPS)) -Os -flto=auto -ffunction-sections -fdata-sections -fPIC -fvisibility=hidden -Wall -Wextra -Wpedantic
PLUGIN_LIBS := $(shell pkg-config --libs $(PLUGIN_PKG_DEPS)) -lpthread -lm -ldl

CFLAGS_BASE := -std=c17 -D_POSIX_C_SOURCE=200809L -Isrc -Ibuild -Ibuild/gen $(PKG_CFLAGS)
CFLAGS_RELEASE := $(CFLAGS_BASE) -Os -flto=auto -ffunction-sections -fdata-sections -fvisibility=hidden -Wall -Wextra -Wpedantic
CFLAGS_DEBUG := $(CFLAGS_BASE) -g -O1 -Wall -Wextra -Wpedantic -fsanitize=address,undefined -fno-omit-frame-pointer
LDFLAGS_DEBUG := -fsanitize=address,undefined

XDG_SHELL_XML := /usr/share/wayland-protocols/stable/xdg-shell/xdg-shell.xml
XDG_DECO_XML := /usr/share/wayland-protocols/unstable/xdg-decoration/xdg-decoration-unstable-v1.xml
TEXT_INPUT_XML := /usr/share/wayland-protocols/unstable/text-input/text-input-unstable-v3.xml
VIEWPORTER_XML := /usr/share/wayland-protocols/stable/viewporter/viewporter.xml
FRAC_SCALE_XML := /usr/share/wayland-protocols/staging/fractional-scale/fractional-scale-v1.xml

GEN_DIR := build/gen
GEN_HDRS := $(GEN_DIR)/xdg-shell-client-protocol.h $(GEN_DIR)/xdg-decoration-client-protocol.h $(GEN_DIR)/text-input-unstable-v3-client-protocol.h $(GEN_DIR)/viewporter-client-protocol.h $(GEN_DIR)/fractional-scale-v1-client-protocol.h
GEN_SRCS := $(GEN_DIR)/xdg-shell-client-protocol.c $(GEN_DIR)/xdg-decoration-client-protocol.c $(GEN_DIR)/text-input-unstable-v3-client-protocol.c $(GEN_DIR)/viewporter-client-protocol.c $(GEN_DIR)/fractional-scale-v1-client-protocol.c

GUI_SRCS := src/app.c src/wayland.c src/ui.c src/main.c
ALL_SRCS := $(CORE_SRCS) $(GUI_SRCS)
PLUGIN_SRCS := $(CORE_SRCS) src/app.c src/ui.c src/mpv_plugin.c

REL_OBJS := $(patsubst %.c,build/release/%.o,$(ALL_SRCS) $(GEN_SRCS))
DBG_OBJS := $(patsubst %.c,build/debug/%.o,$(ALL_SRCS) $(GEN_SRCS))
PLG_OBJS := $(patsubst %.c,build/plugin/%.o,$(PLUGIN_SRCS))
TST_OBJS := $(patsubst %.c,build/debug/%.o,$(CORE_SRCS)) build/test/tests/test_runner.o

release: tuitube tuitube.so

plugin: tuitube.so

debug: tuitube-debug

tuitube: $(REL_OBJS)
	$(CC) $(CFLAGS_RELEASE) -flto=auto -Wl,--gc-sections -s -o $@ $^ $(PKG_LIBS)

tuitube.so: $(PLG_OBJS)
	$(CC) $(PLUGIN_CFLAGS) -flto=auto -Wl,--gc-sections -s -shared -o $@ $^ $(PLUGIN_LIBS)

tuitube-debug: $(DBG_OBJS)
	$(CC) $(CFLAGS_DEBUG) $(LDFLAGS_DEBUG) -o $@ $^ $(PKG_LIBS)

build/test_runner: $(TST_OBJS)
	$(CC) $(CFLAGS_DEBUG) $(LDFLAGS_DEBUG) -o $@ $^ $(PKG_LIBS)

REGRESSION_SRCS := tests/test_ui_regressions.c tests/test_history_controller.c tests/test_shorts_policy.c tests/test_mpv_import.c tests/test_http_dispatch.c tests/test_process_regressions.c tests/test_idle_wait.c tests/test_channel_browser.c
REGRESSION_BINS := $(patsubst tests/%.c,build/%,$(REGRESSION_SRCS))
REGRESSION_FLAGS := $(CFLAGS_DEBUG) -D_XOPEN_SOURCE=700 -UNDEBUG -ffunction-sections -fdata-sections

build/test_ui_regressions: build/regression/tests/test_ui_regressions.o build/regression/src/model.o build/regression/src/util.o build/regression/src/config.o build/regression/src/player.o build/regression/src/innertube.o
	$(CC) $(LDFLAGS_DEBUG) -Wl,--gc-sections -o $@ $^ $(PLUGIN_LIBS)

build/test_idle_wait: build/regression/tests/test_idle_wait.o
	$(CC) $(LDFLAGS_DEBUG) -o $@ $^

build/regression/tests/test_idle_wait.o: src/wayland_wait.inc src/win32_wait.inc
build/release/src/wayland.o build/debug/src/wayland.o: src/wayland_wait.inc

# Optional, unsanitized timings; never reuse regression or production objects.
PERF_SRCS := tests/test_ui_regressions.c src/model.c src/util.c src/config.c src/player.c src/innertube.c
PERF_OBJS := $(patsubst %.c,build/perf/%.o,$(PERF_SRCS))
PERF_FLAGS := $(CFLAGS_RELEASE) -D_XOPEN_SOURCE=700 -UNDEBUG
.PHONY: bench-ui-text
build/bench_ui_text: $(PERF_OBJS)
	$(CC) $(PERF_FLAGS) -Wl,--gc-sections -o $@ $^ $(PLUGIN_LIBS)

build/perf/tests/test_ui_regressions.o: src/ui.c src/mpv_plugin.c
build/perf/%.o: %.c $(GEN_HDRS) | $(VERSION_FILE)
	@mkdir -p $(dir $@)
	$(CC) $(PERF_FLAGS) -MMD -MP -c -o $@ $<

-include $(PERF_OBJS:.o=.d)
bench-ui-text: build/bench_ui_text
	./build/bench_ui_text --bench-text

build/test_history_controller: build/regression/tests/test_history_controller.o build/regression/src/model.o build/regression/src/util.o build/regression/src/config.o build/regression/src/player.o build/regression/src/history_store.o build/regression/src/innertube.o build/regression/src/sponsorblock.o build/regression/src/image.o
	$(CC) $(LDFLAGS_DEBUG) -Wl,--gc-sections -o $@ $^ $(PLUGIN_LIBS)

build/test_channel_browser: build/regression/tests/test_channel_browser.o build/regression/src/model.o build/regression/src/util.o build/regression/src/config.o build/regression/src/player.o build/regression/src/history_store.o build/regression/src/innertube.o build/regression/src/sponsorblock.o
	$(CC) $(LDFLAGS_DEBUG) -Wl,--gc-sections -o $@ $^ $(PLUGIN_LIBS)

build/test_shorts_policy: build/regression/tests/test_shorts_policy.o build/regression/src/model.o build/regression/src/util.o build/regression/src/config.o build/regression/src/player.o build/regression/src/history_store.o build/regression/src/innertube.o
	$(CC) $(LDFLAGS_DEBUG) -Wl,--gc-sections -o $@ $^ $(PLUGIN_LIBS)

build/test_mpv_import: build/regression/tests/test_mpv_import.o build/regression/src/model.o build/regression/src/util.o build/regression/src/config.o build/regression/src/player.o build/regression/src/history_store.o build/regression/src/innertube.o build/regression/src/sponsorblock.o
	$(CC) $(LDFLAGS_DEBUG) -Wl,--gc-sections -o $@ $^ $(PLUGIN_LIBS)

build/test_process_regressions: build/regression/tests/test_process_regressions.o build/regression/src/config.o build/regression/src/model.o
	$(CC) $(LDFLAGS_DEBUG) -Wl,--gc-sections -o $@ $^ $(PLUGIN_LIBS)

build/regression/tests/test_process_regressions.o: src/util.c src/player.c

build/test_http_dispatch: build/regression/tests/test_http_dispatch.o build/regression/src/util.o
	$(CC) $(LDFLAGS_DEBUG) -Wl,--gc-sections -o $@ $^ $(PLUGIN_LIBS)

build/regression/tests/test_ui_regressions.o: src/ui.c src/mpv_plugin.c
build/regression/tests/test_history_controller.o: src/app.c
build/regression/tests/test_channel_browser.o: src/app.c
build/regression/tests/test_shorts_policy.o: src/app.c
build/regression/tests/test_mpv_import.o: src/app.c src/mpv_plugin.c
build/regression/tests/test_http_dispatch.o: src/http.c

build/regression/%.o: %.c | $(VERSION_FILE)
	@mkdir -p $(dir $@)
	$(CC) $(REGRESSION_FLAGS) -MMD -MP -c -o $@ $<

-include $(wildcard build/regression/tests/*.d build/regression/src/*.d)

.PHONY: test-safety
SAFETY_FLAGS := $(CFLAGS_DEBUG) -ffunction-sections -fdata-sections
build/safety/model.o: src/model.c src/model.h
	@mkdir -p $(dir $@)
	$(CC) $(SAFETY_FLAGS) -MMD -MP -Dtt_strdup=safety_strdup -c -o $@ $<

build/safety/ui.o: src/ui.c src/ui.h $(GEN_HDRS)
	@mkdir -p $(dir $@)
	$(CC) $(SAFETY_FLAGS) -MMD -MP -Dcalloc=safety_calloc -c -o $@ $<

build/safety/test_safety.o: tests/test_safety.c src/http.c src/image.c
	@mkdir -p $(dir $@)
	$(CC) $(SAFETY_FLAGS) -MMD -MP -c -o $@ $<

build/safety/%.o: src/%.c
	@mkdir -p $(dir $@)
	$(CC) $(SAFETY_FLAGS) -MMD -MP -c -o $@ $<

-include $(wildcard build/safety/*.d)

build/test_safety: build/safety/test_safety.o build/safety/model.o build/safety/ui.o build/safety/util.o build/safety/config.o
	$(CC) $(LDFLAGS_DEBUG) -Wl,--gc-sections -o $@ $^ $(PKG_LIBS)

test-safety: build/test_safety
	ASAN_OPTIONS=detect_leaks=1:halt_on_error=1 UBSAN_OPTIONS=halt_on_error=1 ./build/test_safety

test: build/test_runner tuitube.so $(REGRESSION_BINS)
	./build/test_runner
	./build/test_ui_regressions
	./build/test_history_controller
	./build/test_channel_browser
	./build/test_shorts_policy
	./build/test_mpv_import
	./build/test_http_dispatch
	./build/test_process_regressions
	./build/test_idle_wait
	@ulimit -c 0; if ./build/test_mpv_import --assert-failure >/dev/null 2>&1; then echo "Assertions disabled"; exit 1; fi
	nm -D --defined-only ./tuitube.so | grep -q ' mpv_open_cplugin$$'
	! readelf -d ./tuitube.so | grep -qE 'NEEDED.*(libmpv|libwayland)'

lint: $(GEN_HDRS) $(VERSION_FILE)
	$(CC) $(REGRESSION_FLAGS) -Werror -fsyntax-only $(REGRESSION_SRCS)
	$(CC) $(CFLAGS_BASE) -fsyntax-only -Wall -Wextra -Wpedantic -Werror $(ALL_SRCS) tests/test_runner.c
	$(CC) $(PLUGIN_CFLAGS) -fsyntax-only -Wall -Wextra -Wpedantic -Werror src/mpv_plugin.c

$(GEN_DIR)/xdg-shell-client-protocol.h: $(XDG_SHELL_XML)
	@mkdir -p $(dir $@)
	$(WAYLAND_SCANNER) client-header $< $@

$(GEN_DIR)/xdg-shell-client-protocol.c: $(XDG_SHELL_XML)
	@mkdir -p $(dir $@)
	$(WAYLAND_SCANNER) private-code $< $@

$(GEN_DIR)/xdg-decoration-client-protocol.h: $(XDG_DECO_XML)
	@mkdir -p $(dir $@)
	$(WAYLAND_SCANNER) client-header $< $@

$(GEN_DIR)/xdg-decoration-client-protocol.c: $(XDG_DECO_XML)
	@mkdir -p $(dir $@)
	$(WAYLAND_SCANNER) private-code $< $@

$(GEN_DIR)/text-input-unstable-v3-client-protocol.h: $(TEXT_INPUT_XML)
	@mkdir -p $(dir $@)
	$(WAYLAND_SCANNER) client-header $< $@

$(GEN_DIR)/text-input-unstable-v3-client-protocol.c: $(TEXT_INPUT_XML)
	@mkdir -p $(dir $@)
	$(WAYLAND_SCANNER) private-code $< $@

$(GEN_DIR)/viewporter-client-protocol.h: $(VIEWPORTER_XML)
	@mkdir -p $(dir $@)
	$(WAYLAND_SCANNER) client-header $< $@

$(GEN_DIR)/viewporter-client-protocol.c: $(VIEWPORTER_XML)
	@mkdir -p $(dir $@)
	$(WAYLAND_SCANNER) private-code $< $@

$(GEN_DIR)/fractional-scale-v1-client-protocol.h: $(FRAC_SCALE_XML)
	@mkdir -p $(dir $@)
	$(WAYLAND_SCANNER) client-header $< $@

$(GEN_DIR)/fractional-scale-v1-client-protocol.c: $(FRAC_SCALE_XML)
	@mkdir -p $(dir $@)
	$(WAYLAND_SCANNER) private-code $< $@

build/release/%.o: %.c $(GEN_HDRS) | $(VERSION_FILE)
	@mkdir -p $(dir $@)
	$(CC) $(CFLAGS_RELEASE) -MMD -MP -c -o $@ $<

build/debug/%.o: %.c $(GEN_HDRS) | $(VERSION_FILE)
	@mkdir -p $(dir $@)
	$(CC) $(CFLAGS_DEBUG) -MMD -MP -c -o $@ $<

build/plugin/%.o: %.c | $(VERSION_FILE)
	@mkdir -p $(dir $@)
	$(CC) $(PLUGIN_CFLAGS) -MMD -MP -c -o $@ $<

build/test/%.o: %.c | $(VERSION_FILE)
	@mkdir -p $(dir $@)
	$(CC) $(CFLAGS_DEBUG) -MMD -MP -c -o $@ $<

-include $(REL_OBJS:.o=.d) $(DBG_OBJS:.o=.d) $(PLG_OBJS:.o=.d) $(TST_OBJS:.o=.d)

endif

# Shared by both the Windows and Linux branches above: every object rule lists
# $(VERSION_FILE) as an order-only prerequisite, so this rule must exist for
# both TARGET_OS variants.
$(VERSION_FILE): FORCE
	@mkdir -p $(dir $@)
	@printf '#define TT_VERSION "%s"\n' '$(TT_VERSION)' > $@.tmp.$$$$ && \
		{ cmp -s $@.tmp.$$$$ $@ || mv -f $@.tmp.$$$$ $@; } && rm -f $@.tmp.$$$$

FORCE:

clean:
	rm -rf build tuitube tuitube-debug tuitube.so tuitube.exe tuitube-debug.exe tuitube.dll tuitube-plugin.dll dist
