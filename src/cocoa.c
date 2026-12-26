#include "internal.h"
#if NUI_BACKEND == NUI_COCOA

#include <CoreGraphics/CoreGraphics.h>
#include <inttypes.h>
#include <objc/message.h>
#include <objc/runtime.h>

// AppKit from C. Match the message ABI for each argument shape.
typedef intptr_t Word;
#define SEND(result, ...) ((result (*)(Word, Word, __VA_ARGS__))objc_msgSend)
#define msg0 ((Word (*)(Word, Word))objc_msgSend)
#define msg1 SEND(Word, Word)
#define msg2 SEND(Word, Word, Word)
#define msg3 SEND(Word, Word, Word, Word)
static Word nui_app, nui_target, nui_timer_tgt, nui_tbl_src, nui_tree_src,
    nui_mainmenu;
static CGContextRef nui_cg;
static Word nui_sel(const char *name) { return (Word)sel_registerName(name); }
static Word nui_cls(const char *name) { return (Word)objc_getClass(name); }
static int64_t nui_str(const char *s) {
  return msg1(nui_cls("NSString"), nui_sel("stringWithUTF8String:"), (Word)s);
}

// [[cls alloc] init]
static int64_t nui_new_cls(int64_t cls) {
  return msg0(msg0(cls, nui_sel("alloc")), nui_sel("init"));
}

static int64_t nui_new(const char *cls) { return nui_new_cls(nui_cls(cls)); }

// [[Cls alloc] initWithX:arg]
static int64_t nui_new_with(const char *cls, const char *initsel, int64_t arg) {
  return msg1(msg0(nui_cls(cls), nui_sel("alloc")), nui_sel(initsel), arg);
}

// objc setter taking one CGFloat
static void nui_set_f(int64_t obj, const char *sel, double value) {
  SEND(Word, double)(obj, nui_sel(sel), value);
}

// NSStackView: orientation 0 horizontal, 1 vertical
static int64_t nui_stack(int64_t vertical, double spacing) {
  int64_t sv = nui_new("NSStackView");
  msg1(sv, nui_sel("setOrientation:"), vertical);
  nui_set_f(sv, "setSpacing:", spacing);
  return sv;
}

// NSScrollView with a vertical scroller around a document view
static int64_t nui_scroll_view(int64_t doc) {
  int64_t s = nui_new("NSScrollView");
  msg1(s, nui_sel("setHasVerticalScroller:"), 1);
  msg1(s, nui_sel("setDocumentView:"), doc);
  return s;
}

static void nui_frame(int64_t view, double x, double y, double w, double h) {
  msg1(view, nui_sel("setTranslatesAutoresizingMaskIntoConstraints:"), 1);
  SEND(Word, CGRect)(view, nui_sel("setFrame:"), CGRectMake(x, y, w, h));
}

// pin one autolayout dimension so views keep a size inside NSStackView
static void nui_pin(int64_t view, const char *anchor, int64_t px) {
  double f = px;
  int64_t con = SEND(Word, double)(msg0(view, nui_sel(anchor)),
                                   nui_sel("constraintEqualToConstant:"), f);
  msg1(con, nui_sel("setActive:"), 1);
}

static void nui_cocoa_click(int64_t self, int64_t cmd, int64_t sender) {
  nui_ctl *c = nui_ctl_find(sender, -1);
  if (!c) {
    for (c = nui_ctls; c; c = c->reg)
      if (c->kind == NUI_SPIN && c->col == sender) {
        nui_spin_value(c);
        break;
      }
  }
  nui_fire_click(c);
}

static void nui_cocoa_text_change(int64_t self, int64_t cmd, int64_t notif) {
  nui_fire_click(nui_ctl_find(msg0(notif, nui_sel("object")), -1));
}

static void nui_cocoa_submit(int64_t self, int64_t cmd, int64_t sender) {
  nui_fire_submit(nui_ctl_find(sender, -1));
}

static int64_t nui_cocoa_last_close(int64_t self, int64_t cmd, int64_t sender) {
  return 1; // quit when the last window closes
}

static int64_t nui_cocoa_flipped(int64_t self, int64_t cmd) {
  return 1; // top-left canvas origin, like the gtk4/win32 backends
}

// NSTimer target: the timer's userInfo is our nui_ctl boxed in an NSValue
// (NSTimer retains userInfo, so it must be a real ObjC object, never a
// raw C pointer)
static void nui_cocoa_tick(int64_t self, int64_t cmd, int64_t timer) {
  int64_t box = msg0(timer, nui_sel("userInfo"));
  nui_fire_click((nui_ctl *)msg0(box, nui_sel("pointerValue")));
}

static void nui_cocoa_draw(int64_t self, int64_t cmd, CGRect rect) {
  int64_t nsctx = msg0(nui_cls("NSGraphicsContext"), nui_sel("currentContext"));
  nui_cg = (CGContextRef)msg0(nsctx, nui_sel("CGContext"));
  nui_fire_click(nui_ctl_find(self, -1));
  nui_cg = 0;
}

static void nui_cocoa_mouse_ev(int64_t self, int64_t ev, int64_t button,
                               bool pressed, bool motion) {
  nui_ctl *c = nui_ctl_find(self, -1);

  if (!c)
    return;
  CGPoint pt =
      ((CGPoint (*)(Word, Word))objc_msgSend)(ev, nui_sel("locationInWindow"));
  pt = SEND(CGPoint, CGPoint, Word)(self, nui_sel("convertPoint:fromView:"), pt,
                                    0);
  nui_fire_mouse(c, pt.x, pt.y, button, pressed, motion);
}

