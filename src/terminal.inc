#include <locale.h>
#include <time.h>
#include <unistd.h>
#include <wchar.h>

// Control model, layout and editing for the ncurses driver.
static int lines_count, cols_count;
static void clear_view(const char *title);
static void show_caret(int y, int x);
static void put_text(int y, int x, const char *s, size_t n, int style);
static void fill(int y, int x, int width, char ch, int style);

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
static int offset, ink;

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
void nui_init(void) { setlocale(LC_CTYPE, ""); }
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
void nui_set_color(double r, double g, double b) {
  ink = (r >= .5) + 2 * (g >= .5) + 4 * (b >= .5);
}
static void pixel(int x, int y) {
  widget *v = state(canvas);
  if (x >= 0 && x < v->width && y >= 0 && y < v->height &&
      v->y + y - offset > 0)
    fill(v->y + y - offset, v->x + x, 1, ' ', REVERSE | COLOR(ink));
}
void nui_fill_rect(double x, double y, double w, double h) {
  if (!canvas)
    return;
  widget *v = state(canvas);
  double sx = (double)v->width / canvas->w, sy = (double)v->height / canvas->h;
  for (int j = y > 0 ? y * sy : 0; j < (y + h) * sy && j < v->height; j++)
    for (int i = x > 0 ? x * sx : 0; i < (x + w) * sx && i < v->width; i++)
      pixel(i, j);
}
void nui_line(double x, double y, double x2, double y2) {
  if (!canvas)
    return;
  widget *v = state(canvas);
  int steps = v->width + v->height;
  for (int i = 0; i <= steps; i++) {
    double t = (double)i / steps;
    pixel((x + (x2 - x) * t) * v->width / canvas->w,
          (y + (y2 - y) * t) * v->height / canvas->h);
  }
}

// Flow controls down the page. Horizontal boxes share a row.
static int layout(nui_ctl *c, int x, int y, int width, bool enabled) {
  widget *v = state(c);
  if (v->hidden)
    return 0;
  v->x = x;
  v->y = y;
  v->width = width;
  v->height = 1;
  enabled = enabled && !v->disabled;
  int count = 0, height = 0;
  for (nui_ctl *k = c->kids; k; k = k->sib)
    if (!state(k)->hidden) {
      if (c->kind == NUI_GRID) {
        if (count <= k->col)
          count = k->col + 1;
      } else
        count += state(k)->expand ? 2 : 1;
    }
  switch (c->kind) {
  case NUI_WINDOW:
  case NUI_GROUP:
  case NUI_BOX:
  case NUI_GRID: {
    bool grid = c->kind == NUI_GRID;
    bool horizontal = grid || (c->kind == NUI_BOX && !v->vertical);
    int col = 0, base = c->kind == NUI_GROUP;
    for (nui_ctl *k = c->kids; k; k = k->sib) {
      if (state(k)->hidden)
        continue;
      int left = 0, right = width, top = height;
      if (horizontal && count) {
        int index = grid ? k->col : col;
        col = index + (!grid && state(k)->expand ? 2 : 1);
        left = width * index / count;
        right = width * col / count;
        if (col < count && right - left > 1)
          right--;
        top = grid ? k->row : 0;
      }
      int bottom =
          top + layout(k, x + left, y + base + top, right - left, enabled);
      if (bottom > height)
        height = bottom;
    }
    return v->height = height + base;
  }
  case NUI_CANVAS:
    v->height = c->h > 16 ? c->h / 16 : 1;
    if (!c->mousefn)
      return v->height;
    break;
  case NUI_TABLE:
  case NUI_TREE:
    v->height = (v->high < 4 ? v->high + 1 : 5) + (c->kind == NUI_TABLE);
    if (v->height < 1)
      v->height = 1;
    break;
  case NUI_MULTILINE:
    v->height = 3;
    break;
  case NUI_BUTTON:
  case NUI_ENTRY:
  case NUI_CHECKBOX:
  case NUI_SLIDER:
  case NUI_COMBO:
  case NUI_RADIO:
  case NUI_SPIN:
  case NUI_TAB:
    break;
  default:
    return 1;
  }
  if (enabled && width > 0) {
    if (last)
      state(last)->next = c;
    else
      first = c;
    last = c;
    v->next = NULL;
  }
  if (c->kind == NUI_TAB && selected(c))
    v->height += layout(selected(c)->kids, x, y + 1, width, enabled);
  return v->height;
}

