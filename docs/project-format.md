# The project file (.iro)

Version 1. Numbers are little-endian. The code is in [`src/files/project_file.c`](../src/files/project_file.c).

| Part | What it is |
|---|---|
| Head | 8 bytes: `IROPROJ\n` |
| Blocks | One after another, each compressed by itself |
| Table | 24 bytes for each block |
| Index | JSON, in UTF-8 |
| Tail | The last 40 bytes |

It is read from the tail. As each block is on its own, all processors can work at once, both to save and to open.

## Tail

| Bytes | |
|---|---|
| 8 | Where the table starts |
| 8 | Where the index starts |
| 4 | How many blocks there are |
| 4 | Size of the index |
| 4 | CRC-32 of the index |
| 4 | Version of the format |
| 8 | `IROEND\r\n` |

A file with a later version is not opened, and Iro says that it was made by a newer one.

## Table

| Bytes | |
|---|---|
| 4 + 4 | Column and row of the block in its layer, with sign: a layer can go beyond its canvas |
| 8 | Where it starts |
| 4 | Its size, compressed |
| 4 | CRC-32 of the compressed bytes |

## Blocks

256 x 256 pixels, sRGB of 8 bits with premultiplied alpha. The four channels go one after another: blue, green, red and alpha. Each byte is what it differs from the one on its left, starting from 0 in every row. The result, 262,144 bytes, is compressed with raw deflate (RFC 1951).

A block without paint is not written.

## Index

```json
{
  "name": "Hills",
  "mode": "rgb",
  "print": "coated",
  "dpi": 300,
  "unit": "mm",
  "pixelAspect": 1,
  "media": "folder",
  "resources": [{ "name": "Lora", "path": "fonts/Lora.ttf" }],
  "activeCanvas": 0,
  "canvases": [{
    "name": "Cover",
    "width": 2000,
    "height": 1300,
    "background": "#F1DCC0",
    "activeLayer": 1,
    "guides": [{ "vertical": true, "at": 1330 }],
    "freeGuides": [{ "x": 400, "y": 300, "angle": 30 }, { "x": 900, "y": 600, "angle": 0, "radius": 250, "sweep": 360 }],
    "layers": [{
      "name": "Sky",
      "blend": "normal",
      "opacity": 100,
      "hidden": false,
      "locked": false,
      "keepAlpha": false,
      "firstBlock": 0,
      "blocks": 48
    }]
  }]
}
```