static void nui_cocoa_mouse_down(int64_t self, int64_t cmd, int64_t ev) {
  nui_cocoa_mouse_ev(self, ev, 1, true, false);
}

static void nui_cocoa_mouse_drag(int64_t self, int64_t cmd, int64_t ev) {
  nui_cocoa_mouse_ev(self, ev, 1, true, true);
}

static void nui_cocoa_mouse_up(int64_t self, int64_t cmd, int64_t ev) {
  nui_cocoa_mouse_ev(self, ev, 1, false, false);
}

static void nui_cocoa_mouse_move(int64_t self, int64_t cmd, int64_t ev) {
  nui_cocoa_mouse_ev(self, ev, 0, false, true);
}

static void nui_cocoa_r_mouse_down(int64_t self, int64_t cmd, int64_t ev) {
  nui_cocoa_mouse_ev(self, ev, 2, true, false);
}

static void nui_cocoa_r_mouse_up(int64_t self, int64_t cmd, int64_t ev) {
  nui_cocoa_mouse_ev(self, ev, 2, false, false);
}

// find a table/tree by its inner view (stashed in ->col; ->native is the
// enclosing scroll view)
static nui_ctl *nui_by_col(int64_t h) {
  nui_ctl *c = nui_ctls;
  while (c) {
    if (c->col == h)
      return c;
    c = c->reg;
  }
  return NULL;
}

// NSOutlineView retains its items and keys expansion state on their
// identity, so each node is a real ObjC object: an NSValue boxing the
// nui_ctl* (cached in node->native). Unbox to reach the node.
static nui_ctl *nui_unbox(int64_t item) {
  return (nui_ctl *)msg0(item, nui_sel("pointerValue"));
}

// children of an item (nil item = the tree root)
static nui_ctl *nui_tree_kids(int64_t ov, int64_t item) {
  if (item)
    return nui_unbox(item)->kids;
  nui_ctl *t = nui_by_col(ov);
  if (t)
    return t->kids;
  return NULL;
}

static int64_t nui_cocoa_tree_count(int64_t self, int64_t cmd, int64_t ov,
                                    int64_t item) {
  int64_t n = 0;
  nui_ctl *k = nui_tree_kids(ov, item);
  while (k) {
    n++;
    k = k->sib;
  }
  return n;
}

static int64_t nui_cocoa_tree_child(int64_t self, int64_t cmd, int64_t ov,
                                    int64_t idx, int64_t item) {
  nui_ctl *k = nui_tree_kids(ov, item);
  while (idx > 0 && k) {
    k = k->sib;
    idx--;
  }
  if (!k)
    return 0;
  return k->native; // the node's cached NSValue box
}

static int64_t nui_cocoa_tree_expandable(int64_t self, int64_t cmd, int64_t ov,
                                         int64_t item) {
  if (item && nui_unbox(item)->kids)
    return 1;
  return 0;
}

static int64_t nui_cocoa_tree_value(int64_t self, int64_t cmd, int64_t ov,
                                    int64_t column, int64_t item) {
  return nui_str(nui_unbox(item)->celldata);
}

static int64_t nui_cocoa_row_count(int64_t self, int64_t cmd, int64_t tv) {
  nui_ctl *t = nui_by_col(tv);
  if (!t)
    return 0;
  return t->row;
}

static int64_t nui_cocoa_cell_value(int64_t self, int64_t cmd, int64_t tv,
                                    int64_t column, int64_t rowidx) {
  nui_ctl *t = nui_by_col(tv);
  int64_t col =
      msg0(msg0(column, nui_sel("identifier")), nui_sel("integerValue"));
  return nui_str(nui_table_cell(t, rowidx, col));
}

static void nui_cocoa_sel_changed(int64_t self, int64_t cmd, int64_t notif) {
  nui_fire_click(nui_by_col(msg0(notif, nui_sel("object"))));
}

