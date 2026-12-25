# Examples

Programs in [`examples/`](../examples/) that show kilim at work. Run any of them
from a clone of the repository with `iyi run examples/<name>.iyi`.

## Notes

[`notes.iyi`](../examples/notes.iyi) and [`notes_app.iyi`](../examples/notes_app.iyi):
the app the [tutorial](tutorial.md) builds. A searchable list of notes, an
editor, a confirmation before deleting, and a file that is saved as you type.
[`notes_check.iyi`](../examples/notes_check.iyi) tests it without a window.

<!-- shot: notes | The notes app with three notes, the first one open -->

## To-do list

[`todo.iyi`](../examples/todo.iyi) and [`todo_app.iyi`](../examples/todo_app.iyi):
add tasks, tick them off and delete them with a confirmation, in a scrolling
list. With `KILIM_SELFTEST=out.bmp` it drives itself instead: it clicks, types
and scrolls through injected events, checks the result down to pixel colours,
writes a screenshot and exits. CI runs it this way on every platform.

![The to-do example: typing tasks, ticking one off, scrolling the list and deleting a row](../assets/readme/demo.gif)

## Documentation screenshots

[`docs_shots.iyi`](../examples/docs_shots.iyi): the pictures in these docs. It
opens each scene in a real window, puts it in the state a page describes (a row
hovered, a dropdown open, a dialog up) and writes it in the light and dark
palette. CI runs it under Xvfb at twice the usual pixel density. It also shows
how a program can drive a window from code: `step`, `inject` and `screenshot`.

<!-- shot: dropdown | A dropdown opened from code by docs_shots.iyi -->

## Small programs

- [`backend_name.iyi`](../examples/backend_name.iyi) prints which window backend
  a build uses (`win32`, `cocoa` or `x11`).
- `smoke*.iyi` are CI's checks for each backend: they open a window, draw text
  and images, and compare pixels.
