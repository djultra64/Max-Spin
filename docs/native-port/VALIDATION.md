# Validación del port en Windows y Linux

## 2027-01-01 · Correcciones locales posteriores a 0.4.0

Estas mediciones corresponden a las pruebas de desarrollo de 0.4.1.
La versión 0.4.0 no contiene estos cambios. Las pruebas de menú y partido usaron datos
aislados. FRAME-OUTPUT registra el intervalo entre presentaciones aceptadas por
Vulkan, incluidas las intermedias. La medición termina antes del barrido físico.

### Linux

- HTPC con RADV. En 0.4.0, Sampras contra Hewitt en Melbourne producía
  triángulos estirados en Raphael (1002:164e). En el mismo equipo, la
  expansión de índices dejó limpios el saque, la repetición y la vuelta.
  La RX 9070 XT (1002:7550) conservó los índices, sin artefactos observados.
- En el cierre con 77 combinaciones, Raphael registró 918 intervalos en juego
  con p95 de 16,75 ms y máximo de 33,357 ms. La repetición tuvo 349 intervalos
  con 171 intermedias, p95 de 17,00 ms y máximo de 33,398 ms. La apertura
  alcanzó 56,634 ms con 41,137 ms de inactividad y sin compilación.
- Ally con Ryzen Z1 Extreme (1002:15bf). Individuales femeninos con selección
  aleatoria, dobles femeninos y dobles masculinos. En estos últimos se
  confirmó la pareja de dos altas v2 frente a dos originales.
- Pruebas de CPU e integración en Linux, 152 casos, 13 omitidos.
  El reloj pasó 52 pruebas y la simulación de turnos terminó sin errores.

### Windows

- RTX 2060 (10de:1e89). Selección de dos y cuatro puestos. En dobles
  masculinos, 1 272 intervalos de juego con p95 de 17,00 ms y máximo de
  18,196 ms. En la reacción hubo 68,152 ms con 48,65 ms de compilación.
  En dobles femeninos se registró hasta 121,256 ms en la reacción al
  preparar materiales ausentes. Ambas mediciones preceden al catálogo de 102.
- Pruebas de CPU e integración en Windows, 145 casos, 28 omitidos.
  El reloj pasó 52 pruebas y la simulación de turnos terminó sin errores.

### Comprobación de la preparación

La precarga final sin iniciar el partido produjo el mismo índice en la Ally y
en Windows. Se generaron 517 programas de vértice y 31 materiales locales.
Cada GPU cargó 102 de 102 combinaciones y 99 módulos en frío y al repetir.
El segundo arranque reutilizó los 517 programas. El índice incluye las 78
combinaciones observadas en el cierre de Raphael y las 79 de su comparación
anterior, incluida la vista de repetición de 640 × 360. Tres combinaciones
del mismo material de profundidad observado en otros partidos quedan bajo
demanda. La comparación de índices no mide el tiempo del siguiente partido.

### Cambio de la lista a la presentación de equipos

Se capturaron los cuadros consecutivos 2470 a 2485 en dobles masculinos
en la Ally y femeninos en Windows. En ambos equipos, 2470 a 2477 son
idénticos entre sí en cada sistema. El cuadro 2478 ya muestra los cuatro
modelos. Antes se intercalaban la cuadrícula original y un cuadro con
cuatro mandos sin asignar. El salto de carga en 2476 duró 148,195 ms
en la Ally y 512,750 ms en Windows. Se corrigió el contenido visible
durante esa espera. Sigue pendiente reducir la espera en sí.

## 2027-01-01 · Candidata 0.4.0 de Exhibición y paquetes v2

El contrato compara 36 funciones. La preparación desde carpeta extraída
mediante los argumentos de RecompLauncher terminó en Windows y Linux. La
primera ejecución en la ROG Ally X con RADV Phoenix mostró el selector con la
máscara ff00 y pasó a la pista con dos jugadores añadidos. El primer arranque
con la GeForce RTX 2060 en Windows descubrió lecturas exclusivas de MainMenu
que chocaban con la validación. La corrección afecta a los recursos de interfaz
del disco. Las evidencias de ejecución y las capturas se conservan fuera del
código público. La prueba de un tramo de juego no acredita un partido completo.

En Windows la primera transición con los jugadores añadidos devolvió 74.
Tras aislar la carpeta, se superaron los once casos nativos, incluidos el
bloqueo del directorio padre, el archivo ocupado temporalmente y el ocupado
de forma persistente. En la RTX 2060 se registraron dos procesos Vulkan,
el envío de 4096 bytes y el marcador Nadal 0, Agassi 15. La sesión salió
con estado cero. En ambas plataformas coincidieron el índice y el manifiesto
con ocho tenistas, solo Federer, una instalación vacía y la restauración.
Una copia dañada de Nadal produjo el mismo resultado que la carpeta vacía.
El empaquetador rechazó un binario que exigía glibc 2.38 con perfil 2.35.

La cabeza neutra tiene 3.284 filas y coincide con la malla local en los 4.360
triángulos UV sin degenerar. Las pruebas de CPU verifican el rechazo de
referencias desconocidas, archivos o miembros alterados, tramos cortados y
rangos fuera de límites.

## 2027-01-01 · Tenistas y presentación de la pista, prueba 06

En Linux se ejecutaron 85 pruebas del empaquetado, lectores, sesiones y perfil
del launcher y 6 de geometría de interfaz. Esquema de RecompLauncher validado.
Los ocho ZIP coinciden con el conjunto y pasan la validación con dos atuendos
por tenista. La prueba de retirada restauró el catálogo base. Se revisaron las
mallas en Vulkan con Intel UHD Graphics ADL-S GT1 8086:4688. En una ROG Ally X
con RADV Phoenix 1002:15bf y datos aislados se comprobaron Agassi y McEnroe y
después Nadal y Federer. En siete capturas de la presentación a 2560 × 1440,
la franja cubrió la primera columna de la pantalla. No se probó la interfaz
de RecompLauncher ni se ejecutó la versión de Windows.

## 2027-01-01 · Selector A de Exhibición, prueba 05

Dos sesiones acotadas en la ROG Ally X con Linux, Vulkan en AMD Ryzen Z1 Extreme
(RADV Phoenix 1002:15bf), entradas virtuales, partidas aisladas y capturas a
2560 × 1440. La segunda confirmó el salto de Custom a Federer, la selección
de Nadal y después de Federer para COM. El registro mostró que el gatillo
derecho pasó a potencia y el izquierdo volvió a dominio. Se inició Game y
se leyeron los dos uniformes elegidos, MSPIN1000 y MSPIN0900. La sesión
terminó durante el arranque del partido. Sin partida de Carrera ni partido
completo. Se validaron 11 pruebas de datos y bordes, incluidos los 16 perfiles
originales y los 8 añadidos. Windows pendiente. El control de paridad mantiene
bloqueada la publicación.

## 2027-01-01 · Bordes de los menús de Exhibición, prueba 04

Linux en ROG Ally X con AMD Ryzen Z1 Extreme, RADV Phoenix 1002:15bf. Los
procesos de prueba usaron mando virtual y partidas aisladas. Se comprobó a
2560 × 1440 el menú principal, Ajustes, tipo de estadio, pista y asignación de
mando. Antes del ajuste del video, las siete columnas finales de la pista tenían
el color RGB (35, 65, 195) en la fila central. En la última captura desapareció
y las franjas alcanzan ambos extremos. Se verificaron también los bordes del
video de Ajustes. Las cinco pruebas de geometría y tres de plantilla pasaron.
Las otras modalidades no tuvieron revisión visual completa. No se compiló ni
probó Windows y el contrato de paridad sigue bloqueando la publicación.

## 2027-01-01 · Selección de tenistas B, prueba local de Linux

Linux, ROG Ally X, AMD Ryzen Z1 Extreme, RADV Phoenix 1002:15bf. Se recorrió el
menú con mando virtual y partidas aisladas. La tabla del menú pasó de 99 a 107
registros, con máscara adicional ff00. Se observó la elección de Pioline y Sampras
y se verificaron las dos rutas MSPIN0900 y MSPIN1100 en la página de lanzamiento
de Federer contra Djokovic y en el proceso Game. El ensayo final verificó el
desplazamiento y el cambio separado de ambas poses en capturas de 2560 × 1440. Los
288 retratos se prepararon en la Intel UHD 8086:4688 con Vulkan. Pasaron 34
pruebas de formatos, selección, arranque y paquetes con datos privados. No se jugó
un partido completo. Sin compilación ni pruebas en Windows. La comprobación de
paridad detectó la diferencia declarada de Linux y bloquea la publicación.

## 2027-01-01 · Precarga y presentación de partido, revisión 10

Se usaron datos aislados y GPU física. Los intervalos se refieren a presentaciones
encoladas por la aplicación. No se observó el barrido de pantalla. Todas las
sesiones breves terminaron antes de validar una repetición completa.

### Linux

* Intel UHD ADL-S GT1, `8086:4688`, `06402008`. En la compilación de 60
  funciones pasaron los 44 pares de escenarios Vulkan y los tres estados de
  caché con validación. Se comprobaron avisos y bloques de 1 a 8 filas
  fragmentados palabra a palabra. Pasaron 98.304 pulsos, 15.360 solicitudes,
  8.193 señales, 4.099 lotes, 2.048 casos de descompresión y 4.096 rotaciones.
  El p95 de 512 avisos fue de 9 µs. En la base se comprobaron además 531
  programas con 6.372 muestras y cuatro pruebas de ritmo de fotogramas.
* ROG Ally X, AMD Z1 Extreme RADV PHOENIX, `1002:15bf`, `06802006`. En una
  sesión de 25 s de la compilación de 60 funciones se precargaron 91/91
  combinaciones en 32,59 ms. Se procesaron 893 cuadros y 14.183 señales,
  sin rechazos del reloj ni avisos de compatibilidad. Hubo 304.736 dibujos
  con copia de vértices sin agotar el almacén. Se contaron 923 lotes,
  83 desajustes, 166 cancelaciones y cero errores de copia. Quedaron 3.536
  registros en vuelo al cortar la prueba. Hubo 3.440.788 palabras escalares
  en el último muestreo del lector, con cero cabeceras desconocidas.
  El juego activo registró p95 de 17,00 ms, máximo de 20,26 ms y dos
  tardíos entre 291 intervalos. En reacción fueron 33,75 y 37,81 ms con
  un tardío entre 113. En la entrada hubo siete tardíos y un máximo de
  86,23 ms en el cuadro 25, con 60,60 ms de inactividad del consumidor,
  9,88 ms de GPU y cero de compilación. La base anterior midió 77,88 ms
  en ese mismo cuadro. El consejo de lectura anticipada se añadió después.
* HTPC, AMD Radeon RX 9070 XT RADV GFX1201, `1002:7550`, `06803002`.
  Prueba de la base de 53 funciones. Caché vacía en 6,828 s y reutilización
  en 0,094 s. El sondeo de capas cargó 91/91 y guardó 94 combinaciones.
  Pasaron 68 comprobaciones de paquetes. La sesión de 25,10 s cargó 94/94
  con 95 módulos en 2,65 ms. Sobre 927 cuadros, el tramo activo de 5,60 s
  midió 336 intervalos con p95 de 16,75 ms y máximo de 17,80 ms sin tardíos.
  La entrada tuvo dos tardíos de 54,31 y 40,63 ms. El cuadro 25 registró
  40,51 ms de inactividad y 6,76 ms de GPU sin compilación.
  Se observaron 94 desajustes, 188 cancelaciones, cero errores de copia,
  2.601 registros pendientes al cierre, 197 aperturas fallidas y un aviso
  de conformidad de RADV. Se reconstruyeron 103 enlaces de la interfaz
  en la copia temporal por limitaciones del montaje. Se validó la copia.
* Ubuntu 24, preparación sin renderizado. Seis pruebas unitarias. En una
  copia limpia, 517 compilados y 39 archivos restaurados en 10,399 s. La
  segunda ejecución reutilizó los 517 en 0,149 s. Tras dañar un módulo de
  cada etapa y el índice en la copia, recompiló uno, reutilizó 516 y restauró
  dos archivos en 0,182 s. La petición anticipada cubrió 59.634.773 bytes.
  No se ha medido su efecto en un partido.

### Windows, evidencia previa a la decisión de continuar solo en Linux

GeForce RTX 2060, `10de:1e89`, `98960000`, base de 53 funciones. Pasaron
44 pares de escenarios y tres estados de caché. Con precarga se registraron
993 cuadros, 14.914 señales sin rechazo y 333.726 dibujos con copia de
vértices. El p95 fue de 16,75 ms en juego activo y 33,50 ms en reacción
sin tardíos en ambas fases. El tramo inicial de dos pulsos tuvo diez tardíos
y máximo de 51,09 ms. Una caché desactualizada había provocado 437 ms de
compilación en un intervalo de 490 ms. Las últimas modificaciones de Linux
siguen pendientes de compilación y pruebas funcionales en Windows.

## 2027-01-01 · Entrada al partido y memoria de GPU, revisión 9

| Equipo físico | Comprobaciones |
|---|---|
| Windows, GeForce RTX 2060, `10de:1e89`, `98960000` | 44 pares de escenarios Vulkan y tres estados de caché. 512 avisos con p95 de 3 µs |
| Linux, Intel UHD ADL-S GT1, `8086:4688`, `06402008` | 44 pares de escenarios y tres estados de caché con validación. 512 avisos con p95 de 12 µs |
| Linux, ROG Ally X, AMD Ryzen Z1 Extreme RADV PHOENIX, `1002:15bf`, `06802006` | Pruebas de materiales, señales, geometría y retiro de texturas |

Los tres adaptadores cargaron 91 de 91 combinaciones y dibujaron un triángulo
de 344 píxeles desde una copia de PC tras sobrescribir el flujo original.
La prueba de 9.000 dibujos comprobó los colores y conservó una textura durante
ocho lecturas tras liberar sus vecinas. Las 22 imágenes agrupadas compartieron
una asignación en cada GPU.

Windows y Linux con Intel verificaron 4.099 lotes con publicación parcial,
sobrescritura, vuelta, agotamiento, invalidación de asignación y modificación
del tramo pendiente. Se compararon 2.048 casos de DEFLATE contra la rutina
de Game, incluidos datos, posición de lectura y registros. Pasaron también las
pruebas de 4.096 rotaciones, 8.128 matrices, 8.193 señales y 1.028 entregas,
15.360 solicitudes, 98.304 pulsos y 15.360 estados de cola más 192 límites.

En Windows se hicieron dos diagnósticos breves de la entrada, una comprobación
intermedia y una final, con datos de prueba aislados. El muestreo del hilo de
Game localizó trabajo en 0x1808F0 durante la espera de datos del cuadro 26.
La versión intermedia midió 110,29 ms y descartó 1.087 lotes pendientes.
Tras revisar la reanudación, la descompresión y las asignaciones de Vulkan,
se registraron 4.006 lotes aceptados, 2.698 reanudaciones, 329 cancelaciones
y 255 discrepancias de posición o generación. Los contadores pueden solaparse.
No hubo saturación. El motor agrupó 119 imágenes en siete asignaciones.
Al cerrar la sesión quedaban 850 entregas por delante del lector y seis
señales abiertas, sin entregas atrasadas ni claves caducadas.

El máximo inicial entre encolados fue 67,84 ms en el cuadro 26, con 28,85 ms
de trabajo del consumidor, 21,35 ms de espera de datos, 7,69 ms de GPU y
0 ms de compilación. El p95 inicial fue 34,25 ms, con 20 tardíos de 464.
La revisión 8 registró 116,26 ms de máximo, 40,25 ms de p95 y 29 tardíos
de 472. El primer corte de reacción midió 32,64 ms sin recuperación.
Los 271 intervalos en vivo y los 113 de reacción tuvieron p95 de 16,75 ms
y 33,50 ms respectivamente, sin intervalos tardíos en la cola. Hubo 873
resultados sin pérdidas de eventos ni desbordamiento. Estos datos corresponden
a una pasada final con caché preparada. No miden la latencia física ni
garantizan el resultado en otras transiciones o en una partida de Linux.

Después de la medición se añadió una protección para los modos de diagnóstico
y la colisión de señales. El lector conserva la memoria original durante
el resto de la sesión si una señal necesita cambios en sitio. La prueba de
CPU verifica la selección de la ruta antes y después de la colisión. La
sesión medida no registró ninguna colisión. El binario con esta protección
se comprobó sin abrir otra partida.

## 2027-01-01 · Animación, señales y primer corte, revisión 8

| Equipo físico | Resultado |
|---|---|
| Windows, GeForce RTX 2060, `10de:1e89`, `98960000` | 44 pares Vulkan y 3 pruebas de caché. 512 avisos con p95 de 3 µs. Precarga de 91/91 en Game |
| Linux, Intel UHD ADL-S GT1, `8086:4688`, `06402008` | 44 pares Vulkan y 3 pruebas de caché con validación. 512 avisos con p95 de 14 µs. Precarga de 91/91 |
| Linux, ROG Ally X, AMD Ryzen Z1 Extreme RADV PHOENIX, `1002:15bf`, `06802006` | Precarga de 91/91 y pruebas de materiales, capas, geometría y señales |

En los tres adaptadores se probaron publicación parcial, aviso tardío
y cancelación. Se completaron las tres señales sin errores ni desvíos
a la ruta anterior. Los tres dibujos con geometría propia conservaron
344 píxeles cada uno después de sobrescribir las fuentes.