void nui_init(void) {
  nui_new("NSAutoreleasePool");
  nui_app = msg0(nui_cls("NSApplication"), nui_sel("sharedApplication"));
  msg1(nui_app, nui_sel("setActivationPolicy:"), 0);
  Class dcls =
      objc_allocateClassPair((Class)nui_cls("NSObject"), "nui_delegate", 0);
  class_addMethod(
      dcls, (SEL)nui_sel("applicationShouldTerminateAfterLastWindowClosed:"),
      (IMP)nui_cocoa_last_close, "c@:@");
  objc_registerClassPair(dcls);
  msg1(nui_app, nui_sel("setDelegate:"), nui_new_cls((Word)dcls));
  Class tcls =
      objc_allocateClassPair((Class)nui_cls("NSObject"), "nui_target", 0);
  class_addMethod(tcls, (SEL)nui_sel("clicked:"), (IMP)nui_cocoa_click, "v@:@");
  class_addMethod(tcls, (SEL)nui_sel("controlTextDidChange:"),
                  (IMP)nui_cocoa_text_change, "v@:@");
  class_addMethod(tcls, (SEL)nui_sel("submitted:"), (IMP)nui_cocoa_submit,
                  "v@:@");
  objc_registerClassPair(tcls);
  nui_target = nui_new_cls((Word)tcls);
  Class tmcls =
      objc_allocateClassPair((Class)nui_cls("NSObject"), "nui_timer_tgt", 0);
  class_addMethod(tmcls, (SEL)nui_sel("tick:"), (IMP)nui_cocoa_tick, "v@:@");
  objc_registerClassPair(tmcls);
  nui_timer_tgt = nui_new_cls((Word)tmcls);
  Class ccls =
      objc_allocateClassPair((Class)nui_cls("NSView"), "nui_canvas_v", 0);
  class_addMethod(ccls, (SEL)nui_sel("drawRect:"), (IMP)nui_cocoa_draw,
                  "v@:{CGRect={CGPoint=dd}{CGSize=dd}}");
  class_addMethod(ccls, (SEL)nui_sel("isFlipped"), (IMP)nui_cocoa_flipped,
                  "c@:");
  class_addMethod(ccls, (SEL)nui_sel("mouseDown:"), (IMP)nui_cocoa_mouse_down,
                  "v@:@");
  class_addMethod(ccls, (SEL)nui_sel("mouseDragged:"),
                  (IMP)nui_cocoa_mouse_drag, "v@:@");
  class_addMethod(ccls, (SEL)nui_sel("mouseUp:"), (IMP)nui_cocoa_mouse_up,
                  "v@:@");
  class_addMethod(ccls, (SEL)nui_sel("mouseMoved:"), (IMP)nui_cocoa_mouse_move,
                  "v@:@");
  class_addMethod(ccls, (SEL)nui_sel("rightMouseDown:"),
                  (IMP)nui_cocoa_r_mouse_down, "v@:@");
  class_addMethod(ccls, (SEL)nui_sel("rightMouseUp:"),
                  (IMP)nui_cocoa_r_mouse_up, "v@:@");
  objc_registerClassPair(ccls);
  // NSTableView data source + delegate (pull model)
  Class scls =
      objc_allocateClassPair((Class)nui_cls("NSObject"), "nui_tbl_src", 0);
  class_addMethod(scls, (SEL)nui_sel("numberOfRowsInTableView:"),
                  (IMP)nui_cocoa_row_count, "q@:@");
  class_addMethod(scls,
                  (SEL)nui_sel("tableView:objectValueForTableColumn:row:"),
                  (IMP)nui_cocoa_cell_value, "@@:@@q");
  class_addMethod(scls, (SEL)nui_sel("tableViewSelectionDidChange:"),
                  (IMP)nui_cocoa_sel_changed, "v@:@");
  objc_registerClassPair(scls);
  nui_tbl_src = nui_new_cls((Word)scls);
  // NSOutlineView data source + delegate (tree pull model)
  Class ocls =
      objc_allocateClassPair((Class)nui_cls("NSObject"), "nui_tree_src", 0);
  class_addMethod(ocls, (SEL)nui_sel("outlineView:numberOfChildrenOfItem:"),
                  (IMP)nui_cocoa_tree_count, "q@:@@");
  class_addMethod(ocls, (SEL)nui_sel("outlineView:child:ofItem:"),
                  (IMP)nui_cocoa_tree_child, "@@:@q@");
  class_addMethod(ocls, (SEL)nui_sel("outlineView:isItemExpandable:"),
                  (IMP)nui_cocoa_tree_expandable, "c@:@@");
  class_addMethod(ocls,
                  (SEL)nui_sel("outlineView:objectValueForTableColumn:byItem:"),
                  (IMP)nui_cocoa_tree_value, "@@:@@@");
  class_addMethod(ocls, (SEL)nui_sel("outlineViewSelectionDidChange:"),
                  (IMP)nui_cocoa_sel_changed, "v@:@");
  objc_registerClassPair(ocls);
  nui_tree_src = nui_new_cls((Word)ocls);
}

void nui_quit(void) { msg1(nui_app, nui_sel("terminate:"), 0); }

nui_ctl *nui_window_new(const char *title, int64_t w, int64_t h) {
  double fw = w, fh = h;
  int64_t win = SEND(Word, CGRect, Word, Word, Word)(
      msg0(nui_cls("NSWindow"), nui_sel("alloc")),
      nui_sel("initWithContentRect:styleMask:backing:defer:"),
      CGRectMake(0.0, 0.0, fw, fh), 15, 2, 0);
  msg1(win, nui_sel("setTitle:"), nui_str(title));
  nui_ctl *c = nui_ctl_new(NUI_WINDOW, win);
  c->w = w;
  c->h = h;
  return c;
}

nui_ctl *nui_box_new(bool vertical) {
  return nui_ctl_new(NUI_BOX, nui_stack(vertical, 16.0));
}

// a grid emulated as a vertical stack of horizontal row stacks; add cells
// in increasing row order, the column index only orders within its row
nui_ctl *nui_grid_new(void) {
  return nui_ctl_new(NUI_GRID, nui_stack(1, 10.0));
}

void nui_grid_add(nui_ctl *g, nui_ctl *c, int64_t col, int64_t row) {
  nui_ctl *r = g->kids;
  while (r && r->row != row)
    r = r->sib;
  if (!r) {
    int64_t sv = nui_stack(0, 10.0);
    msg1(g->native, nui_sel("addArrangedSubview:"), sv);
    r = nui_ctl_new(NUI_BOX, sv);
    r->row = row;
    nui_kid_add(g, r);
  }
  msg1(r->native, nui_sel("addArrangedSubview:"), c->native);
}

