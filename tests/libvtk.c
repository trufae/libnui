#include "internal.h"
#include <assert.h>
#include <vtk.h>

static void count(nui_ctl *control, void *data) { ++*(int *)data; }

static void key(vtk_app *app, int key) {
  vtk_event event = {.kind = VTK_EVENT_KEY, .key = key};
  vtk_app_dispatch(app, &event);
}

static void verify_page(nui_ctl *timer, void *data) {
  nui_ctl **controls = data;
  assert(!controls[1]->native && controls[2]->native);
  nui_window_close(controls[0]);
}

int main(void) {
  int clicked = 0, toggled = 0, submitted = 0;
  nui_init();
  nui_ctl *w = nui_window_new("Native", 400, 240);
  nui_ctl *box = nui_box_new(true);
  nui_ctl *label = nui_label_new("Before");
  nui_ctl *entry = nui_entry_new("text");
  nui_ctl *button = nui_button_new("Run");
  nui_ctl *check = nui_checkbox_new("Option", false);
  nui_box_add(box, label);
  nui_box_add(box, entry);
  nui_box_add(box, check);
  nui_box_add(box, button);
  nui_ctl *tabs = nui_tab_new();
  nui_ctl *pages[] = {w, nui_label_new("One"), nui_label_new("Two")};
  nui_tab_add(tabs, "First", pages[1]);
  nui_tab_add(tabs, "Second", pages[2]);
  nui_box_add(box, tabs);
  nui_window_set_child(w, box);
  nui_on_submit(entry, count, &submitted);
  nui_on_change(check, count, &toggled);
  nui_on_click(button, count, &clicked);
  nui_show(w);

  // Drive the actual libvtk controls, without the terminal or a NUI canvas.
  vtk_app *app = w->view;
  assert(app && vtk_app_init(app, true));
  assert(vtk_app_step(app, 0));
  assert(vtk_control_content_rect(box->native).width > 0);
  nui_label_set_text(label, "After");
  char buf[32];
  assert(vtk_control_copy_text(label->native, buf, sizeof buf) == 5);
  assert(!strcmp(buf, "After"));
  nui_button_set_text(button, "Save");
  assert(vtk_control_copy_text(button->native, buf, sizeof buf) == 4);
  assert(!strcmp(buf, "Save"));
  vtk_control_set_checked(check->native, true);
  assert(toggled == 1 && nui_checkbox_checked(check));
  nui_focus(entry);
  key(app, '!');
  key(app, VTK_KEY_ENTER);
  char *s = nui_entry_text(entry);
  assert(submitted == 1 && !strcmp(s, "text!"));
  free(s);
  nui_focus(button);
  key(app, VTK_KEY_ENTER);
  assert(clicked == 1);
  assert(pages[1]->native && !pages[2]->native);
  nui_tab_set_selected(tabs, 1);
  nui_timer(50, verify_page, pages);
  nui_main();
  assert(!w->native && !check->native);
  puts("native libvtk controls passed");
  return 0;
}