Las pruebas de Windows y Linux con Intel compararon 4.096 rotaciones
descomprimidas y mezcladas y 8.128 matrices en dos precisiones con las
rutinas de referencia, con igualdad byte a byte. Incluyeron 8.193 señales
con vuelta del índice, colisión y cambios tardíos, así como 1.028 envíos
de escena. Se comprobaron 531 programas SPIR-V, 184 con esqueleto,
15.360 solicitudes, 98.304 pulsos, 15.360 estados de cola y 192 límites.
La matriz de Vulkan registró 26 cambios de imagen y 32 transferencias
por sistema, sin fallos.

Se hicieron dos sesiones aisladas y breves en Windows. La primera recogió
muestras del hilo productor alrededor del corte. La segunda usó el binario
final sin muestreo. En ella se observaron paletas de 25 y 26 articulaciones
y ambas rutas de mezcla. Se registraron 816 resultados de presentación
sin identificadores perdidos ni etapas omitidas. Hubo 259.315 dibujos
con vértices propios, 969.408 entregas y 12.699 señales con 267 cambios.
Al salir quedaban 1.762 entregas por delante del lector y 12 señales sin
completar. No hubo claves caducadas, señales inválidas ni desbordamientos.

En el primer corte a reacción los intervalos entre encolados fueron
33,51, 33,16 y 33,36 ms. El primero registró 13,32 ms de CPU, 3,17 ms
esperando datos, 16,16 ms de espera de presentación y 0 ms de compilación.
No se activó la recuperación de plazo. En la revisión 7 se habían medido
56,47 ms en total y 41,54 ms esperando datos. Los 114 intervalos de
reacción tuvieron p95 de 33,50 ms y los 205 en vivo, p95 de 16,75 ms.
Ninguno se marcó tardío. En la fase inicial sin clasificar de intervalo 2
hubo 29 tardíos de 472 y un máximo de 116,26 ms, frente a 112,24 ms antes.

La medición es de la cola de presentación. Falta medir la salida física,
repetir los cortes y probar una repetición completa y una partida de Linux.
Una sola muestra final y la diferencia de precarga entre revisiones impiden
atribuir toda la mejora a un cambio concreto. Las copias son locales.

## 2027-01-01 · Entregas, vértices y primer corte, revisión 7

| Equipo físico | Resultados funcionales |
|---|---|
| Windows, GeForce RTX 2060, `10de:1e89`, `98960000` | 44 pares Vulkan y 3 casos de caché. 26 cambios de imagen, 32 transferencias, 0 fallos. Se midieron 512 avisos con p95 de 3 µs |
| Linux, Intel UHD ADL-S GT1, `8086:4688`, `06402008` | 44 pares y 3 casos de caché con validación. 26 cambios, 32 transferencias y 0 fallos. Se midieron 512 avisos con p95 de 14 µs |
| Linux, ROG Ally X, AMD Ryzen Z1 Extreme RADV, `1002:15bf`, `06802006` | Precarga de 85/85 pipelines, materiales y tres dibujos con vértices e índices de origen sobrescritos. 540 bytes de geometría propios y 344 píxeles cubiertos por dibujo |

Las pruebas de Windows y Linux con Intel incluyen 91 ejecuciones de la
matriz de Vulkan por sistema, 531 programas (184 con esqueleto), 517
programas indexados, 16 pruebas de caché y 1.028 envíos de CPU con
reutilización, claves repetidas, saturación y recuperación en línea. Se
comprobaron 15.360 solicitudes, 98.304 pulsos, 15.360 estados de cola y
192 límites. La prueba de corte incluye desbordamiento del contador,
cambio de época, etiqueta incompleta y rechazo durante juego en vivo.
La prueba de vértices destruye los originales antes de terminar de publicar
la clave. Los tres dibujos se verificaron por lectura de imagen en cada GPU.

Pruebas breves de Game USA en Windows con datos aislados y sin capturas.
La versión intermedia registró 83,53 ms en el primer corte y 3.514 envíos
pendientes al solicitar la salida. No se pudo determinar la antigüedad de
esas entradas en esa ejecución. La versión final registró 858 resultados,
1.075.244 envíos por clave, 322.061.864 bytes de registros y 12.902.928
bytes de control. No quedaron entradas pendientes, claves caducadas ni
desbordamientos. En 284.165 dibujos se utilizaron 1.332.783.640 bytes
acumulados de vértices propios. Es volumen de tráfico, no memoria residente.

El primer corte de reacción midió 56,47 ms entre encolados respecto a
66,85 ms en la muestra de revisión 6. El objetivo es 33,33 ms. Hubo una
recuperación, 0,0021 ms de espera de presentación, 13,97 ms de trabajo de
CPU, 41,54 ms a la espera de nuevos datos y 4,59 ms de GPU. No hubo
compilación en ese cuadro. Las aperturas y lecturas sumaron 1,19 y 1,19 ms
respectivamente. El siguiente intervalo fue de 26,88 ms y luego de 33,35 ms.
La fase de reacción tuvo un intervalo tardío entre 112. Los 249 intervalos
en vivo dieron p95 de 16,75 ms y máximo de 16,76 ms, sin retrasos. Antes
del primer corte hubo un máximo de 112,24 ms en la fase sin clasificar.
Estos tiempos son de la cola y no miden la latencia física de la pantalla.
Una transición por pasada no permite generalizar la mejora. Sin repetición
completa ni partida de Linux. No se publica una versión.

## 2027-01-01 · Destinos y transición a reacción, revisión 6

| Equipo físico | Resultado |
|---|---|
| Windows, NVIDIA GeForce RTX 2060, `10de:1e89`, `98960000` | 44 pares y 3 casos de caché. 26 presentaciones, 32 transferencias y 0 fallos. El índice final reconstruyó 85/85 pipelines |
| Linux, Intel UHD ADL-S GT1, `8086:4688`, `06402008` | 44 pares y 3 casos de caché con validación. 26 presentaciones, 32 transferencias y 0 fallos. Índice final 85/85 |
| Linux, Ally X, AMD Ryzen Z1 Extreme, `1002:15bf`, `06802006` | Prueba sintética de materiales y lectura de imagen con 85/85 pipelines. Sin partida de Linux |

`check_vulkan_match.py` verifica que una caché nueva se escriba, que el
siguiente proceso reconstruya los estados y que un byte alterado invalide
el índice sin impedir el dibujo. La prueba de presentación divide los
comandos de imagen palabra por palabra y desconecta el callback de destinos
en el recorrido de PC. En los dos sistemas también pasaron los 531 programas,
6372 vértices, 1062 cambios de enlace y las 16 pruebas de preparación.

En Windows se compararon muestras breves de exhibición sin capturas, con
SSAA 2×2 a 720p. La reacción inicial se identificó por fase y número de
actualización. En la revisión 5 el intervalo de cola fue de 124,68 ms y la
compilación registrada de 67,63 ms. En la 6 fueron 66,85 y 0,15 ms.
La muestra de calibración con la caché anterior ya caliente también dio
66,85 ms, con 1,82 ms de compilación. Las diferencias incluyen el estado
previo de las cachés y no permiten atribuir toda la mejora a un solo cambio.

En la muestra de comprobación se cargaron 84 estados y se aprendió uno
adicional. Se observaron 424591 comandos de destino y 45836 borrados en la
última muestra de escena, sin fallos de selección registrados. En juego
normal se midieron 314 intervalos, p95 de 16,75 ms y máximo de 16,81 ms.
El primer fotograma de reacción aún acumuló 29,31 ms de inactividad y
14,11 ms registrados como exceso sobre el plazo de espera. Este último
contador no mide por sí solo el retraso desde la publicación de comandos.
En la introducción se observó otro intervalo de 93,44 ms.

La precarga desplaza trabajo al arranque. En pruebas sintéticas sin caché
de pipelines del dispositivo, reconstruir la primera tanda de 84 costó
350 ms en la Ally y 1,1 s en la Intel. Una prueba de los 85 en Windows
tardó 1,50 s. La caché interna del controlador también afecta a estas cifras.
No se distribuyen en la fuente pública índices ni shaders de la partida.

## 2027-01-01 · Partidos y reducción de imagen, revisión 5

| Plataforma y adaptador físico | Comprobaciones |
|---|---|
| Windows, RTX 2060, `10de:1e89`, `98960000` | 44 pares Vulkan, 531 programas, 6372 vértices, 1062 cambios de enlace. SSAA de ventana `#7f7f00` |
| Linux, Intel UHD ADL-S GT1, `8086:4688`, `06402008` | 44 pares Vulkan con validación, 531 programas, 6372 vértices, 1062 cambios de enlace |
| Linux, Ally X, AMD Ryzen Z1 Extreme, `1002:15bf`, `06802006` | Prueba sintética `window-ssaa` en Vulkan con ventana oculta y salida `#808000` |

El patrón cubre con verde la mitad de un píxel rojo. Los dos resultados
son la mezcla esperada a un nivel de redondeo. La superficie interna fue
de 2560×1440 y la imagen de presentación de 1280×720. Los dos equipos de
compilación aprobaron las 16 pruebas de preparación, la reutilización de 517
programas y tres triángulos con pesos de dos a cuatro articulaciones.
Se cotejaron las instantáneas de material, las capas y cuatro samplers con
el estado de referencia, incluso con publicaciones divididas palabra a palabra.

En Windows se probó una sesión propia de exhibición, con capturas. Se vieron
la pista y los dos tenistas en el saque. Se observaron 85927 enlaces por ID
y cero cargas directas en la última muestra de escena. De 357297 intentos de
dibujo registrados en Game, ninguno pasó a la CPU. La fase de juego registró
308 intervalos, p95 de 16,75 ms, tres superiores a 20 ms y máximo de 111,48 ms.
El p95 de GPU fue de 2,50 ms. El contador de contornos se ajustó después de
esta medición para evitar perder el final de sesiones cortas.

En una segunda comprobación de Windows con el binario final, sin capturas,
se aplicó el filtro adicional a 9949 de 9949 dibujos compatibles. Fueron
3262 de cobertura y 6687 de bordes con mezcla, con 7908 usos de contorno.
Los 260 dibujos excluidos por ser de tenistas conservaron el SSAA de escena.
Los 145 intervalos de la fase de juego tuvieron p95 de 16,75 ms y máximo de
16,76 ms. La fase de reacción tuvo un pico de 124,68 ms. La muestra es breve
y no acredita estabilidad durante todo un partido.

Se verificaron los manifiestos locales y los diez ejecutables de cada
instalación. Las copias privadas de Windows y de la Ally prepararon 517
programas, reutilizaron los 517 en la segunda pasada y no omitieron ninguno.

No se ha medido una partida de Linux ni una repetición completa en esta
revisión. La prueba de ventana de la Ally acredita la reducción de imagen.
No mide la cadencia de un partido en esa GPU.

## 2027-01-01 · Vértices y esqueleto, revisión 4

Pruebas privadas de Game USA en x64. No se inició el juego. No se usó un
adaptador gráfico de software ni un servidor de pantalla virtual.

| Sistema y GPU física | Pares Vulkan | Programas compilados | Vértices cotejados | Cambios de programa | Reloj simulado |
|---|---|---|---|---|---|
| Windows, NVIDIA GeForce RTX 2060, `10de:1e89`, `98960000` | 44/44 | 531/531 | 6372/6372 | 1062/1062 | 0 errores |
| Linux, Intel UHD Graphics ADL-S GT1, `8086:4688`, `06402008` | 44/44 | 531/531 | 6372/6372 | 1062/1062 | 0 errores |

Cada matriz de Vulkan comprueba el adaptador de sus 88 procesos. Linux
también activa la validación. El proceso adicional de `--packets` utiliza
la misma GPU física de cada sistema. Las tres pruebas de dos, tres y cuatro
influencias cubren 344 píxeles y coinciden con la imagen de referencia.
La prueba usa un triángulo sintético y programas leídos del Game local.
Comprueba los cambios de base, los cortes de publicación y la ausencia de
evaluación de vértices en CPU durante estos tres dibujos.

`check_scene_math.py <build> --game-wad <GamePart.wad>` extrae en una
carpeta temporal las rutinas privadas necesarias. Compara 1024 cuaterniones
en dos modos de precisión, 1024 productos y 312 transformaciones en espacio
de mundo. La primera comparación descubrió una diferencia de redondeo de
un bit que se corrigió. Se verificaron las jerarquías de 26 pistas de
player, player50, playerw y playerw50 con poses controladas, además de las
312 transformaciones de men.fig y las 254 de women.fig. No se comprobó
la reproducción temporal de un clip de animación.

`topspin_vulkan_pc_commands --vertex-library <Game.xbe>` no dibuja. Coteja
las 32 componentes de salida con la referencia en CPU y compila HLSL a
SPIR-V. Encontró 184 programas de mezcla, repartidos en 51, 83 y 50 de dos,
tres y cuatro influencias, y 517 con proyección reconocida. Recompila cada
programa en dos posiciones para comprobar la caché.

Para repetir el banco de imágenes definir `MAXSPIN_TEST_GAME_IMAGE` con la
ruta absoluta del Game local y usar `check_vulkan_match.py <build>`.
Ejecutar también `topspin_between_turns_test`. En Windows usar la carpeta
`title` del árbol de compilación. Los resultados no sustituyen la prueba de
un partido del usuario ni demuestran la eliminación de todas las dependencias.

En Windows (RTX 2060) y Linux (Intel UHD ADL-S GT1), las 15 pruebas de
`tests/test_shader_cache.py` pasaron en cada sistema, incluidos directorios
Unicode, recuperación de una entrada dañada y aislamiento entre compiladores.
La preparación de la imagen privada encontró 517 programas únicos al
deduplicar e incorporar los construidos por código. Esta cifra y la de las
531 entradas de la prueba de matrices corresponden a inventarios distintos.
Cada sistema compiló los 517 y reutilizó los 517 en la segunda pasada.
Con `MAXSPIN_TEST_PREPARED_MATCH=1`, la caché preparada y el archivo Game,
los tres dibujos con pesos conservaron 344 píxeles sin traducir programas
durante el dibujo. También pasaron de nuevo los 44 pares sin caché por
plataforma. Estas pruebas no miden la cadencia de una partida.

## 2027-01-01 · Escena de Game y temporización, revisión 3

Se compilaron los trabajadores de Game x64 y se ejecutaron las pruebas sin
abrir una partida. La revisión 3 de `vulkan-gameplay-prototype` y la 46 de
`native-frame-pacing` son iguales en ambas plataformas.

| Sistema | Adaptador físico y controlador | Matriz de Vulkan | Reloj simulado |
|---|---|---|---|
| Windows | NVIDIA GeForce RTX 2060, `10de:1e89`, `98960000` | 44 de 44 pares en 88 procesos | 0 errores |
| Linux | Intel UHD Graphics ADL-S GT1, `8086:4688`, `06402008` | 44 de 44 pares en 88 procesos con validación | 0 errores |

`check_vulkan_match.py` exige la evidencia de escena en `--packets`. Con
memoria sintética comprueba el aislamiento del actor, malla, cámara y cuatro
enlaces, el rechazo de rangos inválidos, el salto de cursor y las cargas de
tres y cuatro filas. Se compara el triángulo de índices impares píxel por
píxel en cada corte de la orden. Se coteja el estado de doce operaciones
de textura, incluidas las dimensiones y el paso de una superficie lineal.

Antes de la corrección el nuevo caso de `topspin_between_turns_test` producía
65 errores. Tras tres pérdidas forzadas los 64 originales siguientes se
entregan sin la retención adicional y la próxima repetición vuelve a admitirla.
La prueba distingue el descarte de un original de un retraso recuperable.

El banco cubre los productores de PC y el consumidor de Vulkan en memoria
de prueba. Quedan sin medir las llamadas reales desde Game y la regularidad
de la presentación en pantalla. Para el ensayo del usuario, comparar
`[PC-SCENE]`, `[FRAME-PACING]` y `[BETWEEN]` por fase y por toma. Las
62 omisiones de la ejecución anterior siguen siendo la referencia histórica.

## 2027-01-01 · Comandos y shaders de Game, revisión 2

Compilar los seis objetivos de la revisión 1 y `topspin_between_turns_test`.
Ejecutar el segundo y después
`python native-linux/tests/check_vulkan_match.py <directorio-de-ejecutables>`.
La matriz ejecuta cada caso en dos procesos, uno con la referencia y otro
con el modo experimental. Se comprueba el adaptador de cada proceso, la
activación del modo elegido y los diagnósticos de validación disponibles.

| Plataforma | GPU física y controlador | Casos emparejados | Interpolación y cámara |
|---|---|---|---|
| Windows x64 | NVIDIA GeForce RTX 2060, `10de:1e89`, `98960000` | 44 de 44, 88 procesos | 0 errores |
| Linux x64 | Intel UHD Graphics ADL-S GT1, `8086:4688`, `06402008` | 44 de 44, 88 procesos con `RECOMP_VK_VALIDATE=1` | 0 errores |

Los casos de comandos interceptan el lector escalar anterior, su envío a
PGRAPH, el análisis de entradas y la identificación del programa de vértices,
su generador, su evaluador y el generador anterior de fragmentos. Una llamada a
ellos en el modo experimental hace fallar la prueba. El cálculo independiente
del estado esperado de los materiales usa explícitamente la referencia. La
matriz incluye saltos en las dos codificaciones, llamada y retorno, interrupción
diferida hasta el fin de un paquete, 1120 paquetes de carga partidos, rutas por
bloques, individuales y observadas, y escrituras enmascaradas de constantes
entre vértices. La prueba de cámara comprueba tiempos y estados sin dibujar.

