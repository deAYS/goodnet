# Text and fonts

kilim's text fields are its own: they behave the same on every platform and
edit Turkish and other non-ASCII text correctly, in the embedded Kilim Sans.
Characters it lacks (emoji, CJK) are [up to the backend](#characters-a-typeface-lacks).

<!-- shot: text | Labels in three fonts and a text area with selected Turkish text -->

## Editing keys

In a textbox and a text area:

| Keys | Does |
|---|---|
| Arrows, Home, End | Move the caret. In a text area Up, Down, Home and End move by visual line. |
| Shift + those keys, or click and drag | Select. |
| Ctrl+Left/Right (Option on macOS) | Move by word; with Shift, select by word. |
| Double-click | Selects the word under the pointer. |
| Ctrl/Cmd+A | Selects all. |
| Ctrl/Cmd+C, X, V | Copy, cut and paste the selection (nothing is copied when it is empty). |
| Ctrl/Cmd+Z | Undo; typing goes back a word at a time. |
| Ctrl+Y or Ctrl/Cmd+Shift+Z | Redo. |
| Enter | A textbox calls `on_submit`; a text area starts a new line. |

A [number field](widgets.md#number-field) and a [colour field](widgets.md#colour-field)
are textboxes with a few more.

What you see as one character is one step: the caret does not stop inside a
flag, a family emoji or a letter with a combining accent, and Backspace and
Delete take all of it. In scripts typed sign by sign, such as Hindi, Thai and
Arabic, Backspace takes only the last sign.

Pasting into a textbox turns line breaks and tabs into spaces and drops other
control characters; a text area keeps line breaks (as `"\n"`).

## From code

Both widgets have the same caret API. None of these calls `on_change`:

```iyi
box.text = "draft"          # also clears the undo history
box.caret = 3               # a character index, clamped to the text; inside an emoji, its start
box.select_all              # as Ctrl/Cmd+A does, e.g. when focusing a search field
s = box.selected_text       # "" when nothing is selected
```

`text =` on a text area shows the new text from its start. To keep the caret
across a change from outside (a file changed on disk), save and restore it:

```iyi
c = area.caret
area.text = new_text
area.caret = c
```

`on_change` runs on every edit the user makes, with the whole text.

## Input methods (IME)

On macOS the text being composed is drawn in the field, underlined at the
caret, and the candidate window and the emoji picker (Ctrl+Cmd+Space) open
there. On Windows and Linux text typed through an input method arrives when it
is committed; until then the input method shows it in its own window (on
Windows kilim places that window next to the caret). Inline composition on Windows and Linux is on
the [roadmap](../ROADMAP.md).

## Fonts

`Font.new(size, bold)` (in `kilim/canvas`) is a size in logical units and
regular or bold. The default size is `FONT_SIZE` (15). A label takes its font
from the builder or later:

```iyi
title = Kilim.label("Settings", size: 22, bold: true)
title.font = Kilim::Canvas::Font.new(18_f32)
```

A widget of your own draws and measures in a font with
`c.text(x, y, s, colour, font)`, `c.measure(s, font)` and `c.line_height(font)`;
without a font they use the default one.

### Typefaces

Text is drawn in Kilim Sans, a typeface drawn for kilim: a soft humanist sans
with open shapes for text at 12 to 16 units, figures of one width, and a regular
and a bold. Its Greek, Cyrillic and symbols are Noto Sans's. `Kilim.face =`, before the window opens, changes the
typeface of the whole app; `face:` changes one text's:

```iyi
import github.com/tuntii/kilim/kilim/noto_sans::{NOTO_SANS}

Kilim.face = NOTO_SANS          # what kilim used up to 0.14; adds about 620 KB

MINE = Kilim::Face::Face.new({{ read_file("#{__DIR__}/my.ttf") }})
title = Kilim.label("Settings", size: 22, face: MINE)
```

A `Face` holds the bytes of a TrueType or OpenType file, embedded as above or
read at start (`Face.new(File.read(path))`). `Face.new(regular, bold: Face.new(heavy))`
gives it a bold of its own. Without one the backend makes bold from the regular:
DirectWrite and Cairo embolden the glyphs, and CoreText strokes them, so
on macOS such a bold measures as wide as regular. Make each face once and keep it. A
file the platform cannot read is drawn in Kilim Sans. Before Windows 10 1703
no font can be loaded from memory and text is in Segoe UI. A stylesheet cannot
set the typeface yet.

### Characters a typeface lacks

On Windows and macOS a character the chosen typeface does not have comes from the
system's fonts. On Linux kilim draws from that typeface alone, not even
from Kilim Sans, and shows an empty box: there, choose a typeface that has every
character your app shows.

### Italic

A [Markdown text](widgets.md#markdown) sets its emphasis in italic: the letters of
the typeface, slanted by about 12 degrees as they are drawn. It measures as wide as
the upright. In a widget of your own, `style.font.slanted` is the same font in italic.

A drawn italic and styled text spans are on the [roadmap](../ROADMAP.md).
