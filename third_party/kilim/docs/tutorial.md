# Tutorial: a notes app

This tutorial builds a small but complete app: notes in a list with a search
field, the open note in an editor next to it, and everything saved to a file as
you type. Along the way it uses layout, the list view, text fields, a
confirmation dialog and a test that runs without a window.

<!-- shot: notes | The finished notes app: a search field and a list of notes on the left, the open note on the right -->

The finished code is [`examples/notes_app.iyi`](../examples/notes_app.iyi) and
[`examples/notes.iyi`](../examples/notes.iyi); run it from a clone of kilim with
`iyi run examples/notes.iyi`. The code on this page is taken from those files,
and the docs build checks that it still is.

## 1. A project

Start as in the [quick start](quick-start.md): a folder with an `iyi.yml` that
requires kilim, and a `src/main.iyi`. Put the app in its own file,
`src/notes_app.iyi`, so that a test can use it without opening a window. Inside
the kilim repository the imports are `kilim` and `kilim/...`; in your own
project they start with `github.com/tuntii/kilim`:

```iyi
import github.com/tuntii/kilim
import github.com/tuntii/kilim/kilim/widget::{Widget}
import github.com/tuntii/kilim/kilim/window::{Window}
import github.com/tuntii/kilim/kilim/box::{Box}
import github.com/tuntii/kilim/kilim/textbox::{Textbox}
import github.com/tuntii/kilim/kilim/text_area::{TextArea}
import github.com/tuntii/kilim/kilim/list_view::{ListView, ListRow}
import std/file::{File}
import std/text
import std/unicode::{Unicode}
```

## 2. The data

A note is a title and a body. The list shows the body's first line under the
title, so the class has a method for it:

```iyi
pub class Note
  property title : String
  property body : String

  def initialize(@title : String = "", @body : String = "")
  end

  # The first line of the body, for the list.
  def summary : String
    @body.lines.first? || ""
  end
end
```

`pub` makes the class visible to the files that import this one.

## 3. The window's layout

The app class keeps the widgets it needs to talk to later, the notes, and the
rows of the list in the order they are shown:

```iyi
pub class NotesApp
  getter root : Box
  getter list : ListView
  getter search : Textbox
  getter title : Textbox
  getter body : TextArea
  getter notes = [] of Note
  # Set by main once the window exists: the delete dialog and focus need it.
  property window : Window? = nil
  # Indexes into @notes of the rows the list shows, in order.
  @shown = [] of Int32
  @current : Note? = nil
```

The constructor builds the widget tree: a fixed-width column on the left (search,
list, buttons) and an editor that takes the rest of the width. See
[Layout](layout.md) for `fit`, `fixed` and `fill`.

```iyi
  def initialize(@path : String)
    # In a column, fill would mean height: the search field takes its own height, the list the rest.
    @search = Kilim.textbox("Search", on_change: ->(_s : String) { refresh }, sizing: Kilim.fit)
    @list = Kilim.list_view(on_select: ->(i : Int32) { open(@notes[@shown[i]]) })
    new_btn = Kilim.button("New", -> { add })
    del_btn = Kilim.button("Delete", -> { ask_delete })
    side = Kilim.column([@search, Kilim.scroll(@list), Kilim.row([new_btn, del_btn] of Widget, spacing: 8)] of Widget,
      spacing: 8, sizing: Kilim.fixed(240))

    @title = Kilim.textbox("Title", on_change: ->(s : String) { edit_title(s) })
    @body = Kilim.text_area("Write something...", on_change: ->(s : String) { edit_body(s) })
    editor = Kilim.column([@title, @body] of Widget, spacing: 8, sizing: Kilim.fill)

    @root = Kilim.row([side, editor] of Widget, padding: 12, spacing: 12)
    load
    refresh
    open(@notes.first?)
  end
```

A textbox fills by default, which is what you want in a row. A `sizing:` is
along the parent's direction, though, so in a column `fill` would make the
search field share the height with the list. `fit` keeps it one line tall.

The callbacks are procs: `->(s : String) { ... }` for ones that get a value,
`-> { ... }` for buttons.

## 4. Filling the list

`refresh` decides which notes match the search and gives the list one
`ListRow` per note. Setting `rows` keeps the list's scroll position, and setting
`selected` from code does not call `on_select`, so `refresh` can run after any
change:

```iyi
  # Shows the notes whose title or body has every word of the search.
  def refresh : Nil
    words = fold(@search.text).split(' ').reject(&.empty?)
    @shown = (0...@notes.size).select do |i|
      text = fold(@notes[i].title + " " + @notes[i].body)
      words.all? { |w| text.includes?(w) }
    end
    @list.rows = @shown.map { |i| ListRow.new(title_of(@notes[i]), @notes[i].summary) }
    sel = nil
    if cur = @current
      @shown.each_with_index { |i, row| sel = row if @notes[i].object_id == cur.object_id }
    end
    @list.selected = sel
  end

  def title_of(n : Note) : String
    n.title.empty? ? "Untitled" : n.title
  end

  # Lowercase for comparing, every alphabet included (String#downcase is ASCII only).
  def fold(s : String) : String
    Unicode.downcase(s, Unicode::CaseOptions::Fold)
  end
```

`String#downcase` only changes ASCII letters, so the search folds case with
`std/unicode` instead: "çarşamba" finds "Çarşamba".

## 5. Opening and editing a note

Opening a note puts its text in the two fields. Setting `text` from code does
not call `on_change` either, so this does not count as an edit. Edits by the
user do: they change the note, update the list and save.

```iyi
  def open(n : Note?) : Nil
    @current = n
    @title.text = n ? n.title : ""
    @body.text = n ? n.body : ""
    refresh
  end

  def edit_title(s : String) : Nil
    if n = @current
      n.title = s
      changed
    end
  end

  def edit_body(s : String) : Nil
    if n = @current
      n.body = s
      changed
    end
  end

  def changed : Nil
    refresh
    save
  end
```

A new note goes to the top, clears the search so it is visible, and gets the
keyboard focus in its title:

```iyi
  def add : Nil
    n = Note.new
    @notes.unshift(n)
    @search.text = ""
    open(n)
    if w = @window
      w.ui.focus(@title)
    end
    save
  end
```

## 6. Deleting, with a confirmation

`Kilim.confirm` shows a modal dialog over the window and runs the block only if
the user picks the OK button (here "Delete"). Escape or Cancel closes it without
running anything. See [Widgets](widgets.md#confirmation-dialog).

```iyi
  def ask_delete : Nil
    n = @current
    w = @window
    return unless n && w
    Kilim.confirm(w.ui, "Delete note?", "“#{title_of(n)}” will be removed.", "Delete") do
      @notes = @notes.reject { |m| m.object_id == n.object_id }
      open(@notes.first?)
      save
    end
  end
```

## 7. Saving to a file

The file format is as simple as it can be and still hold any text: each note is
its title, a newline and its body, ended by the ASCII record separator.

```iyi
  # One note per record: the title, a newline, the body; records end with RS (0x1E),
  # which nobody types.
  def save : Nil
    File.write(@path, @notes.map { |n| "#{n.title}\n#{n.body}\u{1E}" }.join)
  end

  def load : Nil
    return unless File.exists?(@path)
    File.read(@path).split('\u{1E}').each do |rec|
      next if rec.empty?
      title, _, body = rec.partition('\n')
      @notes << Note.new(title, body)
    end
  end
end
```

Writing the whole file on every key press is fine for notes; an app with more
data would save on a [timer](windows.md#timers) instead.

## 8. The window

`main` makes the app, opens a window on its root widget and gives the app the
window, which it needs for the dialog and for focus. `run` returns when the
window is closed.

```iyi
def main : Int32
  app = NotesApp.new(Program.args.first? || "notes.txt")
  win = Kilim.window("Notes", 760, 480, app.root)
  app.window = win
  win.run
  0
end

exit main
```

## 9. A test without a window

Everything but the dialog works without a window, so the app's behaviour can be
tested without anyone clicking. kilim's check for it,
[`examples/notes_check.iyi`](../examples/notes_check.iyi), drives the app through
the same methods the widgets call, and CI runs it with `iyi run`:

```iyi
  app = NotesApp.new(path)
  expect_eq app.list.rows.size, 0, "no file, no notes"
  app.add
  app.edit_title("Shopping")
  app.edit_body("bread\nmilk")
  app.add
  app.edit_title("Ideas")
  app.edit_body("a GUI in iyi")
  expect_eq app.list.rows.map(&.title), ["Ideas", "Shopping"], "newest first"
```

To test what a click or a key press does, give a `Ui` a `RecordCanvas` from
`kilim/testing` and send it events; kilim's own tests in `test/` do this
throughout.

## Where next

- [Widgets](widgets.md) lists every builder and what it does.
- [Drag and drop](drag-and-drop.md) would let notes be reordered by dragging.
- [Theming](theming.md) switches the app between light and dark.
- [Custom widgets](custom-widgets.md) shows how to draw your own.
