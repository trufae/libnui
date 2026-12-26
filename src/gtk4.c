#include "internal.h"
#if NUI_BACKEND == NUI_GTK4

#include <gtk/gtk.h>

static GMainLoop *nui_gtk_loop;
static void *nui_gtk_win, *nui_gtk_outer, *nui_gtk_bar, *nui_gtk_grp;
static int nui_gtk_nwin, nui_gtk_nmenu;
static cairo_t *nui_cr;
static int nui_dlg_done, nui_dlg_gone, nui_response;
static char *nui_dlg_text;

void nui_init(void) { gtk_init(); }

void nui_quit(void) {
  if (nui_gtk_loop)
    g_main_loop_quit(nui_gtk_loop);
}

static void nui_gtk_clicked(void *obj, void *data) { nui_fire_click(data); }

static void nui_gtk_activated(void *obj, void *data) { nui_fire_submit(data); }

static void nui_gtk_menu_fire(void *action, void *param, void *data) {
  nui_fire_click(data);
}

// notify::* signals pass (obj, GParamSpec*, data): needs the 3-arg shape,
// nui_gtk_clicked here would misread the pspec as its user data
static void nui_gtk_notify(void *obj, void *pspec, void *data) {
  nui_fire_click(data);
}

static void nui_gtk_destroyed(void *win, void *data) {
  nui_gtk_nwin--;
  if (nui_gtk_nwin <= 0)
    nui_quit();
}

// Popovers parented to a text view must go before the view is disposed:
// GtkTextView's dispose loops over leftover children it does not own and
// never gets rid of them ("GtkPopoverMenu is not a child of GtkTextView"
// forever). Drop the popups of every control under this window.
static void nui_gtk_drop_popups(void *win) {
  nui_ctl *c;
  for (c = nui_ctls; c; c = c->reg) {
    if (c->popup && gtk_widget_get_root(c->popup) == win) {
      gtk_widget_unparent(c->popup);
      c->popup = 0;
    }
  }
}

static gboolean nui_gtk_close_request(void *win, void *data) {
  nui_gtk_drop_popups(win);
  return false; // let the default handler destroy the window
}

static void nui_gtk_draw(GtkDrawingArea *area, cairo_t *cr, int w, int h,
                         void *data) {
  nui_cr = cr;
  nui_fire_click(data);
  nui_cr = 0;
}

static void nui_gtk_motion(void *ctrl, double x, double y, void *data) {
  nui_ctl *c = data;
  nui_fire_mouse(c, x, y, c->mouse_button, c->mouse_pressed, true);
}

static void nui_gtk_press(void *gesture, int npress, double x, double y,
                          void *data) {
  nui_fire_mouse(data, x, y, 1, true, false);
}

static void nui_gtk_release(void *gesture, int npress, double x, double y,
                            void *data) {
  nui_fire_mouse(data, x, y, 1, false, false);
}

nui_ctl *nui_window_new(const char *title, int64_t w, int64_t h) {
  nui_gtk_win = gtk_window_new();
  gtk_window_set_title(nui_gtk_win, title);
  gtk_window_set_default_size(nui_gtk_win, w, h);
  g_signal_connect(nui_gtk_win, "destroy", G_CALLBACK(nui_gtk_destroyed), 0);
  g_signal_connect(nui_gtk_win, "close-request",
                   G_CALLBACK(nui_gtk_close_request), 0);
  nui_gtk_outer = gtk_box_new(1, 0);
  gtk_window_set_child(nui_gtk_win, nui_gtk_outer);
  nui_gtk_bar = 0; // each window gets its own menubar and action group
  nui_gtk_grp = g_simple_action_group_new();
  gtk_widget_insert_action_group(nui_gtk_win, "nui", nui_gtk_grp);
  nui_gtk_nwin++;
  nui_ctl *c = nui_ctl_new(NUI_WINDOW, nui_gtk_win);
  c->kids = nui_ctl_new(NUI_BOX, nui_gtk_outer); // per-window outer box
  return c;
}