nui_ctl *nui_label_new(const char *text) {
  int64_t l =
      msg1(nui_cls("NSTextField"), nui_sel("labelWithString:"), nui_str(text));
  return nui_ctl_new(NUI_LABEL, l);
}

void nui_label_set_text(nui_ctl *l, const char *text) {
  msg1(l->native, nui_sel("setStringValue:"), nui_str(text));
}

nui_ctl *nui_button_new(const char *text) {
  int64_t b =
      msg3(nui_cls("NSButton"), nui_sel("buttonWithTitle:target:action:"),
           nui_str(text), nui_target, nui_sel("clicked:"));
  return nui_ctl_new(NUI_BUTTON, b);
}

void nui_button_set_text(nui_ctl *button, const char *text) {
  msg1(button->native, nui_sel("setTitle:"), nui_str(text));
}

nui_ctl *nui_entry_new(const char *text) {
  int64_t e = msg1(nui_cls("NSTextField"), nui_sel("textFieldWithString:"),
                   nui_str(text));
  msg1(e, nui_sel("setDelegate:"), nui_target);
  msg1(e, nui_sel("setTarget:"), nui_target);
  msg1(e, nui_sel("setAction:"), nui_sel("submitted:")); // Enter
  nui_pin(e, "widthAnchor", 200);
  return nui_ctl_new(NUI_ENTRY, e);
}

char *nui_entry_text(nui_ctl *e) {
  int64_t s = msg0(e->native, nui_sel("stringValue"));
  const char *u = (const char *)msg0(s, nui_sel("UTF8String"));
  return nui_copy(u);
}

void nui_entry_set_text(nui_ctl *e, const char *text) {
  msg1(e->native, nui_sel("setStringValue:"), nui_str(text));
}

nui_ctl *nui_checkbox_new(const char *text, bool checked) {
  int64_t b =
      msg3(nui_cls("NSButton"), nui_sel("checkboxWithTitle:target:action:"),
           nui_str(text), nui_target, nui_sel("clicked:"));
  msg1(b, nui_sel("setState:"), checked);
  return nui_ctl_new(NUI_CHECKBOX, b);
}

bool nui_checkbox_checked(nui_ctl *c) {
  return msg0(c->native, nui_sel("state")) & 1;
}

void nui_checkbox_set_checked(nui_ctl *c, bool checked) {
  msg1(c->native, nui_sel("setState:"), checked);
}

nui_ctl *nui_slider_new(int64_t min, int64_t max) {
  double fmin = min, fmax = max;
  int64_t s = SEND(Word, double, double, double, Word, Word)(
      nui_cls("NSSlider"),
      nui_sel("sliderWithValue:minValue:maxValue:target:action:"), fmin, fmin,
      fmax, nui_target, nui_sel("clicked:"));
  nui_pin(s, "widthAnchor", 240);
  return nui_ctl_new(NUI_SLIDER, s);
}

int64_t nui_slider_value(nui_ctl *s) {
  return msg0(s->native, nui_sel("integerValue"));
}

void nui_slider_set_value(nui_ctl *s, int64_t value) {
  nui_set_f(s->native, "setDoubleValue:", value);
}

nui_ctl *nui_progress_new(void) {
  int64_t p = nui_new("NSProgressIndicator");
  msg1(p, nui_sel("setStyle:"), 0);
  msg1(p, nui_sel("setIndeterminate:"), 0);
  nui_set_f(p, "setMinValue:", 0.0);
  nui_set_f(p, "setMaxValue:", 100.0);
  nui_pin(p, "widthAnchor", 240);
  return nui_ctl_new(NUI_PROGRESS, p);
}

void nui_progress_set(nui_ctl *p, int64_t percent) {
  double f = percent;
  nui_set_f(p->native, "setDoubleValue:", f);
}

nui_ctl *nui_separator_new(void) {
  int64_t b = nui_new("NSBox");
  msg1(b, nui_sel("setBoxType:"), 2);
  nui_pin(b, "widthAnchor", 400);
  return nui_ctl_new(NUI_SEP, b);
}

nui_ctl *nui_canvas_new(int64_t w, int64_t h, nui_callback *drawfn,
                        void *data) {
  double fw = w, fh = h;
  int64_t v = SEND(Word, CGRect)(
      msg0(nui_cls("nui_canvas_v"), nui_sel("alloc")),
      nui_sel("initWithFrame:"), CGRectMake(0.0, 0.0, fw, fh));
  nui_pin(v, "widthAnchor", w);
  nui_pin(v, "heightAnchor", h);
  nui_ctl *c = nui_ctl_new(NUI_CANVAS, v);
  c->w = w;
  c->h = h;
  nui_on_click(c, drawfn, data);
  // hover motion: 0x222 = MouseMoved|ActiveInKeyWindow|InVisibleRect
  int64_t ta = SEND(Word, CGRect, Word, Word,
                    Word)(msg0(nui_cls("NSTrackingArea"), nui_sel("alloc")),
                          nui_sel("initWithRect:options:owner:userInfo:"),
                          CGRectMake(0.0, 0.0, 0.0, 0.0), 0x222, v, 0);
  msg1(v, nui_sel("addTrackingArea:"), ta);
  return c;
}

void nui_canvas_redraw(nui_ctl *c) {
  msg1(c->native, nui_sel("setNeedsDisplay:"), 1);
}

