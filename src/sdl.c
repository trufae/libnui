#include "internal.h"
#if NUI_BACKEND == NUI_SDL
#include "nui_sdl.h"
#include <SDL3/SDL.h>
#define SDL_MAIN_HANDLED
#include "widgets.inc"
#include <SDL3/SDL_main.h>

static SDL_Window *window;
static SDL_Renderer *renderer;
static Uint32 action_event;
static int width, height, bottom, extent;
static nui_ctl *drag, *menu;
static int menu_row, key = -1;
static bool shift, follow, modal;
static int result;
static int64_t now_ms(void) { return SDL_GetTicks(); }

void nui_init(void) {
  SDL_SetMainReady();
  if (!SDL_Init(SDL_INIT_VIDEO)) {
    fprintf(stderr, "nui: %s\n", SDL_GetError());
    return;
  }
  SDL_InitSubSystem(SDL_INIT_GAMEPAD);
  action_event = SDL_RegisterEvents(1);
}

bool nui_sdl_post(nui_sdl_action action) {
  if (!action_event || action < NUI_SDL_UP || action > NUI_SDL_DELETE)
    return false;
  SDL_Event e = {0};
  e.type = action_event;
  e.user.code = action;
  return SDL_PushEvent(&e);
}

enum {
  BG = 0x101626,
  PANEL = 0x202c42,
  WELL = 0x151f32,
  EDGE = 0x384b68,
  TEXT = 0xf0f6ff,
  MUTED = 0x9aafca,
  MINT = 0x59efc1,
  BLUE = 0x78baff,
  ACTIVE = 0x204452,
  ROW = 22,
  GAP = 5,
  TOP = 28,
  FOOT = 20
};
static void color(int rgb) {
  SDL_SetRenderDrawColor(renderer, rgb >> 16, rgb >> 8, rgb, 255);
}
static void rect(int x, int y, int w, int h, int rgb) {
  if (w <= 0 || h <= 0)
    return;
  color(rgb);
  SDL_RenderFillRect(renderer, &(SDL_FRect){x, y, w, h});
}
static void card(int x, int y, int w, int h, int rgb) {
  rect(x + 2, y, w - 4, h, rgb);
  rect(x + 1, y + 1, w - 2, h - 2, rgb);
  rect(x, y + 2, w, h - 4, rgb);
}
static void line(int x, int y, int u, int v, int rgb) {
  color(rgb);
  SDL_RenderLine(renderer, x, y, u, v);
}
// SDL's built-in atlas covers ASCII. Keep one cell per UTF-8 code point.
static size_t advance(const char *s, size_t i) {
  if (s[i])
    do {
      i++;
    } while ((s[i] & 0xc0) == 0x80);
  return i;
}
static size_t previous(const char *s, size_t i) {
  if (i)
    do {
      i--;
    } while (i && (s[i] & 0xc0) == 0x80);
  return i;
}
static void label(int x, int y, int w, const char *s, int rgb, bool center) {
  if (!s || w < 8)
    return;
  char buf[256];
  int n = 0;
  for (size_t i = 0; s[i] && s[i] != '\n' && n < w / 8 && n < 255;
       i = advance(s, i))
    buf[n++] = s[i] >= 32 && s[i] < 127 ? s[i] : '?';
  buf[n] = 0;
  color(rgb);
  SDL_RenderDebugText(renderer, x + (center ? (w - n * 8) / 2 : 0), y, buf);
}
static int ink;
void nui_set_color(double r, double g, double b) {
  ink = ((int)(SDL_clamp(r, 0, 1) * 255) << 16) |
        ((int)(SDL_clamp(g, 0, 1) * 255) << 8) |
        (int)(SDL_clamp(b, 0, 1) * 255);
}
void nui_fill_rect(double x, double y, double w, double h) {
  if (!canvas)
    return;
  widget *v = state(canvas);
  color(ink);
  SDL_RenderFillRect(renderer, &(SDL_FRect){v->x + x, v->y - offset + y, w, h});
}
void nui_line(double x, double y, double u, double z) {
  if (!canvas)
    return;
  widget *v = state(canvas);
  line(v->x + x, v->y - offset + y, v->x + u, v->y - offset + z, ink);
}

