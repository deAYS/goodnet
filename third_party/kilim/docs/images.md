# Images

```iyi
img = Kilim::Image::Image.from_png(File.read("logo.png"))
view = Kilim.image(img, size: Kilim::Geom::Size.new(64_f32, 64_f32))
view.image = other   # nil shows nothing
```

`Kilim.image(img, size:)` shows an image scaled to fit, with its aspect ratio
kept and centred. It asks for `size` if given, else for the image's own size.

## Making an image

| Call | Reads |
|---|---|
| `Image.from_png(bytes)` | A PNG file's bytes, through iyi's `std/png`. |
| `Image.from_jpeg(bytes)` | A JPEG file's bytes, through kilim's own decoder. |
| `Image.from_rgba(width, height, bytes)` | Straight (not premultiplied) RGBA pixels, as most decoders answer them. |

All three answer `nil` for data they cannot use. The JPEG decoder reads
baseline and extended sequential files (8-bit, one to four components, any
sampling, restart markers) in grey, YCbCr, RGB, CMYK or YCCK. Inks are turned
into RGB by a simple rule, without the file's colour profile, so a photo made
for print may look a little stronger than in a photo editor. Progressive,
lossless and arithmetic-coded files answer `nil`. A damaged or cut file
answers `nil` or a picture, never a crash.

## Copies for painting

Each of these answers a new image and leaves the original as it was:

| Call | Answers |
|---|---|
| `img.scaled(w, h)` | The image at w x h pixels: averaged when it shrinks, bilinear when it grows. |
| `img.blurred(radius)` | A blurred copy (three box blurs, close to a Gaussian). It costs about the image's size times three, whatever the radius, so shrink first: `cover.scaled(48, 48).blurred(6)` makes a soft backdrop from a cover. |
| `img.average_color` | The colour the image reads as. Saturated pixels count more, so a white cover with a red logo reads red-ish. Transparent for a transparent image. |
| `img.rounded(rx, ry)` | A copy with its corners cut to radii rx and ry, in pixels, with smooth edges. |

To show an image with round corners, give `Kilim.image` a `radius:`, or set
`border-radius` on `image` in a stylesheet. A widget of your own can call
`c.draw_image(img, r, radius)`.

## Images and threads

An image never changes once made, so one made on another thread can be sent
to the UI through an [inbox](windows.md#background-work-the-inbox).
`from_jpeg` and `from_rgba` run on any thread. `from_png` has to run on the UI
thread for now: iyi 0.22's `std/png` cannot be reached from a parallel task.

## Drawing images yourself

Any widget can draw one: `c.draw_image(img, rect)` scales the whole image to
fill `rect` (smoothly; keep the aspect ratio yourself, for example with
`ImageView.fit(img, bounds)`). Each backend turns an image into a native one
(a texture, bitmap or surface) the first time it is drawn and keeps it, so
drawing the same `Image` again is cheap; make an image once and keep it, rather
than decoding it again for every frame. Images that are no longer on screen are let
go once all together pass 64 MB, the ones gone longest first, and are turned into
native ones again if they come back.
