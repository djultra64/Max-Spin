# Roadmap de conversión nativa

## 2027-01-01 · Correcciones locales posteriores a 0.4.0

Antes de publicar, separar el tiempo de cambio de proceso del tiempo de
dibujo en la primera panorámica. Localizar la espera anterior al primer
cuadro de pista y medir por separado el acceso a los modelos, la creación
de recursos Vulkan y la subida de texturas antes de presentar los equipos. Comparar los picos por fase en frío y en caliente con la misma
cámara y los mismos tenistas. Mantener las pruebas de otras GPU en la ruta
indexada y validar los dos paquetes finales con el contrato común.

## 2027-01-01 · Candidata 0.4.0 de Exhibición y paquetes v2

Conservar la prueba de regresión de los archivos RUI en Windows y el montaje
con y sin paquetes en ambas plataformas. Para publicar un paquete de terceros,
comprobar la procedencia de cada aporte. La pantalla de individuales masculinos
es el único selector ampliado en este cambio.

Conservar la prueba con el directorio de tenistas fijado durante el cambio
de modo. Verificar el mínimo de glibc también al actualizar Qt o el asistente.
Medir el tiempo de transición y la regularidad de los fotogramas por separado
de la aceptación del formato de los paquetes.

Mantener la comparación de modelos y texturas reconstruidos al incorporar
variantes del creador. Revisar por separado las aportaciones originales de cada
tenista.

## 2027-01-01 · Tenistas y presentación de la pista, prueba 06

Verificar la distribución de los recursos de los tenistas antes de publicar.
Comprobar en Windows el selector ampliado y la franja de presentación.
La acción Open Mods Folder admite la extracción manual en carpetas numeradas.
Una tienda con descarga automática requeriría resolver el nombre que el
launcher asigna a cada mod antes de activar esa función.

## 2027-01-01 · Selector A de Exhibición, prueba 05

La opción A ya es jugable en la copia privada de Linux. Queda comprobar
Career con una partida de prueba, Random, los dos mandos físicos, los textos
en francés y alemán y los cambios de atuendo. Evaluar dobles y la selección
femenina por separado. Antes de distribuir, implementar y validar la misma
función en Windows y comprobar la paridad.

## 2027-01-01 · Bordes de los menús de Exhibición, prueba 04

Queda por elegir la composición del selector antes de cambiar los retratos y la
presentación de estadísticas en el juego. Ampliar la verificación de bordes a
las otras modalidades, resoluciones y a Windows antes de una publicación.
La integración de la vista de recursos solo se ha habilitado en el prototipo.

## 2027-01-01 · Selección de tenistas B, prueba local de Linux

Pendientes la opción equivalente en Windows, la adaptación de dobles y del cuadro
femenino y la comprobación con una carrera guardada. Antes de publicar se deben
probar las dos plataformas y sus mandos, comprobar la transición de vuelta y
validar las modalidades pendientes. La prueba Linux es privada y el contrato de
publicación bloquea la diferencia de prestaciones.

## 2027-01-01 · Condiciones pendientes para retirar el dispositivo gráfico

1. Registrar y sustituir las escrituras que todavía producen métodos de bajo
   nivel, incluidas las listas indirectas. Un registro sin métodos desconocidos
   todavía puede contener millones de métodos reconocidos.
2. Demostrar que el partido completo, las repeticiones y su salida funcionan
   sin registrar páginas de GPU y sin recurrir a la biblioteca de instrucciones
   original para identificar programas ni completar cargas parciales.
3. Medir la preparación de la escena anterior a la primera cámara. El intervalo
   de entrada sigue excediendo dos pulsos con los programas precargados.
   Separar el tiempo que espera el consumidor del tiempo de GPU y de compilación.
   Comparar la carga de archivos y descompresión del cuadro 25 con y sin
   lectura anticipada. Comprobar los desajustes de posición y las aperturas
   fallidas de la HTPC. La caché fría y caliente se ha verificado por separado.
4. Verificar una repetición de principio a fin en ambos sistemas. Las pruebas
   sintéticas de composición y una reacción tras el punto no cubren esa ruta.

## 2027-01-01 · Tramos indirectos y entrada, revisión 9

Separar el progreso del consumidor de los cursores del dispositivo. Registrar
la reserva inicial, los desvíos indirectos, las modificaciones y su cancelación
antes de eliminar el reflejo de GET/PUT. Verificar el caso de una pausa en
una llamada indirecta y el cambio de asignación al volver al inicio.

Para el primer cuadro de la escena, separar el tiempo de lectura, la
descompresión restante, la preparación de mallas y la carga de niveles
de textura. Medir con caché fría y caliente en ambas plataformas, incluida
una repetición completa. Distinguir los tiempos entre encolados de los
tiempos informados por la pantalla.

## 2027-01-01 · Entrada al partido y cola mixta, revisión 8

Localizar el intervalo inicial de 116,26 ms por separado del cambio a reacción.
Correlacionar la preparación de escena en el productor con los tiempos del
consumidor y distinguir la carga inicial de las transiciones dentro del partido.
Repetir con caché fría y caliente en ambas plataformas e incluir la entrada
y salida de una repetición completa antes de dar por resueltos los tirones.

El siguiente paso de la cola es registrar por separado cada reserva,
confirmación y descarte, incluidas las escrituras directas y las listas
indirectas. Comprobar el orden con publicación parcial y vuelta del cursor
antes de retirar GET/PUT y el reflejo de avisos del dispositivo. Quedan
también los epílogos de animación, las excepciones de jerarquía, los dibujos
con varios flujos y los alias de recursos.