// Boxes carry no margins of their own: nested rows would otherwise pad
// twice. The window's root child gets the outer margin in nui_window_set_child.
nui_ctl *nui_box_new(bool vertical) {
  return nui_ctl_new(NUI_BOX, gtk_box_new(vertical, 8));
}

nui_ctl *nui_grid_new(void) {
  void *g = gtk_grid_new();
  gtk_grid_set_row_spacing(g, 10);
  gtk_grid_set_column_spacing(g, 10);
  return nui_ctl_new(NUI_GRID, g);
}

void nui_grid_add(nui_ctl *g, nui_ctl *c, int64_t col, int64_t row) {
  gtk_grid_attach(g->native, c->native, col, row, 1, 1);
}

nui_ctl *nui_label_new(const char *text) {
  return nui_ctl_new(NUI_LABEL, gtk_label_new(text));
}

void nui_label_set_text(nui_ctl *l, const char *text) {
  gtk_label_set_text(l->native, text);
}

nui_ctl *nui_button_new(const char *text) {
  nui_ctl *c = nui_ctl_new(NUI_BUTTON, gtk_button_new_with_label(text));
  g_signal_connect(c->native, "clicked", G_CALLBACK(nui_gtk_clicked), c);
  return c;
}

void nui_button_set_text(nui_ctl *button, const char *text) {
  gtk_button_set_label(button->native, text);
}

nui_ctl *nui_entry_new(const char *text) {
  nui_ctl *c = nui_ctl_new(NUI_ENTRY, gtk_entry_new());
  gtk_editable_set_text(c->native, text);
  g_signal_connect(c->native, "changed", G_CALLBACK(nui_gtk_clicked), c);
  g_signal_connect(c->native, "activate", G_CALLBACK(nui_gtk_activated), c);
  return c;
}

char *nui_entry_text(nui_ctl *e) {
  const char *t = gtk_editable_get_text(e->native);
  return nui_copy(t);
}

void nui_entry_set_text(nui_ctl *e, const char *text) {
  gtk_editable_set_text(e->native, text);
}

nui_ctl *nui_checkbox_new(const char *text, bool checked) {
  nui_ctl *c = nui_ctl_new(NUI_CHECKBOX, gtk_check_button_new_with_label(text));
  gtk_check_button_set_active(c->native, checked);
  g_signal_connect(c->native, "toggled", G_CALLBACK(nui_gtk_clicked), c);
  return c;
}

bool nui_checkbox_checked(nui_ctl *c) {
  return gtk_check_button_get_active(c->native) & 1;
}

void nui_checkbox_set_checked(nui_ctl *c, bool checked) {
  g_signal_handlers_block_by_func(c->native, nui_gtk_clicked, c);
  gtk_check_button_set_active(c->native, checked);
  g_signal_handlers_unblock_by_func(c->native, nui_gtk_clicked, c);
}

nui_ctl *nui_slider_new(int64_t min, int64_t max) {
  double fmin = min, fmax = max;
  nui_ctl *c =
      nui_ctl_new(NUI_SLIDER, gtk_scale_new_with_range(0, fmin, fmax, 1.0));
  g_signal_connect(c->native, "value-changed", G_CALLBACK(nui_gtk_clicked), c);
  return c;
}

int64_t nui_slider_value(nui_ctl *s) { return gtk_range_get_value(s->native); }

void nui_slider_set_value(nui_ctl *s, int64_t value) {
  g_signal_handlers_block_by_func(s->native, nui_gtk_clicked, s);
  gtk_range_set_value(s->native, value);
  g_signal_handlers_unblock_by_func(s->native, nui_gtk_clicked, s);
}

nui_ctl *nui_progress_new(void) {
  return nui_ctl_new(NUI_PROGRESS, gtk_progress_bar_new());
}