// Cursor positions are byte offsets, screen positions are terminal columns.
static size_t previous(const char *s, size_t i) {
  if (i)
    while (--i && (s[i] & 0xc0) == 0x80) {
    }
  return i;
}
static size_t following(const char *s, size_t i) {
  if (s[i])
    while ((s[++i] & 0xc0) == 0x80) {
    }
  return i;
}
static int cells(const char *s, bool secret) {
  if (secret)
    return 1;
  wchar_t ch;
  mbstate_t mb = {0};
  if (mbrtowc(&ch, s, MB_CUR_MAX, &mb) > (size_t)MB_CUR_MAX)
    return 1;
  int n = wcwidth(ch);
  return n < 0 ? 1 : n;
}
static size_t line_start(const char *s, size_t i) {
  while (i && s[i - 1] != '\n')
    i--;
  return i;
}
static int distance_to(widget *v, size_t start, size_t end) {
  int n = 0;
  for (size_t i = start; i < end; i = following(v->text, i))
    n += cells(v->text + i, v->secret);
  return n;
}
static size_t at_column(widget *v, size_t start, int col) {
  const char *s = v->text;
  while (s[start] && s[start] != '\n') {
    col -= cells(s + start, v->secret);
    if (col < 0)
      break;
    start = following(s, start);
  }
  return start;
}
static bool edit(widget *v, int key) {
  char *s = v->text;
  if (key < 128 || key >= 192)
    v->pending_len = 0;
  size_t i = v->cursor, start = line_start(s, i),
         end = i + strcspn(s + i, "\n");
  switch (key) {
  case KEY_LEFT:
    v->cursor = previous(s, i);
    return false;
  case KEY_RIGHT:
    v->cursor = following(s, i);
    return false;
  case KEY_HOME:
  case 1:
    v->cursor = start;
    return false;
  case KEY_END:
  case 5:
    v->cursor = end;
    return false;
  case KEY_UP:
  case KEY_DOWN: {
    int col = distance_to(v, start, i);
    if (key == KEY_UP && start)
      v->cursor = at_column(v, line_start(s, start - 1), col);
    if (key == KEY_DOWN && s[end])
      v->cursor = at_column(v, end + 1, col);
    return false;
  }
  }
  if (v->readonly)
    return false;
  size_t from = i, to = i;
  switch (key) {
  case KEY_BACKSPACE:
  case 127:
  case 8:
    from = previous(s, i);
    break;
  case KEY_DC:
  case 4:
    to = following(s, i);
    break;
  case 21:
    from = start;
    break;
  case 11:
    to = end;
    break;
  default: {
    if (key != '\n' && (key < 32 || key > 255))
      return false;
    // Notify change handlers only after a complete UTF-8 character arrives.
    v->pending[v->pending_len++] = key;
    unsigned char lead = v->pending[0];
    unsigned len = lead < 128                   ? 1
                   : lead < 0xc2 || lead > 0xf4 ? 0
                   : lead < 0xe0                ? 2
                   : lead < 0xf0                ? 3
                                                : 4;
    if (v->pending_len < len)
      return false;
    v->pending_len = 0;
    if (!len)
      return false;
    size_t n = strlen(s);
    s = realloc(s, n + len + 1);
    if (!s)
      abort();
    v->text = s;
    memmove(s + i + len, s + i, n - i + 1);
    memcpy(s + i, v->pending, len);
    v->cursor += len;
    return true;
  }
  }
  if (from == to)
    return false;
  memmove(s + from, s + to, strlen(s + to) + 1);
  v->cursor = from;
  return true;
}
static void label(int y, int x, int width, const char *s, int style) {
  if (!s || y <= 0 || y >= lines_count || x < 0 || x >= cols_count ||
      width <= 0)
    return;
  if (width > cols_count - x)
    width = cols_count - x;
  size_t end = 0;
  while ((unsigned char)s[end] >= 32) {
    width -= cells(s + end, false);
    if (width < 0)
      break;
    end = following(s, end);
  }
  if (end)
    put_text(y, x, s, end, style);
}
static int caret_x, caret_y;
static void field_view(widget *v, int y, int x, int width, int height,
                       int style, bool focused) {
  if (width < 1)
    return;
  const char *s = v->text;
  size_t line = line_start(s, v->cursor);
  int col = distance_to(v, line, v->cursor);
  v->left = col >= width ? col - width + 1 : 0;
  if (line < v->top || v->top > strlen(s))
    v->top = line;
  size_t earliest = line;
  for (int r = 1; r < height && earliest; r++)
    earliest = line_start(s, earliest - 1);
  if (v->top < earliest)
    v->top = earliest;
  size_t start = v->top;
  for (int r = 0; r < height; r++) {
    size_t end = start + strcspn(s + start, "\n");
    if (y + r > 0 && y + r < lines_count) {
      int attr = style | UNDERLINE;
      fill(y + r, x, width, ' ', attr);
      size_t a = at_column(v, start, v->left);
      if (distance_to(v, start, a) < v->left && a < end)
        a = following(s, a);
      size_t b = at_column(v, a, width);
      if (v->secret) {
        int count = distance_to(v, a, b);
        if (count)
          fill(y + r, x, count, '*', attr);
      } else if (b > a)
        label(y + r, x, width, s + a, attr);
      if (focused && start == line) {
        caret_y = y + r;
        caret_x = x + distance_to(v, a, v->cursor);
      }
    }
    if (!s[end])
      break;
    start = end + 1;
  }
}
static void draw(nui_ctl *c) {
  widget *v = state(c);
  if (v->hidden)
    return;
  int x = v->x, y = v->y - offset, w = v->width;
  int style = c == focus ? REVERSE | BOLD | ACCENT : v->disabled ? DIM : 0;
  const char *s = v->text;
  char buf[128];
  switch (c->kind) {
  case NUI_GROUP:
    label(y, x, w, s, BOLD | ACCENT); // fall through
  case NUI_WINDOW:
  case NUI_BOX:
  case NUI_GRID:
    for (nui_ctl *k = c->kids; k; k = k->sib)
      draw(k);
    return;
  case NUI_TABLE:
  case NUI_TREE: {
    bool table = c->kind == NUI_TABLE;
    int rows = v->height - table;
    int64_t start = v->value >= rows ? v->value - rows + 1 : 0;
    int cols = 0;
    nui_ctl *node = c->kids;
    if (table)
      for (nui_ctl *k = node; k; k = k->sib)
        cols++;
    else
      for (int64_t i = 0; i < start && node; i++)
        node = node->sib;
    for (int r = -table; r < rows; r++) {
      int64_t row = start + r;
      int a = r < 0 ? BOLD | ACCENT : row == v->value ? style | REVERSE : 0;
      if (table) {
        int i = 0;
        for (nui_ctl *k = node; k; k = k->sib, i++) {
          const char *s = r < 0 ? state(k)->text : nui_table_cell(c, row, i);
          label(y + r + 1, x + w * i / cols, w / cols - 1, s, a);
        }
      } else if (node) {
        int indent = node->col * 2;
        label(y + r, x + indent, w - indent, state(node)->text, a);
        node = node->sib;
      }
    }
    return;
  }
  case NUI_CANVAS:
    if (c->drawfn && c->w > 0 && c->h > 0 && w > 0) {
      canvas = c;
      ink = 7;
      c->drawfn(c, c->celldata);
      canvas = NULL;
    }
    return;
  case NUI_CHECKBOX:
    snprintf(buf, sizeof buf, "[%c] %s", v->value ? 'x' : ' ', s);
    s = buf;
    break;
  case NUI_BUTTON:
    snprintf(buf, sizeof buf, "[ %s ]", s);
    s = buf;
    break;
  case NUI_SPIN:
  case NUI_SLIDER:
    snprintf(buf, sizeof buf, "< %lld >", (long long)v->value);
    s = buf;
    break;
  case NUI_PROGRESS: {
    int percent = v->value < 0 ? 0 : v->value > 100 ? 100 : v->value;
    snprintf(buf, sizeof buf, "%d%%", percent);
    label(y, x, w, buf, style);
    if (w > 6 && y > 0 && y < lines_count) {
      int done = (w - 5) * percent / 100;
      fill(y, x + 5, w - 5, '-', DIM);
      if (done)
        fill(y, x + 5, done, ' ', ACCENT | REVERSE);
    }
    return;
  }
  case NUI_SEP:
    if (y > 0 && y < lines_count && w > 0) {
      fill(y, x, w, '-', DIM);
    }
    return;
  case NUI_TAB:
  case NUI_COMBO:
  case NUI_RADIO: {
    nui_ctl *k = selected(c);
    snprintf(buf, sizeof buf, "< %s >", k ? state(k)->text : "");
    s = buf;
    if (k && c->kind == NUI_TAB)
      draw(k->kids);
    break;
  }
  case NUI_ENTRY:
  case NUI_MULTILINE:
    field_view(v, y, x, w, v->height, c == focus ? ACCENT : style, c == focus);
    return;
  case NUI_STATUS:
    style = DIM;
    break;
  }
  label(y, x, w, s, style);
}
static nui_ctl *menus;
static int body_end(void) {
  return lines_count >= 4 ? lines_count - 1 : lines_count;
}
static const char *hint(void) {
  if (!focus)
    return "";
  switch (focus->kind) {
  case NUI_ENTRY:
    return focus->submitfn ? "Enter submit" : "Home/End move";
  case NUI_MULTILINE:
    return state(focus)->readonly ? "Read only" : "Enter newline";
  case NUI_TABLE:
  case NUI_TREE:
    return "Up/Down select";
  case NUI_CHECKBOX:
    return "Space toggle";
  case NUI_BUTTON:
    return "Enter press";
  default:
    return "Arrows change";
  }
}
static void redraw(void) {
  dirty = false;
  first = last = NULL;
  int height =
      layout(screen_root, 1, 1, cols_count > 2 ? cols_count - 2 : 1, true);
  if (requested_focus) {
    for (nui_ctl *p = first; p; p = state(p)->next)
      if (p == requested_focus) {
        focus = p;
        break;
      }
    requested_focus = NULL;
  }
  nui_ctl *k = first;
  while (k && k != focus)
    k = state(k)->next;
  if (!k)
    focus = first;
  int room = body_end() - 1;
  if (focus && room > 0) {
    widget *v = state(focus);
    int end = v->y + (focus->kind == NUI_TAB ? 1 : v->height) - 1;
    if (end - offset > room)
      offset = end - room;
    if (v->y - offset < 1)
      offset = v->y - 1;
  }
  if (offset > height - room)
    offset = height - room;
  if (offset < 0)
    offset = 0;
  caret_y = -1;
  clear_view(state(screen_root)->text);
  if (lines_count < 2 || cols_count < 4) {
    show_caret(-1, 0);
    return;
  }
  draw(screen_root);
  if (lines_count >= 4) {
    char help[160];
    snprintf(help, sizeof help, "Tab next   %s%s%s", hint(),
             menus ? "   F10 menu" : "",
             focus && focus->popup ? "   F2 actions" : "");
    int y = lines_count - 1;
    fill(y, 0, cols_count, ' ', REVERSE);
    if (cols_count > 12)
      label(y, 1, cols_count - 11, help, REVERSE);
    if (cols_count > 8)
      label(y, cols_count - 9, 8, "Esc quit", REVERSE | BOLD);
  }
  if (focus && state(focus)->y - offset > 0 &&
      state(focus)->y - offset < body_end())
    label(state(focus)->y - offset, state(focus)->x - 1, 1, ">", ACCENT | BOLD);
  if (caret_y >= body_end())
    caret_y = -1;
  show_caret(caret_y, caret_x);
}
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