## 2027-01-01 · Retirada de la cola mixta, revisión 7

El siguiente cambio de arquitectura requiere tener un registro explícito
de las reservas que Game confirma, vuelve a escribir o descarta. Separar
las señales de sincronización y los saltos de los comandos de dibujo
antes de retirar la lectura de la cola compartida. Ampliar la captura a
varios flujos y las dependencias de textura y destino con alias.

Para localizar el coste restante de los cortes, correlacionar la preparación
del primer paso de animación, el comienzo del envío y las esperas de hilos
con los tiempos de archivo por cuadro. Repetir las medidas en distintas
canchas y en una repetición completa antes de certificar continuidad en
Windows y Linux. Mantener separadas las pruebas sintéticas y de partido.

## 2027-01-01 · Publicación de escena y cambios de cámara

La selección de imágenes y los borrados ya disponen de comandos de escena.
Para retirar la cola original hay que preservar el orden entre escrituras
parciales, cambios de memoria, copias y presentación. Medir por separado el
coste de preparar la animación, la espera de datos del productor y el
tiempo del dispositivo. Verificar la reutilización del índice en otras
canchas y en una repetición completa antes de ampliar la cobertura.
La prueba sintética de la Ally no mide una partida en esa máquina.

## 2027-01-01 · Separar los recursos y la entrega de comandos

La revisión 5 confirma el enlace por identificador, la pose y las pasadas
de color y profundidad en una partida corta de Windows. Separar el tiempo
de transición de la cámara de las mediciones de juego estable. En la prueba
con capturas hubo un intervalo superior a 100 ms en juego.

Para retirar la cola compartida hacen falta descriptores propios para las
vistas de textura, los destinos de renderizado y las copias que reutilizan
una misma zona de memoria. Auditar los escritores restantes de estado y las
actualizaciones parciales de programa antes de retirar el lector de paquetes.
Comparar una repetición completa, el HUD y los cambios de cámara en ambos
sistemas. Verificar también el coste de SSAA en una sesión de juego en la Ally.

## 2027-01-01 · Comprobación del recorrido completo de Game

Revisar los registros de la revisión 4 tras una partida del usuario. Identificar
qué controladores usan la jerarquía directa y cuáles siguen trabajando en
las variantes de animación. Comparar manos, raqueta, cara, pelo y sombra en
la presentación, el saque, la repetición y el cambio de cámara. Medir por
separado el tiempo de GPU y el de pantalla. No desactivar el recorrido
anterior sin identificar los casos que lo necesitan.

Para separar los recursos de la cola del juego siguen pendientes los
programas originales de entrada, el estado de mezcla y profundidad y los
materiales no cubiertos. Hacer explícito el ciclo de vida de los recursos
de escena y comprobar las copias de render targets antes de retirar su
dependencia de la memoria compartida.

Contrastar los aciertos de la caché durante el partido y las repeticiones
con los tiempos de creación de pipelines. Quedan por separar las variantes
de puntos y las entradas generadas durante el partido.

## 2027-01-01 · Cobertura de la escena y regularidad en pantalla

Comparar la misma cancha y la misma repetición en las revisiones 2 y 3,
sin captura durante la medición. Revisar la fase de juego, el cambio de
cámara, la repetición y el regreso al saque. Separar el intervalo de pantalla
del tiempo de GPU y contar las omisiones antes y después de soltar la cola.
Registrar la frecuencia real de la pantalla y el modo de presentación.

Priorizar los dibujos que aún siguen la vía previa según su frecuencia.
Ampliar los lotes de índices con una reserva segura para grupos grandes.
Vincular las declaraciones de vértices y las poses a recursos de PC.
Verificar las matrices de vista y proyección contra la cámara identificada
antes de sustituir su cálculo. Validar pelo, red, sombra y superposiciones
con las mismas condiciones de mezcla, profundidad y orden de dibujo.

## 2027-01-01 · Sustitución del formato de entrada

Mantener la revisión 2 opcional. Investigar primero las 62 presentaciones
omitidas durante la última repetición. Registrar la entrega a la cola de
presentación y los tiempos de pantalla con la misma toma y sin captura,
incluido el modo de referencia. El siguiente punto de intervención es donde
Game prepara la malla del tenista, sus matrices, el material y la cámara, justo
antes de escribir el paquete. Comparar esas entradas con los dibujos que ya
vemos en Vulkan durante el saque y la repetición. Comprobar las dependencias
con profundidad, sombras, ropa transparente, público, marcador y superficies
intermedias antes de retirar una fuente de órdenes.

Para prescindir de los programas codificados hay que identificar por separado
los que modifican constantes y los que solo transforman vértices. Exigir la
misma pose y el mismo orden de composición en ambas cámaras. Solo retirar el
lector cuando la entrada directa cubra todo el partido y quede validada en
pantalla en Windows y Linux.

## 2027-01-01 · Decisión sobre Vulkan para Game

Mantener el prototipo opcional. Antes de activarlo por defecto, comparar en
el mismo equipo y con la misma pista los dos modos de Exhibición, en frío y
con la caché preparada. Revisar al tenista a ambos lados de la red, las
sombras, el marcador, la pausa, la repetición y el regreso al saque.
Medir por separado los tiempos de juego, reacción y repetición sin capturas.
Comprobar el cambio de resolución y la reducción con SSAA en pantalla física.
Queda pendiente probar el partido en Linux y atribuir los picos de las
transiciones antes de valorar la sustitución del renderizador estable.

