ifeq ($(OS),Windows_NT)
BACKEND ?= win32
else ifeq ($(shell uname -s),Darwin)
BACKEND ?= cocoa
else
BACKEND ?= gtk4
endif

OUT = build/$(BACKEND)
LIB = $(OUT)/libnui.a
CFLAGS ?= -O2 -Wall
FLAGS = -std=c11 -Isrc $(CPPFLAGS) $(CFLAGS)
ifeq ($(BACKEND),cocoa)
FLAGS += -DNUI_BACKEND=NUI_COCOA
LIBS = -framework AppKit -framework CoreGraphics -lobjc
else ifeq ($(BACKEND),gtk4)
FLAGS += -DNUI_BACKEND=NUI_GTK4 $(shell pkg-config --cflags gtk4) -Wno-deprecated-declarations
LIBS = $(shell pkg-config --libs gtk4)
else ifeq ($(BACKEND),win32)
FLAGS += -DNUI_BACKEND=NUI_WIN32
LIBS = -luser32 -lgdi32 -lcomctl32 -lcomdlg32
EXE = .exe
else ifeq ($(BACKEND),sdl)
FLAGS += -DNUI_BACKEND=NUI_SDL $(shell pkg-config --cflags sdl3)
LIBS = $(shell pkg-config --libs sdl3)
else ifeq ($(BACKEND),term)
FLAGS += -DNUI_BACKEND=NUI_TERM
LIBS = $(shell pkg-config --libs ncursesw 2>/dev/null || echo -lncurses)
else ifeq ($(BACKEND),libvtk)
VTK_DIR ?= ../vtk
VTK_LIBDIR ?= $(abspath $(VTK_DIR)/build)
FLAGS += -DNUI_BACKEND=NUI_LIBVTK -I"$(VTK_DIR)/include"
LIBS = -L"$(VTK_LIBDIR)" -Wl,-rpath,"$(VTK_LIBDIR)" -lvtk
else
$(error BACKEND must be cocoa, gtk4, win32, term, sdl or libvtk)
endif

.PHONY: all smoke test clean
all: $(LIB)

$(OUT):
	mkdir -p $@

$(OUT)/term.o: src/terminal.inc src/widgets.inc
$(OUT)/sdl.o: src/widgets.inc src/nui_sdl.h
ifeq ($(BACKEND),sdl)
$(OUT)/input: tests/sdl.c $(LIB)
	$(CC) $(FLAGS) $(LDFLAGS) $^ $(LIBS) $(LDLIBS) -o $@

.PHONY: test-input
test-input: $(OUT)/input
	$(OUT)/input

test: test-input
endif
ifeq ($(BACKEND),libvtk)
$(OUT)/libvtk.o: $(VTK_DIR)/include/vtk.h
$(OUT)/native: tests/libvtk.c $(LIB)
	$(CC) $(FLAGS) $(LDFLAGS) $^ $(LIBS) $(LDLIBS) -o $@

.PHONY: test-native
test-native: $(OUT)/native
	$(OUT)/native

test: test-native
endif

$(OUT)/%.o: src/%.c src/nui.h src/internal.h src/backend.h | $(OUT)
	$(CC) $(FLAGS) -c $< -o $@

$(LIB): $(OUT)/nui.o $(OUT)/$(BACKEND).o
	rm -f $@
	$(AR) rcs $@ $^

$(OUT)/smoke$(EXE): tests/smoke.c $(LIB)
	$(CC) $(FLAGS) $(LDFLAGS) $^ $(LIBS) $(LDLIBS) -o $@

smoke: $(OUT)/smoke$(EXE)
$(OUT)/core$(EXE): tests/core.c $(OUT)/nui.o
	$(CC) $(FLAGS) $(LDFLAGS) $^ -o $@

$(OUT)/controls$(EXE): tests/controls.c $(LIB)
	$(CC) $(FLAGS) $(LDFLAGS) $^ $(LIBS) $(LDLIBS) -o $@

.PHONY: test-controls
test-controls: $(OUT)/controls$(EXE)
	$(OUT)/controls$(EXE)

test: smoke $(OUT)/core$(EXE) test-controls
	$(OUT)/core$(EXE)
	$(OUT)/smoke$(EXE) --auto

clean:
	rm -rf build
