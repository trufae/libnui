#include "internal.h"
#if NUI_BACKEND == NUI_WIN32

#include <windows.h>

#include <commctrl.h>
#include <commdlg.h>

#define WS_CHILD_VISIBLE (WS_CHILD | WS_VISIBLE)
static HINSTANCE nui_inst;
static HWND nui_hwnd;
static HMENU nui_menubar;
static UINT_PTR nui_menuid = 1000, nui_timerid, nui_onceid = 90000;
static int nui_nwin, nui_dlg_done;
static char *nui_dlg_text;
static HDC nui_hdc;
static HBRUSH nui_brush;
static HPEN nui_pen;
static HGDIOBJ nui_oldpen;
static void nui_layout(nui_ctl *w);
static void tab_layout(nui_ctl *t);

// A visible child control of the current window; nui_layout places it later.
static HWND nui_w32_child(int64_t ex, const char *cls, const char *text,
                          int64_t style, int64_t w, int64_t h) {
  return CreateWindowExA(ex, cls, text, WS_CHILD_VISIBLE | style, 0, 0, w, h,
                         nui_hwnd, 0, nui_inst, 0);
}

static LRESULT CALLBACK nui_wnd_proc(HWND hwnd, UINT msg, WPARAM wp,
                                     LPARAM lp) {
  int64_t code = wp >> 16 & 0xFFFF;
  switch (msg) {
  case WM_COMMAND:
    if (!lp)
      nui_fire_click(nui_ctl_find((void *)(wp & 0xFFFF), NUI_MENUITEM));
    else if (code == 0 || code == 0x300 ||
             code == 1) // BN_CLICKED, EN_CHANGE, CBN_SELCHANGE
      nui_fire_click(nui_ctl_find((HWND)lp, -1));
    return 0;
  case WM_HSCROLL:
  case WM_VSCROLL:
    nui_fire_click(nui_ctl_find((HWND)lp, -1));
    return 0;
  case 0x7B: { // WM_CONTEXTMENU: wp = clicked hwnd, lp = screen x,y
    nui_ctl *c = nui_ctl_find((HWND)wp, -1);
    if (!c || !c->popup)
      c = nui_ctl_find(hwnd, -1);
    if (c && c->popup) {
      TrackPopupMenu(c->popup, 0, lp & 0xFFFF, lp >> 16 & 0xFFFF, 0, hwnd, 0);
      return 0;
    }
    break;
  }
  case WM_TIMER:
    nui_fire_click(nui_ctl_find((void *)wp, NUI_TIMER));
    if (wp >= 90000) // one-shot (nui_queue_main) ids live at 90000+
      KillTimer(hwnd, wp);
    return 0;
  case 5: // WM_SIZE: reflow the window's children
    nui_layout(nui_ctl_find(hwnd, -1));
    return 0;
  case 0x4E: // WM_NOTIFY: lParam->NMHDR{hwndFrom@0, idFrom@8, code@16}
  {
    NMHDR *nm = (NMHDR *)lp;
    if (nm->code == TCN_SELCHANGE) {
      nui_ctl *tab = nui_ctl_find(nm->hwndFrom, NUI_TAB);
      if (tab) {
        tab_layout(tab);
        nui_fire_click(tab);
      }
    }
    if (nm->code == LVN_ITEMCHANGED || nm->code == TVN_SELCHANGEDA)
      nui_fire_click(nui_ctl_find(nm->hwndFrom, -1));
    return DefWindowProcA(hwnd, msg, wp, lp);
  }
  case WM_DESTROY:
    nui_nwin--;
    if (nui_nwin <= 0)
      PostQuitMessage(0);
    return 0;
  }
  return DefWindowProcA(hwnd, msg, wp, lp);
}

// dialog windows: route child commands, close ends the modal loop
static LRESULT CALLBACK nui_dlg_proc(HWND hwnd, UINT msg, WPARAM wp,
                                     LPARAM lp) {
  int64_t code = wp >> 16 & 0xFFFF;
  if (msg == WM_COMMAND && lp && code == 0) {
    nui_fire_click(nui_ctl_find((HWND)lp, -1));
    return 0;
  }
  if (msg == 0x10) { // WM_CLOSE
    nui_dlg_done = 1;
    return 0;
  }
  return DefWindowProcA(hwnd, msg, wp, lp);
}

