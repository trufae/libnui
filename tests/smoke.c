#include "nui.h"
#include "backend.h"
#if NUI_BACKEND == NUI_TERM || NUI_BACKEND == NUI_LIBVTK
#include <unistd.h>
#endif
#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static void field(nui_ctl *box, const char *label, nui_ctl *control, bool demo) {
  if (demo) {
    nui_ctl *row = nui_box_new(false);
    nui_box_add(row, nui_label_new(label));
    nui_expand(control, true);
    nui_box_add(box, row);
    box = row;
  }
  nui_box_add(box, control);
}

static void update_progress(nui_ctl *spin, void *progress) {
  nui_progress_set(progress, nui_spin_value(spin));
}

static void toggle_canvas(nui_ctl *checkbox, void *canvas) {
  nui_set_visible(canvas, nui_checkbox_checked(checkbox));
}

static int queued;
static void check(nui_ctl *c, void *data) {
  assert(c && data == &queued);
  queued++;
}
static void finish(nui_ctl *control, void *data) {
  assert(control && queued == 1);
#if NUI_BACKEND != NUI_TERM && NUI_BACKEND != NUI_LIBVTK
  // Cocoa can terminate the process on last window close.
  puts("event loop passed");
  fflush(stdout);
#endif
  nui_window_close(data);
}
static const char *cell(nui_ctl *table, int64_t row, int64_t col, void *data) {
  assert(table && row >= 0 && col == 0);
  return data;
}
static void draw(nui_ctl *canvas, void *data) {
  nui_set_color(0, 0.5, 1);
  nui_fill_rect(1, 1, 16, 16);
  nui_line(0, 0, 40, 40);
}
int main(int argc, char **argv) {
  bool automatic = argc == 2 && !strcmp(argv[1], "--auto");
  if (argc > 1 && !automatic) {
    fprintf(stderr, "usage: %s [--auto]\n", argv[0]);
    return 1;
  }
#if NUI_BACKEND == NUI_TERM || NUI_BACKEND == NUI_LIBVTK
  if (!isatty(STDIN_FILENO) || !isatty(STDOUT_FILENO)) {
    puts("Running headless. Run in a terminal to see the widgets.");
    automatic = true;
  }
#elif NUI_BACKEND != NUI_SDL
  automatic = true;
#endif
  nui_init();
#if NUI_BACKEND == NUI_SDL
  nui_ctl *w = nui_window_new("libnui smoke", 720, 800);
#else
  nui_ctl *w = nui_window_new("libnui smoke", 480, 480);
#endif
  nui_ctl *box = nui_box_new(true);
  if (!automatic) {
    nui_ctl *close = nui_button_new("Close");
    nui_on_click(close, finish, w);
    nui_box_add(box, close);
  }
  nui_ctl *entry = nui_entry_new("old");
  nui_entry_set_text(entry, "hello");
  char *s = nui_entry_text(entry);
  assert(!strcmp(s, "hello"));
  free(s);
  field(box, "Text", entry, !automatic);
  nui_ctl *multi = nui_multiline_new("");
  nui_multiline_set_text(multi, "one\ntwo");
  s = nui_multiline_text(multi);
  assert(!strcmp(s, "one\ntwo"));
  free(s);
  field(box, "Notes", multi, !automatic);
  nui_ctl *checkbox = nui_checkbox_new("Show canvas", true);
  assert(nui_checkbox_checked(checkbox));
  nui_box_add(box, checkbox);
  nui_ctl *combo = nui_combo_new();
  nui_combo_add(combo, "one");
  nui_combo_add(combo, "two");
  nui_combo_set_selected(combo, 1);
  assert(nui_combo_selected(combo) == 1);
  nui_combo_clear(combo);
  assert(nui_combo_selected(combo) == -1);
  nui_combo_add(combo, "one");
  nui_combo_add(combo, "two");
  nui_combo_set_selected(combo, 1);
  field(box, "Choice", combo, !automatic);
  nui_ctl *spin = nui_spin_new(0, 100);
  nui_spin_set_value(spin, 42);
  assert(nui_spin_value(spin) == 42);
  field(box, "Percent", spin, !automatic);
  if (!automatic) {
    nui_ctl *progress = nui_progress_new();
    update_progress(spin, progress);
    nui_on_change(spin, update_progress, progress);
    field(box, "Progress", progress, true);
    nui_box_add(box, nui_separator_new());
    nui_menu_item(nui_menu_new("Demo"), "Close", finish, w);
  }
  nui_ctl *table = nui_table_new(cell, "row");
  nui_table_column(table, "column");
  nui_table_set_rows(table, 2);
  nui_ctl *views = box;
  if (!automatic) {
    views = nui_box_new(false);
    nui_box_add(box, views);
  }
  nui_box_add(views, table);
  nui_ctl *tree = nui_tree_new();
  nui_tree_add(tree, nui_tree_add(tree, NULL, "root"), "child");
  nui_box_add(views, tree);
  nui_ctl *canvas = nui_canvas_new(80, 48, draw, NULL);
  nui_on_change(checkbox, toggle_canvas, canvas);
  nui_box_add(box, canvas);
  nui_window_set_child(w, box);
  if (!getenv("NUI_TEST_HIDDEN"))
    nui_show(w);
  nui_queue_main(check, &queued);
  if (automatic)
    nui_timer(500, finish, w);
  nui_main();
#if NUI_BACKEND == NUI_TERM || NUI_BACKEND == NUI_LIBVTK
  // Print after the backend restores the original terminal screen.
  assert(queued == 1);
  puts("event loop passed");
#endif
  return 0;
}
