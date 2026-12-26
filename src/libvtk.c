#define _XOPEN_SOURCE 700
#include "internal.h"
#if NUI_BACKEND == NUI_LIBVTK
#include <limits.h>
#include <locale.h>
#include <unistd.h>
#include <vtk.h>
#include <wchar.h>

// VTK requires a parent at construction. Keep the requested properties until
// show, then create each control with its actual parent. native is borrowed.
typedef struct {
  char *text;
  int64_t value, low, high;
  bool vertical, disabled, inactive, hidden, secret, readonly, expand, dirty;
  nui_ctl *owner;
  vtk_control *caption, **lines;
  size_t count, focus_line;
} widget;
static vtk_app *app;
static nui_ctl *current;
static widget *state(nui_ctl *c) { return c->model; }
static void changed(vtk_control *ctl, void *data);

static void refresh_value(nui_ctl *c);
static void rebuild(nui_ctl *c) {
  if (state(c)->owner)
    state(state(c)->owner)->dirty = true;
}
static void set_text(nui_ctl *c, const char *s) {
  widget *v = state(c);
  free(v->text);
  v->text = nui_copy(s ? s : "");
  if (!c->native)
    return;
  if (c->kind == NUI_MULTILINE)
    rebuild(c);
  else if (v->secret)
    refresh_value(c);
  else
    vtk_control_set_text(c->native, v->text);
}
static nui_ctl *control(int kind, const char *s) {
  nui_ctl *c = nui_ctl_new(kind, NULL);
  c->model = calloc(1, sizeof(widget));
  if (!c->model)
    abort();
  set_text(c, s);
  return c;
}
static void add(nui_ctl *p, nui_ctl *c) {
  nui_kid_add(p, c);
  rebuild(p);
}
void nui_init(void) {
  setlocale(LC_CTYPE, "");
  app = vtk_app_new();
  vtk_app_set_desktop(app, false);
}
void nui_quit(void) { vtk_app_quit(app); }
void nui_window_close(nui_ctl *w) {
  if (w->native)
    vtk_window_close(app, w->native);
}
nui_ctl *nui_window_new(const char *title, int64_t w, int64_t h) {
  nui_ctl *win = control(NUI_WINDOW, title);
  win->w = w;
  win->h = h;
  current = win;
  return win;
}
void nui_window_set_child(nui_ctl *w, nui_ctl *c) { add(w, c); }
nui_ctl *nui_box_new(bool vertical) {
  nui_ctl *c = control(NUI_BOX, NULL);
  state(c)->vertical = vertical;
  return c;
}
void nui_box_add(nui_ctl *p, nui_ctl *c) { add(p, c); }
nui_ctl *nui_split_new(bool vertical) { return nui_box_new(vertical); }
void nui_split_add(nui_ctl *p, nui_ctl *c) { add(p, c); }
nui_ctl *nui_grid_new(void) { return control(NUI_GRID, NULL); }
void nui_grid_add(nui_ctl *p, nui_ctl *c, int64_t col, int64_t row) {
  if (col < 0 || row < 0)
    return;
  c->col = col;
  c->row = row;
  nui_ctl **link = &p->kids;
  while (*link &&
         ((*link)->row < row || ((*link)->row == row && (*link)->col < col)))
    link = &(*link)->sib;
  c->sib = *link;
  *link = c;
  rebuild(p);
}
nui_ctl *nui_group_new(const char *s) { return control(NUI_GROUP, s); }
void nui_group_set_child(nui_ctl *p, nui_ctl *c) { add(p, c); }
nui_ctl *nui_scroll_new(nui_ctl *c) {
  nui_ctl *p = nui_box_new(true);
  add(p, c);
  return p;
}
nui_ctl *nui_label_new(const char *s) { return control(NUI_LABEL, s); }
void nui_label_set_text(nui_ctl *c, const char *s) { set_text(c, s); }
nui_ctl *nui_button_new(const char *s) { return control(NUI_BUTTON, s); }
void nui_button_set_text(nui_ctl *button, const char *text) {
  set_text(button, text);
}

