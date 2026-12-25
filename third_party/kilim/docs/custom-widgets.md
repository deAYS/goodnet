# Custom widgets

Every kilim widget is a subclass of `Widget` (in `kilim/widget`) that draws on
a `Canvas`. Yours can be too. A widget needs two methods: `preferred`, the size
it asks for, and `draw`.

```iyi
import github.com/tuntii/kilim
import github.com/tuntii/kilim/kilim/widget::{Widget, Context}
import github.com/tuntii/kilim/kilim/canvas::{Canvas, Color}
import github.com/tuntii/kilim/kilim/geom::{Rect, Size}
import github.com/tuntii/kilim/kilim/event::{Event, MouseDown}

# A bar that fills to a fraction; a click sets it.
class Meter < Widget
  getter value : Float32 = 0.5_f32

  def value=(v : Float32) : Nil
    @value = v.clamp(0_f32, 1_f32)
    invalidate   # measure and draw again
  end

  def preferred(c : Canvas) : Size
    Size.new(160_f32, 12_f32)
  end

  def draw(c : Canvas) : Nil
    b = bounds
    c.fill_rect(b, c.palette.button_bg)
    c.fill_rect(Rect.new(b.x, b.y, b.w * @value, b.h), c.palette.accent)
    c.stroke_rect(b, c.palette.border)
  end

  def handle(e : Event, ui : Context) : Bool
    if e.is_a?(MouseDown)
      self.value = (e.x - bounds.x) / bounds.w
      return true
    end
    false
  end
end
```

Put it in a row or column like any other widget. `bounds` is where layout put
it, in logical pixels.

<!-- shot: custom | The Meter widget filled to 62 % -->

## The canvas

| Call | Draws |
|---|---|
| `fill_rect(r, colour)`, `stroke_rect(r, colour)` | A filled or outlined rectangle. |
| `fill_round_rect(r, radius, colour)`, `stroke_round_rect(r, radius, colour)` | The same with round corners; the radius is at most half the shorter side, so `r.h / 2` makes a pill and a square's half a circle. Use `c.palette.radius` to match the other widgets. |
| `line(x1, y1, x2, y2, colour)` | A line. |
| `text(x, y, s, colour, font)` | Text, its top-left at x, y; the font may be left out. |
| `measure(s, font)`, `line_height(font)` | Text size, to lay text out. |
| `draw_image(img, r)` | An image scaled to fill r. |
| `draw_image(img, r, radius)` | The same with its corners rounded (smoothly, on every backend); the rounded copy is kept for the next frames. |
| `fill_gradient(r, radius, gradient)` | A `Kilim::Gradient::Gradient` (an angle and `Stop`s) over r; drawn once per size and kept. |
| `fill_path(path, colour, x, y)`, `stroke_path(path, width, colour, x, y)` | A vector path (below), filled or outlined, moved by x, y; anti-aliased on every backend. |
| `style.paint_background(c, r, radius)` | The style's background, gradient or colour, as kilim's own widgets paint it. |
| `push_clip(r)`, `pop_clip` | Clip what follows to r. |
| `push_opacity(a)`, `pop_opacity` | Draw what is between them as one picture and fade it to a (0 to 1). Clip to its area first: the layer is as large as the clip. |
| `visible?(r)` | Whether anything drawn in r could show; skip work outside the clip. |
| `palette` | The window's colours: see [Theming](theming.md). |

`Color.new(r, g, b, a = 255)` makes a colour, but prefer the palette's, so the
widget follows light and dark.

### Vector paths

A `Kilim::Path::Path` is lines, curves and arcs: icons, ticks, a chart's line.

```iyi
import github.com/tuntii/kilim/kilim/path::{Path, LineCap}

# A heart on a 20-unit square, built once.
HEART = Path.new.move_to(10, 17)
  .cubic_to(2, 11, 1, 6, 5, 4).cubic_to(7.5, 3, 9.5, 4.5, 10, 6)
  .cubic_to(10.5, 4.5, 12.5, 3, 15, 4).cubic_to(19, 6, 18, 11, 10, 17).close

def draw(c : Canvas) : Nil
  b = bounds
  c.stroke_path(HEART, 1.5, c.palette.fg, b.x, b.y)
end
```

