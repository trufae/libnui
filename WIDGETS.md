# libnui widget and portability audit

The [public header](src/nui.h) declares 93 functions, including 26
`nui_*_new` constructors. Menu items, submenus, toolbar actions, tab pages,
columns and tree nodes have separate builders. There are also five dialog
operations. The public calls cover the original aholyc `lib/ui/ui.hc`
surface after renaming. That is a useful starting point for a port.

The biggest obstacle to a portable app is updating an existing screen.
A document editor can open a file but cannot offer native Save As or veto a close while
changes are unsaved. A searchable table can display results but cannot
select a matching row through the API.

This is a source review of the public interface and six implementations.
A missing operation below means app code cannot request it through libnui.
A toolkit may still provide it interactively, for example native text undo.
The proposals are recommendations, not existing calls or delivery commitments.

## What apps can do today

Each row names one constructor suffix. For example, `checkbox` means
`nui_checkbox_new`. Actions in the last column are missing across the
public API. Backend-specific limitations follow the inventory.

| Constructor | Available today | Missing properties and actions |
| --- | --- | --- |
| `window` | Initial title and size, set child, show, close | Change title, query and set size, min/max size, modal owner, resize event, close veto, fullscreen |
| `box` | Choose orientation, append children | Spacing, padding, alignment, wrapping, insertion, removal, reorder |
| `grid` | Add a child at a row and column | Spans, gaps, track sizing, weights, move or remove cells |
| `group` | Initial title, set child | Retitle, collapse, expand/collapse event |
| `tab` | Append a labeled page, query and select page | Portable change event, rename, close, reorder, lazy loading |
| `split` | Choose orientation and add panes | Read or set divider, pane minimums, collapse, resize event |
| `scroll` | Wrap a child | Scroll to offset, item or end, query viewport, scrollbar policy, scroll event |
| `label` | Set and replace text | Read text, wrap, ellipsize, align, select/copy, associate with an input |
| `button` | Set and replace caption, click | Icon, shortcut, default/cancel role, accessible description |
| `entry` | Read/write text, change and submit callbacks | Placeholder, read-only, input hints, validation, selection, caret, undo and redo |
| `password` | Entry text operations with masking | Reveal toggle, input policy, consistent editing and submission |
| `multiline` | Read/write entire text, toggle editing | Append/replace a range, wrap policy, caret and selection, scroll to line, reliable change events |
| `checkbox` | Initial caption, read/write state | Mixed state, change caption |
| `radio` | Add choices, read, set or clear selection | Change/remove choices, disable one item |
| `combo` | Add, clear, read and set selection | Insert/remove one item, query item text/count, stable IDs, editable or filtered choices |
| `slider` | Set initial bounds, read/write a clamped integer value | Update bounds, step, ticks, orientation, drag-end event |
| `spin` | Set initial bounds, read/write integer value | Change limits, step, precision, units, validation |
| `progress` | Set percentage | Indeterminate mode, retrieve value, status text, paused or error state |
| `separator` | Create divider | Orientation and spacing |
| `menu` | Add items, callbacks and submenus | Shortcuts, separators, checkable actions, update text/state, remove items, explicit window owner |
| `popup_menu` | Create and attach a context menu | Open at pointer or anchor, prepare on demand, report dismissal |
| `toolbar` | Append labeled actions | Return a tool handle, icon, toggle, grouping, overflow, share action state with menus |
| `statusbar` | Set and update text | Multiple fields, transient messages, embedded progress and actions |
| `table` | Text callback, titled columns, row count, selection query | Select/clear/scroll to row, stable IDs, sorting, widths, editing, multi-select, incremental refresh |
| `tree` | Add labeled nodes, query selected node | Select, expand/collapse, rename, remove, move, lazy children and stable IDs |
| `canvas` | Draw callback, redraw, RGB color, filled rectangles, lines, pointer state | Text measurement/drawing, images, strokes, paths, alpha, transforms, clipping, scale and resize events |

**Dialogs.** Message, warning, text prompt, open one file and choose a color
are available. Missing operations include confirmation with distinct cancel
and reject results, Save As, folder selection, filters, multiple files,
explicit parent windows and asynchronous completion.

