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

#include "widgets.inc"
static int ink;
void nui_init(void) { setlocale(LC_CTYPE, ""); }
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
