# The language of Iro

Everything that is done by hand in Iro can be written. Programs go in the **console** (F12): Enter runs a line, Ctrl+Enter runs all that is written, and after `each` or `if` it goes on in the next line until one is left empty. A whole program is a single step to undo, and if any of it fails, nothing changes and it says in which line.

```iro
x = 0 ... 5
each x
    layer = Layer(`layer ${x + 1}`)
    layer.index = x
    guide = layer.guides[0] = Guide(`${layer.name} guide`)
    guide.x = .5 * doc.width
    guide.y = .5 * doc.height
```

## Everything follows what it was made of

There is one rule, and it has no exceptions: **what is assigned stays tied to what it speaks of**. `!` takes only the value of now.

```iro
a = doc.width / 2       // half of the canvas, whatever it measures
b = a                   // the same as a: if a changes, so does b
c = a!                  // what a is worth now, and nothing else
guide = Guide("half")
guide.x = b             // it moves when the canvas is resized, also by hand
```

So nothing can depend on itself. `a = a + 1` is an error, and what is meant is written `a = a! + 1` or `a = (a + 1)!`. For the same reason there is no `+=`. The same goes for `guide.x = guide.x! + 10`.

- Giving a property another value, or `guide.x = guide.x!`, takes its formula away. Dragging something that has a formula does not: it goes back to where the formula says.
- Inside of `each`, its variable is worth in each turn what it is worth in that turn.
- When something that a formula speaks of is deleted, the property keeps the value it had.
- The formulas are saved with the project. They are all in the **Formulas** panel, where they can be written too.

## Parameters

A variable that a property of the project follows becomes a parameter of the project by itself. `doc.param` makes one on purpose, and `doc.forget` takes it away.

The palettes of the colour panel are parameters too: the first colour of the palette `brand` is `brand_1`. `title.color = brand_1` links them, and `brand_1 = #336699` changes everything that follows it.

```iro
doc.param("title", "Hello")
doc.param("side", doc.width / 8)
words = Text(title, size = side, color = #d9c6b0)
words.x = (doc.width - words.width) / 2
title = "Good morning"
```

`d1`, `d2`... are the values of the relations of the canvas, in the order they were made. A formula can be written in a dimension itself: `d1 * 2`.

### Templates

A project with parameters is a template. From a terminal, without opening a window:

```powershell
Iro.exe --export card.png card.iro --set "title = \"Hello, Ana\"" --set "side = 200"
```

A picture can be a parameter too, and what is made from it goes with it:

```
doc.param("photo", "C:/photos/ana.jpg")
picture = Image(photo)
picture.effect("halo", points = [[0, 0, picture.palette[0]], [1, 0, picture.palette[0], 0]])
title = Text("Ana", color = complement(picture.palette[0]))
```

The project is not changed. It ends with 0 when it could be done; if not, it says why, and also when that parameter does not exist.

## Writing it

| | |
|---|---|
| Numbers, texts | `12`, `.5`, `"text"`, `'text'`, `` `with ${values} in it` `` |
| Colours | `#d9c6b0`, `#fff`, `rgb(217, 198, 176)`, `hsl(32, 35, 77)` |
| Others | `true`, `false`, `none`, `// a comment` |
| Lists | `[1, 2, 3]`, `list[0]`, `list[-1]` the last one, `list.length` |
| Ranges | `0 ... 5`, both ends in it; `0 ... 1 by .25` |
| Operations | `+ - * / %`, `== != < > <= >=`, `and or not` |
| Repeating | `each x`, when `x` is a list or a range, or `each i in 1 ... 4` |
| Choosing | `if`, `else if`, `else`; and for a value that follows, `choose(condition, yes, no)` |

What goes inside of something is written under it and further in. Things are called by their place or by their name: `doc.layers[0]`, `doc.layers["Sky"]`.

Functions: `abs min max round floor ceil sqrt sin cos tan atan clamp random choose text number print`, with angles in degrees. Of colours: `rgb hsl mix lighten darken saturate grey complement`; and each one has `red green blue hue saturation lightness`, that can be changed.