nui_ctl *nui_entry_new(const char *s) { return control(NUI_ENTRY, s); }
nui_ctl *nui_password_new(const char *s) {
  nui_ctl *c = nui_entry_new(s);
  state(c)->secret = true;
  return c;
}
static char *read_text(vtk_control *native) {
  size_t size = vtk_control_copy_text(native, NULL, 0) + 1;
  char *s = malloc(size);
  if (!s)
    abort();
  vtk_control_copy_text(native, s, size);
  return s;
}
char *nui_entry_text(nui_ctl *c) {
  widget *v = state(c);
  if (c->native && !v->secret && !v->inactive && c->kind == NUI_ENTRY)
    return read_text(c->native);
  return nui_copy(v->text);
}
void nui_entry_set_text(nui_ctl *c, const char *s) { set_text(c, s); }
nui_ctl *nui_multiline_new(const char *s) { return control(NUI_MULTILINE, s); }
void nui_multiline_set_editable(nui_ctl *c, bool on) {
  state(c)->readonly = !on;
  rebuild(c);
}
char *nui_multiline_text(nui_ctl *c) { return nui_entry_text(c); }
void nui_multiline_set_text(nui_ctl *c, const char *s) { set_text(c, s); }
nui_ctl *nui_checkbox_new(const char *s, bool checked) {
  nui_ctl *c = control(NUI_CHECKBOX, s);
  state(c)->value = checked;
  return c;
}
bool nui_checkbox_checked(nui_ctl *c) {
  return c->native && !state(c)->inactive ? vtk_control_checked(c->native)
                                          : state(c)->value;
}
void nui_checkbox_set_checked(nui_ctl *c, bool checked) {
  widget *v = state(c);
  v->value = checked;
  if (c->native && !v->inactive) {
    // VTK calls the change handler synchronously.
    vtk_control_on_change(c->native, NULL, NULL);
    vtk_control_set_checked(c->native, checked);
    vtk_control_on_change(c->native, changed, c);
  }
}

static nui_ctl *range_control(int kind, int64_t min, int64_t max) {
  nui_ctl *c = control(kind, NULL);
  widget *v = state(c);
  v->value = v->low = min;
  v->high = max;
  return c;
}
nui_ctl *nui_slider_new(int64_t min, int64_t max) {
  return range_control(NUI_SLIDER, min, max);
}
int64_t nui_slider_value(nui_ctl *c) { return state(c)->value; }
void nui_slider_set_value(nui_ctl *s, int64_t value) {
  widget *v = state(s);
  v->value = value < v->low ? v->low : value > v->high ? v->high : value;
  refresh_value(s);
}

nui_ctl *nui_spin_new(int64_t min, int64_t max) {
  return range_control(NUI_SPIN, min, max);
}
int64_t nui_spin_value(nui_ctl *c) { return state(c)->value; }
void nui_spin_set_value(nui_ctl *c, int64_t n) {
  state(c)->value = n;
  refresh_value(c);
}
nui_ctl *nui_progress_new(void) { return range_control(NUI_PROGRESS, 0, 100); }
void nui_progress_set(nui_ctl *c, int64_t n) { nui_spin_set_value(c, n); }
nui_ctl *nui_separator_new(void) { return control(NUI_SEP, NULL); }
void nui_focus(nui_ctl *c) {
  widget *v = state(c);
  if (!c->native || v->inactive || v->hidden || v->readonly)
    return;
  vtk_control *target = c->native;
  switch (c->kind) {
  case NUI_TABLE:
  case NUI_TREE:
  case NUI_MULTILINE:
    if (!v->count)
      return;
    target =
        v->lines[v->value >= 0 && (size_t)v->value < v->count ? v->value : 0];
    break;
  case NUI_TAB:
    target = v->caption;
    break;
  case NUI_SPIN:
  case NUI_SLIDER:
    target = c->view;
    break;
  case NUI_BUTTON:
  case NUI_CHECKBOX:
  case NUI_ENTRY:
  case NUI_RADIO:
  case NUI_COMBO:
  case NUI_CANVAS:
    break;
  default:
    return;
  }
  if (target)
    vtk_app_set_focus(app, target);
}

