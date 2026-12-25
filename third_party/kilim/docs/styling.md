# Styling with stylesheets

A **stylesheet** restyles kilim's widgets the way CSS restyles a web page: you
write rules in your code, give them to the window, and every widget they match
draws in the new look. Nothing is loaded from disk and there is no web view:
the sheet is parsed once into plain values, and each widget's style is worked
out only when something it depends on changes.

<!-- shot: styled | A small form restyled with a stylesheet: a bold title, a pill-shaped indigo button, an indigo focus ring and a tinted card -->

```crystal
import github.com/tuntii/kilim
import github.com/tuntii/kilim/kilim/widget::{Widget}

APP_STYLE = <<-STYLE
  brand = #4f46e5
  on-brand = white
  brand-soft = #eef2ff
  radius = 10

  @dark
    brand = #a5b4fc
    on-brand = #1e1b4b
    brand-soft = #1e1b4b

  column#page
    padding 24
    gap 14

  label.title
    font-size 22
    font-weight bold

  panel.card
    padding 18
    gap 10
    radius 14
    background brand-soft
    border-color transparent
    shadow 0 2 10 #0f172a22

  button
    radius pill
    padding 0 18
    height 34

  button.primary
    background brand
    color on-brand
    border-color brand
    transition background 120ms
    :hover
      background brand darker 15%

  textbox
    radius 8
    height 34
    :focus
      border 2 brand

  toggle
    accent-color brand
    ::track
      width 40
      height 22
    ::knob
      shadow 0 1 2 #0003
  STYLE

def main : Int32
  card = Kilim.panel([
    Kilim.label("Shared notes", bold: true),
    Kilim.toggle("Let members edit", checked: true),
    Kilim.toggle("Email me a weekly summary"),
    Kilim.label("3 of 10 seats used", style: "color brand"),
  ] of Widget, classes: "card", sizing: Kilim.fill)
  page = Kilim.column([
    Kilim.label("Workspace", classes: "title"),
    Kilim.label("Invite people and choose how they work together.", muted: true),
    Kilim.row([Kilim.textbox("name@example.com"), Kilim.button("Invite", primary: true)] of Widget, spacing: 8),
    card,
  ] of Widget, id: "page")
  win = Kilim.window("Workspace", 440, 340, page)
  win.stylesheet = Kilim.css(APP_STYLE)
  win.run
  0
end

exit main
```

Your sheet goes over kilim's own default one: a rule of yours beats a default
rule of the same weight, and everything you leave out keeps the default look.
`win.stylesheet = nil` goes back to the default alone.

## Rules

A rule is a selector on its own line with its declarations indented under it,
one per line: the property, then its value.

```
button.primary
  background brand
  color white
  :hover
    background brand darker 15%

#sidebar
  label
    color muted
```

- The `:` after a property and a `;` at the end are optional; `;` also puts
  two declarations on one line: `gap 2; radius 4`.
- An indented line with lines indented under it is a nested selector. One
  that starts with `:` adds a state to the rule above (`:hover` under
  `button.primary` is `button.primary:hover`), one that starts with `>` is a
  direct child, anything else is inside it (`label` under `#sidebar` is
  `#sidebar label`). A line starting with `.`, `#`, `*` or `:` is always a
  selector.
- Several selectors can share a block: `button, dropdown`.
- A state line must be indented under its rule: `:hover` at the start of a
  line is a rule of its own, for every widget under the pointer.
- Indent with spaces or with tabs, not both in one sheet; the lines of one
  block line up.
- Comments are `// to the end of the line` or `/* ... */`.

### The CSS form

The same rules can be written as CSS, and both forms mix in one sheet:

```css
button.primary:hover { background: var(--accent-hover); color: white; }
button, dropdown { radius: 4; }
```

In braces the `:` is required and declarations end with `;`. A rule in
braces can also sit inside an indented block (`label { color: muted }` under
`#sidebar`).

### Selectors