void nui_set_color(double r, double g, double b) {
  CGContextSetRGBFillColor(nui_cg, r, g, b, 1.0);
  CGContextSetRGBStrokeColor(nui_cg, r, g, b, 1.0);
}

void nui_fill_rect(double x, double y, double w, double h) {
  CGContextFillRect(nui_cg, CGRectMake(x, y, w, h));
}

void nui_line(double x1, double y1, double x2, double y2) {
  CGContextSetLineWidth(nui_cg, 1.0);
  CGContextMoveToPoint(nui_cg, x1, y1);
  CGContextAddLineToPoint(nui_cg, x2, y2);
  CGContextStrokePath(nui_cg);
}

// Append a titled item carrying a new submenu; returns the submenu.
static int64_t nui_cocoa_submenu(int64_t menu, const char *title) {
  int64_t item = nui_new("NSMenuItem");
  int64_t sub = nui_new_with("NSMenu", "initWithTitle:", nui_str(title));
  msg1(item, nui_sel("setTitle:"), nui_str(title));
  msg1(menu, nui_sel("addItem:"), item);
  msg1(item, nui_sel("setSubmenu:"), sub);
  return sub;
}

nui_ctl *nui_menu_new(const char *title) {
  if (!nui_mainmenu) {
    nui_mainmenu = nui_new("NSMenu");
    msg1(nui_app, nui_sel("setMainMenu:"), nui_mainmenu);
    // slot 0 is the application menu; park an empty one there so user
    // menus land after the app name, like every mac app
    int64_t appitem = nui_new("NSMenuItem");
    msg1(nui_mainmenu, nui_sel("addItem:"), appitem);
    msg1(appitem, nui_sel("setSubmenu:"), nui_new("NSMenu"));
  }
  return nui_ctl_new(NUI_MENU, nui_cocoa_submenu(nui_mainmenu, title));
}

nui_ctl *nui_menu_item(nui_ctl *m, const char *label, nui_callback *fn,
                       void *data) {
  int64_t it = msg3(msg0(nui_cls("NSMenuItem"), nui_sel("alloc")),
                    nui_sel("initWithTitle:action:keyEquivalent:"),
                    nui_str(label), nui_sel("clicked:"), nui_str(""));
  msg1(it, nui_sel("setTarget:"), nui_target);
  msg1(m->native, nui_sel("addItem:"), it);
  nui_ctl *c = nui_ctl_new(NUI_MENUITEM, it);
  nui_on_click(c, fn, data);
  return c;
}

nui_ctl *nui_sub_menu(nui_ctl *m, const char *title) {
  return nui_ctl_new(NUI_MENU, nui_cocoa_submenu(m->native, title));
}

nui_ctl *nui_popup_menu_new(void) {
  return nui_ctl_new(NUI_MENU, nui_new("NSMenu"));
}

// NSView.menu: AppKit pops it on right click by itself.
void nui_context_menu(nui_ctl *c, nui_ctl *menu) {
  int64_t view = c->native;
  if (c->kind == NUI_WINDOW)
    view = msg0(c->native, nui_sel("contentView"));
  msg1(view, nui_sel("setMenu:"), menu->native);
  c->popup = menu->native;
}

static int64_t nui_cocoa_alert(const char *title, const char *body,
                               int64_t style) {
  int64_t a = nui_new("NSAlert");
  msg1(a, nui_sel("setMessageText:"), nui_str(title));
  msg1(a, nui_sel("setInformativeText:"), nui_str(body));
  msg1(a, nui_sel("setAlertStyle:"), style);
  return a;
}

void nui_msg_box(const char *title, const char *body) {
  msg0(nui_cocoa_alert(title, body, 1), nui_sel("runModal"));
}

void nui_warn_box(const char *title, const char *body) {
  msg0(nui_cocoa_alert(title, body, 2), nui_sel("runModal"));
}

char *nui_open_file(void) {
  int64_t p = msg0(nui_cls("NSOpenPanel"), nui_sel("openPanel"));
  int64_t rc = msg0(p, nui_sel("runModal"));
  if (rc != 1)
    return NULL;
  int64_t path = msg0(msg0(p, nui_sel("URL")), nui_sel("path"));
  const char *u = (const char *)msg0(path, nui_sel("UTF8String"));
  return nui_copy(u);
}

char *nui_prompt(const char *title, const char *body, const char *init) {
  int64_t a = nui_cocoa_alert(title, body, 1);
  msg1(a, nui_sel("addButtonWithTitle:"), nui_str("OK"));
  msg1(a, nui_sel("addButtonWithTitle:"), nui_str("Cancel"));
  int64_t tf = msg1(nui_cls("NSTextField"), nui_sel("textFieldWithString:"),
                    nui_str(init));
  nui_frame(tf, 0.0, 0.0, 220.0, 24.0);
  msg1(a, nui_sel("setAccessoryView:"), tf);
  int64_t rc = msg0(a, nui_sel("runModal"));
  if (rc != 1000) // NSAlertFirstButtonReturn
    return NULL;
  const char *u = (const char *)msg0(msg0(tf, nui_sel("stringValue")),
                                     nui_sel("UTF8String"));
  return nui_copy(u);
}