void nui_enable(nui_ctl *c, bool on) {
  state(c)->disabled = !on;
  rebuild(c);
}
void nui_expand(nui_ctl *c, bool on) {
  state(c)->expand = on;
  if (c->native)
    vtk_control_set_expand(c->native, on);
}
void nui_set_visible(nui_ctl *c, bool on) {
  if (state(c)->hidden != !on) {
    state(c)->hidden = !on;
    rebuild(c);
  }
}
nui_ctl *nui_statusbar_new(const char *s) { return control(NUI_STATUS, s); }
void nui_status_set(nui_ctl *c, const char *s) { set_text(c, s); }
static nui_ctl *choice(int kind) { return range_control(kind, -1, -1); }
static void item(nui_ctl *p, nui_ctl *c) {
  add(p, c);
  widget *v = state(p);
  v->high++;
  v->low = 0;
  if (v->value < 0)
    v->value = 0;
}
static nui_ctl *selected(nui_ctl *c) { return nui_kid_at(c, state(c)->value); }
nui_ctl *nui_combo_new(void) { return choice(NUI_COMBO); }
void nui_combo_add(nui_ctl *c, const char *s) { item(c, nui_label_new(s)); }
int64_t nui_combo_selected(nui_ctl *c) { return state(c)->value; }
void nui_combo_set_selected(nui_ctl *c, int64_t n) { nui_spin_set_value(c, n); }
void nui_combo_clear(nui_ctl *c) {
  c->kids = NULL;
  state(c)->value = state(c)->low = state(c)->high = -1;
  rebuild(c);
}
nui_ctl *nui_radio_new(void) { return choice(NUI_RADIO); }
void nui_radio_add(nui_ctl *c, const char *s) { nui_combo_add(c, s); }
int64_t nui_radio_selected(nui_ctl *c) { return state(c)->value; }
void nui_radio_set_selected(nui_ctl *r, int64_t index) {
  if (index >= -1 && index <= state(r)->high)
    nui_combo_set_selected(r, index);
}

nui_ctl *nui_tab_new(void) { return choice(NUI_TAB); }
void nui_tab_add(nui_ctl *c, const char *s, nui_ctl *child) {
  nui_ctl *page = nui_label_new(s);
  add(page, child);
  item(c, page);
}
int64_t nui_tab_selected(nui_ctl *t) { return state(t)->value; }
void nui_tab_set_selected(nui_ctl *t, int64_t index) {
  widget *v = state(t);
  if (index < 0 || index > v->high || index == v->value)
    return;
  v->value = index;
  rebuild(t);
}

