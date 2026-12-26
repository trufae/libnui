#include "internal.h"
#include <assert.h>

static void record(nui_ctl *c, void *data) {
  assert(c->kind == NUI_ENTRY);
  ++*(int *)data;
}

static const char *cell(nui_ctl *table, int64_t row, int64_t col, void *data) {
  assert(table->kind == NUI_TABLE && row == 3 && col == 2);
  return data;
}

int main(void) {
  int changes = 0, submits = 0, mouse = 0;
  nui_ctl *box = nui_ctl_new(NUI_BOX, 0);
  nui_ctl *entry = nui_ctl_new(NUI_ENTRY, 0);
  nui_ctl *table = nui_ctl_new(NUI_TABLE, 0);
  nui_kid_add(box, entry);
  nui_kid_add(box, table);
  assert(box->kids == entry && entry->sib == table && !table->sib);
  assert(nui_ctl_find(0, NUI_ENTRY) == entry && nui_ctl_find(0, -1) == table);

  nui_on_change(entry, record, &changes);
  nui_on_submit(entry, record, &submits);
  nui_on_mouse(entry, record, &mouse);
  nui_fire_click(entry);
  nui_fire_submit(entry);
  nui_fire_mouse(entry, 20, -1, 2, true, false);
  assert(changes == 1 && submits == 1 && mouse == 1);
  assert(nui_mouse_x(entry) == 20 && nui_mouse_y(entry) == -1);
  assert(nui_mouse_button(entry) == 2 && nui_mouse_pressed(entry) &&
         !nui_mouse_motion(entry));
  assert(!*nui_table_cell(table, 0, 0));
  table->cellfn = cell;
  table->celldata = "value";
  assert(!strcmp(nui_table_cell(table, 3, 2), "value"));
  free(table);
  free(entry);
  free(box);
  puts("core tests passed");
  return 0;
}
