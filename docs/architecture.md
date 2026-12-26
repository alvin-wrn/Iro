# Architecture

C99, the Windows API and nothing else. Letters, SVG, JSON, the interface and both renderers are in this repository.

## Where things are

| Folder | What is in it |
|---|---|
| `src/core` | Types, arrays, strings, JSON, SHA-256, deflate, Brotli, text being edited |
| `src/color` | Color spaces, printing inks, color modes, ICC profiles |
| `src/platform` | Windows: files, HTTPS, clock, power, clipboard, processor and usage counters |
| `src/jobs` | The thread pool |
| `src/gfx` | Outlines, rasterizer, SVG, fonts (TrueType, CFF, kerning), the atlas of letters and icons |
| `src/render` | Drawing commands, changed areas, choice of device; `cpu` and `d3d11` do the drawing |
| `src/ui` | Views, controls, menus, themes |
| `src/window` | The frameless window: moving, resizing and snapping |
| `src/dock` | The tree of panels, the dragging of tabs, floating groups |
| `src/fx` | The effects of a layer: blur, halo (how far the edge is, towards where, the islands of a layer), levels, color, and a color or a gradient over it |
| `src/doc` | Projects, canvases, layers in tiles, blending, undo, painting, transforming; guides, groups and how they are arranged; relations and what makes them true; live layers |
| `src/canvas` | How a canvas is seen: view, rulers, guides, dimensions, magnet, grid and composition |
| `src/files` | The project file, its resources, ZIP, WOFF, and one file for each format to read (`read_*.c`, `jxl/`) or to export |
| `src/media` | The pixels of placed pictures and of text; the fonts there are, and setting text in lines |
| `src/script` | The language: its syntax, its values, what is worked out again when something changes, and what it can do with a project |
| `src/tools`, `src/panels` | One file for each family of tools, and for each panel |
| `src/i18n`, `src/addons`, `src/ext` | Languages; catalog and installing; DLLs |
| `src/app` | What puts it together: start, loop, commands, title bar, first run, home, templates, dialogs |
| `sdk` | The header for extensions |

An addition normally means a file of its own and one line where it registers itself: a panel, a tool or a command.

## Threads

- **Interface**: the only one that touches the window and the state of the program. It never waits for a disk, a network, a graphics card to be opened or a stroke.
- **Workers**: one for each logical processor but one. `jobs_for` shares a loop between them.
- **Two more for waiting**: downloads, files and opening graphics devices.
- **Paint**: takes strokes in order and shares the tiles of each one between the workers.
- **Monitor**: asleep unless the resource monitor can be seen.

Results come back with `jobs_to_ui`.

## A frame

1. Something changes, and marks its view as dirty. Otherwise the program sleeps.
2. Dirty views run again. A view is a function that draws and handles its controls at once; what it gives is a flat list of commands.
3. The new list is compared with the old one. Only the rectangles where they differ are drawn again.
4. The renderer draws those rectangles. The processor shares them in bands between the workers; the graphics card gets all the commands in one buffer.

Nothing goes on the screen more often than it can show, and with nothing changing there are no frames.

The first frame is always drawn by the processor, so the window does not wait for the graphics card, which is opened meanwhile by a job and takes over when ready. The same path serves to change device while running and to go back to the processor if a card fails.

## The picture

A project has canvases, and a canvas has layers. Each layer is made of tiles of 256 x 256, premultiplied BGRA in sRGB. A tile without paint has no memory. The tiles that are seen are mixed, with their smaller versions, and only those get to the graphics card. Undo keeps the tiles that a step changed.

Layers, guides and groups are arranged in one list (`Canvas.tree`, in `src/doc/nest.h`), from the top down and with how deep each one is; the order of the layers always follows it. There is no limit to how many there are, and what goes through them takes a time in proportion to their number. When there are many layers under the active one, each tile that is seen keeps them already mixed (`Tile.under`), so that a stroke only mixes what is over them, and what comes out is the same to the last bit. `tests/heavy_test.c` measures all of this with 600 layers.

Pixels stay in sRGB in every color mode: the mode changes how the mix is shown, and what exporting starts from. So changing the mode of a project loses nothing.

Saving works on a frozen copy that shares its tiles with the project, so painting can go on meanwhile. The file takes the place of the old one only when it is complete.

A layer may have an origin: a picture, some text or a drawing of curves (`src/doc/shape.c`, drawn by `src/media/shapes.c`; a line is widened into an outline by `src/gfx/widen.c`). Its pixels are made from there by a worker, again each time it is moved, scaled or written in, and until they come the layer shows the last ones. `src/files/svg_out.c` writes them as curves again. A picture or a drawing cannot be painted on until it is turned into a layer of pixels. A text can: when a stroke ends, `src/media/retouch.c` gives each pixel of it to the letter it is on, and those retouches are part of the origin.

While something is dragged, the layers over the active one are kept in each tile as what they multiply and what they add (`compose_gather`), so that a step does not go through all of them. That rounds a little differently, so once nothing has happened for a moment those tiles are made again exactly (`view_settle`).

A painted layer also keeps how it was painted (`Store.ink`, in `src/doc/ink.h`): a list of strokes, moves and what was there before them. `src/doc/dab.h` places each touch, and it is the same for painting and for drawing it again, so at its own size it comes out identical. `src/doc/enlarge.c` draws from there what is seen from close, and `src/doc/edit.c`, what is scaled or turned. What changes pixels in another way, as a filter does, leaves only pixels, and what is painted later goes over them.

A layer may also have effects (`src/doc/effects.h`). `store` always has its own pixels, and `shown` what the effects make of them, which is what is composed; `layer_seen` chooses. `src/doc/dress.c` keeps the second one up to date, and only where something changed when that is enough. `follow` is the layer it moves with, and texts with the same `twins` say the same.

A stroke gathers its coverage apart and is mixed with the tile as it was, so opacity belongs to the whole stroke and flow to each dab.

What is selected in a canvas (`Canvas.selected`) and the mask of a layer are both a `Cover` (`src/doc/cover.h`): 8 bits for each pixel, in tiles that take no room where they are all the same. None changes once somebody else has it. `src/doc/select.c` makes selections, `src/doc/part.c` takes a layer apart by one, and the mask is applied when the layers are put together, so the pixels under it stay.

## Rules of the interface

- Icons are always SVG. No letters standing for icons.
- No borders and no separating lines: surfaces are told apart by contrast.
- Every text goes through `tr()`, and is in the English file.