void nui_progress_set(nui_ctl *p, int64_t percent) {
  double f = percent;
  gtk_progress_bar_set_fraction(p->native, f / 100.0);
}

nui_ctl *nui_separator_new(void) {
  return nui_ctl_new(NUI_SEP, gtk_separator_new(0));
}

nui_ctl *nui_canvas_new(int64_t w, int64_t h, nui_callback *drawfn,
                        void *data) {
  void *a = gtk_drawing_area_new();
  void *motion, *click;
  gtk_drawing_area_set_content_width(a, w);
  gtk_drawing_area_set_content_height(a, h);
  nui_ctl *c = nui_ctl_new(NUI_CANVAS, a);
  c->w = w;
  c->h = h;
  nui_on_click(c, drawfn, data);
  gtk_drawing_area_set_draw_func(a, &nui_gtk_draw, c, 0);
  motion = gtk_event_controller_motion_new();
  g_signal_connect(motion, "motion", G_CALLBACK(nui_gtk_motion), c);
  gtk_widget_add_controller(a, motion);
  click = gtk_gesture_click_new();
  gtk_gesture_single_set_button(click, 1);
  g_signal_connect(click, "pressed", G_CALLBACK(nui_gtk_press), c);
  g_signal_connect(click, "released", G_CALLBACK(nui_gtk_release), c);
  gtk_widget_add_controller(a, click);
  return c;
}

void nui_canvas_redraw(nui_ctl *c) { gtk_widget_queue_draw(c->native); }

void nui_set_color(double r, double g, double b) {
  cairo_set_source_rgb(nui_cr, r, g, b);
}

void nui_fill_rect(double x, double y, double w, double h) {
  cairo_rectangle(nui_cr, x, y, w, h);
  cairo_fill(nui_cr);
}

void nui_line(double x1, double y1, double x2, double y2) {
  cairo_set_line_width(nui_cr, 1.0);
  cairo_move_to(nui_cr, x1, y1);
  cairo_line_to(nui_cr, x2, y2);
  cairo_stroke(nui_cr);
}

nui_ctl *nui_menu_new(const char *title) {
  if (!nui_gtk_bar) {
    nui_gtk_bar = g_menu_new();
    gtk_box_prepend(nui_gtk_outer,
                    gtk_popover_menu_bar_new_from_model(nui_gtk_bar));
  }
  void *m = g_menu_new();
  g_menu_append_submenu(nui_gtk_bar, title, m);
  return nui_ctl_new(NUI_MENU, m);
}

nui_ctl *nui_menu_item(nui_ctl *m, const char *label, nui_callback *fn,
                       void *data) {
  char name[32], detailed[40];
  snprintf(name, sizeof name, "m%d", ++nui_gtk_nmenu);
  snprintf(detailed, sizeof detailed, "nui.%s", name);
  nui_ctl *c = nui_ctl_new(NUI_MENUITEM, g_simple_action_new(name, 0));
  nui_on_click(c, fn, data);
  g_signal_connect(c->native, "activate", G_CALLBACK(nui_gtk_menu_fire), c);
  g_action_map_add_action(nui_gtk_grp, c->native);
  g_menu_append(m->native, label, detailed);

  return c;
}

nui_ctl *nui_sub_menu(nui_ctl *m, const char *title) {
  void *sub = g_menu_new();
  g_menu_append_submenu(m->native, title, sub);
  return nui_ctl_new(NUI_MENU, sub);
}

nui_ctl *nui_popup_menu_new(void) {
  return nui_ctl_new(NUI_MENU, g_menu_new());
}

static void nui_gtk_context(void *gesture, int npress, double x, double y,
                            void *data) {
  nui_ctl *c = data;
  GdkRectangle rect = {x, y, 1, 1};
  gtk_popover_set_pointing_to(c->popup, &rect);
  gtk_popover_popup(c->popup);
}