static bool field(nui_ctl *c) {
  return c && (c->kind == NUI_ENTRY || c->kind == NUI_MULTILINE);
}
static bool list(nui_ctl *c) {
  return c->kind == NUI_TABLE || c->kind == NUI_TREE;
}
static bool choice_widget(nui_ctl *c) {
  return c->kind == NUI_TAB || c->kind == NUI_RADIO || c->kind == NUI_COMBO;
}
static int count(nui_ctl *c) {
  int n = 0;
  for (nui_ctl *k = c->kids; k; k = k->sib)
    n++;
  return n;
}
static void move_down(nui_ctl *c, int dy) {
  widget *v = state(c);
  v->y += dy;
  if (c->kind == NUI_GROUP || c->kind == NUI_BOX || c->kind == NUI_GRID) {
    for (nui_ctl *k = c->kids; k; k = k->sib)
      move_down(k, dy);
  } else if (c->kind == NUI_TAB && selected(c))
    move_down(selected(c)->kids, dy);
}
static int layout(nui_ctl *c, int x, int y, int w, bool enabled) {
  widget *v = state(c);
  if (v->hidden)
    return 0;
  v->x = x;
  v->y = y;
  v->width = w;
  enabled &= !v->disabled;
  if (c->kind == NUI_WINDOW || c->kind == NUI_BOX || c->kind == NUI_GROUP ||
      c->kind == NUI_GRID) {
    bool grid = c->kind == NUI_GRID, group = c->kind == NUI_GROUP;
    bool horizontal = grid || (c->kind == NUI_BOX && !v->vertical);
    int h = group ? ROW : 0, units = 0, rowheight = 0;
    if (group) {
      x += 7;
      w -= 14;
    }
    for (nui_ctl *k = c->kids; k; k = k->sib) {
      if (state(k)->hidden)
        continue;
      if (grid)
        units = SDL_max(units, k->col + 1);
      else
        units += state(k)->expand ? 2 : 1;
    }
    int start = 0;
    for (nui_ctl *k = c->kids; k; k = k->sib) {
      if (state(k)->hidden)
        continue;
      if (!horizontal) {
        h += layout(k, x, y + h, w, enabled) + GAP;
        continue;
      }
      if (grid)
        start = k->col;
      int end = start + (!grid && state(k)->expand ? 2 : 1);
      int a = (w + GAP) * start / SDL_max(1, units),
          b = (w + GAP) * end / SDL_max(1, units);
      int kh = layout(k, x + a, y, b - a - GAP, enabled);
      rowheight = SDL_max(rowheight, kh);
      start = end;
    }
    if (grid) {
      // Equal-height tracks keep sparse grids independent of insertion order.
      for (nui_ctl *k = c->kids; k; k = k->sib) {
        widget *t = state(k);
        if (t->hidden)
          continue;
        int dy = k->row * (rowheight + GAP);
        move_down(k, dy);
        h = SDL_max(h, dy + rowheight);
      }
    } else if (horizontal)
      h = rowheight;
    else if (units && !group)
      h -= GAP;
    return v->height = h;
  }
  int h = ROW;
  switch (c->kind) {
  case NUI_SEP:
    h = 3;
    break;
  case NUI_PROGRESS:
    h = 14;
    break;
  case NUI_CANVAS:
    h = SDL_max(1, c->h);
    break;
  case NUI_MULTILINE:
    h = 48;
    break;
  case NUI_TABLE:
  case NUI_TREE:
    h = 6 + 14 * (SDL_clamp(v->high + 1, 1, 5) + (c->kind == NUI_TABLE));
    break;
  }
  if (enabled && w > 0 &&
      (field(c) || list(c) || choice_widget(c) || c->kind == NUI_BUTTON ||
       c->kind == NUI_CHECKBOX || c->kind == NUI_SLIDER ||
       c->kind == NUI_SPIN || c->mousefn || c->popup)) {
    if (last)
      state(last)->next = c;
    else
      first = c;
    last = c;
    v->next = NULL;
  }
  v->height = h;
  if (c->kind == NUI_TAB && selected(c))
    h += GAP + layout(selected(c)->kids, x, y + h + GAP, w, enabled);
  return h;
}

