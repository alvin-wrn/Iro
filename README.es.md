<p align="center"><img src="assets/iro.svg" width="96" alt=""></p>

<h1 align="center">Iro</h1>

<p align="center">Un editor de imágenes para Windows, escrito desde cero en C99, sin dependencias.<br><a href="README.md">English</a></p>

![El espacio de trabajo de Iro](docs/workspace.png)

Iro acaba de nacer: esta es su primera versión, la base sobre la que se construirá el resto.

## Qué hace

- **Un espacio de trabajo tuyo.** Empieza vacío y tú eliges qué ver. Los paneles se acoplan a cualquier lado, se agrupan en pestañas o se dejan flotando.
- **Lienzo** con pincel, borrador, cuentagotas, mano y zoom, y deshacer.
- **Color** por rueda, HSV, RGB o hexadecimal.
- **Propiedades** de la herramienta en uso.
- **Monitor de recursos**: cada núcleo e hilo, la memoria y las tarjetas gráficas, con la parte que es de Iro.
- **Dibuja con lo que más conviene**: GPU dedicada, GPU integrada o procesador. En modo automático mira el hardware y la alimentación; puedes elegir a mano cuando quieras, sin reiniciar.
- **Complementos**: idiomas, temas y extensiones, que se instalan desde el propio programa.

Lo que todavía no hace: abrir o guardar imágenes, capas, selecciones, presión del lápiz.

## Compilar

Solo hace falta GCC para Windows, con `windres` ([WinLibs](https://winlibs.com), por ejemplo). El script de compilación es un programa en C:

```powershell
gcc build.c -o build.exe
.\build.exe
.\build\release\Iro.exe
```

`.\build.exe test` compila las pruebas y las ejecuta; `.\build.exe debug` compila con símbolos.

## Ampliarlo

La documentación está en inglés: [arquitectura](docs/architecture.md), [extensiones](docs/extensions.md), [idiomas y temas](docs/languages-and-themes.md) y [publicación](docs/publishing.md).

## Licencia

[MIT](LICENSE)
