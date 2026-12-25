# Contributing

kilim lives at [github.com/Tuntii/kilim](https://github.com/Tuntii/kilim).
Issues and pull requests are welcome; issues labelled
[good first issue](https://github.com/Tuntii/kilim/issues?q=is%3Aissue+is%3Aopen+label%3A%22good+first+issue%22)
are a good place to start.

## Working on kilim

```sh
iyi test                                            # core tests, no window needed
iyi run examples/todo.iyi                           # the to-do example
KILIM_SELFTEST=todo.bmp iyi run examples/todo.iyi   # hands-off acceptance test, writes todo.bmp
iyi run examples/smoke_win32.iyi                    # Windows: the backend end to end
iyi run examples/smoke_macos.iyi                    # macOS: the backend end to end
xvfb-run -a iyi run examples/smoke_x11.iyi          # Linux: the backend end to end
```

`examples/smoke_scroll.iyi` checks trackpad scrolling on Linux and needs a real X server:
build it and give it to `scripts/real-x.sh`, which starts one with a mouse of its own
(needs `sudo`; meant for CI).

Benchmarks print Markdown tables (median and 95th percentile per case, for
100, 1,000 and 10,000 list rows); CI shows them in the job summary:

```sh
iyi run bench/core.iyi     # layout, draw traversal, hit-testing, typing; no window
iyi run bench/render.iyi   # one full frame in a real window, text included
iyi run bench/idle.iyi     # how often an untouched window wakes up, per second
```

On a pull request, CI's "slowdown check" builds `bench/core.iyi` with and without the
change and runs the two in turn, five times each, on one Linux machine. It is red when
the median of a case is more than 30 % and 0.05 ms slower. The same code compared with
itself 20 times moved by 6 % at most in the cases that differed by 0.05 ms, so a red
check is hardly ever noise: the table in the job's summary names the case.

The README's pictures come from a real window under X11 (`xvfb-run` works):

```sh
iyi run --release examples/readme_media.iyi -- media   # frames as BMP
python3 scripts/readme_media.py media                   # showcase.png, motion.gif, scroll.gif
python3 scripts/perf_chart.py                           # performance-{light,dark}.svg
```

Kilim Sans is drawn by `scripts/build_font.py`; its Greek, Cyrillic and symbols come
from Noto Sans v2.015.

Tests under `test/` must not import the `kilim` facade: it pulls in the
platform backend, which the test runner on Linux cannot link before the X11
packages are installed.

CI uploads the screenshots as BMP artifacts.

Progress is tracked on the [project board](https://github.com/users/Tuntii/projects/4).

## A new widget

iyi compiles every plain subclass of `Widget` into each program that imports
kilim, used or not. A generic class only comes along where it is made, so a new
widget that not every app needs is two classes, as `SplitPane` is:

- `pub abstract class SplitPane < Widget`: what apps name. It has `self.new`,
  abstract methods, and none that overrides one of `Widget`'s.
- `class SplitPaneBody(T) < SplitPane`: all the rest. The `T` is never used.

`self.new` and the constructor function in `kilim.iyi` end in `forall T`, or iyi
makes the class to check them. A default of a field in `Widget`, or in another
class it is built on, names every type in full (`Kilim::Geom::Rect`): iyi 0.22.0
looks these names up again in the new widget's file. A body that makes another
one, as `SplitPaneBody` its divider, does so in `initialize`.

Its default rules stay beside it too, and its constructor hands them to
`more_rules`: a program without the widget does not read them at start-up.

`scripts/program_size.sh` compares the smallest program with the last release's
in CI, and stops a change that makes it more than 2 % bigger.

## Commits and releases

Commit messages follow [Conventional Commits](https://www.conventionalcommits.org/)
(`feat:`, `fix:`, `perf:`, `docs:`, `ci:`, `bench:` and so on), because releases
are cut from them. After every merge to `master` whose CI passes,
[semantic-release](https://github.com/semantic-release/semantic-release) tags
the next version, publishes the release notes, adds them to the
[changelog](../CHANGELOG.md) and bumps the version the
[quick start](quick-start.md) pins.

Before 1.0, `feat` and breaking changes (`feat!:` or a `BREAKING CHANGE:`
footer) make a minor release and `fix` and `perf` a patch. Other types
(`docs`, `ci`, `test`, `chore`, `refactor`, `bench`) release nothing. Pull
requests are merged with a merge commit rather than squashed, so each commit
keeps its message.

## What CI cannot see

CI runs without a visible display, so check these by hand on a real screen:

- Typing Turkish text from a real keyboard, and AltGr characters such as `@`.
- Scrolling with the mouse wheel and by dragging the scrollbar, and the scroll
  direction on macOS with natural scrolling.
- Resizing the window by dragging: the layout should follow without freezing.
- CPU use while idle should be close to 0 %. CI counts how often an idle window wakes
  up (`bench/idle.iyi`), but not on a real desktop.
- On Windows at 125-150 % display scaling, the UI should have the same
  physical size as other apps, also after moving the window to a monitor with
  a different scale.
- With a Japanese, Chinese or Korean IME on Windows, the composition and
  candidate windows open next to the caret and do not cover the text. On
  macOS the composition is drawn at the caret, underlined, and the candidate
  window and the emoji picker (Ctrl+Cmd+Space) open there.
- On macOS: text sharp on a Retina display, moving the window between a
  Retina and a non-Retina display, trackpad scrolling, and Cmd+Q closing the app.
- On AltGr layouts (Polish AltGr+C, Hungarian AltGr+V), the character is typed
  and copy/paste is not triggered.
- File dialogs on Linux: under GNOME and KDE the desktop's own opens, in front of
  the window, with its type menu. In CI, scripts stand in for the portal and zenity.
- On Linux (X11), under a real window manager: with `Xft.dpi: 192` in
  `~/.Xresources` the UI is twice the size and sharp; a Turkish layout types
  ç, ğ, ı, İ, ö, ş and ü both with ibus running and with it stopped (`XMODIFIERS`
  still set); a held key repeats in a text field while a held Enter confirms a
  dialog once; Shift+Tab moves focus backwards; Ctrl+C/V work with a Russian or
  Greek layout active.

## This documentation

These pages are the Markdown files in `docs/`, built by
`scripts/build-docs.py` into a static site; the [API reference](api/index.html)
comes from the doc comments in the source, through `iyi doc --json`. A doc
comment is the `#` comment right above a `pub` definition. The README stays
short: how something works goes on a page here.