// A popover menu parented to the control (the outer box for a window),
// shown by a right-click gesture. Actions resolve through the window's
// "nui" action group like menubar items.
void nui_context_menu(nui_ctl *c, nui_ctl *menu) {
  void *target = c->native;
  if (c->kind == NUI_WINDOW)
    target = c->kids->native;
  c->popup = gtk_popover_menu_new_from_model(menu->native);
  gtk_popover_set_has_arrow(c->popup, 0);
  gtk_widget_set_parent(c->popup, target);
  void *click = gtk_gesture_click_new();
  gtk_gesture_single_set_button(click, 3);
  gtk_event_controller_set_propagation_phase(click, 1); // GTK_PHASE_CAPTURE:
  g_signal_connect(click, "pressed", G_CALLBACK(nui_gtk_context), c); // beat
  gtk_widget_add_controller(target, click); // the text view's own menu
}

nui_ctl *nui_combo_new(void) {
  void *model = gtk_string_list_new(0);
  nui_ctl *c = nui_ctl_new(NUI_COMBO, gtk_drop_down_new(model, 0));
  c->model = model; // stash the string model to append items to
  g_signal_connect(c->native, "notify::selected", G_CALLBACK(nui_gtk_notify),
                   c);
  return c;
}

void nui_combo_add(nui_ctl *c, const char *text) {
  gtk_string_list_append(c->model, text);
}

int64_t nui_combo_selected(nui_ctl *c) {
  int32_t s = gtk_drop_down_get_selected(c->native);
  if (s == -1) // GTK_INVALID_LIST_POSITION is 0xFFFFFFFF
    return -1;
  return s;
}

void nui_combo_set_selected(nui_ctl *c, int64_t index) {
  gtk_drop_down_set_selected(c->native, index);
}

void nui_combo_clear(nui_ctl *c) {
  gtk_string_list_splice(c->model, 0, g_list_model_get_n_items(c->model), NULL);
}

nui_ctl *nui_radio_new(void) {
  nui_ctl *c = nui_ctl_new(NUI_RADIO, gtk_box_new(1, 4));
  return c;
}

static void radio_toggled(GtkCheckButton *button, void *data) {
  if (gtk_check_button_get_active(button))
    nui_fire_click(data);
}

void nui_radio_add(nui_ctl *r, const char *text) {
  void *btn = gtk_check_button_new_with_label(text);
  if (r->model) // group with the first button
    gtk_check_button_set_group(btn, r->model);
  else
    r->model = btn;
  gtk_box_append(r->native, btn);
  g_signal_connect(btn, "toggled", G_CALLBACK(radio_toggled), r);
  nui_ctl *k = nui_ctl_new(NUI_BUTTON, btn);
  nui_kid_add(r, k);
}

int64_t nui_radio_selected(nui_ctl *r) {
  int64_t i = 0;
  nui_ctl *k = r->kids;
  while (k) {
    if (gtk_check_button_get_active(k->native) & 1)
      return i;
    i++;
    k = k->sib;
  }
  return -1;
}

void nui_radio_set_selected(nui_ctl *r, int64_t index) {
  nui_ctl *target = nui_kid_at(r, index == -1 ? nui_radio_selected(r) : index);
  if (!target)
    return;
  g_signal_handlers_block_by_func(target->native, radio_toggled, r);
  gtk_check_button_set_active(target->native, index != -1);
  g_signal_handlers_unblock_by_func(target->native, radio_toggled, r);
}

nui_ctl *nui_spin_new(int64_t min, int64_t max) {
  double fmin = min, fmax = max;
  nui_ctl *c =
      nui_ctl_new(NUI_SPIN, gtk_spin_button_new_with_range(fmin, fmax, 1.0));
  g_signal_connect(c->native, "value-changed", G_CALLBACK(nui_gtk_clicked), c);
  return c;
}

int64_t nui_spin_value(nui_ctl *s) {
  return gtk_spin_button_get_value_as_int(s->native);
}

