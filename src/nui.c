#include "internal.h"

char *nui_copy(const char *text) {
  if (!text)
    return NULL;
  size_t size = strlen(text) + 1;
  char *copy = malloc(size);
  if (!copy)
    abort();
  return memcpy(copy, text, size);
}
nui_ctl *nui_ctls = NULL;

nui_ctl *nui_ctl_new(int64_t kind, nui_handle native) {
  nui_ctl *c = calloc(1, sizeof *c);
  if (!c)
    abort();
  c->kind = kind;
  c->native = native;
  c->reg = nui_ctls;
  nui_ctls = c;
  return c;
}

// Registered control by toolkit handle, optionally of one kind only.
nui_ctl *nui_ctl_find(nui_handle native, int64_t kind) {
  nui_ctl *c = nui_ctls;
  while (c) {
    if (c->native == native && (kind < 0 || c->kind == kind))
      return c;
    c = c->reg;
  }
  return NULL;
}

void nui_kid_add(nui_ctl *parent, nui_ctl *c) {
  nui_ctl *k = parent->kids;
  if (!k) {
    parent->kids = c;
    return;
  }
  while (k->sib)
    k = k->sib;
  k->sib = c;
}

nui_ctl *nui_kid_at(nui_ctl *parent, int64_t index) {
  nui_ctl *k = parent->kids;
  while (k && index > 0) {
    k = k->sib;
    index--;
  }
  return index == 0 ? k : NULL;
}

void nui_radio_clicked(nui_ctl *button, void *group) { nui_fire_click(group); }

void nui_fire_click(nui_ctl *c) {
  if (c && c->cb)
    c->cb(c, c->cb_data);
}

void nui_on_click(nui_ctl *c, nui_callback *fn, void *data) {
  c->cb = fn;
  c->cb_data = data;
}

// Callback holder for timers and queued calls (native = backend timer id).
nui_ctl *nui_timer_ctl(nui_callback *fn, void *data, nui_handle native) {
  nui_ctl *t = nui_ctl_new(NUI_TIMER, native);

  nui_on_click(t, fn, data);
  return t;
}

void nui_fire_submit(nui_ctl *c) {
  if (c && c->submitfn)
    c->submitfn(c, c->submitdata);
}

void nui_on_submit(nui_ctl *c, nui_callback *fn, void *data) {
  c->submitfn = fn;
  c->submitdata = data;
}

void nui_on_mouse(nui_ctl *c, nui_callback *fn, void *data) {
  c->mousefn = fn;
  c->mousedata = data;
}

void nui_fire_mouse(nui_ctl *c, int64_t x, int64_t y, int64_t button,
                    bool pressed, bool motion) {
  if (!c)
    return;
  c->mouse_x = x;
  c->mouse_y = y;
  c->mouse_button = button;
  c->mouse_pressed = pressed;
  c->mouse_motion = motion;
  if (c->mousefn)
    c->mousefn(c, c->mousedata);
}

int64_t nui_mouse_x(nui_ctl *c) { return c->mouse_x; }

int64_t nui_mouse_y(nui_ctl *c) { return c->mouse_y; }

int64_t nui_mouse_button(nui_ctl *c) { return c->mouse_button; }

bool nui_mouse_pressed(nui_ctl *c) { return c->mouse_pressed; }

bool nui_mouse_motion(nui_ctl *c) { return c->mouse_motion; }

// pull one cell's text from the table's data-source callback
const char *nui_table_cell(nui_ctl *t, int64_t row, int64_t col) {
  nui_cell_callback *fn = t->cellfn;

  if (!fn)
    return "";
  return fn(t, row, col, t->celldata);
}
