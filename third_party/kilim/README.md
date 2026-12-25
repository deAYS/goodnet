<p align="center">
  <img src="assets/logo.svg" alt="kilim logo: a small woven kilim rug" width="120">
</p>

<h1 align="center">kilim</h1>

<p align="center">
  A GUI library for <a href="https://iyi.dev">iyi</a>. It draws its own widgets, so an app looks the same on Windows, macOS and Linux.
</p>

<p align="center">
  <a href="https://github.com/Tuntii/kilim/actions/workflows/ci.yml"><img src="https://github.com/Tuntii/kilim/actions/workflows/ci.yml/badge.svg" alt="CI"></a>
  <a href="LICENSE"><img src="https://img.shields.io/github/license/Tuntii/kilim" alt="License: Apache-2.0"></a>
  <img src="https://img.shields.io/badge/iyi-0.22.0-blue" alt="iyi 0.22.0">
  <img src="https://img.shields.io/badge/platforms-Windows%20%7C%20Linux%20%7C%20macOS-lightgrey" alt="Platforms: Windows, Linux, macOS">
</p>

<p align="center">
  <a href="https://kilim.tuntii.com"><b>Documentation</b></a> ·
  <a href="https://kilim.tuntii.com/quick-start.html">Quick start</a> ·
  <a href="https://kilim.tuntii.com/tutorial.html">Tutorial</a> ·
  <a href="https://kilim.tuntii.com/widgets.html">Widgets</a> ·
  <a href="https://kilim.tuntii.com/roadmap.html">Roadmap</a>
</p>

<p align="center">
  <img src="assets/readme/showcase.png" alt="The same settings screen in the light and the dark palette: tabs with a thick violet indicator, a slider with a round white thumb, rounded toggles, a radio group, a list with a selected row and a progress bar, on cards with soft shadows" width="760">
</p>

```crystal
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

The [quick start](https://kilim.tuntii.com/quick-start.html) gets you from nothing to this
window in four steps.

## Why kilim

- **Simple.** Build a tree of widgets once, then change them directly: `count.text = "1"`.
- **Styled like a web page.** [CSS-like rules](https://kilim.tuntii.com/styling.html) with
  states, variables, light and dark, shadows and transitions. No web view.
- **Fast and quiet.** Only what changed is laid out and painted, and an idle window uses
  [no CPU](https://kilim.tuntii.com/platforms.html).
- **Text that works.** Selection, undo and Turkish text, in kilim's own typeface or yours.
- **Native underneath.** Direct2D on Windows, Core Graphics on macOS, Cairo on Linux.

<table>
  <tr>
    <td width="50%" valign="top">
      <img src="assets/readme/motion.gif" alt="A pointer moves over three buttons whose colours ease in, drags a slider's thumb, switches a toggle on and runs down a list whose rows light up under it" width="100%"><br>
      Colours ease in under the pointer.
    </td>
    <td width="50%" valign="top">
      <img src="assets/readme/scroll.gif" alt="A list of 10 000 rows scrolled faster and faster, with the time of each frame shown above it, about 3 ms" width="100%"><br>
      10 000 rows, about 3 ms a frame.
    </td>
  </tr>
</table>

## Built with kilim

**[loser](https://github.com/Tuntii/loser)**, a personal task tracker that keeps tasks as
Markdown files and syncs with GitHub. Built something? Open a pull request to add it here.

## Good to know

- kilim is young: before 1.0 the API can change between minor releases. See
  [what is not there yet](https://kilim.tuntii.com/platforms.html#not-supported-yet).
- This copy writes and sends no reports of errors (see ../README.md).
- Issues and pull requests are welcome: see [Contributing](https://kilim.tuntii.com/contributing.html).

## License

[Apache License 2.0](LICENSE). The embedded typeface, Kilim Sans, includes glyphs from
[Noto Sans](https://github.com/notofonts/latin-greek-cyrillic) and is under the
[SIL Open Font License 1.1](assets/fonts/OFL.txt).

Working on a project of your own? Show it on [r/ForgeYourProject](https://www.reddit.com/r/ForgeYourProject).