// An NSAlert whose accessory is an NSColorWell: clicking the well opens the
// shared NSColorPanel; OK reads the well back in sRGB.
int64_t nui_pick_color(const char *title, int64_t rgb) {
  int64_t a = nui_cocoa_alert(title, "Choose a color", 1);
  double r = (rgb >> 16 & 0xFF) / 255.0, g = (rgb >> 8 & 0xFF) / 255.0;
  double b = (rgb & 0xFF) / 255.0, alpha = 1.0;
  msg1(a, nui_sel("addButtonWithTitle:"), nui_str("OK"));
  msg1(a, nui_sel("addButtonWithTitle:"), nui_str("Cancel"));
  int64_t well = nui_new("NSColorWell");
  nui_frame(well, 0.0, 0.0, 220.0, 40.0);
  int64_t color = SEND(Word, double, double, double, double)(
      nui_cls("NSColor"), nui_sel("colorWithSRGBRed:green:blue:alpha:"), r, g,
      b, alpha);
  msg1(well, nui_sel("setColor:"), color);
  msg1(a, nui_sel("setAccessoryView:"), well);
  int64_t rc = msg0(a, nui_sel("runModal"));
  msg1(msg0(nui_cls("NSColorPanel"), nui_sel("sharedColorPanel")),
       nui_sel("orderOut:"), 0);
  if (rc != 1000) // NSAlertFirstButtonReturn
    return -1;
  color = msg1(msg0(well, nui_sel("color")), nui_sel("colorUsingColorSpace:"),
               msg0(nui_cls("NSColorSpace"), nui_sel("sRGBColorSpace")));
  SEND(Word, double *, double *, double *, double *)(
      color, nui_sel("getRed:green:blue:alpha:"), &r, &g, &b, &alpha);
  return (int64_t)(r * 255.0) << 16 | (int64_t)(g * 255.0) << 8 |
         (int64_t)(b * 255.0);
}

nui_ctl *nui_combo_new(void) {
  int64_t p = nui_new("NSPopUpButton");
  msg1(p, nui_sel("setTarget:"), nui_target);
  msg1(p, nui_sel("setAction:"), nui_sel("clicked:"));
  nui_pin(p, "widthAnchor", 200);
  return nui_ctl_new(NUI_COMBO, p);
}

void nui_combo_add(nui_ctl *c, const char *text) {
  msg1(c->native, nui_sel("addItemWithTitle:"), nui_str(text));
}

int64_t nui_combo_selected(nui_ctl *c) {
  return msg0(c->native, nui_sel("indexOfSelectedItem"));
}

void nui_combo_set_selected(nui_ctl *c, int64_t index) {
  msg1(c->native, nui_sel("selectItemAtIndex:"), index);
}

void nui_combo_clear(nui_ctl *c) { msg0(c->native, nui_sel("removeAllItems")); }

nui_ctl *nui_radio_new(void) {
  int64_t sv = nui_stack(1, 4.0);
  msg1(sv, nui_sel("setAlignment:"), 1); // NSLayoutAttributeLeft
  return nui_ctl_new(NUI_RADIO, sv);
}

void nui_radio_add(nui_ctl *r, const char *text) {
  int64_t b =
      msg3(nui_cls("NSButton"), nui_sel("radioButtonWithTitle:target:action:"),
           nui_str(text), nui_target, nui_sel("clicked:"));
  msg1(r->native, nui_sel("addArrangedSubview:"), b);
  nui_ctl *k = nui_ctl_new(NUI_BUTTON, b);
  nui_on_click(k, nui_radio_clicked, r);
  nui_kid_add(r, k);
}

