#include "backend.h"
#include "nui.h"
#include <assert.h>
#include <stdio.h>

static int changes;
static void changed(nui_ctl *control, void *data) { changes++; }

int main(void) {
  nui_init();
  nui_ctl *w = nui_window_new("Controls", 400, 320);
  nui_ctl *box = nui_box_new(true);
  nui_ctl *check = nui_checkbox_new("Option", false);
  nui_on_change(check, changed, NULL);
  nui_checkbox_set_checked(check, true);
  assert(nui_checkbox_checked(check));
  nui_box_add(box, check);
  nui_ctl *slider = nui_slider_new(-10, 25);
  nui_on_change(slider, changed, NULL);
  nui_slider_set_value(slider, 12);
  assert(nui_slider_value(slider) == 12);
  nui_box_add(box, slider);
  nui_ctl *radio = nui_radio_new();
  nui_on_change(radio, changed, NULL);
  nui_radio_add(radio, "First");
  nui_radio_add(radio, "Second");
  nui_radio_set_selected(radio, 1);
  assert(nui_radio_selected(radio) == 1);
  nui_box_add(box, radio);
  nui_ctl *tabs = nui_tab_new();
  assert(nui_tab_selected(tabs) == -1);
  nui_tab_add(tabs, "First", nui_label_new("One"));
  nui_tab_add(tabs, "Second", nui_label_new("Two"));
  nui_on_change(tabs, changed, NULL);
  nui_box_add(box, tabs);
  nui_ctl *button = nui_button_new("Apply");
  nui_on_click(button, changed, NULL);
  nui_button_set_text(button, "Save");
  nui_box_add(box, button);
  nui_window_set_child(w, box);
#if NUI_BACKEND == NUI_LIBVTK
  // libvtk constructs its native children only when shown.
  nui_show(w);
#endif
  nui_checkbox_set_checked(check, false);
  assert(!nui_checkbox_checked(check));
  assert(changes == 0);
  nui_slider_set_value(slider, -99);
  assert(nui_slider_value(slider) == -10);
  nui_slider_set_value(slider, 99);
  assert(nui_slider_value(slider) == 25);
  assert(changes == 0);
  nui_radio_set_selected(radio, 0);
  nui_radio_set_selected(radio, 2);
  nui_radio_set_selected(radio, -2);
  assert(nui_radio_selected(radio) == 0);
  nui_radio_set_selected(radio, -1);
  assert(nui_radio_selected(radio) == -1);
  assert(changes == 0);
  assert(nui_tab_selected(tabs) == 0);
  nui_tab_set_selected(tabs, 1);
  nui_tab_set_selected(tabs, -1);
  nui_tab_set_selected(tabs, 2);
  assert(nui_tab_selected(tabs) == 1);
  nui_tab_set_selected(tabs, 0);
  assert(nui_tab_selected(tabs) == 0);
  assert(changes == 0);
  nui_button_set_text(button, "Apply");
  assert(changes == 0);
  puts("control setters passed");
  return 0;
}
