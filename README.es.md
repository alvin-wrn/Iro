<p align="center"><img src="assets/iro.svg" width="96" alt=""></p>

<h1 align="center">Iro</h1>

<p align="center">Un editor de imágenes para Windows, escrito desde cero en C99, sin dependencias.<br><a href="README.md">English</a></p>

![El espacio de trabajo de Iro](docs/workspace.png)

Iro es joven y se sigue construyendo desde los cimientos.

## Qué hace

- **Proyectos con varios lienzos**, cada uno con su tamaño, sus capas y sus guías. Medidas para pantalla, impresión, redes sociales, cine, fotografía, cómic e iconos, o por proporción, en píxeles, milímetros, centímetros, pulgadas, puntos o picas, con píxel cuadrado o no. Las plantillas se buscan, editan, clonan y marcan como favoritas, y puedes añadir las tuyas.
- **Un inicio** con tus proyectos recientes, cuando no hay ninguno abierto.
- **Tres formas de guardar los archivos de un proyecto**: enlazados donde están, copiados en la carpeta del proyecto, o todo dentro de un solo `.irop`, que es un ZIP.
- **Transformar** una capa o un lienzo: reflejar, girar cualquier ángulo y escalar.
- **Modos de color**: RGB, HSB, CMYK, escala de grises y mapa de bits. La pantalla muestra lo que cada uno puede dar.
- **Capas** con modos de fusión, opacidad, bloqueo de la capa o de su transparencia, combinar y acoplar.
- **Reglas, guías e imán**, con alcance y fuerza configurables, y una **rejilla** con los tercios, la sección y la espiral áureas, diagonales y zonas seguras encima.
- **Guarda** su propio [archivo de proyecto](docs/project-format.md) y **exporta** PNG, JPEG, TIFF y BMP con el perfil de color incrustado: sRGB, Display P3, compatible con Adobe RGB, CMYK, grises o mapa de bits.
- **Un espacio de trabajo tuyo.** Los paneles se acoplan a cualquier lado, se agrupan en pestañas o se dejan flotando.
- **Herramientas**: mover, pincel, borrador, cuentagotas, mano y zoom, y deshacer para todo.
- **Color** por rueda, HSB, RGB, HSL, CMYK, grises o hexadecimal.
- **Propiedades** de la herramienta en uso.
- **Monitor de recursos**: cada núcleo e hilo, la memoria y las tarjetas gráficas, con la parte que es de Iro.
- **Dibuja con lo que más conviene**: GPU dedicada, GPU integrada o procesador. En modo automático mira el hardware y la alimentación; puedes elegir a mano cuando quieras, sin reiniciar.
- **Complementos**: idiomas, temas y extensiones, que se instalan desde el propio programa.

Lo que todavía no hace: abrir imágenes de otros formatos, colocar imágenes, selecciones, texto, presión del lápiz.

El CMYK de Iro es un modelo propio de dos tipos de impresión, no el perfil medido de una prensa. Pregunta a tu imprenta cómo quiere el archivo.

## Compilar

Solo hace falta GCC para Windows, con `windres` ([WinLibs](https://winlibs.com), por ejemplo). El script de compilación es un programa en C:

```powershell
gcc build.c -o build.exe
.\build.exe
.\build\release\Iro.exe
```

`.\build.exe test` compila las pruebas y las ejecuta; `.\build.exe debug` compila con símbolos.

## Ampliarlo

La documentación está en inglés: [arquitectura](docs/architecture.md), [archivo de proyecto](docs/project-format.md), [extensiones](docs/extensions.md), [idiomas y temas](docs/languages-and-themes.md) y [publicación](docs/publishing.md).

## Licencia

[MIT](LICENSE)