nui_ctl *nui_table_new(nui_cell_callback *fn, void *data) {
  nui_ctl *c = choice(NUI_TABLE);
  c->cellfn = fn;
  c->celldata = data;
  return c;
}
void nui_table_column(nui_ctl *c, const char *s) {
  add(c, nui_label_new(s));
  state(c)->low = 0;
}
void nui_table_set_rows(nui_ctl *c, int64_t n) {
  widget *v = state(c);
  v->high = n > 0 ? n - 1 : -1;
  if (v->value > v->high)
    v->value = v->high;
  rebuild(c);
}
int64_t nui_table_selected(nui_ctl *c) { return state(c)->value; }
nui_ctl *nui_tree_new(void) { return choice(NUI_TREE); }
nui_ctl *nui_tree_add(nui_ctl *c, nui_ctl *parent, const char *s) {
  nui_ctl *node = control(NUI_TREENODE, s);
  if (parent) {
    node->col = parent->col + 1;
    while (parent->sib && parent->sib->col >= node->col)
      parent = parent->sib;
    node->sib = parent->sib;
    parent->sib = node;
    state(c)->high++;
    rebuild(c);
  } else
    item(c, node);
  return node;
}
nui_ctl *nui_tree_selected(nui_ctl *c) { return selected(c); }
nui_ctl *nui_toolbar_new(void) { return nui_box_new(false); }
void nui_tool_add(nui_ctl *p, const char *s, nui_callback *fn, void *data) {
  nui_ctl *c = nui_button_new(s);
  nui_on_click(c, fn, data);
  add(p, c);
}
nui_ctl *nui_canvas_new(int64_t w, int64_t h, nui_callback *fn, void *data) {
  nui_ctl *c = control(NUI_CANVAS, NULL);
  c->w = w;
  c->h = h;
  c->drawfn = fn;
  c->celldata = data;
  return c;
}
nui_ctl *nui_popup_menu_new(void) { return control(NUI_MENU, "Actions"); }
nui_ctl *nui_sub_menu(nui_ctl *p, const char *s) {
  nui_ctl *m = control(NUI_MENU, s);
  add(p, m);
  return m;
}
nui_ctl *nui_menu_new(const char *s) { return nui_sub_menu(current, s); }
nui_ctl *nui_menu_item(nui_ctl *p, const char *s, nui_callback *fn,
                       void *data) {
  nui_ctl *c = control(NUI_MENUITEM, s);
  nui_on_click(c, fn, data);
  add(p, c);
  return c;
}
void nui_context_menu(nui_ctl *c, nui_ctl *m) {
  c->popup = m;
  rebuild(c);
}

static vtk_screen *screen;
static vtk_rect area;
static int color;
static double sx, sy;
void nui_canvas_redraw(nui_ctl *c) {
  if (c->native)
    vtk_control_invalidate_paint(c->native);
}
void nui_set_color(double r, double g, double b) {
  color = vtk_color_rgb(r * 255, g * 255, b * 255);
}
void nui_fill_rect(double x, double y, double w, double h) {
  if (!screen || w <= 0 || h <= 0)
    return;
  vtk_rect r = {area.x + x * sx, area.y + y * sy, w * sx < 1 ? 1 : w * sx,
                h * sy < 1 ? 1 : h * sy};
  vtk_screen_fill(screen, r, ' ', color, color);
}
void nui_line(double x, double y, double x2, double y2) {
  if (!screen)
    return;
  int steps = area.width + area.height;
  for (int i = 0; i <= steps; i++) {
    double t = (double)i / steps;
    vtk_screen_put(screen, area.x + (x + (x2 - x) * t) * sx,
                   area.y + (y + (y2 - y) * t) * sy, ' ', color, color, 0);
  }
}
static void paint(vtk_control *ctl, vtk_screen *target, void *data) {
  nui_ctl *c = data;
  if (!c->drawfn || c->w <= 0 || c->h <= 0)
    return;
  area = vtk_control_content_rect(ctl);
  if (area.width <= 0 || area.height <= 0)
    return;
  vtk_rect clip = vtk_screen_set_clip(target, area);
  screen = target;
  sx = (double)area.width / c->w;
  sy = (double)area.height / c->h;
  c->drawfn(c, c->celldata);
  screen = NULL;
  vtk_screen_restore_clip(target, clip);
}
static bool mouse(vtk_control *ctl, const vtk_event *e, void *data) {
  nui_ctl *c = data;
  if (!c->mousefn)
    return false;
  vtk_rect r = vtk_control_content_rect(ctl);
  int x = e->x - r.x, y = e->y - r.y;
  if (c->kind == NUI_CANVAS && r.width > 0 && r.height > 0) {
    x = x * c->w / r.width;
    y = y * c->h / r.height;
  }
  nui_fire_mouse(c, x, y, e->button, e->pressed, e->motion);
  return c->kind == NUI_CANVAS;
}

