# Extensions

An extension is a DLL that exports one function. The header [`sdk/iro.h`](../sdk/iro.h) is all it needs, and documents every call.

```c
#include "iro.h"

static const IroHost *iro;

static void run(void *user) { (void)user; iro->set_color(0xFFD9C6B0); }

IRO_EXPORT int iro_extension(const IroHost *host, IroExtension *self)
{
    if (host->api != IRO_API) return 0;
    iro = host;
    return iro->add_command(self, &(IroCommand){
        .id = "logo", .label = "Color of the logo", .menus = "color", .run = run });
}
```

## What it can add

- **Panels** (`add_panel`): tabs that dock like any other.
- **Commands** (`add_command`): entries in the menus of the title bar (`file`, `edit`, `image`, `layer`, `select`, `view`, `window`) and in the context menus (`canvas`, `color`, `tab`), with a key if wanted.
- **Tools** (`add_tool`): with their own properties.
- **Filters** (`filter`): your function gets the active layer tile by tile, on every processor, as one step of undo.

What takes time goes through `job`, so that the interface never stops.

Three small ones to start from: [`palette`](../plugins/extensions/palette), a panel; [`spray`](../plugins/extensions/spray), a tool; [`invert`](../plugins/extensions/invert), a filter.

## Files

```
plugins/extensions/<id>/plugin.json
plugins/extensions/<id>/*.c
```

```json
{
  "id": "palette",
  "type": "extension",
  "api": 1,
  "version": "1.0.0",
  "name": "Palette",
  "author": "You",
  "description": { "en": "In English", "es": "En español" },
  "entry": "palette.dll",
  "icon": "M4 5h16v14H4z"
}
```

`id` is the name of the folder and of the DLL. `icon` is the `d` of an SVG path in a box of 24 x 24, drawn as a line.

## Trying it

`build.exe plugins` builds every extension. This makes a catalog of what was built, and then tells Iro to read it instead of the one on GitHub:

```powershell
.\build\release\tools\mkindex.exe build/release/plugins local
```

```powershell
$env:IRO_CATALOG = "$PWD/build/release/plugins"; .\build\release\Iro.exe --data build/data
```

`--data` keeps the settings in another folder, away from yours.

An extension is code with the same powers as the program itself. Install only those you trust.