## Versión 0.3.0

El objetivo del juego en vivo es de 60 imágenes por segundo. Las repeticiones
y las escenas entre puntos conservan los 30 pasos del original. Adaptive
(`interpolation=on`) permite añadir imágenes al paneo, las entradas, las
escenas y las repeticiones. Esta versión de desarrollo lo selecciona al
crear un perfil. Una preferencia existente sin la clave conserva Pan only.
La introducción con cambios de velocidad de simulación sigue en diagnóstico.
En el paneo del estadio, distinguir el final de la carga, la preparación
de superficies, el primer intento y el primer turno ocupado. Comparar
cuántos pasos separan estos hitos en los registros de ambos sistemas.
Si hay cambios de monitor en los registros del usuario, contrastar el
valor `refresh` de `[DISPLAY]` con la entrega de originales. Tras un bloqueo
por retraso de pantalla, distinguir el aviso `resumed after 6 confirmed
originals` de la primera intermedia que llegue a verse. Una repetición
puede tener que esperar al próximo corte.
Si la ventana vuelve al monitor anterior durante la misma secuencia,
comprobar que solo se presentan originales desde el aviso `left the
confirmed output`.
En repeticiones con más de dos mil dibujos por paso, contrastar el tiempo
de búsqueda y los descartes con el número de mallas reasignadas (`again`),
sin pareja (`lone`) y de jugadores inmóviles (`players`).
Al comparar `record_us` entre tomas, comprobar también el número de
pases, copias de color y conversiones de profundidad por original.
En los planos del público, distinguir las superficies nuevas de las que
ya estaban disponibles. Registrar por separado la espera de la primera
reserva, el coste de volver a dibujar y los tiempos reales de presentación.
Si se usa captura, separar los envíos de lectura (`flushes read`)
de las presentaciones. Una captura síncrona puede alterar el tiempo
de los originales incluso cuando se reutiliza para consultar varios píxeles.
Cuando haya registros de una victoria, una derrota o la entrega de copa,
comprobar la llegada al último plano y su congelación. El cambio de lado
pertenece a otro grupo y no acredita la cobertura del podio.
Comprobar también un saque que active la vista del velocímetro. La carga
de un archivo de cámara no confirma que se haya mostrado la secuencia.
En repeticiones con muchos espectadores, contrastar `search_us` y
`record_us` con `short_us` y `fence_timeouts`. Los tiempos de preparación
pueden solaparse con el original. Comparar tramos del mismo plano.
Para medir el ahorro del filtro de cámara, conservar desactivado el
registro por paso en ambos tramos. Al solicitar `move` se calcula
la mediana exacta.
En los cambios de recuadro, distinguir una cámara secundaria detenida
(`still`) de una pareja descartada por sombras compartidas. Contrastar
con el movimiento de la vista principal y con los cortes a pantalla completa.
Al restaurar una ventana, comprobar que la primera pareja parta de una
imagen aceptada. En el cierre, contrastar los originales contabilizados
con el último original pendiente de entrega.
Contrastar el traspaso de ventana entre modos tras una repetición.
Si el último trabajo sigue en curso o se perdió el dispositivo, conservar
la salida de respaldo sin leer recursos ocupados.

En salidas de repetición hacia el partido, correlacionar `[BETWEEN-RETURN]`
con los tiempos de salida a pantalla. Comparar el intervalo entre los dos
primeros originales y los siguientes, incluido el final de las 30 imágenes
de transición. Comprobar que un intervalo largo no se desplace al primer
intercambio. Separar los monitores sin datos fiables.

Si aparece `[OUTPUT]` con el filtro lineal de respaldo, contrastar
`output=linear` y `reduce_failed` con las imágenes aceptadas. Al cambiar
de tamaño comprobar por separado que la presentación del original puede
preparar la reducción de área para la nueva ventana.

Antes de publicar con Adaptive en perfiles nuevos, contrastar los registros
de las partidas del usuario en ambos sistemas. Comprobar también la fila de
interpolación con un menú ya preparado y con uno nuevo. En escenas, verificar que la
interpolación se recupera tras un retraso aislado y que no se retrasa el
primer fotograma al volver al juego o abrir la pausa. En las repeticiones
de dobles más costosas, distinguir los descartes por estimación (`estimates`)
de los plazos vencidos y comprobar cuántos pasos quedan sin turno confirmado
(`slot unknown`) o pierden la reserva al despertar (`hand-over margin lost`).
Medir imágenes distintas en pantalla y su duración además de los pulsos
del reloj. Contrastar `displaced` con `replaced` y `no_time` al revisar
los registros del usuario. El primero solo cuenta originales atribuibles
a su propia imagen intermedia en el tramo supervisado.

Al comparar los registros de repeticiones, separar los pasos sin confirmar
de las imágenes rechazadas por falta de tiempo. Revisar los cambios de
ventana en mitad de una repetición y las sombras de cada jugador en vistas
pequeñas. El caso aislado de ventana cubre la reutilización de imágenes,
pero queda pendiente la continuidad visual en una partida.