- Sizes and guides are in pixels; `unit` is only how they are shown.
- `pixelAspect` is the width of a pixel for a height of 1. Without it, 1.
- `preview` says where the small picture for the list of projects is, so the list does not read the layers.
- Without `background`, the canvas is transparent.
- `freeGuides` are the slanted ones, which go through `x`, `y` at `angle` degrees, and the arcs, with their center there: `sweep` degrees from `angle` on. One that is straight and has a `length` ends there, in pixels high. They are apart so that an earlier Iro reads the others.
- A guide has a `layer` when it goes with one, which is its place in `layers`, and an `id` when something of the project names it.
- `curves` are the guides that are curves: their points, one after another, and what the curve does with them.
- A guide may have a `name`, a `color`, and be `hidden` or `locked`.
- `tree` is how layers, guides and groups are arranged, from the top down. Each one has a `layer`, which is its place in `layers`, a `guide`, which is its `id`, or a `group`, which is its name; and what is inside another one goes after it with one more of `depth`. Without a tree, as in earlier projects, guides go over the layers and there are no groups.
- `relations` are what ties two things: `kind` is one of `relation_ids`, and `from` and `to` are a guide, a layer, or, with `canvas`, one of the places of the canvas; when they say nothing, its origin. `part` is by which of its places, as in [the language](scripting.md#places-to-tie-things-by); without it, by all of it, or by the point `x`, `y`. `inside` says that an angle goes from the second one to the first, or that of two circles that touch one is in the other. `away` is how far from what is measured its number is seen, in pixels, and less than 0 is on the other side. `value` is in pixels or degrees, and `along` says whether a distance is only sideways or downwards. One that is not true when the project is opened is left out.
- A layer with `shows` is a live one: it shows another `layer`, mirrored in a `guide`, or moved, turned and scaled. Its pixels are in its blocks too, for a program that does not know about it.
- `strokes`, of a painted layer, is how it was painted, so that it is sharp at any size: at `place`, `size` bytes that are `length` once inflated, with their `crc`. Inside, one tagged piece after another: `N`, a brush shape; `W`, what changes along the stroke; `C`, a selection; `B`, pixels that were not painted; `M`, a move; `S`, a stroke with its points. They are written and read in `src/files/ink_file.c`. The blocks have the pixels as always, so a program can ignore it.
- `references`, of a canvas or of a layer, are the ones that are seen: `corners`, `middles`, `center`, `sides`, `axes`, `diagonals`.
- `restX` and `restY` are the part of a pixel that a tied layer is away from where its relations want it.
- Layers go from the bottom to the top. `firstBlock` and `blocks` say which rows of the table are theirs.
- The names of `mode` are in `color_mode_ids`, those of `print` in `print_ids`, those of `blend` in `blend_ids`, and those of `media` in `media_ids`.

## Pictures and text

A layer made from a picture or from text has an `origin`. Its pixels are in its blocks as in any other, so a program that does not know about it still shows the layer.

```json
"origin": {
  "kind": "text",
  "resource": "Lora",
  "matrix": [1, 0, 200, 0, 1, 340],
  "text": "Hello",
  "family": "Lora", "style": "Regular", "face": 0,
  "size": 64, "leading": 0, "tracking": 0, "align": "left",
  "color": "#191209"
}
```

- `matrix` takes a point of the picture, or of the text, to the canvas: `x' = m0 x + m1 y + m2`, `y' = m3 x + m4 y + m5`. The text begins where its first line stands. When it has nine numbers it is seen in perspective: both are divided by `m6 x + m7 y + 1 + m8`.
- `resource` is the name of a file in `resources`. With `kind` `image` there are only `width` and `height` besides, in pixels.
- `leading` is in sizes, and 0 is what the font says; `tracking`, in thousandths of the size; `wide`, if there is one, is the width of the box where lines are cut, and `high` its height; with it, `matrix` starts at the corner of the box.
- `stand` is where the lines go in the box (`top`, `middle`, `bottom` or `spread`); `flow`, `across`, `down` or `upright`, with `rightward` when the next column goes to the right. `fill` says that each line grows until it fills the space.
- `place` is `along` or `inside` of `rail`, a curve in the plane of the text with `curves`, `nodes` and `open` as those of a drawing; `slide` is how far along it the text begins, and `rise` how far from it, both in pixels.
- `fallbacks` are the fonts for the characters that the first one does not have, in order: each has `resource`, `family`, `style` and `face`.

- `retouches` is what was painted on its letters. `at` is the byte where the letter begins; `matrix` takes a pixel of the retouch to the letter, in sizes from where it begins; `box` is where that letter had ink, also in sizes. `pixels` is DEFLATE in base64: `width` × `height` premultiplied BGRA, then a byte for each saying how much of what is under stays, and another that is 1 where the pixel is of this letter and not of its surroundings.

- `letters` are the letters drawn by hand. `letter` is which one, `name` what it is called, `all` whether every letter that is the same looks so, and `advance` how much it takes up. `nodes` has six numbers for each node: what pulls from before, the node, and what pulls to the next one, in sizes from where the letter stands, with y going down; `curves` says how many nodes each closed curve has.

A drawing has `kind` `shape`. `fill` and `stroke` are its colours, each one only when it has it, with `strokeWidth`, `cap` (`butt`, `round` or `square`) and `join` (`miter`, `round` or `bevel`) as in SVG. `round` is the radius of its corners between straight sides. `curves` and `nodes` are as those of a letter, but in pixels, and `open` says which curves, from 0, do not come back to their first node.
- `exceptions` are the letters that look otherwise: `at` is the byte where each one begins, and `letter` the place of its drawing in `letters`, from 1, or 0 for that of the font.

## Effects and links

A layer may have `effects`, a list that is applied in order each time the layer is shown. The blocks keep the pixels without them.

```json
"effects": [
  { "kind": "blur", "radius": 4 },
  { "kind": "halo", "right": 60, "up": 60, "left": 20, "down": 60, "y": -8, "blend": "screen", "symmetry": "updown",
    "points": [{ "x": 0, "y": 0, "color": "#AE06F9FF" }, { "x": 1, "y": 0, "color": "#FF7A3C00" }] }
],
"follows": 2,
"sameText": 7
```

- The kinds, with their values and what they are when one is missing, are in `fx_info`, in `src/doc/effects.c`. `off` keeps one without applying it. One that is not known is left out.
- A `halo` is drawn in a plane: its middle is the edge of the layer, and at a distance of 1 it is as many pixels away as `right`, `up`, `left` and `down` say. `y` goes up. Each point has a colour with its opacity, `#RRGGBBAA`, and between them it changes smoothly. With `auto` the color of a point is what the others give in its place, already worked out in `color`. `symmetry` is `all` (when missing: each point is a ring, and only `x` counts), `both`, `sides`, `updown` or `none`; the points that repeat others are not written. `x` and `y` of the halo itself move it; `inside` puts it over the layer, from its edge inwards; `islands` gives one to each piece that touches no other. `tips` and `hollows` (0 when missing, up to 100) are how much a light that is not a point changes it: behind a tip more of it arrives than behind a straight edge, and in a hollow less. `light` (100 when missing) is how big that light is, in percentage of half the length.
- A `fill` is a color over the layer, only where it has something: `shape` is `solid` (when missing), `linear`, `radial` or `conic`, `relative` is `content` (when missing) or `document`, and `stops` have `at`, from 0 to 1, and a `color`.
- `shadow`, `glow` and `outline`, from before 0.8, are read as a halo that looks nearly the same.
- `follows` is the place in the canvas, from 0 at the bottom, of the layer this one moves with.
- `mask` says how much of the layer is seen, in tiles of 256 × 256. `x`, `y`, `width` and `height` are tiles, from the corner of the canvas; `outside` is what there is past them; `off`, that it does nothing for now. Its bytes are at `place`, `size` of them, with the CRC-32 `crc`: DEFLATE of `length` bytes, first one for each tile (0: all hidden, 1: all seen, 2: it has its own) and then the 65536 of each one that is 2, from 0 to 255. What is selected is not saved.
- Texts with the same `sameText`, in any canvas, say the same.

## Files of the project

`media` says what happens, when saving, to the fonts, pictures and other files in `resources`:

| | |
|---|---|
| `link` | They stay where they are, and `path` says where |
| `folder` | They are copied beside the project, in `fonts`, `images` and `files`; `path` starts at the folder of the project, which can be moved or shared whole |
| `pack` | Everything goes in one `.irop` |

A resource with `byItself` came with a layer, and goes away when no layer uses it.

A `.irop` is a ZIP: `project.iro`, stored without compressing because its blocks already are, and the same three folders. Any program for ZIP can take the files out.

## Formulas

`formulas`, if there is any, keeps what is worked out from other values, as [the language](scripting.md) writes it. The values themselves are in their places as always, so a program that does not know about formulas shows the same.

```json
"formulas": {
  "variables": [{ "thing": 0, "name": "side", "formula": "@1.width / 8" }],
  "properties": [{ "thing": 2, "name": "x", "formula": "@0 * 2" }],
  "things": [{ "is": "variable" }, { "is": "canvas", "canvas": 0 }, { "is": "guide", "canvas": 0, "at": 0 }]
}
```

- `@n` is the place in `things`, that says what each one is: `at` is its place in its list, and `layer`, for an effect, that of its layer.
- `value` and `came`, in the size of a layer, are what its formula gave and the size that came out of it, in whole pixels.
- What speaks of something that is not there is left out.