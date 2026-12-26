#ifndef NUI_INTERNAL_H
#define NUI_INTERNAL_H
#include "backend.h"
#include "nui.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#if NUI_BACKEND == NUI_COCOA
typedef intptr_t nui_handle;
#else
typedef void *nui_handle;
#endif

#define NUI_WINDOW 0
#define NUI_BOX 1
#define NUI_GRID 2
#define NUI_LABEL 3
#define NUI_BUTTON 4
#define NUI_ENTRY 5
#define NUI_CHECKBOX 6
#define NUI_SLIDER 7
#define NUI_PROGRESS 8
#define NUI_SEP 9
#define NUI_CANVAS 10
#define NUI_MENU 11
#define NUI_MENUITEM 12
#define NUI_COMBO 13
#define NUI_RADIO 14
#define NUI_SPIN 15
#define NUI_MULTILINE 16
#define NUI_GROUP 17
#define NUI_TAB 18
#define NUI_TIMER 19
#define NUI_TOOLBAR 20
#define NUI_STATUS 21
#define NUI_SPLIT 22
#define NUI_SCROLL 23
#define NUI_TABLE 24
#define NUI_COLUMN 25
#define NUI_TREE 26
#define NUI_TREENODE 27

struct nui_ctl {
  nui_handle native, popup;
  nui_callback *cb, *submitfn, *mousefn, *drawfn;
  void *cb_data, *submitdata, *mousedata, *celldata;
  nui_cell_callback *cellfn;
  nui_ctl *reg, *kids, *sib;
  int64_t col, row;
  void *model, *view;
  int32_t w, h, mouse_x, mouse_y, mouse_button;
  uint8_t kind;
  bool mouse_pressed, mouse_motion;
};
extern nui_ctl *nui_ctls;
char *nui_copy(const char *text);
nui_ctl *nui_ctl_new(int64_t kind, nui_handle native);
nui_ctl *nui_ctl_find(nui_handle native, int64_t kind);
void nui_kid_add(nui_ctl *parent, nui_ctl *c);
nui_ctl *nui_kid_at(nui_ctl *parent, int64_t index);
void nui_fire_click(nui_ctl *c);
void nui_radio_clicked(nui_ctl *button, void *group);
nui_ctl *nui_timer_ctl(nui_callback *fn, void *data, nui_handle native);
void nui_fire_submit(nui_ctl *c);
void nui_fire_mouse(nui_ctl *c, int64_t x, int64_t y, int64_t button,
                    bool pressed, bool motion);
const char *nui_table_cell(nui_ctl *t, int64_t row, int64_t col);
#endif