```iro
base = #336699
t = Text("Colour", color = mix(base, #ffffff, .5))
t.color.red = 255
each i in 0 ... 4
    s = Layer(`shade ${i}`)
    doc.select("rect", i * 40, 0, 40, 40)
    s.fill(darken(base, i * 10))
doc.select("none")
print(doc.pixel(10, 10), t.color.hue)
```

## What there is

`doc` is the canvas in front. Measures are pixels of the canvas, from its upper left corner, and `opacity` and the like go from 0 to 100. What is in *italics* is only to look at.

| | |
|---|---|
| Canvas | `name width height paper index active dpi unit mode references`, *`layers guides groups relations canvases project selection weight lines colors`* |
| `doc.weight` | *`x y lean_x lean_y left right top bottom spread`* |
| `doc.lines` | *`main meet calm firm dynamic order count`* |
| `doc.colors` | *`palette areas pulls roles better harmony fit inside dark light warm`* |
| Project (`doc.project`) | `name dpi aspect mode unit canvas`, *`canvases`* |
| Layer | `name x y width height index opacity blend visible locked parent keep_alpha follow mask_off on_mask references`, *`kind masked guides effects canvas palette`* |
| Picture, besides | `path`: another one goes in the same place, as high as it was |
| Text, besides | `text size color font style align leading tracking wrap wrap_height valign flow columns fit curve frame slide rise fallbacks`, *`letters nodes`* |
| Shape, besides | `color stroke stroke_width round cap join path`, *`nodes`* |
| Letter (`text.letters`) | `name advance path all`, *`letter index layer nodes`* |
| Node (`letter.nodes`) | `x y in_x in_y out_x out_y smooth`, *`index letter`* |
| Copy or mirror, besides | `axis mirror angle scale dx dy`, *`of`* |
| Guide | `name x y angle color visible locked parent layer`, *`kind`*; a line, `length` (0: it has no ends) and, when it has ends, `x2 y2`; an arc, `radius sweep`; a curve, `points closed curve` |
| Group | `name visible locked parent` |
| Relation | `value offset` (how far from what it measures its number is seen; 0, wherever it fits), *`kind from to from_point to_point`* |
| Effect | `on index`, *`kind layer`*, and its own |

`index` counts layers from the bottom, and `doc.layers` goes in that order. `paper` is a colour or `none`.

The effects and their values: `blur`: `radius`. `halo`: `right up left down x y blend symmetry inside islands tips hollows light points`, where each point is `[x, y, colour, opacity]`, and its colour can be `"auto"`: the one that comes out there of the other points, as much of each as it is opaque beside the rest, or all alike when none is seen, so that only its opacity is its own; `tips` and `hollows`, from 0 to 100, are how much the light that goes around the shape clears what is behind its tips and leaves its hollows darker, and `light`, from 100 to 400, how big that light is. `color`: `warmth tint exposure contrast saturation`. `levels`: `black middle white darkest lightest`. `fill`, a colour over what the layer has and only there: `shape` (`solid linear radial conic`), `relative` (to the `content` of the layer or to the `document`), `blend opacity angle scale x y`, `color`, that of the first stop, and `stops`, each one `[place, colour, opacity]` with the place from 0 to 1.

`weight`, `lines` and `colors` are what the composition measures as it is seen, without guides. All goes from 0 to 100 but for `x` and `y`, that are the centre of gravity, and `lean_x` and `lean_y`, that go from -100 to 100: how far it is from the middle. `main` has the directions there are most of, each as `[degrees, part]`, clockwise from the horizontal; `meet` is the place where many lines aim, `[x, y]`, or `none`. `calm`, `firm` and `dynamic` are what lies, what stands and the rest. The lists of `colors` are in the same order, from what there is most of: `areas` is what each one takes, `pulls` how much of the weight is its own, `roles` one of `neutral fits accent contrast faint stray rival`, and `better` the nearest one that goes with the others. `harmony` is one of `complement split triad square tetrad analogous one`, or `none` when all are greys. They are measures, and not marks: a composition may lean on purpose.

