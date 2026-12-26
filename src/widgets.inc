// Retained controls and UI-thread timers shared by term and SDL.
static int64_t now_ms(void);
typedef struct {
  char *text;
  size_t cursor, top;
  char pending[4];
  unsigned pending_len;
  int left;
  int64_t value, low, high;
  int x, y, width, height;
  bool vertical, hidden, disabled, secret, readonly, expand;
  nui_ctl *next;
} widget;

static nui_ctl *screen_root, *focus, *first, *last, *canvas, *requested_focus;
static bool running, dirty;
static int offset;

static widget *state(nui_ctl *c) { return c->native; }
static void set_text(nui_ctl *c, const char *s) {
  widget *v = state(c);
  free(v->text);
  v->text = nui_copy(s ? s : "");
  v->cursor = strlen(v->text);
  v->top = v->pending_len = 0;
  dirty = true;
}
static nui_ctl *control(int kind, const char *s) {
  widget *v = calloc(1, sizeof *v);
  if (!v)
    abort();
  nui_ctl *c = nui_ctl_new(kind, v);
  set_text(c, s);
  return c;
}
static void add(nui_ctl *p, nui_ctl *c) {
  nui_kid_add(p, c);
  dirty = true;
}
void nui_quit(void) { running = false; }
void nui_show(nui_ctl *w) {
  screen_root = w;
  focus = NULL;
  offset = 0;
  dirty = true;
}
void nui_window_close(nui_ctl *w) {
  if (w == screen_root || !screen_root)
    nui_quit();
}
nui_ctl *nui_window_new(const char *title, int64_t w, int64_t h) {
  nui_ctl *win = control(NUI_WINDOW, title);
  win->w = w;
  win->h = h;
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
  c->col = col;
  c->row = row;
  add(p, c);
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
char *nui_entry_text(nui_ctl *c) { return nui_copy(state(c)->text); }
void nui_entry_set_text(nui_ctl *c, const char *s) { set_text(c, s); }
nui_ctl *nui_multiline_new(const char *s) { return control(NUI_MULTILINE, s); }
void nui_multiline_set_editable(nui_ctl *c, bool on) {
  state(c)->readonly = !on;
  dirty = true;
}
char *nui_multiline_text(nui_ctl *c) { return nui_entry_text(c); }
void nui_multiline_set_text(nui_ctl *c, const char *s) { set_text(c, s); }
nui_ctl *nui_checkbox_new(const char *s, bool checked) {
  nui_ctl *c = control(NUI_CHECKBOX, s);
  state(c)->value = checked;
  return c;
}
bool nui_checkbox_checked(nui_ctl *c) { return state(c)->value; }
void nui_checkbox_set_checked(nui_ctl *c, bool checked) {
  state(c)->value = checked;
  dirty = true;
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
  dirty = true;
}

nui_ctl *nui_spin_new(int64_t min, int64_t max) {
  return range_control(NUI_SPIN, min, max);
}
int64_t nui_spin_value(nui_ctl *c) { return state(c)->value; }
void nui_spin_set_value(nui_ctl *c, int64_t n) {
  state(c)->value = n;
  dirty = true;
}
nui_ctl *nui_progress_new(void) { return range_control(NUI_PROGRESS, 0, 100); }
void nui_progress_set(nui_ctl *c, int64_t n) { nui_spin_set_value(c, n); }
nui_ctl *nui_separator_new(void) { return control(NUI_SEP, NULL); }
void nui_focus(nui_ctl *c) {
  requested_focus = c;
  dirty = true;
}

void nui_enable(nui_ctl *c, bool on) {
  state(c)->disabled = !on;
  dirty = true;
}
void nui_expand(nui_ctl *c, bool on) {
  state(c)->expand = on;
  dirty = true;
}
void nui_set_visible(nui_ctl *c, bool on) {
  state(c)->hidden = !on;
  dirty = true;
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
  dirty = true;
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
  dirty = true;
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
  dirty = true;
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
void nui_canvas_redraw(nui_ctl *c) { dirty = true; }
static nui_ctl *menus;
nui_ctl *nui_popup_menu_new(void) { return control(NUI_MENU, "Actions"); }
nui_ctl *nui_sub_menu(nui_ctl *p, const char *s) {
  nui_ctl *m = control(NUI_MENU, s);
  add(p, m);
  return m;
}
nui_ctl *nui_menu_new(const char *s) {
  if (!menus)
    menus = nui_popup_menu_new();
  return nui_sub_menu(menus, s);
}
nui_ctl *nui_menu_item(nui_ctl *p, const char *s, nui_callback *fn,
                       void *data) {
  nui_ctl *c = control(NUI_MENUITEM, s);
  nui_on_click(c, fn, data);
  add(p, c);
  return c;
}
void nui_context_menu(nui_ctl *c, nui_ctl *m) { c->popup = m; }

typedef struct scheduled {
  nui_ctl *control;
  int64_t due, interval;
  struct scheduled *next;
} scheduled;
static scheduled *timers;

void nui_timer(int64_t ms, nui_callback *fn, void *data) {
  scheduled *t = calloc(1, sizeof *t);
  if (!t)
    abort();
  t->control = nui_timer_ctl(fn, data, NULL);
  t->interval = ms;
  t->due = now_ms() + ms;
  scheduled **tail = &timers;
  while (*tail)
    tail = &(*tail)->next;
  *tail = t;
}
void nui_queue_main(nui_callback *fn, void *data) { nui_timer(0, fn, data); }

static int next_timeout(void) {
  int64_t now = now_ms(), wait = -1;
  scheduled **link = &timers;
  while (*link && running) {
    scheduled *t = *link;
    if (t->due <= now) {
      nui_fire_click(t->control);
      if (t->interval <= 0) {
        *link = t->next;
        free(t);
        continue;
      }
      t->due = now + t->interval;
    }
    if (wait < 0 || t->due - now < wait)
      wait = t->due - now;
    link = &t->next;
  }
  return wait > 1000000 ? 1000000 : wait;
}

static void finish_loop(void) {
  while (timers) {
    scheduled *t = timers;
    timers = t->next;
    free(t);
  }
  screen_root = requested_focus = NULL;
  menus = NULL;
  running = false;
}
