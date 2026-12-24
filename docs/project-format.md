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
  "activeCanvas": 0,
  "canvases": [{
    "name": "Cover",
    "width": 2000,
    "height": 1300,
    "background": "#F1DCC0",
    "activeLayer": 1,
    "guides": [{ "vertical": true, "at": 1330 }],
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
- Without `background`, the canvas is transparent.
- Layers go from the bottom to the top. `firstBlock` and `blocks` say which rows of the table are theirs.
- The names of `mode` are in `color_mode_ids`, those of `print` in `print_ids`, and those of `blend` in `blend_ids`.
