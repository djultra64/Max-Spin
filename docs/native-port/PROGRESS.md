# Estado de la conversión nativa

## 2027-01-01 · Correcciones locales posteriores a 0.4.0

El selector de Exhibición admite dos y cuatro puestos en ambas categorías.
En dobles, el equipo izquierdo agrupa los puestos 1 y 2. El derecho agrupa
3 y 4. Cada equipo conserva el foco y las estrellas del jugador activo.
Las 16 tenistas originales tienen sus propios nombres, banderas y valores.
Los paquetes aditivos v2 siguen ampliando la lista masculina. Se mantienen
la importación, Carrera y la selección aleatoria. Al entrar en el duelo
se conserva la última lista mientras se inicializan los mandos. Una ventana
modal interrumpe la superposición y no se reutilizan punteros de la escena
anterior.

El instalador y RecompLauncher preparan las combinaciones Vulkan conocidas
con la copia verificada del usuario. La caché conserva las combinaciones
adicionales aprendidas por el equipo. Si falla la preparación se utiliza
la compilación en ejecución.

## 2027-01-01 · Candidata 0.4.0 de Exhibición y paquetes v2

El menú de individuales masculinos y los bordes de Exhibición pasan del
lanzador de pruebas al inicio normal. El lector común usa la fuente y los
iconos de la instalación. Restaurar el catálogo reutiliza los datos locales
cuando coinciden las huellas de los mods, las fuentes y el lector.

La sesión de Windows pasó del menú a un punto de Nadal contra Agassi.
Se mantuvo la validación de la plantilla durante la transición. La comprobación
de glibc detectó una compilación con requisitos superiores al perfil de Linux.

Se conservan los rostros y sus ajustes de UV al montar las piezas del creador.
Las correcciones de las mallas usan referencias locales del disco y la misma
ruta de validación en los dos sistemas.

## 2027-01-01 · Tenistas y presentación de la pista, prueba 06

En Linux se comprobó el selector A con los ocho paquetes Tour 06 extraídos
de un ZIP en una copia privada. La presentación de pista lleva la barra gris
hasta el borde. Los modelos, paquetes, fotos y capturas permanecen fuera del
repositorio público. La herramienta de empaquetado usa el validador común.

## 2027-01-01 · Selector A de Exhibición, prueba 05

Se integró la opción A aprobada en la copia privada de Linux para individuales
masculinos de Exhibición. Dos listas circulares muestran nombres y banderas.
Custom, Career y Random se desplazan dentro de cada lista. La tabla del centro
compara los cuatro golpes de los dos tenistas. Se conservan las correcciones de
bordes de Menús 04 y las copias anteriores.

## 2027-01-01 · Bordes de los menús de Exhibición, prueba 04

La prueba privada Menús 04 corrige los bordes del recorrido de Exhibición.
La geometría conserva las texturas y el movimiento de los títulos originales.
El selector jugable sigue en la versión B. Las tres alternativas de composición
y las nuevas tablas de habilidades están en revisión visual fuera del juego.

## 2027-01-01 · Selección de tenistas B, prueba local de Linux

Prueba local de Linux en ROG Ally X. Hay 16 tenistas originales, ocho adicionales
y 12 poses por modelo. Izquierda y derecha desplazan la fila circular. Arriba
cambia el retrato grande y abajo la portadilla. Las elecciones de pose se
mantienen al navegar por la escena y se reinician al abrir otra selección. Custom
salta al grupo importado. Career y Random conservan la ruta del menú. Se verificó
la carga de Federer y Djokovic en Game.

## 2027-01-01 · Control de presentación y precarga local, revisión 10

El partido de prueba de Linux utiliza el reloj de PC, señales ordenadas,
dos cuadros en vuelo y copias de geometría para el camino medido. La compilación
comprueba 60 funciones de Game USA. Se han incorporado los productores de
cierre y presentación de cuadro, avisos, constantes y formatos de vértice.

En la copia privada de Linux, `Jugar-Vulkan --prepare-only` verifica y prepara
517 programas de vértices antes de entrar al menú. Se restauran 38 módulos de
fragmentos y un índice de 91 combinaciones conocidas si faltan o se dañan.
La GPU crea estas combinaciones al inicializar Vulkan. Pueden aparecer otras
combinaciones en escenas nuevas. La última versión también pide al sistema
que adelante lecturas de tres archivos comunes antes del menú.

En la Ally el p95 de juego activo fue de 17,00 ms y la entrada llegó a 86,23 ms
sin compilación en ese cuadro. La HTPC se probó antes de las siete conversiones
finales y de adelantar las lecturas. La mejora en tiempo de entrada sigue sin
demostrarse. Persisten métodos de dispositivo, saltos indirectos y datos de
programas originales. El selector circular es una propuesta separada a la
espera de aprobación. Se aplaza la nueva validación de Windows hasta el final.
No hay publicación de esta revisión.

## 2027-01-01 · Entrada al partido y lotes directos, revisión 9

El prototipo Vulkan de Game USA ejecuta lotes de comandos desde memoria
de PC. La reanudación tras un aviso vuelve a validar y copiar el tramo
pendiente. La carga de escena incorpora un bucle nativo de descompresión
y las texturas pequeñas pueden compartir memoria de la GPU.

En la última sesión aislada de Windows, el pico de entrada fue de 67,84 ms
frente a 116,26 ms en la revisión 8. El primer corte de reacción midió
32,64 ms. Hubo 20 intervalos tardíos antes de jugar. Persisten la dependencia
de GET/PUT, las llamadas indirectas y los avisos del dispositivo.
Linux y Windows pasaron las pruebas de GPU. Falta medir una partida en Linux
y una repetición completa. Las copias de esta revisión son locales.

## 2027-01-01 · Animación y sincronización del partido, revisión 8

El prototipo Vulkan de Game USA descomprime y mezcla rotaciones en lotes
y construye las dos paletas de matrices de los jugadores en código de PC.
El perfil de la transición señaló estas rutinas en el hilo productor.
La espera, la notificación y la cancelación de las señales de Game se
registran en memoria del motor incluso después de publicar el identificador.

En una pasada aislada de Windows el primer intervalo de reacción pasó de
56,47 a 33,51 ms entre encolados. La espera de datos del productor pasó de
41,54 a 3,17 ms. Queda un pico de 116,26 ms en la fase inicial sin clasificar.
La precarga de 91 combinaciones se comprobó en NVIDIA, Intel y AMD.
Siguen activos el transporte mixto y partes del dispositivo compatible.
Las pruebas de Linux cubren el motor y la GPU. Falta medir allí el partido.

## 2027-01-01 · Geometría y entrega de escenas, revisión 7

En el prototipo de partido Vulkan, los productores de Game depositan
índices, cámaras, paletas, matrices, disposiciones de atributos, materiales,
programas sin identificar y vistas lineales en memoria del motor. El flujo
mixto transporta una clave de 64 bits por envío, precedida de una cabecera.
Los dibujos indexados pueden incluir una copia propia del tramo de vértices
entre el índice menor y el mayor. Los tres casos de animación ponderada
mantienen la imagen tras borrar los vértices e índices de origen.

El reloj registra por separado la espera de nuevos datos, la demora tras
su publicación y las operaciones de archivo entre peticiones. Un cambio de
plano que ya perdió su plazo puede aprovechar el último pulso real bajo
las condiciones que documenta el inventario. No se ha eliminado la espera
del productor en todas las transiciones. Prueba local, sin publicación.

## 2027-01-01 · Destinos de renderizado y preparación de Vulkan, revisión 6

Game USA entrega seis grupos nuevos de comandos de escena. Las imágenes
de color y profundidad, los recortes y los borrados pasan por descriptores
de PC. Las vistas distinguen muestreo normalizado, coordenadas en píxeles,
lectura de sombras y copia de profundidad con stencil. Se conserva la
resolución de cada asignación antes de utilizarla.

El dispositivo de partido aprende los estados de Vulkan que necesita. Los
guarda en `Cache/Shaders/match-pipelines.bin` y reconstruye los pipelines
antes de dibujar el primer fotograma de la siguiente sesión. Las dos copias
privadas de prueba incluyen el índice aprendido en una exhibición. Un
usuario sin índice comienza con compilación bajo demanda. Una pista o un
material nuevos aún pueden producir compilaciones en medio de un partido.

Se mantienen la resolución de 720p y SSAA 2×2 de la revisión 5. El modo de
referencia y las instalaciones anteriores no se modifican.

## 2027-01-01 · Materiales, mallas y shaders de Game, revisión 5

Game puede entregar a Vulkan bloques de vértices, rangos, límites de
primitiva, materiales completos, capas y samplers directamente desde sus
productores. Los programas reconocidos se enlazan por identificador a la
biblioteca privada de la instalación. El compilador de fragmentos y la
configuración de mezcla, profundidad y stencil usan descripciones de PC.
Se sigue respetando el orden de los dibujos transparentes y de las copias.