A shape is a layer made of curves, that is sharp at any size. `color` is what fills it and `stroke` its line, and either can be `none`; `round` is the radius of its corners between straight sides, and the nodes stay where they were. `cap` is `butt`, `round` or `square`, and `join`, `miter`, `round` or `bevel`. Its nodes, and a path that is given, are in square pixels, those of the canvas unless the project says that they are not square: what moves, turns or scales the layer does not change them. Each of their six numbers can follow anything:

```iro
doc.param("progress", 40)
r = Shape("rectangle", 100, 100, 300, 80, color = #d9c6b0, round = 12)
r.nodes[1].x = 100 + progress * 3
r.nodes[2].x = 100 + progress * 3
```

Where a text goes is said by some of its properties:

- `wrap` is the width of its box and `wrap_height` its height (0: as much as it takes). `valign` is where the lines go in it: `top`, `middle`, `bottom`, or `spread` from one end to the other.
- `flow` is `across`, `down` (in columns, with Japanese and Chinese standing and the rest turned) or `upright` (in columns, with every letter standing). `columns` says to which side the next one goes: `left` or `right`.
- `curve` is what it goes along and `frame` what it goes inside of: the `d` of an SVG path, a drawing, or `none`. Given a drawing, the text goes on following it when it changes. `nodes` are those of that curve, and can follow anything. `slide` is how far along the curve it begins, and `rise` how far from it.
- `fit = true` makes each line as big as it takes to fill the box, the frame or the curve, and shares the words among as many lines as fill it best. Words are not split.
- `fallbacks` are the fonts for the characters that `font` does not have, in order and as many as there are: `["MS Gothic", "Segoe UI Symbol/Regular"]`.

```
ring = Shape("ellipse", 100, 100, 400, 400, color = none, stroke = #d9c6b0)
t = Text("Every line grows until it fills the circle", align = "center", fit = true)
t.frame = ring
```

`letters` are those of a text that are drawn by hand, and not as the font has them. `all`: every letter that is the same looks so. A node is a point of its outline, with what pulls from before (`in_x`, `in_y`) and to the next one (`out_x`, `out_y`): six numbers that can follow anything, as all the others. They are in the plane of the letter, in sizes of the text from where the letter stands, with y going down: they do not change when the text is moved, turned or made bigger. Moving a node takes along what pulls from it. `path` is all of it as the `d` of an SVG path; a whole SVG can be given.

`palette` are the colours a layer is made of, the most representative first and at most five: `layer.palette[0]`.

```iro
logo = Text("BOLO", size = 200)
o = logo.letter("O")
o.nodes[0].x = doc.width / 4000
o.nodes[1].y = o.nodes[0].y * .9
logo.wear(3, none)
```

- `blend`: `normal darken multiply colorburn linearburn lighten screen colordodge add overlay softlight hardlight difference exclusion hue saturation color luminosity`
- `references`: the ones that are seen, and pull: a list of `corners middles center sides axes diagonals`, `"all"` or `none`. Those of a layer come from what is painted on it, and turn with it
- `symmetry`: `all both sides updown none`
- `curve`: `through smooth bezier`; `align`: `left center right`; `tip`: `hard medium soft air ring hollow`
- `mode`: `rgb hsb cmyk gray bitmap`; `unit`: `px mm cm in pt pc`

## Making things

Any property can be given when something is made, as `name = value`, and it follows what it speaks of.

| | |
|---|---|
| `Layer(name)` | An empty layer over the active one |
| `Text(text)` | |
| `Shape(path)` | A vector layer, from the `d` of an SVG path or a whole SVG |
| `Shape("rectangle", x, y, width, height)`, `Shape("ellipse", x, y, width, height)`, `Shape("line", x, y, x2, y2)` | |
| `Shape("star", x, y, radius, points, inner)`, `Shape("polygon", x, y, radius, sides)` | `inner`, from 0 to 1 of the radius |
| `Image(path)` | A picture, as big as it fits |
| `Guide(name)` | A straight line: vertical in the middle, if nothing else is said |
| `Arc(x, y, radius, from, sweep)` | A circle, without the last two |
| `Line(x, y, x2, y2)` | A guide that ends, from one place to the other |
| `Curve([[x, y], ...])` | Through those points |
| `Rectangle(x, y, width, height)`, `Polygon(x, y, radius, sides)` | A group of guides, tied so that they go on being that when one is moved |
| `Group(name, [things])` | Layers, guides and other groups |
| `Canvas(name, width, height)` | |