static void draw_field(widget *v, int x, int y, int w, int rows, bool active) {
  const char *s = v->text;
  int row = 0, col = 0;
  for (size_t i = 0; i < v->cursor; i = advance(s, i)) {
    if (s[i] == '\n') {
      row++;
      col = 0;
    } else
      col++;
  }
  int cells = SDL_max(1, (w - 14) / 8);
  int top = SDL_max(0, row - rows + 1), left = SDL_max(0, col - cells + 1);
  v->top = top;
  v->left = left;
  int r = 0, a = 0;
  for (size_t i = 0; s[i] && r < top + rows; i = advance(s, i)) {
    if (s[i] == '\n') {
      r++;
      a = 0;
      continue;
    }
    if (r >= top && a >= left && a < left + cells) {
      char ch[] = {v->secret ? '*' : s[i], 0};
      label(x + 7 + (a - left) * 8, y + 7 + (r - top) * 13, 8, ch, TEXT, false);
    }
    a++;
  }
  if (active)
    rect(x + 6 + (col - left) * 8, y + 5 + (row - top) * 13, 1, 12, MINT);
}
static int64_t first_row(widget *v) { return SDL_max(0, v->value - 4); }
static void draw_list(nui_ctl *c, int x, int y, int w) {
  widget *v = state(c);
  int cols = count(c);
  bool table = c->kind == NUI_TABLE;
  int64_t start = first_row(v);
  nui_ctl *node = table ? NULL : nui_kid_at(c, start);
  y += 3;
  for (int i = -table; i < 5 && start + i <= v->high; i++, y += 14) {
    int64_t row = start + i;
    bool sel = i >= 0 && row == v->value;
    if (sel || i < 0)
      card(x + 3, y, w - 6, 14, sel ? ACTIVE : PANEL);
    if (table) {
      int j = 0;
      for (nui_ctl *k = c->kids; k; k = k->sib, j++)
        label(x + 6 + j * w / cols, y + 3, w / cols - 10,
              i < 0 ? state(k)->text : nui_table_cell(c, row, j),
              i < 0 ? BLUE
              : sel ? MINT
                    : TEXT,
              false);
    } else if (node) {
      int indent = 7 + node->col * 10;
      rect(x + indent, y + 5, 4, 4, sel ? MINT : EDGE);
      label(x + indent + 8, y + 3, w - indent - 10, state(node)->text,
            sel ? MINT : TEXT, false);
      node = node->sib;
    }
  }
}
static void draw(nui_ctl *c, bool enabled) {
  widget *v = state(c);
  if (v->hidden || v->width <= 0)
    return;
  enabled &= !v->disabled;
  int x = v->x, y = v->y - offset, w = v->width, h = v->height;
  bool active = c == focus;
  int fg = enabled ? TEXT : EDGE, tint = enabled ? MINT : EDGE;
  int mid = y + h / 2;
  if (c->kind == NUI_GROUP || c->kind == NUI_WINDOW || c->kind == NUI_BOX ||
      c->kind == NUI_GRID) {
    if (c->kind == NUI_GROUP) {
      card(x, y, w, h, WELL);
      label(x + 8, y + 7, w - 16, v->text, BLUE, false);
    }
    for (nui_ctl *k = c->kids; k; k = k->sib)
      draw(k, enabled);
    return;
  }
  if (c->kind == NUI_TAB && selected(c))
    draw(selected(c)->kids, enabled);
  if (y + h < TOP || y > bottom)
    return;
  if (active)
    card(x - 2, y - 2, w + 4, h + 4, MINT);
  int bg = active ? ACTIVE : field(c) || list(c) ? WELL : PANEL;
  if (active ||
      !(c->kind == NUI_LABEL || c->kind == NUI_SEP || c->kind == NUI_PROGRESS))
    card(x, y, w, h, bg);
  char buf[32];
  snprintf(buf, sizeof buf, "%lld", (long long)v->value);
  switch (c->kind) {
  case NUI_LABEL:
  case NUI_STATUS:
    label(x + 4, mid - 4, w - 8, v->text, enabled ? MUTED : EDGE, false);
    break;
  case NUI_BUTTON:
    card(x, y, w, h, active ? MINT : enabled ? 0x34527c : WELL);
    label(x, mid - 4, w, v->text, active ? BG : fg, true);
    break;
  case NUI_CHECKBOX:
    card(x + 7, mid - 6, 21, 12, v->value ? tint : EDGE);
    card(x + (v->value ? 18 : 9), mid - 4, 8, 8, v->value ? BG : TEXT);
    label(x + 34, mid - 4, w - 36, v->text, fg, false);
    break;
  case NUI_SEP:
    rect(x, mid, w, 1, EDGE);
    break;
  case NUI_ENTRY:
  case NUI_MULTILINE:
    draw_field(v, x, y, w, c->kind == NUI_ENTRY ? 1 : 3, active);
    break;
  case NUI_SPIN:
  case NUI_COMBO: {
    nui_ctl *k = selected(c);
    label(x + 4, mid - 4, 12, "<", tint, true);
    label(x + w - 16, mid - 4, 12, ">", tint, true);
    label(x + 16, mid - 4, w - 32,
          c->kind == NUI_SPIN ? buf
          : k                 ? state(k)->text
                              : "",
          fg, true);
    break;
  }
  case NUI_TAB:
  case NUI_RADIO: {
    int n = count(c), i = 0;
    for (nui_ctl *k = c->kids; k; k = k->sib, i++) {
      int a = x + w * i / n, b = x + w * (i + 1) / n;
      bool on = i == v->value;
      if (on)
        card(a + 2, y + 2, b - a - 4, h - 4, tint);
      if (c->kind == NUI_RADIO) {
        card(a + 5, mid - 4, 8, 8, on ? BG : EDGE);
        if (on)
          rect(a + 7, mid - 2, 4, 4, tint);
        a += 13;
      }
      label(a, mid - 4, b - a, state(k)->text, on ? BG : fg, true);
    }
    break;
  }
  case NUI_SLIDER:
  case NUI_PROGRESS: {
    bool slider = c->kind == NUI_SLIDER;
    int span = SDL_max(1, w - (slider ? 58 : 0)), a = x + (slider ? 10 : 0);
    double range = (double)v->high - v->low;
    int done = range > 0
                   ? span * SDL_clamp(((double)v->value - v->low) / range, 0, 1)
                   : 0;
    card(a, mid - 3, span, 6, EDGE);
    card(a, mid - 3, done, 6, tint);
    if (slider) {
      card(a + done - 4, mid - 7, 8, 14, fg);
      label(x + w - 44, mid - 4, 44, buf, fg, true);
    }
    break;
  }
  case NUI_TREE:
  case NUI_TABLE:
    draw_list(c, x, y, w);
    break;
  case NUI_CANVAS:
    if (c->drawfn) {
      SDL_Rect old, clip;
      SDL_GetRenderClipRect(renderer, &old);
      if (SDL_GetRectIntersection(&old, &(SDL_Rect){x, y, w, h}, &clip)) {
        SDL_SetRenderClipRect(renderer, &clip);
        canvas = c;
        ink = TEXT;
        c->drawfn(c, c->celldata);
        canvas = NULL;
        SDL_SetRenderClipRect(renderer, &old);
      }
    }
    break;
  }
}