void nui_spin_set_value(nui_ctl *s, int64_t value) {
  double v = value;
  gtk_spin_button_set_value(s->native, v);
}

nui_ctl *nui_multiline_new(const char *text) {
  void *tv = gtk_text_view_new();
  gtk_text_buffer_set_text(gtk_text_view_get_buffer(tv), text, -1);
  gtk_text_view_set_wrap_mode(tv, 3); // GTK_WRAP_WORD_CHAR
  return nui_ctl_new(NUI_MULTILINE, tv);
}

void nui_multiline_set_text(nui_ctl *m, const char *text) {
  void *b = gtk_text_view_get_buffer(m->native);
  GtkTextIter start, end;
  gtk_text_buffer_set_text(b, text, -1);
  gtk_text_buffer_get_bounds(b, &start, &end);
  gtk_text_buffer_place_cursor(b, &end);
  gtk_text_view_scroll_to_mark(m->native, gtk_text_buffer_get_insert(b), 0.0, 1,
                               0.0, 1.0);
}

char *nui_multiline_text(nui_ctl *m) {
  void *b = gtk_text_view_get_buffer(m->native);
  GtkTextIter start, end;
  gtk_text_buffer_get_bounds(b, &start, &end);
  char *g = gtk_text_buffer_get_text(b, &start, &end, 0);
  char *t = nui_copy(g);
  g_free(g);
  return t;
}

void nui_multiline_set_editable(nui_ctl *m, bool on) {
  gtk_text_view_set_editable(m->native, on);
}

nui_ctl *nui_password_new(const char *text) {
  nui_ctl *c = nui_entry_new(text);
  gtk_entry_set_visibility(c->native, 0);
  return c;
}

nui_ctl *nui_group_new(const char *title) {
  return nui_ctl_new(NUI_GROUP, gtk_frame_new(title));
}

void nui_group_set_child(nui_ctl *g, nui_ctl *child) {
  gtk_frame_set_child(g->native, child->native);
}

nui_ctl *nui_tab_new(void) { return nui_ctl_new(NUI_TAB, gtk_notebook_new()); }

void nui_tab_add(nui_ctl *t, const char *label, nui_ctl *child) {
  gtk_notebook_append_page(t->native, child->native, gtk_label_new(label));
}

int64_t nui_tab_selected(nui_ctl *t) {
  return gtk_notebook_get_current_page(t->native);
}
void nui_tab_set_selected(nui_ctl *t, int64_t index) {
  if (index >= 0 && index < gtk_notebook_get_n_pages(t->native))
    gtk_notebook_set_current_page(t->native, index);
}

void nui_focus(nui_ctl *c) {
  if (c->kind == NUI_RADIO) {
    int64_t i = nui_radio_selected(c);
    c = nui_kid_at(c, i < 0 ? 0 : i);
    if (!c)
      return;
  }
  if (c->kind == NUI_TREE)
    gtk_widget_grab_focus(c->view);
  else if (c->native && GTK_IS_WIDGET(c->native))
    gtk_widget_grab_focus(c->native);
}

void nui_enable(nui_ctl *c, bool on) {
  gtk_widget_set_sensitive(c->native, on);
}

void nui_set_visible(nui_ctl *c, bool on) {
  gtk_widget_set_visible(c->native, on);
}

void nui_expand(nui_ctl *c, bool on) {
  gtk_widget_set_hexpand(c->native, on);
  if (c->kind == NUI_MULTILINE || c->kind == NUI_SCROLL ||
      c->kind == NUI_CANVAS)
    gtk_widget_set_vexpand(c->native,
                           on); // one-line controls keep their height
}

static gboolean nui_gtk_timer(void *data) {
  nui_fire_click(data);
  return 1; // G_SOURCE_CONTINUE
}

static gboolean nui_gtk_once(void *data) {
  nui_fire_click(data);
  return 0; // G_SOURCE_REMOVE
}