En ambas GPU, `helpers-match` conservó la huella `40579c38` de 1688 píxeles
para 60 variantes. Se usaron 60 pipelines en la referencia y 3 en la prueba.
Las demás escenas verifican sus propias muestras y condiciones. Estos datos
no implican igualdad píxel a píxel de un partido completo.

En Windows se comprobó Exhibición en una instalación privada a 1280 × 720
con mando virtual, captura y diagnóstico. La primera sesión registró 186
actualizaciones de repetición y 27 presentaciones omitidas. En juego en vivo
el p95 fue de 16,75 ms y el máximo de 211,65 ms. En la fase de reacción hubo
un máximo de 606,37 ms. El p95 de repetición llegó a 66,75 ms. Después de
esa sesión se cambió el cálculo de esquinas de las imágenes intermedias y
la identificación de programas para que usen la ruta seleccionada.

La segunda sesión usó el ejecutable final, con la caché disponible. Completó
el saque, la reacción, 186 actualizaciones de repetición, el regreso al juego
y la salida con código 0. El último informe periódico del lector registró
37 748 737 cabeceras y `unknown=0`. El del renderizador registró 938 190
dibujos, 171 331 durante la repetición, 59 fuentes de vértices y 112 de
fragmentos dinámicos, con `missing=0`, `invalid=0` y `rejected=0`. La caché
de Game registró cero programas preparados por el traductor de vértices anterior.
Se ven bordes dentados en sombras y geometría. Los contadores no detectan
defectos visuales de esa clase.

| Fase en la segunda sesión | Intervalos medidos | Mediana | p95 | Máximo |
|---|---|---|---|---|
| Juego | 1559 | 16,75 ms | 16,75 ms | 35,11 ms |
| Reacción | 44 | 33,50 ms | 37,00 ms | 94,01 ms |
| Repetición | 124 | 33,50 ms | 100,25 ms | 199,98 ms |

Quedaron 62 presentaciones omitidas durante la repetición. En esa fase
`gpu_p95=3.25`, `gpu_misses=0` y `display_p95=100.25`. La causa sigue
abierta. Las sesiones usaron tomas distintas, diagnósticos activos y capturas
en diferentes instantes. No aíslan el efecto de la caché ni el del cambio
de lector. Falta comparar la presentación en condiciones controladas. En
Linux se verificaron las bibliotecas del ejecutable y el arranque configurado
en ambos modos sin abrir el juego. La prueba de partido en pantalla sigue
pendiente por falta de una pantalla conectada a la GPU del servidor.

Comprobados los cuatro parches de Windows y el contrato de funciones para
las dos plataformas. Las instalaciones de prueba conservan los recursos
locales y los nueve módulos, con datos de usuario separados. Sin publicación.

## 2027-01-01 · Vulkan de Game, revisión 1

Compilar los seis objetivos `topspin_vulkan_` con sufijos `pipeline`,
`pc_draw`, `pc_commands`, `rt_regression`, `replay_raster` y `video_plane`.
Ejecutar `python native-linux/tests/check_vulkan_match.py <directorio-de-ejecutables>`.
Cada caso arranca una vez por modo, exige un registro de GPU física, comprueba
la activación y rechaza diagnósticos de validación. Estas pruebas no abren
el juego. Las 34 parejas pasaron por sistema.

| Sistema | GPU y controlador registrados | Pruebas sin ventana | Partido en pantalla |
|---|---|---|---|
| Windows x64 | NVIDIA GeForce RTX 2060, `10de:1e89`, `98960000` | 68 procesos | Dos sesiones breves de Exhibición, 1280 × 720, salida 0 |
| Linux x64 | Intel UHD Graphics ADL-S GT1, `8086:4688`, `06402008` | 68 procesos con `RECOMP_VK_VALIDATE=1` | Pendiente. La GPU del servidor no tiene pantalla conectada |

En `helpers-match`, las 60 variantes usaron 60 pipelines de referencia y
3 dinámicos, con 1688 píxeles dibujados y la misma huella `40579c38` en ambas
GPU. La prueba compara el resultado inmediato con el diferido. `match_layers`
lee ocho puntos de una escena con una malla animada por dos articulaciones,
ocultación por profundidad, esténcil, recorte alfa, mezcla y marcador. Los
demás casos comprueban sus propios resultados esperados. Esta reducción de
pipelines corresponde a la prueba sintética.

En Windows se usaron capturas de la imagen de juego y un mando virtual
privado con autorización para pruebas limitadas. La segunda sesión registró
1618 intervalos de juego en vivo (mediana 16,75 ms, p95 17,00 ms, máximo
68,59 ms) y 182 de repetición (p95 33,50 ms, máximo 100,06 ms). La reacción
tras el punto llegó a 151,82 ms. El último informe periódico contó 343437
dibujos en repetición y 188580 en imágenes intermedias, con `missing=0` e
`invalid=0`. La repetición completó 186 actualizaciones. Las capturas y el
registro de diagnóstico estaban activos. Falta comparar tiempos sin captura
frente a la referencia. No se han validado todas las pistas ni las dos
presentaciones en pantalla.

## Inicio directo desde RecompLauncher

En la revisión 6 de `recomplauncher`, el perfil pasa el esquema oficial y
el comprobador de paridad. En ambos sistemas, la prueba prepara una copia
sintética y usa los argumentos del perfil con el asistente deshabilitado.
El proceso de prueba recibe las rutas de datos y devuelve el código 37.
El empaquetador rechaza tanto la ausencia de `start.opens` como el valor
`"launcher"`.

- En Windows, el ejecutable de prueba compilado con Clang reenvió `--play`
  al auxiliar sin consola y devolvió su código 38.
- En Linux, `MaxSpin.sh` pasó `--play` y un argumento con espacios al
  auxiliar y devolvió su código 7.

También se comprobó en ambos sistemas el inicio en escritorio y Big Picture,
con los argumentos predeterminados y con las cuatro opciones de mando.
La partida de prueba se conservó. Al faltar el marcador de preparación se
recibió el código 2 sin abrir el asistente. Estas pruebas no abren el juego
ni comprueban la ficha pública.

## Versión 0.3.0

### Cadencia, revisión 47

Se repitió únicamente `second_picture_small_ones` tras observar 241 envíos
síncronos para leer los píxeles de la misma intermedia. Se añadieron dos
comprobaciones de caducidad de `PcVkFrame`, al cambiar del original a la
intermedia y al presentar el original siguiente.

- Windows con RTX 2060, controlador 98960000. Salida 0. Una lectura y
  un envío síncrono en el intervalo registrado, dos envíos de media.
- Linux con RX 9070 XT, RADV 06802007. Salida 0. Una lectura y un envío
  síncrono en el mismo intervalo, dos envíos de media. Aviso de conformidad.

Se conservan las posiciones, los colores y la separación por profundidad.
El resumen cubre cuatro originales cerrados y excluye la consulta posterior
al último. La ruta de ventana del juego entrega la intermedia sin solicitar
esta lectura. El resultado demuestra el ahorro al consultar la imagen sin
ventana. No es una medida de FPS de juego.

### Cadencia, revisión 46

En Windows se compararon las funciones de solicitud y asignación en CPU
con las anteriores para 144 combinaciones y 11 424 solicitudes. Se
incluyeron identificadores distintos en la misma entrada, profundidades
compartidas, formatos diferentes, faltantes y el límite de 160. Coincidieron
los destinos, el orden y los faltantes. En el caso de 60 superficies iguales
ya disponibles se examinaron 60 candidatas frente a 1 830 en el recorrido
anterior. El recuento excluye la construcción del índice.

`second_picture_small_ones` pasó una vez sin ventana en la RTX 2060 de
Windows y en la RX 9070 XT de Linux. Ambas completaron cuatro originales,
361 dibujos de media, 421,8 pases y cero consultas perdidas. El caso
contrasta dos vistas de 60 superficies con profundidad común y las dos
posiciones del objeto móvil. Se cronometraron 128 pases y otros 113
quedaron fuera del registro. RADV 06802007 emitió el aviso de conformidad.
Las lecturas de diagnóstico provocaron 241 envíos síncronos en cada equipo.
Estos tiempos no permiten estimar la cadencia de un partido.

### Cadencia, revisión 45

Al recibir la última confirmación tardía, `between_turns` pasa de la
salida A a la B antes de que el planificador registre el bloqueo.
Tras la recuperación en B, cambia el tamaño de la ventana, vuelve a A
y acaba en una tercera salida. Antes del ajuste fallaban cuatro
comprobaciones. Con el ajuste, Windows y Linux completaron el caso de CPU
con cero errores. La secuencia 5 registró primero `resumed after 6
confirmed originals` y después `left the confirmed output`. La secuencia
6 volvió a añadir imágenes. Se comprobó el orden y el turno de cada
original. Los cambios de salida se modelaron sin mover ventanas reales.

### Cadencia, revisión 44

Se ejecutó `second_picture_copies` una vez por sistema, sin ventana.
En la RTX 2060 de Windows y la RX 9070 XT de Linux dio salida 0,
`feedback=3` y `pack=3`. Las dos imágenes se diferenciaron en la posición
esperada tanto en color como en profundidad. Los cuatro valores de
esténcil conservaron `0x5A`. RADV 06802007 emitió el aviso de conformidad.

En Windows se compararon en CPU las funciones anteriores y las nuevas
con los mismos identificadores, distintos órdenes de las superficies y
tres lecturas por caso. Coincidieron los 252 resultados. Los accesos a
las listas de propietarios pasaron de 3 081 a 1 027. `HeldCommand`
siguió midiendo 104 bytes en x64. El recuento corresponde al caso
construido. Falta medir el coste por imagen en una repetición del juego.

### Cadencia, revisión 43

`between_turns` reproducía el bloqueo que seguía a la salida anterior.
Con `TOPSPIN_INTERP_REPLAY=1` el caso de CPU pasó en Windows y Linux.
En ambos apareció un solo aviso `resumed after 6 confirmed originals
on another output`. El siguiente retraso de 16 666 µs en la pantalla
detuvo los intentos hasta acabar la secuencia. Los originales conservaron
sus turnos y su orden.

El mismo caso distingue tamaño y salida. Excluye tiempos desconocidos,
ausencia de refresco fijo, ventana incompatible, una pose repetida entre
dos rachas cortas, una espera de la intermedia y originales sustituidos.
Los identificadores y tiempos proceden del modelo de turnos. Falta observar
la transición física entre dos monitores en ambos sistemas.

### Cadencia, revisión 42

`topspin_vulkan_replay_raster window-filter` inyecta un rechazo al
crear el framebuffer del filtro de área. El resto de las operaciones,
incluidas las copias y las presentaciones, usa el dispositivo real.
La ventana SDL oculta mide 320 × 180, el lienzo 2560 × 1440. MAILBOX
dispone de cuatro imágenes.

| Sistema | Intentos de reserva | Copias lineales | Presentaciones en cola | Fallos de comprobación |
| --- | ---: | ---: | ---: | ---: |
| Windows antes, GeForce RTX 2060 | 1 | 4 | 4 | 3 |
| Windows después, GeForce RTX 2060 `98960000` | 1 | 6 | 6 | 0 |
| Linux Wayland, Radeon RX 9070 XT RADV `06803002` | 1 | 6 | 6 | 0 |

Antes, la presentación individual y la presentación en pareja devolvían
`window size`. Después, los cuatro originales y las dos intermedias
llegaron a la cola. `reduce_failed=6` cuenta imágenes que usaron el
respaldo tras el único rechazo. RADV emitió su aviso de conformidad.
Coincidieron las 33 declaraciones y los cuatro parches de Windows.
El caso no mide la separación entre refrescos ni provoca pérdida de
dispositivo o un fallo de creación del pipeline.

### Cadencia, revisión 41

En Windows el caso reproducido en `between_turns` esperaba seis pasos
tras tres imágenes de carga de Training de 34 ms. No llegó a dibujar
una intermedia tras otros dos originales puntuales y el primer turno
elegible. Fallaron tres comprobaciones.

Tras el ajuste, Windows (Clang) y Linux (GCC 16.2.1) obtuvieron cero
errores. Un nuevo retraso reinició la espera. Tras dos originales
puntuales consecutivos, el siguiente intento produjo una intermedia
sin retrasar el original en la simulación. Se conservaron los seis
pasos tras el primer intento o un cambio de reloj y en la espera de
entrada y el resultado. Coincidieron las 33 declaraciones. Es un caso
de CPU con tiempos controlados. Falta medir la carga real en Training.

### Cadencia, revisión 40

En Windows, antes del cambio, el contador de `between_turns` registró
cuatro ordenaciones al decidir cuatro vistas sin diagnóstico. La cámara
también aceptaba un punto con divisor no finito. Tras el cambio se
comparó la decisión con la mediana superior de una copia ordenada,
incluidos el empate, `0.2f` y el valor representable anterior.

| Sistema | Comparaciones de 8 a 2.560 muestras | Ordenaciones en las cuatro decisiones | Errores |
| --- | ---: | ---: | ---: |
| Windows, Clang | 70 | 0 | 0 |
| Linux, GCC 16.2.1 | 70 | 0 | 0 |

Se rechazaron un punto inválido y desplazamientos NaN e infinito.
El primer aviso y el registro detallado conservaron la distancia exacta.
Coincidieron las 33 declaraciones. Es una comprobación de CPU, sin
medición de los milisegundos ni de los FPS recuperados en pantalla.

### Cadencia, revisión 39

El regreso a Game se comprobó en `between_turns` con 18 escenarios de
reloj y en `second_picture_in_parts` con una escena sintética sin ventana.
Cuatro casos de CPU fallaron en Windows antes del cambio.

| Sistema | GPU física y controlador | CPU | Presentaciones medidas | Consultas y eventos perdidos |
| --- | --- | --- | ---: | ---: |
| Windows | GeForce RTX 2060, `98960000` | 0 errores | 14/14 | 0 |
| Linux, Bazzite | Radeon RX 9070 XT, RADV `06803002` | 0 errores | 14/14 | 0 |

La simulación permite hasta 29 adelantos después del primer original
repetido. Comprueba el abandono ante un salto, una pantalla nueva,
un recibo tardío, trabajo lento o un presupuesto insuficiente. Tras
tres adelantos sin confirmación de pantalla deja de intentarlo. Fuera
de la transición no consulta turnos adicionales.

Las dos GPU conservaron posición, fondo y profundidad. Los originales 13
y 14 se entregaron y retiraron una sola vez. Se rechazaron un plazo vencido,
otra pantalla, un color distinto, otro dibujo y un segundo envío. Se
cronometraron individualmente 128 pases y quedaron 185 fuera de ese contador
en cada sistema. RADV emitió su aviso de conformidad. Coincidieron las 33
declaraciones y se comprobaron los cuatro parches de Windows. Los tiempos
de presentación visible después del cambio siguen sin medirse en el juego.

### Cadencia, revisión 38

`scene_result` reprodujo 15 errores en Windows al extender la comprobación
de los finales al velocímetro y al paso de la celebración a la copa. Tras
el cambio se obtuvieron estos resultados con memoria sintética.

| Sistema | Casos | Actualizaciones | Llamadas al grupo | Dibujos simulados | Errores |
| --- | ---: | ---: | ---: | ---: | ---: |
| Windows, Clang | 77 | 77 | 80 | 77 | 0 |
| Linux, GCC 16.2.1 | 77 | 77 | 80 | 77 | 0 |

Tres casos repiten la llamada dentro de la misma actualización. Se
comprobó el límite exacto de la toma saliente, el exceso de duración,
la congelación, el bucle, una entrada por el segundo paso y el código
`10019` con palabra baja válida e índice completo incorrecto. Se mantuvo
el intervalo de dos refrescos. Coincidieron las 33 declaraciones. Falta
la observación de estas tomas dentro del juego.

### Cadencia, revisión 37

`test_pc_between_shutdown.py` ejercitó las funciones de retirada sin crear
dispositivo. Una consulta pendiente conservó la señal. Una pérdida de
dispositivo o el vencimiento del plazo de recuperación detuvo las esperas.
También cambió la fuente de 320 × 180 a 640 × 360 al salir el último
usuario de la cola y comprobó la protección de las dos imágenes. Pasó
en Windows y en Linux.

En `window-kept` se añadió un último original rojo sobre una imagen verde.
Después de cerrar el renderizador se rechazó un límite de 230.399 bytes y
se recuperó la imagen con 230.400. Se comprobó el píxel central en BGR.

| Plataforma y adaptador | Controlador | Adquiridas | En cola | Tamaño | BGR | Fallos |
| --- | --- | ---: | ---: | --- | --- | ---: |
| Windows, RTX 2060 `10de:1e89` | 98960000 | 7 | 7 | 320 × 180 | 0 0 255 | 0 |
| Linux Wayland, RX 9070 XT `1002:7550` | 06802007 | 7 | 7 | 320 × 180 | 0 0 255 | 0 |

Una cadena y una ventana oculta por caso. RADV avisó de falta de
conformidad. Pasaron los cuatro parches del SDK de Windows y coincidieron
las 33 declaraciones. La prueba ejercita la fuente del traspaso en ambos
sistemas. El cambio de proceso durante una partida sigue pendiente.

### Cadencia, revisión 36

Antes del cambio, la comprobación de un original omitido, un fallo de
presentación y la recuperación tras un corte dio ocho errores en Windows.
Después, `between_turns` y `test_pc_present_owner.py` pasaron en Windows
y Linux. Se comprobó también la aceptación sin hora, la entrega diferida,
el cierre durante la adquisición del bloqueo y la captura fuera del bloqueo.