static LRESULT CALLBACK nui_canvas_proc(HWND hwnd, UINT msg, WPARAM wp,
                                        LPARAM lp) {
  PAINTSTRUCT ps;
  nui_ctl *c;
  int64_t x, y, pressed, button;
  if (msg == WM_PAINT) {
    nui_hdc = BeginPaint(hwnd, &ps);
    nui_fire_click(nui_ctl_find(hwnd, -1));
    if (nui_brush)
      DeleteObject(nui_brush);
    if (nui_pen)
      SelectObject(nui_hdc, nui_oldpen);
    if (nui_pen)
      DeleteObject(nui_pen);
    nui_brush = NULL;
    nui_pen = NULL;
    nui_hdc = NULL;
    EndPaint(hwnd, &ps);
    return 0;
  }
  if (msg == WM_MOUSEMOVE || msg == WM_LBUTTONDOWN || msg == WM_LBUTTONUP) {
    c = nui_ctl_find(hwnd, -1);
    x = lp & 0xFFFF;
    y = lp >> 16 & 0xFFFF;
    if (x & 0x8000)
      x -= 0x10000;
    if (y & 0x8000)
      y -= 0x10000;
    pressed = wp & 1;
    button = 0;
    if (pressed || msg == WM_LBUTTONDOWN || msg == WM_LBUTTONUP)
      button = 1;
    if (msg == WM_LBUTTONDOWN) {
      SetCapture(hwnd);
      pressed = true;
    } else if (msg == WM_LBUTTONUP) {
      ReleaseCapture();
      pressed = false;
    }
    nui_fire_mouse(c, x, y, button, pressed, msg == WM_MOUSEMOVE);
    return 0;
  }
  return DefWindowProcA(hwnd, msg, wp, lp);
}

void nui_init(void) {
  nui_inst = GetModuleHandleA(0);
  INITCOMMONCONTROLSEX icc = {sizeof icc, ICC_WIN95_CLASSES};
  InitCommonControlsEx(&icc);
  WNDCLASSEXA wc = {0};
  wc.cbSize = sizeof wc;
  wc.style = CS_HREDRAW | CS_VREDRAW;
  wc.hInstance = nui_inst;
  wc.hCursor = LoadCursorA(NULL, MAKEINTRESOURCEA(32512));
  wc.hbrBackground = (HBRUSH)(COLOR_WINDOW + 1);
  wc.lpszClassName = "nui_win";
  wc.lpfnWndProc = nui_wnd_proc;
  if (!RegisterClassExA(&wc))
    exit(1);
  wc.lpszClassName = "nui_canvas_c";
  wc.lpfnWndProc = nui_canvas_proc;
  if (!RegisterClassExA(&wc))
    exit(1);
  wc.lpszClassName = "nui_dlg";
  wc.lpfnWndProc = nui_dlg_proc;
  if (!RegisterClassExA(&wc))
    exit(1);
}

void nui_quit(void) { PostQuitMessage(0); }

nui_ctl *nui_window_new(const char *title, int64_t w, int64_t h) {
  nui_hwnd =
      CreateWindowExA(0, "nui_win", title, WS_OVERLAPPEDWINDOW, CW_USEDEFAULT,
                      CW_USEDEFAULT, w, h, 0, 0, nui_inst, 0);
  nui_nwin++;
  nui_menubar = 0; // menus created next belong to this window
  nui_ctl *c = nui_ctl_new(NUI_WINDOW, nui_hwnd);
  c->w = w;
  c->h = h;
  return c;
}

void nui_msg_box(const char *title, const char *body) {
  MessageBoxA(nui_hwnd, body, title, 0x40); // MB_ICONINFORMATION
}

void nui_warn_box(const char *title, const char *body) {
  MessageBoxA(nui_hwnd, body, title, 0x30); // MB_ICONWARNING
}

char *nui_open_file(void) {
  OPENFILENAMEA ofn;
  memset(&ofn, 0, sizeof(OPENFILENAMEA));
  char *buf = malloc(1024);
  buf[0] = 0;
  ofn.lStructSize = sizeof(OPENFILENAMEA);
  ofn.hwndOwner = nui_hwnd;
  ofn.lpstrFile = buf;
  ofn.nMaxFile = 1024;
  ofn.Flags = 0x1800; // OFN_FILEMUSTEXIST | OFN_PATHMUSTEXIST
  if (!GetOpenFileNameA(&ofn)) {
    free(buf);
    return NULL;
  }
  return buf;
}

static void nui_w32_prompt_ok(nui_ctl *c, void *entry) {
  HWND h = entry;
  int64_t n = GetWindowTextLengthA(h) + 1;
  nui_dlg_text = malloc(n);
  GetWindowTextA(h, nui_dlg_text, n);
  nui_dlg_done = 1;
}

