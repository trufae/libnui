#define _XOPEN_SOURCE 700
#include "internal.h"
#if NUI_BACKEND == NUI_TERM
#include <curses.h>
#define COLOR(i) COLOR_PAIR((i) + 1)
#define ACCENT COLOR(6)
#define BOLD A_BOLD
#define REVERSE A_REVERSE
#define DIM A_DIM
#define UNDERLINE A_UNDERLINE
#include "terminal.inc"

static bool active;
static void clear_view(const char *title) {
  erase();
  if (cols_count > 2) {
    attrset(BOLD | ACCENT);
    mvaddnstr(0, 1, title, cols_count - 2);
  }
}
static void show_caret(int y, int x) {
  curs_set(y >= 0);
  if (y >= 0)
    move(y, x);
  refresh();
}
static void put_text(int y, int x, const char *s, size_t n, int style) {
  attrset(style);
  mvaddnstr(y, x, s, n);
}
static void fill(int y, int x, int width, char ch, int style) {
  attrset(style);
  mvhline(y, x, ch, width);
}

// Temporary questions and commands share the bottom line of the app.
static void question(const char *title, const char *body, widget *value) {
  lines_count = LINES;
  cols_count = COLS;
  attrset(BOLD | ACCENT);
  move(lines_count - 1, 0);
  clrtoeol();
  printw("%.*s ", cols_count / 3, title ? title : "");
  addnstr(body ? body : "", cols_count / 3);
  caret_y = -1;
  if (value) {
    int room = cols_count - getcurx(stdscr) - 2;
    if (room > 0) {
      field_view(value, LINES - 1, getcurx(stdscr) + 1, room, 1, ACCENT, true);
    }
  }
  show_caret(caret_y, caret_x);
  timeout(-1);
  dirty = true;
}
static int choose_action(const char *title, const char **items, int count) {
  int current = 0;
  dirty = true;
  timeout(-1);
  curs_set(0);
  for (;;) {
    lines_count = LINES;
    cols_count = COLS;
    int rows = count < LINES - 2 ? count : LINES - 2;
    if (rows <= 0)
      return -1;
    int start = current >= rows ? current - rows + 1 : 0;
    int top = LINES - rows - 2;
    attrset(BOLD | ACCENT);
    move(top, 0);
    clrtoeol();
    addnstr(title, COLS - 1);
    for (int i = 0; i < rows; i++) {
      int style = start + i == current ? REVERSE | BOLD : 0;
      fill(top + 1 + i, 0, COLS, ' ', style);
      label(top + 1 + i, 1, COLS - 2, items[start + i], style);
    }
    fill(LINES - 1, 0, COLS, ' ', REVERSE);
    label(LINES - 1, 1, COLS - 2, "Up/Down select   Enter run   Esc cancel",
          REVERSE);
    switch (getch()) {
    case 27:
    case 3:
    case ERR:
      return -1;
    case KEY_UP:
    case KEY_BTAB:
      current = (current + count - 1) % count;
      break;
    case KEY_DOWN:
    case '\t':
      current = (current + 1) % count;
      break;
    case KEY_HOME:
      current = 0;
      break;
    case KEY_END:
      current = count - 1;
      break;
    case '\n':
    case '\r':
    case KEY_ENTER:
      return current;
    }
  }
}
void nui_msg_box(const char *title, const char *body) {
  if (active) {
    question(title, body, NULL);
    getch();
  } else
    fprintf(stderr, "%s: %s\n", title, body);
}
void nui_warn_box(const char *title, const char *body) {
  nui_msg_box(title, body);
}
char *nui_prompt(const char *title, const char *body, const char *init) {
  if (!active)
    return NULL;
  widget field = {.text = nui_copy(init ? init : "")};
  field.cursor = strlen(field.text);
  for (;;) {
    question(title, body, &field);
    int key = getch();
    if (key == '\n' || key == '\r' || key == KEY_ENTER)
      return field.text;
    if (key == 27 || key == 3 || key == ERR) {
      free(field.text);
      return NULL;
    }
    edit(&field, key);
  }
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

void nui_main(void) {
  running = true;
  SCREEN *term = NULL;
  if (screen_root && isatty(0) && isatty(1)) {
    term = newterm(NULL, stdout, stdin);
    if (!term)
      fprintf(stderr, "nui: cannot initialize terminal. Check TERM.\n");
  }
  active = term != NULL;
  if (active) {
    raw();
    if (!getenv("ESCDELAY"))
      set_escdelay(60);
    noecho();
    keypad(stdscr, TRUE);
    // Some terminals keep sending normal cursor keys in application mode.
    define_key("\033[A", KEY_UP);
    define_key("\033[B", KEY_DOWN);
    define_key("\033[C", KEY_RIGHT);
    define_key("\033[D", KEY_LEFT);
    define_key("\033[H", KEY_HOME);
    define_key("\033[F", KEY_END);
    curs_set(0);
    mouseinterval(0);
    mousemask(BUTTON1_PRESSED | BUTTON1_RELEASED | BUTTON3_PRESSED, NULL);
    if (has_colors()) {
      start_color();
      use_default_colors();
      for (int i = 0; i < 8 && i + 1 < COLOR_PAIRS; i++)
        init_pair(i + 1, i, -1);
    }
    dirty = true;
  }
  while (running) {
    int wait = next_timeout();
    if (!running)
      break;
    if (active) {
      lines_count = LINES;
      cols_count = COLS;
      if (dirty)
        redraw();
      if (!running)
        break;
      if (dirty)
        wait = 0;
      timeout(wait);
      int key = getch();
      if (key == KEY_MOUSE) {
        MEVENT e;
        if (getmouse(&e) == OK)
          mouse_input(e.x, e.y, e.bstate & BUTTON3_PRESSED ? 3 : 1,
                      e.bstate & (BUTTON1_PRESSED | BUTTON3_PRESSED), false);
      } else if (key != ERR)
        input(key);
    } else {
      if (wait < 0)
        break;
      struct timespec delay = {wait / 1000, (wait % 1000) * 1000000L};
      nanosleep(&delay, NULL);
    }
  }
  if (active) {
    endwin();
    delscreen(term);
    active = false;
  }
  finish_loop();
}
#endif