**Shared state.** Controls can be enabled, shown/hidden and marked for
expansion. `nui_focus` requests keyboard focus after showing a window.
There are no matching state getters, focus traversal
API, accessible name/description, tooltip, minimum/preferred size, per-axis
growth, appearance preference or scale query. Native controls may already
supply defaults. A portable app cannot consistently override or inspect them.

**System integration.** There is no portable clipboard read/write, file
drop, system icon lookup, open-URL action, desktop notification, keyboard
shortcut registry or localization API. Agree on UTF-8 for text and paths,
logical units for layout, and conventions for right-to-left text and
keyboard mnemonics. Keep integer indices separate from stable item IDs.

**Events and lifetime.** [nui.h](src/nui.h) aliases `nui_on_change` to
`nui_on_click`. [nui.c](src/nui.c) stores one callback and data pointer
for both. Registering the second replaces the first. Submit and mouse have
separate slots. There is no general key, modifier, wheel, focus, selection,
activation, drag/drop, resize or close-request API. Timers return no
cancellation handle. The registry retains controls for the process lifetime.
There is no public destruction or child-detach contract. `nui_queue_main`
has no documented cross-thread guarantee.

## What changes by backend

| Area | Cocoa | GTK4 | Win32 | term | libvtk | SDL |
| --- | --- | --- | --- | --- | --- | --- |
| Layout | Stack views, grid appends in creation order | Boxes and explicit grid coordinates | Top-level column and special-case rows, box orientation ignored | Page flow and cell coordinates | Native boxes, grid built from sorted rows without empty tracks | Weighted rows, columns and equal-height grid tracks |
| Split and scroll | Split and scroll views | Paned and scrolled windows | Fixed side-by-side panes, scroll returns its child | Boxes, page follows focus | Boxes, no independent viewport | Fixed boxes, page follows focus |
| Tabs and groups | Native | Native | Native tab switching, limited child layout | Choice cycles pages, group heading | Choice dialog switches pages, labeled box | Segmented tabs, titled panels |
| Editing | Native fields and text views | Native entries and text views | ANSI edit controls | Cell editor, three visible multiline rows | Native entries, one per line, masked button for passwords | ASCII bitmap display, masked passwords and on-screen keyboard |
| Table | Native table with data source | Grid of labels, selection always returns -1 | List view populated per cell | Up to five visible data rows | Button per row, joined cell text | Five visible data rows, on-demand cells |
| Tree | Outline view | Tree view, expands on insertion | Tree view | Indented rows | Indented buttons | Indented selectable rows |
| Window and commands | App menu and window views | Window actions, latest window for dialogs | Latest window used for child creation and timers | One active page, command list | Native VTK windows, menus and dialogs | One page, controller menus and modal prompts |
| Pointer events | Canvas | Canvas, primary press/release | Canvas | Focusable controls, limited buttons, no motion reporting | Per-control hook during mounting, canvas coordinates scaled | Control-relative mouse events and slider drags |

### Source findings that affect portability

- **Callbacks can disappear.** [Cocoa](src/cocoa.c), [GTK4](src/gtk4.c)
  and [Win32](src/win32.c) register canvas drawing through the click slot.
  Registering a click handler can overwrite drawing. The two terminal
  implementations use a separate draw slot. Cocoa and
  GTK multiline constructors do not wire text changes to libnui callbacks.
- **Win32 needs a recursive layout pass.** In [nui_layout](src/win32.c),
  the top container's children drive placement. A direct leaf child has
  no children to lay out. A grid with no cells can divide by zero. The
  same row field holds a grid coordinate and the expansion flag. Group
  and tab children are stored but do not get a general layout pass.
  The ANSI string APIs also prevent reliable arbitrary UTF-8 round trips.
- **Expansion has different meanings.** Cocoa changes content hugging on
  both axes. GTK sets vertical expansion only for selected control kinds.
  Win32 distributes spare height to expanded multiline controls.
  [term](src/terminal.inc) weights horizontal children. [libvtk](src/libvtk.c)
  forwards expansion to VTK. A form cannot request a growing editor with
  a fixed-height button row consistently.
- **Selection and activation need separate events.** GTK's
  `nui_table_selected` unconditionally returns -1. Win32 forwards item
  changes. The terminal list controls use row choices. An app cannot
  distinguish a selection change from opening a row across all five.
