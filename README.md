<p align="center"><img src="assets/iro.svg" width="96" alt=""></p>

<h1 align="center">Iro</h1>

<p align="center">An image editor for Windows, written from scratch in C99, without dependencies.<br><a href="README.es.md">Español</a></p>

![The workspace of Iro](docs/workspace.png)

Iro is young, and still being built from the ground up.

## What it does

- **Projects with several canvases**, each with its size, layers and guides. Sizes for screen, print, social media, film, photography, comics and icons, or by proportion, in pixels, millimeters, centimeters, inches, points or picas, with square pixels or not. The templates can be searched, edited, cloned and marked as favorites, and you can add your own.
- **A home** with your recent projects, when none is open.
- **Three ways to keep the files of a project**: linked from where they are, copied into the folder of the project, or all inside a single `.irop`, which is a ZIP.
- **Opens and places pictures**: PNG, JPEG, TIFF, BMP, GIF, WebP and JPEG XL, by opening, dropping or pasting them, with their color profile taken into account. A placed picture keeps pointing at its file, so scaling and turning it again loses nothing.
- **Text** written straight on the canvas, that can always be written again: any font of the computer, or a file of yours in TTF, OTF, WOFF or WOFF2, with kerning, leading, tracking, alignment and boxes, centred in height too.
- **Text that takes the shape you want**, and is written in while it has it: **along a curve** you draw node by node, **inside** a circle or any drawing, or in **vertical** columns, as in Japanese. It can **fill** the space, each line growing until it does. And as many **fallback fonts** as you want, in order, for what the first one does not have.
- **Brushes you draw with curves**: nodes, freehand, polygons, rectangles and ellipses that add to the shape or cut it, on a plane without limits that can be opened large. A star is a star at 20 pixels and at 4000. You draw only its silhouette; how much each place paints is modelled **as a relief**, with a few points that Iro puts where the silhouette asks for them. **Curves** say how its angle, skew, size or opacity change as the stroke goes. A **layer can be made into one**, with as many nodes as its silhouette needs. The ones you like are kept.
- **What is painted stays sharp**: each stroke is remembered, so it is drawn again from close, and when its layer is scaled or turned, at the resolution it is seen at. What changes along the stroke goes on from one click to the next.
- **Strokes that follow the guides**: near one, the magnet takes the brush along the line, the circle or the curve. Alt and dragging with the right button changes its size, and Ctrl and a click takes the color under the mouse with any tool.
- **Vector drawings**: rectangles, ellipses, stars, polygons, lines and a pen, each one a layer that never becomes pixels. Its nodes are changed on the canvas, with their handles or by pulling the curve itself; its fill, stroke, ends and rounded corners, at any time.
- **Text is sharp from any distance**: from close, letters and their effects are drawn again at the resolution of the screen, only where they are seen. Pixels appear when exporting, or before with the pixel preview (Ctrl+Shift+Y).
- **The composition, measured**: a heat map of the visual weight with its centre of gravity, the directions of the lines and the point where they meet, and the main palette against seven harmonies, saying what each colour does in it and why. It follows the picture while it changes, and can be asked from the console.
- **Your own letters**: draw the O of a text your way, node by node, and every O of that text looks so, or only those you choose. The font is not touched, and each node can follow a formula.
- **Swatches**: the colours that go with the one in use (complementary, triad, analogous...), and palettes of the project whose colours are variables: link a text, a guide or the background to one, and changing it changes them all.
- **A canvas that turns** like a sheet of paper: Ctrl and dragging with the wheel pressed. With Alt it zooms, as slowly as the hand goes, and two clicks of the wheel show everything again, straight. The pixels do not change.
- **Handles** on the layer you choose, to scale it and to turn it by dragging: Shift lets go of the proportions, Alt goes from the middle, and Ctrl **distorts** a corner, in perspective, or **skews** a side. A text goes on being a text. In the list, what a layer has goes in folders: its guides, its references and its effects.
- **Effects that can always be changed**, inside their layer in the list, to be ordered or dropped on another one: blur, levels, colour adjustments, a **colour or a gradient** over the layer, relative to it or to the document, and the **halo**, which is a shadow, a glow and an outline in one: you draw it with points of colour on a plane whose middle is the edge of the layer, seen from above or as a relief, with the symmetry you want, outwards or inwards, for the whole layer or for each of its islands. There are ready-made ones to begin with, you can keep yours, and a point can take by itself the colour that comes out of those around it. The relief can be turned, and **light goes around the corners**: you say how much a shadow fades behind a tip and how dark a hollow gets. They are of the layer, not of its pixels: a blurred text is still a text you can write in.
- **Painting on a text** without losing the text: what you paint or erase belongs to each letter, goes with it when you write around it, scales with it, and goes away with it.
- **Selections**: rectangle, ellipse, lasso and magic wand, that add, subtract and intersect, with a soft edge, and that grow or shrink. What is selected is what you paint, move, turn, copy or delete.
- **Layer masks** you paint on like a layer, on pictures and texts too.
- **Pen pressure** for the size and the flow of the brush, and the other end of the pen erases.
- **White balance** by pointing at something that has to be white, or by itself.
- **Linked layers**: one that always moves with another and does not react to the mouse, or texts that say the same, each in its place and with its style.
- **Transform** a layer or a canvas: flip, turn by any angle and scale.
- **Color modes**: RGB, HSB, CMYK, grayscale and bitmap. The screen shows what each one can give.
- **Layers** with blend modes, opacity, locking of the layer or of its transparency, merging and flattening.
- **Layers and guides in groups**, in the same list, to name, hide, lock and move together. Projects with **hundreds of layers** stay fast.
- **Relations**, as in a mechanical drawing: a dimension between two guides, two layers or either and a place of the canvas, picked on the canvas itself; an angle, parallels, perpendiculars, tangents, the same place and the same length. When one moves, the other keeps it, and a dimension that contradicts others is refused, with those in red. Click a line, a guide or the side of a layer, and its dimension follows the pointer: sideways, downwards or straight, by where you put it. Click two, and the arc goes to the angle you point at. A click accepts it, and a number changes it. Each kind is a tool of the bar, and in the list every layer has a folder with its own. A guide can also go with a layer.
- **References**: the corners, sides, middle, axes and diagonals of each layer and of the canvas, to show when they are needed, to be pulled by them and to tie things to them. Those of a layer come from what is painted on it.
- **Live layers**: a copy or a mirror of another layer, at a distance, an angle and a size, or reflected in a guide. What is done on one appears on the other.
- **A console and a language of its own** (F12), to [write what is done by hand](docs/scripting.md): layers, guides, painting, selections, text, effects, export. Everything follows what it was made of: `guide.x = doc.width / 2` stays in the middle when the canvas changes.
- **Parameters and formulas**: almost any value can be worked out from others, as in `d1 * 2` for a dimension or a colour made from another one. A project with parameters is a **template**, that can be exported with other values from a terminal, without opening a window.
- **Rulers, guides and a magnet** whose reach and force can be set. Guides have **tools of their own**: **lines** without end or of an exact length, rectangles and polygons that go on being so, **circles and arcs** drawn from their center or through points, and **curves**: through their points, smooth, or cubic Bézier. Each one has its name and its color, and its place in pixels, in any other unit or in **percentage**. And a **grid** with the thirds, the golden section and spiral, diagonals and safe areas over it.
- **Saves** its own [project file](docs/project-format.md) and **exports** PNG, JPEG, TIFF and BMP, with the color profile inside: sRGB, Display P3, Adobe RGB compatible, CMYK, gray or bitmap.
- **Exports SVG** with every layer in its place: drawings and texts as curves, a blur as a filter, and what is painted, and the halos, as pictures. It says which layers have a part in pixels.
- **Exports only what you choose**: some layers or groups, together or a file for each one, trimmed to what they take up.
- **Fields as you expect them**: by words with Ctrl, two or three clicks, several carets with Ctrl+D, undo, the arrows for numbers and Tab to the next one; the same in the texts of the canvas and in the console.
- **A workspace of your own.** Panels can be docked at any side, grouped in tabs, or left floating.
- **Tools** in families: those of the **guides**, which never come out in the image, on one side of a line, and those that make it on the other. The bar goes down at a side and to the right at the top, with its tab beside it. The canvas and the bar, alone in their place, take no row for a name: a small grip moves them. And undo for everything.
- **Color** by wheel, HSB, RGB, HSL, CMYK, gray or hexadecimal.
- **Tool properties** in small groups that fold: numbers without a needless limit, that change by dragging their name.
- **Resource monitor**: every core and thread, memory and graphics cards, with the part that is Iro's.
- **Draws with what suits best**: dedicated graphics card, integrated graphics card or processor. In automatic mode it looks at the hardware and at the power supply; you can choose by hand at any time, without restarting.
- **Add-ons**: languages, themes and extensions, installed from inside the program.