`window-changes` usó una ventana SDL oculta por plataforma. Inyectó un
rechazo de presentación, dos errores seguidos al renovar la superficie
y un fallo de asignación de señal. Comprobó el identificador y el sello
de la cola frente al resultado en cada intento.

| Plataforma y GPU | Controlador | Cadenas | Adquisiciones | En cola | Fallos de comprobación |
| --- | --- | ---: | ---: | ---: | ---: |
| Windows, RTX 2060 `10de:1e89` | 98960000 | 11 | 28 | 27 | 0 |
| Linux Wayland, RX 9070 XT `1002:7550` | 06802007 | 11 | 35 | 27 | 0 |

Ambas rutas hicieron 28 entregas, 28 esperas y un cambio a espera en
el host. RADV avisó de falta de conformidad. Se verificaron los cuatro
parches del SDK de Windows y las 33 declaraciones. No se abrió el juego.

### Cadencia, revisión 35

En Windows las condiciones nuevas reprodujeron siete fallos de
`between_turns` y un fallo de `replay_ball` antes de corregirlos.

| Sistema | `between_turns` | `replay_ball` |
| --- | --- | --- |
| Windows, Clang | 0 errores | Marcas y muestras correctas |
| Linux, GCC 16.2.1 | 0 errores | Marcas y muestras correctas |

El escenario de CPU incluye una vista con 23 parejas válidas, una
superficie de 511 × 1022, texto plano, proyección, pelota, cortes grandes
y pequeños, matrices en los dos órdenes y sombras compartidas en ambos
sentidos. Se recorrieron las posiciones 0, 4, 5, 31 y 63 de una lista
de cámaras y el regreso a la superposición de la vista principal.
No se usó el renderizador. Las 33 declaraciones coincidieron. Queda
pendiente el contraste visual en partidas con vistas simultáneas.

### Cadencia, revisión 34

`between_turns` comprobó que perder 700 µs al obtener la cola deja un
déficit de 200 µs para un dibujo de 3 ms con 4 ms disponibles y 500 µs
de reserva. La espera parcial de 500 µs no rebajó la previsión. Si faltan
marcas de una imagen dividida, se conserva la referencia reciente de 6 ms
ante un último envío de 1 ms, y el valor observado si este tarda 8 ms.

| Sistema | Errores de CPU | Muestras completas | Faltas de margen | Esperas agotadas |
| --- | ---: | ---: | ---: | ---: |
| Windows, Clang | 0 | 4 | 3 | 1 |
| Linux, GCC 16.2.1 | 0 | 4 | 3 | 1 |

`second_picture_made_ahead` preparó 44 superficies y canceló una solicitud
tras cambiar de pantalla en cada GPU. Una ejecución sin ventana por sistema.

| Adaptador Vulkan | Identificación | Controlador | Tandas | Dibujos |
| --- | --- | --- | ---: | ---: |
| Windows, RTX 2060 | 10de:1e89 | 98960000 | 5 | 79 |
| Linux, RX 9070 XT RADV | 1002:7550 | 06802007 | 1 | 83 |

En Windows el cálculo para un último envío sin marcas se añadió después
del ensayo de GPU y se comprobó en CPU. En Linux RADV avisó de falta de
conformidad. Se midieron los 90 fotogramas, aunque la instrumentación
por pase perdió 33 muestras. Son cargas sintéticas con plazos variables.
No miden la velocidad de un partido. Coincidieron las 33 declaraciones.

### Cadencia, revisión 33

`scene_result` usa RAM sintética y las funciones reales de evento,
actualización y etiquetado de Game USA. Antes de `9604071`, Windows
registró 32 fallos en los 42 casos iniciales. Se añadieron otros siete
para la segunda ruta, el propietario, la pila, los límites de memoria
y el cambio de evento dentro de la secuencia.

| Sistema | Casos | Actualizaciones | Llamadas al grupo | Dibujos simulados | Errores |
| --- | ---: | ---: | ---: | ---: | ---: |
| Windows, Clang | 49 | 49 | 51 | 49 | 0 |
| Linux, GCC 16.2.1 | 49 | 49 | 51 | 49 | 0 |

Dos casos llaman dos veces al grupo en la misma actualización. Se conservaron
todas las llamadas y el intervalo dos. Se incluyeron el paso inicial sin
plano previo, el avance de ambos contadores, los saltos, la congelación, la
pausa, la cortinilla, una mutación antes del dibujo y el cambio de lado.
La comprobación no dibuja píxeles. Sigue pendiente observar un final de
partido en los dos sistemas.

### Cadencia, revisión 32

El registro previo de Windows contiene 7.021.780 dibujos en pasos no
retenidos, 4.903.546 de ellos en repeticiones. Ese es el número de
asignaciones finales de pareja que habría evitado la revisión `837de19`
en esa captura. Se contaron 31 jugadores sin movimiento propio en 3.141
intentos de repetición y ninguno en los otros 5.016 intentos.

- En Windows, la prueba del historial de solo lectura produjo 14 fallos
  antes del cambio. `between_turns` terminó con cero errores tras la
  corrección. En el objeto optimizado de Clang una rama omite las cuatro
  mezclas de direcciones cuando no se pide esa clave.
- En Linux, GCC 16.2.1 compiló `between_turns` sin avisos. La ejecución
  terminó con cero errores.

Se conservaron el desempate por orden, las distancias de 30 y 150 cm y la
identidad de las vistas. Se interrumpió una búsqueda de 400 dibujos y se
comprobó la siguiente. Diez casos cubrieron matrices iguales, ambiguas,
planas o no finitas en ambos extremos. Cambiar solo la textura de una pieza
de la pelota dejó el conjunto en su posición original. No se midieron FPS.

### Cadencia, revisión 31

En `71da23d`, `between_turns` dio cero errores con Clang en Windows y
GCC 16.2.1 en Linux. Una captura armada antes del cambio había registrado
comandos durante el primer paso sin capacidad. Al detectar el cambio de
generación, la primera marca la cancela antes de dividir el envío. Se
conserva el original pendiente y se retoma la reserva en el siguiente corte.

| `window-kept`, ventana oculta de 320 × 180, MAILBOX | Adquisiciones | En cola | Fallos |
| --- | ---: | ---: | ---: |
| Windows, GeForce RTX 2060 `10de:1e89` | 6 | 6 | 0 |
| Linux Wayland, Radeon RX 9070 XT `1002:7550` | 6 | 6 | 0 |

Una cadena de cuatro imágenes en cada caso. Los 14 pares de numerador y
denominador se comunicaron al renderizador sin cambiar el monitor. El paso
a 50 Hz mantuvo un solo recibo del original y el de 60000/1001 Hz permitió
nuevas parejas. Se conservaron los descartes por ocultación, minimización y
cambio de tamaño. RADV emitió su aviso de conformidad. El ensayo no mide
la salida física a 50 Hz ni los FPS de una partida.

### Cadencia, revisión 30

En `5e6dcff`, `between_turns` terminó con cero errores en Windows con
Clang y en Linux con GCC 16.2.1. Se representaron el paneo sin etiquetas
de partido y varios originales que tardaban 34 ms. Un nuevo retraso antes
de terminar los dos pasos puntuales reinició la espera. La primera imagen
adicional se entregó en el tercero. Tras un intento de interpolación o
una incidencia del reloj siguieron siendo necesarios seis pasos antes
de reintentar. En Windows, antes del ajuste, el ensayo no recuperaba el
paneo en el tercer paso. No se midió el tiempo real de carga.

La declaración de `between_bone` recibe ahora un puntero a filas de cuatro
componentes. GCC con `-O2` compiló sin la advertencia de la revisión 29.
Se mantuvo la equivalencia de los ocho bancos. El comprobador de paridad
aceptó las 33 capacidades declaradas.

### Cadencia, revisión 29

En el objeto optimizado de Windows, la captura anterior pedía `0xc00`
bytes a `memcpy` por revisión incluso al guardar una pose sin comandos.
Con `f76f381` pide `0x690` en ese caso. En una malla con huesos pasa de
cargar todo el banco antes de mezclar a leer y escribir una fila por vector.
Clang emite `movups`, `addps` y `mulps`. Las copias restantes en color son
1504 o 1488 bytes según la base. En profundidad son 1568 o 1552 bytes.
Las medias también leen las dos poses. Las cifras no miden el tráfico
total de memoria ni la duración de la imagen.

`between_turns` comparó los 3072 bytes de la salida en las ocho combinaciones
de base 96 o 97, dos disposiciones y pase de color o profundidad. Verificó
el último hueso de las filas 189 a 191, la reutilización con otra base y
el rechazo de un banco parcial hasta el siguiente paso completo. Windows
con Clang y Linux con GCC 16.2.1 dieron cero errores. Ambos generaron
operaciones de cuatro componentes. En Linux GCC indicó un posible exceso
al pasar la primera fila a `between_bone` con un parámetro dimensionado
para 192 filas. Se verificó el tamaño de 3072 bytes del banco. Paridad
declarada de 33 capacidades.

### Cadencia, revisión 28

En Windows, antes de conectar la nueva ruta, el productor confundía la
sombra con una estela. La comprobación de pares no identificaba el grupo.
Con `7211105`, `replay_ball` y `between_turns` terminaron con salida 0 en
Windows con Clang y en Linux con GCC 16.2.1. La primera usa memoria propia y la segunda un reloj de
prueba, sin dibujo ni sesión de juego.

En dobles se identificó al cuarto tenista, la segunda luz y la matriz
oblicua. Se rechazaron 24 alteraciones de llamada, jugador, centro, plano
y luz. Sin focos se descartó la matriz oblicua heredada y se aceptó la
vertical confirmada. En el ejecutor se siguieron dos fuentes que cambiaban
de orden con cámara y jugador en movimiento. El centro intermedio fue
`(50, 4, 0)` y las coordenadas X homogéneas de las sombras resultaron
519,2 y 536,8. Otros doce casos dejaron todo el grupo sin modificar.
Paridad declarada de 33 capacidades. El alcance en una partida sigue
pendiente de medición.

### Cadencia, revisión 27

Con `397c500` se usaron las tablas de respuestas de
`test_pc_scanout_times.py` y el reloj de `between_turns`, sin dibujar.
Las cabeceras de ambos sistemas admitían la revisión 3 de
`VK_EXT_present_timing`. Windows ejecutó la prueba de tabla con pytest.
Linux compiló y ejecutó directamente la misma fuente C.

| Sistema | Tabla de tiempos | Turnos |
| --- | --- | --- |
| Windows · Clang | 1 prueba superada | 0 errores |
| Linux · GCC 16.2.1 | 0 fallos | 0 errores |

En Windows se reprodujeron antes del arreglo un fallo de consulta y dos
de reacción. Ahora se distingue el original 9 desplazado por su intermedia
de una identificación distinta, un refresco disponible y dos imágenes
ausentes. Se descartó la evidencia al cambiar de generación o de modo
fijo a variable. La respuesta con 40 ms de retraso sobre dos originales
en cola produjo dos pérdidas, una sola pausa y la vuelta a las entregas.
No se añadió ninguna hora ficticia al cálculo de la cadencia. Paridad
declarada de 33 capacidades.

### Cadencia, revisión 26

En Windows, antes de corregir el presupuesto, `between_turns` detectó cinco
fallos. Se aceptaban dos rechazos como entregas, se heredaban tiempos de
otra pantalla y se perdía la reserva al repetir intentos o despertar tarde.

| Sistema con `0f9f33c` | `between_turns` | Casos de margen |
| --- | --- | --- |
| Windows · Clang | 0 errores | 7 de 7 |
| Linux · GCC 16.2.1 | 0 errores | 7 de 7 |

Dos series de veinte descartes mantuvieron fuera las entregas de 700 y
1700 µs cuando solo cabían 600 y 1600 µs. La previsión de la segunda
bajó a 1 ms y la medición siguió en 1700 µs. Al despertar 500 µs tarde se
retiró la imagen que habría dejado 1900 µs de reserva. Cada original
conservó su turno. Los dos rechazos del host y el cambio de pantalla
pasaron las comprobaciones de historial. Reloj controlado, sin dibujo.
Paridad declarada de 33 capacidades.

### Cadencia, revisión 25

En Windows, antes del cambio, el ensayo de un cuarto de vuelta falló en
la raqueta, la profundidad y la sombra de Entrenamiento. El eje intermedio
medía 0,707. En `b2f26af`, `between_turns` terminó con cero errores en
Windows y Linux. El eje conserva longitud 1 y la misma orientación en los
tres pases. Con cámara móvil y aumento de escala, el centro pasó por 50
en el mundo y por 55 en la vista. Las dos sombras quedaron en 63 y 52.
Se comprobó también el giro oblicuo de 120 grados a escala 2 y se excluyeron
la media vuelta ambigua, las reflexiones y las escalas no uniformes.

Antes del ajuste de plazo se perdía un dibujo que terminaba 100 µs antes
del turno y podía entregarse en 200 µs. Con 2600 µs de adelanto quedaron
2400 µs hasta el original. Los otros cuatro casos se descartaron por
adelanto escaso o nulo, llegada tardía o entrega de 700 µs. En los cinco
se conservó el turno del original. Son pruebas de CPU con reloj controlado.
El comprobador de paridad aceptó las 33 capacidades declaradas.

### Envío de comandos, revisión 13

En Windows, antes del cambio, `between_record` movía los 104 bytes de
cada `HeldCommand` a la pila. El objeto optimizado de `fdfcd40` consulta
primero el plazo cada 64 comandos y lee directamente el tipo en la lista.
En `put_draw` la copia completa solo se alcanza cuando ambas listas
necesitan conservar el comando. No se midió el ahorro de tiempo en juego.

Cada proceso Vulkan se ejecutó una vez, sin ventana y con GPU física.

| Sistema y adaptador registrado en ambos procesos | `second_picture` | `second_picture_surfaces` |
| --- | --- | --- |
| Windows · GeForce RTX 2060 · 10de/1e89 · 98960000 · Vulkan 1.4.341 | 0 | 0 |
| Linux · Radeon RX 9070 XT · 1002/7550 · 06803002 · Vulkan 1.4.363 | 0 | 0 |

En ambos sistemas se comprobaron el dibujo desplazado, el inmóvil y
el original. Al cambiar la pantalla se interrumpió la grabación después
de 15 de 82 dibujos. La segunda prueba verificó los contenidos sucesivos
de dos superficies y rechazó la lectura previa a la escritura. En Linux,
RADV GFX1201 avisó de que la implementación de Vulkan carece de conformidad.
El comprobador de paridad aceptó las 33 capacidades declaradas.

### Cadencia, revisión 24

En `9e1d29e`, Windows y Linux completaron `training_pan` y `between_turns`
con salida 0. En ambos sistemas el grupo 16 en hexadecimal llegó a su
tercer paso móvil y se cerró antes de la pose fija. El 17 completó uno
antes del cambio de luz. El ensayo de entrega añadió dos imágenes en tres
pasos válidos y conservó el turno de cada original. Se rechazaron los casos
sin jugador visible, con fase incompleta, reloj detenido, pausa o vista
adicional. Las pruebas de CPU usaron memoria y comandos sintéticos.

En Windows se comprobaron las 32 inserciones en copias de cinco unidades
traducidas, incluida la publicación de comandos. Al alterar `76E50` en
otra copia quedaron desactivadas las 23 nuevas y se mantuvieron las nueve
anteriores. Se comprobó la sintaxis del host y de las cuatro unidades
modificadas con los puntos de control de Windows. En Linux se usó GCC
16.2.1 en Bazzite. Las 33 capacidades declaradas coinciden.

Queda pendiente comprobar los dos resultados con imágenes del juego en
ambos sistemas, incluida la proporción de pasos reconocidos, el movimiento
de las sombras y el paso de la animación al texto final.

### Cadencia, revisión 23

En Windows, con la estela enviada al emparejamiento general, el caso
sintético de rebote dejó la primera copia en (80, 40) al invertir el
orden de dibujo. Para el instante intermedio correspondía (30, 15).
También se desplazaban partes de un grupo incompleto.

En `2ceb9ac`, `between_turns` y `replay_ball` terminaron con salida 0 en
Windows y Linux. Se contrastaron por separado el centro proyectado y la
iluminación en tres puntos de la estela, con una, dos y tres vistas. Una
copia ausente, un índice de anillo incorrecto, una trayectoria alterada,
otra proyección o una posición sin confirmar dejaron el grupo original.
La captura comprobó las diez posiciones de dibujo y la vuelta del anillo.
Los ensayos se ejecutaron en CPU. Queda por comprobar en juego la frecuencia
de aceptación, el cambio de efecto y la composición visible sobre la pista.

### Cadencia, revisión 22

En Windows, `between_turns` y `training_pan` terminaron con salida 0.
Se aplicaron las nueve inserciones a las copias de dos unidades de Training.
Se comprobó su sintaxis con las opciones de Windows, junto a `main.c` y
`pc_frame_queue.c`. Una modificación de `1B9A00` en otra copia rechazó
las tres funciones y conservó la lista original.

En Linux, `between_turns`, `training_pan` y `replay_ball` terminaron con
salida 0 en `20dd43b`. En ambos sistemas el productor registró dos marcas
fallidas al recibir un cursor desalineado. El ejecutor añadió tres imágenes
en cuatro pasos de carga y dos en tres pasos de espera. No cruzó las fases
ni la marca ausente. El intervalo uno y las imágenes de lección quedaron
sin intermedias y se mantuvo el turno de los originales. Son pruebas de CPU
con comandos y tiempos sintéticos. Falta observar el resultado en pantalla.