char *nui_prompt(const char *title, const char *body, const char *init) {
  HWND win = CreateWindowExA(0, "nui_dlg", title, 0xCA0000, // caption+sysmenu
                             CW_USEDEFAULT, CW_USEDEFAULT, 320, 180, nui_hwnd,
                             0, nui_inst, 0);
  CreateWindowExA(0, "STATIC", body, WS_CHILD_VISIBLE, 20, 15, 260, 22, win, 0,
                  nui_inst, 0);
  HWND entry = CreateWindowExA(0x200, "EDIT", init, WS_CHILD_VISIBLE | 0x80, 20,
                               45, 260, 24, win, 0, nui_inst, 0);
  HWND okh = CreateWindowExA(0, "BUTTON", "OK", WS_CHILD_VISIBLE, 100, 85, 100,
                             28, win, 0, nui_inst, 0);
  nui_on_click(nui_ctl_new(NUI_BUTTON, okh), &nui_w32_prompt_ok, entry);
  ShowWindow(win, SW_SHOW);
  nui_dlg_done = 0;
  nui_dlg_text = 0;
  MSG m;
  while (!nui_dlg_done && GetMessageA(&m, 0, 0, 0) > 0) {
    TranslateMessage(&m);
    DispatchMessageA(&m);
  }
  DestroyWindow(win);
  return nui_dlg_text;
}

int64_t nui_pick_color(const char *title, int64_t rgb) {
  COLORREF custom[16] = {0};
  CHOOSECOLORA cc = {0};
  cc.lStructSize = sizeof cc;
  cc.hwndOwner = nui_hwnd;
  cc.rgbResult = RGB(rgb >> 16, rgb >> 8, rgb);
  cc.lpCustColors = custom;
  cc.Flags = CC_RGBINIT | CC_FULLOPEN;
  if (!ChooseColorA(&cc))
    return -1;
  return RGB(GetBValue(cc.rgbResult), GetGValue(cc.rgbResult),
             GetRValue(cc.rgbResult));
}

nui_ctl *nui_box_new(bool vertical) { return nui_ctl_new(NUI_BOX, 0); }

nui_ctl *nui_grid_new(void) { return nui_ctl_new(NUI_GRID, 0); }

void nui_grid_add(nui_ctl *g, nui_ctl *c, int64_t col, int64_t row) {
  c->col = col;
  c->row = row;
  nui_kid_add(g, c);
}

nui_ctl *nui_label_new(const char *text) {
  return nui_ctl_new(NUI_LABEL, nui_w32_child(0, "STATIC", text, 0, 10, 10));
}

void nui_label_set_text(nui_ctl *l, const char *text) {
  SetWindowTextA(l->native, text);
}

nui_ctl *nui_button_new(const char *text) {
  return nui_ctl_new(NUI_BUTTON, nui_w32_child(0, "BUTTON", text, 0, 10, 10));
}

void nui_button_set_text(nui_ctl *button, const char *text) {
  SetWindowTextA(button->native, text);
}

nui_ctl *nui_entry_new(const char *text) {
  // WS_EX_CLIENTEDGE, ES_AUTOHSCROLL
  return nui_ctl_new(NUI_ENTRY,
                     nui_w32_child(0x200, "EDIT", text, 0x80, 10, 10));
}

char *nui_entry_text(nui_ctl *e) {
  int64_t n = GetWindowTextLengthA(e->native) + 1;
  char *buf = malloc(n);
  GetWindowTextA(e->native, buf, n);
  return buf;
}

void nui_entry_set_text(nui_ctl *e, const char *text) {
  SetWindowTextA(e->native, text);
}

nui_ctl *nui_checkbox_new(const char *text, bool checked) {
  HWND h = nui_w32_child(0, "BUTTON", text, BS_AUTOCHECKBOX, 10, 10);
  SendMessageA(h, BM_SETCHECK, checked, 0);
  return nui_ctl_new(NUI_CHECKBOX, h);
}

bool nui_checkbox_checked(nui_ctl *c) {
  return SendMessageA(c->native, BM_GETCHECK, 0, 0) & 1;
}

void nui_checkbox_set_checked(nui_ctl *c, bool checked) {
  SendMessageA(c->native, BM_SETCHECK, checked ? BST_CHECKED : BST_UNCHECKED,
               0);
}

nui_ctl *nui_slider_new(int64_t min, int64_t max) {
  HWND h = nui_w32_child(0, "msctls_trackbar32", "", 0, 10, 10);
  SendMessageA(h, TBM_SETRANGEMIN, 1, min);
  SendMessageA(h, TBM_SETRANGEMAX, 1, max);
  return nui_ctl_new(NUI_SLIDER, h);
}

int64_t nui_slider_value(nui_ctl *s) {
  return SendMessageA(s->native, TBM_GETPOS, 0, 0);
}