- **Native VTK is limited by the C bindings.** The adapter uses VTK controls
  and reserves canvases for user drawing. Rebuilding a window to hide or
  add a child can reset focus and placement. Examine `../vtk/include/vtk.h`
  separately from `../vtk/lib/core.v`. The latter defines a richer set of
  controls than the C header exports.
- **Test coverage is uneven.** [Core](tests/core.c) checks callback routing,
  [smoke](tests/smoke.c) checks common values and timers, [libvtk](tests/libvtk.c)
  drives native controls, and [terminal interaction](tests/term.py) checks
  editing and resize. None constitutes a five-platform behavioral test for
  focus, event order, disabled controls, accessibility or dynamic layout.

## Where native support can be misleading

| Workflow | What works | What still blocks it |
| --- | --- | --- |
| Reset preferences | Set checkbox, slider, radio, tab, text, spin and combo values | No way to batch changes without triggering application logic. |
| Save an edited document | Open a file and retrieve all text | No dirty-state event across every backend, Save As, confirm-discard, or close veto. |
| Browse filtered results | Populate a table or tree | No reusable list selection, programmatic selection, scroll-to-result, or portable activation event. |
| Cancel a background operation | Update a progress percentage and schedule callbacks | No indeterminate mode, timer cancellation, lifetime notification or cross-thread dispatch contract. |
| Navigate with a keyboard or screen reader | Native widgets may provide built-in behavior | No portable label association, error announcement, action shortcut or focus restoration after rebuilding. |

## Which widgets to add

| Priority | Missing capability | User task | Native implementation direction |
| --- | --- | --- | --- |
| First | List or list view, search field and filterable picker | Browse and select results in large collections | Reuse a selection model for lists, tables and trees. Offer a search entry with clear and cancel actions. |
| First | Image, icon and icon button | Recognize actions, preview content | Prefer system symbols with text alternatives, plus an image source API and sizing policy. |
| First | Switch, toggle button and busy indicator | Change a setting and show pending work | Share state with checkboxes and progress. Respect native keyboard and accessibility behavior. |
| First | Confirmation, Save As and folder picker | Complete document workflows | Use platform dialogs with an explicit owner and cancel result. |
| Next | Sidebar, navigation stack, disclosure section and wrapping flow | Adapt a settings or detail view to available width | Compose native containers first. Preserve selection and back navigation. |
| Next | Date/time picker, link and selectable rich text | Edit typed values and read help | Use locale-aware native controls and text services. |
| Next | Popover, inline validation, banner and notification | Explain errors and nonblocking status | Anchor feedback to a control or window and expose it to assistive technology. |
| Optional | Markdown, chart, embedded terminal and advanced editor | Specialist content | Gate by capability. Avoid making a renderer or terminal emulator a core dependency. |

The neighboring V toolkit already has V-level switch, spinner, toolbutton,
flow, Markdown, date picker, chart and terminal controls. Its C header
already exposes focus, clipboard, notifications, confirmation, save dialogs,
menu separators and timer cancellation. Those are different work items.
The former need additional V exports for native use. The latter need a
libnui contract and backend wiring. A VTK toolbutton also differs from the
existing portable toolbar action, which returns no handle.

## Recommended sequence

1. **Finish form updates.** [Control tests](tests/controls.c) now cover
   quiet checkbox, slider, radio and tab updates and button captions.
   Standardize event delivery for the older text, combo and spin setters
   and test loading an entire form without recursive callbacks.
2. **Make existing controls dependable.** Separate draw, change, click,
   selection and activation. Fix the Win32 layout and Unicode paths, GTK
   table selection and multiline event gaps. Test a long localized
   form at two widths with keyboard-only navigation.
3. **Support real app lifetimes.** Define ownership, removal, disposal,
   cancellable timers, UI-thread scheduling, close veto and parented
   dialogs. Test closing a window with pending callbacks and unsaved edits.
4. **Build the first new widgets on native foundations.** Prioritize
   searchable lists and accessible actions. Expose semantic roles, system
   colors, spacing and text alternatives. Keep native controls responsible
   for focus, input methods, scaling, themes and accessibility. Provide a
   keyboard-accessible fallback for terminals and a way to query unsupported
   features. Verify with a screen reader, large text, dark mode and a
   narrow terminal before claiming parity.