enum { KEYS = 50, KEY_H = 17, KEYBOARD = 5 * KEY_H + 7 };
static const char *letters(void) {
  return shift ? "1234567890QWERTYUIOPASDFGHJKL:ZXCVBNM_?!@#+="
               : "1234567890qwertyuiopasdfghjkl;zxcvbnm,./-@'+";
}
static void keyboard(void) {
  static const char *special[] = {"Aa", "Sp", "<-", "NL", "OK", "X"};
  rect(0, bottom, width, KEYBOARD, PANEL);
  for (int i = 0; i < KEYS; i++) {
    int a = i % 10 * width / 10, b = (i % 10 + 1) * width / 10,
        y = bottom + 4 + i / 10 * KEY_H;
    char s[] = {i < 44 ? letters()[i] : 0, 0};
    card(a + 1, y, b - a - 2, KEY_H - 2, i == key ? MINT : WELL);
    label(a, y + 4, b - a, i < 44 ? s : special[i - 44],
          i == key ? BG
          : i < 44 ? TEXT
                   : BLUE,
          true);
  }
}
static nui_ctl *command(int index) {
  for (nui_ctl *c = menu->kids; c; c = c->sib)
    if (!state(c)->hidden && !state(c)->disabled && index-- == 0)
      return c;
  return NULL;
}
static int menu_top(void) {
  return SDL_max(0, menu_row - (height - TOP - FOOT) / ROW + 1);
}
static void paint(void) {
  dirty = false;
  int pw, ph;
  if (!SDL_GetRenderOutputSize(renderer, &pw, &ph) || pw <= 0 || ph <= 0)
    return;
  int scale = SDL_max(1, SDL_min(pw / 300, ph / 200));
  width = pw / scale;
  height = ph / scale;
  SDL_SetRenderScale(renderer, scale, scale);
  first = last = NULL;
  int margin = SDL_max(10, (width - 480) / 2);
  extent = layout(screen_root, margin, TOP + 4, width - 2 * margin, true) + 8;
  nui_ctl *next = NULL;
  for (nui_ctl *c = first; c; c = state(c)->next) {
    if (c == focus)
      next = c;
    if (c == requested_focus) {
      next = c;
      break;
    }
  }
  if (!next)
    next = first;
  if (next != focus || requested_focus) {
    key = -1;
    follow = true;
  }
  focus = next;
  requested_focus = NULL;
  if (field(focus) && !state(focus)->readonly) {
    if (!SDL_TextInputActive(window))
      SDL_StartTextInput(window);
  } else if (SDL_TextInputActive(window))
    SDL_StopTextInput(window);
  bottom = height - FOOT - (key >= 0 ? KEYBOARD : 0);
  if (focus && follow) {
    widget *v = state(focus);
    offset =
        SDL_min(v->y - TOP - 3, SDL_max(offset, v->y + v->height - bottom + 3));
  }
  follow = false;
  offset = SDL_clamp(offset, 0, SDL_max(0, extent - bottom + TOP));
  color(BG);
  SDL_RenderClear(renderer);
  rect(0, 0, width, TOP - 4, WELL);
  for (int i = 0; i < 3; i++)
    rect(10 + 4 * i, 13 - 3 * i, 2, 4 + 3 * i, MINT);
  label(28, 8, width - 98, state(screen_root)->text, TEXT, false);
  if (menus)
    label(width - 70, 8, 66, "F10 MENU", BLUE, false);
  SDL_SetRenderClipRect(renderer, &(SDL_Rect){0, TOP, width, bottom - TOP});
  draw(screen_root, true);
  SDL_SetRenderClipRect(renderer, NULL);
  int room = bottom - TOP;
  if (extent > room)
    rect(width - 5, TOP + offset * room / extent, 2, room * room / extent,
         BLUE);
  if (key >= 0)
    keyboard();
  rect(0, height - FOOT, width, FOOT, WELL);
  const char *hint = "A Select";
  if (key >= 0)
    hint = "A Type   B Close";
  else if (field(focus))
    hint = "A Keyboard";
  else if (focus && list(focus))
    hint = "Up/Down Row";
  else if (focus && (choice_widget(focus) || focus->kind == NUI_SLIDER ||
                     focus->kind == NUI_SPIN))
    hint = "<> Change";
  label(10, height - 14, width - 90, menu ? "A Select   B Back" : hint, MINT,
        false);
  label(width - 100, height - 14, 96, "L/R Navigate", MUTED, false);
  if (menu) {
    rect(0, 0, width, height - FOOT, BG);
    label(10, 8, width - 20, state(menu)->text, BLUE, false);
    for (int y = TOP, i = menu_top(); y + ROW <= height - FOOT; y += ROW, i++) {
      nui_ctl *c = command(i);
      if (!c)
        break;
      card(10, y, width - 20, ROW - 2, i == menu_row ? MINT : PANEL);
      label(18, y + 6, width - 36, state(c)->text, i == menu_row ? BG : TEXT,
            false);
    }
  }
  SDL_RenderPresent(renderer);
}
static void change(nui_ctl *c, int64_t n) {
  widget *v = state(c);
  if (n == v->value || n < v->low || n > v->high)
    return;
  v->value = n;
  dirty = true;
  nui_fire_click(c);
}