void nui_slider_set_value(nui_ctl *s, int64_t value) {
  int min = SendMessageA(s->native, TBM_GETRANGEMIN, 0, 0);
  int max = SendMessageA(s->native, TBM_GETRANGEMAX, 0, 0);
  SendMessageA(s->native, TBM_SETPOS, TRUE,
               value < min   ? min
               : value > max ? max
                             : value);
}

nui_ctl *nui_progress_new(void) {
  HWND h = nui_w32_child(0, "msctls_progress32", "", 0, 10, 10);
  SendMessageA(h, PBM_SETRANGE32, 0, 100);
  return nui_ctl_new(NUI_PROGRESS, h);
}

void nui_progress_set(nui_ctl *p, int64_t percent) {
  SendMessageA(p->native, PBM_SETPOS, percent, 0);
}

nui_ctl *nui_separator_new(void) {
  return nui_ctl_new(
      NUI_SEP, nui_w32_child(0, "STATIC", "", 0x10, 10, 2)); // SS_ETCHEDHORZ
}

nui_ctl *nui_canvas_new(int64_t w, int64_t h, nui_callback *drawfn,
                        void *data) {
  nui_ctl *c =
      nui_ctl_new(NUI_CANVAS, nui_w32_child(0, "nui_canvas_c", "", 0, w, h));
  c->w = w;
  c->h = h;
  nui_on_click(c, drawfn, data);
  return c;
}

void nui_canvas_redraw(nui_ctl *c) { InvalidateRect(c->native, 0, 1); }

void nui_set_color(double r, double g, double b) {
  int64_t ri = r * 255.0, gi = g * 255.0, bi = b * 255.0;
  int64_t color = ri | gi << 8 | bi << 16;
  if (nui_brush)
    DeleteObject(nui_brush);
  if (nui_pen)
    SelectObject(nui_hdc, nui_oldpen);
  if (nui_pen)
    DeleteObject(nui_pen);
  nui_brush = CreateSolidBrush(color);
  nui_pen = CreatePen(0, 1, color);
  nui_oldpen = SelectObject(nui_hdc, nui_pen);
}

void nui_fill_rect(double x, double y, double w, double h) {
  RECT rc = {x, y, x + w, y + h};
  FillRect(nui_hdc, &rc, nui_brush);
}

void nui_line(double x1, double y1, double x2, double y2) {
  int64_t a = x1, b = y1, c = x2, d = y2;
  MoveToEx(nui_hdc, a, b, 0);
  LineTo(nui_hdc, c, d);
}

nui_ctl *nui_menu_new(const char *title) {
  if (!nui_menubar)
    nui_menubar = CreateMenu();
  HMENU m = CreatePopupMenu();
  AppendMenuA(nui_menubar, MF_POPUP, (UINT_PTR)m, title);
  SetMenu(nui_hwnd, nui_menubar);
  return nui_ctl_new(NUI_MENU, m);
}

nui_ctl *nui_menu_item(nui_ctl *m, const char *label, nui_callback *fn,
                       void *data) {
  int64_t id = ++nui_menuid;
  AppendMenuA(m->native, 0, id, label);
  nui_ctl *c = nui_ctl_new(NUI_MENUITEM, (void *)id);
  nui_on_click(c, fn, data);
  return c;
}

nui_ctl *nui_sub_menu(nui_ctl *m, const char *title) {
  HMENU sub = CreatePopupMenu();
  AppendMenuA(m->native, MF_POPUP, (UINT_PTR)sub, title);
  return nui_ctl_new(NUI_MENU, sub);
}

nui_ctl *nui_popup_menu_new(void) {
  return nui_ctl_new(NUI_MENU, CreatePopupMenu());
}

void nui_context_menu(nui_ctl *c, nui_ctl *menu) {
  c->popup = menu->native; // shown from WM_CONTEXTMENU in nui_wnd_proc
}

nui_ctl *nui_combo_new(void) {
  // CBS_DROPDOWNLIST | WS_VSCROLL
  return nui_ctl_new(NUI_COMBO,
                     nui_w32_child(0, "COMBOBOX", "", 0x200003, 10, 200));
}

void nui_combo_add(nui_ctl *c, const char *text) {
  SendMessageA(c->native, CB_ADDSTRING, 0, (LPARAM)text);
}

int64_t nui_combo_selected(nui_ctl *c) {
  return SendMessageA(c->native, CB_GETCURSEL, 0, 0);
}

void nui_combo_set_selected(nui_ctl *c, int64_t index) {
  SendMessageA(c->native, CB_SETCURSEL, index, 0);
}

void nui_combo_clear(nui_ctl *c) {
  SendMessageA(c->native, CB_RESETCONTENT, 0, 0);
}

nui_ctl *nui_radio_new(void) { return nui_ctl_new(NUI_RADIO, 0); }

