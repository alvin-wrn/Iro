# Languages and themes

Neither needs a compiler.

## A language

```
plugins/languages/<id>/plugin.json
plugins/languages/<id>/strings.json
```

Copy the folder [`en`](../plugins/languages/en) and translate the right side of each line. `id` and `locale` are the code of the language: `fr`, `pt-BR`. The file must have exactly the keys of the English one; publishing checks it. In the program, a missing text is shown in English.

## A theme

```
plugins/themes/<id>/plugin.json
plugins/themes/<id>/theme.json
```

Colors are `#rrggbb` or `#rrggbbaa`.

| Key | Where |
|---|---|
| `window` | Behind the panels, and the gaps between them |
| `surface` | Panels |
| `raised`, `hover`, `press` | Controls: at rest, under the mouse, pressed |
| `text`, `muted` | Text, and text of less weight |
| `accent`, `onAccent` | What is chosen, and what is written on it |
| `popup` | Menus and dialogs |
| `pasteboard` | Around the canvas |
| `checkerA`, `checkerB` | The squares under what is transparent |
| `danger`, `shadow` | Errors; shadows |

There are no lines between things in Iro, so `window`, `surface` and `raised` have to be told apart from each other.

`preview`, in `plugin.json`, has five colors for the picture in the list: `window`, `surface`, `raised`, `accent` and `text`.