static void refresh_value(nui_ctl *c) {
  widget *v = state(c);
  if (!v->caption)
    return;
  char buf[64];
  if (v->secret) {
    size_t n = strlen(v->text);
    if (n > sizeof(buf) - 1)
      n = sizeof(buf) - 1;
    memset(buf, '*', n);
    buf[n] = 0;
  } else if (c->kind == NUI_PROGRESS)
    snprintf(buf, sizeof buf, "%lld%%", (long long)v->value);
  else if (c->kind == NUI_SPIN || c->kind == NUI_SLIDER)
    snprintf(buf, sizeof buf, "%lld", (long long)v->value);
  else {
    nui_ctl *k = selected(c);
    vtk_control_set_text(v->caption, k ? state(k)->text : "Choose");
    return;
  }
  vtk_control_set_text(v->caption, buf);
}
static void adjust(nui_ctl *c, int delta) {
  widget *v = state(c);
  if ((delta < 0 && v->value <= v->low) || (delta > 0 && v->value >= v->high))
    return;
  v->value += delta;
  refresh_value(c);
  nui_fire_click(c);
}
static void decrease(vtk_control *ctl, void *data) { adjust(data, -1); }
static void increase(vtk_control *ctl, void *data) { adjust(data, 1); }
static void choose(vtk_control *ctl, void *data) {
  nui_ctl *c = data;
  widget *v = state(c);
  if (!c->kids)
    return;
  int n = v->high + 1;
  const char **labels = calloc(n, sizeof *labels);
  if (!labels)
    abort();
  int i = 0;
  for (nui_ctl *k = c->kids; k; k = k->sib)
    labels[i++] = state(k)->text;
  int choice = vtk_dialog_list_choice(app, v->owner->native, "Choose", labels,
                                      n, v->value);
  free(labels);
  if (choice >= 0 && choice != v->value) {
    v->value = choice;
    if (c->kind == NUI_TAB)
      rebuild(c);
    else
      refresh_value(c);
    nui_fire_click(c);
  }
}
static void changed(vtk_control *ctl, void *data) {
  nui_ctl *c = data;
  widget *v = state(c);
  if (c->kind == NUI_ENTRY) {
    free(v->text);
    v->text = read_text(ctl);
  } else if (c->kind == NUI_CHECKBOX)
    v->value = vtk_control_checked(ctl);
  nui_fire_click(c);
}
static bool entry_key(vtk_control *ctl, const vtk_event *e, void *data) {
  nui_ctl *c = data;
  widget *v = state(c);
  if (e->kind == VTK_EVENT_KEY && e->key == VTK_KEY_ENTER) {
    nui_fire_submit(c);
    return true;
  }
  if (!v->secret)
    return false;
  // The C API has no password flag. Only the mask is sent to VTK.
  size_t n = strlen(v->text);
  if (e->kind == VTK_EVENT_KEY && e->key == VTK_KEY_BACKSPACE && n) {
    do
      n--;
    while (n && (v->text[n] & 0xc0) == 0x80);
    v->text[n] = 0;
  } else if (e->kind == VTK_EVENT_KEY && !e->ctrl && e->key >= 32 &&
             e->key < VTK_KEY_UP) {
    char bytes[MB_LEN_MAX];
    mbstate_t mb = {0};
    size_t size = wcrtomb(bytes, e->key, &mb);
    if (size == (size_t)-1)
      return true;
    v->text = realloc(v->text, n + size + 1);
    if (!v->text)
      abort();
    memcpy(v->text + n, bytes, size);
    v->text[n + size] = 0;
  } else
    return e->kind == VTK_EVENT_PASTE;
  refresh_value(c);
  nui_fire_click(c);
  return true;
}