void nui_radio_add(nui_ctl *r, const char *text) {
  int64_t style = 9; // BS_AUTORADIOBUTTON
  if (!r->kids)
    style |= 0x20000; // WS_GROUP on the first button
  nui_ctl *k =
      nui_ctl_new(NUI_BUTTON, nui_w32_child(0, "BUTTON", text, style, 10, 22));
  nui_on_click(k, nui_radio_clicked, r);
  nui_kid_add(r, k);
}

int64_t nui_radio_selected(nui_ctl *r) {
  int64_t i = 0;
  nui_ctl *k = r->kids;
  while (k) {
    if (SendMessageA(k->native, BM_GETCHECK, 0, 0) & 1)
      return i;
    i++;
    k = k->sib;
  }
  return -1;
}

void nui_radio_set_selected(nui_ctl *r, int64_t index) {
  nui_ctl *target = nui_kid_at(r, index);
  if (!target && index != -1)
    return;
  for (nui_ctl *k = r->kids; k; k = k->sib)
    nui_checkbox_set_checked(k, k == target);
}

nui_ctl *nui_spin_new(int64_t min, int64_t max) {
  HWND ed = nui_w32_child(0x200, "EDIT", "0", 0x2000, 10, 24); // ES_NUMBER
  HWND ud = nui_w32_child(0, "msctls_updown32", "", 0x28, 0,
                          0); // UDS_SETBUDDYINT | UDS_ALIGNRIGHT
  SendMessageA(ud, UDM_SETBUDDY, (WPARAM)ed, 0);
  SendMessageA(ud, UDM_SETRANGE32, min, max);
  nui_ctl *c = nui_ctl_new(NUI_SPIN, ud);
  c->view = ed;
  return c;
}
int64_t nui_spin_value(nui_ctl *s) {
  return (int)SendMessageA(s->native, UDM_GETPOS32, 0, 0);
}
void nui_spin_set_value(nui_ctl *s, int64_t value) {
  SendMessageA(s->native, UDM_SETPOS32, 0, value);
}

nui_ctl *nui_multiline_new(const char *text) {
  // WS_VSCROLL | ES_WANTRETURN | ES_AUTOVSCROLL | ES_MULTILINE
  return nui_ctl_new(NUI_MULTILINE,
                     nui_w32_child(0x200, "EDIT", text, 0x2000C4, 10, 80));
}

void nui_multiline_set_text(nui_ctl *m, const char *text) {
  SetWindowTextA(m->native, text);
  SendMessageA(m->native, EM_SETSEL, -1, -1);    // EM_SETSEL: caret to the end
  SendMessageA(m->native, EM_SCROLLCARET, 0, 0); // EM_SCROLLCARET
}

char *nui_multiline_text(nui_ctl *m) { return nui_entry_text(m); }

void nui_multiline_set_editable(nui_ctl *m, bool on) {
  SendMessageA(m->native, EM_SETREADONLY, !on, 0);
}

nui_ctl *nui_password_new(const char *text) {
  return nui_ctl_new(NUI_ENTRY, nui_w32_child(0x200, "EDIT", text, 0x20, 10,
                                              24)); // ES_PASSWORD
}

nui_ctl *nui_group_new(const char *title) {
  return nui_ctl_new(
      NUI_GROUP, nui_w32_child(0, "BUTTON", title, 7, 10, 60)); // BS_GROUPBOX
}

void nui_group_set_child(nui_ctl *g, nui_ctl *child) { g->kids = child; }

nui_ctl *nui_tab_new(void) {
  return nui_ctl_new(NUI_TAB,
                     nui_w32_child(0, "SysTabControl32", "", 0, 10, 200));
}

void nui_tab_add(nui_ctl *t, const char *label, nui_ctl *child) {
  TCITEMA item = {0};
  item.mask = TCIF_TEXT;
  item.pszText = (char *)label;
  int64_t n = 0;
  nui_ctl *k = t->kids;
  while (k) {
    n++;
    k = k->sib;
  }
  SendMessageA(t->native, TCM_INSERTITEMA, n, (LPARAM)&item); // TCM_INSERTITEMA
  nui_kid_add(t, child);
  tab_layout(t);
}

int64_t nui_tab_selected(nui_ctl *t) {
  return TabCtrl_GetCurSel((HWND)t->native);
}