Para las repeticiones con muchas superficies pequeñas, contrastar las
rachas de `no time for new surfaces` con `made` y la duración de cada espera.
El ahorro de la segunda lectura de comandos no garantiza que el controlador
pueda crear todas las imágenes en un turno.
Al comparar el coste de envío, separar las primeras imágenes con tuberías
pendientes de los tramos que ya tienen todo preparado. Conservar los
recuentos de dibujos y las esperas del original al evaluar el cambio.
En repeticiones de dobles comparar también el tiempo de CPU con cantidades
similares de bancos y mallas con huesos. `banks` cuenta revisiones. Una
revisión puede alimentar varios dibujos y reutilizar su resultado.

En Training, cotejar `[TRAINING-PAN]` con `training-load` y `training-wait`
de `[BETWEEN]` en ambos sistemas cuando haya una sesión del usuario.
Distinguir carga instantánea, transición activa, falta de marcas y rechazo
por tiempo. En una carga lenta, contar los originales puntuales tras el
último retraso y antes del primer intento de interpolación. Observar si
el texto permanece fijo y la primera entrada en
la lección responde sin demora. Para la victoria y la derrota con Adaptive,
contrastar `[TRAINING-RESULT]` con `shown` de `training-result`. Revisar la
raqueta, la sombra al cambiar de luz, la pose fija y el regreso al menú.
Separar la ausencia de pasos válidos de los rechazos del presentador.

En las repeticiones de saques, golpes y botes, contrastar `visible`,
`matrices` y `sent` de `[REPLAY-BALL]`
con `ball_pairs`, `ball_kept` y `ball_draws`. Observar la continuidad entre
pelota, raqueta, sombra y estela por separado en la vista principal y en
los recuadros. La prueba de CPU confirma la proyección entre dos puntos.
No reconstruye una colisión ni mide la trayectoria real.
Observar los giros rápidos de la raqueta en saques y reveses, tanto en
la mano como en su sombra. Comparar los descartes por falta de margen
en las repeticiones con adelanto confirmado y sin él, junto con la
puntualidad de los originales.
`projected` y `shadow_sent` permiten separar una llamada a la sombra
de una proyección confirmada. Comparar `ball_shadows` y `ball_shadow_kept`
en primeros planos y recuadros, con especial atención al bote y al saque.
En la otra ruta del saque, `cast` cuenta solicitudes y `cast_sent` las
copias confirmadas en origen. Comprobar la continuidad de las sombras al
cambiar la luz dominante y al pasar del saque al intercambio de golpes.
Para la estela normal, distinguir `trail_sent` de `ball_trails` y
`ball_trail_kept`. Comprobar el cambio de dirección en el bote con
varias cámaras y el inicio y final de los efectos especiales. Revisar
por separado las variantes de tira y de cuadros proyectados.

En un primer plano con giro o zoom, observar si la mano mantiene la
empuñadura y si cuerpo, raqueta y sombra avanzan juntos. En dobles,
comprobar también los recuadros y sus bordes. Las pruebas geométricas
emplean proyecciones conocidas. Falta verificar cuántas raquetas del
juego permiten confirmar ambos extremos de la transformación.

El final de las escenas y repeticiones, el contorno de los recortes, el ritmo y el
registro ya se comprobaron en juego, y el sonido con medidores y grabaciones. La
parada rara de la imagen no ha vuelto a aparecer, sin que eso la descarte. Faltan
escuchar el sonido, una pantalla real de 120 Hz y una consola portátil en Game Mode.
Siguen abiertos la geometría en Raphael, Online y el juego en francés y alemán.

Los torneos de Carrera ya se abren y se juegan. Falta recorrer el resto: otras
regiones, las categorías superiores, los entrenadores, los patrocinadores y una
temporada completa. Con Wayland nativo cada modo abre su propia ventana. Conservar
una sola exige una ventana permanente que muestre las imágenes de todos los modos.
En Windows, a pantalla completa, el cambio de modo pasa por negro porque conservar la
última imagen añadía retardo a la entrada.

## Versión intermedia 0.2.0

En esa versión se decidió priorizar la preparación y el arranque en Windows y Linux, el mando, los
guardados que sobreviven al reinicio, el acceso al partido y la imagen
del golpe fuerte durante el contacto y el vuelo. Tras esta
versión, aislar la deformación de geometría en Raphael, separar el ritmo
de simulación de la presentación de repeticiones y ampliar el recorrido de
Carrera. La conversión de subsistemas sigue abierta.

## Comprobaciones de seguimiento

Confirmar visualmente en Windows y Linux la carga de Carrera con un
consejo, al continuar una partida y al pasar a la siguiente escena.
Repetir la comprobación en Training, Shop, Online y, cuando se alcance
su ruta de JPG, Boot. Comparar el fondo, el indicador y la cobertura del
lienzo a 1280 × 720 lógico, más un control con 640 × 480. Si falta la
corrección, cotejar las trazas de admisión, destino, Lock y geometría del
mismo fotograma.

Validar el fondo de carga de PlayerCreator al entrar desde el menú y al
confirmar el ADN. En Windows y Linux, comprobar cobertura completa y una
sola pelota visible en 720p y con otra densidad de render. Confirmar la
vuelta al menú y el modo original de 640 × 480.

Confirmar dos inicios consecutivos con los ajustes de vídeo conservados,
la apertura de una partida después de reiniciar y el tiempo de guardado.
Registrar por separado la validación del mapa y la de los archivos.

En G04 y G08, cotejar la GPU registrada en cada modo y separar los fallos
de creación de pipeline de las transformaciones que actualizan constantes.
Medir la presentación y la cadencia sobre las pantallas reales en ambas
plataformas. Las lecturas de imágenes sin ventana cubren el dibujo y la
memoria de las superficies. La sincronía visible requiere el compositor
y el monitor.