static void edit(nui_ctl *c, const char *s, bool back, bool del) {
  widget *v = state(c);
  if (v->readonly)
    return;
  size_t a = back ? previous(v->text, v->cursor) : v->cursor;
  size_t b = del ? advance(v->text, v->cursor) : v->cursor;
  size_t n = strlen(s);
  if (a == b && !n)
    return;
  char *out = malloc(a + n + strlen(v->text + b) + 1);
  if (!out)
    abort();
  memcpy(out, v->text, a);
  memcpy(out + a, s, n);
  strcpy(out + a + n, v->text + b);
  free(v->text);
  v->text = out;
  v->cursor = a + n;
  dirty = true;
  nui_fire_click(c);
}
static void navigate(bool forward) {
  if (!focus)
    return;
  nui_ctl *p = last;
  if (forward)
    p = state(focus)->next ? state(focus)->next : first;
  else if (focus != first) {
    p = first;
    while (p && state(p)->next != focus)
      p = state(p)->next;
  }
  if (p)
    nui_focus(p);
}
static void type_key(nui_ctl *c) {
  switch (key) {
  case 44:
    shift = !shift;
    break;
  case 45:
    edit(c, " ", false, false);
    break;
  case 46:
    edit(c, "", true, false);
    break;
  case 47:
    if (c->kind == NUI_MULTILINE)
      edit(c, "\n", false, false);
    break;
  case 48:
    key = -1;
    nui_fire_submit(c);
    break;
  case 49:
    key = -1;
    break;
  default:
    edit(c, (char[]){letters()[key], 0}, false, false);
    break;
  }
}
static void open_menu(nui_ctl *m) {
  menu = m;
  menu_row = 0;
  if (menu && (state(menu)->disabled || state(menu)->hidden || !command(0)))
    menu = NULL;
  dirty = true;
}
static void action(nui_sdl_action a) {
  dirty = follow = true;
  nui_ctl *c = focus;
  int d =
      (a == NUI_SDL_UP || a == NUI_SDL_LEFT || a == NUI_SDL_PREVIOUS) ? -1 : 1;
  if (menu) {
    if (a == NUI_SDL_ACCEPT) {
      nui_ctl *cmd = command(menu_row);
      open_menu(NULL);
      if (cmd && cmd->kind == NUI_MENU)
        open_menu(cmd);
      else
        nui_fire_click(cmd);
    } else if (a == NUI_SDL_BACK || a == NUI_SDL_MENU)
      open_menu(NULL);
    else if (command(menu_row + d))
      menu_row += d;
    return;
  }
  if (key >= 0 && field(c)) {
    if (a == NUI_SDL_BACK)
      key = -1;
    else if (a == NUI_SDL_ACCEPT)
      type_key(c);
    else if (a == NUI_SDL_DELETE)
      edit(c, "", true, false);
    else
      key =
          (key + KEYS + d * ((a == NUI_SDL_UP || a == NUI_SDL_DOWN) ? 10 : 1)) %
          KEYS;
    return;
  }
  if (a == NUI_SDL_BACK) {
    if (modal)
      result = -1;
    else
      nui_quit();
    return;
  }
  if (a == NUI_SDL_MENU) {
    open_menu(menus);
    return;
  }
  if (!c) {
    if (a <= NUI_SDL_RIGHT)
      offset += d * ROW;
    return;
  }
  widget *v = state(c);
  bool horizontal = a == NUI_SDL_LEFT || a == NUI_SDL_RIGHT;
  if (a == NUI_SDL_CONTEXT)
    open_menu(c->popup);
  else if (a == NUI_SDL_DELETE) {
    if (field(c))
      edit(c, "", true, false);
  } else if (a == NUI_SDL_ACCEPT) {
    if (field(c)) {
      if (!v->readonly)
        key = 0;
    } else if (c->kind == NUI_CHECKBOX) {
      v->value = !v->value;
      nui_fire_click(c);
    } else if (choice_widget(c) && v->high >= 0)
      change(c, v->value >= v->high ? 0 : v->value + 1);
    else if (list(c)) {
      if (v->value < 0)
        change(c, 0);
      else
        nui_fire_submit(c);
    } else if (c->kind == NUI_BUTTON)
      nui_fire_click(c);
    else if (c->mousefn) {
      nui_fire_mouse(c, v->width / 2, v->height / 2, 1, true, false);
      nui_fire_mouse(c, v->width / 2, v->height / 2, 1, false, false);
    }
  } else if (horizontal && field(c)) {
    v->cursor =
        d < 0 ? previous(v->text, v->cursor) : advance(v->text, v->cursor);
  } else if (horizontal && (choice_widget(c) || c->kind == NUI_SLIDER ||
                            c->kind == NUI_SPIN)) {
    if (d < 0 ? v->value > v->low : v->value < v->high)
      change(c, v->value + d);
  } else if ((a == NUI_SDL_UP || a == NUI_SDL_DOWN) && list(c) &&
             (d < 0 ? v->value > 0 : v->value < v->high))
    change(c, v->value + d);
  else
    navigate(d > 0);
}

static void keydown(SDL_KeyboardEvent *e) {
  switch (e->key) {
  case SDLK_UP:
    action(NUI_SDL_UP);
    break;
  case SDLK_DOWN:
    action(NUI_SDL_DOWN);
    break;
  case SDLK_LEFT:
    action(NUI_SDL_LEFT);
    break;
  case SDLK_RIGHT:
    action(NUI_SDL_RIGHT);
    break;
  case SDLK_TAB:
    action(e->mod & SDL_KMOD_SHIFT ? NUI_SDL_PREVIOUS : NUI_SDL_NEXT);
    break;
  case SDLK_ESCAPE:
    action(NUI_SDL_BACK);
    break;
  case SDLK_F10:
    action(NUI_SDL_MENU);
    break;
  case SDLK_F2:
    action(NUI_SDL_CONTEXT);
    break;
  case SDLK_BACKSPACE:
    action(NUI_SDL_DELETE);
    break;
  case SDLK_SPACE:
    if (!field(focus) || menu)
      action(NUI_SDL_ACCEPT);
    break;
  case SDLK_RETURN:
  case SDLK_KP_ENTER:
    if (menu || key >= 0 || !field(focus))
      action(NUI_SDL_ACCEPT);
    else if (focus->kind == NUI_MULTILINE)
      edit(focus, "\n", false, false);
    else if (focus->submitfn)
      nui_fire_submit(focus);
    else
      navigate(true);
    break;
  case SDLK_HOME:
  case SDLK_END:
  case SDLK_DELETE:
    if (!menu && field(focus)) {
      widget *v = state(focus);
      if (e->key == SDLK_DELETE)
        edit(focus, "", false, true);
      else
        v->cursor = e->key == SDLK_HOME ? 0 : strlen(v->text);
      dirty = true;
    }
    break;
  }
}