### Cadencia, revisión 21

En `d0570ca`, `between_turns` y `replay_ball` terminaron con salida 0
en Windows. El caso con giro, avance y zoom proyecta la sombra en el
mismo punto horizontal que la pelota y a la altura del suelo. Si cambia
el plano, el modelo o la proyección, o falta el dato de la sombra, ambos
grupos conservan las constantes originales. El productor reconoce la
cámara correcta aunque los punteros de subida aún indiquen el pase
anterior. En Linux, la revisión 22 también pasó estos dos casos.

### Cadencia, revisión 20

En Windows se reprodujo la aceptación indebida de los dos materiales
cuando el programa usaba la cámara sola y faltaba 1 cm de traslación.
En `94426b2`, `between_turns` y `replay_ball` terminaron con salida 0 en
Windows y Linux. El primer caso rechaza tanto la discrepancia del programa
como la de un producto ya incorrecto en memoria. El segundo distingue
ambos pares de matrices de la aplicación y comprueba que la posición admite
los dos signos de cero. Los casos son sintéticos y se ejecutan en CPU.
No miden el uso de cada programa por el título.

### Cadencia, revisión 19

En `8865ebd`, `topspin_between_turns_test` y `topspin_replay_ball_test`
terminaron con salida 0 en Windows y Linux. Con 150 cm de avance, media
vuelta y un aumento de zoom de 1 a 1,2, el centro proyectado queda en
82,5 y la escala en X conserva su magnitud de 1,1. Los dos materiales
usaron el mismo punto en las dos disposiciones de las constantes. Antes
del cambio fallaban esas cuatro comprobaciones en Windows.

El caso de marcas usa memoria sintética. Distingue la sombra, comprueba
la restauración del pase y rechaza un registro ausente, una posición
incoherente y dos transformaciones distintas en una misma vista. El caso
del ejecutor incluye saltos, recuadros, cambios de material, datos
caducados y un programa desconocido. No hubo sesiones de juego. Queda
pendiente observar la ruta del modelo y su aspecto en repeticiones reales.

### Cadencia, revisión 18

En `6145224`, `between_turns.c` terminó con `ok, 0 errors` en Windows
(Clang UCRT64) y Linux (GCC 16.2.1). Diez pasos tras una suspensión
definitiva evitan las 400 lecturas de poses, cuentan las diez imágenes y
respetan las entregas pendientes. La siguiente repetición recupera las 200
lecturas de cinco pasos e intenta cuatro imágenes intermedias. El diagnóstico
detallado conserva las poses y una imagen repetida no cuenta como paso nuevo.

`topspin_vulkan_rt_regression second_picture_made_ahead` usa un lienzo sin
ventana, cambia la generación de pantalla antes de la primera reserva y
comprueba los píxeles del original al final. El número de tandas depende
del tiempo disponible. La prueba no mide los FPS del juego.

| Sistema y GPU física | Superficies | Tandas con requisitos reutilizados | Imágenes adicionales dibujadas | Cambios descartados | Salida |
| --- | ---: | ---: | ---: | ---: | ---: |
| Windows, RTX 2060, Vulkan 1.4.341 | 44 | 4 | 80 | 1 | 0 |
| Linux, RX 9070 XT, RADV 1.4.363 | 44 | 1 | 83 | 1 | 0 |

En Windows, el primer intento con diagnóstico detallado sobrepasó el
margen de la prueba en cuatro llamadas. Se retiró la escritura separada
a `stderr` del tramo cronometrado. Ahora se incluye el detalle en la línea
del paso. Se repitió solo este caso con el mismo límite de 3 ms y la misma
tolerancia de 1 ms. En Linux hubo una sola ejecución. Persisten avisos
del compilador en las bibliotecas de Vulkan y el aviso de conformidad de RADV.

### Preferencias gráficas, revisión 7

Los cuatro casos de CPU de `8e2e46f` pasaron en Windows (Clang UCRT64)
y Linux (GCC 16.2.1). Se usaron archivos temporales y la preparación
sintética de RecompLauncher con la llamada al juego sustituida.

- `test_interpolation_legacy_choices_and_overrides` contrasta los tres
  valores guardados, la ausencia de la clave y las variables de diagnóstico.
- `test_menu_changes_only_the_next_session` recorre la fila en ambos sentidos,
  descarta cambios sin guardar, escribe Off y mantiene Adaptive en la sesión.
  Comprueba el límite de 60, el idioma francés y `cinematic_fps=original`.
- `test_default_and_saved_ini_are_self_documenting` comprueba que el
  instalador y el menú generan los mismos bytes y respetan un archivo previo.
- `test_prepare_from_disc_reuse_after_update_and_repair_without_disc` comprueba
  la opción en la preparación inicial, al pasar a pantalla completa y al
  reutilizar la instalación sintética.

En Windows se repitió solo el caso del menú tras corregir la expectativa de
la prueba. Al omitir el idioma, el guardado añade `language=english`. El caso
definitivo conserva una elección explícita. En Linux se hizo una sola pasada.
Falta la comprobación visual de la fila y de la cadencia en el juego.

### Cadencia, revisión 17

En `ec4649f`, `between_turns.c` terminó con `ok, 0 errors` y salida 0
tanto en Windows (Clang UCRT64) como en Linux (GCC 16.2.1). Es una prueba
de CPU con matrices y metadatos, sin dibujo. Al pasar el zoom de 1 a 1,2
y mover el agarre de 0 a 100 cm, la referencia intermedia de la mano y
la raqueta da 55 en la proyección de prueba. Sin una referencia fiable
se conserva el promedio de los extremos, 60. El caso distingue cámara y
luz, incluye sombras con datos ausentes, incompatibles o singulares,
y comprueba valores no finitos, límites de paleta y pases de interfaz.

Por separado se compiló el objeto de producción de `nv2a_pb_exec.c` con
Clang en Windows y GCC 15.3 en Linux. Persisten avisos anteriores de
comentarios e indentación. La sintaxis de `scene_rate_adapter.c` pasó en
ambos sistemas y la de `main.c` en Windows. En Linux la primera orden
aislada omitió `TOPSPIN_PC_COMMANDS=1` y perdió la declaración de
`pc_frame_hold`. Con la definición de producción terminó sin diagnósticos.
La alineación visible en el juego sigue pendiente de observación.

### Cadencia, revisión 16

Se ejecutaron tres casos acotados en `78a557b`. Los tres devolvieron 0 en
ambos sistemas. `between_turns.c` comprueba ocho combinaciones de opciones
y que la vuelta desde FIFO permite grabar de nuevo con las poses anteriores.
Ese caso de CPU no dibuja.

| Sistema y GPU física | `topspin_vulkan_rt_regression second_picture` | `topspin_vulkan_replay_raster window-kept` |
| --- | --- | --- |
| Windows, RTX 2060, Vulkan 1.4.341 | Cancelación tras 15 de 82 dibujos y recuperación | 1 cadena, 5 adquisiciones, 5 entregas, 0 fallos |
| Linux, RX 9070 XT, RADV 1.4.363 | Cancelación tras 15 de 82 dibujos y recuperación | Wayland, 1 cadena, 5 adquisiciones, 5 entregas, 0 fallos |

El primer caso gráfico usa un lienzo sin ventana. Con un plazo ya vencido
ni siquiera comprueba la lista de dibujos. Al cambiar la generación durante
la grabación, la imagen parcial nunca se presenta. El caso lee los píxeles
del original y de la siguiente imagen intermedia válida. El segundo caso
abre una ventana oculta de 320 × 180 con MAILBOX y cuatro imágenes desde
la solicitud inicial. Los dos procesos de Linux registraron el aviso de
conformidad de RADV. Quedan sin medir el arranque real del partido, los
modos de presentación de otros controladores y los FPS en juego.

### Cadencia, revisión 15

En `73a8c57`, `between_turns.c` terminó con `ok, 0 errors` y salida 0 en
Windows (Clang UCRT64) y Linux (GCC 16.2.1). El caso de CPU comprueba los
empates, colisiones de claves, candidatos ya asignados y límites de 30 y
150 cm, además de la mediana de cámara junto al umbral de corte.
Interrumpe un grupo de 400 dibujos al cambiar de pantalla. Durante
una pausa conserva las 40 poses sin asignar identificadores de repetición.
Al reanudar, vuelve a asignarlos y descarta la imagen al vencer el plazo.
El registro indica `not searched` e `interrupted`, respectivamente, sin
una segunda inspección de superficies. El caso no dibuja ni mide FPS.

### Cadencia, revisión 14

En `08a0728`, el caso de CPU `between_turns.c` y la prueba de ventana
`topspin_vulkan_replay_raster window-kept` cubren condiciones distintas.
La primera usa el planificador de producción con un reloj y un presentador
simulados. La segunda usa una ventana SDL oculta y la GPU física.

| Sistema | Planificador | Ventana Vulkan de 320 × 180, MAILBOX, cuatro imágenes |
| --- | --- | --- |
| Windows | Clang UCRT64, 0 errores | GeForce RTX 2060, Vulkan 1.4.341, 5 adquisiciones y 5 entregas, 0 fallos |
| Linux | GCC 16.2.1, 0 errores | Wayland, Radeon RX 9070 XT, RADV 1.4.363, GCC 15.3.0, 5 adquisiciones y 5 entregas, 0 fallos |

En la base `06cbb2b`, los casos de rechazo del presentador y pérdida
del original produjeron seis comprobaciones fallidas en Windows. La
revisión nueva descarta la imagen adicional y reanuda los intentos con
margen. El caso del reloj con 300 originales, desfase de 1,4 ms y margen
requerido de 3,5 ms conserva las 299 oportunidades de interpolación.
La comprobación también cubre los dos jugadores de una vista pequeña, la
última matriz ósea válida, la raqueta y el límite de 2560 dibujos.

De los ocho originales de color de la prueba Vulkan, uno quedó reservado
durante un cambio de reloj y se entregó una vez. Se retiraron tres al
ocultar, minimizar y cambiar el tamaño comunicado por la ventana. Tras
cada retirada el siguiente original reutilizó la imagen y la señal.
RADV avisó sobre conformidad de Vulkan en Linux. Ninguna de las dos pruebas
mide FPS en pantalla, animación o respuesta de los controles en una partida.

**Lectura de las capturas anteriores.** En el tramo de juego activo de W1,
19 de los 21 huecos mayores de 20 ms incluían una entrega sin hora de
pantalla (`no_time`). No se sabe si llegó a mostrarse. Al comparar solo
marcas ciertas consecutivas del mismo proceso quedan dos huecos de 33,3 ms
en 22 552 intervalos y 375,899 s. En W2 hay uno en 15 532 intervalos
y 258,880 s. Son sesiones distintas. Sus tiempos de cola y de pantalla
no justifican modificar el reloj de simulación.

### Cadencia, revisión 13

Los casos de CPU de `85aa9f0` usan un reloj simulado y metadatos de imágenes.
No abren el juego ni envían dibujos a la GPU.

| Sistema | Planificador, `between_turns.c` | Cola, `display_tick.c` con `--slots` |
| --- | --- | --- |
| Windows, Clang UCRT64 | 7 comprobaciones fallidas en la base y 0 tras el cambio | 3 comprobaciones fallidas en la base y 0 tras el cambio |
| Linux, GCC 16.2.1 | 0 errores en la revisión nueva | 0 errores en la revisión nueva |

- Tras 24 pasos con estimaciones desfavorables, el planificador volvió a
  mostrar una imagen extra dentro de los tres pasos siguientes con margen.
  Cuando venció la espera del original se mantuvo la pausa larga.
- En 100 pasos de juego activo, las consultas opcionales de turno pasaron de
  200 a cero. También se comprobaron un cambio de pantalla antes y durante
  el dibujo simulado y una transición de 32 ms al menú de pausa.
- La cola confirmó una solicitud junto con su pulso incluso al volver el
  contador a cero. Se rechazaron el búfer equivocado, un punto de llamada
  desconocido y los saltos de reloj o de serie.
- `tools/check_feature_parity.py` aceptó las revisiones 13 de
  `native-frame-pacing`, 4 de `native-frame-queue` y 11 de
  `session-diagnostics` en Windows y Linux.

Las pruebas cubren las decisiones de presentación. Queda por medir la
cadencia visible en ambos sistemas con esta revisión y el efecto en las
repeticiones de dobles con mayor carga.

### Cadencia, revisión 12

La referencia anterior con `interpolation=on` en Windows dio 59,94 imágenes
por segundo en juego, 56,6 en escenas y 56,0 en repeticiones. En Linux, una
sesión anterior con tiempos de pantalla simulados registró 78 pasos sin turno
confirmado de 1832 en repeticiones. Estas cifras preceden al cambio de
`8d0e6f8`.

| Alcance | Resultado de esta revisión |
| --- | --- |
| Windows, CPU | `native-linux/tests/between_turns.c` pasó de nueve comprobaciones fallidas a cero. `tests/test_pc_scanout_times.py` pasó de dos comprobaciones fallidas a cero. Ninguna prueba dibuja ni abre el juego. |
| Linux | Mismo código fuente. Pendiente de ejecución en Linux. |
| Contrato | `tools/check_feature_parity.py` aceptó `native-frame-pacing` 12 y `session-diagnostics` 10 en ambos sistemas. |
| Presentación y partida | Sin mediciones nuevas en GPU ni en pantalla en ninguno de los sistemas. |

Con avisos simulados que llegan 40 ms después de la entrega, el planificador
contó dos imágenes tardías, omitió seis pasos y reanudó la interpolación.
Otro retraso independiente la detuvo. También se reprodujeron la pérdida de
turno tras preparar una imagen, la entrega bloqueada durante más de un pulso,
el regreso al juego y el cambio de pantalla. El reloj simulado permite
comprobar esas decisiones sin extraer una tasa de imágenes por segundo.

### Sesiones anteriores

Los resultados de versiones anteriores que aparecen más abajo no acreditan
0.3.0. Estos proceden de cinco sesiones de juego automáticas por sistema, en un
equipo por sistema. Las tres primeras usaron versiones de desarrollo. La cuarta usó
la candidata a publicación, y de ella salen el sonido, el registro y la prueba a
120 Hz. La quinta incluye las correcciones de Salon y del guardado, y da el ritmo en
vivo. Después se corrigieron los torneos de Carrera, probados en Linux, y el cambio
de modo en Windows, probado allí. Ninguna sesión larga reúne todavía esos dos cambios.

| | Linux | Windows |
| --- | --- | --- |
| Equipo | Radeon RX 9070 XT | GeForce RTX 2060 de 6 GB, Ryzen 5 5600X |
| Salida | 3840 × 2160 a 60 Hz, sin pantalla real | 1920 × 1080 a 60 Hz, pantalla completa |
| Ajuste y lienzo | 2160p con SSAA 2×2, 7680 × 4320 | 1080p con SSAA 2×2, 3840 × 2160 |
| Tiempo de juego | 18,6, 10,5, 25, unos 30 y unos 15 minutos, y unos 32 en Carrera | 26,5, 18,5, 29, unos 35 y unos 43 minutos |
| Imágenes en vivo, quinta sesión | 4425, p95 17,00 ms, p99 17,25 ms, 0,07 % tarde | 9030, p95 17,00 ms, p99 17,00 ms, 0,12 % tarde |
| Repeticiones | p95 34,25 ms (30 por segundo), 34,75 ms en la quinta sesión | p95 33,50 ms (30 por segundo) |
| Primera escena | una parada de 0,44 s | una parada de 0,52 s |
| Dos fotogramas en vuelo, opcional | 1 imagen tarde de 4127 | 0,04 % tarde de 10 692 |
| Creador de jugadores | 15 muestras, sin `out of memory` | 25 muestras, sin `out of memory` y con una reserva rechazada |
| Guardar, reiniciar y cargar el jugador | correcto | correcto |
| Mapa de Carrera | proyección, lámina negra y título correctos | correcto |
| Ventanas de repetición | sin saltos en el borde derecho | sin saltos en cinco |
| Finales de escenas y repeticiones | 74 revisados imagen a imagen, sin jugadores ausentes | 43 revisados imagen a imagen, sin jugadores ausentes |
| Contorno de los recortes ampliados | mejor en plantas muy cercanas, lo demás igual | sin diferencia visible |
| Pasos por el menú principal | 28 sin parada | 31 sin parada |
| Sonido, con medidores y grabación | sin huecos, bloques perdidos ni periodos sin datos | sin huecos ni bloques perdidos, periodos sin datos solo en los primeros 8 s de una parte |
| Registro al terminar el proceso del juego desde fuera | no se pierde nada | no se pierde nada |
| Salida de 120 Hz | virtual, el juego sigue a 60 | sin comprobar |
| Cierre | correcto, código 0 | correcto, código 0 |
| Pelo y gorros en Salon, tras la corrección | correctos en Salon, Carrera y partido | correctos en Salon, Carrera y partido, 20 estilos y 4 gorros |
| Guardar desde el Creador a otra escala | correcto, ventana de 2560 × 1440 | correcto, ventana de 1712 × 963 |
| Tienda, Entrenamiento y Online con las copias de texturas | sin defectos en la imagen | sin defectos en la imagen |
| Torneo de Carrera, entrenador y patrocinador | jugados, ver más abajo | un minuto con un entrenador, lo demás sin comprobar |
| Cambio de modo | la ventana compartida de X11 no se ha grabado | en ventana queda la última imagen, a pantalla completa negro, 6 cambios de cada tipo |