// A multiline control is a column of native editors, one per line.
static void line_changed(vtk_control *ctl, void *data) {
  nui_ctl *c = data;
  widget *v = state(c);
  size_t size = 1;
  for (size_t i = 0; i < v->count; i++)
    size += vtk_control_copy_text(v->lines[i], NULL, 0) + 1;
  char *text = malloc(size);
  if (!text)
    abort();
  size_t pos = 0;
  for (size_t i = 0; i < v->count; i++) {
    if (i)
      text[pos++] = '\n';
    pos += vtk_control_copy_text(v->lines[i], text + pos, size - pos);
  }
  free(v->text);
  v->text = text;
  nui_fire_click(c);
}
static bool line_key(vtk_control *ctl, const vtk_event *e, void *data) {
  if (e->kind != VTK_EVENT_KEY)
    return false;
  nui_ctl *c = data;
  widget *v = state(c);
  size_t i = 0;
  while (i < v->count && ctl != v->lines[i])
    i++;
  if (e->key == VTK_KEY_DOWN && i + 1 < v->count)
    vtk_app_set_focus(app, v->lines[i + 1]);
  else if (e->key == VTK_KEY_UP && i > 0)
    vtk_app_set_focus(app, v->lines[i - 1]);
  else if (e->key == VTK_KEY_ENTER && i < v->count) {
    size_t pos = 0;
    for (size_t j = 0; j <= i; j++)
      pos += vtk_control_copy_text(v->lines[j], NULL, 0) + (j > 0);
    size_t n = strlen(v->text);
    if (pos > n)
      return true;
    v->text = realloc(v->text, n + 2);
    if (!v->text)
      abort();
    memmove(v->text + pos + 1, v->text + pos, n - pos + 1);
    v->text[pos] = '\n';
    v->focus_line = i + 1;
    rebuild(c);
    nui_fire_click(c);
  } else
    return false;
  return true;
}
static void multiline(nui_ctl *c, vtk_control *parent) {
  widget *v = state(c);
  c->native = vtk_box(parent, true);
  vtk_control_set_expand(c->native, true);
  v->count = 1;
  for (char *p = v->text; *p; p++)
    if (*p == '\n')
      v->count++;
  v->lines = calloc(v->count, sizeof *v->lines);
  if (!v->lines)
    abort();
  char *copy = nui_copy(v->text), *p = copy;
  for (size_t i = 0; i < v->count; i++) {
    char *end = strchr(p, '\n');
    if (end)
      *end = 0;
    if (v->readonly || v->inactive)
      v->lines[i] = vtk_label(c->native, p);
    else {
      vtk_control *line = vtk_entry(c->native, p, 0);
      v->lines[i] = line;
      vtk_control_on_change(line, line_changed, c);
      vtk_control_on_key(line, line_key, c);
      if (v->focus_line && v->focus_line == i)
        vtk_app_set_focus(app, line);
    }
    if (end)
      p = end + 1;
  }
  v->focus_line = 0;
  free(copy);
}
static void select_row(vtk_control *ctl, void *data) {
  nui_ctl *c = data;
  widget *v = state(c);
  for (size_t i = 0; i < v->count; i++)
    if (v->lines[i] == ctl) {
      v->value = i;
      nui_fire_click(c);
      return;
    }
}
static void list(nui_ctl *c, vtk_control *parent) {
  widget *v = state(c);
  bool table = c->kind == NUI_TABLE;
  c->native = vtk_box(parent, true);
  if (table) {
    vtk_control *header = vtk_box(c->native, false);
    for (nui_ctl *k = c->kids; k; k = k->sib)
      vtk_control_set_expand(vtk_label(header, state(k)->text), true);
  }
  v->count = v->high + 1;
  if (!v->count)
    return;
  v->lines = calloc(v->count, sizeof *v->lines);
  if (!v->lines)
    abort();
  nui_ctl *node = c->kids;
  for (size_t i = 0; i < v->count; i++) {
    char *label = NULL;
    if (table) {
      size_t len = 0;
      int col = 0;
      for (nui_ctl *k = c->kids; k; k = k->sib) {
        const char *s = nui_table_cell(c, i, col++);
        if (!s)
          s = "";
        size_t n = strlen(s);
        label = realloc(label, len + n + 4);
        if (!label)
          abort();
        if (len) {
          memcpy(label + len, " | ", 3);
          len += 3;
        }
        memcpy(label + len, s, n + 1);
        len += n;
      }
    } else {
      size_t indent = node->col * 2;
      label = malloc(indent + strlen(state(node)->text) + 1);
      if (!label)
        abort();
      memset(label, ' ', indent);
      strcpy(label + indent, state(node)->text);
      node = node->sib;
    }
    if (!label)
      label = nui_copy("");
    v->lines[i] = v->inactive ? vtk_label(c->native, label)
                              : vtk_button(c->native, label);
    if (!v->inactive)
      vtk_control_on_change(v->lines[i], select_row, c);
    free(label);
  }
}
static void mount(nui_ctl *c, vtk_control *parent, nui_ctl *owner,
                  bool inactive) {
  widget *v = state(c);
  v->owner = owner;
  if (v->hidden)
    return;
  v->inactive = inactive || v->disabled;
  const char *s = v->text;
  switch (c->kind) {
  case NUI_GRID: {
    c->native = vtk_box(parent, true);
    int64_t row = -1;
    vtk_control *line = NULL;
    for (nui_ctl *k = c->kids; k; k = k->sib) {
      if (row != k->row) {
        line = vtk_box(c->native, false);
        row = k->row;
      }
      mount(k, line, owner, v->inactive);
    }
    break;
  }
  case NUI_GROUP:
  case NUI_BOX:
    c->native = vtk_box(parent, c->kind == NUI_GROUP || v->vertical);
    if (c->kind == NUI_GROUP)
      vtk_label(c->native, s);
    for (nui_ctl *k = c->kids; k; k = k->sib)
      mount(k, c->native, owner, v->inactive);
    break;
  case NUI_MENU:
    c->native = vtk_add_menu(parent, s);
    for (nui_ctl *k = c->kids; k; k = k->sib)
      mount(k, c->native, owner, v->inactive);
    break;
  case NUI_MENUITEM:
    if (v->inactive)
      return;
    c->native = vtk_menu_item(parent, s, NULL, changed, c);
    break;
  case NUI_MULTILINE:
    multiline(c, parent);
    break;
  case NUI_ENTRY:
    if (v->secret) {
      c->native = v->inactive ? vtk_label(parent, "") : vtk_button(parent, "");
      v->caption = c->native;
      refresh_value(c);
    } else if (v->inactive)
      c->native = vtk_label(parent, s);
    else {
      c->native = vtk_entry(parent, s, 0);
      vtk_control_on_change(c->native, changed, c);
    }
    if (!v->inactive)
      vtk_control_on_key(c->native, entry_key, c);
    break;
  case NUI_BUTTON:
  case NUI_CHECKBOX:
    if (v->inactive)
      c->native = vtk_label(parent, s);
    else {
      c->native = c->kind == NUI_BUTTON ? vtk_button(parent, s)
                                        : vtk_checkbox(parent, s, v->value);
      vtk_control_on_change(c->native, changed, c);
    }
    break;
  case NUI_PROGRESS:
    c->native = v->caption = vtk_label(parent, "");
    refresh_value(c);
    break;
  case NUI_SLIDER:
  case NUI_SPIN:
    c->native = vtk_box(parent, false);
    if (!v->inactive) {
      c->view = vtk_button(c->native, "-");
      vtk_control_on_change(c->view, decrease, c);
    }
    v->caption = vtk_label(c->native, "");
    if (!v->inactive)
      vtk_control_on_change(vtk_button(c->native, "+"), increase, c);
    refresh_value(c);
    break;
  case NUI_COMBO:
  case NUI_RADIO:
  case NUI_TAB: {
    vtk_control *box = c->kind == NUI_TAB ? vtk_box(parent, true) : parent;
    v->caption = v->inactive ? vtk_label(box, "") : vtk_button(box, "");
    c->native = c->kind == NUI_TAB ? box : v->caption;
    refresh_value(c);
    if (!v->inactive)
      vtk_control_on_change(v->caption, choose, c);
    if (c->kind == NUI_TAB && selected(c))
      mount(selected(c)->kids, box, owner, v->inactive);
    break;
  }
  case NUI_TABLE:
  case NUI_TREE:
    list(c, parent);
    break;
  case NUI_CANVAS:
    c->native = vtk_canvas(parent, c->w < 8 ? 1 : c->w / 8,
                           c->h < 16 ? 1 : c->h / 16, paint, c);
    break;
  case NUI_SEP:
    c->native = vtk_label(parent, "----------------");
    break;
  default:
    c->native = vtk_label(parent, s);
    break;
  }
  if (v->expand)
    vtk_control_set_expand(c->native, true);
  if (!v->inactive) {
    vtk_control_on_mouse(c->native, mouse, c);
    if (c->popup) {
      nui_ctl *menu = c->popup;
      state(menu)->owner = owner;
      menu->native = vtk_control_add_context_menu(c->native);
      for (nui_ctl *k = menu->kids; k; k = k->sib)
        mount(k, menu->native, owner, false);
    }
  }
}

