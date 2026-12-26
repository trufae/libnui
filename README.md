# libnui

C11 port of aholyc's `lib/ui`. Include `src/nui.h` and link the static archive
plus the platform libraries listed below.

See the [widget inventory and portability audit](WIDGETS.md) for supported operations,
backend differences and proposed additions.

## Build with cfpkg

Use a version of `cfpkg` with native C feature support. Cocoa is the default.
Select exactly one of `cocoa`, `gtk4`, `win32`, `term`, `sdl` or `libvtk` at compile
time. Use `-nf` to switch backends. It combines `-n` (disable defaults)
and `-f` (enable a feature).

```sh
cfpkg test
cfpkg test -nf term
cfpkg test -nf sdl
cfpkg build --lib -nf gtk4
```

Pass the same feature options to each command. The dev build writes
`target/host/dev/lib/libnui.a` and replaces it when you switch backends.
For `libvtk`, build the V toolkit first as described below. Set `VTK_DIR`
to an absolute checkout path if you run the demo outside the project root.

## Build with Make

Run `make` for the native backend and `make test` for the core tests and a
short, self-closing widget demo. `make smoke` just builds the demo.
Make writes the archive to `build/<backend>/libnui.a`.

| Build | Dependencies and link flags |
| --- | --- |
| `make BACKEND=cocoa` (macOS) | `-framework AppKit -framework CoreGraphics -lobjc` |
| `make BACKEND=gtk4` (other Unix) | GTK 4.10 or later, `pkg-config --libs gtk4` |
| `make BACKEND=win32` (Windows) | MinGW, `-luser32 -lgdi32 -lcomctl32 -lcomdlg32` |
| `make BACKEND=sdl` | SDL 3.2 or later, `pkg-config --libs sdl3` |
| `make BACKEND=term` (POSIX terminal) | ncurses, `pkg-config --libs ncursesw` or `-lncurses` |
| `make BACKEND=libvtk` (POSIX terminal) | V toolkit C API, `-L../vtk/build -lvtk` |

For Windows cross-builds set `CC=x86_64-w64-mingw32-gcc` and
`AR=x86_64-w64-mingw32-ar`.

## SDL consoles and embedded displays

```sh
make BACKEND=sdl smoke
./build/sdl/smoke
SDL_VIDEO_DRIVER=dummy make BACKEND=sdl test
```

SDL draws a single scrollable page with a mint focus outline. It scales in
integer steps, uses the built-in bitmap font and can fall back to software
rendering. The event loop sleeps between input, redraws and timers. Try a
320 x 240 window for a handheld layout. The demo stays open until you
choose Close, press Escape or use the controller's back action.

| Gamepad | Keyboard | Action |
| --- | --- | --- |
| D-pad or left stick | Arrows | Move focus, change a value with left/right, select list rows with up/down |
| Shoulders | Shift-Tab / Tab | Previous / next control, including out of a list |
| South (A) | Enter | Activate a control. On a field, A opens the on-screen keyboard and Enter submits or inserts a newline |
| East (B) | Escape | Close keyboard or menu, cancel a dialog, or exit |
| West (X) | Backspace | Delete the previous character |
| North (Y) | F2 | Open the focused control's context menu |
| Start | F10 | Open application menus |

On the on-screen keyboard, use Aa for case, Sp for space, NL for newline,
OK to submit and X to close. Mouse input supports clicking, slider drags,
wheel scrolling and right-click menus. Unmapped joysticks use the first
two axes, hat and SDL gamepad button numbers (0 accepts, 1 goes back).

For GPIO buttons, encoders or another controller, include
[`nui_sdl.h`](src/nui_sdl.h) and post one action per step. For example,
a rotary encoder can send `nui_sdl_post(clockwise ? NUI_SDL_NEXT : NUI_SDL_PREVIOUS)`
and `nui_sdl_post(NUI_SDL_ACCEPT)` on press. The function queues an SDL
event and returns false on failure. Device threads can post after
`nui_init` and until the main loop exits. Keep widget calls on the UI thread.

The font displays printable ASCII. Other UTF-8 characters are retained in
fields and shown as question marks. Long captions clip to available space.
Split panes use fixed boxes and scroll wrappers share page scrolling.
File and color dialogs take a path or six hexadecimal digits. SDL owns
the event loop for this backend.

## Terminal apps

```sh
make BACKEND=term test
./build/term/smoke
```

The first command checks callbacks and runs a timed demo. The second keeps
the demo open. Try editing the text, toggling the canvas, or changing the
percentage to update the progress bar.

### Native libvtk controls

`libvtk` links to the V toolkit in `../vtk`. Build its shared library once
if needed. The native test checks the actual VTK handles and dispatches
input through the VTK C API.

```sh
make -C ../vtk lib
make BACKEND=libvtk test
./build/libvtk/smoke
```

Set `VTK_DIR` to another checkout or `VTK_LIBDIR` to another shared library
directory. The Makefile embeds that directory in the demo's runtime search
path. Use Tab to move focus, Space to toggle the checkbox, and F10 to
open the Demo menu. Choose Close to quit.

VTK creates each control with its parent, so `nui_show` builds the native
window, boxes, labels, buttons, entries, checkboxes and menus. Only
`nui_canvas_new` creates a VTK canvas. VTK drives editing, focus, layout,
timers and dialogs.

The C bindings expose fewer controls than the V toolkit. Multiline fields
use one entry per line. Enter adds a line below the current one. Tables
and trees use selectable button rows, numeric controls use minus and plus
buttons, and choices use VTK list dialogs. Changing visibility or adding
controls after showing a window rebuilds that window and can reset focus
and placement.

### ncurses shortcuts

`term` fills the terminal with one page and follows its size.

| Keys | Action |
| --- | --- |
| Tab, Shift-Tab | Move focus forward or back, scrolling the page as needed |
| Enter, Space | Activate a button or toggle a checkbox |
| Arrows, Home, End | Move the cursor or change a value |
| Page Up, Page Down | Move by a page in tables and trees |
| Backspace, Delete | Remove the character before or after the cursor |
| Ctrl-A, Ctrl-E | Move to the start or end of the line |
| Ctrl-U, Ctrl-K | Delete to the start or end of the line |
| F10, F2 | Open app commands or the focused control's menu |
| Esc | Cancel a prompt or menu, or exit the demo |

Click in a field to place the cursor or click a list row to select it.
Enter submits a single-line field when a handler is registered and otherwise
moves to the next control. In a multiline field it inserts a newline.
With redirected input or output, tests can run without a terminal.

After building, run `python3 tests/term.py` or `python3 tests/term.py libvtk`
for interactive checks in a pseudo-terminal.

## Example

```c
#include "nui.h"

static void close_window(nui_ctl *button, void *window) {
  nui_window_close(window);
}

int main(void) {
  nui_init();
  nui_ctl *window = nui_window_new("Hello", 480, 320);
  nui_ctl *box = nui_box_new(true);
  nui_ctl *button = nui_button_new("Close");
  nui_on_click(button, close_window, window);
  nui_box_add(box, button);
  nui_window_set_child(window, box);
  nui_show(window);
  nui_main();
  return 0;
}
```

Pass every argument explicitly, including `NULL` for unused callback data.
Use `free()` on strings returned by text getters, file selection and prompts.
Cell callbacks return borrowed text. Controls are opaque and the registry
lives for the process lifetime. Use the UI thread for toolkit calls.

As in the original, GTK tables use a grid and return -1 for selection.
Win32 uses ANSI controls and a limited box layout. Cocoa grids append
cells in creation order.
