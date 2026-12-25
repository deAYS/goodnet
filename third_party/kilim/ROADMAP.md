# kilim roadmap

kilim's goal is to be **the** GUI library for iyi: everything a desktop app
needs, with widgets drawn by kilim itself, the same look on every platform,
and a small declarative API in the spirit of V's `ui`.

It was planned in November 2026 as **one release and about ten pull requests a
month**, ending with **v1.0.0** in November 2027. Releases ran ahead of that
plan, so this file keeps what is done and what is left apart.

The plan is driven by a real app: [**loser**](https://github.com/Tuntii/loser)
(planned as pano), a desktop project tracker with GitHub
sync and an MCP server, built with kilim in its own repository. What
loser needs and kilim lacks comes first.

## Where we are (v0.18, December 2026)

Releases ran ahead of the plan: by December 2026 kilim had shipped most of
what was planned up to July 2027. What shipped, release by release, is under
[Done](#done); what is left is under [Still to do](#still-to-do).

- Widget tree with row/column layout, focus and Tab order, scrolling, live
  resize. Widgets: label (wrapping, font size and weight), button, checkbox,
  toggle, radio group, slider, progress bar, tabs, panel, text field and
  multi-line text area (selection, word moves, undo/redo), selectable list
  (hover, drag and drop between lists), dropdown, image view, context menu,
  confirmation dialog. Any of them, or a whole form, can be disabled.
- Stylesheets: CSS-like rules with states, variables and widget parts; gradients,
  shadows, uneven corners and borders, opacity and transitions.
- Kilim Sans, a typeface of its own, or one the app chooses; vector paths;
  see-through windows on Windows.
- Timers, window shortcuts, the system's file and folder dialogs, a typed inbox
  for results from background threads, windows that open hidden (`show: false`,
  `show`/`hide`), and `on_close`, which can keep a window open.
- Light and dark palettes; PNG and JPEG images on every backend.
- **Native backends everywhere**: Windows (Win32 + Direct2D + DirectWrite,
  DXGI swap chain), macOS (AppKit + CoreGraphics + CoreText, inline IME) and
  Linux (Xlib + Cairo + FreeType + HarfBuzz).
- Partial layout and redraw: only changed subtrees are laid out, and only the
  area that looks different is drawn and presented.
- CI on all five platforms: Windows x86-64, Linux x86-64 and arm64, macOS
  arm64 and x86-64 (the last two cross-compiled, as iyi has no compiler
  there). Unit tests, smoke tests, a self-driving to-do app with screenshots,
  and benchmarks.
- Performance numbers are in
  [Platforms and performance](docs/platforms.md#what-kilim-does-to-stay-fast).

## What 1.0 contains

| Area | At 1.0 |
|---|---|
| Layout | row, column, grid, stack, scroll (both axes), split pane, tabs; alignment, min/max sizes |
| Input | button, checkbox, radio group, toggle switch, slider, number field, text field, password field, multi-line text area, dropdown, date picker, colour picker |
| Display | label (wrapping), image, progress bar, spinner, tooltip, toast |
| Data | virtual list, table with resizable and sortable columns, tree view |
| App | menu bar, context menus, toolbar, status bar, modal and file dialogs, multiple windows, keyboard shortcuts, file drop, cursors, timers and animation, a custom-drawing widget |
| Text | selection, undo/redo, inline IME, Turkish, emoji and CJK; font sizes and weights, styled text, a Markdown view |
| Look | light, dark and high-contrast themes, following the system; rounded corners; CSS-like stylesheets with per-widget styles |
| Platforms | Windows, Linux and macOS on x86-64 and arm64; native backends on Windows, Linux (X11) and macOS |
| Quality | screen-reader support on Windows and macOS, packaging guides, API reference, tutorial, examples gallery |

## Decisions

- **Native backends only.** Windows (Win32), macOS (AppKit) and Linux (X11) each
  have one backend, written against the system's own libraries: one code path to
  test on each platform, and nothing to install or ship beside the app.
- **Five platforms:** Windows x86-64, Linux x86-64, Linux arm64, macOS arm64
  and macOS x86-64.
- **Everything runs in CI**, on every platform, including the benchmarks; a pull
  request that makes kilim slower turns red.
- **Performance comes before new features**, so the first two months are
  fixes and speed.

## How releases work

- **About one minor release a month** (fixes ship as patches in between), then
  v1.0.0 in November 2027. Version numbers follow from what ships, so the plan
  below names months and themes, not versions.
- semantic-release runs after every merge to `master` whose CI passes (since
  v0.6.1; before that it ran by hand once a month). Before 1.0, `feat` and
  breaking changes make a minor release and `fix` or `perf` a patch; `docs`,
  `ci`, `test`, `chore`, `refactor` and `bench` release nothing.
- Commit messages stay Conventional Commits, and pull requests are merged
  with a merge commit.
- Each release appends its notes to `CHANGELOG.md` and bumps the version the
  quick start (`docs/quick-start.md`) pins, in a `chore(release)` commit.

## Done

What has shipped, newest first. The [CHANGELOG](CHANGELOG.md) (from v0.6.1)
and the [GitHub releases](https://github.com/Tuntii/kilim/releases) have the
details.

| Release | Date | What it brought |
|---|---|---|
| v0.18.0 | Dec 2026 | Context menus; the system's file and folder dialogs; disabled widgets and forms; a graphics driver reset no longer closes the app on Windows. |
| v0.17.0 | Dec 2026 | `on_close` can keep a window open; an emoji or an accented letter is one character to the keys; long confirmation messages wrap. |
| v0.16.0 | Dec 2026 | The scrollbar drags; a radius for each corner, a width and a colour for each border, `opacity` on widgets, parts and in transitions. |
| v0.15.0 | Dec 2026 | **Kilim Sans**, kilim's own typeface, and `Kilim.face =` for another; each change is painted on its own. |
| v0.14.0 | Dec 2026 | Letter spacing, line height, text alignment and the pointer's cursor in stylesheets. |
| v0.13.0 | Dec 2026 | Vector paths, filled and stroked, anti-aliased on every backend. |
| v0.12.0 | Dec 2026 | Gradients, rounded and blurred images, see-through windows on Windows. |
| v0.11.0 | Dec 2026 | Widget parts in stylesheets (`slider::thumb`, `list-view::row`). |
| v0.10.0 | Dec 2026 | Border widths, soft shadows and colour transitions; anonymous error reports while developing. |
| v0.9.0 | Dec 2026 | **Stylesheets**: CSS-like rules with selectors, states, variables, `@light`/`@dark`, classes, ids and inline styles, in an indented easy form or plain CSS; kilim's own look is a default sheet. |
| v0.8.0 | Dec 2026 | Font sizes and weights in `Canvas` on every backend (synthetic bold); `Image.from_jpeg`, a baseline JPEG decoder in iyi; the list marks the row under the pointer (`Widget#pointer_move`, `Palette#row_hover`). |
| v0.7.0 | Dec 2026 | Images: `Canvas#draw_image` on every backend, `ImageView`, `ImageCache`; light and dark palettes (`win.palette =`), `system_dark?`. |
| v0.6.1 | Dec 2026 | macOS x86-64 passes `CGRect` the x86-64 way. Since this release, every green merge to `master` releases on its own. |
| v0.6.0 | Dec 2026 | Windows that open hidden (`show: false`, `show`/`hide`), a Win32 message hook, `-Dkilim_warp`; Linux arm64 and macOS x86-64 run the whole suite in CI. |
| v0.5.0 | Dec 2026 | **Native X11 backend** on Linux (Xlib + Cairo + FreeType + HarfBuzz), Xft.dpi and live DPI changes. |
| v0.4.1 | Dec 2026 | Partial layout (clean subtrees are skipped), dirty rectangles: each frame is recorded, diffed and only the damage is drawn; Win32 on a D3D11 + flip-model DXGI swap chain; lazy text-area wrapping. |
| v0.4.0 | Dec 2026 | **Native macOS backend** (AppKit + CoreGraphics + CoreText, `NSTextInputClient` inline IME); drag and drop (a `Ui` drag session, list sources and targets, reordering, auto-scroll). |
| v0.3.0 | Nov 2026 | Undo/redo in text fields, label wrapping, double-click and word-wise caret moves, caret API (`caret`, `select_all`, `selected_text`), text area rewraps only what changed, layout before hit-testing, CI upkeep, `--release` docs. |
| v0.2.1 | Nov 2026 | iyi 0.21.0. |
| v0.2.0 | Nov 2026 | What a real app needs: timers, the typed inbox, window shortcuts, `ListView`, text selection, `TextArea`, dropdown and the overlay layer, modal confirmation dialog. |
| v0.1.x | Nov 2026 | First release; semantic-release; layout and draw caching; **native Windows backend** (Win32 + Direct2D + DirectWrite, embedded Noto Sans, IME window at the caret). |

## Still to do

The plan for 2027, about ten pull requests and one minor release a month,
ending with v1.0.0 in November 2027. Only what has not shipped is listed; a
month whose items run out early starts the next one.

### January 2027: performance gaps and CI

1. ci: benchmarks from all five platforms in one summary.
2. test: invalidation and dirty-rectangle tests for every widget.
3. docs: a performance guide for app authors.
4. docs: a platform support table.

### February 2027: text input complete

1. feat(win32): inline IME composition (the text being composed is drawn in
   the field).
2. feat(x11): inline IME composition (macOS has it).
3. feat: a password field.
4. feat: maximum length and read-only text fields.
5. feat: find in a text area (next and previous match).
6. feat: Tab and indentation in the text area.
7. feat: a monospace font option for text fields and areas.
8. test: text editing on every backend, including Turkish, emoji and CJK.
9. docs: a text-input guide.

### March 2027: rich text

1. feat: styled text spans (bold, italic, colour, monospace).
2. feat: a rich label that wraps styled spans.
3. feat: links in rich text (click, hover cursor, keyboard).
4. feat: selection and copy in rich text.
5. feat: an italic Kilim Sans next to the regular and the bold.
6. perf: cache laid-out rich text.
7. test: rich text on every backend.
8. example: a Markdown viewer.

### April 2027: layout and theming

1. feat: cross-axis alignment (start, centre, end, stretch).
2. feat: minimum and maximum sizes.
3. feat: a grid container.
4. feat: a stack container (children on top of each other).
5. feat: follow the system's light or dark setting by itself (today an app
   asks `system_dark?` and sets `on_system_dark`).
6. docs: a theming guide.

### May 2027: widgets

1. feat: spinner.
2. feat: tooltip and toast notifications.
3. example: a widget gallery.

### June 2027: lists and data

1. feat: a virtual list benchmarked at 100,000 rows (rows out of view are
   already skipped when drawing).
2. feat: multiple selection in lists (keyboard included).
3. feat: a table with columns.
4. feat: resizable and sortable columns.
5. feat: tree view.
6. feat: horizontal and two-axis scrolling, smooth trackpad scrolling.
7. example: a file-browser style app.

### July 2027: pickers

1. feat: date picker.

### August 2027: app features

1. feat: menu bar (native on Windows and macOS), and menus inside menus.
2. feat: toolbar and status bar.
3. feat: multiple windows per process.
4. feat: dropping files onto a window.
5. feat: window options (minimum size, icon, title changes).
6. feat: mouse cursors (I-beam over text, hand over links).
7. feat: an animation frame callback.
8. feat: a custom-drawing widget (an app draws on a `Canvas` itself).

### September 2027: accessibility

1. docs: accessibility design (roles, names, focus, actions).
2. feat(win32): UI Automation for basic widgets.
3. feat(win32): UI Automation for text fields.
4. feat(macos): NSAccessibility for basic widgets.
5. feat: a high-contrast theme, and a keyboard-only pass over every widget.

### October 2027: packaging

1. feat(win32): app icon and manifest in a single exe.
2. docs: packaging on Windows.
3. docs: `.app` bundles on macOS (arm64, x86-64, universal).
4. docs: AppImage on Linux (x86-64, arm64).
5. ci: build the example apps as packages.

### November 2027: v1.0.0, stable API

1. refactor!: API review and the last breaking renames.
2. feat: short names from a single import, if iyi allows it by then.
3. docs: a tutorial from an empty folder to a packaged app (the API reference
   is generated on [kilim.tuntii.com](https://kilim.tuntii.com)).
4. example: an examples gallery (five apps).
5. chore: move to the newest iyi release (a deliberate, tested upgrade).
6. test: fuzz text input and layout with random trees.
7. ci: every platform and benchmark gate required for a release.
8. docs: a migration guide from 0.x and the 1.0 compatibility promise.
9. release: v1.0.0.

## Every month

- **Manual checks on real machines**, before the release: Turkish and AltGr
  typing, a real IME, mouse wheel and natural scrolling, drag-resize, idle CPU,
  125-150 % scaling, moving between displays.
- **Housekeeping**: the project board, issues, and the
  [packs.iyi.dev](https://packs.iyi.dev/github.com/tuntii/kilim) listing.

## After 1.0

- A Wayland backend for Linux.
- X11 follow-ups: clipboard text that survives the app exiting (a
  CLIPBOARD_MANAGER handoff), INCR transfers for large clipboard data,
  per-monitor RandR scale, and pixel conversion for displays that are not
  24/32-bit TrueColor (the X11 backend exits on them today).
- An optional "rebuild the tree from state" layer on top of the retained
  widgets.
- Mobile and web.

## CI matrix

| Platform | Runner | iyi | Backend |
|---|---|---|---|
| Windows x86-64 | `windows-latest` | native | Win32 + Direct2D |
| Linux x86-64 | `ubuntu-24.04` + Xvfb | native | X11 |
| Linux arm64 | `ubuntu-24.04-arm` + Xvfb | cross-compiled on `ubuntu-24.04`, linked on the runner | X11 |
| macOS arm64 | `macos-15` | native | AppKit |
| macOS x86-64 | `macos-15-intel` | cross-compiled on `macos-15`, linked on the runner | AppKit |

Each native row runs `iyi test`, the smoke test, the to-do selftest with a
screenshot, and the benchmarks; the two cross-compiled rows run the tests, the
smoke test and the to-do selftest. iyi 0.22.0 publishes compiler binaries only
for Windows x86-64, Linux x86-64 and macOS arm64, and has no `group`/`spawn` on
x86-64 macOS, so the Intel row skips the threaded inbox checks.