Las copias de prueba 5 usan `resolution_height=720`, `aa=ssaa2x2` y ventana
de 1280×720. La configuración de otras instalaciones se conserva. Comprobar
`effective` en `[RENDER-CONFIG]` y `output=half` en `[RASTER]`. El contador
`[CUTOUT-AA]` incluye ahora el primer intervalo con dibujos aptos, el primero
con el filtro aplicado y los cambios hasta el cierre. `applied` cuenta los
dibujos que consiguieron crear y usar el pipeline adicional.

Es una prueba local de partido. Ver las dependencias restantes en AUDIT.md.

## 2027-01-01 · Tenistas y vértices, revisión 4

La ruta experimental de Game incorpora matrices de articulaciones, jerarquía,
pose de referencia y remapeo por malla. Se procesan las declaraciones de
vértices, las subidas directas de programas y las copias de programas en
caché que contienen exclusivamente código. La reserva admite hasta 16346
índices de 16 bits si la cola tiene capacidad. Las paletas de hasta 64
entradas se validan y entregan como una unidad.

`[PC-RIG]` identifica la jerarquía, el remapeo y el paso de pose completa
cuando se ejecutan. `[PC-SCENE]` identifica la presentación de las paletas
y las operaciones de dibujo. La prueba de partido y la comparación de
tiempos de pantalla siguen a cargo del usuario. No se ha publicado una versión.

El modo de referencia se selecciona con `MAXSPIN_VK_MATCH=0`.
`MAXSPIN_NATIVE_SCENE=0` desactiva los interceptores de escena y mantiene
el compilador de vértices actualizado en el modo Vulkan experimental.

La revisión 4 prepara también los programas de vértices con el compilador
de partido. Se verificó su reutilización en los dos sistemas. Esto evita
compilar esos programas en su primer dibujo. La creación de pipelines de
Vulkan y la selección de materiales pueden seguir consumiendo tiempo.

## 2027-01-01 · Escena de Game, revisión 3

Con `MAXSPIN_VK_MATCH=1` se activa la ruta de escena. El inicio se identifica
con `[PC-SCENE]`. Para comparar con el lector de la revisión 2, mantener ese
modo y definir `MAXSPIN_NATIVE_SCENE=0`. El modo de referencia sigue disponible.
La protección de temporización se aplica por igual a los dos lectores.

Los contadores de escena distinguen dibujos directos, dibujos con malla,
cámara o textura identificadas, matrices de hueso, filas totales y dibujos
que siguen el recorrido previo. Se muestrean en el registro. Una textura
vinculada puede estar inactiva en el material final. Falta medir la cobertura
en un partido del usuario y repetir la toma que perdió imágenes en la revisión 2.

## 2027-01-01 · Comandos y shaders propios, revisión 2

`vulkan-gameplay-prototype` revisión 2. En el modo opcional,
`[MATCH-FIFO] Game command reader enabled` identifica el lector y
`[MATCH-VK] Game renderer enabled` identifica Vulkan 1.3. Los contadores
`vs` y `ps` registran fuentes generadas de vértices y fragmentos dinámicos.
`rejected` registra fallos de generación de fuente. Los fallos de compilación
o de creación del pipeline se comprueban también en el registro de Vulkan.
Los contadores pueden repetir un programa y no miden el número de objetos.

La referencia se conserva por separado. Ambos modos consumen datos de Game
en el formato que produce hoy. La prueba sigue siendo local y sin publicación.
Véanse las pruebas y la cobertura por plataforma en [Validación](VALIDATION.md).

## 2027-01-01 · Prototipo local de Vulkan para el partido

`vulkan-gameplay-prototype` revisión 1, sin publicación. Activar con
`MAXSPIN_VK_MATCH=1` antes de iniciar Max Spin. Quitar la variable para
repetir la prueba de referencia. El menú conserva su renderizador.
En `Logs/MaxSpin.log`, buscar `[MATCH-VK] Game renderer enabled` al entrar
en Exhibición. Los contadores se acumulan en el proceso Game y pueden
solaparse. `replay` cuenta dibujos etiquetados durante la repetición e
`intermediate` los de imágenes intermedias.

En Windows se realizaron dos pruebas breves autorizadas en una instalación
aislada. Se comprobó el paso del menú a Exhibición, el saque, un intercambio,
la pausa, la reacción, la repetición y la vuelta al juego. En Linux se probó
el renderizador en una GPU física sin ventana. Véase [Validación](VALIDATION.md).