Una imagen llega tarde cuando supera en 1,5 ms o más el intervalo pedido.

En la segunda sesión de Windows, el menú principal se quedó parado una vez entre
16 arranques, y el jugador cercano faltaba en una imagen antes del saque en los tres
cambios que se miraron. La causa encontrada de cada fallo se corrigió en el código
y las sesiones tercera y cuarta dieron estos resultados:

- **Finales de escenas y repeticiones.** Ningún jugador falta en los 117 finales
  revisados. Tras una repetición completa, su última vista permanece unos 0,1 s
  antes de volver al juego. Falta que una persona lo valore a velocidad normal.
  Dentro de algunas escenas, un cambio de plano aún puede mostrar durante uno o dos
  refrescos al jugador más oscuro o la pista sin él.
- **Dos parpadeos raros.** El indicador «1P» puede encogerse durante una o dos
  imágenes al volver al juego, y una escena puede mostrar una imagen del plano
  siguiente justo antes. Se vieron en Linux, también en una versión de desarrollo
  anterior.
- **Contorno de los recortes ampliados.** Solo se aprecia en plantas vistas muy de
  cerca. A distancia normal o con salida de 1080p no hay cambio visible. Nada
  empeora.
- **Parada de la imagen.** No apareció en 59 pasos por el menú principal. Un fallo
  tan raro no se puede dar por eliminado con ese número. El orden de la
  posición de lectura de la GPU también supera una prueba de modelo, sin juego.

Después de la cuarta sesión se hicieron dos correcciones. La quinta las comprobó en
los dos sistemas:

- **Pelo y gorros en Salon.** Al cambiar de estilo, el jugador quedaba calvo o con
  el pelo y los gorros en negro plano, también en 0.2.x. El motor no realizaba las
  copias de texturas que pide el título. Ahora se ven bien 27 de los 29 estilos de
  hombre en Linux y 20 en Windows, gorros incluidos. Los demás no se han mirado. Un
  jugador con un gorro comprado se guardó y se volvió a cargar, y se vio igual en
  Carrera, en juego y en una repetición.
- **Guardar desde el Creador en Wayland.** Defecto de las versiones de desarrollo de
  0.3.0. Con un lienzo de más de 1080 líneas y una ventana menor que el lienzo y
  distinta de su mitad exacta, el nuevo filtro de área impedía guardar. Con ventanas
  que cumplen esas condiciones ya se guarda bien, también en Windows.

Tras la quinta sesión quedaron estos dos cambios, cada uno probado en un sistema:

- **Torneos de Carrera.** Al abrir un torneo el juego se cerraba, también en 0.2.2.
  En Linux se abrió uno en Lisboa, se jugó y se perdió su cuarto de final completo y
  se volvió al mapa. También se jugaron una lección con un entrenador y el partido
  de prueba de un patrocinador. Tras guardar, cerrar y continuar, el dinero, el
  patrocinador y la ropa seguían ahí. El cuadro, el trofeo y el camino del ganador
  se vieron aparte con el marcador alterado por la prueba, así que no acreditan tres
  partidos ganados. El resto de Carrera no se ha jugado: otras sedes, las categorías
  superiores, casi todos los entrenadores, los demás retos de los patrocinadores,
  guardar a mitad de un torneo y una temporada completa. En Windows no se ha abierto
  todavía ningún torneo.
- **Cambio de modo en Windows.** La ventana quedaba en blanco algo más de un segundo
  y a pantalla completa se veía el escritorio. Ahora la ventana conserva la última
  imagen y la pantalla completa queda en negro. Se grabaron a 60 Hz seis cambios de
  cada tipo en una tarjeta NVIDIA, entre menú, partido, mapa, tienda y entrenamiento.
  El cambio sigue durando unos 1,2 s.

No se han comprobado el sonido de oído, un mando físico, una pantalla real de 120 Hz,
una consola portátil en Game Mode, una pantalla real en Linux, francés y alemán,
dobles, la mayoría de las canchas, un torneo ganado sin ayuda, una temporada de
Carrera ni un partido por Online.

Quedan estas comprobaciones, por separado en cada sistema:

| Caso | Resultado esperado |
| --- | --- |
| Final de una repetición completa, a velocidad normal y en una pantalla real. | Los 0,1 s de su última vista no se notan como un tirón. En `[SCENE-HOLD]`, `wrong=0`, `missed=0`, y `asked` igual a `repeated`. |
| Recortes con SSAA 2×2 en movimiento. Acercarse despacio a las plantas en una repetición. | Los bordes no tiemblan ni cambian de golpe al ampliarse. |
| Carrera. Abrir un torneo de una región distinta de Lisboa, jugar un partido y volver al mapa. Abrir otro y retirarse, también mientras se prepara el cuadro. Guardar, reiniciar y continuar. En Windows no se ha abierto ningún torneo. | El juego no se cierra ni se detiene. Ninguna línea `unresolved guest target` en el registro. |
| Cambios de modo en Windows con una tarjeta AMD o Intel, en ventana y a pantalla completa. | Ni blanco ni escritorio entre los modos. En ventana, la imagen que queda es la última que se vio. |
| Salon. Estilos de mujer y los de hombre que faltan. | Cada estilo tiene su pelo o su gorro. |
| Sonido, escuchado por una persona en el menú y en un partido. | Sin cortes, chasquidos ni sonidos que falten. |
| Menú principal. Abrirlo y dejarlo en marcha en muchos arranques. | La imagen no se detiene. Un resultado limpio no demuestra que el fallo haya desaparecido. |
| Creador de jugadores. Elegir hombre, generar al menos 21 muestras de ADN sin salir de la pantalla y pasar a Salon y Sculpt. | Una línea `[HEAP] reserve <n> refused (...)` y ninguna `out of memory`. |
| Ritmo. Jugar un partido de Exhibición con escenas entre puntos y varias repeticiones, una de ellas con ventana secundaria. | `phase=live` con `requested_ms=16.67`, y `phase=replay` y `phase=reaction` con 33,33. En `[MOTION]`, `speed` cercano a 1. |
| Idioma. Iniciar en alemán y en francés, y guardar un jugador. | Textos y carga en el idioma elegido (`LoadGer00.jpg` en alemán) y guardado completo. |
| Controles. Cambiar teclas, vibración y zonas muertas en `controls.ini`. | Los cambios valen en menús y partido. Un valor inválido deja una línea en el registro. |
| Primer inicio desde Big Picture tras una preparación nueva. | Pantalla completa. Después se respeta el modo guardado. |
| Linux. Iniciar una segunda copia sobre las mismas partidas y provocar un fallo de Vulkan. | La segunda copia se rechaza y el fallo se muestra en pantalla. |

## Disco completo sin recortar 0.2.2

Ejecutar `tests/test_xdvdfs.py`, `tests/test_portable_install.py` y
`tests/test_recomplauncher.py`. Instalar después desde una imagen con la
partición en `0x18300000` y los ejecutables sin recortar. Los nueve
ejecutables de `assets/` deben coincidir con `original-images.json` y la
ISO debe conservar su huella. Repetir con el XISO y con la edición europea.

## Guardado del Creador 0.2.1

Compilar y ejecutar `topspin_material_preflight`. Los casos
`released-borrowed`, `released-owned` y `stale_export` cubren las texturas
liberadas y el rechazo en el punto de exportación. `topspin_material_registry`
registra 600 superficies vivas. En juego, cambiar tres
veces de peinado en Salon, comprar, iniciar Carrera y recargar con Continue
Career desde un proceso nuevo. Repetir cancelando antes la previsualización
sin personalizar al jugador y tras regenerarlo tres veces o más.

## Candidata intermedia 0.2.0

Ejecutar `tests/test_vertex_upload.py` y `tests/test_player_save_prompt.py`.
Antes del empaquetado, contrastar el perfil y las rutas del lanzador,
las 28 prestaciones y los cuatro controles de enlace. En una copia
de prueba por sistema hay que comprobar el disco USA, el rechazo de
Europa y de archivos comprimidos, la actualización sin ISO, el mando,
la creación de jugador, el aviso de guardado, el mapa tras reiniciar
y un punto con repetición en Exhibición. Identificar la GPU física
en cada proceso. Registrar por separado cualquier limitación de la prueba.
La [evidencia de la base](PC-2026-12.md) se conserva con su versión.

### Rutas de instalación

En Windows, el contrato `utf8_environment` transmite las rutas del menú y
de los ajustes a un proceso nuevo en una carpeta con ñ, ж y 日. Compara la
ruta con el argumento recibido, lee `graphics.ini` y comprueba que las
lecturas previas sigan siendo válidas. En Linux se conservan las rutas
UTF-8 de la instalación. Comprobar el arranque desde una ruta con espacios
y acentos en los dos paquetes.

### Estela del saque de riesgo

En la prueba de Vulkan `signed_scene_distortion`, verificar los cuatro
pares de coordenadas con y sin signo, incluida una segunda selección
del modo de la estela. El control anterior devuelve el color del mapa
de normales en los cuatro dibujos que solicitan coordenadas con signo.

En Exhibición, Sampras contra Hewitt en Melbourne, el defecto se reprodujo
en la GeForce RTX 2060 de Windows y la Radeon RX 9070 XT de Linux. Tras
corregirlo, en Windows se vio el destello cian al contacto y la pelota en
vuelo en un saque de 127 mph. En Linux, la misma secuencia de 129 mph a
1080p y 2160p dejó de mostrar rectángulos. Al omitir el dibujo en una
copia de control desapareció también la refracción local de la red.
Las pruebas usaron copias aisladas, mandos virtuales y capturas privadas.

## Partidas y materiales de R26

En Windows, ejecutar en serie los contratos del runtime, incluidos los
modos de guardado 20 y 21 y el de reparto de tiempo. Repetir con un
perfil nuevo, en una ruta donde las lecturas de texturas del jugador
superen 259 caracteres. Cerrar, arrancar y cargar desde Continue Career.
Cotejar por hash los archivos en el directorio activo y revisar el mapa.
Para comparar con Linux usar un guardado de prueba de la misma edición.

En el registro del juego comprobar la identidad física de la GPU en
cada proceso y la selección de los materiales. En el pase de control,
desactivar solo el procesamiento de materiales en bloque. Verificar en
una escena estable que los colores, las texturas y la geometría coinciden.
Comparar la duración de cada entrega por separado del tiempo total de
un fotograma. Ver [evidencia](PC-2026-12.md).

Las transiciones USA añadidas se comprueban en CPU con
`python native-linux/tests/loading_layout.py --cc clang` y
`python native-linux/tests/loading_guest_route.py --generated native-linux/src/recomp --cc clang`.
La segunda prueba usa el cargador, el escritor y VertexBuffer Lock
traducidos de cada imagen. Coteja los dos envíos y presentaciones por
JPG, la pila y los registros invitados y los límites de la asignación.
Ejercicio en Windows con memoria sintética. Ejecución de CPU en Linux
y comprobación visual del usuario en ambos sistemas pendientes.

## Fondo de carga de PlayerCreator R25

La prueba de CPU se ejecuta con `python native-linux/tests/loading_layout.py --cc clang`.
Comprueba el alcance del adaptador, los cuatro vértices, los límites UV y
la correspondencia con las seis densidades de render.
En Windows pasaron 186 casos por imagen para Menu, Game y PlayerCreator.
El caso POT del creador da 1024 × 512 sin el adaptador y 1280 × 720 con él
en el objetivo lógico de modo panorámico. Menu y PlayerCreator enlazaron
en Windows. En la copia privada de Windows a 1440p el fondo del creador
cubrió el lienzo y se observó una sola pelota. Repetir en Linux.

## Reinicio con los datos conservados

Ejecutar `python -m unittest discover -s tests -p test_title_roots.py` en
ambas plataformas y `python -m unittest discover -s tests -p test_ui_layout_restart.py`
en Linux. La segunda ejecución debe conservar el inventario de originales.
Comprobar aparte el reinicio con resolución personalizada y el guardado real.

## Hardware de renderizado desde R24

Toda comprobación que dibuje necesita Vulkan sobre una GPU discreta
o integrada, incluso sin ventana. Comprobar el tipo real y el identificador
del adaptador antes de dibujar, conservar las líneas `[PC-GPU]` de cada
proceso y rechazar los errores de validación, incluidos los de procesos
hijo. Si falta una GPU apta, dejar la prueba pendiente. El adaptador y el
controlador figuran en el registro. `tests/test_pc_gpu.py` usa metadatos
sintéticos, sin crear dispositivos ni dibujar.

Ejecutar `check_replay_raster.py` y `check_pc_materials.py` desde
`native-linux/tests`, además de `tests/check_native_mode_supervisor.py`
con `--present` y datos de prueba. Reservar los casos de ventana para un
entorno gráfico acelerado. Separar las pruebas sin monitor de las que miden
presentación en pantalla. El caso normal de `topspin_vulkan_pc_commands`
debe registrar cero vértices interpretados fuera de errores simulados.

Para medir la cola sin monitor, ejecutar `topspin_vulkan_replay_raster
gpu-pacing` en una GPU con marcas temporales de Vulkan. La prueba usa
la cola de gráficos del juego, un fondo y un cuadrilátero en movimiento
a 2560 × 1440. Comprueba el color en la imagen final. Cuenta 240 cuadros
tras 30 de calentamiento. `GPU upload and draw` mide el tiempo entre dos
marcas de la GPU dentro del envío. `host draw to fence` abarca desde el
inicio del dibujo hasta que el equipo confirma el trabajo. El código 77
indica que faltan marcas temporales. Con una ventana de prueba acelerada,
`window-pacing` mide el envío para presentar la imagen. Anotar por separado
mediana, percentiles 95 y 99, máximo y número de intervalos sobre 25 ms.
Ninguna de estas métricas mide la latencia al monitor.

En Linux sin escritorio acelerado, pasar `--protocol-only` a
`tests/check_native_mode_supervisor.py` y `tests/check_packaged_session.py`.
Un proceso de prueba atiende los mensajes de apertura y cierre mediante
el código de producción de `window_host.c`, sin SDL, servidor X ni
gráficos. En la copia de prueba del paquete se verifica su huella junto
con la de los nueve procesos inertes antes de arrancar. Sirve para validar
las rutas, los códigos de error y los cambios de modo. Probar la ventana,
el foco y la presentación de forma independiente.

La compilación del instalador ejecuta `--self-check` para la consola y
`--check-ui-deps` para cargar las bibliotecas de Qt y el plugin nativo
sin inicializar una aplicación gráfica. Reservar `--self-check-gui` y las
pruebas interactivas de Qt (`MAXSPIN_TEST_DESKTOP=hardware`) para un
escritorio acelerado y aislado.

## Arranque y texturas R23

Ejecutar los nueve programas `topspin_*_port_test` y
`topspin_port_sdl_test`. Con mandos presentes al inicio, la primera
consulta de cambios debe anunciar cada puerto una vez. En la prueba
manual, activar `TOPSPIN_INPUT_STATUS=1` y `TOPSPIN_SCENE_TRACE=1`.
Con un solo jugador, buscar `first port insertion mask=0x1` y
`menu enabled players mask=0x1`. Verificar visualmente el paso al menú
principal al pulsar Start, el botón de confirmar o Enter.

Para verificar la entrega al menú, configurar CMake con
`-DTOPSPIN_TEST_MENU_GENERATED=/ruta/absoluta/a/src/recomp/menu` en una
compilación privada con la traducción USA y construir únicamente
`topspin_menu_activation_test`. Con `TOPSPIN_NATIVE_PORTS=1` y con
`TOPSPIN_NATIVE_PORTS=live` ejecutar el programa por separado con los
argumentos `pad`, `keyboard`, `merged` y `second`. Los ocho casos deben
mostrar `inserted=1`, `menu=0x2`, `events=2`, A en el fotograma 30 y
Start en el 60. El último caso debe indicar P2. El ejecutable y la unidad
de prueba generada contienen código de la copia local y se excluyen del
paquete.

Ejecutar `topspin_vulkan_pc_commands` con `--bindings`,
`--bindings-scalar` y `--bindings-observed`. Comparar el estado en cada
corte y los cuatro colores. La ruta por lotes deja 12 escrituras
individuales de 46.896. Ejecutar `topspin_vulkan_pipeline material-failure`
y comprobar una sola creación fallida del material en 300 dibujos.
Comprobar también los registros de validación Vulkan en Linux.

## Receptor de mando y foco R22

Compilar `topspin_menu_input_sdl_test`, `topspin_input_host_sdl_test`,
`topspin_port_sdl_test` y `topspin_rumble_sdl_test`. En Linux, añadir
`topspin_input_x11_attach` con el host en un servidor X11 privado y
acelerado por la GPU. Revisar el aislamiento antes de definir
`TOPSPIN_TEST_PRIVATE_X11=hardware`. El ensayo genera eventos XTest para
todo el servidor. Nunca usar el escritorio del jugador. Si no hay un
servidor de pruebas con aceleración física, dejar este caso pendiente.
El ensayo de menú filtra el inventario a un receptor virtual con la
disposición de xpad, botón 7 para Start y 0 para confirmar. Fuerza los
dos extremos de un toque entre consultas, conserva el índice de jugador
y comprueba las etiquetas antes y después del primer botón. También
simula un puerto no disponible al conectar, sin repetir la notificación.

Para la prueba de usuario, `TOPSPIN_INPUT_STATUS=1` anota el foco, las
capacidades de la asignación, la primera actividad aceptada del mando y
el primer botón entregado al lector. Los datos de esta prueba no indican
por sí solos si la pantalla aceptó la acción. Comparar con
`TOPSPIN_SCENE_TRACE=1` y comprobar visualmente el cambio de pantalla.