En I02, confirmar que un primer plano con el mando ya conectado muestra
la inserción y el jugador habilitado. Verificar la misma secuencia al
reiniciar un modo. La aceptación manual incluye avanzar con teclado y
mando, crear un jugador y volver a abrirlo. En G06, comparar las vistas
de textura en juego, pista, repetición y transiciones con la opción
de diagnóstico desactivada y activada.

En I01, verificar con el receptor físico la primera pulsación en
`PRESS_START`, el paso al menú y la respuesta al reconectar después de
un cambio de modo. Comparar el estado de foco de la ventana, la detección
en SDL y la entrega al título antes de atribuir el bloqueo a Steam Input
o a un problema del mando. Mantener pruebas por separado con Xbox,
PlayStation y Nintendo y con el teclado conectado a la ranura uno.

En G05, medir durante una sesión qué materiales aún requieren generación
de código. Separar las sombras con comparación de profundidad, los mapas
de entorno y las texturas con transparencia por clave de color. Antes de
extender el catálogo, verificar los cambios de textura sin volver a
declarar el material y la coincidencia de color y alfa con la referencia.

En G07 y G08 comprobar las escenas reales que excedan el conjunto de cinco
superficies medido al inicio. Registrar por separado el tamaño de ventana,
la resolución interna, el límite de memoria de superficies y el código
Vulkan. Incluir los cambios entre menú, partido y repetición en las dos
plataformas. Un ajuste del tamaño interno debe conservar la preferencia
del usuario en disco.

En G01, medir el reparto de palabras de geometría y de estado en menú,
partido y repetición. R19 agrupa los índices, vértices, programas y
constantes. Conservar el orden de las barreras y el retorno al inicio de
la cola al migrar la configuración de materiales y superficies.

Para G02, medir las esperas del ejecutor y los avisos de pantalla por
separado. Comparar la entrega de órdenes con y sin la cola directa de R22
al cambiar de modo y al empezar una repetición. Revisar las notificaciones
de recursos y las correcciones de comandos antes de retirar sus lectores.

Para E05, observar la vuelta al menú desde la selección de Carrera en las
dos plataformas. Separar el cuadro de selección, los avisos de confirmación
y la pelota de carga al registrar qué elemento sigue visible o recibe foco.

Para G10 y E07, comparar el tiempo de presentación con el audio de cada
vídeo de Boot. Diferenciar la ruta de texturas de Menu de las superficies
de la introducción al evaluar una futura decodificación común de XMV.

Con los programas preparados de G04, medir por separado los aciertos en
disco y las compilaciones del controlador. Comparar en los dos sistemas
el primer partido y la primera repetición con la caché nueva y reutilizada.
Conservar el diagnóstico de mandos físicos en cada relevo de R12.

**13 de diciembre de 2026.** Priorizar la continuidad de superficies y presentación Vulkan, la respuesta del mando entre modos y el guardado completo del jugador. Seguir sustituyendo consumidores de comandos NV2A y dispositivos virtuales por rutas anfitrionas con pruebas aisladas en ambos sistemas. Los 27 puntos de lectura de mandos, las esperas monotónicas, el lienzo, parte de las mallas y los materiales ya tienen una ruta directa. Ver [resultados y límites de diciembre](PC-2026-12.md).

Verificar los semáforos por imagen con la capa de sincronización en Linux y medir el temporizador en sesiones de juego de ambos sistemas. Antes de sustituir la espera del título hay que comprobar el orden entre finalización de la imagen, reloj de simulación, consultas de audio y cambio de modo.

## Plan de referencia de noviembre