int64_t nui_radio_selected(nui_ctl *r) {
  int64_t i = 0;
  nui_ctl *k = r->kids;
  while (k) {
    if (msg0(k->native, nui_sel("state")) & 1)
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
  int64_t tf = msg1(nui_cls("NSTextField"), nui_sel("textFieldWithString:"),
                    nui_str("0"));
  int64_t st = nui_new("NSStepper");
  double fmin = min, fmax = max;
  nui_set_f(st, "setMinValue:", fmin);
  nui_set_f(st, "setMaxValue:", fmax);
  msg1(st, nui_sel("setTarget:"), nui_target);
  msg1(st, nui_sel("setAction:"), nui_sel("clicked:"));
  int64_t sv = nui_stack(0, 8.0);
  msg1(sv, nui_sel("addArrangedSubview:"), tf);
  msg1(sv, nui_sel("addArrangedSubview:"), st);
  nui_pin(tf, "widthAnchor", 60);
  nui_ctl *c = nui_ctl_new(NUI_SPIN, sv);
  c->col = st; // stepper holds the value
  c->row = tf; // field mirrors it
  return c;
}

int64_t nui_spin_value(nui_ctl *s) {
  int64_t v = msg0(s->col, nui_sel("integerValue"));
  char t[32];
  snprintf(t, sizeof t, "%" PRId64, v);
  msg1(s->row, nui_sel("setStringValue:"), nui_str(t));

  return v;
}

void nui_spin_set_value(nui_ctl *s, int64_t value) {
  msg1(s->col, nui_sel("setIntegerValue:"), value);
  nui_spin_value(s); // refresh the mirrored field
}

static void nui_cocoa_set_text_view(int64_t tv, const char *text) {
  msg1(msg0(tv, nui_sel("textStorage")), nui_sel("setAttributedString:"),
       nui_new_with("NSAttributedString", "initWithString:", nui_str(text)));
}

nui_ctl *nui_multiline_new(const char *text) {
  int64_t tv = nui_new("NSTextView");
  nui_cocoa_set_text_view(tv, text);
  nui_pin(tv, "heightAnchor", 80);
  nui_pin(tv, "widthAnchor", 240);
  return nui_ctl_new(NUI_MULTILINE, tv);
}

void nui_multiline_set_text(nui_ctl *m, const char *text) {
  nui_cocoa_set_text_view(m->native, text);
  msg1(m->native, nui_sel("scrollToEndOfDocument:"), 0);
}

char *nui_multiline_text(nui_ctl *m) {
  int64_t s = msg0(m->native, nui_sel("string"));
  const char *u = (const char *)msg0(s, nui_sel("UTF8String"));
  return nui_copy(u);
}

void nui_multiline_set_editable(nui_ctl *m, bool on) {
  msg1(m->native, nui_sel("setEditable:"), on);
}

nui_ctl *nui_password_new(const char *text) {
  int64_t e = nui_new("NSSecureTextField");
  msg1(e, nui_sel("setStringValue:"), nui_str(text));
  msg1(e, nui_sel("setDelegate:"), nui_target);
  msg1(e, nui_sel("setTarget:"), nui_target);
  msg1(e, nui_sel("setAction:"), nui_sel("submitted:"));
  nui_pin(e, "widthAnchor", 200);
  return nui_ctl_new(NUI_ENTRY, e);
}

nui_ctl *nui_group_new(const char *title) {
  int64_t b = nui_new("NSBox");
  msg1(b, nui_sel("setTitle:"), nui_str(title));
  return nui_ctl_new(NUI_GROUP, b);
}

void nui_group_set_child(nui_ctl *g, nui_ctl *child) {
  msg1(g->native, nui_sel("setContentView:"), child->native);
}

nui_ctl *nui_tab_new(void) {
  int64_t tv = nui_new("NSTabView");
  return nui_ctl_new(NUI_TAB, tv);
}

void nui_tab_add(nui_ctl *t, const char *label, nui_ctl *child) {
  int64_t it = nui_new_with("NSTabViewItem", "initWithIdentifier:", 0);
  msg1(it, nui_sel("setLabel:"), nui_str(label));
  msg1(it, nui_sel("setView:"), child->native);
  msg1(t->native, nui_sel("addTabViewItem:"), it);
}

int64_t nui_tab_selected(nui_ctl *t) {
  Word item = msg0(t->native, nui_sel("selectedTabViewItem"));
  return item ? msg1(t->native, nui_sel("indexOfTabViewItem:"), item) : -1;
}
void nui_tab_set_selected(nui_ctl *t, int64_t index) {
  if (index >= 0 && index < msg0(t->native, nui_sel("numberOfTabViewItems")))
    msg1(t->native, nui_sel("selectTabViewItemAtIndex:"), index);
}

void nui_focus(nui_ctl *c) {
  if (c->kind == NUI_RADIO) {
    int64_t i = nui_radio_selected(c);
    c = nui_kid_at(c, i < 0 ? 0 : i);
    if (!c)
      return;
  }
  Word view = c->native;
  if (c->kind == NUI_TABLE || c->kind == NUI_TREE || c->kind == NUI_SPIN)
    view = c->col;
  if (view && msg1(view, nui_sel("isKindOfClass:"), nui_cls("NSView")))
    msg1(msg0(view, nui_sel("window")), nui_sel("makeFirstResponder:"), view);
}

void nui_enable(nui_ctl *c, bool on) {
  msg1(c->native, nui_sel("setEnabled:"), on);
}

void nui_set_visible(nui_ctl *c, bool on) {
  msg1(c->native, nui_sel("setHidden:"), !on);
}

void nui_expand(nui_ctl *c, bool on) {
  // Low hugging priority lets the stack view stretch the control.
  double priority = 250.0;
  if (on)
    priority = 1.0;
  SEND(Word, float, Word)(c->native,
                          nui_sel("setContentHuggingPriority:forOrientation:"),
                          priority, 0);
  SEND(Word, float, Word)(c->native,
                          nui_sel("setContentHuggingPriority:forOrientation:"),
                          priority, 1);
}

static void nui_cocoa_schedule(double secs, nui_callback *fn, void *data,
                               int64_t repeats) {
  int64_t box = msg1(nui_cls("NSValue"), nui_sel("valueWithPointer:"),
                     (Word)nui_timer_ctl(fn, data, 0));
  SEND(Word, double, Word, Word, Word, Word)(
      nui_cls("NSTimer"),
      nui_sel(
          "scheduledTimerWithTimeInterval:target:selector:userInfo:repeats:"),
      secs, nui_timer_tgt, nui_sel("tick:"), box, repeats);
}

void nui_timer(int64_t ms, nui_callback *fn, void *data) {
  double secs = ms;
  nui_cocoa_schedule(secs / 1000.0, fn, data, 1);
}

void nui_queue_main(nui_callback *fn, void *data) {
  nui_cocoa_schedule(0.0, fn, data,
                     0); // repeats:0 fires once, self-invalidates
}

nui_ctl *nui_toolbar_new(void) {
  return nui_ctl_new(NUI_TOOLBAR, nui_stack(0, 8.0));
}

void nui_tool_add(nui_ctl *tb, const char *label, nui_callback *fn,
                  void *data) {
  nui_ctl *c = nui_button_new(label);
  nui_on_click(c, fn, data);
  msg1(tb->native, nui_sel("addArrangedSubview:"), c->native);
}

nui_ctl *nui_statusbar_new(const char *text) {
  nui_ctl *c = nui_label_new(text);
  c->kind = NUI_STATUS;
  return c;
}

void nui_status_set(nui_ctl *sb, const char *text) {
  msg1(sb->native, nui_sel("setStringValue:"), nui_str(text));
}

nui_ctl *nui_split_new(bool vertical) {
  int64_t sv = nui_new("NSSplitView");
  msg1(sv, nui_sel("setVertical:"),
       !vertical); // NSSplitView vertical = side-by-side
  msg1(sv, nui_sel("setDividerStyle:"), 2);
  nui_pin(sv, "heightAnchor", 300);
  return nui_ctl_new(NUI_SPLIT, sv);
}

void nui_split_add(nui_ctl *sp, nui_ctl *child) {
  msg1(sp->native, nui_sel("addSubview:"), child->native);
}

nui_ctl *nui_scroll_new(nui_ctl *child) {
  return nui_ctl_new(NUI_SCROLL, nui_scroll_view(child->native));
}

nui_ctl *nui_table_new(nui_cell_callback *cellfn, void *data) {
  int64_t tv = nui_new("NSTableView");
  msg1(tv, nui_sel("setDataSource:"), nui_tbl_src);
  msg1(tv, nui_sel("setDelegate:"), nui_tbl_src);
  msg1(tv, nui_sel("setUsesAlternatingRowBackgroundColors:"), 1);
  int64_t scroll = nui_scroll_view(tv);
  nui_pin(scroll, "heightAnchor", 200);
  nui_pin(scroll, "widthAnchor", 360);
  nui_ctl *c = nui_ctl_new(NUI_TABLE, scroll);
  c->col = tv;
  c->cellfn = cellfn;
  c->celldata = data;
  return c;
}

void nui_table_column(nui_ctl *t, const char *title) {
  char ident[32];
  snprintf(ident, sizeof ident, "%d", t->w);
  int64_t col =
      nui_new_with("NSTableColumn", "initWithIdentifier:", nui_str(ident));
  msg1(msg0(col, nui_sel("headerCell")), nui_sel("setStringValue:"),
       nui_str(title));
  nui_set_f(col, "setWidth:", 120.0);
  msg1(t->col, nui_sel("addTableColumn:"), col);
  t->w++;
}

void nui_table_set_rows(nui_ctl *t, int64_t nrows) {
  t->row = nrows;
  msg0(t->col, nui_sel("reloadData"));
}

int64_t nui_table_selected(nui_ctl *t) {
  return msg0(t->col, nui_sel("selectedRow"));
}

nui_ctl *nui_tree_new(void) {
  int64_t ov = nui_new("NSOutlineView");
  int64_t col =
      nui_new_with("NSTableColumn", "initWithIdentifier:", nui_str("t"));
  nui_set_f(col, "setWidth:", 320.0);
  msg1(ov, nui_sel("addTableColumn:"), col);
  msg1(ov, nui_sel("setOutlineTableColumn:"), col);
  msg1(ov, nui_sel("setDataSource:"), nui_tree_src);
  msg1(ov, nui_sel("setDelegate:"), nui_tree_src);
  msg1(ov, nui_sel("setHeaderView:"), 0);
  int64_t scroll = nui_scroll_view(ov);
  nui_pin(scroll, "heightAnchor", 220);
  nui_pin(scroll, "widthAnchor", 340);
  nui_ctl *c = nui_ctl_new(NUI_TREE, scroll);
  c->col = ov;
  return c;
}

nui_ctl *nui_tree_add(nui_ctl *t, nui_ctl *parent, const char *label) {
  nui_ctl *n = nui_ctl_new(NUI_TREENODE, 0);
  n->celldata = nui_copy(label);
  n->native = msg1(nui_cls("NSValue"), nui_sel("valueWithPointer:"), (Word)n);
  if (parent)
    nui_kid_add(parent, n);
  else
    nui_kid_add(t, n);
  msg0(t->col, nui_sel("reloadData"));
  return n;
}

nui_ctl *nui_tree_selected(nui_ctl *t) {
  int64_t row = msg0(t->col, nui_sel("selectedRow"));
  if (row < 0)
    return NULL;
  int64_t item = msg1(t->col, nui_sel("itemAtRow:"), row);
  if (!item)
    return NULL;
  return nui_unbox(item);
}

void nui_box_add(nui_ctl *box, nui_ctl *c) {
  msg1(box->native, nui_sel("addArrangedSubview:"), c->native);
}

void nui_window_set_child(nui_ctl *w, nui_ctl *c) {
  msg1(w->native, nui_sel("setContentView:"), c->native);
  double fw = w->w, fh = w->h;
  SEND(Word, CGSize)(w->native, nui_sel("setContentSize:"), CGSizeMake(fw, fh));
  msg0(w->native, nui_sel("center"));
}

void nui_show(nui_ctl *w) {
  msg1(w->native, nui_sel("makeKeyAndOrderFront:"), 0);
  // the arranged content view has a fitting size; re-assert ours
  double fw = w->w, fh = w->h;
  SEND(Word, CGSize)(w->native, nui_sel("setContentSize:"), CGSizeMake(fw, fh));
  msg0(w->native, nui_sel("center"));
  msg1(nui_app, nui_sel("activateIgnoringOtherApps:"), 1);
}

void nui_window_close(nui_ctl *w) { msg0(w->native, nui_sel("close")); }

void nui_main(void) { msg0(nui_app, nui_sel("run")); }

#endif