## Solicitudes de pantalla R22

```sh
python -m pytest -q tests/test_graphics_notifications.py tests/test_pc_display_clock.py
python native-linux/tests/check_display_tick.py --generated native-linux/src/recomp
python tests/check_native_display_links.py build
```

Ejecutar también los objetivos de prueba `topspin_display_service_test`,
`topspin_display_tick_test` y `topspin_frame_queue_test`. La segunda orden
compara en memoria los lectores y productores de la traducción local de
las nueve imágenes. La última requiere los ejecutables sin quitar símbolos.
La prueba de notificaciones debe conservar el bloqueo en cada operación
intermedia, entregar 100 000 peticiones en orden y mantener el tratamiento
anterior de los otros 1 201 avisos. La prueba integrada comprueba la salida
inmediata, la diferida y el desvío con callback.

En juego, anotar las líneas `[DISPLAY] PC frame requests delivered` y
`[DISPLAY] PC clock delivered` en cada modo. Repetir con
`TOPSPIN_NATIVE_FRAME_REQUESTS=0` manteniendo iguales el resto de ajustes.
Comparar cambios de modo, fundidos y repeticiones con las mismas entradas.

## Lectura de música R21

```sh
python -m pytest -q tests/test_pc_music.py
python native-linux/tests/check_pc_music.py --generated native-linux/src/recomp
python tests/check_native_music_links.py build
```

La primera orden usa bancos sintéticos. Con `TOPSPIN_MUSIC_DIR` apuntando a
`Media/Sounds/Data` de una copia privada USA incluye los cinco bancos reales.
La prueba solo opera sobre duplicados temporales. Comprueba la primera
lectura de 2 KiB y la continuación con desplazamientos y destinos sin
alinear, compara cada byte y verifica los archivos y firmas anteriores.
En Windows repetir con `TOPSPIN_SDK_ROOT` apuntando al SDK preparado.

Las últimas dos órdenes requieren la traducción local y los ejecutables con
símbolos, respectivamente. Pasar el directorio de los nueve ejecutables,
por ejemplo `build/title` en Windows. Cada uno de los siete lectores debe
abrir la ruta instalada, respetar la ausencia del archivo y mantener la
ruta de copia de control. Probar en juego la música de Menú, Creador
y Carrera y comprobar si el registro contiene `[PC-MUSIC]` o `[MENU-DISK]`.

## Materiales Vulkan R20

Construir `topspin_static_shaders_test` y `topspin_vulkan_pc_draw`. Ejecutar
el primero y pasar la ruta del segundo a la comparación. Añadir la extensión
`.exe` en Windows.

```sh
python native-linux/tests/check_pc_materials.py build/topspin_vulkan_pc_draw --pairs 6
```

Cada par debe producir 27 imágenes idénticas y el mismo estado completo
en dos procesos. El contador de generación de fuentes de fragmento es
nueve en la referencia y cero en la ruta nativa. Rechazar las 3 584
mutaciones y comprobar la sustitución de un cubo por una textura plana
sin volver a declarar el material. El guion comprueba también los errores
de validación que la capa Vulkan emita por la salida del proceso.

## Vértices, índices y programas R19

La prueba de CPU usa el lector de producción con un espacio sintético.
La prueba Vulkan crea un dispositivo sin ventana. Pasar el directorio
de binarios sin quitar símbolos al último comando.

```sh
python -m pytest tests/test_geometry_stream.py
cmake --build BUILD --target topspin_vulkan_pc_commands
BUILD/topspin_vulkan_pc_commands --packets
BUILD/topspin_vulkan_pc_commands --packets-scalar
BUILD/topspin_vulkan_pc_commands --packets-observed
BUILD/topspin_vulkan_pc_commands --packets-bench
BUILD/topspin_vulkan_pc_commands --packets-bench-scalar
python tests/check_native_display_links.py BUILD
```

Comprobar los píxeles del triángulo y los contadores de 164 y 23 936
palabras de prueba. En el primer caso no se esperan llamadas individuales
para los paquetes completos admitidos. Los otros dos modos deben conservar
todas esas llamadas. El observador de constantes comprueba el dato y la
versión en el momento del aviso. Los bancos de tiempo descartan los lotes
antes de dibujar. No miden la velocidad del juego.

En una sesión manual, `RECOMP_PB_SCAN=1` añade la línea
`[PC-GEOMETRY]` a los informes de actividad cuando el juego ha enviado
lotes compatibles. `TOPSPIN_NATIVE_GEOMETRY=0` conserva el camino individual
para comparar la misma escena. Ambas variables se leen al inicio.

## Límites del dispositivo y recursos en vuelo R18

Compilar los objetivos indicados en un directorio de pruebas. Sustituir
`$bin` por el directorio de los ejecutables y añadir `.exe` en Windows.
En Linux usar una pantalla X11 privada para los casos de ventana. Estas
órdenes solo usan datos sintéticos.

```sh
python -m pytest tests/test_pc_video_settings.py tests/test_pc_display_clock.py
python native-linux/tests/check_replay_raster.py "$bin/topspin_vulkan_replay_raster" --wsi
for n in $(seq 0 14)
do
    "$bin/topspin_vulkan_submission" "$n" || exit 1
done
"$bin/topspin_material_readback"
"$bin/topspin_material_preflight"
```

El caso `limit-budget` usa 128 MiB y debe conservar el menú de 1920 × 1080
tras seleccionar otras cuatro superficies. `limit-minimum` rechaza 16 MiB.
`limit-same` conserva 1080p con SSAA 2×2. Las pruebas de envío 8, 9 y 14
comprueban el vencimiento de la espera con una imagen o captura pendiente.
10 y 11 comprueban la pérdida del dispositivo al reiniciar el registro de
órdenes. 12 y 13 prueban las rutas normales. Con la capa de validación
inspeccionar también los registros de cada proceso en busca de VUID y
`SYNC-HAZARD`. El código de salida por sí solo no descarta avisos de la capa.

## Publicación de comandos R17

Ejecutar en ambos sistemas con los nueve módulos USA preparados en local.
Las tres primeras órdenes solo requieren compilador, CMake y memoria de
prueba. Las variables de la cuarta añaden la verificación del disco USA y
del C generado. En Windows se pasan por el entorno de PowerShell.

```sh
python -m pytest tests/test_command_producers.py tests/test_render_owner.py
cmake --build BUILD --target topspin_command_wake_test
BUILD/topspin_command_wake_test --bench
TOPSPIN_INPUT_ASSETS=assets TOPSPIN_INPUT_GENERATED=native-linux/src/recomp python -m pytest tests/test_command_producers.py
python native-linux/tests/check_command_producers.py --generated native-linux/src/recomp
python tests/check_native_display_links.py BUILD_IMAGES
python tests/check_menu_scene_trace.py --generated native-linux/src/recomp/menu --work check-scenes
```

Usar una carpeta nueva para `check-scenes`. El modo `--reference-only`
del comparador de comandos debe fallar porque conserva los tres accesos
al registro de caché. Los tiempos del banco entre hilos omiten la CPU del
resto del proceso, Vulkan y el monitor. La prueba de reloj fuerza una
interrupción al publicar la hora y demoras de cada hilo en el cierre.

El usuario puede comparar por separado `TOPSPIN_NATIVE_SUBMIT=0` para
recuperar la entrega previa y `TOPSPIN_COMMAND_WAIT=0` para omitir solo
la espera del hilo en reposo. Anotar la continuidad de los fundidos, el
inicio de la repetición y la vuelta al marcador. Para un aviso de Menú
superpuesto activar `TOPSPIN_SCENE_TRACE=1` y localizar el último
`[SCENE-TRACE]`. Si la pantalla sigue respondiendo, comprobar el nombre
que aparece en `above` frente a `active`, `focus`, `modal` y `ball`.
El registro omite los paneles internos de la misma escena.

## Reloj de pantalla R16

Con `TOPSPIN_INPUT_ASSETS` apuntando a la carpeta extraída de la edición
USA, ejecutar en cada plataforma las siguientes pruebas.

```sh
python -m pytest tests/test_pc_display_clock.py tests/test_frame_queue.py
python native-linux/tests/check_display_tick.py --generated native-linux/src/recomp
cmake --build BUILD --target topspin_display_tick_test topspin_display_service_test
cmake --build BUILD --target topspin_between_turns_test
python tests/check_native_display_links.py BUILD_IMAGES
```

Ejecutar ambos programas de prueba que produce CMake. Las 256
combinaciones de entrega incluyen otra interrupción pendiente, un
dispositivo desconectado, el bloqueo del planificador ocupado y una
rutina aplazada previa. La prueba de integración usa eventos reales de PC
y memoria sintética. Comprueba que dos hilos que llegan al arrancar
obtienen un evento único, que ninguno lee el tiempo con un origen
provisional y que se entregan 24 pulsos seguidos. La traducción privada
se usa solo para comparar siete funciones aisladas. En partida se debe
comprobar el primer mensaje de entrega directa en el registro además
de medir los intervalos visibles y el audio durante un relevo.

## Presentación y carga R15

Con la traducción local de la edición USA, usar las siguientes pruebas
en Windows y Linux. El directorio de prueba de Menú debe ser nuevo.

```sh
python -m pytest tests/test_frame_queue.py tests/test_packaged_log_rotation.py tests/test_character_windows_reader.py
python native-linux/tests/check_frame_queue.py --generated native-linux/src/recomp
python tests/check_menu_loading_indicator.py --generated native-linux/src/recomp/menu --xbe "assets/TopSpin(Menu).xbe" --work check-ball
python tests/check_native_display_links.py BUILD_IMAGES
```

`BUILD_IMAGES` contiene los nueve ejecutables con sus símbolos. Revisar
también `topspin_frame_queue_test`, `topspin_vulkan_video_plane` sin argumentos
y con `window` y `window-curve`, y `topspin_vulkan_overlay_sequence`.
Contrastar capturas con el área de dibujo oculta y dos curvas sucesivas.
En Linux, activar la
validación de sincronización de Khronos y comprobar los registros aunque
el ejecutable termine con éxito. Verificar que el lienzo conserva sus
píxeles, que el plano de vídeo conserva sus colores y que al quitar la
curva reaparece el color de partida. El control en pantalla corresponde
al usuario. Anotar por separado la pelota, el selector de Carrera y cada
aviso que continúe visible al mover una opción del menú.

## Reinicio de paneles R14

Ejecutar python -m pytest tests/test_menu_panel_lifetime.py
tests/test_recomplauncher.py tests/test_supervisor_validation.py en una
sola línea. Con TOPSPIN_INPUT_ASSETS apuntando a la raíz de la copia USA
se comprueban además las cuatro entradas, las curvas de visibilidad y
opacidad y las huellas de los tres recursos. Para probar la actualización,
usar una copia privada de los datos preparados con el menú v4. Preparar
sin ISO y comprobar el menú v5 y la conservación del juego importado,
ajustes, tenistas, partidas y programas de vértices. Al repetir la operación
debe reutilizarse el menú nuevo.

El supervisor sintético rechaza mensajes de validación, VUID y riesgos de
sincronización Vulkan en ambos registros aunque el proceso termine con cero.
El caso window-changes inyecta dos fallos sucesivos al consultar la superficie.

## Secuencia de vídeo R13

En Windows y Linux compilar y ejecutar `topspin_overlay_plane_test`,
`topspin_executor_service_test`, `topspin_overlay_sequence_test`,
`topspin_vulkan_overlay_sequence` y `topspin_vulkan_video_plane`. Repetir
el último con `window` y la secuencia de CPU con `TOPSPIN_PVIDEO=0`. Las
imágenes son sintéticas. Verificar el color y que al saltar el vídeo
vuelve la imagen anterior completa. En Linux repetir con validación de
sincronización Vulkan. Con la traducción privada, la comparación opcional
`python native-linux/tests/overlay_guest.py --generated native-linux/src/recomp/boot`
reproduce de forma acotada la espera del código anterior. No ejecuta Boot.
Con los binarios sin despojar de símbolos, `python tests/check_native_video_links.py DIR`
comprueba las cuatro llamadas a vídeo y ambas entradas de despacho de Boot
en PE o ELF sin ejecutar la imagen.
La prueba de juego debe cubrir los cuatro vídeos, el salto, el audio y el
paso al menú. La entrada normal por Menu no recorre esa secuencia.

## Preparación de vértices R13

En R13, con `TOPSPIN_GAME_XBE` apuntando al fichero de Game de la edición
USA, `tests/test_shader_cache.py` verifica el total de 517 y la identidad de
los tres programas adicionales observados en registros. Sin la copia del
jugador, las pruebas sintéticas cubren registros sin cabecera, constructores
incompletos y secciones fuera de límites. Repetir instalación y reparación
en las dos plataformas y comprobar que no se distribuye SPIR-V del título.

## Puertos nativos R12

Compilar `topspin_input_readers_test` y las cuatro pruebas SDL. Ejecutar
los nueve casos de cada grupo `input_actions`, `rumble` y `port`. El caso
`topspin_port_sdl_test` usa solo mandos virtuales. Debe cubrir la retirada
y sustitución entre dos consultas, los cuatro puertos ocupados y el teclado
compartido con el jugador uno. El contador de inicios de USB debe quedar en
cero en modo nativo y en uno con el transporte de compatibilidad.

Comprobar las imágenes USA por separado con `tests/test_native_port_adapters.py`
y los binarios con `python tests/check_native_input_links.py <directorio>`
antes de quitar símbolos. El segundo paso usa `nm`, `objdump` y la
traducción local. No inicia ningún modo. En partida, comparar el arranque
y el cambio de jugador en el modo predeterminado, `live` y `0` con el
teclado y los distintos tipos de mando. Comprobar que un cambio de pantalla
no deje motores activos ni convierta una pulsación mantenida en Confirmar.

## Preparación de programas R11

En el build nativo, construir `topspin_static_shaders_test`,
`maxspin_prepare_shaders`, `topspin_vulkan_pc_commands` y
`topspin_vulkan_pipeline`. Ejecutar la primera prueba y el caso
`precompiled` de la última con la opción predeterminada de CMake. Los 17
módulos deben coincidir con lo que genera shaderc y el primer fotograma
debe tener cero compilaciones en ejecución. Con
`-DMAXSPIN_PRECOMPILE_SHADERS=OFF` repetir el resto de casos con el
compilador dinámico.

Asignar `MAXSPIN_SHADER_HELPER` al ejecutable de preparación,
`MAXSPIN_COMMAND_PROBE` a la prueba de comandos y, opcionalmente,
`TOPSPIN_GAME_XBE` al archivo privado verificado. Ejecutar
`python -m pytest tests/test_shader_cache.py`. Además de verificar la
selección de instrucciones, esta prueba compara los píxeles de un triángulo
antes y después de alterar y reparar la caché. El programa empleado para
dibujar es sintético. Las pruebas con la ISO comparan los archivos de caché
de la instalación guiada y de la preparación administrada. En partida el
registro `[VKCACHE]` muestra cuántos programas preparados se usaron.

## Qué constituye una prueba

Cada ejecución registra revisión de fuente, hash del binario y del recurso de entrada, equipo, SO, controlador gráfico, configuración, escena, duración y quién comprobó el resultado. Guardar capturas, partidas de prueba y PCM en el espacio privado. El resultado público puede contener métricas, diferencias y referencias al acta. Indicar explícitamente si se usó un doble, una captura histórica, un fixture fuera del juego o una sesión jugada por el usuario.

En diciembre las pruebas de Windows se realizan en la PC con RTX 2060. Las de Linux se realizan en el PC Linux de pruebas con Bazzite y RX 9070 XT, con la Radeon integrada como segunda GPU. Los resultados antiguos por software se conservan solo como antecedentes. El usuario realiza todas las pruebas de juego. Las pruebas automáticas emplean recursos sintéticos, verificadores sin juego o destinos simulados en copias de prueba. Conservar partidas, originales y versiones anteriores. La [matriz de diciembre](PC-2026-12.md) identifica la cobertura por equipo.

Para la presentación, ejecutar `native-linux/tests/check_replay_raster.py` con el ejecutable `topspin_vulkan_replay_raster` y `--wsi`. Deben pasar 18 casos, incluidos los de pérdida durante la creación de semáforos, escasez de memoria y espera forzada. Ejecutar aparte `window-pacing` y comparar cuatro pasadas alternas. En Windows usar `RECOMP_WIN32_TIMER_TAIL=0` como control del reloj. En ambas plataformas `RECOMP_PRESENT_HOST_WAIT=1` permite comparar la entrega síncrona. Conservar el p99 de los intervalos y la distribución del retraso del productor por separado.

## Matriz de aceptación

Cada fila tiene dos casillas independientes, Linux y Windows. Una prueba cruzada como LAN necesita además el resultado entre ambas. El estado de esta pasada queda en [PROGRESS](PROGRESS.md). “Referencia” significa comportamiento del original o evidencia de una versión previamente aceptada dentro de su alcance. Si el runtime actual omite un efecto, usar el original para ese efecto.