void nui_timer(int64_t ms, nui_callback *fn, void *data) {
  g_timeout_add(ms, &nui_gtk_timer, nui_timer_ctl(fn, data, 0));
}

void nui_queue_main(nui_callback *fn, void *data) {
  g_idle_add(&nui_gtk_once, nui_timer_ctl(fn, data, 0));
}

nui_ctl *nui_toolbar_new(void) {
  void *box = gtk_box_new(0, 6); // horizontal
  gtk_widget_add_css_class(box, "toolbar");
  gtk_widget_set_margin_top(box, 6);
  gtk_widget_set_margin_bottom(box, 6);
  gtk_widget_set_margin_start(box, 6);
  return nui_ctl_new(NUI_TOOLBAR, box);
}

void nui_tool_add(nui_ctl *tb, const char *label, nui_callback *fn,
                  void *data) {
  nui_ctl *c = nui_button_new(label);
  nui_on_click(c, fn, data);
  gtk_box_append(tb->native, c->native);
}

nui_ctl *nui_statusbar_new(const char *text) {
  void *l = gtk_label_new(text);
  gtk_widget_set_margin_top(l, 4);
  gtk_widget_set_margin_bottom(l, 4);
  return nui_ctl_new(NUI_STATUS, l);
}

void nui_status_set(nui_ctl *sb, const char *text) {
  gtk_label_set_text(sb->native, text);
}

nui_ctl *nui_split_new(bool vertical) {
  void *p = gtk_paned_new(vertical);
  gtk_paned_set_position(p, 180);
  gtk_widget_set_vexpand(p, 1);
  return nui_ctl_new(NUI_SPLIT, p);
}

void nui_split_add(nui_ctl *sp, nui_ctl *child) {
  if (!sp->kids) {
    gtk_paned_set_start_child(sp->native, child->native);
    nui_kid_add(sp, child);
  } else {
    gtk_paned_set_end_child(sp->native, child->native);
  }
}

// A vertically expanding scrolled window around a widget.
static void *nui_gtk_scroll(void *child) {
  void *s = gtk_scrolled_window_new();
  gtk_scrolled_window_set_child(s, child);
  gtk_widget_set_vexpand(s, 1);
  return s;
}

nui_ctl *nui_scroll_new(nui_ctl *child) {
  void *s = nui_gtk_scroll(child->native);
  gtk_widget_set_hexpand(s, 1);
  return nui_ctl_new(NUI_SCROLL, s);
}

// GTK4's native table (GtkColumnView) needs a factory/list-model dance and
// some variadic calls; a grid of labels in a scroller is variadic-free and
// fine for modest row counts. Selection is not tracked here (returns -1).
nui_ctl *nui_table_new(nui_cell_callback *cellfn, void *data) {
  void *grid = gtk_grid_new();
  gtk_grid_set_row_spacing(grid, 2);
  gtk_grid_set_column_spacing(grid, 16);
  gtk_widget_set_margin_top(grid, 6);
  gtk_widget_set_margin_start(grid, 6);
  nui_ctl *c = nui_ctl_new(NUI_TABLE, nui_gtk_scroll(grid));
  c->model = grid;
  c->cellfn = cellfn;
  c->celldata = data;
  return c;
}

void nui_table_column(nui_ctl *t, const char *title) {
  void *l = gtk_label_new(title);
  gtk_widget_add_css_class(l, "heading");
  gtk_grid_attach(t->model, l, t->w, 0, 1, 1);
  t->w++;
}

void nui_table_set_rows(nui_ctl *t, int64_t nrows) {
  int64_t r = 0, c;
  while (t->row > 0) { // drop the previous load, the heading row stays
    gtk_grid_remove_row(t->model, 1);
    t->row--;
  }
  t->row = nrows;
  while (r < nrows) {
    c = 0;
    while (c < t->w) {
      gtk_grid_attach(t->model, gtk_label_new(nui_table_cell(t, r, c)), c,
                      r + 1, 1, 1);
      c++;
    }
    r++;
  }
}

