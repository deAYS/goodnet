# Theming

Widgets draw in the window's **palette**, light by default.

```iyi
import github.com/tuntii/kilim/kilim/theme::{DARK, LIGHT}

win.palette = DARK    # and LIGHT back
```

Everything repaints in the new colours, and on Windows and macOS the title bar
turns dark too.

<!-- shot: overview | The same window in the palette that matches this page: switch your system to light or dark to see the other -->

## Following the system

`win.system_dark?` says whether the system is set to dark mode, and
`win.on_system_dark` when that changes. kilim does not switch by itself:

```iyi
win.palette = win.system_dark? ? DARK : LIGHT
win.on_system_dark { |dark| win.palette = dark ? DARK : LIGHT }
```

On Linux the answer is the desktop's `color-scheme`, which GNOME, KDE and others
give through xdg-desktop-portal. Without a portal it is `false`. The first
question waits for the portal, half a second at most; an answer that comes later
reaches `on_system_dark`.

## The palette

A `Palette` (in `kilim/canvas`) names each colour by its role:

| Colour | Used for |
|---|---|
| `bg`, `fg`, `muted` | Window background, text, secondary text (detail lines, placeholders). |
| `border` | Field and control borders. |
| `accent`, `on_accent` | The checked box, primary marks, and what is drawn on them. |
| `button_bg`, `button_hover`, `button_pressed` | Buttons in their three states. |
| `focus_ring` | The ring around the focused widget. |
| `scrollbar` | The scrollbar thumb. |
| `popup_bg` | Dropdown lists, menus and dialogs. |
| `row_selected`, `row_hover` | A list's selected row and the row under the pointer. |
| `selection` | Selected text. |
| `scrim` | The dimming behind a modal. |

`Palette.new(dark, bg, fg, muted, border, accent, on_accent, button_bg,
button_hover, button_pressed, focus_ring, scrollbar, popup_bg, row_selected,
selection, scrim, row_hover, radius)` makes your own; `dark` says whether the
title bar should be dark, `row_hover` may be left out (it is then halfway
between `bg` and `row_selected`) and so may `radius` (6). `Palette.light` and
`Palette.dark` are the built-in ones, also as `LIGHT` and `DARK` in
`kilim/theme`.

## Shape and colour

A palette also says how round corners are: `radius`, 6 by default. Buttons,
fields, dropdowns, menus, panels and dialogs use it; a slider's thumb, a toggle
and a progress bar are fully round unless it is 0.

```iyi
win.palette = LIGHT.with_radius(0)    # square corners everywhere
win.palette = DARK.with_radius(10)    # softer ones
```

Colours come from `Kilim.hex("#2563eb")` (also `"#rrggbbaa"`), `Kilim.rgb(37,
99, 235)` (and an alpha) or `Color.new` with `UInt8` channels. `a.mix(b, t)`
is the colour `t` of the way from `a` to `b`, which is how a primary button
darkens under the pointer.

```iyi
brand = Kilim.hex("#0f766e")
pressed = brand.mix(Kilim.rgb(0, 0, 0), 0.2_f32)
```

## Stylesheets

The palette sets the colours every widget shares. To restyle particular
widgets (a pill-shaped primary button, a tinted card, a bigger title) give
the window a stylesheet: CSS-like rules with classes, ids, `:hover` and
variables that follow the palette. See [Styling with stylesheets](styling.md).

```crystal
win.stylesheet = Kilim.css(<<-STYLE)
  button.primary
    radius pill
    padding 0 18
  STYLE
```

## Colours in your own widgets

A widget of your own draws with `c.palette.fg`, `c.palette.bg` and the rest
rather than fixed colours, so it follows the window's palette. A `Label` given
its own colour keeps it. The old constants (`FG`, `BG`, ...) in `kilim/theme`
are the light palette's colours.

Metrics (padding, control height, scrollbar width) are constants in
`kilim/theme` for now; moving them into the theme and per-widget styles are on
the [roadmap](../ROADMAP.md).
