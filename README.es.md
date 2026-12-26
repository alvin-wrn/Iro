<p align="center"><img src="assets/iro.svg" width="96" alt=""></p>

<h1 align="center">Iro</h1>

<p align="center">Un editor de imágenes para Windows, escrito desde cero en C99, sin dependencias.<br><a href="README.md">English</a></p>

![El espacio de trabajo de Iro](docs/workspace.png)

Iro es joven y se sigue construyendo desde los cimientos.

## Qué hace

- **Proyectos con varios lienzos**, cada uno con su tamaño, sus capas y sus guías. Medidas para pantalla, impresión, redes sociales, cine, fotografía, cómic e iconos, o por proporción, en píxeles, milímetros, centímetros, pulgadas, puntos o picas, con píxel cuadrado o no. Las plantillas se buscan, editan, clonan y marcan como favoritas, y puedes añadir las tuyas.
- **Un inicio** con tus proyectos recientes, cuando no hay ninguno abierto.
- **Tres formas de guardar los archivos de un proyecto**: enlazados donde están, copiados en la carpeta del proyecto, o todo dentro de un solo `.irop`, que es un ZIP.
- **Abre y coloca imágenes**: PNG, JPEG, TIFF, BMP, GIF, WebP y JPEG XL, abriéndolas, soltándolas o pegándolas, y teniendo en cuenta su perfil de color. Una imagen colocada sigue apuntando a su archivo: puedes escalarla y girarla otra vez sin perder nada.
- **Dibujos vectoriales**: rectángulos, elipses, estrellas, polígonos, líneas y una pluma, cada uno en una capa que nunca se vuelve píxeles. Sus nodos se cambian en el lienzo, con sus tiradores o tirando de la propia curva; su relleno, trazo, extremos y esquinas redondas, cuando quieras.
- **Texto** escrito directamente en el lienzo, que siempre se puede volver a escribir: cualquier fuente del equipo, o un archivo tuyo en TTF, OTF, WOFF o WOFF2, con kerning, interlineado, espaciado, alineación y cajas, también centrado en altura.
- **Texto con la forma que quieras**, y se escribe en él mientras la tiene: **sobre una curva** que dibujas nodo a nodo, **dentro** de un círculo o de cualquier dibujo, o en **columnas verticales**, como en japonés. Puede **llenar** el espacio, con cada línea creciendo hasta lograrlo. Y tantas **fuentes de respaldo** como quieras, en orden, para lo que la primera no tenga.
- **Pinceles que dibujas con curvas**: nodos, mano alzada, polígonos, rectángulos y elipses que suman o recortan, en un plano sin límites que se puede abrir en grande. Una estrella es una estrella a 20 píxeles y a 4000. Cuánto pinta cada sitio se modela como un relieve.
- **Lo pintado sigue nítido**: cada trazo se recuerda, así que de cerca, y al escalar o girar su capa, se vuelve a dibujar a la resolución a la que se ve. Lo que cambia a lo largo del trazo continúa de un clic al siguiente.
- **Trazos que siguen las guías**: cerca de una, el imán lleva el pincel por la recta, el círculo o la curva. Alt y arrastrar con el botón derecho cambia su tamaño, y Ctrl y clic toma el color bajo el ratón con cualquier herramienta.
- **Efectos que siempre se pueden cambiar**, dentro de su capa en la lista, para ordenarlos o soltarlos en otra: desenfoque, niveles, ajustes de color, un **color o degradado** sobre la capa, relativo a ella o al documento, y el **halo**, que es sombra, resplandor y contorno en uno: se dibuja con puntos de color en un plano cuyo centro es el borde de la capa, visto desde arriba o en relieve, con la simetría que quieras, hacia fuera o hacia dentro, para toda la capa o para cada una de sus islas. Hay halos ya hechos para empezar, puedes guardar los tuyos, y un punto puede tomar por sí solo el color que resulta de los que lo rodean. Son de la capa y no de sus píxeles: un texto desenfocado sigue siendo un texto en el que puedes escribir.
- **Pintar sobre un texto** sin perder el texto: lo que pintas o borras es de cada letra, va con ella cuando escribes alrededor, se escala con ella y se va con ella.
- **Selecciones**: rectángulo, elipse, lazo y varita mágica, que suman, quitan y cruzan, con borde suave, y que se amplían o reducen. Lo seleccionado es lo que pintas, mueves, giras, copias o borras.
- **Máscaras de capa** en las que se pinta como en una capa, también sobre imágenes y textos.
- **Presión del lápiz** para el tamaño y el flujo del pincel, y el otro extremo del lápiz borra.
- **Balance de blancos** señalando algo que deba ser blanco, o automático.
- **Capas vinculadas**: una que siempre se mueve con otra y no responde al ratón, o textos que dicen lo mismo, cada uno en su sitio y con su estilo.
- **Transformar** una capa o un lienzo: reflejar, girar cualquier ángulo y escalar.
- **Modos de color**: RGB, HSB, CMYK, escala de grises y mapa de bits. La pantalla muestra lo que cada uno puede dar.
- **Capas** con modos de fusión, opacidad, bloqueo de la capa o de su transparencia, combinar y acoplar.
- **Capas y guías en grupos**, en la misma lista, para nombrarlas, ocultarlas, bloquearlas y moverlas juntas. Los proyectos con **cientos de capas** siguen yendo rápido.
- **Relaciones**, como en un plano: una cota entre dos guías, entre dos capas o de cualquiera de ellas al origen, que se cambia con un doble clic; un ángulo, paralelas, perpendiculares y tangentes. Si una se mueve, la otra la mantiene, y una cota que contradice a otras se rechaza, con esas en rojo. Pulsa una recta, sea una guía o el borde de una capa, y su cota sigue al cursor: en X, en Y o recta, según dónde la pongas. Pulsa dos y el arco va al ángulo que señalas. Un clic la acepta y un número la cambia. Cada clase es una herramienta de la barra, y en la lista cada capa tiene una carpeta con las suyas. Una guía también puede ir con una capa.
- **Capas vivas**: copia o espejo de otra capa, a una distancia, un ángulo y un tamaño, o reflejada en una guía. Lo que se hace en una aparece en la otra.
- **Una consola y un lenguaje propio** (F12), para [escribir lo que se hace a mano](docs/scripting.md): capas, guías, pintar, selecciones, texto, efectos, exportar. Todo sigue a aquello de lo que está hecho: `guide.x = doc.width / 2` se queda en el medio cuando cambia el lienzo.
- **Parámetros y fórmulas**: casi cualquier valor puede salir de otros, como `d1 * 2` en una cota o un color hecho a partir de otro. Un proyecto con parámetros es una **plantilla**, que se exporta con otros valores desde una terminal, sin abrir ninguna ventana.
- **Reglas, guías e imán**, con alcance y fuerza configurables. Las guías son **rectas** con cualquier ángulo, **círculos y arcos** trazados desde el centro o por puntos, y **curvas**: por sus puntos, suaves o Bézier cúbicas. Cada una tiene su nombre, su color y su sitio en píxeles, en cualquier otra unidad o en **porcentaje**. Y una **rejilla** con los tercios, la sección y la espiral áureas, diagonales y zonas seguras encima.
- **Guarda** su propio [archivo de proyecto](docs/project-format.md) y **exporta** PNG, JPEG, TIFF y BMP con el perfil de color incrustado: sRGB, Display P3, compatible con Adobe RGB, CMYK, grises o mapa de bits.
- **Exporta SVG** con cada capa en su sitio: los dibujos y los textos como curvas, un desenfoque como filtro, y lo pintado y los halos como imagen. Dice qué capas llevan una parte en píxeles.
- **Exporta solo lo que elijas**: unas capas o grupos, juntos o un archivo por cada uno, recortados a lo que ocupan.
- **Un espacio de trabajo tuyo.** Los paneles se acoplan a cualquier lado, se agrupan en pestañas o se dejan flotando.
- **Herramientas** por familias: las de las **guías**, que nunca salen en la imagen, a un lado de una línea, y las que la hacen al otro. Y deshacer para todo.
- **Color** por rueda, HSB, RGB, HSL, CMYK, grises o hexadecimal.
- **Propiedades** de la herramienta en uso.
- **Monitor de recursos**: cada núcleo e hilo, la memoria y las tarjetas gráficas, con la parte que es de Iro.
- **Dibuja con lo que más conviene**: GPU dedicada, GPU integrada o procesador. En modo automático mira el hardware y la alimentación; puedes elegir a mano cuando quieras, sin reiniciar.
- **Complementos**: idiomas, temas y extensiones, que se instalan desde el propio programa.

Lo que todavía no hace: lazo recto, degradados y curvas.

De los formatos que abre: las animaciones (GIF, WebP, JPEG XL) muestran su primer cuadro; no se leen los JPEG de 12 bits, sin pérdida o con codificación aritmética, los TIFF con compresión de fax ni los JPEG XL con «splines», y no se añade el grano que un JPEG XL puede pedir. AVIF y HEIC todavía no están. El texto no tiene ligaduras ni escrituras que unen sus letras o van de derecha a izquierda, y las fuentes variables se usan tal como vienen por defecto.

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

La documentación está en inglés: [arquitectura](docs/architecture.md), [el lenguaje](docs/scripting.md), [archivo de proyecto](docs/project-format.md), [extensiones](docs/extensions.md), [idiomas y temas](docs/languages-and-themes.md) y [publicación](docs/publishing.md).

## Licencia

[MIT](LICENSE)