int64_t nui_table_selected(nui_ctl *t) {
  return -1; // grid-backed table has no row selection
}

// Store both the display label and the corresponding control.
nui_ctl *nui_tree_new(void) {
  void *store = gtk_tree_store_new(2, G_TYPE_STRING, G_TYPE_POINTER);
  void *tv = gtk_tree_view_new_with_model(store);
  g_object_unref(store);
  gtk_tree_view_set_headers_visible(tv, 0);
  void *col = gtk_tree_view_column_new();
  void *rend = gtk_cell_renderer_text_new();
  gtk_tree_view_column_pack_start(col, rend, 1);
  gtk_tree_view_column_add_attribute(col, rend, "text", 0);
  gtk_tree_view_append_column(tv, col);
  nui_ctl *c = nui_ctl_new(NUI_TREE, nui_gtk_scroll(tv));
  c->model = store;
  c->view = tv;
  g_signal_connect(gtk_tree_view_get_selection(tv), "changed",
                   G_CALLBACK(nui_gtk_clicked), c);
  return c;
}

nui_ctl *nui_tree_add(nui_ctl *t, nui_ctl *parent, const char *label) {
  nui_ctl *n = nui_ctl_new(NUI_TREENODE, 0);
  n->native = malloc(sizeof(GtkTreeIter));
  if (!n->native)
    abort();
  gtk_tree_store_append(t->model, n->native, parent ? parent->native : NULL);
  gtk_tree_store_set(t->model, n->native, 0, label, 1, n, -1);
  gtk_tree_view_expand_all(t->view);
  return n;
}

nui_ctl *nui_tree_selected(nui_ctl *t) {
  GtkTreeIter iter;
  nui_ctl *node = NULL;
  if (gtk_tree_selection_get_selected(gtk_tree_view_get_selection(t->view),
                                      NULL, &iter))
    gtk_tree_model_get(t->model, &iter, 1, &node, -1);
  return node;
}

void nui_box_add(nui_ctl *box, nui_ctl *c) {
  gtk_box_append(box->native, c->native);
}

void nui_window_set_child(nui_ctl *w, nui_ctl *c) {
  gtk_widget_set_margin_top(c->native, 12);
  gtk_widget_set_margin_bottom(c->native, 12);
  gtk_widget_set_margin_start(c->native, 12);
  gtk_widget_set_margin_end(c->native, 12);
  gtk_box_append(w->kids->native, c->native);
}

static void nui_gtk_alert(const char *title, const char *body) {
  GtkAlertDialog *alert = gtk_alert_dialog_new("%s", title);
  gtk_alert_dialog_set_detail(alert, body);
  gtk_alert_dialog_show(alert, nui_gtk_win);
  g_object_unref(alert);
}

void nui_msg_box(const char *title, const char *body) {
  nui_gtk_alert(title, body);
}

void nui_warn_box(const char *title, const char *body) {
  char *t = g_strdup_printf("⚠ %s", title);
  nui_gtk_alert(t, body);
  g_free(t);
}

// Spin the main context until a dialog callback sets nui_dlg_done.
static void nui_gtk_wait(void) {
  nui_dlg_done = 0;
  nui_dlg_text = 0;
  nui_dlg_gone = 0;
  while (!nui_dlg_done)
    g_main_context_iteration(0, 1);
}

static void nui_gtk_file_done(GObject *src, GAsyncResult *res, void *data) {
  void *f = gtk_file_dialog_open_finish(GTK_FILE_DIALOG(src), res, 0);
  nui_dlg_text = 0;
  if (f) {
    char *p = g_file_get_path(f);
    if (p)
      nui_dlg_text = nui_copy(p);
    g_free(p);
    g_object_unref(f);
  }
  nui_dlg_done = 1;
}