// Page controls are siblings of the tab HWND. Map its content rectangle
// into the containing window and hide all inactive page descendants.
static void tab_page(nui_ctl *page, RECT rect, bool active) {
  if (page->native) {
    if (active) {
      RECT bounds = rect;
      if (page->kind == NUI_SPIN) {
        bounds.left = bounds.right - 20;
        bounds.bottom = bounds.top + 26;
      }
      SetWindowPos(page->native, HWND_TOP, bounds.left, bounds.top,
                   bounds.right - bounds.left, bounds.bottom - bounds.top,
                   SWP_NOACTIVATE);
    }
    ShowWindow(page->native, active ? SW_SHOWNA : SW_HIDE);
    if (page->kind == NUI_SPIN) {
      if (active)
        MoveWindow(page->view, rect.left, rect.top, rect.right - rect.left - 20,
                   26, TRUE);
      ShowWindow(page->view, active ? SW_SHOWNA : SW_HIDE);
    }
    if (page->kind == NUI_TAB)
      tab_layout(page);
    if (page->kind != NUI_GROUP)
      return;
    InflateRect(&rect, -8, -16);
  }
  int count = 0;
  for (nui_ctl *k = page->kids; k; k = k->sib)
    count++;
  int i = 0;
  for (nui_ctl *k = page->kids; k; k = k->sib) {
    RECT cell = rect;
    int height = rect.bottom - rect.top;
    cell.top = rect.top + i * height / count;
    cell.bottom = rect.top + (i + 1) * height / count;
    tab_page(k, cell, active);
    i++;
  }
}
static void tab_layout(nui_ctl *t) {
  HWND tab = t->native;
  RECT rc;
  GetClientRect(tab, &rc);
  TabCtrl_AdjustRect(tab, FALSE, &rc);
  MapWindowPoints(tab, GetParent(tab), (POINT *)&rc, 2);
  int selected = (GetWindowLongPtr(tab, GWL_STYLE) & WS_VISIBLE)
                     ? nui_tab_selected(t)
                     : -1;
  int i = 0;
  for (nui_ctl *k = t->kids; k; k = k->sib)
    tab_page(k, rc, i++ == selected);
}
void nui_tab_set_selected(nui_ctl *t, int64_t index) {
  if (index < 0 || index >= TabCtrl_GetItemCount((HWND)t->native))
    return;
  TabCtrl_SetCurSel((HWND)t->native, (int)index);
  tab_layout(t);
}

void nui_focus(nui_ctl *c) {
  if (c->kind == NUI_RADIO) {
    int64_t i = nui_radio_selected(c);
    c = nui_kid_at(c, i < 0 ? 0 : i);
    if (!c)
      return;
  }
  HWND target = c->kind == NUI_SPIN ? c->view : c->native;
  if (target && IsWindowVisible(target) && IsWindowEnabled(target))
    SetFocus(target);
}

void nui_enable(nui_ctl *c, bool on) { EnableWindow(c->native, on); }

void nui_set_visible(nui_ctl *c, bool on) {
  int64_t cmd = 0;
  if (on)
    cmd = SW_SHOW;
  ShowWindow(c->native, cmd);
  if (c->kind == NUI_TAB)
    tab_layout(c);
}

void nui_expand(nui_ctl *c, bool on) {
  c->row = on; // nui_layout gives expanded multilines the spare height
}

void nui_timer(int64_t ms, nui_callback *fn, void *data) {
  nui_timer_ctl(fn, data, (void *)++nui_timerid);
  SetTimer(nui_hwnd, nui_timerid, ms, 0);
}

void nui_queue_main(nui_callback *fn, void *data) {
  nui_timer_ctl(fn, data, (void *)++nui_onceid);
  SetTimer(nui_hwnd, nui_onceid, 0, 0);
}

nui_ctl *nui_toolbar_new(void) { return nui_ctl_new(NUI_TOOLBAR, 0); }

void nui_tool_add(nui_ctl *tb, const char *label, nui_callback *fn,
                  void *data) {
  nui_ctl *c = nui_button_new(label);
  nui_on_click(c, fn, data);
  nui_kid_add(tb, c);
}

nui_ctl *nui_statusbar_new(const char *text) {
  return nui_ctl_new(NUI_STATUS,
                     nui_w32_child(0, "msctls_statusbar32", text, 0, 0, 0));
}

void nui_status_set(nui_ctl *sb, const char *text) {
  SendMessageA(sb->native, 0x401, 0, (LPARAM)text); // SB_SETTEXTA, part 0
}

nui_ctl *nui_split_new(bool vertical) {
  nui_ctl *c = nui_ctl_new(NUI_SPLIT, 0);
  c->col = vertical;
  return c;
}

void nui_split_add(nui_ctl *sp, nui_ctl *child) { nui_kid_add(sp, child); }

// no native wrapper: EDIT/LISTBOX-style children scroll themselves; a
// plain control just passes through as its own scroller
nui_ctl *nui_scroll_new(nui_ctl *child) { return child; }