**0.3.0 · Alcance.** Cinco sesiones de juego automáticas por sistema
cubrieron Exhibición, repeticiones, el Creador de jugadores, Salon, el guardado con
recarga tras reiniciar y la entrada al mapa de Carrera. En Linux se usó una
Radeon RX 9070 XT y en Windows una GeForce RTX 2060 de 6 GB. La cuarta incluyó el
sonido y el registro. Después se corrigieron los torneos de Carrera, probados en
Linux, y el cambio de modo en Windows, probado allí.
[Resultados y lo que queda por comprobar](VALIDATION.md#versión-030).

**0.3.0 · Memoria del Creador de jugadores (#5).** El montón del juego
duplica cada reserva de direcciones, de 1 a 16 MiB, y el runtime la
descontaba como memoria real. Tras generar unas diez muestras de ADN, la
reserva de 16 MiB dejaba menos de 2 MiB libres. La petición de 3 MiB al salir
de esa pantalla fallaba y el proceso terminaba con el código 126. Los
registros del informe muestran el fallo con 21 generaciones y una sesión sana
con una sola. Ahora se rechaza una reserva pura de más de 1 MiB que dejaría
menos de 8 MiB libres, salvo que quepa en un bloque liberado. El juego
reintenta con la mitad y continúa. No era específico de Steam Deck.

**0.3.0 · Pelo y gorros en Salon.** Al cambiar de peinado, el jugador quedaba
calvo o con el pelo y los gorros en negro plano. El defecto ya estaba en 0.2.x. El
título carga las texturas de cada estilo y las duplica con `CopyRects`, que usa las
clases 2D de la GPU (NV062 y NV09F). El ejecutor de comandos no realizaba esas
copias y las texturas nuevas quedaban a cero. Ahora las hace en el orden de los
comandos y solo dentro de la memoria contigua. Una copia cuyo origen se dibujó en
la GPU se sigue omitiendo, como antes. `RECOMP_PB_BLIT_TRACE=1` las enumera. La
misma rutina existe en los demás modos.

**0.3.0 · Torneos de Carrera.** Abrir un torneo cerraba el juego, también en 0.2.2,
por dos defectos seguidos. La rutina `0003C950` quedaba cortada en su propio final y
su salida saltaba a código sin traducir. Ese tipo de destino recibe ahora una entrada
propia en los nueve programas. Después, `ObOpenObjectByName` decía haber abierto un
evento sin entregar ninguno, y Carrera fallaba al usarlo. Ahora los eventos con
nombre son compartidos y un nombre que no existe falla. En Linux, además, una espera
conserva su objeto hasta que termina: el hilo que prepara el cuadro cierra su propio
identificador, y al retirarse en ese momento el hilo principal podía quedar esperando
sobre memoria ya liberada. Ese último defecto se encontró leyendo el código y tiene
su prueba, pero no se vio en juego. En Linux se jugaron un cuarto de final completo
en Lisboa, una lección con un entrenador y un partido de un patrocinador, y la partida
continuó tras reiniciar. El resto de Carrera no se ha jugado, y en Windows no se ha
abierto todavía ningún torneo.

**0.3.0 · Cambio de modo en Windows.** Cada modo dibuja en una vista propia que
Windows destruye con su proceso. Debajo, la ventana del lanzador no pintaba nada: se
veía blanca y, a pantalla completa, dejaba ver el escritorio. El lanzador conserva
ahora la última imagen en una ventana y pinta negro a pantalla completa, y la vista
del modo siguiente aparece cuando ya tiene su primera imagen. `[WINDOW] between modes`
indica cuál de los dos. El cambio sigue durando algo más de un segundo, porque cada
modo es un proceso nuevo.

**0.3.0 · Memoria de superficies del Creador.** Cada jugador nuevo añade superficies
de dibujo a una caché hasta llenar su presupuesto, 1486 MiB en la RTX 2060. Entonces
se recuperan las que el título ya liberó. No se vio ningún defecto en la imagen al
alcanzar ese límite y la memoria del juego no crece.

**0.3.0 · Interpolación en el menú y el lanzador.** La [revisión 7 de
preferencias gráficas](VALIDATION.md#preferencias-gráficas-revisión-7)
ofrece Adaptive, Pan only y Off en Windows y Linux. Los perfiles nuevos
creados por el instalador guardan `on`. Los ya existentes mantienen la
opción guardada o `pan` si falta la clave. Se aplica al reiniciar Max Spin.

**0.3.0 · Repeticiones y escenas entre puntos.** El juego en vivo pide
60 imágenes por segundo y las repeticiones y escenas conservan 30 pasos
por segundo. Con `interpolation=pan`, el PC añade imágenes intermedias al
recorrido de cámara anterior al partido. La opción experimental `on` extiende
ese trabajo a la entrada de los jugadores, las escenas y las repeticiones.
El ajuste `cinematic_fps` solo cambia el motivo de `[SCENE-RATE]` en un partido.
La introducción a 60 sigue siendo un diagnóstico que requiere
`TOPSPIN_SCENE_RATE_INTRO=1` y el ajuste de 60.

Cuando la pantalla avisa de un retraso aislado, el planificador da seis pasos
a la cola para vaciarse. Un segundo aviso de una imagen ya en cola conserva
esa pausa. Una espera causada por la propia interpolación sigue deteniendo
los intentos en la escena. Cada repetición vuelve a calcular el margen de
entrega y cede el refresco al primer fotograma jugable si lo comparten.

Si solo hubo retrasos medidos en la pantalla, [cambiar de monitor](VALIDATION.md#cadencia-revisión-43)
permite un reintento por secuencia tras seis originales confirmados a
tiempo. El siguiente retraso vuelve a detenerla. [Salir del monitor que
confirmó el reintento](VALIDATION.md#cadencia-revisión-45) también lo
cancela. Los cortes y las reglas de retención de repeticiones siguen vigentes.

En el [paneo inicial](VALIDATION.md#cadencia-revisión-30), un retraso de
carga anterior a todo intento deja pasar dos originales puntuales antes
de volver a evaluar el presupuesto. Tras el primer intento se conserva
la pausa habitual de seis. El reloj de simulación permanece igual.

Una pantalla activa de 30 o 50 Hz [recibe los originales](VALIDATION.md#cadencia-revisión-31).
Al volver a 59,94 Hz o más, Adaptive puede volver a trabajar. Si una
repetición ya perdió su reserva, espera al siguiente corte para recuperarla.
La preferencia guardada se conserva al mover la ventana.

La búsqueda de [mallas de dos pasos consecutivos](VALIDATION.md#cadencia-revisión-32)
ya no reescribe el historial. Solo se revisan los jugadores inmóviles si
alguno perdió una pieza y se omite el repaso de sombras compartidas cuando
todas las vistas dibujadas se mueven. Dos materiales pueden compartir
la validación de cámara o luz si coinciden sus matrices en ambos pasos.

La [cámara del velocímetro](VALIDATION.md#cadencia-revisión-38) usa la
misma comprobación de avance que el final de partido. Tras una celebración,
la primera toma válida de la copa puede servir de referencia sin mezclar
las dos cámaras.

Una [espera de Vulkan](VALIDATION.md#cadencia-revisión-37) que termina
con un error de dispositivo interrumpe la recuperación de superficies.
El relevo de ventana conserva la última imagen aceptada si el trabajo
acabó y la fuente sigue disponible.

Un [original rechazado](VALIDATION.md#cadencia-revisión-36) corta la
pareja de interpolación. La escena se recupera con dos originales válidos.
Si se perdió la retención de una repetición, el siguiente corte permite
volver a iniciarla. El cierre espera la publicación del recuento final.

En [repeticiones con recuadros](VALIDATION.md#cadencia-revisión-35),
la vista principal debe tener una cámara confirmada. Un recuadro pequeño
puede quedarse en el paso actual durante su corte si no comparte sombras
con una vista que sigue en movimiento.

El [filtro de cámara](VALIDATION.md#cadencia-revisión-40) decide por
mayoría estricta de los puntos delante de la cámara. Solo ordena las
muestras para informar de la distancia exacta. Un divisor de perspectiva
o un desplazamiento no finitos invalidan el cálculo de esa vista.

Antes de enviar una [imagen adicional](VALIDATION.md#cadencia-revisión-34),
Vulkan comprueba que aún quepa al obtener la cola. Una espera incompleta
no reduce el coste previsto. La búsqueda de copias de superficies usa
el identificador completo de la imagen en una tabla de la grabación actual.
La [identificación de los destinos](VALIDATION.md#cadencia-revisión-44)
se hace una vez por pase y por intento, incluidas las copias que muestran
lo dibujado sobre la propia superficie.
La [asignación de superficies del público](VALIDATION.md#cadencia-revisión-46)
reutiliza la primera libre con las mismas dimensiones, formato y componentes.
La imagen de profundidad compartida se solicita una vez.

Las [lecturas de diagnóstico](VALIDATION.md#cadencia-revisión-47)
de la misma imagen final comparten la transferencia hasta que cambia
la presentación o se usa de nuevo el búfer. Un identificador anterior
caduca también al presentar una intermedia.

En los [finales de partido](VALIDATION.md#cadencia-revisión-33) de Game
USA, el movimiento de cada toma puede interpolarse hasta que se congela.
El primer paso de una toma nueva sirve de referencia para la siguiente
imagen. Una pausa, una cortinilla o un contador repetido descartan la pareja.

Al [regresar de una repetición](VALIDATION.md#cadencia-revisión-39), la
primera imagen conserva la repetición de lienzo prevista. En una pantalla
fija próxima a 60 Hz, los originales siguientes pueden empezar a dibujarse
en la GPU durante la espera que ya hace Game. Se mantienen el turno de la
ventana, los controles y el reloj de la partida. El efecto sobre la
cadencia visible en partidos sigue pendiente de medición.

En repeticiones, si el original termina con margen y se descarta la imagen
adicional por su coste previsto, la pausa posterior dura como máximo dos
pasos. Los plazos vencidos mantienen la pausa progresiva. Al cambiar de
pantalla se descartan los tiempos anteriores y cualquier imagen extra
preparada para esa pantalla. Al volver al juego o abrir la pausa se comprueba
cuánto tiempo queda para el siguiente original. Las
[comprobaciones de CPU de la revisión 13](VALIDATION.md#cadencia-revisión-13)
cubren estas decisiones en ambos sistemas.

La [revisión 14](VALIDATION.md#cadencia-revisión-14) comprueba la identidad
de cada paso completo antes de usarlo como referencia. Una imagen repetida
mantiene su turno en la repetición y corta el historial. En dobles, la
historia admite hasta 2560 cambios de constantes por imagen. Las vistas
detenidas comprueban las sombras por jugador. La caché de matrices distingue
la transformación adicional de la raqueta.
La [revisión 29](VALIDATION.md#cadencia-revisión-29) reduce a 1680 bytes
la copia de una pose sin grabación y evita copiar las filas que se
recalculan en las mallas con huesos.

En la [revisión 15](VALIDATION.md#cadencia-revisión-15) el planificador
puede interrumpir la búsqueda de poses para dejar paso al original. El
registro de pasos ya no vuelve a buscar la cámara ni a validar superficies
solo para explicar por qué se omitió una imagen.

La [revisión 16](VALIDATION.md#cadencia-revisión-16) solicita la cuarta
imagen de ventana al abrir el partido si se permiten las repeticiones
interpoladas. Vulkan comprueba el plazo y la pantalla durante la preparación
del dibujo. Con una ventana FIFO se omite la grabación adicional.

La [revisión 17](VALIDATION.md#cadencia-revisión-17) alinea la proyección
de la raqueta con la de la mano cuando ambas referencias están confirmadas.
Si no lo están, mantiene el promedio de las proyecciones originales. Si la
sombra de la raqueta requiere una referencia de luz que falta o es ambigua,
el jugador y sus objetos conservan la pose del segundo paso.

La [revisión 18](VALIDATION.md#cadencia-revisión-18) permite preparar las
superficies que faltan sin volver a analizar todos los dibujos del mismo
original. El primer paso de una secuencia nueva vuelve a capturar poses
aunque en la anterior se haya suspendido la interpolación hasta el final.

La [revisión 19](VALIDATION.md#cadencia-revisión-19) sitúa la pelota de
una repetición entre sus dos posiciones y la proyecta con la cámara de
ese instante. Conserva el giro y la escala de la imagen nueva para evitar
que la pelota se aplane. La cobertura por vista sigue pendiente de medir.
La [revisión 20](VALIDATION.md#cadencia-revisión-20) lee la cámara elegida
por el título y elimina la inversión de la matriz de cada extremo.
En la [revisión 21](VALIDATION.md#cadencia-revisión-21), si la imagen
nueva incluye una sombra de pelota identificada, ambas partes solo se
mueven juntas. El plano de la pista debe ser el mismo en ambos pasos.

La [revisión 22](VALIDATION.md#cadencia-revisión-22) amplía los dos modos
de interpolación de cámara a la entrada de Training. Separa la carga y
la espera de entrada. Al salir de cada imagen deja de grabar hasta que
otra marca confirme el inicio de la cancha. No cambia la lección.
En la [carga inicial](VALIDATION.md#cadencia-revisión-41), dos originales
puntuales seguidos permiten volver a intentar la interpolación si aún
no se intentó en esa toma y el reloj sigue estable.

La [revisión 23](VALIDATION.md#cadencia-revisión-23) mantiene juntas las
diez copias de la estela normal de una repetición, la pelota y su sombra.
Comprueba el orden temporal de las posiciones y evalúa cada copia sobre
la trayectoria registrada. El orden de dibujo permanece intacto.
La [revisión 28](VALIDATION.md#cadencia-revisión-28) distingue la sombra
del saque que usa el modelo de la estela. Sigue cada fuente de luz al
cambiar el orden de las proyecciones en una repetición.

La [revisión 24](VALIDATION.md#cadencia-revisión-24) permite a Adaptive
añadir imágenes durante la victoria o derrota en Training. Cada plano
necesita dos pasos consecutivos, con los mismos tenistas y luces. Una
pausa, otra vista o la pose fija cierran la secuencia. La lección activa
conserva su ritmo y los avisos se dibujan con sus datos originales.

La [revisión 13 del envío de comandos](VALIDATION.md#envío-de-comandos-revisión-13)
elimina la copia completa de cada orden de Vulkan al preparar la imagen
intermedia. Se conserva la lista del original para poder mostrarlo también
si cambia la pantalla o se agota el tiempo.

La [revisión 25](VALIDATION.md#cadencia-revisión-25) mantiene la longitud
de la raqueta al girar cuando sus proyecciones coinciden con un solo
modelo rígido. En una repetición adelantada, permite aprovechar el tiempo
anterior a la entrega que ya está cubierto por el margen posterior.
La espera del original conserva su turno. La [revisión 26](VALIDATION.md#cadencia-revisión-26)
excluye las entregas rechazadas y las medidas de otra pantalla. Comprueba
también el margen que queda al despertar. La [revisión 27](VALIDATION.md#cadencia-revisión-27)
pausa los intentos al confirmarse que una intermedia sustituyó a su original.
La falta de información de pantalla por sí sola deja intacto el presupuesto.

**0.3.0 · Jugadores en los cambios de cámara.** En algunos cortes el título
oculta o mueve a los jugadores una o dos imágenes antes de mover la cámara. El
presentador repite la imagen anterior en las escenas entre puntos y al terminar
una escena o repetición. En una repetición que llega a su fin deja fuera las dos
últimas imágenes, y siempre la primera del juego en vivo. No deja fuera más de
tres imágenes en vivo ni retrasa el juego o la entrada. En juego no faltó ningún
jugador en los 117 finales revisados imagen a imagen, 74 en Linux y 43 en Windows.
Tras una repetición completa, su última vista permanece unos 0,1 s. Una escena
puede mostrar aún, rara vez, una imagen del plano siguiente justo antes del juego.
`TOPSPIN_SCENE_HOLD=0` lo desactiva y `[SCENE-HOLD]` lo cuenta.

**0.3.0 · Imagen.** SSAA 2×2 se admite en las seis resoluciones, hasta un
lienzo de 7680 × 4320 con su propio presupuesto de memoria, y la reducción usa
un filtro de área. Las figuras del público se dibujan con la densidad del
lienzo, hasta 6×. En los partidos y con SSAA, los recortes de plantas, asientos
y vallas mezclan su transparencia y, donde la textura se amplía, siguen la
dirección del borde. El pelo de los jugadores, Training y Online quedan como
estaban. Los bordes de los asientos y algunas flores conservan los escalones
pintados en la textura. El nuevo contorno solo se aprecia en plantas vistas muy de
cerca. A distancia normal o con salida de 1080p no hay cambio visible.

Si falla el filtro de área, las [dos rutas intermedias](VALIDATION.md#cadencia-revisión-42)
usan la misma copia lineal que el original. La preparación de un nuevo
tamaño sigue correspondiendo a la presentación del original.

**0.3.0 · Mapa de Carrera y ventanas de repetición.** Se corrigió la proyección
del mapa a 16:9, la lámina negra de entrada cubre toda la pantalla y el título
de la región recupera su ancho. La página de ayuda del mapa sigue clara y con
los avisos superpuestos, igual que en el original. Las ventanas de repetición
ya no pasan a la mitad de su tamaño al tocar el borde del lienzo.

**0.3.0 · Parada permanente de la imagen.** El ejecutor de comandos publicaba
tarde su posición de lectura y el título podía dormirse esperando un aviso que
ya había pasado. El defecto existía desde la primera versión nativa. Se observó
una vez, en el menú principal. Ahora la posición avanza con la lectura y las
escrituras compartidas están ordenadas. Una prueba del modelo de orden pasa y no
hubo paradas en 59 pasos por el menú principal, 28 en Linux y 31 en Windows. El
fallo es demasiado raro para que eso demuestre su ausencia.

**0.3.0 · Rendimiento.** Se evita repetir trabajo de texturas y materiales. Las
cifras en vivo son de la quinta sesión, antes de los cambios en los torneos de Carrera
y en la ventana de Windows. En Windows (RTX 2060 de 6 GB, Ryzen 5 5600X, salida de
1920 × 1080 y lienzo de 3840 × 2160) llegó tarde el 0,12 % de 9030 imágenes en vivo,
con un p99 de 17,00 ms. En Linux (RX 9070 XT, salida de 3840 × 2160 sin pantalla real
y lienzo de 7680 × 4320) fue el 0,07 % de 4425. La primera escena de una sesión
se detuvo una vez, 0,52 s en Windows y 0,44 s en Linux, mientras se compilaban
sombreadores. `RECOMP_FRAMES_IN_FLIGHT=2` prepara un fotograma mientras la GPU
termina el anterior. Es opcional y está menos probado: dio un ritmo algo más
regular en los dos sistemas, pero no se midió el retardo de la entrada. Con una
salida virtual de 120 Hz en Linux, el juego sigue a 60. En un partido,
`[FRAME-SUMMARY]` separa `live`, `reaction` (escenas entre puntos) y `replay`. Los
demás modos escriben `unknown`.

**0.3.0 · Registro, sonido y opciones en Windows.** El entorno de C escribía el
registro carácter a carácter desde los hilos del juego. Ahora cada línea sale
entera hacia el lanzador, que la copia a `MaxSpin.log` en un hilo propio. El
lanzador sobrevive a cada parte del juego, así que conserva lo que esta escribió
antes de terminar. Al terminar desde fuera el proceso del juego no se perdió ningún
byte. XAudio2 usa un hilo de mezcla en lugar de 32. En ambos sistemas, las opciones
de vídeo y la traza del APU se consultan una sola vez. El sonido se comprobó con
medidores de nivel y grabaciones, sin huecos ni bloques perdidos. Falta que una
persona lo escuche.

**0.3.0 · Idioma y controles.** `language` en `graphics.ini` elige inglés,
francés o alemán, los tres idiomas del disco USA. La consulta del idioma
devolvía siempre inglés. `Settings/controls.ini` se lee de forma nativa en
ambas plataformas para teclas, vibración y zonas muertas. Las variables
`TOPSPIN_KEY_*` y `TOPSPIN_BIND_*` conservan la prioridad.

**0.3.0 · Arranque e instalación.** Big Picture aplica la pantalla completa en
la primera partida, porque el lanzador no comunica ese modo durante la
preparación. En Linux, una segunda copia sobre las mismas partidas se
rechaza y los fallos de arranque se muestran. Los dos supervisores registran
el código de salida de cada modo.

**0.2.2 · Imagen completa de Redump.** Las nueve identidades admitidas
procedían de un XISO recortado con `extract-xiso`, que cambia un byte de la
comprobación del medio en cada ejecutable. El disco intacto se rechazaba. El
instalador reconoce ahora ese único byte y sirve la forma admitida a su copia,
de modo que los binarios y los recursos no cambian. `dashupdate.xbe`,
`downloader.xbe` y `update.xbe` conservan su byte original. Por eso, en modo
gestionado, importar el disco completo y después el XISO guarda dos copias.

**0.2.1 · Guardado tras pasar por Salon.** Al previsualizar o comprar un
peinado quedan propiedades que solo toman prestada una textura ya liberada.
El original no las exporta, pero la comprobación previa rechazaba todo el
guardado. Ahora se excluyen del inventario verificado. El punto real de
exportación sigue autenticando cada textura y rechaza cualquiera sin
procedencia. Una textura propia que falle sigue deteniendo el guardado.

**0.2.1 · Regenerar al jugador.** El modelo anterior y el nuevo conviven
mientras se cargan. El registro de superficies admitía 128 y al llenarse
invalidaba el seguimiento de toda la sesión. Con doce regeneraciones se
midió un máximo de 174 y un retorno a unas 90. El límite pasa a 1024.

**0.2.0 · Alcance intermedio.** El estado de guardado del Creador se
adapta durante la preparación a partir del texto inglés, francés o alemán
de la copia local. Los recursos de la interfaz se regeneran después de
actualizar. Los programas de vértices independientes reciben sus atributos
por columnas, con los índices y la precisión de la entrada original.
Se mantuvo el ritmo original de las repeticiones, que 0.3.0 también conserva.

**0.2.0 · Golpes fuertes.** El saque de riesgo mostraba rectángulos
morados al presentar como color la textura que describe la distorsión.
El sombreador vuelve a muestrear la pista en las coordenadas desplazadas.
Se conservan el brillo al contacto y los colores definidos para cada golpe.

**R26 · Recarga de Carrera y transiciones.** La recarga real de un
perfil recién creado en Windows ya conserva su archivo de jugador. La
comprobación de los turnos entre hilos respeta una fracción de 1 ms en
la ruta ordinaria, con entrega inmediata para suspensión y prioridad.
La carga de un JPG panorámico ajusta el rectángulo al lienzo y las UV a
la zona válida de la textura. Los paquetes de estado de materiales de
una misma familia se envían juntos. El supervisor permite sesiones de
Wayland puro. [Mediciones, condiciones y límites](PC-2026-12.md).

**R25 · Segundo arranque.** La apertura de TDATA sin barra final ahora usa
Saves/TitleData en ambas plataformas. El arranque de Linux retira de la
vista generada exclusivamente el directorio TDATA vacío que podía dejar R24.
Los datos de vídeo y de Carrera se mantienen separados de esa reparación.

**R24 · Vulkan en hardware.** Se acepta una GPU integrada o discreta con
cola de gráficos y, cuando hay superficie, capacidad de presentación.
El lanzador y las pruebas ya pueden enviar geometría y texturas sin la
variable histórica de Direct3D. La inspección de los nueve módulos busca
el selector compartido y rechaza los caminos antiguos de dibujo.
Se eliminó la clasificación heredada que recorría vértices para adivinar
si un dibujo de 640 × 480 pertenecía a un HUD o a una película. Estaba
inactiva en este título. El menú y el vídeo conservan su ubicación
explícita. El empaquetador rechaza módulos con la rutina anterior.
Un fallo al iniciar el lienzo Vulkan devuelve el código 123. Tanto la
aplicación como el perfil de RecompLauncher indican que se revise el
controlador de la GPU. El 124 se reserva para fallos durante el dibujo.
La comprobación del vídeo, el ritmo en pantalla y los cambios de modo
jugables requiere una sesión del usuario en cada plataforma.

**R23 · Jugadores ya conectados.** El teclado compartido y el receptor
entran juntos por el puerto uno. El adaptador ahora deja que la primera
actualización anuncie los puertos disponibles. El menú ejecuta su propia
ruta de conexión y habilita cada jugador. En Windows el contrato de
arranque falló en nueve módulos y SDL antes del cambio. Después pasaron
las 31 pruebas de puertos, lectura y vibración ejecutadas en esa tanda.
Falta la prueba manual con la versión corregida en ambos sistemas.

En Linux se sincroniza la recepción de eventos X11 al adjuntar la ventana.
Las pruebas cubren ganar o perder el foco antes de la primera lectura.

En la RTX 2060 se compararon las cuatro vistas de textura con la ruta
individual para 2.156 paquetes y 46.896 palabras. Las 12 escrituras
repetidas conservan el camino individual. El resultado de cada píxel
muestreado coincide y el observador recibe todas las palabras originales.

**R22 · Mando en el inicio.** En la prueba del usuario con R19 Linux, SDL
asignó el receptor XInput al jugador 1 y se abrió su puerto, pero la
pantalla siguió en `PRESS_START`. El registro de esa versión no demuestra
que se recibiera Start. En Windows se reprodujeron por separado la pérdida
de un toque entre dos consultas y la falta de familia en un mando SDL de
tipo estándar. El mismo perfil virtual ahora entrega Start y A con la
disposición Xbox, incluso al pulsar y soltar durante una sola consulta.
Quedan pendientes el receptor físico y el paso al menú en ambos equipos.

**R22 · Solicitudes de presentación.** El hilo de dibujo retiene cada orden
hasta que el reloj de PC la consume o publica el trabajo pendiente. Una
prueba de Windows reprodujo la reanudación anticipada en R21 y comprobó
100 000 entregas ordenadas con el cambio. La solicitud común de la edición
USA ya se procesa en la cola de PC sin generar una interrupción de error.
Los demás avisos y el trabajo simultáneo mantienen el despacho completo.
Queda medir su uso en juego.

**R21 · Música.** Siete modos pueden iniciar el flujo de música directamente
desde la instalación. En Windows y Linux la prueba aislada del lector y la de
archivos validaron cinco bancos USA. Falta confirmar sonido y transiciones
en una sesión real. A04 sigue parcial.

**R20 · Materiales.** La compilación incluye nueve programas de fragmento
adicionales. La selección se comprueba contra las operaciones activas y
los tipos de textura realmente enlazados. En ambos sistemas coincidieron los 27
fotogramas de prueba y todas las comparaciones de estado. Las texturas
con clave de color y los cambios de tipo de vista mantuvieron la ruta
general. Falta medir la cobertura en una sesión real.

**R19 · Datos de dibujo.** Windows pasó la comparación de 8 192 paquetes
con Clang y GCC. Pasaron los seis formatos de datos, la lectura por
palabra, la observación de cada argumento y las versiones de programas
y constantes. La referencia de Vulkan conserva la imagen al dividir el
programa a mitad de una instrucción. Queda medir la mezcla real de lotes
en cada modo. Windows y Bazzite verificaron la geometría por lotes,
los enlaces de los nueve modos, el reenlace de los diez ejecutables y
la actualización de los paquetes R19 sin volver a introducir la ISO.

**R18 · Resolución y recursos en vuelo.** La selección de resolución
comprueba las superficies de doble ancho y la memoria de los cinco
pases observados antes de reservar el lienzo. En Windows pasaron 25
escenarios de dibujo y ventana, 15 de envío y retirada de recursos y
111 combinaciones de dimensiones, formato de profundidad y presupuesto.
En Bazzite pasaron los mismos 25 y 15 escenarios de Vulkan, y las pruebas
de tenistas y reloj con el SDK de Linux. Falta la comprobación en partida.

**R17 · Paquetes.** Windows y Bazzite verificaron los enlaces de los nueve
módulos, la reconstrucción de los diez binarios, los formatos privados
de distribución y la instalación desde el disco USA. Los dos sistemas
conservaron los datos de prueba al actualizar sin disco. En Bazzite
pasaron 110 592 comparaciones del productor de comandos. Se corrigió
el enlace de las pruebas de reloj y del contrato de archivos de tenistas
en Linux para la siguiente compilación.

**R17 · Envío de comandos de PC.** Se verificaron los 27 cuerpos de los
productores contra la copia USA. Los nueve módulos pasan 12 288 casos cada
uno con Clang y GCC en Windows, incluida la publicación de Partido con su
observador. La espera usa avisos del anfitrión con un límite solicitado de
1 ms. Pasaron las comprobaciones de entrega entre hilos y el retroceso de
la hora al demorar el hilo gráfico. El lector de comandos de GPU permanece.

La lectura de vídeo con la superficie de la ventana oculta conserva la
curva de color. En Windows pasan 95 comprobaciones sin ventana, 29 con
ventana y 9 con curva de color en la imagen presentada. La prueba
de Menú cubre 13 cambios de escena y la desactivación del registro. No
se ha identificado aún el aviso concreto descrito por el jugador.

**R15 · Paquetes de ambas plataformas.** En el PC Linux de pruebas se comprobaron desde
el tar y AppImage la ISO USA, el rechazo de Europa y 7z, la preparación
sin ISO, el menú v5 y 517 programas de vértices. Se verificó el reenlace
de diez binarios Linux y diez Windows. La sesión de cada paquete se
ejercitó con sustitutos de los módulos reales.

**R16 · Reloj de pantalla.** Los pulsos simples de PC evitan el envío
de una interrupción y una rutina aplazada. Se preserva el orden ante
trabajos simultáneos. En Windows, 98 304 combinaciones por módulo con
Clang y GCC dieron el mismo estado de pantalla que las rutinas aisladas.
En 30 procesos se recibieron las 720 notificaciones previstas. La
comprobación incluye la inicialización concurrente de la tabla de
eventos y del contador. El funcionamiento en juego está pendiente.

**R15 · Paquete de Windows.** La instalación y la preparación de la
ISO USA produjeron 517 programas de vértices y 89 recursos idénticos.
Superaron la comprobación el reenlace de los diez programas, los cuatro
grupos de relevos con procesos de prueba y la actualización sin disco.

**R14b · Paquetes de Linux.** El tar y el AppImage de Bazzite corrigieron
la ausencia de fuentes del módulo de ajustes. El reenlace de los diez
ejecutables con el runtime reconstruido pasó en una copia de prueba.
Actualizar la escena de menú conservó los archivos importados y los
ajustes y partidas sintéticos.

**R15 · Presentación y cargas.** El consumidor de las dos entradas de la
cola de pantalla usa señales del anfitrión en los nueve módulos USA. La
curva de color se transfiere al propietario de Vulkan de una sola vez.
En Windows se compararon 15 360 situaciones por módulo con las funciones
traducidas en memoria sintética. En Menú se reprodujo el indicador de
carga que seguía activo al rechazar un torneo guardado. El adaptador
desactiva el indicador y deja intacto el aviso de error. La prueba aislada
pasa los nueve escenarios con Clang y GCC. Queda la comprobación en juego.

En Windows, al rotar el registro y leer un paquete de tenista se admite
una espera breve y limitada si el archivo sigue ocupado. Los fallos
persistentes conservan los límites y las comprobaciones de los originales.
El detalle está en [las comprobaciones de diciembre](PC-2026-12.md).

**R14b · Fuentes del runtime.** Al reconstruir el paquete de Linux R12b
se detectó que faltaba el código del módulo de ajustes. El empaquetador
ahora conserva las tres fuentes necesarias sin incluir la configuración
del jugador. Ver [pruebas y alcance](PC-2026-12.md).

**R14 · Menú.** La preparación reconstruye las cuatro entradas al menú
para retirar el panel anterior de Carrera al recuperar el foco. La prueba
usa la estructura y las curvas de la escena USA. Sigue pendiente identificar
el aviso exacto del informe de Windows durante una partida.

**R13 · Vídeos de Boot.** En Windows funcionan la composición por defecto,
la supresión de la imagen de diagnóstico y el paso al clip siguiente sin
una unidad PVIDEO virtual. La prueba de secuencia directa tiene 36 controles
y la de color en el lienzo, 15. No se ha reproducido una intro real.

**R12b y R13.** En Windows se verificaron los 122 sitios de llamada de
entrada en los nueve binarios y el ZIP del corte R12b con ISO USA.
El lector de R13 amplía de 512 a 517 los programas preparados en la copia
de prueba. Ver [pruebas por plataforma](PC-2026-12.md).

**R11 · G04.** Preparación durante la instalación con la copia USA.
El generador de la compilación solo usa los ocho shaders fijos de PC.
Windows comprobó ambas rutas con Vulkan, incluidas una caché dañada y
rutas Unicode. Pendientes la repetición de R11 en Bazzite y la aceptación
de una partida en ambos equipos.

**13 de diciembre de 2026 · Validación en curso.** La [matriz de diciembre](PC-2026-12.md) separa los resultados de Windows y Linux. El inventario actual tiene 4 fichas NATIVE, 2 RECOMPILED_NATIVE, 9 COMPATIBILITY_LAYER, 7 EMULATED, 1 INTERPRETED, 22 PARTIAL y 1 UNKNOWN. La clasificación parcial de S03, G03–G06 e I02 refleja los adaptadores nuevos. Las pruebas en juego de ambas plataformas están pendientes.

En R9 el lienzo retiene la imagen ya terminada antes de cambiar de destino. Las ventanas adjuntas esperan al primer dibujo. Los nueve módulos admiten vibración directa por SDL3 y el lector deja los eventos de ventana en el hilo principal. Se mantienen las comprobaciones de identidad y los casos de compatibilidad. Las pruebas de CPU, mandos virtuales y Vulkan de Windows figuran en la [matriz](PC-2026-12.md).

En R10 el renderizador solicita la presentación mediante una señal por imagen y evita reutilizar la cadena tras una entrega fallida. El reloj de Windows reduce la demora al finalizar cada espera a 60 Hz. Se verificaron 18 escenarios de rasterización y 960 intervalos con los dos cambios en la RTX 2060. Falta repetir la parte de Vulkan en Bazzite.

**19 de noviembre de 2026 · Port incompleto.** La auditoría inicial se basó en el export público `29df597` y los paquetes conservados de v0.1.4. En esa etapa el trabajo se centró en CPU, gráficos y audio por indicación del usuario. El primer adaptador de entrada del jugador 1 en Menu queda registrado abajo. [Roadmap vigente](ROADMAP.md)

## Indicadores reproducibles de la referencia de noviembre

| Indicador | Resultado de referencia | Cómo interpretarlo |
| --- | --- | --- |
| Cobertura de inventario | 46/46 fichas examinadas, 100 % del inventario definido | Todos los IDs tienen un punto de evidencia y una tarea. En 45/46 (97,8 %) hay evidencia suficiente para asignar un estado distinto de UNKNOWN. En E04 solo se identificaron referencias a IA. El denominador crece si se descubre otro subsistema. Estas cifras no miden líneas de código ni caminos ejecutados. |
| Implementación identificada | 4/46 (8,7 %) clasificados NATIVE dentro de su alcance. Otros 2/46 corresponden a rutinas RECOMPILED_NATIVE. | Los cuatro son el envío/presentación Vulkan G08, salida PCM A05, instalación offline R01 y contrato/empaquetado T02. Dos son herramientas de PC. C01 y E02 conservan respectivamente código de CPU traducido y el integrador de pelota. Este reparto describe las unidades del inventario y no mide esfuerzo restante. |
| Migraciones cerradas con el criterio nuevo | 0 cierres nuevos de las 42 fichas que no estaban en NATIVE al establecer la base (0 %) | Cerrar una ficha exige su prueba de comportamiento y de eliminación del camino heredado en ambos sistemas. El trabajo previo se conserva como evidencia. No hay todavía un porcentaje medido de instrucciones, escenas o tiempo de ejecución libres de emulación. |
| Cobertura de validación de la auditoría inicial | 2/26 casillas de plataforma completas, 7,7 % | Trece casos V01–V13 × dos SO. V01 pasó en ambos por inspección de los paquetes. Los otros 24 quedan pendientes de su caso completo. Los resultados parciales de V04 se registran abajo. |

| Clasificación | Cantidad | IDs |
| --- | ---: | --- |
| NATIVE | 4 | G08, A05, R01, T02 |
| RECOMPILED_NATIVE | 2 | C01, E02 |
| COMPATIBILITY_LAYER | 12 | C02, S01, S04, S06, G03, G05, G06, A06, I04, E01, E06, E07 |
| EMULATED | 9 | C03, C04, S02, S03, G01, G02, A01, A02, I02 |
| INTERPRETED | 2 | G04 (microcódigo de vértices), E05 (scripts de menú) |
| PARTIAL | 16 | S05, S07, S08, S09, G07, G09, G10, A03, A04, I01, I03, E03, R02, R03, R04, T01 |
| UNKNOWN | 1 | E04 |
| BLOCKED / NOT_APPLICABLE | 0 | Sin fichas asignadas en esta base. La falta de acceso actual a una máquina afecta a futuras pruebas, no a la clasificación de un subsistema. |

## Registro de evidencia

| Momento, alcance y origen | Linux | Windows |
| --- | --- | --- |
| 22–25 de octubre · evidencia privada y descripción pública | Carrera existente, UI y repeticiones revisadas en alcances parciales. La consola portátil Linux documentó un raster 3840×2160 en Menu y Game. En una captura de física hubo tramos activos próximos a 60 pasos/s. Condiciones, pausas de integración y captura importan. | Se documentó Menú → Exhibición → saque. Hay registro de Vulkan y XAudio2. No hay aceptación equivalente de Carrera completa, de raster 4K en partido ni de repetición para cada release. |
| 25 de octubre · experimento 120 | El capturador experimental se cerró. Su pequeña comparación a 720p y los huecos de cobertura de actores/cámara constan en el archivo privado. | Sin validación equivalente de 120 FPS. |
| 31 de octubre · instalador v0.1.4 | Preparación desde ISO de prueba privada, 766 archivos, reubicación, GUI y helper de tenistas según acta. | Misma preparación y hashes de 766 archivos. La prueba nativa del helper fue 1/1. El acta registra 22 pruebas del lector ISO y 18 de interfaz Windows. |
| 19 de noviembre · V01 estática | SHA-256 del tar coincide con el listado de la entrega. Nueve ELF64 x86-64 y propietario de ventana en el archivo. 11 prestaciones coinciden con la declaración pública. | SHA-256 del ZIP coincide. Nueve PE32+ AMD64 y propietario de ventana. Las mismas 11 prestaciones coinciden con la declaración pública. También coincidió el hash de la distribución de fuente. |

La suite de proyecto del instalador registró 140 aprobadas, 55 omitidas y 114 subpruebas aprobadas en su revisión histórica. Incluyendo el traductor de terceros registró 822 aprobadas, 68 omitidas, 245 subpruebas aprobadas y ocho fallos anteriores. Afectan a FPU, nombres C reservados, estado XMM y fallback de saltos. Las pruebas futuras deben contrastar cada fallo con el C realmente generado. [Estado de Windows](../windows.md)

## Decisiones y trabajo abierto

- **Línea de trabajo.** Usar el export público como base de ingeniería. Conservar la investigación privada, los originales, las partidas y las versiones anteriores. El SDK común y los parches efectivos de Windows forman una sola unidad de revisión.
- **Entrada de Game.** Sigue pendiente el cambio de contexto entre el partido y la pausa. La intervención de esta revisión se limita a Menu, jugador 1, Confirmar y Cancelar.
- **Pruebas pendientes.** V02–V13 siguen abiertos en ambas plataformas para los casos completos definidos en esta matriz. Las pruebas aisladas del primer corte avanzan V04. La aceptación visible en el juego le corresponde al usuario.
- **Alcance de la auditoría inicial.** Solo documentación y comprobaciones de lectura.

## Primer corte de I02 · Confirmar y Cancelar en Menu

Los tres llamadores de `sub_001DD18C` en Menu corresponden a inicialización, reconexión y actualización. Usan respectivamente las direcciones de retorno `0x9e258`, `0x9e400` y `0x9e524`. La salida del primer puerto comienza en `0x32e6d8`. Los bytes 6 y 7 son las entradas analógicas que alimentan Confirmar y Cancelar. El código generado calcula el estado retenido y el flanco después de leerlos, con umbral mayor que 30. La ruta se comprobó en `recomp_0014.c` y `recomp_0053.c`, archivos locales regenerables.

`menu_input_actions.c` admite la identidad SHA-256 del XBE en `original-images.json`. Llama al lector original y sustituye esos dos valores por la muestra del anfitrión que ya contiene el remapeo. Un puerto desconectado devuelve ambos valores a cero. Se conserva el cálculo de flancos del menú. La enumeración, el identificador de dispositivo y los demás campos aún usan el transporte original. El diagnóstico `TOPSPIN_MENU_NATIVE_ACTIONS=0` selecciona el comportamiento anterior en una ejecución. Los modos con informes de entrada guionizados conservan su ruta previa.

Los dos contratos se compilan con los targets `topspin_menu_input_actions_test` y `topspin_menu_input_sdl_test`. El primero comprueba los tres llamadores, otros puertos, que los campos ajenos se conserven, muestras retenidas y desconexión. El segundo usa el anfitrión real SDL3 con mando virtual y teclado, y suprime los valores USB en el doble del lector original. Comprueba pulsación/liberación, pérdida de foco y remapeo. La verificación visible de navegación, glifos y mandos físicos queda pendiente.

| Equipo | Evidencia del 19 de noviembre de 2026 |
| --- | --- |
| Consola portátil Linux / Bazzite | Menu ELF64 x86-64 compilado con GCC. SHA-256 `046652eeda22a30ea02654b954f8d3152c789142f69a3e08f065ce27864b1e18`. Pasaron los dos contratos, tres variantes de ruta heredada y el comprobador de paridad. |
| PC Windows de pruebas | Menu PE32+ x86-64 compilado con Clang. SHA-256 `e6bf2d238c90a5e45e4e45857521b0a9a71f7141347921914f60f4e497d34cfc`. Pasaron los dos contratos, tres variantes de ruta heredada y el comprobador de paridad. |

Los ejecutables de Menu enlazan el adaptador en las tres llamadas verificadas. El contrato reveló el caso de reconexión omitido y pasó al incorporarlo. La ejecución aislada acredita la entrega de los dos valores al punto de consumo. Queda pendiente la aceptación visible de V04 con controles físicos. Se compiló únicamente la imagen de Menu.

## CPU, gráficos y audio

**CPU (C01/T01).** `--recomp-only` comprueba la identidad del XBE antes de usar análisis previos. Una ejecución interrumpida deja el análisis marcado como incompleto. Los manifiestos anteriores de la misma imagen siguen siendo válidos cuando todavía no existe el marcador nuevo. El traductor conserva ahora los ordinales originales de las tablas de salto que se leen hacia atrás, aunque el análisis de flujo enumere sus destinos en otro orden. La referencia de CPU además prueba las definiciones reales de estado x87 y XMM y reconoce las macros de cada compilador al comprobar los identificadores reservados.

**Vulkan (G06/G08).** El mismo ejecutable de prueba, compilado para cada plataforma, genera SPIR-V y crea el módulo de shader. Usa los comandos Vulkan de limpieza y copia sobre una textura RGBA8 sintética de 4 × 3. Los 12 píxeles leídos coinciden con el patrón. Se conservó y comprobó también el target independiente de gráficos de Windows.

**PCM (A05).** XAudio2 y SDL3 entregan al llamador contadores de tramas estéreo admitidas, buffers rechazados y períodos sin datos. El consumidor del diagnóstico lee y reinicia cada contador atómicamente. El backend SDL reinicia el estado de la cola antes de volver a abrir el dispositivo. La prueba de salida entrega una señal estéreo sintética, consulta los contadores y repite el recorrido después de cerrar y reabrir.

| Verificación | Consola portátil Linux | PC Windows de pruebas |
| --- | --- | --- |
| Suite del traductor | 514 aprobadas, 1 omitida, 106 subpruebas aprobadas | 514 aprobadas, 1 omitida, 106 subpruebas aprobadas |
| Identidad del análisis | 4 aprobadas | 4 aprobadas |
| Kernel de compatibilidad | Compilado. Las definiciones x87 y XMM inspeccionadas son TLS en ELF | Compilado. Las tres definiciones inspeccionadas están en la sección TLS de COFF |
| Prueba Vulkan | AMD Ryzen Z1 Extreme, RADV PHOENIX. Lectura exacta de RGBA8 | NVIDIA GeForce RTX 2060. Lectura exacta de RGBA8 en ambas entradas de prueba |
| Prueba PCM | SDL3/PipeWire a 48 kHz. Dos aperturas con 4096 tramas aceptadas por apertura durante la ráfaga de prueba | XAudio2 a 48 kHz. Dos aperturas con 3072 tramas aceptadas por apertura durante la ráfaga de prueba |
| Pruebas generales | 144 aprobadas, 55 omitidas y 114 subpruebas aprobadas | 121 aprobadas, 72 omitidas y 91 subpruebas aprobadas con la selección Windows |

Las pruebas de identidad rechazaron dos casos que antes entraban al traductor. El fallo ejecutable de CPU se reprodujo con el índice negativo −3 y se corrigió en ambas plataformas. Los resultados corresponden a herramientas, código de CPU sintético y dispositivos anfitriones. La verificación del flujo de presentación con ventana, mezcla del juego y recorrido completo de los módulos sigue abierta en V03, V05, V06 y V13. El videojuego no se abrió para esta revisión.

En Windows se usó CPython nativo para las pruebas generales. La selección excluyó los fixtures que ejecutan Bash o prueban enlaces y archivos ELF de Linux, y el caso de empaquetado que espera separadores POSIX. Linux pasó tras usar la ruta física `/var/home` para los temporales, porque el instalador rechaza directorios con ancestros enlazados. Las dos ejecuciones aprobaron el comprobador de paridad.

### Generación, dibujo de prueba y bloques PCM · 19 de noviembre de 2026

**C01/T01.** Cada manifiesto nuevo registra si se reutilizó el análisis, las versiones de Python, pyxbe y Capstone y el SHA-256 del pipeline, del generador del SDK, de los datos de análisis que recibe el traductor, de los hooks y de cada archivo generado después de aplicar las adaptaciones. El pipeline detecta cambios en el SDK o en los datos de análisis durante la traducción y publica el manifiesto de forma atómica. Una prueba modifica el generador conservando la misma revisión base y comprueba que cambia su huella. Los otros casos comprueban la identidad del XBE, los bytes finales del C y de los encabezados, y la detección de cambios en el análisis. La siguiente verificación de T01 requiere reconstruir y cotejar los nueve módulos y el propietario de ventana.

**G06/G08.** La prueba de Vulkan crea destinos RGBA8 de 4 × 3 y 7 × 5, dibuja un triángulo sintético y compara los 47 píxeles con el patrón esperado. También compila el combinador HLSL y crea su módulo de shader. El dibujo usa shaders propios de la prueba.

**A05.** El monitor mezcla una vez cada período de 256 tramas estéreo que recibe del DSP. El acumulador conserva el orden y espera un bloque completo antes de entregarlo al dispositivo. WaveOut usa bloques de 2048 tramas y conserva intacto cada buffer mientras el dispositivo lo usa. En ambos sistemas, la prueba pasó con bloques de 1024, 2048 y 1000 tramas y con la secuencia de apertura, envío, contadores, cierre y reapertura del dispositivo principal.

| Verificación | Consola portátil Linux | PC Windows de pruebas |
| --- | --- | --- |
| Generación y control de prestaciones | 6 pruebas aprobadas. Comprobador de paridad aprobado. | 6 pruebas aprobadas. Comprobador de paridad aprobado. |
| Dibujo y lectura Vulkan | AMD Ryzen Z1 Extreme, RADV PHOENIX. 47 píxeles exactos. | NVIDIA GeForce RTX 2060. 47 píxeles exactos en la prueba común y en la compilación independiente del renderizador. |
| Salida PCM a 48 kHz | SDL3/PipeWire. 4096 tramas aceptadas en cada apertura durante la ráfaga. | XAudio2. 3072 tramas aceptadas en cada apertura durante la ráfaga. |

| Binario de prueba | SHA-256 Linux | SHA-256 Windows |
| --- | --- | --- |
| `topspin_vulkan_smoke` | `e2cdf2a0738d0ba821714ca9b14700894b46ee7771abc83a268db2b7d2fd3292` | `4fc51efdb62fac660d9a608ff69af53283e0c0800a8f43dd98614f524b429759` |
| `topspin_pcm_output_smoke` | `6f03bd2b54bb1f837baa54c1e2460b0389276b34992f1a4fb1991578e014c6f5` | `5ba8ddd9ba80e40b9501385cb08d7889d597e37d757bf5eb192a9a3cfd2c557f` |

La revisión parte de `29df597`. La versión final de `pipeline.py` se probó en los dos equipos y su SHA-256 es `f44ae102479457d9959c2834e0ee84d83b24b1f8b359872111f5e4f3bd20fd91`.

**Salida de reserva de Windows (A05).** Una prueba aislada enlazó el monitor APU compilado y forzó el fallo de inicialización de XAudio2. Cotejó el PCM entregado a la llamada real a `waveOutWrite`. En cada una de dos aperturas el dispositivo aceptó y marcó como completos cinco bloques de 2048 tramas estéreo a 48 kHz. La prueba incluyó la reutilización de un buffer y verificó que un período parcial del primer recorrido no pasara al segundo. Quedan pendientes la comparación de la mezcla del juego y la medición de latencia en V06.

**Presentación en ventana (G08).** Una prueba aislada enlazó el renderizador compilado y presentó fondos sintéticos a 320 × 240 y 490 × 390. Comprobó el éxito de la presentación Vulkan y las dimensiones de la cadena de imágenes en cada tamaño. Después de minimizar y restaurar, presentó de nuevo a 490 × 390. En Windows usó el adaptador Win32 del proyecto en la RTX 2060. En Linux usó SDL3 sobre X11/Xwayland en la GPU de la consola portátil Linux. La prueba de minimización en Linux pasó con una ventana normal y la activación al mostrar deshabilitada. SDL no confirmó la minimización al usar una ventana configurada para impedir el foco. Quedan pendientes el relevo entre procesos, el cambio de modo y la validación de escenas.

## Reconstrucción nativa y cambios de modo · 19 de noviembre de 2026

**T01/C01.** Se configuró un directorio de compilación nuevo por equipo. En la consola portátil Linux y en el PC Windows de pruebas se construyeron las diez bibliotecas del runtime, el propietario nativo de ventana y las pruebas de entrada, Vulkan y PCM. Pasaron las cuatro pruebas en ambos sistemas y el contrato Win32 de publicación de páginas. La suite del traductor y del manifiesto registró 520 pruebas aprobadas, una omitida y 106 subpruebas aprobadas en cada plataforma. El comprobador de paridad aprobó las once prestaciones declaradas.

El comprobador de generación recorrió las nueve claves con programas x86 sintéticos de una función. Cada uno pasó por análisis, identificación, ABI, generación C y enlace, y verificó el valor de retorno, la pila y el despacho directo e indirecto. La segunda generación reutilizó el análisis y produjo las mismas huellas de salida en cada equipo. El C y los encabezados coincidieron entre plataformas al unificar los finales de línea. La reconstrucción de los módulos del título y su aceptación en juego quedan pendientes en T01, V03 y V13.

**S06/G08.** Una prueba aislada ejecutó 12 procesos y 11 relevos con los nueve destinos permitidos en Linux y Windows. Todos los procesos comprobaron la misma ventana nativa y los ajustes gráficos iniciales. Cada sucesor verificó los 4096 bytes recibidos y el cambio de familia del mando. En Windows se usó una variante de prueba del supervisor, con hashes de recursos sintéticos y sin diálogos modales. En Linux se ejecutaron el supervisor y el propietario SDL/X11 normales. Las pruebas comprobaron que un destino desconocido, una página de 4095 o 4097 bytes, un proceso fallido y un cierre de ventana detuvieran el relevo.

Una carpeta en el lugar de la página se confundía con un cierre limpio en Windows. Ahora ambos supervisores rechazan ese resultado. Linux verifica que la salida sea un archivo regular y limita la lectura a 4097 bytes para detectar contenido de más. Los siete escenarios pasaron en cada plataforma tras el cambio. V09 conserva pendientes los relevos y la ventana durante el juego, así como los menús, pausa y cinemáticas. El usuario realiza esas pruebas.

| Componente nativo | SHA-256 de esta revisión |
| --- | --- |
| Propietario SDL/X11 de Linux, `native-build/topspin_window_host` | `e97f194634b75bf96d589e587f144c2c0518e5429986b214656d8054b0a90466` |
| Lanzador Win32, `native-build/title/MaxSpin.exe` | `d964a3adac59bf08dbc2dab9f3f790d44ce4718f772a0af5fa6f8b728d905381` |

**Relevo con presentación Vulkan (G08/S06).** Con `--present`, los doce procesos del recorrido normal enlazaron el renderizador y presentaron un fondo sintético con éxito antes de ceder la ventana. Se verificó que todos presentaran en el mismo identificador de ventana y que este siguiera siendo válido al terminar cada proceso. La consola portátil Linux usó SDL3 con la ventana X11 externa y su GPU RADV PHOENIX. El PC Windows de pruebas usó el adaptador Win32 del proyecto en la RTX 2060. Pasaron los siete escenarios del supervisor en ambos equipos. La prueba Linux adjunta la ventana desde el hilo principal del proceso sintético. Quedan pendientes el recorrido en juego y su traspaso de escenas en V05 y V09.

## Copias jugables para probar los lanzadores · 19 de noviembre de 2026

Se integraron los lanzadores de esta revisión con los nueve módulos precompilados de v0.1.4 en cada plataforma. En Linux se sustituyeron el supervisor y el propietario de ventana. En Windows se sustituyó `MaxSpin.exe`. Los módulos conservan sus hashes de v0.1.4 y, por tanto, la revisión de CPU, PCM y entrada enlazada dentro de esos módulos sigue siendo la de esa versión.

En ambos equipos se cotejaron los 766 archivos originales, los recursos de interfaz ya preparados y los nueve módulos x86-64. Se validaron el comando de arranque, el asistente portátil y la declaración de las once prestaciones. Linux comprobó también la vista de recursos y las dependencias del nuevo propietario de ventana. La ejecución del juego queda a cargo del usuario.

Cada copia empieza con su propia carpeta `Saves` vacía. Los archivos anteriores y los registros de integración se conservan hasta el cierre. [Recorrido de prueba](VALIDATION.md#recorrido-manual-de-referencia-para-v014)

## Continuidad

Al retomar, leer primero el [roadmap](ROADMAP.md), elegir el primer corte pendiente y actualizar su ficha en [SUBSYSTEMS](SUBSYSTEMS.md). Para cada resultado añadir fecha, IDs, revisión y hashes, qué pasó en Linux y en Windows, tipo de prueba y ubicación de evidencia. Si los dos resultados difieren, mantener abierta la unidad. Recalcular los indicadores desde las filas y los casos completos de [VALIDATION](VALIDATION.md). Actualizar también [AUDIT](AUDIT.md) y [ARCHITECTURE](ARCHITECTURE.md) cuando cambien las rutas efectivas.

## Guardados importados en Linux · 12 de diciembre de 2026

| Plataforma | Evidencia para S04, S05 y V08 |
| --- | --- |
| PC Linux de pruebas con Bazzite | El export de referencia leyó la carpeta plana obsoleta frente a un marcador válido. El contrato CPU corregido lee, enumera y escribe la generación activa, conserva las mayúsculas y admite TitleData por su ruta habitual. Comprueba el intercambio y la apertura desde otro proceso, la cancelación, el cambio de datos de origen, los cambios de marcador, las rutas con enlaces y el layout Linux sin marcador. |
| Windows | El contrato de ida y vuelta reabrió la generación después de dos publicaciones en el PC Linux de pruebas. Se conservaron tanto el origen como la instantánea importada. Los recorridos de juego de V08 siguen a cargo del usuario. |

## Enumeración y puertos nativos de PC · 13 de diciembre de 2026

Las nueve imágenes USA inician la entrada y gestionan los mandos con la misma unidad XAPI. Se identificaron `XInitDevices`, `XGetDevices`, `XGetDeviceChanges`, `XInputOpen`, `XInputClose` y `XInputGetCapabilities`. `native-linux/config/port-adapters.json` fija por imagen las direcciones y los retornos verificados. `port_host.c` atiende solo el tipo de mando de juego. Los demás tipos de dispositivo, como la tabla del menú y las consultas del modo en línea, siguen en el código original. Los descriptores que entrega pertenecen a un bloque propio del montón invitado con la forma de un descriptor XID sin dispositivo.

La ruta de desarrollo conserva el puerto lógico de cada jugador y usa SDL3 de forma predeterminada. `TOPSPIN_NATIVE_PORTS=live` notifica además las retiradas, incluido el cambio completo de un mando por otro entre dos consultas. El teclado compartido mantiene el puerto conectado. Con las seis entradas verificadas, lectura y vibración directas y sin ajustes de diagnóstico USB, se omite la inicialización de OHCI. La ruta anterior sigue disponible con `TOPSPIN_NATIVE_PORTS=0` y se recupera ante un origen de inicialización no reconocido.

| Plataforma | Evidencia para I02 |
| --- | --- |
| PC Linux de pruebas con Bazzite | Pendiente. No se compiló ni se ejecutó. |
| Windows x64 | La edición USA confirmó los seis puntos de entrada de cada imagen, incluidos el único llamador de inicialización y la llamada del controlador a OHCI. Fallaron los dos casos nuevos de reconexión antes de conservar una revisión de cada puerto. Tras el cambio pasaron 93 ejecuciones de CPU y mandos virtuales en tres tandas. Se verificó la ruta predeterminada con cuatro mandos, teclado compartido y cero arranques de USB. |

Faltan las pruebas del usuario con mandos físicos, en especial al cambiar de pantalla. A partir de R23, los puertos conectados al arrancar se anuncian en la primera consulta de cambios. Se pueden comparar el modo predeterminado, `live` y `0` para identificar cambios respecto al concentrador anterior.