| Selector | Matches |
|---|---|
| `button` | a widget of that type (see the table below) |
| `.primary` | a widget with that class |
| `#sidebar` | the widget with that id |
| `*` | every widget |
| `:hover`, `:active`, `:focus`, `:checked`, `:disabled`, `:invalid` | a widget under the pointer, pressed, focused, a checked checkbox or toggle, a [disabled](widgets.md#disabled-widgets) widget, or a [number](widgets.md#number-field) or [colour field](widgets.md#colour-field) with a text it does not take |
| `column#sidebar button` | a button anywhere inside `#sidebar` |
| `row > button` | a button that is a direct child of a row |

Parts combine: `button.primary#save:hover:focus`.

`:hover` and `:active` are on the widget under the pointer only, and `:focus`
on the focused widget only, not on the containers around them: with the
pointer on a button inside a row, `row:hover` does not match (the button is
hovered, not the row). In a context menu the arrow keys move `:hover` too. A
dropdown's open list is inside the dropdown for selectors, so
`#toolbar dropdown-option` reaches its rows, and a context menu is inside the
widget it belongs to: `#tasks menu-item`.

`:disabled` is on a disabled widget and on everything inside a disabled
container. Such a widget is never `:hover`, `:active` or `:focus`.

### Which rule wins

The rule with more ids wins, then the one with more classes and states, then
the one with more types; on a tie your sheet beats the default one, and a
later rule beats an earlier one. A widget's own `style:` beats every rule.
There is no `!important`.

The default sheet styles states with their own rules (`button:hover`,
`button:active`, ...). A rule like `button { background: ... }` in your sheet
changes the resting colour but not those: restyle `:hover` and `:active` too
if you change a button's background.

A disabled button is grey by such a rule too. One with a class that sets its
colours keeps them, so say how it looks disabled; fading it is enough:

```
button.danger
  background #dc2626
  color white
  :disabled
    opacity 0.5
```

## Ids, classes and inline styles

Every builder takes `id:`, `classes:` (separated by spaces) and `style:`:

```crystal
save = Kilim.button("Save", primary: true, id: "save", classes: "wide")
note = Kilim.label("Saved", style: "color #16a34a; font-weight bold")
```

On any widget, `w.id = "name"`, `w.add_class("x")`, `w.remove_class("x")`,
`w.toggle_class("x")` and `w.style = "..."` change them later, and the widget
restyles on the next frame. `Kilim.button(primary: true)` is the class
`primary`; `Kilim.label(muted: true)` is the class `muted`.

A colour, font, padding or spacing given to a builder directly
(`label(color:)`, `label(size:, bold:)`, `column(padding:, spacing:)`,
`panel(background:, border:, radius:)`) beats the stylesheet for that widget.

## Properties

| Property | Takes | Inherited |
|---|---|---|
| `background` (`background-color`) | a colour, or a `linear-gradient(...)` | no |
| `color` | a colour | yes |
| `border-color` | 1, 2 or 4 colours, as `padding` | no |
| `accent-color` | a colour | yes |
| `muted-color` | a colour | yes |
| `radius` (`border-radius`) | 1, 2 or 4 numbers: all corners, or top-left top-right bottom-right bottom-left | no |
| `padding` | 1, 2 or 4 numbers, as in CSS | no |
| `gap` | a number | no |
| `font-size` | a number | yes |
| `font-weight` | `normal`, `bold` or a number (600 and up is bold) | yes |
| `height` | a number | no |
| `min-width` | a number | no |
| `width` | a number (a part's width; see Parts) | no |
| `border-width` | 1, 2 or 4 numbers, as `padding` (0: no outline) | no |
| `border` | a width and a colour, in either order: `border 2 #ddd` | no |
| `shadow` (`box-shadow`) | `x y blur [spread] colour`, or `none` | no |
| `transition` | a duration, or a list of `property duration`; or `none` | no |
| `letter-spacing` | a number, -50 to 100 (extra space after each character) | yes |
| `line-height` | a number, 0 to 500 (the distance between lines; 0 is the font's own) | yes |
| `text-align` | `left`, `center` or `right` (a `label` only) | yes |
| `opacity` | a number from 0 to 1 (the widget with all it holds) | no |
| `cursor` | `default`, `pointer`, `text`, `crosshair`, `move`, `not-allowed`, `ew-resize` or `ns-resize` | yes |

Numbers are logical units (`12` and `12px` are the same). An inherited property
set on a container reaches every widget inside it that does not set its own:
`color #334155` under `#sidebar` recolours all the text in the sidebar.

### Text spacing, alignment and the cursor

```
label.title
  letter-spacing 2
  line-height 24
  text-align center

button
  cursor pointer
```

- `letter-spacing 2` adds two units after each character; `line-height 24` sets the
  distance between wrapped lines (`0` keeps the font's own).
- `text-align` moves each wrapped line of a `label` by its ink, so a trailing space
  does not push it off centre.
- `cursor` is the pointer's shape over a widget. `textbox` and `text-area` already ask
  for `text`; the pointer takes the cursor of the widget under it.

These do not reach everything: a text box, a text area and a list row draw in the
default font, so `letter-spacing` and `line-height` skip them (like `font-size`), and
text fields and list rows are not aligned. Letter spacing is drawn one character at a
time, so there is no kerning across characters and joined scripts such as Arabic come apart.

### Uneven boxes and opacity

```
panel.sheet
  radius 16 16 0 0

row.toolbar
  border-width 0 0 1 0
  border-color #e2e8f0

panel.note
  border-color #6d28d9
  border-width 0 0 0 4

panel.tab
  border-color #6d28d9 #e2e8f0 transparent #e2e8f0

button.off
  opacity 0.5
  transition opacity 150ms

slider::track
  opacity 0.6
```

- Two values are top and bottom, then left and right, for `border-width` and
  `border-color`; for `radius` they are the two opposite corners, as in CSS.
- The background, the gradient, the shadow, the outline and an `image` follow uneven
  corners. Sides of two colours meet on the corner's diagonal. A one-pixel focus ring
  (a toggle's, a tab's, a list row's) has one colour, the first that shows. A `radius:`
  given in code rounds every corner alike.
- `opacity` fades a widget with everything inside it as one picture: a button on a faded
  card does not show the card through it. A faded widget in a faded one fades twice. At 0
  it is not drawn but keeps its place and takes input; to take it out, remove it.
- On a part it fades that part alone (`slider::track` leaves the thumb on it whole; a
  list row or a tab fades with its text). `transition` eases a widget's opacity; a part's
  switches at once. A dropdown's open list and a context menu are not inside their
  widget and have their own.
- An `opacity` below 1 draws its widget on a layer first. One on a card or a dialog costs
  little; for a hundred small things a translucent colour is cheaper.

### Borders, shadows and transitions

```
panel.card
  border 2 #e2e8f0
  shadow 0 4 16 #0f172a22

button
  transition background 150ms, color 150ms
  :hover
    background brand darker 10%
```

- `border-width 1` is kilim's usual hairline, one pixel at any density; other
  widths are in logical units, so `border 2` is four pixels on a 2x screen.
  `border-width 0` drops the outline.
- `shadow x y blur [spread] colour` draws one soft shadow under the widget,
  moved by `x` and `y`, grown by `spread` and faded out over `blur` units
  (at most 200). Every backend draws it the same way, from up to 12 translucent
  layers; the colour's alpha is how dark its middle is. `none` removes one a
  wider rule set. Inset and multiple shadows are not supported.
- `transition 150ms` (or `all 150ms`) eases every colour a state or class
  change touches, and the opacity; `transition background 0.2s, opacity 100ms` names them.
  Durations are `ms` or `s` and appear only here. Only `background`, `color`,
  `border-color`, `accent-color` and `opacity` move, with an ease-out curve; sizes and
  spacing change at once. A new palette or stylesheet never animates, nor does a
  widget that moves to another parent, a dialog or popup shown again, or a
  widget outside the window. While a
  transition runs the window draws about 60 frames a second, and none once it
  ends. `win.ui.animations = false` makes every change instant (for tests, or
  for people who ask for less motion).
- Text inside a widget that inherits its colour takes the new colour at once;
  give the inner widget its own `transition` and colour rule to ease it too.

### Gradients

<!-- shot: paint | A card with an indigo-to-black gradient, a cover with round corners and a slider filled cyan to pink -->

```
panel.hero
  background linear-gradient(180deg, brand, #0b0b10 70%)

slider::fill
  background linear-gradient(90deg, #2563eb, #7c3aed, #db2777)
```

- `linear-gradient(<angle>deg, colour [pos%], colour [pos%], ...)` takes 2 to 8
  colours. Any colour value works in it: variables, palette colours,
  `brand darker 20%`, `mix()`, `rgb()`.
- The angle is as in CSS. `180deg` (the default when it is left out) runs top to
  bottom, `90deg` left to right, `0deg` bottom to top.
- A colour without a position is spread out as in CSS. The first is at 0 %, the
  last at 100 %, and the ones between sit evenly between their placed
  neighbours.
- Only `background` takes a gradient. It goes wherever the widget would fill its
  background, its parts included (`slider::fill`, `progress-bar::fill`,
  `toggle::track`, a list's rows). It follows the widget's `radius`.
- A plain colour in a later or more specific rule replaces a gradient, and the
  other way round.
- A gradient does not animate: a state that changes it switches at once, while
  `transition` still eases plain colours.
- A gradient is drawn into an image once per size, at the screen's pixels, and
  kept. Very large areas (over about four million pixels) are drawn smaller
  and stretched.

### What each widget reads

| Type | Reads |
|---|---|
| `button` | background, color, border-color, radius, padding (left and right), height, font |
| `checkbox` | `::box`: background, border-color, border-width, radius; `::mark`: accent-color; text: color, font; height |
| `toggle` | `::track`: background (off), accent-color (on), radius (up to a pill); focus ring: border-color; text: color, font; height |
| `radio-group` | `::option`: background, border-color, border-width; `::dot`: accent-color; text: color, font; row height |
| `slider` | `::track`: background; `::fill`: accent-color; `::thumb`: border-color, border-width, radius; height |
| `progress-bar` | `::track`: background, border-color, border-width, radius; `::fill`: accent-color |
| `dropdown` | as a button; its open list `dropdown-list`: background, border-color, radius; each row `dropdown-option`: background (under the pointer or the keys), color, accent-color (the chosen one), radius, padding, height |
| `menu` | background, border-color, radius, padding, min-width; each row `menu-item`: background (under the pointer or the keys), color, font, radius, padding, gap, height; the line `menu-separator`: border-color, border-width, padding (left and right), height |
| `label` | color, font |
| `textbox`, `text-area` | background, color, border-color, radius, padding, muted-color (the placeholder), min-width, height |
| `number` | as a textbox, but muted-color is its arrows' |
| `color-field` | as a textbox; its open picker `color-picker`: background, border-color, radius, padding, gap |
| `list-view` | color, muted-color (`::header` and details), accent-color (the drop line), padding (inside each `::row`) |
| `markdown` | color, font, muted-color (quotes, bullets and numbers), accent-color (links and ticks), gap (between blocks; a quarter of it between the items of a list), padding, min-width, background, border-color (also the focus ring), radius |
| `tabs` | color (the `::tab` chosen), muted-color (the others), accent-color (the `::indicator`) |
| `split-divider` | background, min-width (how wide the line's place is), cursor |
| `form` | padding, gap (between the rows, and between a label and its field); its labels are `label`s inside it |
| `row`, `column` | padding, gap, and background, border-color, radius if you give them a colour |
| `panel` | padding, gap, background, border-color, radius |
| `dialog` | padding, gap, background, border-color, radius |
| `scroll` | its `scrollbar` part (see Parts) |
| `image` | nothing yet: it can be matched (`image` inside a `row`, ...) |

Every widget that reads border-color also reads border-width (a toggle's focus
ring stays a hairline). `button`, `dropdown`, `dropdown-list`, `menu`,
`textbox`, `number`, `color-field`, `color-picker`, `text-area`, `panel` and `dialog` draw a shadow; `row` and `column`
only when they have a background. A context menu has the font of the widget it
belongs to, but the window's colours.

A widget of your own has the type its `style_type` returns (`""` by default:
only `*`, classes and ids reach it) and reads its resolved values from
`style` (`style.background`, `style.padding.l`, `style.font`, ...). Name your
types when you parse the sheet: `Kilim.css(text, ["meter"])`; an unknown type
is an error otherwise, so a typo does not go unnoticed.

## Parts

The pieces of a widget, its slider thumb, toggle knob, list rows, scroll thumb,
are reached the way CSS reaches pseudo-elements: `widget::part`.

```
slider
  ::thumb
    width 20
    height 20
    radius pill
    background brand
    shadow 0 1 3 #0003
    :hover
      background brand darker 10%
    :active
      background brand darker 20%

list-view::row:selected { background: brand-soft; color: brand; }
toggle::knob { shadow: 0 1 2 #0003; }
```

| Widget | Parts |
|---|---|
| `slider` | `track`, `fill` (the part before the thumb), `thumb` |
| `toggle` | `track` (`:checked` when on), `knob` |
| `checkbox` | `box`, `mark` (the tick: `color`) |
| `radio-group` | `option` (each circle), `dot` (inside the checked one) |
| `progress-bar` | `track`, `fill` |
| `tabs` | `tab` (each title), `indicator` (under the selected one), `divider` (under them all) |
| `list-view` | `row`, `header` |
| `scroll`, `text-area`, `dropdown-list`, `menu` | `scrollbar` (the thumb; `:active` while dragged); a list's is its `scroll`'s |
| `textbox`, `text-area` | `selection`, `caret` (`background`, and `width` for a bar) |
| `number` | `selection`, `caret`, `arrow` (each of the two: `color`, `background`, `radius`; `width: 0` hides them), `mark` (beside a text it does not take: `background`, and `color` for the sign in it) |
| `color-field` | `selection`, `caret`, `mark` (as a number field's), `swatch` (`width`, `height`, `radius`, `border-color`) |
| `color-picker` | `plane` (`width`, `height`, `radius`), `bar` (the hue's, and the one for transparency: `height`, `radius`), `thumb` (`width`, `border-color`, `border-width`) |
| `dropdown` | `arrow` (`color`) |
| `split-divider` | `line`, `grip` (`width`, `height`, `background`, `radius`); the pointer catches the whole divider, its `min-width` |
| `menu-item` | `mark` (the tick: `color`), `shortcut` (`color`, font, and padding on its left) |
| `markdown` | `h1`, `h2`, `h3` (also for the levels below; `color`, font, and padding above), `code` (`color`, font, `background`, `radius`; padding of a block), `link` (`color`, `cursor`, and `border-color` on `:focus`; `:hover`), `quote` (its bar: `background`, `width`; its text: `color`, and padding on its left), `marker` (bullets and numbers: `color`, font, `width` of their column), `box` (a task's: as a checkbox's, `color` for the tick), `rule` (`background`, `height`), `selection` (`background`) |

A part reads `background`, `color`, `border-color`, `border-width`, `radius`, `opacity`,
`shadow`, and `width` and `height`. Sizes are in units; a size or radius a part
does not set is worked out as before (a toggle's knob from its track, a radio's
dot from its circle), so making a track bigger makes what sits in it bigger. A
part inherits text colour, font and accent from its widget.

**States.** States written before `::` are the widget's (`slider:hover::thumb`);
after it they are the part's (`list-view::row:hover`). For a slider thumb or a
toggle knob the two are the same. A list row and a tab have their own `:hover`,
`:selected` and `:focus` (the selected one, while the widget has focus); a radio
option has `:hover`, `:active`, `:checked` and `:focus`; a number field's arrow
`:hover`, `:active` and, at that end of the range, `:disabled`; the chosen
`dropdown-option` is `:selected`. The rows, tabs and options of a disabled
widget are `:disabled`. `list-view:focus::row` is every row while the
list has focus. A state may change colours, outlines, corners and shadows, never
sizes or padding: a list does not measure its rows again when the pointer moves.

kilim's own sheet colours some parts by state (a slider thumb on `:hover` and
`:active`, a toggle track when `:checked`), and those rules are more specific than
a plain `slider::thumb`: when you set a part's colour, set its states too, as the
example does.

**Older sheets.** A widget's own properties still paint the parts they painted
before (`toggle { accent-color: red }` colours the track when on), because kilim's
default sheet binds each part to them with `widget(<property>)`, the value of that
property on the part's widget. You can use it too:
`slider::fill { background: widget(accent-color) darker 10%; }`. It reads a colour
or a single number (not padding, font-weight, border, shadow or transition), and only
in a part's rule, never in a widget's rule or a variable. The numbers include
`widget(letter-spacing)` and `widget(line-height)`. A part rule beats it. A list row's padding is the list's own `padding` unless `list-view::row` sets one.
A widget's colour transition (`transition: background 150ms`) eases the parts its
properties paint as well. A widget of your own built on a kilim widget, with a
`style_type` of its own, keeps that widget's parts and kilim's rules for them.

## Colours and values

Colours are `#rgb`, `#rgba`, `#rrggbb`, `#rrggbbaa`, `rgb(r, g, b)`,
`rgba(r, g, b, a)` (a from 0 to 1), `white`, `black` and `transparent`.

- A name is a variable: `brand` reads the variable `brand`. The CSS spelling
  `var(--brand)` works too, and `var(--brand, #000)` gives a fallback.
- `darker 15%` and `lighter 15%` after a colour move it towards black or
  white, and chain: `brand lighter 30% darker 5%`.
- `mix(a, b, t)` is the colour `t` of the way from `a` to `b`, with `t` a
  fraction or a percentage: `mix(accent, white, 85%)`.
- `calc()` does `+ - * /` and brackets; `min()` and `max()` take any number
  of values: `radius calc(radius * 2)`.

A percentage goes only after `darker`/`lighter` or in `mix()`, so `gap 50%`
is an error rather than half a unit. `black`, `white`, `transparent`,
`normal`, `bold`, `darker` and `lighter` are words, not variables.

A variable that neither the palette, the default sheet nor your sheet defines
is an error when the sheet is parsed (a typo like `acent` is caught), unless
`var()` gives a fallback. A value that cannot be worked out when it is applied
(a colour variable where a number belongs, a division by zero) leaves the
property as it was. Numbers are clamped to ±100 000, and one value chains at
most 1000 terms.

## Variables and the palette

A line `name = value` at the top of the sheet sets a variable, used anywhere
in the sheet, before or after it:

```
brand = #0f766e
space = 10

column
  gap space
```

(In the CSS form: `:root { --brand: #0f766e; }` and `var(--brand)`.)

The window's palette is there as variables too, and follows a palette change:
`bg`, `fg`, `muted`, `border`, `accent`, `on-accent`, `button-bg`,
`button-hover`, `button-pressed`, `focus-ring`, `scrollbar`, `popup-bg`,
`row-selected`, `row-hover`, `selection`, `scrim` and `radius`. The default
sheet adds `pill`, `half-radius`, `accent-hover`, `accent-pressed`,
`disabled`, `disabled-bg` and `disabled-border` (the text, fill and outline of
disabled widgets), and `invalid`, the red of a text that is not taken.
`radius = 6` in your sheet rounds every widget that uses it.

### Light and dark

Rules and variables indented under `@light` or `@dark` (or in
`@dark { ... }`) apply only in that palette, so one sheet covers both:

```
@dark
  brand = #2dd4bf
  label.hint
    color #94a3b8
```

## Mistakes

`Kilim.css` and `w.style =` treat a mistake in a sheet as a mistake in the
program: they print where it is and exit.

```
kilim: stylesheet line 3, col 3: unknown property 'colour'
```

To check a sheet that comes from elsewhere (a user's theme), parse it
yourself: `Kilim::Css::Stylesheet.parse(text)` returns the sheet or a
`StyleError` with `line`, `col` and `message`, and never stops the program.

## Not yet

Stylesheets set colours, gradients, corners, spacing, sizes, fonts, text spacing and
alignment, outlines, shadows, opacity, transitions, widget parts and the
pointer's cursor. Layout (positions, flex) and transitions on parts are not in them yet.
