# Quick start

From nothing to a window with a working button, in four steps.

1. Install [iyi 0.22.0](installation.md#iyi-0220), and on Linux the
   [X11, Cairo, FreeType and HarfBuzz](installation.md#linux-x11-cairo-freetype-and-harfbuzz)
   development packages. Windows and macOS need nothing else.
2. Add kilim to your `iyi.mod`:

   ```
   module example.com/app

   require github.com/tuntii/kilim v0.20.1
   ```

   or run `iyi get github.com/tuntii/kilim@v0.20.1`.
3. Write `main.iyi`:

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
4. Run it with `iyi run main.iyi`. To ship it, build an optimised binary:
   `iyi build --release main.iyi -o counter` (about five times faster;
   numbers in [Platforms and performance](platforms.md)).

## Next

- The [tutorial](tutorial.md) builds a whole app step by step: a notes app
  with a searchable list, an editor and a file it saves to.
- [Examples](examples.md) lists the programs in `examples/`.
- [Layout](layout.md) explains rows, columns and sizing, and
  [Widgets](widgets.md) shows every builder.