**Orden actualizado el 19 de noviembre de 2026.** El usuario priorizó CPU, gráficos y audio y después pidió avanzar los cambios de modo y la reconstrucción. Las unidades activas son C01/T01, S06, G06–G08 y A05. Los casos pendientes de controles se mantienen en el inventario. [Resultados y alcance por equipo](PROGRESS.md#cpu-gráficos-y-audio)

La revisión verificó la procedencia de la generación, el dibujo Vulkan y el orden de tramas de audio en los dos sistemas. También verificó la presentación de una imagen sintética tras redimensionar, minimizar y restaurar y la salida de reserva waveOut en el PC Windows de pruebas. A05 requiere comparar muestras de referencia y medir latencia. [Validación por caso](VALIDATION.md)

El corte de S06 y G08 ya verificó los relevos sintéticos por los nueve destinos con ventana persistente y siete escenarios por plataforma. T01 verificó desde cero el runtime nativo y los nueve programas sintéticos en ambos equipos. El cierre requiere las transiciones del juego y la construcción de los módulos del título. [Resultados de reconstrucción y cambios de modo](PROGRESS.md#reconstrucción-nativa-y-cambios-de-modo--19-de-noviembre-de-2026)

**Primera migración propuesta en noviembre para entrada directa de un jugador en el Menú.** En la base existían la lectura SDL3, el modelo de acciones y el selector de familia. Sin embargo, al pulsar un botón el juego recibía un informe reconstruido de mando Xbox a través de OHCI. Ese tramo tiene un productor y una salida identificados. Se puede comprobar una pulsación desde ambos extremos antes de tocar los tiempos del partido o las partidas guardadas.

## Primer corte ejecutable de noviembre

| Paso | Cambio y archivos de partida | Evidencia necesaria para pasar al siguiente |
| --- | --- | --- |
| 0. Fijar referencia | Tomar la base pública de [AUDIT](AUDIT.md), hashes de los trabajadores y de la imagen Menu admitida. En la consola portátil Linux y el PC Windows de pruebas ejecutar un fixture de entrada aislado, con el mismo perfil y eventos. | Registrar equipo, build, foco, número de jugador y secuencia de pulsar, mantener y soltar Confirmar, Cancelar y dirección. La evidencia estática ya reunida sirve para seleccionar la base. |
| 1. Localizar al lector real | Seguir `input_host.c::poll_once`, `xinput_device.c::xbox_InputGetState`, `usb_gamepad.c::usb_gamepad_report` y la lectura del informe en Menu. Usar el C generado, identidades del XBE y referencias cruzadas para fijar el primer consumidor que decide una acción. | Identificar dirección/función, contrato de flancos, repetición, foco y jugador, con resultado de referencia para tecla y pad. Si no se puede demostrar el consumidor, la implementación espera y se registra el dato faltante. |
| 2. Exponer estado PC | En `vendor/xboxrecomp/src/input/input_host.{c,h}` y `native-linux/src/{controls,controller_actions}.c`, exponer la muestra previa a su empaquetado Xbox. Entregar a Menu el estado del jugador, acción y transición. Conservar una única lectura física y el orden de eventos. | Un fixture con valores de ejes, pulsación mantenida, desconexión y pérdida de foco produce las mismas acciones una sola vez en cada sistema. Comprobar posición y etiqueta después del remapeo. |
| 3. Conectar solo ese consumidor | Integrar el punto identificado en Menu mediante el mecanismo específico de imagen de `native-linux/pipeline.py` y `native-linux/CMakeLists.txt`. Alimentar las acciones del jugador desde la muestra PC. Mantener una configuración privada de comparación mientras existan consumidores antiguos. | Comparar secuencias de acciones con la referencia. El mismo fixture funciona deshabilitando la entrega de informes OHCI al consumidor migrado. Instrumentar las dos rutas para detectar eventos duplicados. |
| 4. Validar la entrada normal | Builds nativos de ambas plataformas. Probar el contrato de foco/remapeo fuera del juego y presentar al usuario ambas versiones para el mismo recorrido de menú. | El usuario confirma que una pulsación mueve una sola vez, Cancelar vuelve al nivel correcto y el glifo coincide. Registrar hash de ambos binarios, captura o resultado por dispositivo y ausencia de lecturas de informes por ese consumidor. |
| 5. Extender y retirar | Convertir navegación y conexiones por puerto, Game, pausa, Training, las restantes imágenes y la vibración por separado. Identificar posibles consumidores USB ajenos al pad. | Para retirar OHCI globalmente se exigen los cuatro puertos aplicables, desconexión y regreso entre modos, vibración y cero accesos MMIO/informes sintetizados en las nueve imágenes o exclusión documentada de la imagen. |

El paso 4 cierra un corte de I02. La retirada completa de I02 requiere el paso 5. Un consumidor de menú puede funcionar de forma nativa mientras otros componentes de ese mismo proceso todavía inicializan USB.

El adaptador ya se integra en las tres lecturas de Menu para el XBE admitido. Reemplaza los dos valores que consume el cálculo original de pulsaciones. OHCI sigue proporcionando la conexión y los demás controles. Los resultados y el punto pendiente de aceptación están en el [registro del primer corte](PROGRESS.md#primer-corte-de-i02--confirmar-y-cancelar-en-menu).

## Orden de integración

| Fase | Resultado al salir |
| --- | --- |
| 0 · Referencia | Baseline y mapa de llamadas por imagen, fixture de entrada y registro bilateral. T01 fija insumos antes de cambiar el generador. |
| 1 · Entrada | I01–I03 y primer consumidor, después contextos y vibración en los demás modos. I04 puede avanzar en resolución de etiquetas antes de que esté disponible la ruta de dibujo final. |
| 2 · Servicios y recursos | Acceso por ID a datos de solo lectura antes de migrar guardados. Esquema de transición con muestras reales. Catálogos de mallas, audio y vídeo con fuentes privadas. |
| 3 · Simulación y producción de escena | Identificar decisiones, contactos, poses y cámaras con tick y propietario. Extraer servicios de tiempo, orden y entrada antes de modificar cadencias. |
| 4 · Gráficos y audio | Conectar materiales, mallas, voces y efectos a los extremos Vulkan/PCM existentes. Retirar cada consumidor de comandos NV2A, MCPX y AC’97 con su prueba negativa. |
| 5 · Retiro del runtime | Completar conversiones de ABI, memoria, kernel y transporte de modo. Quitar del producto las bibliotecas o alternativas todavía alcanzables que simulen la consola. |
| 6 · Modernización y aceptación | Completar 4K, frecuencias, fidelidad gráfica/sonora, mandos y modos. Registrar alcance del servicio de red. Repetir validación integral con ambas distribuciones finales. |

## Unidades de trabajo

El corte Linux de S04/S05 admite el layout generado por Windows y ejercita la publicación POSIX con datos sintéticos. El cierre de ambos subsistemas conserva sus criterios de integración y validación V08. [Evidencia del corte](PROGRESS.md#guardados-importados-en-linux--12-de-diciembre-de-2026)

Cada fila se lee junto a la ficha **del mismo ID** en [SUBSYSTEMS](SUBSYSTEMS.md), que fija archivos afectados, entradas, API candidata, complejidad, riesgo y condición de cierre. Las dependencias siguientes son por entregable: disponer del contrato observado de una unidad permite comenzar otra antes de retirar su capa heredada. P0 fija referencia o desbloquea el primer corte, P1 elimina una dependencia necesaria y P2 amplía cobertura o modernización. Los códigos V remiten a [VALIDATION](VALIDATION.md). Los símbolos sin prefijo de directorio están localizados en la ficha correspondiente.

| ID | Prioridad | Necesita antes | Entregable y prueba de salida |
| --- | --- | --- | --- |
| T01 | P0 | Base pública y originales locales | Congelar cadena XBE→C→compilador y manifiestos. Reproducir los nueve módulos y el propietario. Separar variación del compilador de instrucción faltante. V01/V03/V13. |
| T02 | P0 | T01, dos manifiestos de paquete | Mantener las prestaciones sincronizadas en `FEATURES.json` y cerrar sus pruebas funcionales antes de publicar. Comprobar en la ficha de RecompLauncher que el nuevo paquete figura con Straight to Game. V01/V13. |
| C01 | P0 | T01 | Auditar destinos e instrucciones alcanzables en cada modo. Corregir generación por casos, regenerar y verificar la misma referencia en dos compiladores. V03/V07. |
| I01 | P0 | Base T01 y referencia de dispositivo | Entregar una muestra SDL por jugador, actividad, foco y posición física, anterior al informe Xbox. V04. |
| I03 | P0 | I01, transición de contexto comprobada | Dar al menú y a la pausa el contexto correcto y conservar diferencias entre acciones, teclas y etiquetas al guardar/reabrir. V04/V09. |
| I02 | P0 | I01, primer contexto I03 | Comprobar en hardware las seis operaciones de puertos nativos, el estado y la vibración. Contrastar cada cambio de modo con y sin inicialización OHCI antes de retirar la compatibilidad. V04/V07/V13. |
| I04 | P1 | I01/I03, consumidor UI; G06 para cierre visual | Resolver glifos por vínculo aplicado, sustituir las cargas XPR del HUD y verificar las tres familias y el modo manual. V04/V05. |
| R01 | P1 | T01 | Conservar el lector XDVDFS y la instalación verificada. Versionar el nuevo catálogo local y comparar instalación/traslado/cancelación en ambos SO. V02. |
| R02 | P1 | R01 | Inventariar WAD, PAK, PML y archivos comprimidos por consumidor. Crear lectura local reproducible y permitir retornar a originales. V02/V10. |
| S04 | P1 | R01/R02, consumidores de archivos identificados | Sustituir primero lectura del disco por ID y después rutas de usuario y caché. Probar reglas de nombres, errores de espacio y volúmenes. V02/V08. |
| S09 | P1 | C01 y vectores de integridad de referencia | Identificar llamadores reales y reemplazar cada verificación pendiente por una operación comprobada también con datos alterados. V03/V08. |
| S05 | P1 | S04 y contratos de integridad utilizados | Publicar una nueva generación atómica de la partida, recuperar ante corte y cargar formatos previos. V08. |
| S07 | P1 | S04 y catálogo de ajustes consumidos | Resolver idioma, vídeo y perfil de sesión en preferencias de PC. Probar persistencia/reubicación y retirar lecturas EEPROM convertidas. V02/V08. |
| R03 | P1 | R02, capturas de los productores | Convertir mallas, paletas, texturas por mip y clips. Validar atuendos, LOD y materiales frente a fuente. V05/V07/V10. |
| R04 | P1 | R02/R03 y S04 | Emitir desde el validador compartido la misma vista congelada de tenistas para los dos lanzadores. Verificar precedencia, rechazo y vuelta al original. V10. |
| S06 | P1 | Muestras válidas por transición; S04 y retiro de C04 para cierre total | Leer campos de estado, migrar primero Menú→Exhibición, completar el grafo, retirar página/firmware después de validar todos los lectores. V09/V13. |
| E01 | P1 | Contrato de S06, paso base observado en S03 | Registrar tick, reglas y transiciones en un objeto de sesión por modo. Partido mínimo con resultado y retorno. V07/V09. |
| E02 | P1 | E01 y reloj de simulación observado | Conservar integrador y correcciones. Validar contacto y trayectoria a igual tick en ambos SO; después eliminar lecturas del reloj Xbox de esa ruta. V07/V11. |
| E03 | P1 | R03, E01/E02 | Conectar poses e impactos con dueño y tick a mallas nativas. Cerrar tenistas y público por separado. V05/V07. |
| E04 | P1 | E01/E02, estado y referencias de IA | Obtener llamadores, semilla si existe y salidas por dificultad antes de modificar. Cerrar con comparaciones de decisión o distribuciones repetidas. V07. |
| E05 | P1 | R02 y entradas de UI identificadas | Inventariar bytecode declarativo/dinámico y callbacks. Convertir una escena con su foco y orden de eventos, retirar la dependencia por escena. V04/V09. |
| E06 | P1 | E02/E03 y cámara identificada | Exponer muestras de repetición con origen, tiempo y vista. Conservar los cortes, cámaras múltiples y restauración de viewport. V05/V07/V09. |
| E07 | P1 | R02, referencia de XMV, reloj A/V | Migrar decodificación, bucles y eventos de vídeo. Comparar cuadros, color y audio y la vuelta al menú tras saltar el clip. V06/V09. |
| A04 | P1 | R02 | Comprobar las cinco pistas instaladas al cambiar de modo y al volver al menú. Levantar catálogo cue→banco→codec→clip con idioma, variantes, bucles y frecuencia de muestra. V06. |
| A05 | P1 | Evidencia PCM de referencia | Conservar las salidas nativas y publicar un contrato de PCM medible con tonos patrón y contador de muestras. V06. |
| A02 | P1 | A04/A05 | Implementar voces, prioridades, streaming y pitch por muestras. Comparar estados/PCM al límite de buffer. V06. |
| A03 | P1 | A02 y referencia de efectos del original | Reconstruir los efectos efectivamente usados y verificar respuesta, mezcla, canal y cola de cada uno. V06. |
| A06 | P1 | Inventario de llamadas y A02 | Quitar dependencias DirectSound por llamador. Identificar las funciones simplemente enlazables en cada producto. V06/V13. |
| A01 | P1 | A02–A06 con consumidores convertidos | Enrutar notificaciones del título a comandos de sonido PC y retirar MCPX/AC’97 y sus IRQ en los workers cubiertos. V06/V13. |
| G08 | P1 | T01 y ventana de referencia | Comprobar con el usuario la selección del último fotograma terminado en repeticiones y relevos. Medir el intervalo visible, el cierre y el cambio de tamaño. V05/V09. |
| G06 | P1 | R02/R03 y G08 | Subir imágenes de PC con ID y vida explícita. Separar recursos fijos, vídeo dinámico y texturas producidas por otro pase. V05. |
| G03 | P1 | R03, G08, poses E03 para tenistas | Emitir índices, disposición de vértices y transformaciones por familia de malla, con proyección cotejada. V05. |
| G04 | P1 | G03 y corpus observado de programas | Validar en ambos sistemas los programas de disco preparados en R11. Cubrir las variantes de puntos y las que modifican constantes. Eliminar traductor y fallback por familia probada. V05/V13. |
| G05 | P1 | G04/G06 y catálogo de materiales | Materiales de red, piel, ropa, pelo, sombras y UI con Z, stencil, alpha y orden contrastados. V05/V10. |
| G07 | P1 | G03/G05/G06/G08 | Reemplazar superficies y alias por pases explícitos, probar tamaños internos, VRAM y combinaciones de AA. V05/V11. |
| G10 | P1 | E07/A05, G06/G08 | Componer vídeo en una textura nativa con el mismo recorte, espacio de color y sincronía. V05/V06/V09. |
| G01 | P1 | G03–G08, G10 y consumidores UI/repetición cubiertos | Pasar de draws de escena a Vulkan sin decodificar el ring NV2A. Auditar cada productor, también cargas y pantallas de error. V05/V13. |
| G02 | P1 | Consumidor directo USA y productores G01 identificados | Separar producción, señal del reloj y finalización de GPU. Retirar el espejo de dirección y las interrupciones solo tras identificar a los lectores. Verificar la vida de cada recurso en vuelo y medir los relevos en partida. V05/V11/V13. |
| C02 | P1 | C01, frontera de servicio conocida | Reemplazar ABI, TLS invitado y stack en una familia a la vez. Validar retorno y limpieza aun ante error. V03/V13. |
| C03 | P1 | C01/C02, vectores matemáticos de referencia | Extraer estado x87/MMX/SSE a tipos y operaciones nativos por consumidor, con tolerancia y redondeo acordados. V03/V07. |
| S01 | P1 | Lista de importaciones C01, interfaces tipadas C02 | Sustituir objetos y servicios por grupos. Instrumentar cada ordinal hasta retirar su último consumidor. V03/V13. |
| S02 | P1 | Contratos de S01 y orden de productores observado | Reemplazar planificación de CPU única, esperas y suspensión por dependencias y colas nativas. V03/V11. |
| S03 | P1 | Relojes observados E01 y orden S02 | Separar reloj monotónico, deadlines, simulación, audio y pantalla. Retirar TSC de consola, VBlank/IRQ/DPC usados como temporizador. V03/V06/V11. |
| S08 | P2 | S02/S03, integridad S09 y contrato de red identificado | Verificar primero LAN entre equipos, luego alcance real de autenticación/servicio online. Registrar impedimentos externos por separado. V12. |
| C04 | P1 | Consumidores de VA/MMIO identificados en C02, S01, G01/G02, A01 e I02 | Eliminar regiones y trampas por propietario. Sustituir los datos de arranque XBE con recursos convertidos y retirar el último acceso en los nueve módulos. V03/V13. |
| G09 | P2 | E02/E03/E06, G01/G02/G08 y S03 | Producir estados visuales entre pasos medidos y evaluar 90/120 o desbloqueado solo cuando se sostenga la física, la sincronía y la cadencia. V07/V11. |

**Paralelización.** Una vez fijada la referencia, se pueden caracterizar los bancos de sonido, construir el corpus de recursos y trabajar en los fixtures de entrada en archivos distintos. Poses y shaders pueden avanzar a partir de una versión fijada del contrato de malla. Serializar cambios a `main.c`, al generador, a los parches del SDK Windows y a los relojes/esperas compartidos. Integrar cada corte en los dos hosts antes de retirar su alternativa.

**Fin del plan.** Repetir la matriz funcional de principio a fin sobre los binarios distribuibles, con el juego a cargo del usuario. La etiqueta de port nativo completo exige todas las unidades aplicables y V13 cerradas. Si 120 FPS o un servicio online quedan sin demostrar, registrar el alcance pendiente sin convertirlo en una prestación verificada. [Métricas y siguiente acción](PROGRESS.md)