char *nui_open_file(void) {
  GtkFileDialog *dialog = gtk_file_dialog_new();
  gtk_file_dialog_open(dialog, nui_gtk_win, 0, &nui_gtk_file_done, 0);
  g_object_unref(dialog);
  nui_gtk_wait();
  return nui_dlg_text;
}

static void nui_gtk_prompt_ok(void *btn, void *entry) {
  nui_dlg_text = nui_copy(gtk_editable_get_text(entry));
  nui_dlg_done = 1;
}

static void nui_gtk_prompt_gone(void *win, void *data) {
  nui_dlg_gone = 1;
  nui_dlg_done = 1;
}

char *nui_prompt(const char *title, const char *body, const char *init) {
  void *win = gtk_window_new();
  gtk_window_set_title(win, title);
  gtk_window_set_modal(win, 1);
  gtk_window_set_transient_for(win, nui_gtk_win);
  void *box = gtk_box_new(1, 10);
  gtk_widget_set_margin_top(box, 16);
  gtk_widget_set_margin_bottom(box, 16);
  gtk_widget_set_margin_start(box, 16);
  gtk_widget_set_margin_end(box, 16);
  gtk_box_append(box, gtk_label_new(body));
  void *entry = gtk_entry_new();
  gtk_editable_set_text(entry, init);
  gtk_box_append(box, entry);
  void *ok = gtk_button_new_with_label("OK");
  g_signal_connect(ok, "clicked", G_CALLBACK(nui_gtk_prompt_ok), entry);
  gtk_box_append(box, ok);
  gtk_window_set_child(win, box);
  g_signal_connect(win, "destroy", G_CALLBACK(nui_gtk_prompt_gone), 0);
  gtk_window_present(win);
  nui_gtk_wait();
  if (!nui_dlg_gone)
    gtk_window_destroy(win);
  return nui_dlg_text;
}

static void nui_gtk_color_response(void *dialog, int response, void *data) {
  nui_response = response; // GTK_RESPONSE_OK is -5
  nui_dlg_done = 1;
}

// GtkColorChooserDialog run to completion like nui_prompt.
int64_t nui_pick_color(const char *title, int64_t rgb) {
  void *dialog = gtk_color_chooser_dialog_new(title, nui_gtk_win);
  GdkRGBA rgba;
  rgba.red = (rgb >> 16 & 0xFF) / 255.0;
  rgba.green = (rgb >> 8 & 0xFF) / 255.0;
  rgba.blue = (rgb & 0xFF) / 255.0;
  rgba.alpha = 1.0;
  gtk_color_chooser_set_rgba(dialog, &rgba);
  g_signal_connect(dialog, "response", G_CALLBACK(nui_gtk_color_response), 0);
  g_signal_connect(dialog, "destroy", G_CALLBACK(nui_gtk_prompt_gone), 0);
  gtk_window_present(dialog);
  nui_gtk_wait();
  rgb = -1;
  if (!nui_dlg_gone) {
    if (nui_response == GTK_RESPONSE_OK) {
      gtk_color_chooser_get_rgba(dialog, &rgba);
      rgb = (int64_t)(rgba.red * 255.0) << 16 |
            (int64_t)(rgba.green * 255.0) << 8 | (int64_t)(rgba.blue * 255.0);
    }
    gtk_window_destroy(dialog);
  }
  return rgb;
}

void nui_show(nui_ctl *w) { gtk_window_present(w->native); }

void nui_window_close(nui_ctl *w) {
  nui_gtk_drop_popups(w->native);
  gtk_window_destroy(w->native); // "destroy" keeps the window count
}

void nui_main(void) {
  nui_gtk_loop = g_main_loop_new(0, 0);
  g_main_loop_run(nui_gtk_loop);
  g_clear_pointer(&nui_gtk_loop, g_main_loop_unref);
}

#endif
