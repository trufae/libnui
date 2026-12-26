#include "nui_sdl.h"
#include <SDL3/SDL.h>
#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static int clicks, changes, submits, draws;
static void clicked(nui_ctl *c, void *data) { clicks++; }
static void changed(nui_ctl *c, void *data) { changes++; }
static void submitted(nui_ctl *c, void *data) { submits++; }
static void draw(nui_ctl *c, void *data) {
  draws++;
  nui_set_color(0, 1, 0);
  nui_fill_rect(0, 0, 5, 5);
}
static void post(nui_sdl_action a) {
  bool ok = nui_sdl_post(a);
  assert(ok);
}
static void push(SDL_Event e) {
  bool ok = SDL_PushEvent(&e);
  assert(ok);
}
static void prompt(nui_ctl *c, void *data) {
  char *s = nui_prompt("Prompt", "Value", "a");
  assert(s && !strcmp(s, "a1"));
  free(s);
  nui_quit();
}
static void timeout(nui_ctl *c, void *data) {
  fprintf(stderr, "SDL event test timed out\n");
  abort();
}
int main(void) {
  nui_init();
  SDL_VirtualJoystickDesc desc;
  SDL_INIT_INTERFACE(&desc);
  desc.type = SDL_JOYSTICK_TYPE_GAMEPAD;
  desc.nbuttons = SDL_GAMEPAD_BUTTON_COUNT;
  desc.naxes = SDL_GAMEPAD_AXIS_COUNT;
  SDL_JoystickID pad = SDL_AttachVirtualJoystick(&desc);
  desc.type = SDL_JOYSTICK_TYPE_FLIGHT_STICK;
  desc.nhats = 1;
  SDL_JoystickID stick = SDL_AttachVirtualJoystick(&desc);
  assert(pad && stick && SDL_IsGamepad(pad) && !SDL_IsGamepad(stick));
  nui_ctl *w = nui_window_new("Test", 320, 240), *box = nui_box_new(true);
  nui_ctl *check = nui_checkbox_new("Check", false);
  nui_on_change(check, changed, NULL);
  nui_box_add(box, check);
  nui_ctl *skip = nui_button_new("Disabled");
  nui_enable(skip, false);
  nui_box_add(box, skip);
  nui_ctl *slider = nui_slider_new(-1, 5);
  nui_on_change(slider, changed, NULL);
  nui_box_add(box, slider);
  nui_ctl *entry = nui_password_new("");
  nui_on_submit(entry, submitted, NULL);
  nui_box_add(box, entry);
  nui_ctl *tabs = nui_tab_new();
  nui_tab_add(tabs, "First", nui_button_new("Other"));
  nui_ctl *button = nui_button_new("Prompt");
  nui_on_click(button, prompt, NULL);
  nui_tab_add(tabs, "Second", button);
  nui_box_add(box, tabs);
  nui_box_add(box, nui_canvas_new(40, 20, draw, NULL));
  nui_menu_item(nui_menu_new("App"), "Test", clicked, NULL);
  nui_window_set_child(w, box);
  nui_show(w);
  nui_timer(3000, timeout, NULL);
  push((SDL_Event){
      .button = {
          .type = SDL_EVENT_MOUSE_BUTTON_DOWN, .button = 1, .x = 20, .y = 40}});
  push((SDL_Event){
      .button = {
          .type = SDL_EVENT_MOUSE_BUTTON_UP, .button = 1, .x = 20, .y = 40}});
  push((SDL_Event){.jhat = {.type = SDL_EVENT_JOYSTICK_HAT_MOTION,
                            .which = stick,
                            .value = SDL_HAT_DOWN}});
  // Only the mapped event should change the slider. Ignore the duplicate raw
  // one.
  push((SDL_Event){.jaxis = {.type = SDL_EVENT_JOYSTICK_AXIS_MOTION,
                             .which = pad,
                             .value = 20000}});
  push((SDL_Event){.gaxis = {.type = SDL_EVENT_GAMEPAD_AXIS_MOTION,
                             .which = pad,
                             .value = 20000}});
  push((SDL_Event){.gaxis = {.type = SDL_EVENT_GAMEPAD_AXIS_MOTION,
                             .which = pad,
                             .value = 21000}});
  push((SDL_Event){.key = {.type = SDL_EVENT_KEY_DOWN, .key = SDLK_RIGHT}});
  push((SDL_Event){.gbutton = {.type = SDL_EVENT_GAMEPAD_BUTTON_DOWN,
                               .which = pad,
                               .button = SDL_GAMEPAD_BUTTON_RIGHT_SHOULDER}});
  post(NUI_SDL_ACCEPT);
  post(NUI_SDL_RIGHT);
  post(NUI_SDL_ACCEPT);
  post(NUI_SDL_BACK);
  push((SDL_Event){.text = {.type = SDL_EVENT_TEXT_INPUT, .text = "hi"}});
  push((SDL_Event){.key = {.type = SDL_EVENT_KEY_DOWN, .key = SDLK_RETURN}});
  post(NUI_SDL_MENU);
  post(NUI_SDL_ACCEPT);
  post(NUI_SDL_ACCEPT);
  post(NUI_SDL_NEXT);
  post(NUI_SDL_RIGHT);
  post(NUI_SDL_NEXT);
  post(NUI_SDL_ACCEPT);
  post(NUI_SDL_ACCEPT);
  post(NUI_SDL_ACCEPT);
  post(NUI_SDL_BACK);
  post(NUI_SDL_DOWN);
  post(NUI_SDL_ACCEPT);
  nui_main();
  SDL_DetachVirtualJoystick(pad);
  SDL_DetachVirtualJoystick(stick);
  assert(nui_checkbox_checked(check));
  assert(nui_slider_value(slider) == 1);
  assert(nui_tab_selected(tabs) == 1);
  char *s = nui_entry_text(entry);
  assert(!strcmp(s, "2hi"));
  free(s);
  assert(changes == 3 && clicks == 1 && submits == 1 && draws > 0);
  puts("SDL input passed");
}
