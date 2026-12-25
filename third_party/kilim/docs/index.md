# kilim

kilim is a retained-mode GUI library for [iyi](https://iyi.dev). It draws its
own widgets on the operating system's own graphics: Win32 + Direct2D on
Windows, AppKit + CoreGraphics on macOS and Xlib + Cairo on Linux. An app looks
the same everywhere and ships as one small binary.

![The same settings screen in the light and the dark palette: tabs, a slider, toggles, a radio group, a list and a progress bar on cards with soft shadows](../assets/readme/showcase.png)

```iyi
import github.com/tuntii/kilim
import github.com/tuntii/kilim/kilim/widget::{Widget}

def main : Int32
  count = Kilim.label("0")
  n = 0
  inc = Kilim.button("Increment", -> { n += 1; count.text = n.to_s; nil })
  root = Kilim.column([count, inc] of Widget, padding: 12, spacing: 8)
  Kilim.window("Counter", 240, 120, root).run
  0
end

exit main
```

You build a tree of widgets once and change them directly
(`label.text = "..."`, `list.rows = rows`). kilim lays out and repaints only
what changed, and an idle window uses no CPU.

The screen above is kilim's own widgets under one stylesheet; its dark half is the
same sheet with a few variables changed:

```css
brand = #6d28d9
@dark
  brand = #a78bfa

slider
  ::thumb
    width 22
    height 22
    background white
    border 2 brand
    shadow 0 2 6 #0004

list-view::row:selected { background: brand lighter 85%; color: brand darker 30%; }
button.primary { transition: background 140ms; shadow: 0 4 12 #6d28d94d; }
```

![A pointer moves over three buttons whose colours ease in, drags a slider's thumb, switches a toggle on and runs down a list whose rows light up under it](../assets/readme/motion.gif)

## What you get

- **Widgets**: labels (wrapping, sizes, bold), buttons, checkboxes, text
  fields, multi-line text areas, Markdown text, lists with drag and drop, dropdowns, sliders,
  progress bars, toggles, radio groups, tabs, panels, images, context menus,
  modal dialogs and scrolling. See [Widgets](widgets.md).
- **Stylesheets**: CSS-like rules by type, class, id and state, down to a widget's
  parts, with variables, gradients, shadows, uneven corners and borders, opacity
  and transitions. See [Styling](styling.md).
- **Text that works**: selection, word moves, undo and redo, copy and paste,
  Turkish and other non-ASCII text in kilim's own typeface or yours, inline IME on
  macOS. See [Text and fonts](text.md).
- **App plumbing**: timers, window shortcuts, the system's file dialogs, a typed
  inbox for results from background threads, hidden windows for tray apps. See
  [Windows, timers and threads](windows.md).
- **Light and dark** palettes, and the system's dark mode setting. See
  [Theming](theming.md).
- **Speed**: a 10 000-row list draws only the rows in view, and a frame paints
  only what differs from the last one. See
  [the numbers](platforms.md#what-kilim-does-to-stay-fast).
- **Native on three platforms**, tested in CI on Windows, Linux (x86-64 and
  arm64) and macOS (arm64 and Intel). See
  [Platforms and performance](platforms.md).

## Where to start

1. [Quick start](quick-start.md): from nothing to a window in four steps.
2. [Tutorial](tutorial.md): a notes app with a list, search, an editor and a
   file, built step by step.
3. [Layout](layout.md): rows, columns, sizing and scrolling, the one idea
   everything else builds on.
4. [Widgets](widgets.md): every builder and what it does.
5. [API reference](api/index.html): every public module, type and method,
   generated from the source.

kilim is at **v0.x**: the API can still change between minor releases. The
[roadmap](../ROADMAP.md) lists what has shipped and what comes before 1.0, and the
[changelog](../CHANGELOG.md) what each release changed. It is used by a real app,
[loser](https://github.com/Tuntii/loser), a task tracker with GitHub sync and
an MCP server.