nui_ctl *nui_table_new(nui_cell_callback *cellfn, void *data) {
  HWND h = nui_w32_child(0, "SysListView32", "", 0xC001, 10,
                         200); // LVS_REPORT | WS_BORDER-ish
  SendMessageA(
      h, LVM_SETEXTENDEDLISTVIEWSTYLE, 0,
      0x20 | 0x1); // LVM_SETEXTENDEDLISTVIEWSTYLE: FULLROWSELECT|GRIDLINES
  nui_ctl *c = nui_ctl_new(NUI_TABLE, h);
  c->cellfn = cellfn;
  c->celldata = data;
  return c;
}

void nui_table_column(nui_ctl *t, const char *title) {
  LVCOLUMNA col;
  memset(&col, 0, sizeof(LVCOLUMNA));
  col.mask = 0x5; // LVCF_TEXT | LVCF_WIDTH
  col.cx = 120;
  col.pszText = (char *)title;
  col.iSubItem = t->w;
  SendMessageA(t->native, LVM_INSERTCOLUMNA, t->w, (LPARAM)&col);
  t->w++;
}

void nui_table_set_rows(nui_ctl *t, int64_t nrows) {
  LVITEMA it;
  int64_t r = 0, c;
  t->row = nrows;
  SendMessageA(t->native, LVM_DELETEALLITEMS, 0, 0);
  while (r < nrows) {
    memset(&it, 0, sizeof(LVITEMA));
    it.mask = 0x1; // LVIF_TEXT
    it.iItem = r;
    it.pszText = (char *)nui_table_cell(t, r, 0);
    SendMessageA(t->native, LVM_INSERTITEMA, 0, (LPARAM)&it);
    c = 1;
    while (c < t->w) {
      memset(&it, 0, sizeof(LVITEMA));
      it.iItem = r;
      it.iSubItem = c;
      it.pszText = (char *)nui_table_cell(t, r, c);
      SendMessageA(t->native, LVM_SETITEMTEXTA, r, (LPARAM)&it);
      c++;
    }
    r++;
  }
}

int64_t nui_table_selected(nui_ctl *t) {
  return SendMessageA(t->native, LVM_GETNEXTITEM, -1,
                      8); // LVM_GETNEXTITEM, LVNI_SELECTED
}

nui_ctl *nui_tree_new(void) {
  // TVS_HASBUTTONS | TVS_HASLINES | TVS_LINESATROOT
  return nui_ctl_new(NUI_TREE,
                     nui_w32_child(0, "SysTreeView32", "", 0x25, 10, 200));
}

nui_ctl *nui_tree_add(nui_ctl *t, nui_ctl *parent, const char *label) {
  TVINSERTSTRUCTA ins;
  memset(&ins, 0, sizeof(TVINSERTSTRUCTA));
  ins.hParent = 0;
  if (parent)
    ins.hParent = parent->native;
  ins.hInsertAfter = TVI_LAST; // TVI_LAST
  ins.item.mask = 0x1;         // TVIF_TEXT
  ins.item.pszText = (char *)label;
  HTREEITEM h = (HTREEITEM)SendMessageA(t->native, TVM_INSERTITEMA, 0,
                                        (LPARAM)&ins); // TVM_INSERTITEMA
  nui_ctl *n = nui_ctl_new(NUI_TREENODE, h);
  return n;
}

nui_ctl *nui_tree_selected(nui_ctl *t) {
  HTREEITEM h = (HTREEITEM)SendMessageA(t->native, TVM_GETNEXTITEM, TVGN_CARET,
                                        0); // TVM_GETNEXTITEM, TVGN_CARET
  if (!h)
    return NULL;
  return nui_ctl_find(h, NUI_TREENODE);
}

void nui_box_add(nui_ctl *box, nui_ctl *c) { nui_kid_add(box, c); }

void nui_window_set_child(nui_ctl *w, nui_ctl *c) { w->kids = c; }

