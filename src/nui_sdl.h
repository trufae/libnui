#ifndef NUI_SDL_H
#define NUI_SDL_H
#include "nui.h"

// One press per action. Safe to post from a device thread after nui_init
// and until nui_main returns. False if SDL could not queue the event.
typedef enum {
  NUI_SDL_UP,
  NUI_SDL_DOWN,
  NUI_SDL_LEFT,
  NUI_SDL_RIGHT,
  NUI_SDL_ACCEPT,
  NUI_SDL_BACK,
  NUI_SDL_PREVIOUS,
  NUI_SDL_NEXT,
  NUI_SDL_MENU,
  NUI_SDL_CONTEXT,
  NUI_SDL_DELETE
} nui_sdl_action;

bool nui_sdl_post(nui_sdl_action action);
#endif