static void pointer(SDL_Event *e) {
  SDL_ConvertEventToRenderCoordinates(renderer, e);
  bool motion = e->type == SDL_EVENT_MOUSE_MOTION,
       down = e->type == SDL_EVENT_MOUSE_BUTTON_DOWN;
  int x = motion ? e->motion.x : e->button.x,
      y = motion ? e->motion.y : e->button.y;
  int button = motion ? (drag ? 1 : 0) : e->button.button;
  nui_ctl *capture = drag;
  if (!motion && !down)
    drag = NULL;
  if (menu) {
    if (down) {
      int i = menu_top() + (y - TOP) / ROW;
      if (y >= TOP && y < height - FOOT && command(i)) {
        menu_row = i;
        action(NUI_SDL_ACCEPT);
      } else
        open_menu(NULL);
    }
    return;
  }
  if (key >= 0) {
    if (down) {
      int i = (y - bottom - 4) / KEY_H * 10 + x * 10 / width;
      if (y >= bottom && i >= 0 && i < KEYS) {
        key = i;
        action(NUI_SDL_ACCEPT);
      } else
        action(NUI_SDL_BACK);
    }
    return;
  }
  if (down && y < TOP && x >= width - 70) {
    open_menu(menus);
    return;
  }
  if (!capture && (y < TOP || y >= bottom))
    return;
  y += offset;
  for (nui_ctl *c = first; c; c = state(c)->next) {
    widget *v = state(c);
    int dx = x - v->x, dy = y - v->y;
    if (capture ? capture != c
                : dx < 0 || dy < 0 || dx >= v->width || dy >= v->height)
      continue;
    if (down) {
      focus = c;
      dirty = true;
      if (button == 3) {
        open_menu(c->popup);
        return;
      }
      if (button == 1)
        drag = c;
    }
    if ((down || drag) && button == 1 && c->kind == NUI_SLIDER) {
      double f = SDL_clamp((dx - 10.0) / SDL_max(1, v->width - 58), 0, 1);
      double value = v->low + f * ((double)v->high - v->low);
      change(c, value >= v->high  ? v->high
                : value <= v->low ? v->low
                                  : (int64_t)SDL_round(value));
    } else if (down && button == 1) {
      if (list(c) && dy >= 3) {
        int row = (dy - 3) / 14 - (c->kind == NUI_TABLE);
        if (row >= 0 && row < 5)
          change(c, first_row(v) + row);
      } else if (c->kind == NUI_TAB || c->kind == NUI_RADIO)
        change(c, dx * (v->high + 1) / v->width);
      else if (c->kind == NUI_SPIN || c->kind == NUI_COMBO)
        action(dx < v->width / 2 ? NUI_SDL_LEFT : NUI_SDL_RIGHT);
      else if (c->kind == NUI_BUTTON || c->kind == NUI_CHECKBOX)
        action(NUI_SDL_ACCEPT);
      else if (field(c)) {
        size_t i = 0;
        for (size_t r = 0; r < v->top + (dy - 1) / 13; r++) {
          const char *p = strchr(v->text + i, '\n');
          if (!p)
            break;
          i = p - v->text + 1;
        }
        for (int j = 0;
             j < v->left + (dx - 3) / 8 && v->text[i] && v->text[i] != '\n';
             j++)
          i = advance(v->text, i);
        v->cursor = i;
      }
    }
    if (c->mousefn)
      nui_fire_mouse(c, dx, dy, button, down || drag, motion);
    return;
  }
}
// SDL also emits raw joystick events for mapped gamepads. Open each once.
typedef struct device {
  SDL_JoystickID id;
  SDL_Gamepad *pad;
  SDL_Joystick *joy;
  int axis[2];
  struct device *next;
} device;
static device *devices;
// Only directional inputs repeat. Keep the queue asleep between steps.
static SDL_JoystickID held;
static nui_sdl_action direction;
static int64_t repeat_at;
static void hold(SDL_JoystickID id, nui_sdl_action a) {
  held = id;
  direction = a;
  repeat_at = now_ms() + 400;
  action(a);
}
static int repeat_timeout(int wait) {
  if (!held)
    return wait;
  int64_t now = now_ms();
  if (now >= repeat_at) {
    repeat_at = now + 85;
    action(direction);
  }
  int delay = repeat_at - now;
  return wait < 0 || delay < wait ? delay : wait;
}
static void remove_device(SDL_JoystickID id) {
  for (device **p = &devices; *p; p = &(*p)->next) {
    device *d = *p;
    if (d->id != id)
      continue;
    if (held == id)
      held = 0;
    *p = d->next;
    if (d->pad)
      SDL_CloseGamepad(d->pad);
    else
      SDL_CloseJoystick(d->joy);
    free(d);
    return;
  }
}
static void add_device(SDL_JoystickID id) {
  device *d = calloc(1, sizeof *d);
  if (!d)
    abort();
  d->id = id;
  if (SDL_IsGamepad(id))
    d->pad = SDL_OpenGamepad(id);
  if (!d->pad)
    d->joy = SDL_OpenJoystick(id);
  if (!d->pad && !d->joy) {
    free(d);
    return;
  }
  d->next = devices;
  devices = d;
}
static void controller(SDL_Event *e) {
  bool mapped = e->type == SDL_EVENT_GAMEPAD_BUTTON_DOWN ||
                e->type == SDL_EVENT_GAMEPAD_AXIS_MOTION;
  SDL_JoystickID id = mapped ? e->gbutton.which : e->jbutton.which;
  device *d = devices;
  while (d && d->id != id)
    d = d->next;
  if (!d || mapped != !!d->pad)
    return;
  if (e->type == SDL_EVENT_GAMEPAD_AXIS_MOTION ||
      e->type == SDL_EVENT_JOYSTICK_AXIS_MOTION) {
    int axis = mapped ? e->gaxis.axis : e->jaxis.axis;
    int value = mapped ? e->gaxis.value : e->jaxis.value;
    if (axis > 1)
      return;
    if (SDL_abs(value) < 9000) {
      if (d->axis[axis] && held == id &&
          (direction == NUI_SDL_UP || direction == NUI_SDL_DOWN) == axis)
        held = 0;
      d->axis[axis] = 0;
    }
    int dir = value > 16000 ? 1 : value < -16000 ? -1 : 0;
    if (dir && dir != d->axis[axis]) {
      d->axis[axis] = dir;
      hold(id, axis ? (dir > 0 ? NUI_SDL_DOWN : NUI_SDL_UP)
                    : (dir > 0 ? NUI_SDL_RIGHT : NUI_SDL_LEFT));
    }
  } else if (e->type == SDL_EVENT_JOYSTICK_HAT_MOTION) {
    int hat = e->jhat.value;
    if (held == id)
      held = 0;
    if (hat & SDL_HAT_UP)
      hold(id, NUI_SDL_UP);
    else if (hat & SDL_HAT_DOWN)
      hold(id, NUI_SDL_DOWN);
    else if (hat & SDL_HAT_LEFT)
      hold(id, NUI_SDL_LEFT);
    else if (hat & SDL_HAT_RIGHT)
      hold(id, NUI_SDL_RIGHT);
  } else {
    if (held == id)
      held = 0;
    switch (mapped ? e->gbutton.button : e->jbutton.button) {
    case SDL_GAMEPAD_BUTTON_SOUTH:
      action(NUI_SDL_ACCEPT);
      break;
    case SDL_GAMEPAD_BUTTON_EAST:
    case SDL_GAMEPAD_BUTTON_BACK:
      action(NUI_SDL_BACK);
      break;
    case SDL_GAMEPAD_BUTTON_WEST:
      action(NUI_SDL_DELETE);
      break;
    case SDL_GAMEPAD_BUTTON_NORTH:
      action(NUI_SDL_CONTEXT);
      break;
    case SDL_GAMEPAD_BUTTON_START:
      action(NUI_SDL_MENU);
      break;
    case SDL_GAMEPAD_BUTTON_LEFT_SHOULDER:
      action(NUI_SDL_PREVIOUS);
      break;
    case SDL_GAMEPAD_BUTTON_RIGHT_SHOULDER:
      action(NUI_SDL_NEXT);
      break;
    case SDL_GAMEPAD_BUTTON_DPAD_UP:
      hold(id, NUI_SDL_UP);
      break;
    case SDL_GAMEPAD_BUTTON_DPAD_DOWN:
      hold(id, NUI_SDL_DOWN);
      break;
    case SDL_GAMEPAD_BUTTON_DPAD_LEFT:
      hold(id, NUI_SDL_LEFT);
      break;
    case SDL_GAMEPAD_BUTTON_DPAD_RIGHT:
      hold(id, NUI_SDL_RIGHT);
      break;
    }
  }
}