// one layout pass over the top container's children; re-runnable so
// WM_SIZE can reflow. A grid consumes a band of rows, a toolbar a row of
// buttons, a split two side-by-side panes, a canvas its own height; a
// native status bar auto-docks and is skipped.
static void nui_layout(nui_ctl *w) {
  RECT rc;
  if (!w || !GetClientRect(w->native, &rc))
    return;
  int64_t width = rc.right, height = rc.bottom, y = 20;
  nui_ctl *box = w->kids;
  nui_ctl *c = NULL;
  if (box && box->kind == NUI_TAB) {
    MoveWindow(box->native, 0, 0, width, height, TRUE);
    tab_layout(box);
    return;
  }
  if (box)
    c = box->kids;
  while (c) {
    if (c->kind == NUI_GRID) {
      int64_t ncol = 0, nrow = 0;
      nui_ctl *k = c->kids;
      while (k) {
        if (k->col >= ncol)
          ncol = k->col + 1;
        if (k->row >= nrow)
          nrow = k->row + 1;
        k = k->sib;
      }
      int64_t cw = (width - 40) / ncol;
      k = c->kids;
      while (k) {
        MoveWindow(k->native, 20 + k->col * cw, y + k->row * 38, cw - 10, 28,
                   1);
        k = k->sib;
      }
      y += nrow * 38;
    } else if (c->kind == NUI_TOOLBAR) {
      int64_t x = 20;
      nui_ctl *k = c->kids;
      while (k) {
        MoveWindow(k->native, x, y, 80, 28, 1);
        x += 88;
        k = k->sib;
      }
      y += 40;
    } else if (c->kind == NUI_SPLIT) {
      int64_t paneh = height - y - 40, i = 0;
      int64_t half = (width - 40) / 2;
      nui_ctl *k = c->kids;
      while (k) {
        MoveWindow(k->native, 20 + i * (half + 10), y, half - 10, paneh, 1);
        i++;
        k = k->sib;
      }
      y += paneh + 10;
    } else if (c->kind == NUI_STATUS) {
      SendMessageA(c->native, 5, 0, 0); // WM_SIZE: the status bar auto-docks
    } else if (c->kind == NUI_RADIO) {
      nui_ctl *k = c->kids;
      while (k) {
        MoveWindow(k->native, 20, y, width - 40, 22, 1);
        y += 26;
        k = k->sib;
      }
      y += 12;
    } else if (c->kind == NUI_MULTILINE) {
      int64_t mh = 80, rest = 0;
      nui_ctl *k = c->sib;
      while (k) { // spare height minus one row per following sibling
        rest += 38;
        k = k->sib;
      }
      if (c->row && height - y - rest - 30 > mh)
        mh = height - y - rest - 30;
      MoveWindow(c->native, 20, y, width - 40, mh, 1);
      y += mh + 10;
    } else if (c->kind == NUI_BOX) { // nested row: buttons 90px, rest shared
      int64_t n = 0, buttons = 0, x = 20, kw;
      nui_ctl *k = c->kids;
      while (k) {
        n++;
        if (k->kind == NUI_BUTTON)
          buttons++;
        k = k->sib;
      }
      int64_t spare = width - 40 - buttons * 90 - (n - 1) * 10;
      if (n > buttons)
        spare /= n - buttons;
      k = c->kids;
      while (k) {
        kw = spare;
        if (k->kind == NUI_BUTTON)
          kw = 90;
        MoveWindow(k->native, x, y, kw, 28, 1);
        x += kw + 10;
        k = k->sib;
      }
      y += 38;
    } else if (c->kind == NUI_TAB) {
      MoveWindow(c->native, 20, y, width - 40, 200, TRUE);
      tab_layout(c);
      y += 210;
    } else if (c->kind == NUI_TABLE || c->kind == NUI_TREE) {
      int64_t th = height - y - 50;
      if (th < 80)
        th = 80;
      MoveWindow(c->native, 20, y, width - 40, th, 1);
      y += th + 10;
    } else if (c->kind == NUI_CANVAS) {
      MoveWindow(c->native, 20, y, c->w, c->h, 1);
      y += c->h + 10;
    } else if (c->kind == NUI_SPIN) {
      MoveWindow(c->view, 20, y, width - 60, 26, 1);
      MoveWindow(c->native, width - 40, y, 20, 26, 1);
      y += 36;
    } else if (c->kind == NUI_SEP) {
      MoveWindow(c->native, 20, y, width - 40, 2, 1);
      y += 12;
    } else {
      MoveWindow(c->native, 20, y, width - 40, 28, 1);
      y += 38;
    }
    c = c->sib;
  }
}

void nui_show(nui_ctl *w) {
  nui_layout(w);
  ShowWindow(w->native, SW_SHOW);
}

void nui_window_close(nui_ctl *w) {
  DestroyWindow(w->native); // WM_DESTROY keeps the window count
}

// Enter in a single-line EDIT is not reported by WM_COMMAND, so the loop
// peeks at WM_KEYDOWN/VK_RETURN and routes it to nui_on_submit.
static bool nui_win_submit_key(MSG *m) {
  if (m->message != WM_KEYDOWN || m->wParam != VK_RETURN)
    return false;
  nui_ctl *c = nui_ctl_find(m->hwnd, -1);
  if (!c || c->kind != NUI_ENTRY || !c->submitfn)
    return false;
  nui_fire_submit(c);
  return true;
}

void nui_main(void) {
  MSG m;
  while (GetMessageA(&m, 0, 0, 0) > 0) {
    if (!nui_win_submit_key(&m)) {
      TranslateMessage(&m);
      DispatchMessageA(&m);
    }
  }
}

#endif