## The tools

On the canvas:

| | |
|---|---|
| `doc.select(kind, ...)` | `"all"`, `"none"`, `"invert"`, `"layer"`; `"rect"` or `"ellipse"`, x, y, width, height; `"lasso"`, points; `"wand"`, x, y, tolerance; `"grow"` or `"feather"`, pixels; `"move"`, x, y. And `way = "new"`, `"add"`, `"take"` or `"cross"`, `feather =`, `touching =`, `every_layer =` |
| `doc.relate(kind, a, b, value)` | `"distance"`, `"angle"`, `"parallel"`, `"perpendicular"`, `"tangent"`, `"coincident"` or `"equal"`, between guides, layers and the places of the canvas, below. The first one stays. And `along = "x"` or `"y"`, `inside =`, and `from =` and `to =`: by which of its places |
| `doc.resize(width, height, x, y)` | Cuts or widens; the old corner goes to `x, y` |
| `doc.turn(how)` | `"right"`, `"left"`, `"half"`, `"flip_x"`, `"flip_y"` |
| `layer.export(path)`, `group.export(path)`, `doc.export(path, only = [a, b])` | Only that, on nothing: what is under it is not there, and what was hidden is seen if it is asked for by itself. With `trim = false`, as big as the canvas; with `trim = true`, only the part with something, as it is for a layer or a group |
| `doc.export(path, quality =, alpha =)` | PNG, JPEG, TIFF, BMP or SVG, by its extension. In an SVG vector layers and texts are curves, and the rest pictures |
| `doc.pixel(x, y)` | Its colour, or `none` |
| `doc.flatten()`, `doc.copy()`, `doc.delete()` | |

On a layer:

| | |
|---|---|
| `paint(points)`, `erase(points)` | A stroke through `[[x, y], ...]`, or `[x, y, pressure]` with pressure from 0 to 1. `size radius hardness opacity flow spacing color tip shape brush start closed`, and what is below |
| `fill(colour, opacity =)` | What is selected, or all of it |
| `effect(kind, ...)` | A new one, over the others |
| `move(x, y)`, `rotate(degrees)`, `scale(k)` or `scale(x, y)` | From where it is |
| `skew(right, down)` | How many degrees its sides lean; the second one may be left out |
| `distort([[x, y], ...])` | Where its four corners go, around it from the upper left one: in perspective, if it has to be |
| `flip(how)` | `"x"`, `"y"`, `"right"`, `"left"`, `"half"` |
| `mask(how)` | `"show"`, `"hide"`, `"invert"`, `"apply"`, `"remove"`: from what is selected |
| `mirror(guide)`, `copy(name)` | One that always shows the same; or another one |
| `white()`, `white(x, y)` | White balance: by itself, or that point is white |
| `say_as(text)` | Two texts that always say the same; `none` lets go |
| `outline()`, `outline(tolerance)` | What it has as the `d` of an SVG path, with curves: `paint(points, shape = layer.outline()!)`. The tolerance is in thousandths of its longest side |
| `silhouette()`, `silhouette(columns, rows)` | How much of it there is in each place, as the matrix of a brush: `paint(points, shape = layer.silhouette())`. Without numbers, as many points as it needs; with one, the rows go with the columns |
| `letter("O")` | Of a text: a letter to be drawn by hand, that begins as the font has it. The first one for an O is for all of them |
| `wear(place, letter)` | Only the letter in that place, or in those of a list or a range, looks like that one; `none`, as the font says |
| `letter.split(node, t)`, `letter.circle(x, y, radius)` | One more node after that one, from 0 to 1 of the way; one more curve. A letter and a node have `delete()` too |
| `split(node, t)` | Of a shape: one more node after that one |
| `merge()`, `clear()`, `rasterize()`, `bake()`, `untouch()`, `delete()` | With the one under it; its pixels; as pixels; its effects as pixels; without what was painted on a text |

