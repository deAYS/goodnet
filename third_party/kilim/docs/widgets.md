# Widgets

`import github.com/tuntii/kilim` gives you these builders under `Kilim`. Each
returns the widget, so you can keep it and change it later.

<!-- shot: overview | Label, textbox, dropdown, checkbox and buttons together -->

| Builder | What it is |
|---|---|
| `window(title, width, height, child, show:)` | The app window; `.run` starts the event loop. See [Windows, timers and threads](windows.md). |
| `column(children, padding:, spacing:, sizing:)` | Lays its children out top to bottom. See [Layout](layout.md). |
| `row(children, padding:, spacing:, sizing:)` | Lays its children out left to right. |
| `panel(children, padding:, spacing:, background:, border:, radius:, sizing:)` | A column on a card: background, border, round corners. |
| `label(text, wrap:, size:, bold:, color:, muted:)` | Text. |
| `button(text, on_click:, primary:, sizing:)` | A clickable button; `primary` fills it with the accent. |
| `checkbox(text, checked:, on_change:, sizing:)` | A checkbox with a label. |
| `toggle(text, checked:, on_change:, sizing:)` | An on/off switch. |
| `radio_group(options, selected:, on_change:, sizing:)` | One of a few options, all in view. |
| `textbox(placeholder, on_change:, on_submit:, sizing:)` | A single-line text field. |
| `number(value, min:, max:, step:, decimals:, on_change:, sizing:)` | A number, typed or stepped, kept in its range. |
| `color(value, alpha:, on_change:, sizing:)` | A colour, typed or picked. |
| `text_area(placeholder, on_change:, sizing:)` | A multi-line text field that wraps and scrolls. |
| `dropdown(options, selected:, on_change:, sizing:)` | A choice from a list that opens as an overlay. |
| `menu(&rows)` | The menu a right click on a widget opens. |
| `menu_item(text, on_click:, shortcut:, checked:)`, `menu_separator` | A row of a menu, and a line between two rows. |
| `slider(min, max, value:, step:, on_change:, sizing:)` | A value in a range, dragged or set with the keys. |
| `progress_bar(value, sizing:)` | How much of something is done, 0 to 1. |
| `list_view(on_select:, sizing:)` | A selectable list of one- or two-line rows. |
| `markdown(text, on_link:, sizing:)` | A Markdown text to read, select and copy. |
| `scroll(child, sizing:)` | A vertically scrolling viewport. |
| `form(labels, fields, padding:, spacing:, sizing:)` | Labels in one column, their fields in the next. See [Forms](layout.md#forms). |
| `split(first, second, at:, min_first:, min_second:, on_change:, sizing:)` | Two panes and a line between them that the user moves. |
| `tabs(titles, pages, selected:, on_change:, sizing:)` | Pages behind a row of tabs, one shown at a time. |
| `image(img, size:)` | An image, scaled to fit. See [Images](images.md). |
| `confirm(ui, title, message, ok_text, cancel_text, &on_ok)` | A modal confirmation dialog. |

Every builder but `window`, `menu`, `menu_separator` and `confirm` also takes
`id:`, `classes:` and `style:`, for [stylesheets](styling.md):
`Kilim.button("Save", classes: "wide", style: "radius: 999")`. Those of the
widgets that take input also have `disabled:`: see
[Disabled widgets](#disabled-widgets).

## Label

```iyi
title = Kilim.label("Inbox", size: 22, bold: true)
note = Kilim.label("A long paragraph that wraps to the width it is given.", wrap: true)
title.text = "Inbox (3)"
```

`text =` changes the text. With `wrap: true` it breaks at spaces (and `"\n"`)
to fit its width and grows to as many lines as that takes; give it its width
(a column, or `fill` in a row). `size` and `bold` set its font, and `font =`
changes it later: see [Text and fonts](text.md#fonts).

```iyi
hint = Kilim.label("Saved two minutes ago", muted: true)
brand = Kilim.label("kilim", bold: true, color: Kilim.hex("#0f766e"))
```

`muted: true` draws it in the palette's secondary colour, for captions and
hints; `color:` gives it a colour of its own, which it keeps in every palette.

## Button

```iyi
save = Kilim.button("Save", -> { save_file; nil })
```

Space and Enter click it when it has focus. The block runs on the UI thread
and may change any widget.

```iyi
send = Kilim.button("Send", -> { send_mail; nil }, primary: true)
```

A primary button is filled with the palette's accent and written in
`on_accent`: give it to the one action a screen leads to. `primary =` changes
it later.

## Toggle and radio group

```iyi
wifi = Kilim.toggle("Wi-Fi", checked: true, on_change: ->(on : Bool) { set_wifi(on); nil })
size = Kilim.radio_group(["Small", "Medium", "Large"], selected: 1,
  on_change: ->(i : Int32) { set_size(i); nil })
wifi.checked = false   # neither calls on_change
size.selected = 2
```

A toggle is a checkbox drawn as a switch: a click or Space flips it, and it has
the same `checked` and `on_change`. A radio group is one widget for the whole
column and takes the focus as one: Up and Down (or Left and Right) move the
choice, Home and End go to the ends. `selected: -1` starts with none chosen.

<!-- shot: choices | Toggles, a radio group and a primary button -->

## Checkbox

```iyi
done = Kilim.checkbox("Water the plants", on_change: ->(on : Bool) { mark(on); nil })
done.checked = true   # does not call on_change
```

A checked item is drawn struck through. Space toggles it; a held key does not
toggle it again and again.

## Textbox and text area

```iyi
search = Kilim.textbox("Search...", on_change: ->(s : String) { filter(s); nil },
  on_submit: ->(s : String) { open_first(s); nil })
notes = Kilim.text_area("Notes")
```

A textbox is one line; Enter calls `on_submit`. A text area wraps words,
scrolls on its own and takes Enter as a new line. Both have selection, copy and
paste, undo and redo, and a caret API for code: see [Text and fonts](text.md).

## Number field

```iyi
size = Kilim.number(12, min: 6, max: 72, step: 0.5,
  on_change: ->(v : Float64) { settings.font_size = v; nil })
size.value = 13   # does not call on_change
```

The value changes, and `on_change` runs, when the user is done: on Enter, on
leaving the field and at each step, not while typing. A press elsewhere and a
window shortcut (Ctrl+S) count what is typed before they do anything else. In a
dialog, Enter is also its OK.

| | Does |
|---|---|
| Up, Down, the two arrows | One step; held, they repeat and get faster. |
| Page Up, Page Down | Ten steps. |
| The wheel | A step a notch, only while the field has the focus and the pointer was moved onto it: scrolling a page never changes a number that passes under the pointer. |
| Escape | Takes back what was typed; the next one is the dialog's. |

`0,5` and `0.5` are both read; the field writes a point. It takes as many
decimals as `step`, `min` and `max` have (none for `step: 1`), or `decimals:`.
Nothing is guessed: in a field for whole numbers `1.000`, a thousand to some
readers, is refused rather than read as 1. `min` and `max` may be left out.

A text the field does not take is marked while it is typed, with a red outline
and an exclamation mark. On Enter or on leaving, the old value comes back and a
note says why: "100 is more than 72. 12 stays." A screen reader says it too:
Narrator, NVDA or JAWS on Windows, VoiceOver on macOS, Orca on Linux. For
another language, give the field your words:

```iyi
size.explain = ->(why : Kilim::NumberField::Problem, typed : String) do
  why.too_high? ? "#{typed} çok büyük, en çok 72" : "#{typed} olmadı"
end
```

<!-- shot: number | A number field, one with a text it does not take, and the note that says why -->

## Colour field

```iyi
heart = Kilim.color("#e5484d", on_change: ->(c : Kilim::Canvas::Color) { settings.heart = c; nil })
heart.value = Kilim.hex("#30a46c")   # does not call on_change
shade = Kilim.color("#00000080", alpha: true)
```

The user types a colour or picks one: a press on the swatch at the field's end, or
Down, opens the picker. The focus stays in the field, so typing goes on while it is
open. The value changes, and `on_change` runs, at each move in the picker, on Enter
and on leaving the field, not while typing.

| Keys while the picker is open | |
|---|---|
| Left, Right | Less and more colour. |
| Up, Down | Brighter and darker. |
| Page Up, Page Down | The hue. |
| Shift with Page Up, Page Down | More and less solid, with `alpha: true`. |
| Shift with an arrow | Ten steps. Held keys repeat and get faster. |
| Enter | Closes it. |
| Escape | Closes it and brings back the colour from before. |

`#e5484d`, `E5484D` and `#e54` are read; the field writes `#e5484d`. With
`alpha: true` two more digits say how solid the colour is (`#e5484d80`, or `#e548`
for short). A field without it refuses them rather than drop them, and holds solid
colours only.

A text that is no colour is marked while it is typed and refused as in a
[number field](#number-field): the old colour comes back and a note says why.
`explain` puts that in your words:

```iyi
heart.explain = ->(typed : String) { "#{typed} bir renk değil" }
```

<!-- shot: color | A colour field with its picker open -->

## Dropdown

```iyi
status = Kilim.dropdown(["Open", "In progress", "Done"], selected: 0,
  on_change: ->(i : Int32) { set_status(i); nil })
status.selected = 2   # does not call on_change
```

It shows the chosen option; a click, Space or Enter opens the list as an
overlay. Up and Down change the choice, Enter or a click picks, Escape or a
click outside closes (that click does not reach the widget under it). A
dropdown inside a modal opens above it.

<!-- shot: dropdown | An open dropdown with three options -->

## Slider and progress bar

```iyi
volume = Kilim.slider(0, 100, value: 40, step: 5,
  on_change: ->(v : Float32) { player.volume = v; nil })
volume.value = 80   # snapped and repainted; does not call on_change

copying = Kilim.progress_bar(0)
copying.value = done.to_f32 / total.to_f32   # 0 to 1
```

A click on the slider's track jumps there and dragging follows the pointer.
With the keyboard, Left and Down step down, Right and Up step up, Page Up and
Page Down move a tenth of the range, Home and End go to the ends. With `step`
the value snaps to `min + n * step`; without it, the arrow keys move a
hundredth. Both are 160 pixels wide when they fit; give them `Kilim.fill` to
take the row's width.

A progress bar has nothing to click. Set its `value` as the work goes on, from
the UI thread (see [background work](windows.md#background-work-the-inbox)).

<!-- shot: slider | A volume slider with its value, and a progress bar two thirds full -->

## List view

```iyi
list = Kilim.list_view(on_select: ->(i : Int32) { show(i); nil })
list.rows = [
  Kilim::ListView::ListRow.new("Today", header: true),
  Kilim::ListView::ListRow.new("Write the docs", "kilim", key: "42"),
  Kilim::ListView::ListRow.new("Review PRs", key: "43"),
]
scroller = Kilim.scroll(list)
```

Rows have a title, an optional detail line and a `key` (your id). Header rows
group the others and cannot be selected. Up, Down, PageUp and PageDown move the
selection; long text ends in an ellipsis; the row under the pointer is marked
in the palette's `row_hover`.

Put it inside `scroll(...)`: on its own it neither scrolls nor keeps the
selection in view. `rows =` keeps the selection on the row with the same `key`,
so read `selected` after it. `selected = i` selects from code without calling
`on_select`. Rows can be dragged between lists: see [Drag and drop](drag-and-drop.md).

<!-- shot: list | A list view with header rows, a selected row and the row under the pointer -->

## Markdown

```iyi
notes = Kilim.markdown("## Today\n\n- [x] water the *plants*\n- [ ] read [the docs](https://kilim.tuntii.com)")
page = Kilim.scroll(notes)
notes.text = "Something else"
```

Shows a text written in Markdown. It wraps to its width and is as high as that
takes, so put a long one in a `scroll`. It understands:

| | |
|---|---|
| Headings | `# One` to `###### Six`, or a line of `===` or `---` under the text |
| Emphasis | `*italic*`, `**bold**`, `***both***`, or with `_` |
| Code | `` `in a line` ``, and blocks between lines of ` ``` ` or `~~~`, or indented by four spaces |
| Lists | `- one`, `* one`, `+ one`, `1. one`, and lists in lists |
| Task boxes | `- [ ] to do`, `- [x] done`; they show the text's state and cannot be clicked |
| Quotes | `> quoted`, and quotes in quotes |
| Links | `[text](https://...)`, `<https://...>`, or the bare address |
| Lines | `---`, `***` or `___` |

Everything else stays as it was typed: HTML is never run or hidden, and tables,
images and strikethrough are plain text. A line break in the text is a line break
on the screen. Code is in the typeface of the rest, on a tint: kilim has no
monospace typeface yet.

**Links.** Only `http` and `https` addresses become links; any other, such as
`file:` or `javascript:`, stays text. A click opens the system's browser. On Linux
that is `xdg-open`; without it nothing happens. Give `on_link:` to do something
else with the address:

```iyi
Kilim.markdown(text, on_link: ->(url : String) { open_in_app(url); nil })
```

With the focus on the text, the arrow keys go from link to link and Enter opens
the one they are on. Your own code can open an address with `win.ui.open_url(url)`,
which also refuses anything but `http` and `https`.

**Selection.** Drag to select, double-click for a word, Ctrl+A (⌘A) for all and
Ctrl+C (⌘C) to copy. What is copied is the text as shown, without the Markdown
signs; `selected_text` and `select_all` do the same from code.

**Long texts.** A text is read once, when it is set, and only the lines in view are
drawn. Measuring a very long one is spread over frames, a few milliseconds in each:
the window stays responsive, while the height, and with it the scrollbar, is an
estimate until the end is reached.

Its colours, sizes and spaces come from the stylesheet: see its
[parts](styling.md#parts).

<!-- shot: markdown | A note with a heading, a task list, a quote, code and a link -->

## Scroll

`Kilim.scroll(child)` shows `child` in a vertically scrolling viewport with a
scrollbar. See [Layout](layout.md#scrolling).

## Tabs

```iyi
settings = Kilim.tabs(["General", "Appearance"], [general_page, appearance_page] of Kilim::Widget::Widget,
  on_change: ->(i : Int32) { remember_tab(i); nil })
settings.selected = 1   # does not call on_change
```

A click on a tab shows its page; with the focus on the tab bar, Left and Right
switch, Home and End go to the first and last. Only the page in view is in the
widget tree, so a field on a hidden page loses the focus and costs nothing to
lay out. Tabs fill the space they are given, like a scroll.

<!-- shot: tabs | Settings in three tabs, the first one shown -->

## Split pane

```iyi
split = Kilim.split(sidebar, content, at: settings.sidebar, min_first: 160, min_second: 320,
  on_change: ->(at : Float32) { settings.sidebar = at; settings.save; nil })
split.position = 220   # does not call on_change
```

Two panes side by side; the user moves the line between them. `at` is the
first one's width, and the second takes the rest. No pane gets narrower than its
minimum (80 each unless you say otherwise).

The line is a stop for Tab: Left and Right move it by 10, Home and End as far as
it goes. `on_change` gets the new width when the user is done, at the end of a
drag and at each key, so it is the place to save it; give it back as `at` at the
next start.

In a smaller window the first pane gives way while it has to, and gets its width
back in a larger one; `position` and what you saved stay as the user chose. For
three columns, put one split into another.

<!-- shot: split | A list and a note with the line between them, under the pointer -->

## Panel

```iyi
card = Kilim.panel([
  Kilim.label("Storage", bold: true),
  Kilim.label("12.4 GB of 50 GB used", muted: true),
  Kilim.progress_bar(0.25_f32),
] of Kilim::Widget::Widget)
```

A panel is a column (padding and spacing 12 unless given) drawn on a card: the
palette's `popup_bg` with its `border`, corners rounded by its `radius`. Give
`background:`, `border:` or `radius:` to set them yourself; a border with alpha
0 (`Kilim.rgb(0, 0, 0, 0)`) draws none. See [Theming](theming.md#shape-and-colour).

<!-- shot: panels | Two cards: the default one and one with its own colours -->

## Context menu

```iyi
tasks.menu = Kilim.menu do
  [
    Kilim.menu_item("Open", -> { open_task; nil }, shortcut: "Enter"),
    Kilim.menu_item("Urgent", -> { toggle_urgent; nil }, checked: urgent?),
    Kilim.menu_separator,
    Kilim.menu_item("Delete", -> { delete_task; nil }, shortcut: "Del", disabled: locked?),
  ]
end
```

Every widget has a `menu`. A right click opens it (on macOS a Ctrl+click too),
and so do the Menu key and Shift+F10 when the widget has the focus. A widget
without one opens the menu of the container it is in. `menu = nil` takes it away.

The block makes the rows each time the menu opens, so ticks and grey rows are up
to date. With no rows, no menu opens. A list first selects the row under the
pointer, so the block can ask it for `selected`; its headers have no menu.

- `checked: true` draws a tick before the row, `false` leaves room for one.
- `disabled: true` draws the row grey, and the arrow keys pass over it.
- `shortcut:` is only text. [`win.shortcut`](windows.md#keyboard-shortcuts) makes
  the key work, and `Kilim.keys(Key::D)` writes it as the platform does: "Ctrl+D",
  or "⌘D" on macOS.
- `style:` and `classes:` are for a row that stands out, say a red "Delete".

Up, Down, Home and End move, Enter or Space picks, Escape or a click outside
closes. The menu does not take the focus. It stays inside the window, and scrolls
when it is too long for it.

<!-- shot: menu | The menu of a list's row, with a ticked row, a disabled one and a red Delete -->

## Confirmation dialog

```iyi
Kilim.confirm(win.ui, "Delete task?", "This cannot be undone.", "Delete") do
  delete_task
end
```

A modal confirmation, centred over a dimmed window, with Cancel and `ok_text`;
`cancel_text:` names the first button something else. OK has the focus, so
Enter confirms (Enter on a focused Cancel cancels) and Escape cancels. Input
behind it is ignored, Tab stays inside, window shortcuts do not fire, and focus
goes back to the previous widget on close. The block runs after the dialog
closes.

A long title or message wraps. In a window too low for all of the message, the
message scrolls and the buttons stay in view.

<!-- shot: dialog | A confirmation dialog over a dimmed window -->

Underneath it is `Context#show_modal(widget)` and `#close_modal`, which show
any widget as a modal.

## Disabled widgets

```iyi
save = Kilim.button("Save", -> { save_file; nil }, disabled: true)
title = Kilim.textbox("Title", on_change: ->(s : String) { save.disabled = s.empty?; nil })
```

A disabled widget is drawn grey and takes no clicks, keys or drops, and Tab
passes over it. Your code can still change it.

`disabled =` works on every widget. On a container it holds for all that is
inside: `form.disabled = true` switches off a whole form, which can still be
scrolled. A button in it that you had disabled yourself stays so when the form
is enabled again. `enabled?` says whether a widget takes input, counting the
containers it is in.

If the widget with the focus is disabled, say by the Enter that sends the form,
it gets the focus back when it is enabled, unless the user has moved on.

<!-- shot: disabled | A form, and next to it the same form disabled -->

## Screen readers

On Windows a screen reader says what the focus is on, and what changes there:

| Widget | It says |
|---|---|
| Button | its text, "button" |
| Checkbox | its text, "check box", checked or not |
| Textbox | its name, "edit", its text |
| Number field | its name, "spin button", its number, whether that is refused |
| List view | its name, "list"; the chosen row, and which of how many it is |

A disabled one is said to be unavailable. The name of a field is its label in a
[form](layout.md#forms), else its placeholder. Where neither says it, or a button is
only a sign, give it a name:

```iyi
tasks.spoken_name = "Tasks"
close = Kilim.button("×")
close.spoken_name = "Close"
```

The other widgets are passed over so far, and macOS and Linux readers hear only the
notes kilim says, such as why a number field did not take a text.

## Your own widgets

Anything kilim does not have, you can draw: see [Custom widgets](custom-widgets.md).