static void dispatch(SDL_Event *e) {
  if (e->type == action_event) {
    action(e->user.code);
    return;
  }
  switch (e->type) {
  case SDL_EVENT_QUIT:
  case SDL_EVENT_WINDOW_CLOSE_REQUESTED:
    nui_quit();
    break;
  case SDL_EVENT_WINDOW_EXPOSED:
  case SDL_EVENT_WINDOW_PIXEL_SIZE_CHANGED:
  case SDL_EVENT_RENDER_DEVICE_RESET:
    dirty = true;
    break;
  case SDL_EVENT_KEY_DOWN:
    keydown(&e->key);
    break;
  case SDL_EVENT_TEXT_INPUT:
    if (field(focus) && !menu)
      edit(focus, e->text.text, false, false);
    break;
  case SDL_EVENT_MOUSE_BUTTON_DOWN:
  case SDL_EVENT_MOUSE_BUTTON_UP:
  case SDL_EVENT_MOUSE_MOTION:
    pointer(e);
    break;
  case SDL_EVENT_MOUSE_WHEEL:
    if (!menu && key < 0) {
      offset -= e->wheel.y * ROW;
      dirty = true;
    }
    break;
  case SDL_EVENT_JOYSTICK_ADDED:
    add_device(e->jdevice.which);
    break;
  case SDL_EVENT_JOYSTICK_REMOVED:
    remove_device(e->jdevice.which);
    break;
  case SDL_EVENT_WINDOW_FOCUS_LOST:
    held = 0;
    drag = NULL;
    break;
  case SDL_EVENT_GAMEPAD_BUTTON_UP:
    if (held == e->gbutton.which &&
        e->gbutton.button >= SDL_GAMEPAD_BUTTON_DPAD_UP &&
        e->gbutton.button <= SDL_GAMEPAD_BUTTON_DPAD_RIGHT)
      held = 0;
    break;
  case SDL_EVENT_JOYSTICK_BUTTON_UP:
    if (held == e->jbutton.which &&
        e->jbutton.button >= SDL_GAMEPAD_BUTTON_DPAD_UP &&
        e->jbutton.button <= SDL_GAMEPAD_BUTTON_DPAD_RIGHT)
      held = 0;
    break;
  case SDL_EVENT_GAMEPAD_BUTTON_DOWN:
  case SDL_EVENT_GAMEPAD_AXIS_MOTION:
  case SDL_EVENT_JOYSTICK_AXIS_MOTION:
  case SDL_EVENT_JOYSTICK_BUTTON_DOWN:
  case SDL_EVENT_JOYSTICK_HAT_MOTION:
    controller(e);
    break;
  }
}
static bool create_window(void) {
  if (window)
    return true;
  if (!screen_root)
    return false;
  window =
      SDL_CreateWindow(state(screen_root)->text, screen_root->w, screen_root->h,
                       SDL_WINDOW_RESIZABLE | SDL_WINDOW_HIGH_PIXEL_DENSITY);
  if (window) {
    renderer = SDL_CreateRenderer(window, NULL);
    if (!renderer)
      renderer = SDL_CreateRenderer(window, "software");
  }
  if (!renderer) {
    fprintf(stderr, "nui: %s\n", SDL_GetError());
    if (window)
      SDL_DestroyWindow(window);
    window = NULL;
    return false;
  }
  SDL_SetWindowMinimumSize(window, 240, 180);
  return true;
}
void nui_main(void) {
  running = true;
  while (running) {
    int wait = next_timeout();
    if (running)
      wait = repeat_timeout(wait);
    if (!running)
      break;
    if (screen_root) {
      if (!create_window())
        break;
      if (dirty)
        paint();
    } else if (wait < 0)
      break;
    if (!running)
      break;
    SDL_Event e;
    if (SDL_WaitEventTimeout(&e, dirty && screen_root ? 0 : wait))
      dispatch(&e);
  }
  while (devices)
    remove_device(devices->id);
  if (renderer)
    SDL_DestroyRenderer(renderer);
  if (window)
    SDL_DestroyWindow(window);
  renderer = NULL;
  window = NULL;
  focus = drag = menu = NULL;
  key = -1;
  finish_loop();
}