Guides, groups, relations and effects have `delete()`, and groups `ungroup()`. `command(id)` runs any command of the menus once the program ends.

```iro
sky = doc.layers[0]
sky.fill(#1b2a41)
sun = Layer("sun")
doc.select("ellipse", doc.width / 2 - 40, 40, 80, 80)
sun.fill(#ffd27a)
doc.select("none")
sun.effect("halo", right = sun.width / 2, up = 40, left = 40, down = 40, blend = "screen")
sun.x = (doc.width - sun.width) / 2
hill = Layer("hill")
hill.paint([[0, 380], [200, 330], [420, 390], [600, 340]], size = 90, color = #0c1522, hardness = 100)
a = Guide("left", x = 60)
b = Guide("right", x = 500)
margin = doc.relate("distance", a, b, 400)
margin.value = doc.width / 2
```

### Places to tie things by

The places of the canvas are written as they are: `doc.relate("distance", guide, "bottom left", 50, along = "x")`. Those of a layer, or of a guide, go in `from` and `to`. Between two places of the same layer it is how big the layer is, and stretches it: `doc.relate("distance", a, a, 300, from = "top left", to = "top right")`.

- Of the canvas and of layers: `top left` (in the canvas it is `origin`), `top`, `top right`, `left`, `center`, `right`, `bottom left`, `bottom`, `bottom right`; and these lines: `left side`, `top side`, `right side`, `bottom side`, `vertical middle`, `horizontal middle`, `diagonal down`, `diagonal up`
- Of a line with ends or an arc: `start end middle`; of a circle: `center right top left bottom`; of a curve, the number of its point, from 0

```iro
base = Line(100, 300, 300, 300)
doc.relate("distance", base, "bottom left", 50, along = "x", from = "start")
doc.relate("distance", base, "bottom left", 30, along = "y", from = "start")
a = Text("One", x = 60, y = 60)
b = Text("Two", x = 300, y = 200)
doc.relate("distance", b, a, 50, along = "x", from = "bottom", to = "center")
doc.relate("distance", b, a, 100, along = "y", from = "bottom", to = "center")
```

## Brushes

`size` is the whole width of the brush and `radius` half of it: from the centre of its shape to the farthest point of it. The panel shows the whole width, and neither has an upper limit. `brush = "name"` takes one of those kept in the panel, and whatever is said besides goes over it.

`shape` is one of `hard medium soft air ring hollow square diamond triangle star flat spray`, the `d` of an SVG path or a whole SVG, or a matrix, by rows. Names and paths are curves, exact at any size; `layer.outline()` gives the path of what a layer has. A row is a text, where a blank or a dot paints nothing, a figure that many tenths and any other letter all of it; or a list of numbers from 0 to 1. The matrix says with how much detail the brush is drawn, and not its pixels: what is painted is one smooth blot at any size, or several if they are apart. Its centre is that of the space taken by the points that paint.

`angle skew_x skew_y` (degrees) and `scale width height fade` (% more or less than what it is) change it as the stroke goes: a number, that is always so, or `[[pixels, value], ...]` over the way gone since the first touch. It begins at 0, and where it ends it begins again. `start` says how many pixels are gone already when a stroke begins, to go on from another one, as clicks do by hand.

```iro
dots = Layer("dots")
dots.paint([[80, 90], [560, 90]], radius = 26, spacing = 110, shape = ["##....", "##..55", "##..55", "##...."], angle = [[0, 0], [240, 180]])
dots.paint([[80, 200], [560, 200]], radius = 18, shape = "flat", scale = [[0, -60], [60, 0], [120, -60]])
```
## For an agent

It is the same language: whoever writes it only needs this page. What there is can be asked (`doc.layers.length`, `layer.kind`, `doc.pixel(x, y)`), the value of the last line is what it answers, and an error says its line and leaves the project as it was. `src/script/session.h` is where programs come in.
