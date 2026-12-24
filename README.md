<p align="center"><img src="assets/iro.svg" width="96" alt=""></p>

<h1 align="center">Iro</h1>

<p align="center">An image editor for Windows, written from scratch in C99, without dependencies.<br><a href="README.es.md">Español</a></p>

![The workspace of Iro](docs/workspace.png)

Iro is young: this is its first version, with the ground on which the rest will be built.

## What it does

- **A workspace of your own.** It starts empty and you choose what to see. Panels can be docked at any side, grouped in tabs, or left floating.
- **Canvas** with brush, eraser, eyedropper, hand and zoom, and undo.
- **Color** by wheel, HSV, RGB or hexadecimal.
- **Tool properties** for the tool in use.
- **Resource monitor**: every core and thread, memory and graphics cards, with the part that is Iro's.
- **Draws with what suits best**: dedicated graphics card, integrated graphics card or processor. In automatic mode it looks at the hardware and at the power supply; you can choose by hand at any time, without restarting.
- **Add-ons**: languages, themes and extensions, installed from inside the program.

What it does not do yet: open or save images, layers, selections, pen pressure.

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
| [Extensions](docs/extensions.md) | Panels, tools, filters and menu entries, in a DLL |
| [Languages and themes](docs/languages-and-themes.md) | Two small JSON files |
| [Publishing](docs/publishing.md) | How an add-on gets to everybody |

## License

[MIT](LICENSE)