static int choose_action(const char *title, const char **items, int count);
static void actions(nui_ctl *m) {
  if (!m)
    return;
  int count = 0;
  for (nui_ctl *k = m->kids; k; k = k->sib)
    if (!state(k)->disabled && !state(k)->hidden)
      count++;
  if (!count)
    return;
  const char **items = calloc(count, sizeof *items);
  nui_ctl **commands = calloc(count, sizeof *commands);
  if (!items || !commands)
    abort();
  int i = 0;
  for (nui_ctl *k = m->kids; k; k = k->sib) {
    if (state(k)->disabled || state(k)->hidden)
      continue;
    commands[i] = k;
    items[i++] = state(k)->text;
  }
  int choice = choose_action(state(m)->text, items, count);
  nui_ctl *k = choice >= 0 && choice < count ? commands[choice] : NULL;
  free(items);
  free(commands);
  if (!k)
    return;
  if (k->kind == NUI_MENU)
    actions(k);
  else
    nui_fire_click(k);
}
static void mouse_input(int mx, int my, int button, bool pressed, bool motion) {
  dirty = true;
  if (my <= 0 || my >= body_end())
    return;
  for (nui_ctl *k = first; k; k = state(k)->next) {
    widget *v = state(k);
    int x = mx - v->x, y = my + offset - v->y;
    if (x < 0 || x >= v->width || y < 0 || y >= v->height ||
        (k->kind == NUI_TAB && y > 0))
      continue;
    if (pressed && !motion)
      focus = k;
    if (button == 3 && pressed) {
      actions(k->popup);
      return;
    }
    if (k->mousefn) {
      int px = k->kind == NUI_CANVAS ? x * k->w / v->width : x;
      int py = k->kind == NUI_CANVAS ? y * k->h / v->height : y;
      nui_fire_mouse(k, px, py, button, pressed, motion);
    }
    if (!pressed || motion || button != 1)
      return;
    switch (k->kind) {
    case NUI_ENTRY:
    case NUI_MULTILINE: {
      size_t start = v->top;
      while (y-- > 0) {
        start += strcspn(v->text + start, "\n");
        if (v->text[start])
          start++;
      }
      v->cursor = at_column(v, start, x + v->left);
      return;
    }
    case NUI_TABLE:
    case NUI_TREE: {
      int header = k->kind == NUI_TABLE;
      if (y < header || v->high < 0)
        return;
      int rows = v->height - header;
      v->value = (v->value >= rows ? v->value - rows + 1 : 0) + y - header;
      break;
    }
    case NUI_CHECKBOX:
      v->value = !v->value;
      break;
    case NUI_BUTTON:
      break;
    case NUI_SLIDER:
    case NUI_SPIN:
    case NUI_TAB:
    case NUI_COMBO:
    case NUI_RADIO:
      if (x < 2 && v->value > v->low)
        v->value--;
      else if (x >= 2 && v->value < v->high)
        v->value++;
      else
        return;
      break;
    default:
      return;
    }
    nui_fire_click(k);
    return;
  }
}
static void input(int key) {
  dirty = true;
  if (key == 27 || key == 3) {
    nui_quit();
    return;
  }
  if (key == KEY_F(10)) {
    actions(menus);
    return;
  }
  if (!focus)
    return;
  if (key == KEY_F(2)) {
    actions(focus->popup);
    return;
  }
  if (key == '\t') {
    focus = state(focus)->next ? state(focus)->next : first;
    return;
  }
  if (key == KEY_BTAB) {
    nui_ctl *p = first;
    while (p && state(p)->next != focus)
      p = state(p)->next;
    focus = p ? p : last;
    return;
  }
  nui_ctl *c = focus;
  widget *v = state(c);
  bool enter = key == '\n' || key == '\r' || key == KEY_ENTER;
  if (c->kind == NUI_ENTRY || c->kind == NUI_MULTILINE) {
    if (enter && c->kind == NUI_ENTRY) {
      if (c->submitfn)
        nui_fire_submit(c);
      else
        input('\t');
    } else if (edit(v, enter ? '\n' : key))
      nui_fire_click(c);
    return;
  }
  if ((key == KEY_NPAGE || key == KEY_PPAGE) &&
      (c->kind == NUI_TABLE || c->kind == NUI_TREE) && v->high >= 0) {
    int step = v->height - (c->kind == NUI_TABLE);
    int64_t next = v->value + (key == KEY_NPAGE ? step : -step);
    v->value = next < 0 ? 0 : next > v->high ? v->high : next;
  } else if ((key == KEY_HOME || key == KEY_END) && v->high >= v->low &&
             (c->kind == NUI_TABLE || c->kind == NUI_TREE ||
              c->kind == NUI_SPIN || c->kind == NUI_SLIDER ||
              c->kind == NUI_COMBO || c->kind == NUI_RADIO ||
              c->kind == NUI_TAB)) {
    v->value = key == KEY_HOME ? v->low : v->high;
  } else if (enter || key == ' ') {
    if (c->kind == NUI_CHECKBOX)
      v->value = !v->value;
  } else if ((key == KEY_LEFT || key == KEY_UP) && v->value > v->low)
    v->value--;
  else if ((key == KEY_RIGHT || key == KEY_DOWN) && v->value < v->high)
    v->value++;
  else
    return;
  nui_fire_click(c);
}

static int64_t now_ms(void) {
  struct timespec ts;
  clock_gettime(CLOCK_MONOTONIC, &ts);
  return ts.tv_sec * 1000LL + ts.tv_nsec / 1000000;
}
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
