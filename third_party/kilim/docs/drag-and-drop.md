# Drag and drop

List rows can be dragged between lists and reordered inside one, for a board
with one column per status:

```iyi
col = Kilim.list_view
col.drag_kind = "task"   # rows can be dragged; the payload carries the row's key
col.drop_kind = "task"   # takes drags of this kind
col.on_drop = ->(d : Kilim::Widget::DragData, at : Int32) { move_task(d.items[0], status, at); nil }
```

`at` is the insertion index in the rows as they are (0 to `rows.size`). kilim
does not move rows itself: the app moves its data and sets `rows` again, which
works the same for a move inside one list and between two.

## How a drag behaves

- A press becomes a drag once the pointer moves 4 px (`DRAG_THRESHOLD`) with
  the button held, so a click still selects.
- While dragging, the row's title follows the pointer and a line shows where a
  drop would land.
- Near the top or bottom edge of a `scroll`, the list scrolls.
- Escape cancels, and so do a modal, a resize and a lost mouse capture.
- Only drags inside one window are supported. Dropping files from the system
  onto a window is on the [roadmap](../ROADMAP.md).

Dragging has no keyboard equivalent, so give the same action a shortcut too
(for example Ctrl+Up/Down to move a task).

## Payloads

A drag carries a `DragData` (in `kilim/widget`):

| Field | Is |
|---|---|
| `kind` | A string the source and target agree on, such as `"task"`. A target takes only kinds it accepts. |
| `items` | The keys being dragged (a list row's `key`). |
| `label` | What the pointer shows while dragging. |

## Any widget as a source or target

The list uses the same `Widget` hooks your own widgets can override (see
[Custom widgets](custom-widgets.md)):

| Hook | Role |
|---|---|
| `drag_start(x, y) : DragData?` | Source. Asked once per press, past the threshold; `nil` keeps an ordinary capture drag (text selection, a scrollbar). |
| `drag_end(dropped)` | Source. The drag ended; `dropped` says whether a target took it. |
| `accepts_drop?(d) : Bool` | Target. Ui offers the drag to the widget under the pointer, then to its ancestors. |
| `drag_over(d, x, y)` | Target. The pointer moved over it: draw an insertion mark. |
| `drag_leave` | Target. The pointer left, or the drag ended: remove the mark. |
| `drop(d, x, y) : Bool` | Target. The button was released over it; `true` if it took the data. |
| `drag_scroll(x, y) : Bool` | A scroll container near its edge scrolls during a drag. |