static void detach(void *data) {
  nui_ctl *w = data;
  for (nui_ctl *c = nui_ctls; c; c = c->reg) {
    if (!c->model || state(c)->owner != w)
      continue;
    widget *v = state(c);
    c->native = NULL;
    c->view = NULL;
    v->owner = NULL;
    v->caption = NULL;
    free(v->lines);
    v->lines = NULL;
    v->count = 0;
  }
}
void nui_show(nui_ctl *w) {
  if (w->native)
    return;
  widget *v = state(w);
  current = w;
  v->owner = w;
  v->dirty = false;
  w->view = app;
  w->native = vtk_app_window(app, v->text, w->w / 8, w->h / 16);
  vtk_window_on_destroy(w->native, detach, w);
  for (nui_ctl *k = w->kids; k; k = k->sib)
    mount(k, w->native, w, false);
}
static void tick(void *data) {
  nui_ctl *t = data;
  if (t->row)
    vtk_app_cancel_timer(app, t->col);
  nui_fire_click(t);
}
void nui_timer(int64_t ms, nui_callback *fn, void *data) {
  nui_ctl *t = nui_timer_ctl(fn, data, NULL);
  t->row = ms <= 0;
  t->col = vtk_app_every(app, ms > 0 ? ms : 1, tick, t);
}
void nui_queue_main(nui_callback *fn, void *data) { nui_timer(0, fn, data); }
void nui_msg_box(const char *title, const char *body) {
  if (app)
    vtk_dialog_message(app, current ? current->native : NULL, title, body);
  else
    fprintf(stderr, "%s: %s\n", title, body);
}
void nui_warn_box(const char *title, const char *body) {
  nui_msg_box(title, body);
}
char *nui_prompt(const char *title, const char *body, const char *init) {
  char buf[8192];
  int64_t n = app ? vtk_dialog_prompt(app, current ? current->native : NULL,
                                      title, body, init, buf, sizeof buf)
                  : -1;
  return n >= 0 && n < (int64_t)sizeof buf ? nui_copy(buf) : NULL;
}
char *nui_open_file(void) {
  char buf[4096];
  int64_t n = app ? vtk_dialog_open_file(app, current ? current->native : NULL,
                                         ".", buf, sizeof buf)
                  : -1;
  return n >= 0 && n < (int64_t)sizeof buf ? nui_copy(buf) : NULL;
}
int64_t nui_pick_color(const char *title, int64_t rgb) {
  return app ? vtk_dialog_color(app, current ? current->native : NULL, title,
                                rgb)
             : -1;
}
void nui_main(void) {
  bool headless = !isatty(0) || !isatty(1) || !current || !current->native;
  if (current && !current->native)
    nui_show(current);
  if (!vtk_app_init(app, headless)) {
    fprintf(stderr, "nui: libvtk initialization failed\n");
  } else {
    while (vtk_app_step(app, 1000)) {
      // The C API has no reparent or hide call. Replace only windows whose
      // structure changed, after VTK has returned from event callbacks.
      for (nui_ctl *w = nui_ctls; w; w = w->reg) {
        if (w->kind != NUI_WINDOW || !w->native || !state(w)->dirty)
          continue;
        vtk_control *old = w->native;
        vtk_window_on_destroy(old, NULL, NULL);
        detach(w);
        nui_show(w);
        vtk_window_close(app, old);
      }
    }
  }
  vtk_app_free(app);
  app = NULL;
  current = NULL;
}
#endif
