#ifndef NUI_H
#define NUI_H
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

typedef struct nui_ctl nui_ctl;
typedef void nui_callback(nui_ctl *control, void *data);
// Cell text is borrowed and should stay valid until the next cell request.
typedef const char *nui_cell_callback(nui_ctl *table, int64_t row,
                                      int64_t column, void *data);

#define nui_on_change nui_on_click

// Call nui_init once. Create a window before its controls and menus.
// Free the results of nui_entry_text, nui_multiline_text, nui_open_file and
// nui_prompt. Dialog cancellation returns NULL or -1 for nui_pick_color.
void nui_on_click(nui_ctl *c, nui_callback *fn, void *data);
void nui_on_submit(nui_ctl *c, nui_callback *fn, void *data);
void nui_on_mouse(nui_ctl *c, nui_callback *fn, void *data);
int64_t nui_mouse_x(nui_ctl *c);
int64_t nui_mouse_y(nui_ctl *c);
int64_t nui_mouse_button(nui_ctl *c);
bool nui_mouse_pressed(nui_ctl *c);
bool nui_mouse_motion(nui_ctl *c);
void nui_init(void);
void nui_quit(void);
nui_ctl *nui_window_new(const char *title, int64_t w, int64_t h);
nui_ctl *nui_box_new(bool vertical);
nui_ctl *nui_grid_new(void);
void nui_grid_add(nui_ctl *g, nui_ctl *c, int64_t col, int64_t row);
nui_ctl *nui_label_new(const char *text);
void nui_label_set_text(nui_ctl *l, const char *text);
nui_ctl *nui_button_new(const char *text);
void nui_button_set_text(nui_ctl *button, const char *text);

nui_ctl *nui_entry_new(const char *text);
char *nui_entry_text(nui_ctl *e);
void nui_entry_set_text(nui_ctl *e, const char *text);
nui_ctl *nui_checkbox_new(const char *text, bool checked);
bool nui_checkbox_checked(nui_ctl *c);
// Programmatic changes to the checkbox do not fire its callback.
void nui_checkbox_set_checked(nui_ctl *c, bool checked);

nui_ctl *nui_slider_new(int64_t min, int64_t max);
int64_t nui_slider_value(nui_ctl *s);
// Clamp to the slider bounds without firing a change callback.
void nui_slider_set_value(nui_ctl *s, int64_t value);

nui_ctl *nui_progress_new(void);
void nui_progress_set(nui_ctl *p, int64_t percent);
nui_ctl *nui_separator_new(void);
nui_ctl *nui_canvas_new(int64_t w, int64_t h, nui_callback *drawfn, void *data);
void nui_canvas_redraw(nui_ctl *c);
void nui_set_color(double r, double g, double b);
void nui_fill_rect(double x, double y, double w, double h);
void nui_line(double x1, double y1, double x2, double y2);
nui_ctl *nui_menu_new(const char *title);
nui_ctl *nui_menu_item(nui_ctl *m, const char *label, nui_callback *fn,
                       void *data);
nui_ctl *nui_sub_menu(nui_ctl *m, const char *title);
nui_ctl *nui_popup_menu_new(void);
void nui_context_menu(nui_ctl *c, nui_ctl *menu);
nui_ctl *nui_combo_new(void);
void nui_combo_add(nui_ctl *c, const char *text);
int64_t nui_combo_selected(nui_ctl *c);
void nui_combo_set_selected(nui_ctl *c, int64_t index);
void nui_combo_clear(nui_ctl *c);
nui_ctl *nui_radio_new(void);
void nui_radio_add(nui_ctl *r, const char *text);
int64_t nui_radio_selected(nui_ctl *r);
// Select silently by zero-based index. -1 clears, other invalid indices are
// ignored.
void nui_radio_set_selected(nui_ctl *r, int64_t index);

nui_ctl *nui_spin_new(int64_t min, int64_t max);
int64_t nui_spin_value(nui_ctl *s);
void nui_spin_set_value(nui_ctl *s, int64_t value);
nui_ctl *nui_multiline_new(const char *text);
void nui_multiline_set_text(nui_ctl *m, const char *text);
char *nui_multiline_text(nui_ctl *m);
void nui_multiline_set_editable(nui_ctl *m, bool on);
nui_ctl *nui_password_new(const char *text);
nui_ctl *nui_group_new(const char *title);
void nui_group_set_child(nui_ctl *g, nui_ctl *child);
nui_ctl *nui_tab_new(void);
void nui_tab_add(nui_ctl *t, const char *label, nui_ctl *child);
// Return the zero-based current page or -1 for an empty tab control.
// Selecting a page is silent. Invalid indices leave the current page unchanged.
int64_t nui_tab_selected(nui_ctl *t);
void nui_tab_set_selected(nui_ctl *t, int64_t index);

// Request keyboard focus for an enabled, visible control after nui_show.
void nui_focus(nui_ctl *c);

void nui_enable(nui_ctl *c, bool on);
void nui_set_visible(nui_ctl *c, bool on);
void nui_expand(nui_ctl *c, bool on);
void nui_timer(int64_t ms, nui_callback *fn, void *data);
void nui_queue_main(nui_callback *fn, void *data);
nui_ctl *nui_toolbar_new(void);
void nui_tool_add(nui_ctl *tb, const char *label, nui_callback *fn, void *data);
nui_ctl *nui_statusbar_new(const char *text);
void nui_status_set(nui_ctl *sb, const char *text);
nui_ctl *nui_split_new(bool vertical);
void nui_split_add(nui_ctl *sp, nui_ctl *child);
nui_ctl *nui_scroll_new(nui_ctl *child);
nui_ctl *nui_table_new(nui_cell_callback *cellfn, void *data);
void nui_table_column(nui_ctl *t, const char *title);
void nui_table_set_rows(nui_ctl *t, int64_t nrows);
int64_t nui_table_selected(nui_ctl *t);
nui_ctl *nui_tree_new(void);
nui_ctl *nui_tree_add(nui_ctl *t, nui_ctl *parent, const char *label);
nui_ctl *nui_tree_selected(nui_ctl *t);
void nui_box_add(nui_ctl *box, nui_ctl *c);
void nui_window_set_child(nui_ctl *w, nui_ctl *c);
void nui_msg_box(const char *title, const char *body);
void nui_warn_box(const char *title, const char *body);
char *nui_open_file(void);
char *nui_prompt(const char *title, const char *body, const char *init);
int64_t nui_pick_color(const char *title, int64_t rgb);
void nui_show(nui_ctl *w);
void nui_window_close(nui_ctl *w);
void nui_main(void);
#endif