| ID | Caso y procedimiento | Resultado necesario para cerrar |
| --- | --- | --- |
| V01 | Integridad y arquitectura. Verificar los hashes de los archivos Linux, Windows y fuente contra la lista archivada. Leer las cabeceras del propietario de ventana y las nueve imágenes dentro de cada paquete. Comparar las prestaciones de ambos manifiestos contra `FEATURES.json`. | Tres hashes válidos, diez ELF64 x86-64 en Linux y diez PE32+ AMD64 en Windows para esos componentes, igualdad de IDs y revisiones. Esta prueba es estática. |
| V02 | Instalar desde ISO admitida, reubicar, reabrir herramientas, repetir con original alterado/ausente, disco lleno, cancelación y reintento. Evaluar rutas Unicode, destino ocupado y actualización desde una instalación anterior. | Todas las entradas válidas verifican hashes e identidad de cachés. Los errores conservan originales, partidas, instalación previa y ubicación del estado del usuario. [Pruebas históricas del instalador](PROGRESS.md#registro-de-evidencia) |
| V03 | CPU, kernel y memoria. Generar los nueve módulos en un directorio nuevo. Cotejar muestras de llamadas directas e indirectas, error de destino desconocido, enteros, NaN/redondeo, alineación, excepciones, TLS, eventos, cancelación y vectores de integridad. Probar cada propietario de memoria con su acceso heredado desactivado. | Mismos valores, orden y errores acordados por caso en ambos SO. Registrar alcanzabilidad y retorno de los huecos del traductor. Resolver o aislar con fundamento los ocho fallos históricos. Detectar si un sitio crítico todavía usa la ABI o una página de consola. |
| V04 | Entrada completa y glifos. Fixture aislado con muestras y contador de flancos; después el usuario valida el mismo recorrido en ambos SO. Cubrir cuatro jugadores cuando aplique, teclado, ejes, gatillos, zona muerta, vibración, foco, dos mandos alternados, reconexión, remapeo, selección manual y Steam Input. | Una acción por flanco, repetición de menú correcta y vibración en el jugador indicado. En orden sur/este/oeste/norte, Xbox A/B/X/Y, PlayStation cruz/círculo/cuadrado/triángulo y Nintendo B/A/Y/X. Comparar menú, partido, pausa y vuelta. Documentar dispositivo y USB/Bluetooth; si falta un dispositivo, la casilla queda parcial. Retirada del transporte probada con V13. |
| V05 | Gráficos. Escenas pareadas de cancha, red, tenue transparencia, pelo/LOD, sombras, UI, cargas, vídeo y repeticiones. Registrar comandos Vulkan o descriptores de cada pase, viewport, extents, color/profundidad y readback antes de presentar. Evaluar 720p, 1080p, 2160p, 16:9, ventana y pantalla completa, original/SSAA y filtros de sprites admitidos. | Geometría, profundidad, alpha, recorte, subventanas y materiales conservados. Distinguir dimensión de los assets, raster por pase, reconstrucción y salida. Justificar superficies que permanecen en resolución lógica. Comparar muestras idénticas por hash cuando proceda o tolerancias fijadas sobre la referencia. Registrar GPU/VRAM y escalado. |
| V06 | Audio y sincronización. Probar tono/impulso, bancos PCM/ADPCM y formatos identificados, frecuencia, canales, bucle, pitch, pausa/reanudación, underrun y reinicio. Comparar antes del dispositivo muestras de mezcla, niveles, canales, colas de efectos y marcas de presentación de vídeo. El usuario revisa saque, golpe, público, voz y música. | Identidad/variación esperada por cue, duración y sincronía dentro de las tolerancias de referencia fijadas antes de modificar. Ningún recorte inesperado, salto de cursor o canal perdido. Las diferencias de GP/EP se cotejan con el original. |
| V07 | Partido, reglas e IA. Usar estado de referencia y entradas conocidas para la física fuera del juego. El usuario juega un partido hasta resultado y regreso, compara dificultades, animación, saque, golpes, bote, red, marcador y colisiones. Tomar muestras del mismo tick. | Contactos, orden de golpes, resultados y duración de eventos conservados en ambos SO. Si hay azar, fijar semilla comprobada o medir la distribución original y su variación antes de aceptar diferencias. |
| V08 | Guardado, perfiles y recuperación. Usar copias de partidas existentes y perfiles nuevos, creador y Carrera. Guardar dos veces, cerrar, cargar en frío y trasladar copia entre SO. Probar falta de espacio, interrupción durante publicación y recuperación con generaciones anteriores. | Partida vieja legible, confirmación de cambios, estado anterior recuperable y hashes de originales intactos. Preferencias gráficas separadas y paquetes congelados sin redirigir guardados. |
| V09 | Modos, UI y cinemáticas. Trazar traspasos de Boot/Menu/Game/Career/Training/PlayerCreator/Shop/Online y la ruta que conduce a Stop, documentando sus condiciones. El usuario comprueba ventana persistente, foco, menús, pausa, repeticiones, duración y salto de XMV. | Destinos correctos, una ventana válida, mismo jugador, configuración y paquetes. Conservar orden, tiempos y aspecto de cámaras y fotogramas YUY2, foco y retorno de scripts. No fabricar una página de éxito para validar una transición natural. |
| V10 | Paquetes de tenistas. Fixture compartido con dos válidos y uno incompatible; probar modificaciones durante sesión, conflictos, reinicio y rollback. Comparar ambos atuendos/LOD, pelo, piel, marcadores y orden visible masculino/femenino. | Misma aceptación por validador y misma selección durante toda la sesión. Los inválidos conservan al original y las partidas. Probar 32 slots del contrato, incluyendo 17–32 y su correspondencia visible. |
| V11 | Rendimiento y cadencia. Medir tiempo de CPU/GPU, memoria/VRAM, p50/p95/p99 de frametime, saltos, latencia de entrada y muestras de audio. Usar la misma escena, duración y nivel de carga, repetir con caché fría/caliente. Separar ticks, poses nuevas, envíos, presents y cuadros visibles repetidos/interpolados. | Informar original/60 y, solo cuando existan, 90, 120 o desbloqueado. A 120, el intervalo nominal es 8,33 ms; registrar distribución y fallos de plazo sobre hardware identificado. Probar por separado 4K y 120 y medir su combinación antes de prometerla. Misma física, reloj, cortes y sincronía a cada frecuencia. |
| V12 | Red y servicios. Distinguir interfaz, detección LAN, partida System Link, reconexión y autenticación remota. Verificar descubrimiento y fallo de conexión entre los dos equipos. El usuario comprueba la partida y regreso. | Acreditar cada operación mediante sus dos extremos y resultado en el juego. Conservar error legible cuando el servicio esté indisponible. Una pantalla Online o un enlace PHY simulado acreditan solo pantalla o consulta. |
| V13 | Ausencia de emulación y paridad final. Por cada subsistema, mapear productor/consumidor, alternativas y errores. Recopilar mapas de enlace, símbolos y dependencias estáticas y dinámicas. Ejecutar el corte con el backend heredado desactivado, contabilizar cada entrada y retirar el enlace/registro cuando cese su último consumidor. Relink y prueba final en ambos SO. | Sin rutas alcanzables al componente retirado, incluso tras fallo, reconexión o cambio de modo. Para el producto final, demostrar que arranca y juega sin mapa Xbox obligatorio, intérprete de microcódigo, NV2A, MCPX, AC’97, OHCI ni servicios virtualizados. Revisar JIT, binarios auxiliares y opciones que reactiven un backend heredado. Aceptación del usuario de los recorridos finales en ambos sistemas. |

## Comprobaciones reproducibles de R9

Usar una copia de desarrollo y los programas sintéticos de CMake.

- V04. Compilar `topspin_input_readers_test`, ejecutar los nueve
  `topspin_<modo>_rumble_test` y los nueve lectores. Pasar el ejecutable
  `topspin_rumble_sdl_test` a `native-linux/tests/check_rumble_sdl.py`.
  Verificar también `topspin_input_host_sdl_test` y `topspin_menu_input_sdl_test`.
- V05. Ejecutar `topspin_vulkan_pc_commands` sin argumentos, con `--display`
  y con `--display-1440`. Probar `topspin_vulkan_pipeline` con `init-loss`,
  `fragment-loss`, `vertex-loss`, `pipeline-loss`, `retry-loss`,
  `retry-budget`, `pressure`, `fence-loss`, `helpers`, `helpers-loss` y
  `helpers-refusal` en procesos separados. `helpers` compara la imagen
  preparada por los hilos auxiliares con la grabada directamente.
  `helpers-refusal` rechaza shaders y un pipeline en esos hilos y comprueba
  que ningún dibujo falta. Ejecutar también
  `topspin_dxt_decode_test`, que compara el decodificador por bloques con el
  de texeles.
- Imagen intermedia. `topspin_vulkan_rt_regression second_picture` comprueba
  que solo se mueve el dibujo pedido, que la superficie del título no cambia y
  que su imagen vuelve después, también cuando la segunda se abandona por falta de
  tiempo. `second_picture_made_ahead` deja 7 ms por paso y comprueba que las
  superficies se crean antes, `second_picture_in_parts` divide la grabación en
  partes y `second_picture_first` muestra la imagen intermedia en el turno de la
  del título, en una ventana sin pantalla, y comprueba cada aviso, su orden y su
  momento. `second_picture_too_many` llena la lista de superficies y
  `kept_picture_quit` cierra con una imagen pendiente.
  `topspin_between_turns_test` recorre esperas completas con un reloj propio:
  comienzo y todos los finales de una repetición, retrasos, vistas y juego en
  vivo.
  `native-linux/tests/pc_flip_wait.c` cubre la espera con plazo. En
  partida, `TOPSPIN_INTERP=1` escribe una línea `[BETWEEN]` por pasaje: pasos
  del título (`steps`), imágenes empezadas (`attempted`), mostradas (`shown`),
  omitidas por el límite de tiempo (`limit`) y por otras causas (`other`).
  `delayed` cuenta imágenes tardías y `overran` identifica los excesos de
  plazo. El objetivo sigue siendo cero en ambos. `backlog` es la parte de
  `delayed` que ya estaba en cola al detectar un retraso en pantalla. Cada
  `cause=backlog` conserva la pausa en curso. Un segundo retraso independiente
  de pantalla o una espera causada por la interpolación detiene los intentos
  en una escena. En una repetición se detienen al tercer incidente. `clock`
  cuenta los desplazamientos del reloj que solo provocan una pausa.
  En repeticiones, `estimates` cuenta los descartes por coste previsto
  cuando el original terminó con margen. `pause after estimate` identifica
  los pasos de la pausa breve que puede seguir a esos descartes.
  `made` cuenta las superficies creadas por adelantado, `kept` las imágenes del
  título de una repetición que salieron un refresco después y `left_out` las que
  cedieron su turno a la siguiente. Con `TOPSPIN_INTERP_LOG=1`, cada toma de una
  repetición escribe `[BETWEEN-SHOT]`: `behind_us`, el menor y el mayor retraso
  de sus imágenes desde el pulso del reloj, que varía con este; `late_us`, el
  mayor retraso de una entrega desde su hora prevista, que debe ser menor de
  1 ms; `lead_us`, cuánto antes del pulso se entregan; `before_refresh_us`,
  cuánto falta entonces para el refresco de la pantalla, 0 si el controlador no
  lo indica, y `moved`, cuántas veces una imagen desigual adelantó las
  entregas. `TOPSPIN_INTERP_ROOM_US=5000` deja en
  las escenas entre 5 y 8 ms por paso, como una tarjeta más lenta, y
  `1800-3400` entre 1,8 y 3,4 ms. `TOPSPIN_INTERP_PHASE_US=1400:1600` hace que
  las repeticiones cuenten con un refresco 1,4 ms después de cada pulso y
  entreguen sus imágenes hasta 1,6 ms tarde; la línea `[BETWEEN] test:` repite
  los valores aceptados.
  El tiempo de GPU de la segunda imagen solo está en esa línea, no en
  `[GPU-FRAME]`.
- V09. `tests/check_native_mode_supervisor.py` con `--present`,
  `--wsi-recovery` y las dos variantes de gestión de datos. El primer envío
  debe corresponder al primer cuadro pintado. El programa solo instala sus
  procesos sintéticos en directorios de trabajo nuevos.

El [registro de diciembre](PC-2026-12.md) distingue los resultados de los dos
sistemas y las pruebas de juego pendientes.

## Cómo continuar desde las pruebas existentes

| Punto de partida | Uso en la siguiente revisión |
| --- | --- |
| `tests/test_portable_install.py`, `test_xdvdfs.py`, `test_portable_packaging.py`, `test_pack_release.py` en `tests/` | Mantener la preparación portátil y el control de prestaciones con casos negativos. `tools/check_feature_parity.py` debe pasar antes de empaquetar. |
| `windows/native/runtime/tests/`, `windows/native/tests/` | Contratos nativos de turnos de hilo, guardado, volumen y MMIO. |
| `native-linux/tests/check_save_generation_linux.py` | Ejecutar con el venv y el sandbox del PC Linux de pruebas y un `--work` local. Compila contratos CPU con y sin el escritor transaccional, usa árboles sintéticos y compara la selección de UserData, TitleData, la publicación y los rechazos. `--source` permite repetir el caso contra el export de referencia. |
| `topspin_vulkan_smoke` y `topspin_pcm_output_smoke` | Disponibles con `TOPSPIN_RUNTIME_ONLY=ON`. Vulkan dibuja un triángulo sin ventana y coteja los 47 píxeles de dos destinos RGBA8. PCM coteja el orden de las tramas acumuladas, suministra una señal sintética de 48 kHz y comprueba los buffers que acepta el dispositivo y su reinicio. V05 y V06 siguen abiertos para escenas y audio del título. |
| Salida de reserva waveOut | En el PC Windows de pruebas se enviaron dos secuencias de 10.240 tramas estéreo desde el monitor APU al dispositivo y se verificaron su orden y finalización. [Registro de la prueba aislada](PROGRESS.md#generación-dibujo-de-prueba-y-bloques-pcm--19-de-noviembre-de-2026) |
| Presentación en ventana | El renderizador presentó a 320 × 240 y 490 × 390 en ambos sistemas y volvió a presentar después de minimizar y restaurar. Los cambios de modo y de trabajador siguen abiertos en V05 y V09. [Registro de la prueba aislada](PROGRESS.md#generación-dibujo-de-prueba-y-bloques-pcm--19-de-noviembre-de-2026) |
| `tests/check_native_mode_supervisor.py` | Ejecutar en los equipos de prueba con `--build` apuntando al runtime nativo compilado y `--work` a una carpeta nueva. Con `--present`, el recorrido normal exige que cada proceso presente en Vulkan sobre la misma ventana. V09 queda pendiente de los recorridos del usuario, con sus transiciones, menús, pausa y cinemáticas. |
| `tests/check_native_generation.py` | Ejecutar en los equipos de prueba con las dependencias del traductor y `--work` apuntando a una carpeta nueva. Genera nueve programas sintéticos, compila el C, verifica el resultado y coteja las salidas de una segunda generación con el mismo análisis. |
| `tests/test_pipeline_analysis_identity.py` y `vendor/xboxrecomp/tools/recomp/` | Comprobar la identidad del XBE, la huella del generador y los hashes de las salidas con datos sintéticos. Traducir y compilar los casos de referencia de CPU y conservar los resultados por plataforma. La alcanzabilidad durante el juego corresponde a V03. |
| `tests/test_character_packages.py`, `test_character_session.py` en `tests/`, `windows/native/character-launcher-tests/frozen_fixture.c` | Reutilizar el mismo corpus y validador, confirmar congelación, caída a originales y cierre. |
| `native-linux/src/{timing_hooks,physics_hooks,present_timing_csv}.c`; historial privado de cadencia | Distinguir presentaciones y pausas respecto a integración activa. Documentar costes de observación. Las cifras antiguas no son umbrales para todos los equipos. |
| `native-linux/src/controller_actions.c`, `vendor/xboxrecomp/src/input/input_host.c`; fixtures privados | Reutilizar los contratos de acciones y pad virtual en un proceso de prueba aislado. Los mandos físicos, los glifos visibles y la sesión de juego requieren comprobación del usuario. |
| `topspin_menu_input_actions_test` y `topspin_menu_input_sdl_test` | Compilar ambos targets de CMake en el mismo árbol que Menu. Ejecutar primero el contrato del adaptador y después el de SDL3. Repetir el primero con `TOPSPIN_MENU_NATIVE_ACTIONS=0` y argumento `legacy` para comprobar la ruta de diagnóstico. Examinar las tres llamadas al adaptador en el binario de Menu. Registrar por separado el recorrido visible que hace el usuario. |

Por cada revisión registrar aquí o en [PROGRESS](PROGRESS.md) los casos pasados, fallidos, parciales, omitidos y sin ejecutar. Al publicar, verificar identidad de autor y committer, conservar licencias y comprobar que la release es normal según las instrucciones del proyecto.

## Recorrido manual de referencia para v0.1.4

Repetir en Linux y Windows desde la versión pública v0.1.4. Anotar el último paso que funcionó, el destino al volver y cualquier pérdida de ventana, imagen, sonido o mando. La v0.1.4 sirve como referencia de juego para comparar los cambios de esta revisión. [Versión pública](https://github.com/djultra64/Max-Spin/releases/tag/v0.1.4)

1. Arrancar y llegar al menú principal. Si hay introducción, comprobar que se pueda saltar.
2. Entrar en Exhibición, sacar, pausar y reanudar. Terminar un partido y volver al menú desde el resultado.
3. Entrar en Entrenamiento, iniciar una prueba y volver al menú.
4. Entrar en Carrera. Abrir el Creador y la Tienda si aparecen en el perfil disponible, y comprobar el regreso que ofrece cada pantalla.
5. Abrir Online, registrar el mensaje del servicio si aparece y volver al menú. Salir desde el menú y abrir otra vez.