// A modal page uses the same navigation, keyboard and renderer as the app.
// Keep its temporary controls out of the process-lifetime control registry.
static void answer(nui_ctl *c, void *data) { result = data ? -1 : 1; }
static char *dialog(const char *title, const char *body, const char *init) {
  if (modal || !create_window())
    return NULL;
  nui_ctl *root = screen_root, *saved = focus, *commands = menus;
  int scroll = offset;
  widget page = {.text = (char *)(title ? title : "")},
         message = {.text = (char *)(body ? body : "")}, value = {0},
         ok = {.text = "OK"}, cancel = {.text = "Cancel"};
  nui_ctl no = {.kind = NUI_BUTTON,
                .native = &cancel,
                .cb = answer,
                .cb_data = &cancel},
          yes = {.kind = NUI_BUTTON,
                 .native = &ok,
                 .cb = answer,
                 .sib = init ? &no : NULL},
          entry = {.kind = NUI_ENTRY,
                   .native = &value,
                   .sib = &yes,
                   .submitfn = answer},
          info = {.kind = NUI_LABEL,
                  .native = &message,
                  .sib = init ? &entry : &yes},
          win = {.kind = NUI_WINDOW, .native = &page, .kids = &info};
  set_text(&entry, init);
  held = 0;
  modal = true;
  result = 0;
  menus = menu = drag = requested_focus = NULL;
  key = -1;
  nui_show(&win);
  bool was_running = running;
  running = true;
  while (running && !result) {
    if (dirty)
      paint();
    SDL_Event e;
    if (SDL_WaitEvent(&e))
      dispatch(&e);
    else
      break;
  }
  running = running && was_running;
  held = 0;
  modal = false;
  screen_root = root;
  menus = commands;
  focus = saved;
  first = last = drag = NULL;
  key = -1;
  offset = scroll;
  dirty = true;
  if (result == 1 && init)
    return value.text;
  free(value.text);
  return NULL;
}
void nui_msg_box(const char *title, const char *body) {
  dialog(title, body, NULL);
}
void nui_warn_box(const char *title, const char *body) {
  dialog(title, body, NULL);
}
char *nui_prompt(const char *title, const char *body, const char *init) {
  return dialog(title, body, init ? init : "");
}
char *nui_open_file(void) { return nui_prompt("Open", "Path", ""); }
int64_t nui_pick_color(const char *title, int64_t rgb) {
  char buf[7];
  snprintf(buf, sizeof buf, "%06x", (unsigned)rgb & 0xffffff);
  char *s = nui_prompt(title, "RRGGBB", buf);
  if (!s)
    return -1;
  long value = strlen(s) == 6 && strspn(s, "0123456789abcdefABCDEF") == 6
                   ? strtol(s, NULL, 16)
                   : -1;
  free(s);
  return value;
}
#endif
