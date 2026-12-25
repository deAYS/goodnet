# Windows, timers and threads

## The window

```iyi
win = Kilim.window("Notes", 800, 600, root)
win.run
```

`Kilim.window(title, width, height, root)` opens a window around the root
widget; `run` waits for and handles events until the window is closed, then
closes it. Everything happens on this one UI thread: event handlers, timers
and inbox handlers all run there and may change any widget. kilim redraws only
when something changed, so an idle window uses no CPU.

`win.ui` is the window's `Ui`, which the dialog API and focus calls take
(`Kilim.confirm(win.ui, ...)`, `win.ui.focus(widget)`).

## Closing

`win.close` closes the window from code; called in a handler, say a Quit
button's, it ends `run`. When the user closes the window, `on_close` can stop it:

```iyi
win.on_close do
  next true if saved
  Kilim.confirm(win.ui, "Close without saving?", "Your changes will be lost.", "Close") { win.close }
  false   # stay open; the dialog decides
end
```

The block returns `true` to let the window close and `false` to keep it. It is
asked for the close button, Alt+F4, Cmd+Q and a window manager's close, but not
for `win.close`, when the user signs out, or for Quit in the macOS Dock.

To hide the window instead of closing it: `win.on_close { win.hide; false }`.

## Keyboard shortcuts

```iyi
win.shortcut(Key::N) { new_note }                    # Ctrl+N, or Cmd+N on macOS
win.shortcut(Key::S, shift: true) { save_as }        # Ctrl/Cmd+Shift+S
win.shortcut(Key::Delete, primary: false) { delete_selected }
```

A shortcut runs before the focused widget sees the key. With `primary: false`
(a plain key such as Delete) it applies only while no text field is focused,
so typing is never taken over. `Key` is `Kilim::Event::Key`; for the short
name, import `github.com/tuntii/kilim/kilim/event::{Key}`. Shortcuts do not
fire while a modal dialog or a context menu is open.

`Kilim.keys(Key::S, shift: true)` is the shortcut as text, "Ctrl+Shift+S" or
"⇧⌘S", for a [menu's row](widgets.md#context-menu).

## Timers

```iyi
id = win.every(5000) { refresh }     # every five seconds
win.after(300) { hide_hint }         # once, 300 ms from now
win.cancel_timer(id)
```

Both return an id for `cancel_timer`. The loop sleeps until the next timer is
due, and the block runs on the UI thread, so it may change widgets.

## Background work: the inbox

Slow work (a network sync, a file scan) runs in a task of its own and hands
its result to the UI through an inbox:

```iyi
results = win.inbox(String) { |r| label.text = r; nil }   # handler: UI thread
group do |g|
  g.spawn(unit: :new) { results.send(scan_files) }       # another thread
  win.run
end
```

`send` wakes the loop, which passes each value to the handler, in send order.
`send` is the only kilim call allowed from another thread: such a task cannot
touch the window or its widgets (the compiler refuses it), only the inbox. Sent
values must be `Share`: strings, numbers, `Share` structs, and kilim's `Image`.
After the window closes, sends are dropped.

On Intel Macs iyi 0.22.0 has no `group` or `spawn`, so there an app cannot send
from another thread.

## File dialogs

```iyi
win.open_file(types: {"Images" => ["png", "jpg"], "All files" => ["*"]}) { |path| load(path) }
win.open_files { |paths| paths.each { |p| add(p) } }
win.save_file("notes.txt", types: {"Text" => ["txt"]}) { |path| save(path) }
win.open_folder(title: "Export to", folder: last_folder) { |path| export(path) }
```

These are the system's own dialogs. Each call returns at once; the block runs on
the UI thread with the full path when the user has picked, and not at all when
they cancel. While a dialog is open the window takes no input, but its timers,
its inboxes and drawing go on. Only one can be open: another call does nothing.

- **`types`** fills the type menu: a name, and its extensions without the dot.
  `"*"` is every file. macOS shows no names and allows all the extensions
  together.
- **`folder`** is the full path to start in. Without it, or when it is gone, the
  system picks.
- **`title`** replaces the dialog's own. macOS shows it above the files.
- **Saving** asks before a file is overwritten. A name typed without an
  extension gets its type's, unless that is a file the user was not asked about.

On Linux kilim asks xdg-desktop-portal, which most desktops have, then zenity or
kdialog. Without any of them the block does not run and stderr says why.

## Hidden windows and tray apps

```iyi
win = Kilim.window("Agent", 400, 300, root, show: false)
win.show
win.hide
win.visible?
```

`show: false` opens the window hidden, and `show`, `hide` and `visible?` change
and read that while the loop keeps running, for an app that lives in the tray
or starts with the system. A window started hidden on Windows creates no
Direct3D device until it is first shown.

On Windows, a hook sees every window message before kilim does; returning
`true` marks it handled:

```iyi
WM_TIMECHANGE = 0x001E_u32

win.hook = ->(msg : UInt32, wp : UInt64, lp : Int64) do
  show_time if msg == WM_TIMECHANGE   # the user has set the clock
  false   # kilim still sees it
end
```

Use it for what kilim has no API for: a tray icon's callback message,
`TaskbarCreated`. The raw handles are there too
(`win.handle`), for calls kilim does not bind.

## See-through windows

```iyi
win = Kilim.window("Now playing", 360, 96, pill, transparent: true)
```

- **What it is.** A see-through window has no frame, and each frame starts fully
  transparent. What the widgets draw shows on top of whatever is behind the
  window: rounded corners, translucent backgrounds, anti-aliased edges and
  shadows all blend with the desktop. The pointer passes through pixels
  nothing painted.
- **Use.** Floating pills, notifications and overlays. Give the root a
  background with a `radius`, and leave room around it for a `shadow`.
- **Moving and showing it.** The window has no title bar, so the app moves it:
  through `win.handle` on Windows. To keep it from taking the focus or a taskbar
  button, set the extended styles you want there. Keep `WS_EX_LAYERED`, which
  makes it see-through.
- **Platforms.** On Windows it is a layered window that Direct2D draws into, with
  per-pixel alpha. On macOS and Linux the window is opaque for now, and a
  debug build says so on stderr.

## Light and dark

`win.palette = DARK`, `win.system_dark?` and `win.on_system_dark`: see
[Theming](theming.md).