What it does not do yet: straight lasso, gradients and curves.

Of the formats it opens: animations (GIF, WebP, JPEG XL) show their first frame; JPEG of 12 bits, without loss or with arithmetic coding, TIFF with fax compression, and JPEG XL with splines are not read, and the grain that a JPEG XL may ask for is not added. AVIF and HEIC are not there yet. Text has no ligatures, no scripts that join their letters or go from right to left, and variable fonts are used as they come by default.

The CMYK of Iro is a model of its own for two kinds of printing, not the measured profile of a press. Ask your printer how they want the file.

## Building

Only GCC for Windows is needed, with `windres` ([WinLibs](https://winlibs.com), for example). The build script is a C program:

```powershell
gcc build.c -o build.exe
.\build.exe
.\build\release\Iro.exe
```

`.\build.exe test` builds the tests and runs them; `.\build.exe debug` builds with symbols.

## Adding to it

| | |
|---|---|
| [Architecture](docs/architecture.md) | How the program is made and where everything is |
| [The language](docs/scripting.md) | All that a program can do, for people and for agents |
| [Project file](docs/project-format.md) | What is inside an `.iro` |
| [Extensions](docs/extensions.md) | Panels, tools, filters and menu entries, in a DLL |
| [Languages and themes](docs/languages-and-themes.md) | Two small JSON files |
| [Publishing](docs/publishing.md) | How an add-on gets to everybody |

## License

[MIT](LICENSE)