- `move_to`, `line_to`, `quad_to`, `cubic_to`, `arc(cx, cy, r, from, to)` (radians,
  clockwise on screen) and `close`; each returns the path, so calls chain.
- `fill_path` fills by the nonzero rule (`even_odd: true` for the other one);
  `stroke_path` has round joins and round or flat ends (`cap: LineCap::Butt`).
- A path is rendered in software at the device's pixels and kept as an image, one
  per colour and quarter-pixel offset: build it once (a constant) and move it with
  x, y, and moving it by whole pixels renders nothing again. Paths change shape
  freely too; each new shape is one more render.

## Changing state

Call `invalidate` when something changes what the widget measures or how it
looks: it and its ancestors measure again and the window redraws the frame.
kilim records each frame and compares it with the last one, so only the area
that looks different is drawn and presented; a widget does not track dirty
regions itself.

## Hooks

Override what your widget needs; the defaults do nothing.

| Hook | Called |
|---|---|
| `handle(e, ui) : Bool` | For an event aimed at the widget: mouse down, up and moves while it holds the mouse, wheel, keys and text while focused. Return `true` when handled; unhandled events go to the parent. |
| `focusable? : Bool` | Whether Tab stops here and a click focuses it. |
| `focus_changed` | Focus came or went (also on the caret blink timer). |
| `pointer_move(x, y) : Bool` | The pointer moved over the widget with no button held. Return `true` when what you mark under the pointer changed: Ui then paints a frame. |
| `pointer_shape : Cursor` | The pointer's shape over the widget; its style's `cursor` unless you say otherwise. Override it when that depends on what `pointer_move` found under the pointer. |
| `layout(r, c)` | Layout gave the widget its rect. Containers place their children here. They draw them with `child.paint(c)`, which is `draw` with the child's `opacity`. |
| `wants_text_input? : Bool`, `caret_rect` | For text entry: turn on text input and the IME, and say where the caret is. |
| `menu_press(x, y) : Bool`, `menu_anchor` | A right click at x, y is about to open the widget's [`menu`](widgets.md#context-menu): choose what it is for, or return `false` for none there. `menu_anchor` is where it opens from the keyboard; `nil` for none now. A list selects a row in one and gives its rect in the other. |
| `settle(ui)` | The user turned elsewhere: a press outside the widget, a shortcut, or the focus went. A widget that holds back what is typed takes it now. |
| `held(n) : Bool` | The button that pressed the widget is still down: after 400 ms, then every 50 ms, while you return `true`. |
| `escaped` | Escape is about to close the widget, a popup: one that changes something while it is open takes it back. |
| `drag_start`, `accepts_drop?`, `drop`, ... | Drag and drop: see [Drag and drop](drag-and-drop.md). |

`ui.tell(self, "100 is more than 72")`, from `handle` or `settle`, shows a short
note at the widget for a while and says it to a screen reader.

`hovered`, `pressed` and `focused` say what state the widget is in, for drawing;
`enabled?` is false while it, or a container it is in, is disabled. A disabled
widget gets no events but the wheel, for scrolling: if yours changes a value on
the wheel, ask `enabled?` first.

## Events

The events are in `kilim/event`: `MouseDown` (with `button` and `clicks`, 2 on
a double-click), `MouseUp`, `MouseMove`, `Wheel` (`dy`), `KeyDown` (`key`,
`mods` with `shift`, `primary` and `word`, and `repeat` for a held key),
`TextInput` (`text`) and `Resize`. `mods.primary` is Ctrl on Windows and Linux
and Cmd on macOS.

## Testing widgets

`kilim/testing` has a `RecordCanvas` that records draw calls as strings and a
`MemoryClipboard`, so a widget can be laid out, drawn and fed events in a
plain `iyi test`, without a window:

```iyi
ui = Ui.new(root, RecordCanvas.new, MemoryClipboard.new)
ui.resize(300_f32, 200_f32)
ui.dispatch MouseDown.new(10_f32, 5_f32, MouseButton::Left)
ui.frame
```
