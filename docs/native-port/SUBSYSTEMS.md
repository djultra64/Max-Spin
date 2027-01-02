# Inventario de subsistemas

## 2027-01-01 · Correcciones locales posteriores a 0.4.0

| Subsistema | Ruta compartida | Alcance |
|---|---|---|
| Mallas | pc_mesh_upload.h, pc_match_vk.inc | Expansión de índices en Raphael. Los demás adaptadores conservan su ruta. |
| Preparación | portable/shader_cache.py, pc_prepare_shaders.c, pc_court_presets.h | Materiales locales, estados de dibujado y caché del controlador. |
| Repeticiones | nv2a_between.inc, pc_frame_queue.c | Inicio sin adelantar la espera. FRAME-OUTPUT incluye intermedias y FRAME-PACING cuenta originales. |
| Exhibición | menu_selector.c, selector/lists.py, pc_selector.inc | Equipos de uno o dos miembros, metadatos de las dos categorías y caché del selector v2. |

La geometría aún se alimenta del traductor del juego. El catálogo se genera
desde los archivos locales y la preparación no elimina esa dependencia.

## 2027-01-01 · Candidata 0.4.0 de Exhibición y paquetes v2

La ruta compartida pasa por exhibition.py, character_packages.py, athlete_delta.py,
local_textures.py, selector_roster.py y selector/lists.py. roster_cache.py
mantiene una instantánea local. Linux construye una vista temporal sobre la
interfaz preparada. Windows autentica el índice y los archivos MSCHAR2 en cada
proceso y permite lectores simultáneos de archivos RUI del disco. El listado
se dibuja con Vulkan. Las posiciones y los glifos conservan las acciones
lógicas del sistema de controles.

El supervisor de Windows crea handoff junto a characters. page_io_windows.h
acota la espera ante bloqueos de archivos. image_handoff_windows.c mantiene
la escritura exclusiva y la sustitución atómica dentro de handoff.
tools/pack_release.py comprueba las versiones GLIBC de bin y portable-runtime
con readelf antes de emitir el manifiesto de Linux.

creator_parts.py relaciona el modelo neutro y el local por coordenadas UV.
local_meshes.py resuelve las huellas en tres archivos del creador. El lector
solo admite el tramo de tipo -4 en los dos niveles de geometría.

## 2027-01-01 · Tenistas y presentación de la pista, prueba 06

menu_edges.intro_bar modifica únicamente Scenes/InGameIntro.geom dentro de la
vista temporal de MatchIntro.ruirr. El perfil de RecompLauncher abre
{data}/characters. tools/pack_athletes.py usa la carga y composición compartidas
para generar archivos individuales y un conjunto con las carpetas numeradas
en la raíz. La activación se produce al iniciar una sesión nueva.

## 2027-01-01 · Selector A de Exhibición, prueba 05

lists.py prepara un índice privado con los recursos RUI, los atributos de cada
perfil y los paquetes del validador común. selector_roster.py verifica su
identidad antes de abrir la vista temporal. menu_selector.c resuelve las
acciones de cada lado y transmite la selección a pc_selector.inc. El pase
Vulkan usa pc_selector_shaders.h para el fondo y ambas listas, con una
categoría común de comparación. Al abrir un diálogo se oculta el pase.

## 2027-01-01 · Bordes de los menús de Exhibición, prueba 04

menu_graphics_scene.py prepara el video del menú principal junto a su cabecera
de recursos verificada. menu_edges.py ajusta 34 franjas de título, 17 planos de
fondo y la posición del video de estadio. selector_roster.py aplica ambos archivos
RUI a la vista temporal de la prueba de Linux antes de iniciar el menú.
El shader de la selección deja de duplicar los extremos de las franjas.

## 2027-01-01 · Selección de tenistas B, prueba local de Linux

`menu_selector.c` adapta los cambios de selección y la confirmación.
`selector_roster.py` conserva los registros originales del catálogo y añade
nombres, carpetas, trajes y entradas de base de datos en una vista temporal. El
directorio `native-linux/tools/selector` contiene el esqueleto de poses, la
preparación de la biblioteca y el renderizador Vulkan de retratos.
`pc_selector.inc` recibe una instantánea del menú, precarga las texturas iniciales
y compone la fila, las placas y los bordes en el lienzo de presentación.

## 2027-01-01 · Cola, señales y presentaciones de Game, revisión 10

- `native-linux/tools/launch_match.py` comprueba el índice local, recupera
  módulos de fragmentos desde el material privado de la instalación y prepara
  los vértices antes de lanzar el menú. El índice de combinaciones aprendidas
  se conserva mientras coincidan formato, versión y suma de comprobación.
- `MatchScene.cmake` y `pc_match_execute.inc` emiten y consumen barreras,
  avisos, cierre y presentación, cambios de fila y bloques de constantes.
- `pc_commands.c` y `pc_command_batch.inc` guardan avance, referencia y trabajo
  pendiente en PC. La reanudación respeta el límite de la publicación en curso,
  incluso al perder un banco o volver exactamente al comienzo del anillo.
- `pc_match_fifo.inc` copia cabeceras y argumentos de las listas indirectas en
  el momento de usarlos. La lectura directa del observador se conserva para diagnóstico.
- `pc_frame_dispatch.inc` y `pc_frame_queue.c` entregan peticiones al hilo del
  reloj. El modo privado de `nv2a_flip.c` separa los índices de presentación del
  registro de superficie y mantiene las esperas nativas de cada sistema.
- `pc_program_catalog.inc` prepara los planes al importar la biblioteca. Solo
  las cargas parciales y los lectores que solicitan instrucciones materializan filas.
- `d3d8_vk.c` admite dos cuadros en vuelo por defecto para el partido. El
  segundo juego de búferes requiere 132 MiB adicionales. Cada cuadro dispone
  de comandos de reserva para adelantar el renderizado durante una espera.
  `RECOMP_FRAMES_IN_FLIGHT=1` mantiene disponible la comparación con un cuadro.
  La reserva de geometría pasa de 1.024 a 2.048 entradas de 32 KiB.

## 2027-01-01 · Lotes de PC y texturas Vulkan, revisión 9

- `pc_command_batch.inc` alterna dos bancos de 2 MiB. Los productores
  consolidan tramos bajo el bloqueo de publicación. El consumidor conserva
  el banco de lectura hasta la siguiente adquisición. El salto al inicio
  separa dos tramos. `MAXSPIN_NATIVE_BATCH=0` desactiva la copia.
- `pc_match_fifo.inc` y `nv2a_pb_scan.c` usan el mismo origen para
  cabeceras, valores escalares, registros de escena y bloques de atributos.
  `xbox_memory_layout.c` espera el acuse antes de cambiar de banco.
- `match_assets.inc` usa las tablas DEFLATE del flujo de Game, resuelve
  distancias solapadas y conserva los bits pendientes al volver al lector.
- `pc_texture_pages.inc` comparte hasta 16 bloques de 2 MiB entre imágenes
  de muestreo óptimas de hasta 512 KiB. Respeta el tipo y la alineación de
  memoria y las asignaciones dedicadas del controlador. Solo se libera un
  bloque al retirar su última imagen. Los destinos de renderizado conservan
  su propio presupuesto.
- `pc_frame_queue.c` informa del pico de entrada de intervalo 2 en
  `ring=entry`, sin desplazar el primer corte de juego ni el de repetición.

## 2027-01-01 · Pistas de animación y señales, revisión 8

- `match_tracks.inc` reconstruye el cuarto componente de cada cuaternión
  desde tres enteros de 16 bits. Interpola por el arco corto y respeta la
  precisión indicada por el llamador. Valida límites, alineación, solapamientos
  y orden de padres. Ambas paletas parten de la matriz base del padre.
  La traslación hereda su escala y la paleta ajustada aplica los factores del actor.
- `match_signals.inc` mantiene 4.096 entradas atómicas. El identificador,
  la dirección inicial y el paso distinguen las generaciones y el orden de
  consumo. Cada paso se publica por separado para que una espera tardía
  siga siendo visible. `fence_guest_hooks.c` dirige los cambios al estado
  de PC mientras la señal pertenezca a esa entrega.
- `pc_match_fifo.inc` y `pc_match_execute.inc` reconocen los cuatro pasos.
  `pc_scene_sync` concentra la interacción con los consumidores que aún
  observan el dispositivo compatible. Una entrega parcial conserva el orden
  de lectura y los cambios posteriores a la publicación.

## 2027-01-01 · Cola y reloj de partido, revisión 7

- `match_delivery.inc` administra cuatro grupos acotados de memoria de PC.
  El productor adquiere una entrada libre, termina la copia y publica su
  generación. Solo el consumidor de esa generación puede ejecutar y liberar
  la entrada. La clave no contiene punteros. La capacidad total de datos es
  de unos 52 MiB. La presión de la cola conserva la entrega en línea dentro
  de la reserva comprobada. `MAXSPIN_NATIVE_QUEUE=0` permite comparar las rutas.
- `match_scene.c` captura el tramo intercalado del primer flujo cuando
  coincide el objeto, el paso y la reserva. `pc_match_execute.inc` limita
  la vida de la copia al dibujo. Antes de leerla, `upload_vertex_stream`
  verifica la disposición activa completa y todos los índices. Las entradas
  inmediatas conservan sus valores actuales. `[PC-VERTICES]` mide el uso.
- `pc_match_fifo.inc` conserva el orden de las claves entre las señales
  y comandos anteriores. Las entregas parciales esperan ambas palabras.
  `[PC-QUEUE]` registra la carga útil, los bytes de control, la presión,
  las referencias vencidas y las entradas pendientes al cierre. `behind`
  separa las anteriores a la última generación leída de su grupo.
- `pc_commands.c` vuelve a mirar el contador con pausas breves al terminar
  una ráfaga en x64. Un límite de iteraciones y otro de 24 µs acotan esa
  fase. El reposo periódico no vuelve a activarla. El aviso del sistema
  se conserva en Windows y Linux.
- `pc_frame_queue.c` admite una imagen íntegra en el primer corte marcado
  de una reacción, cortinilla, entrada o repetición de una sola vista.
  Exige intervalo dos, cola vacía, pantalla visible, solicitud y reloj
  confirmados, de uno a tres pulsos de retraso y un pulso real de hasta
  12,5 ms de antigüedad. No modifica el contador de pulsos. El siguiente
  objetivo permanece dos pulsos por delante. Excluye el juego en vivo,
  cuadros retenidos y etiquetas mixtas. `[FRAME-CUT]` cuenta aplicaciones.
  Los campos `opens_ns` y `reads_ns` suman las operaciones de todo el proceso
  completadas entre peticiones y pueden solaparse con el renderizado.

## 2027-01-01 · Imágenes y caché de pipelines, revisión 6

- `MatchScene.cmake` comprueba 44 funciones de Game USA. Se añadieron
  `001A8800`, `001A8A80`, `001A9660`, `001AC6A0`, `001AF570` y `001B6250`.
  Los comandos de imágenes, recortes y borrados se ejecutan solo al recibir
  todos sus datos. Se reflejan en `attachments` y `clears` de `[PC-SCENE]`.
- `pc_attachments.h` define los destinos y las vistas. `pc_attachment_import.h`
  y `pc_view_import.h` convierten los formatos de entrada. El destino de
  profundidad de 16 bits y las vistas de 24 bits con stencil se distinguen
  de los destinos RGB565 y RGBA8. La densidad del raster se decide aparte.
- `pc_match_prepare.inc` publica hasta 256 combinaciones inmutables de estado
  y de identidad de shaders. La escritura utiliza el trabajador de caché
  y un reemplazo atómico. El índice comprueba versión, tamaño, semilla,
  integridad y campos de estado. Cada módulo se valida por separado.
  La caché binaria del controlador permanece local a la GPU y al driver.
  `MAXSPIN_VK_PREWARM=0` desactiva el aprendizaje y la lectura del índice
  para comparar. `[PC-WARM]` indica la carga y el guardado.

## 2027-01-01 · Productores y materiales de PC, revisión 5

- `MatchScene.cmake` comprueba la identidad de 38 funciones antes de insertar
  los interceptores de Game USA. `match_scene.c` valida rangos, bloques,
  límites de primitiva, materiales, capas y estados de muestreo.
- `pc_match_fifo.inc` retiene publicaciones incompletas. `pc_match_execute.inc`
  aplica cada grupo de escena en orden. Los contadores de `[PC-SCENE]`
  distinguen enlaces por ID y cargas de código, superficies, capas y samplers.
- `portable/shader_cache.py` prepara el índice privado de programas junto con
  SPIR-V. `pc_program_catalog.inc` compara el contenido completo y comprueba
  los cambios de base y las sustituciones parciales al enlazar los programas.
- `pc_surface_import.inc` adapta el estado al plan de `pc_surface_plan.h`.
  `pc_match_fragment.inc` genera el shader a partir de las operaciones
  tipadas. `pc_match_vk.inc` controla las pasadas y los estados dinámicos de
  Vulkan. El filtro de contornos conserva la exclusión de los tenistas.
- El SSAA 2×2 cubre la escena completa. La mejora adicional de transparencias
  con recorte de alfa requiere una reducción exacta a la mitad y materiales
  compatibles. Super xBR sigue limitado a los sprites seleccionados del menú.

## 2027-01-01 · Cálculo de pose y entrada de vértices, revisión 4

- `MatchScene.cmake` verifica las funciones originales de Game USA antes de
  introducir las ramas en los derivados privados. Las entradas no se editan.
- `match_scene.c` resuelve los padres en orden, con transformación de escena
  en la fila cero y raíz en la primera. Conserva las ramas de la jerarquía,
  las asignaciones vacías y la última escritura de un destino repetido.
  `000643E0` compone la pose normal y `00060190` vincula los controladores.
  `000793D0` y `000797F0` preparan la paleta completa. `000735D0` calcula
  puntos ponderados y `00074520` entrega la paleta de la malla.
- `001B26B0` resuelve hasta 16 atributos. La reserva de `001B4CD0` tiene
  en cuenta el tamaño de los índices y el límite del asignador. Los programas
  de `001AB230`, `001AB290`, `001AB300` y `001AB4C0` se publican por
  registros de PC en los casos reconocidos.
- `pc_vertex_transform.h` valida que cada fila acumulada proceda de la
  influencia correcta antes de sustituir los accesos relativos. Rechaza la
  fusión si se modifica un componente que ya consumió la proyección.
  `pc_match_vertex.inc` mantiene 256 entradas con comparación del programa
  completo y de su posición de inicio antes de reutilizarlo.

- `MaxSpin-ShaderPrep --prepare-match` compila la ruta de PC a SPIR-V sin
  abrir el juego. La preparación compartida lo elige al instalar con
  `MAXSPIN_VK_MATCH=1`. La caché de referencia se mantiene separada por una
  etiqueta de compilador. El proceso de dibujo puede reutilizar la misma
  entrada en distintos slots. Las variantes de puntos usan otro prólogo.

## 2027-01-01 · Interceptores compartidos de Game, revisión 3

- `MatchScene.cmake` comprueba las funciones USA por SHA-256 y trabaja en
  la carpeta de compilación. Los originales privados permanecen intactos.
- `match_scene.c` recoge actor y malla por hilo, cámara aplicada, flujo cero
  y cuatro objetos de textura antes de la preparación del dibujo. Conserva
  el dispositivo, la reserva y la publicación de Game.
- `001B4CD0` entrega hasta 1004 índices de 16 bits, con relleno para el
  último índice impar. `001AB010` envía bloques de 4, 8, 12 o 16 palabras.
  El retorno `00074581` identifica una matriz de hueso de tres filas.
  `001A91C0` entrega enlaces lineales, enlaces sin tamaño lineal y bajas
  de textura en las cuatro etapas.
- `pc_scene.h`, `pc_match_fifo.inc` y `pc_match_execute.inc` separan los
  registros de escena de los métodos restantes. El lector espera el final
  de cada registro y descarta un fragmento pendiente si cambia el cursor.
- `nv2a_between.inc` deja de diferir los originales de una toma que ya
  perdió imágenes y dejó de interpolar. `between_turns.c` reproduce esa
  secuencia y comprueba la recuperación de la siguiente repetición.

## 2027-01-01 · Entrada del renderizador experimental, revisión 2

- `pc_match_fifo.inc` lee cabeceras y argumentos, conserva paquetes partidos
  por PUT, limita las lecturas a la ventana contigua y sigue saltos, llamada y
  retorno. Una espera solicitada en mitad de un paquete se aplica al terminarlo.
  Sigue vigente el límite de saltos y se respeta la observación de cada palabra.
- `pc_match_execute.inc` escribe los registros del partido, las mallas, los
  materiales y los destinos. Comparte con el envío por bloques las tablas de
  texturas y materiales. Los registros sin consumidor se anotan en el inventario.
  Los efectos de inicio y fin de dibujo, informe, copia y presentación son comunes.
- `pc_match_vertex.inc` analiza las dos operaciones por instrucción y las
  máscaras de escritura. Una carga nueva o un cambio de inicio invalida el
  programa. Los cambios de constantes conservan el código. El evaluador ordenado
  se usa para programas que escriben constantes y ante fallos transitorios.
  La ruta de Game omite el catálogo previo de vértices preparados.
- `pc_match_fragment.inc` interpreta entradas, productos, destinos y mezcla
  final. Genera los materiales dinámicos incluidos los recortes de alfa. El
  programa de fragmento se puede reutilizar con distintos valores uniformes.
  `pc_shader_text.h` rechaza las fuentes que desbordan el búfer.

## 2027-01-01 · Renderizador experimental de Game

- `native-linux/src/main.c` limita la selección al módulo de partido en los dos sistemas.
- `d3d8_vk_helpers.inc` conserva las vistas de color y profundidad y las etiquetas
  de cada dibujo en la lista ordenada de órdenes. Las etiquetas de actor y de
  repetición solo se usan para los contadores.
- `pc_match_vk.inc` controla los pases, los pipelines, los descriptores y los dibujos.
  La caché distingue programas, disposición de vértices, topología, formatos y
  mezcla. Cada dibujo fija descarte de caras, sesgo, profundidad y esténcil,
  incluso si reutiliza un pipeline. La transparencia conserva el orden de envío.
- `d3d8_vk_between.inc` usa las vistas de la imagen intermedia. El empaquetado de
  profundidad, la curva de color y la reducción de resolución también admiten
  renderizado dinámico. La presentación y el intercambio de imágenes siguen
  compartidos con los otros módulos.

**S07 / G08 · Interpolación.** En ambos sistemas `graphics_settings.c` y
`portable/install.py` guardan la opción en `graphics.ini`. `render_config.c`
lee la copia de sesión y registra la selección efectiva tras consultar
`TOPSPIN_INTERP`. `native_graphics.c` compara esa selección con la elegida
para el próximo arranque. El menú conserva el control 226 y el valor 248
de la escena v5. Las flechas de la antigua fila del límite cambian la
interpolación. El límite sigue en 60 FPS.

**G08 / E06 · Cadencia.** En ambos sistemas, `nv2a_between.inc` decide si
cabe otra imagen antes de la original. Conserva la identidad de la solicitud
y su plazo inicial. El planificador omite la entrega intermedia si pierde
esa identidad y deja de esperar la finalización de la GPU para medir pasos
descartados. `nv2a_between_hold.h` limita la entrega al siguiente pulso real.
`d3d8_vk_scanout.inc` valida los tiempos de cada pantalla y descarta las
predicciones si detecta frecuencia variable. El ritmo de simulación de E06
se mantiene independiente de las imágenes añadidas por G08.

`between_output_ready` consulta la decisión de `reduce_make` para el
dispositivo y la de `reduce_image` para el tamaño de salida. La imagen
intermedia, tanto por separado como en pareja, solo usa un filtro ya
preparado o una ruta que `window_blit` puede ejecutar sin reservarlo.

`between_return` sigue la salida de una repetición que cedió el turno
al primer original de un partido. Comprueba el turno, la pantalla y la
recepción del original previo. `pc_vk_live_part` aprovecha dos buffers
de comandos de la repetición para enviar una vez el dibujo ya grabado.
La adquisición de imagen, el semáforo de ventana y el fence final siguen
en la presentación normal. No se conserva una lista de mallas en el partido.

`main.c` publica en `pc_vk_display_mode` la fracción activa de SDL3 o
de la ruta Win32. `pc_scanout_lock.h` comparte la tolerancia de 0,25 %
del período de 60 Hz. Si el período conocido supera ese margen, el
renderizador descarta nuevas parejas, incluso al recrear la cadena.
`between_window` sigue comprobando por separado si un original pendiente
conserva una ventana válida. La selección de MAILBOX, IMMEDIATE o FIFO
se mantiene independiente.

`pc_vk_display_output` identifica la salida por el monitor Win32 o el
identificador de SDL. La generación del reloj invalida los tiempos incluso
al redimensionar. `between_recover` exige otra salida conocida, refresco
fijo próximo a 60 Hz y seis originales completos con números de imagen y
paso consecutivos. Conserva el contador de retrasos y la decisión de
retención de la toma. Los cambios de secuencia reinician la regla.
`mid.output` identifica la salida del historial de tiempos. `mid.resumed_on`
limita el permiso a la salida verificada durante esa secuencia, incluso
cuando se vuelve a la anterior antes de dibujar la primera intermedia.

`nv2a_between.inc` utiliza un byte por dibujo anterior en `taken`. Lo
reinicia al empezar cada búsqueda, aunque la anterior se interrumpiera.
Las parejas solo se escriben en la imagen actual. `nv2a_interp_probe.inc`
incluye dimensiones y formato en todas las claves y calcula las direcciones
de textura solo para la pelota y el diagnóstico.

**G08 · Retirada de superficies.** `between_done` distingue `VK_NOT_READY`
de los errores terminales. `frame_finish` y `rt_evict` interrumpen el
trabajo ante un fallo. `last_picture_release` sincroniza la retirada de
la fuente con el cierre de la cola. `last_picture_snapshot` comprueba
la salida de sus usuarios antes de leer la fuente y las dimensiones.
El traspaso entre procesos de Windows emplea esa misma copia para el
tamaño, el recorte y la lectura.

**G08 · Recepción del original.** `pc_vk_title_result` comprueba el
identificador del original en el hilo que lo envió. `between_presented`
invalida la referencia si el resultado inmediato es `SKIPPED` o `FAILED`.
Un original retenido conserva su entrega diferida. En `main.c` el bloqueo
de presentación cubre el registro del original y se libera antes de las
capturas. El cierre cancela la identificación de nuevas intermedias.

**G08 · Vistas de repetición.** `scene_rate_adapter.c` identifica la
vista principal y hasta cinco cámaras adicionales. `nv2a_between.inc`
reserva la última casilla de la máscara para vistas desconocidas. Mide
el tamaño de cada cámara con el escenario en perspectiva y confirma las
parejas en ambos pasos. El cuerpo y su sombra deben corresponder al mismo
instante también cuando la sombra procede de una vista fija.
`between_camera_motion` cuenta los desplazamientos dentro del umbral.
`between_camera_distance` conserva la mediana para el primer aviso y
el registro de cada paso, hasta que empiece la búsqueda de otra vista.

**G08 · Envío de Vulkan.** `pc_between_timing.h` comparte los cálculos
de plazos y costes. `d3d8_vk_between.inc` indexa las imágenes tras asignar
todas las superficies. Repite la comprobación del tiempo bajo `submit_lock`
antes de restablecer la señal. Si no hay marcas válidas y el envío se
dividió, usa el mayor de los tiempos del último envío y del historial
reciente. `nv2a_between.inc` excluye la espera incompleta de las medias
de CPU y segunda imagen.

**G08 · Resultado y velocímetro de Game.** `scene_rate_hooks.c` coteja el evento con
la tabla activa, el motor del partido y el propietario del plano. Observa
`162830` desde `F58CC` o `F5A96` y vuelve a comprobar los datos al dibujar.
El reloj del grupo sigue contando para las estadísticas. La marca
`PC_TAG_WHOLE` de los finales exige además que el plano avance una vez.
El comienzo de otro plano lleva `PC_TAG_DISCONTINUITY`. Los grupos
`16`, `17` y `19` hexadecimales pueden congelarse. Una duración exacta
solo es admisible antes de actualizar una toma sin bucle ni congelación.
Después se exige otra toma en su primer paso y el mismo grupo.

**G08 · Panorámicas de Training.** `TrainingPan.cmake` coteja los cuerpos
de `40CF0`, `3E470` y `1B9A00` antes de instrumentar las copias de compilación.
`training_pan.c` marca la escena, el inicio de la interfaz y la vuelta al
estado neutro en el cursor exacto del búfer. Una secuencia empieza en cada
fase y se corta ante una marca fallida. `pan_source` distingue Training de
Game. El ejecutor exige una vista, actualización completa, intervalo dos y
fin de escena confirmado. No reserva el turno siguiente para un original.
`between_show` aplica la recuperación inicial de dos originales solo
a la carga con interfaz marcada en ambos pasos. La espera de entrada y
el resultado siguen usando la pausa normal de seis originales.

**G08 · Resultado de Training.** Un segundo conjunto de nueve funciones
de `TrainingPan.cmake` se verifica por separado. Si falla, se conservan
las marcas de la panorámica. `training_result.inc` sigue el bucle desde
`413F0` hasta `3F31C` y reserva una secuencia por plano. Identifica
la ranura del jugador y siete llamadas de dibujo. El pase distingue las
dos proyecciones de sombra y hasta ocho luces por proyección, con cotejo
de sus posiciones tras la ordenación por distancia. Una luz adicional
o una identidad dudosa impiden validar el plano. `nv2a_between.inc`
separa las proyecciones sobre color de la cámara del jugador y exige
que al menos un jugador visible llegue al ejecutor. El texto posterior
a `3E5E8` queda fuera de la estimación de movimiento.

**G08 · Interpolación de partidos.** En `main.c`, el registro del presentador
depende de la imagen verificada, la cola, el reloj y el envío de comandos.
En `nv2a_between.inc` se cotejan la fase, la secuencia y la actualización
del dibujo con las del original completo. El paneo inicial se reconoce por
los cambios de búfer solo hasta la primera secuencia del partido.
`BT_OPENING_CALM` se aplica solo al inicio de `PC_FRAME_PAN_MATCH`, antes
del primer intento y sin incidentes de reloj ni de presentación. Cada
original atrasado reinicia la espera. En
`d3d8_vk_between.inc` se comprueba la ventana en la entrega del original
reservado. Si se retira la imagen, se reutiliza con su semáforo o se elimina
junto con la cadena de presentación.

`between_twins` entrega a `pc_vk_between_prepare` los tamaños, formatos y
aspectos pendientes. Solo valen para la misma grabación, envío, presentación
y pantalla. Las imágenes de Vulkan se asignan de nuevo tras validar cada
dibujo. Si una secuencia ya solo admite originales y el diagnóstico detallado
está apagado, `between_draw` conserva la marca del paso sin leer las matrices.
Se siguen atendiendo los originales reservados y las notificaciones de pantalla.

**G08 · Grabación de comandos.** En `d3d8_vk_helpers.inc`, `DRAW_PUT`
escribe directamente en el destino disponible. Cuando se espera una
tubería de Vulkan y a la vez se conserva el comando para otra imagen,
cada lista recibe su copia. Si falla la reserva opcional queda disponible
la ruta del original. Con la captura ya cerrada, `between_record` lee
los comandos en su sitio y sustituye localmente el destino de un pase,
el descriptor o el desplazamiento de sus constantes cuando cambian.

La primera vuelta de `between_mark` resuelve el destino de cada pase,
la profundidad empaquetada y las copias que coinciden en origen y destino.
`between_prove` y `between_record` comparten esa identidad. Se comprueba
de nuevo si la superficie se dibuja y si sus componentes están listos.
`between_runs` busca su propio destino porque el diagnóstico puede seguir
a un intento interrumpido antes de llegar a ese pase.

`twin_needs` agrupa solicitudes por imagen. `twin_match` reconstruye la
tabla por tamaño, formato y componentes e identifica la primera superficie
libre. Tras las reservas, `between_twins` reconstruye el índice de imágenes
para grabar. `twin_frame` compara el pase, las dos vistas y las dimensiones
antes de reutilizar un framebuffer. Su índice se vacía al destruirlos.

`PcVkFrame.serial` identifica la imagen entregada para `pc_vk_read_rgba`.
`read_receipt` avanza también con la intermedia. `rt_presents` conserva
el ritmo del original para la antigüedad de los recursos. El lienzo y la
composición final comparten el búfer de lectura. `display_readback` exige
el mismo recibo y envío terminado para reutilizarlo. Ambas rutas descartan
la lectura si `frame_flush` no confirma el fin de la copia.

`between_draw` toma el primer vértice del banco completo. Para guardar
solo la pose conserva las filas 0 a 104, incluidas la ventana, la matriz
de proyección y la matriz de mundo. Si el mismo banco se usa con otra base
que necesite más filas, se completa la copia. `pose_only` impide usar ese
paso como origen de una carga a Vulkan. `between_bones` calcula las medias
por filas directamente en el destino, conserva las filas 58 y 59 y deja
intacta la matriz de luz en profundidad.

Durante la búsqueda de cámara y de poses, `BetweenSearch` reserva tiempo
para la GPU y la entrega. Si se agota el plazo o cambia la pantalla,
se descarta el cálculo de todas las vistas. `between_settle` agrupa los
dibujos libres por clave y resuelve los empates por orden de emisión.
El historial de poses sobrevive a una pausa del planificador. La grabación
de comandos para repetir el dibujo se reanuda al terminar la pausa.

`pc_between_options.h` comparte la selección de escenas entre la ventana
y el ejecutor. `pc_vk_between_pairs` solicita espacio para un original
retenido al crear la cadena. Una petición tardía aprovecha solo la capacidad
disponible. `BetweenBudget` controla el plazo y la generación de pantalla al
revisar las dependencias de superficies, grabar los comandos privados y
admitir el envío. Al descartar una grabación parcial se recupera el espacio
de constantes y la siguiente grabación reinicia su propio grupo de comandos.

**G08 · Jugadores y luz.** `nv2a_interp_geometry.h` comparte con el
diagnóstico la conversión de índices de huesos y el reconocimiento del
destino de profundidad. `between_subjects` agrupa por jugador y vista. El
dibujo articulado proporciona la referencia de cámara y el de profundidad
la de luz. Para proyectar la raqueta se verifica en los dos extremos el
producto de la cámara y la matriz de mundo. La interfaz con pase identificado
se vuelve a dibujar con sus constantes originales y queda fuera del cálculo.

`between_rotation` coteja el mismo modelo rígido con cada pase del
tenista en la vista. `between_rigid_midpoint` conserva el centro y la
escala uniforme con una corrección de los ejes del giro. Si cambia la
escala o la orientación es ambigua, se mantiene el promedio previo.
`between_turned` aplica al mismo modelo la cámara intermedia, la luz
actual del mapa de profundidad o la proyección intermedia de la pista.

El presupuesto de repetición solo permite dibujar hasta el turno cuando
hay adelanto de pantalla, al menos dos muestras de coste de entrega y
espacio posterior para la entrega más la reserva del original. Si hay un
original pendiente, sigue rigiendo el límite anterior. `mid.present` conserva
las ocho últimas entregas correctas de la pantalla actual. `mid.estimate`
puede reducir una previsión alta al reintentar, con límite de 1 ms. Si el
dibujo usó el tiempo adicional, `between_delivery_fits` comprueba al
despertar el vencimiento más temprano entre el inicial y el actualizado.

`pc_vk_title_shown` solo devuelve `PC_VK_TITLE_REPLACED` en pantalla fija
y con la misma generación si se confirmó una única ausencia entre dos
refrescos y la imagen siguiente es intermedia con el mismo `source_id`.
`between_watch` cuenta el original en `displaced`. Si ya había otros
originales en cola, sus pérdidas se agrupan en una sola pausa. Una entrega
tardía a la ventana mantiene su tratamiento independiente.

**G08 · Pelota.** `scene_rate_adapter.c` comprueba el registro aplicado y la
ruta de dibujo del modelo visible. `replay_ball.h` guarda hasta 16 pasos
de seis vistas por proceso. El ejecutor lee una copia por secuencia, paso y
vista mediante `PcFrameCallbacks` v7. `PcFrameTag` sigue ocupando 88 bytes.
`PcReplayBall` lleva la matriz del modelo, la de la cámara y el producto
seleccionado. Cada vista conserva su conjunto para comprobar el programa
que usó cada material.
Si la copia está ocupada o hay posiciones contradictorias, la vista conserva
la pelota original. `between_ball_pair` separa cámara y modelo, verifica
el movimiento respecto de la pista e interpola el centro del grupo completo.
La sombra de la pelota usa una segunda proyección por vista. Se contrasta
con la cámara y el plano horizontal de la pista sin invertir una matriz
singular. Ningún material del grupo se mueve antes de validar los demás.

En el saque, la proyección alternativa guarda el número de tenista y las
coordenadas del jugador, de la fuente y de la dirección de luz en el espacio
reservado para la trayectoria. No se comparten punteros. Se conservan
hasta ocho luces por vista. `nv2a_ball_shadow.h` coteja el plano con la
cámara y el centro visible. Al moverse el tenista y la cámara se combinan
las dos transformaciones intermedias antes de proyectar la pelota. Una
luz sin pareja, un centro distinto o un jugador distinto dejan intactos
todos los dibujos del grupo. Sin luces se exige un plano verticalmente
proyectado y confirmado en ambos pasos.

Cada copia de la estela normal lleva una instantánea de nueve posiciones
recientes y el índice del anillo. `nv2a_ball_trail.h` coteja los dos
historiales, las repeticiones de la misma muestra por vista y los diez
instantes antes de emparejar las matrices. El ejecutor usa las posiciones
del anillo y la cámara intermedia, sin consultar la memoria de la aplicación.

**G02 / G08 · Cola de pantalla.** En `N/pc_frame_queue.c`, el hilo del
temporizador observa los dos puntos de llamada a `topspin_complete_frames`.
Asocia cada solicitud a su búfer, intervalo y posición en la cola. Cuando la
solicitud precede al pulso en la misma interrupción, espera a que avance el
número de serie del juego antes de publicar el turno. El consumidor original
sigue siendo el único que avanza la cola en esa ruta. En juego activo, una
vez terminada la transición, G08 omite las consultas de turno opcionales.

**Efectos de pista.** El generador Vulkan de `d3d8_combiners.c` calcula
por separado las dos coordenadas de lectura de la escena. Para el modo
con signo de D3D, el valor 128 de cada canal representa el cero. La
conversión solo se aplica al producto escalar. Los combinadores de color
reciben la muestra original y los modos sin implementar siguen rechazados.

**G04 · Entrada de vértices.** Los índices compactos conservan el orden de
primera referencia. El preparador verifica el rango completo de cada atributo
antes de reunirlo en columnas de cuatro componentes. Ante un rango parcial
se valida cada índice por separado. `TOPSPIN_NATIVE_VERTEX_UPLOAD=0`
selecciona la lectura individual para contrastar una sesión. Los programas
que escriben constantes conservan el orden de evaluación original.

**Recursos del Creador.** La tabla local `pc_Saving` conserva la primera
frase verificada en los tres idiomas del disco USA. La revisión de recursos
administrados pasa a 4 y el manifiesto de interfaz a 2. La ruta de caché se
mantiene para localizar instalaciones anteriores.

**R26 · Materiales y ventana.** El lector envía directamente los bloques
contiguos de entradas, factores, salidas y control al estado de material
que consume Vulkan. El vaciado parcial, las capturas y los cambios de
grupo conservan el despacho compatible. Para comparar, usar
`TOPSPIN_NATIVE_MATERIAL_STATE=0` durante una sola sesión. En X11 y
Win32 se conserva la ventana del supervisor. Con Wayland nativo, cada
proceso crea su propia superficie y conserva los ajustes de la sesión.

**Disco y partidas.** Las raíces TDATA y UDATA se resuelven completas,
con o sin separador final, en el almacenamiento de la instalación. La vista
de recursos de Linux verifica también el segundo inicio después de R24.

**Revisión de diciembre de 2026.** Las fichas de entrada, geometría, materiales y temporización distinguen la parte migrada de las dependencias que siguen activas. [Ejecuciones y límites de la revisión](PC-2026-12.md).

Cada ID identifica una unidad de trabajo del [roadmap](ROADMAP.md). La clasificación se aplica al alcance exacto de la fila. En rutas mixtas se separa el extremo de PC del dispositivo que aún lo alimenta. La tabla de evidencias por plataforma está al final. Para los cómputos se cuenta una vez cada ID. G10 cubre la composición del vídeo y E07 su reproducción y sus eventos. S06 cubre el transporte entre procesos y E01 el comportamiento del modo.

| Estado | Criterio en esta revisión |
| --- | --- |
| NATIVE | Función de PC con implementación identificada y evidencia dentro del alcance indicado. Para herramientas offline significa que corren en el anfitrión y procesan datos. |
| RECOMPILED_NATIVE | Funciones originales compiladas a máquina antes del arranque. La fila identifica cualquier dependencia adicional del motor. |
| COMPATIBILITY_LAYER | El contrato en ejecución sigue expresado en objetos, interfaces o convenciones de la consola. |
| EMULATED | Se reproduce el comportamiento de un procesador, dispositivo, planificación o mapa de hardware. |
| INTERPRETED | Hay una ruta que evalúa instrucciones de un programa original durante la ejecución. La fila identifica su lenguaje y su alcance. |
| PARTIAL | El trabajo está dividido entre rutas implementadas, incompletas o pendientes de verificar. |
| UNKNOWN | Se localizaron indicios sin evidencia suficiente para identificar la ruta. |
| BLOCKED / NOT_APPLICABLE | Reservados para un impedimento demostrado o una exclusión justificada. No se asignan por falta de medición. |

Los prefijos y nombres de archivo sin ruta se leen dentro del directorio técnico indicado en cada sección. “Comprobado” significa inspección de fuente, artefacto o evidencia histórica identificada. Las columnas de sustitución y aceptación describen trabajo futuro. Una mención de una biblioteca del SDK no acredita que el título llame a esa biblioteca.

### CPU, ABI y memoria

Las rutas parten de la raíz de la fuente pública. En estas tablas, `K/` significa `vendor/xboxrecomp/src/kernel/`, `P/` significa `vendor/xboxrecomp/src/platform/` y `T/` significa `native-linux/src/`. `T/recomp/`, `native-linux/analysis/` y `reports/native-*.log` son evidencia local regenerable y están excluidos de Git. Las referencias a símbolos permiten ubicar la evidencia en el árbol distribuible. Las columnas de aceptación describen pruebas futuras en **ambos** sistemas. Se inspeccionaron los paquetes binarios de ambos sistemas y se revisaron antecedentes parciales de juego. Ninguna ficha de esta sección tuvo ejecución nueva en esta revisión.

| ID y función | Estado y evidencia inspeccionada | Quién llama → qué recibe | Sustitución, dificultad y riesgo | Prueba y condición de cierre Windows/Linux |
|---|---|---|---|---|
| C01 · Código de la CPU principal | RECOMPILED_NATIVE para las funciones traducidas. `native-linux/pipeline.py::main` ejecuta análisis, desensamblado, identificación, ABI y emisión a C. `native-linux/CMakeLists.txt::topspin_add_image` compila esos archivos. Véanse `T/recomp/game/recomp_0000.c::sub_00011000` y `recomp_dispatch.c::recomp_lookup`. | XBE x86 de 32 bits → C por función → llamadas de máquina x86-64. Los saltos indirectos buscan punteros C en tabla plana o binaria. `T/main.c::run_guest` llama a `xbe_entry_point`. | Conservar el AOT. Cerrar destinos alcanzables pendientes con contratos de argumentos y retorno y desacoplar sus consumidores C02–C04. Alta, riesgo de confundir tablas de datos con código o dar por ejecutados bloques solo detectados. | Regenerar nueve imágenes con identidades fijadas, comprobar PE32+/ELF64, cotejar el despacho y rutas de cada modo con la referencia, y contabilizar destinos faltantes por ejecución. Demostrar ausencia de motor JIT/intérprete x86 y cierre de huecos alcanzables. |
| C02 · ABI, pila, flags, TLS, SEH y saltos no locales | COMPATIBILITY_LAYER. La plantilla `vendor/xboxrecomp/templates/runtime/recomp_types.h` y la cabecera generada declaran `g_eax`, `g_esp`, `g_seh_ebp`, `PUSH32`, `POP32`. `K/xbox_memory_layout.c::recomp_guest_longjmp` mantiene el vínculo entre el búfer Xbox y el salto C. | Función traducida → registros/pila de 32 bits por hilo y retorno nativo. Excepciones/CRT → marcos SEH, FS y saltos conservados. | Reemplazar fronteras concretas por argumentos/resultados C y callbacks tipados. Retener TLS y excepciones nativos según su vida. Muy alta, riesgo al copiar flags, retorno implícito o contexto del hilo equivocado. | Casos anidados, negativos y reanudaciones deben preservar resultados, pila y orden de limpieza de la referencia. Medir cero lecturas/escrituras de registros globales o pila Xbox en cada frontera retirada. |
| C03 · x87, MMX, SSE y detección de procesador | EMULATED en el estado arquitectónico. `K/xbox_memory_layout.c` define `g_fp_stack`, palabras x87, `g_mm0` y `g_xmm0`. `T/cpu_probe.c::topspin_cpu_probe_instruction` reproduce ID/EFLAGS y CPUID del perfil Xbox validado, con MMX/SSE. La plantilla contiene operaciones C e intrínsecos sobre carriles. | C elevado → pila flotante, estado SIMD y helpers → valores consumidos por física, matrices y XDK. | Llevar kernels matemáticos identificados a C/C++ con tipos vectoriales y SIMD x86-64 del host cuando haga falta. Resolver capacidades una vez en PC. Alta, riesgos de redondeo x87, NaN, signo de cero, permutas y pérdida de precisión. | Vectores de oro por operación, comparación de animaciones/física con tolerancias fijadas antes del cambio, y ninguna consulta a la sonda ni a los bancos de registros Xbox en la ruta migrada. |
| C04 · RAM, endianidad, alineación y accesos a dispositivos | EMULATED. `K/xbox_memory_layout.c::xbox_MemoryLayoutInit`, `K/guest_vmem.c::guest_vmem_allocate`, `T/main.c::handle_fault`, macros `XBOX_PTR/MEM16/MEM32`. Se cargan secciones del XBE, se reconstruyen direcciones de 32 bits, páginas espejo, pila, TIB/FS, y fallos de acceso para APU/OHCI/AC97/NV2A. | C elevado y DMA → direcciones Xbox little-endian → memoria PC compartida, vistas y MMIO mediante señales o excepciones. | Sustituir propietarios uno por uno por arenas tipadas, referencias con duración explícita y lectores de datos little-endian con alineación declarada. Muy alta, riesgo de alias, desalineación y callbacks tardíos. | Corpus de secciones, accesos en límites, compartición CPU/GPU y vida de recursos. Cada propietario migrado funciona sin `g_xbox_mem_offset`, espejos ni fallos MMIO. Para cerrar C04, repetir todos los modos con el mapa deshabilitado. |

### Servicios, almacenamiento y red

| ID y función | Estado y evidencia inspeccionada | Quién llama → qué recibe | Sustitución, dificultad y riesgo | Prueba y condición de cierre Windows/Linux |
|---|---|---|---|---|
| S01 · Kernel, objetos y servicios de E/S | COMPATIBILITY_LAYER. `K/kernel_bridge.c::xbox_kernel_bridge_init` reconstruye importaciones y direcciones sintéticas desde 0xFE000000. `K/kernel_thunks.c::xbox_resolve_ordinal`, `K/kernel_io.c::xbox_IoCreateDevice`, `K/kernel_sync.c::xbox_KeSetEvent`. | Importación XBE → registros/argumentos Xbox → adaptador de servicio y objeto host → estado NT. | Tipar por familia los servicios utilizados por cada modo y sustituir consumidores antes de retirar cada ordinal. Alta, riesgo de aparentar éxito al omitir efectos laterales. | Comparar tabla importada y trazas de invocación en las nueve imágenes, errores y efectos por servicio. Cero llamadas al ordinal retirado con el adaptador desactivado. |
| S02 · Hilos, sincronización, prioridades y espera | EMULATED en la planificación de CPU única. `K/kernel_bridge.c::ke_shadow_begin` garantiza una sola tabla de señales ante primeras lecturas simultáneas. `K/kernel_bridge.c::xbox_PinToGuestCore`, `P/win32_compat.c::guest_turn_join/guest_turn_checkpoint`, `windows/native/runtime/guest_turn_windows.c` y `windows-runtime.patch`. Windows inserta checkpoints en etiquetas del C generado. | Hilos de título/ISR → turno único, CLI/STI, eventos, prioridad y esperas → pthreads/señales Linux o cerraduras/condiciones Win32. | Identificar dependencias de serialización y convertir trabajos en colas, eventos y secciones críticas con productores y consumidores explícitos. Muy alta, riesgo de interbloqueo, starvation y cambios de orden. | `windows/native/runtime/tests/{guest_turn_contract,suspend_contract,tls_contract}.c` como referencia inicial, equivalentes en Linux y estrés con cancelación/colas llenas. Demostrar progreso y orden sin afinidad especial ni testigo de CPU invitada. |
| S03 · Relojes, VBlank, alarmas e interrupciones diferidas | PARTIAL. El contador de milisegundos de `K/xbox_memory_layout.c` usa el hilo dedicado o el de dibujo como respaldo. `K/pc_display_service.inc` entrega pulsos de pantalla aislados desde el reloj del anfitrión. Se inicializan juntos el origen y la frecuencia del contador en `K/kernel_hal.c`. Las nueve imágenes admiten esperas hasta un instante monotónico de PC. En Windows el ajuste final del temporizador solo se usa hasta 60 Hz y comprueba el evento de servicio. El reloj lógico y sus callbacks conservan las unidades del título. `K/kernel_hal.c::xbox_ReadTimeStampCounter` expresa tiempo en 733333333 ciclos/s. El puente implementa `kernel_vblank_tick`, `kernel_ptimer_tick`, `kernel_drain_dpcs`. `T/game_frame_wait.h::topspin_configure_game_frame_wait` selecciona la espera hasta el plazo previsto en los nueve modos. | Reloj anfitrión → tiempo Xbox, registros GPU, IRQ/DPC y callbacks del título → animación, física y esperas. El contador de rendimiento de kernel tiene su propio origen/frecuencia. | Separar hora civil, tiempo monotónico, simulación, audio y presentación. Usar reloj monotónico de host y despertares por deadline, convertir consumidores antes de retirar el reloj reescalado. Muy alta, riesgo de acelerar el juego o perder señales al pausar. | Comparar secuencia/timestamps de saque, peloteo, pausa, reproducción y audio bajo carga. Acreditar ticks de simulación y frames únicos por separado, sin acceso al TSC virtual ni IRQ de pantalla en la ruta nueva. |
| S04 · Ficheros, unidades, particiones FATX y caché | COMPATIBILITY_LAYER. `K/kernel_path.c::xbox_path_init/xbox_translate_path` incluye imágenes que representan dispositivos, rutas con mayúsculas indiferentes y selección POSIX de la generación activa de UserData. `K/kernel_file.c::xbox_NtCreateFile/xbox_NtQueryVolumeInformationFile`. El parche Windows de guardado conserva identidad y geometría FATX. | Recursos, XAPI y carreras → rutas de unidad/dispositivo, atributos y geometría Xbox → archivos POSIX/Win32 y volúmenes de respaldo. | Dividir acceso en recursos de solo lectura, caché y datos de usuario. Traducir por identificador lógico con reglas de nombres y rutas relativas documentadas. Alta, riesgo de romper mayúsculas, cálculo de espacio libre o montar otra raíz. | Archivo ausente, volumen lleno, lectura parcial, nombres mixtos y Unicode, ruta relativa y acceso a la misma instalación reubicada. Cerrar al funcionar sin imágenes de partición ni llamadas FATX en producción. |
| S05 · Partidas, perfil de carrera y transacción del creador | PARTIAL. `T/material_save_transaction.c::mc_save_transaction_begin/end` usa intercambio atómico Linux sobre el título seleccionado, con retención de la versión anterior cuando se importó un marcador Windows. `windows/native/runtime/material_save_transaction_windows.c` publica generaciones mediante manifiesto y `MoveFileExW`. `T/playercreator_save_operation_hooks.c` enlaza el escritor original. | El creador comprueba un nivel de textura cada vez antes de la primera escritura. Al exportar, exige una lectura actual del productor y revalida el vínculo. Un fallo de GPU o una escritura rechazada impiden publicar. Se conserva el formato de Carrera. El lector Linux entiende la generación de Windows y la devuelve con su marcador. | Conservar los bytes y generaciones preexistentes. Definir lector/escritor y publicación de título con adaptadores nativos y migración explícita de perfiles. Alta, riesgo de corrupción parcial y divergencia de layouts. | Copias privadas de partida antigua/nueva, guardar–cerrar–reabrir, fallo de escritura/publicación, concurrencia y recuperación. Verificar hash de original, resultado visible y equivalencia al trasladar un perfil entre plataformas. |
| S06 · Arranque y transiciones entre nueve imágenes | COMPATIBILITY_LAYER. `T/image_handoff.c::topspin_image_handoff_init`, `K/kernel_bridge.c::bridge_HalReturnToFirmware`, `native-linux/launch.py::supervise/page_destination`, `windows/native/src/image_handoff_windows.c` y `launcher_windows.c`. | Cambio de modo del título → página de lanzamiento de 4096 bytes y retorno de firmware → supervisor y nuevo proceso nativo. En Windows se reintenta cada cambio de nombre del registro ocupado sin truncar el anterior. El siguiente worker vuelve a abrir el XBE. | Convertir la página en datos de transición de modo con un esquema tipado y un responsable de ventana/entrada/sesión. Identificar todos los campos transportados antes de retirar cualquier lector. Alta, riesgo de perder opciones, jugador o regreso a menú. | Reconstruir transiciones permitidas y probar destino desconocido, estructura truncada y cancelación. Cubrir menú, exhibición/resultado, entrenamiento, carrera, creador, tienda, online y cierre en ambas plataformas. Retirar página, retorno a firmware y dependencia de XBE en arranque una vez convertido C04. |
| S07 · Preferencias, perfiles de sistema y estado local | PARTIAL. `T/graphics_settings.c::topspin_graphics_settings_parse` y adaptadores POSIX/Windows serializan preferencias PC. `portable/install.py::launch_command` elige las rutas de instalación. `K/kernel_xbox.c::xbox_ExQueryNonVolatileSetting/xbox_ExSaveNonVolatileSetting` ofrece valores de consola y acepta escrituras que no persiste. | Menú/lanzador → INI del host. Código del título → entradas de EEPROM simuladas → capacidades, configuración y valores por defecto. | Mantener INI versionado, migrar lectores de idioma/vídeo y otras preferencias utilizadas a servicios PC e identificar opciones por usuario, instalación o sesión. Media, riesgo de mezclar configuración portable, perfil previo y preferencias de la consola. | Comparar valores del título tras cambiar, relanzar y reubicar, con archivo antiguo o ausente y permisos restringidos. Cerrar cuando los consumidores comprobados usen el perfil PC sin consulta de EEPROM. |
| S08 · XNet, System Link y servicios online | PARTIAL. `K/kernel_xbox.c::xbox_PhyGetLinkState` devuelve un enlace activo constante. `K/kernel_bridge.c::bridge_PhyGetLinkState` lo exporta. El despacho local de Online contiene `sub_002FD666` (callback XNET). Se desconoce el alcance de un transporte operativo o de un servicio remoto compatible. | Menú Online → XNET recompilado y consulta de PHY → estado comunicado al juego. Las pantallas de selección no comprueban establecimiento de sesión ni juego en red. | Cartografiar por separado descubrimiento LAN, conexión, ciclo de partida y autenticación remota. Prototipo LAN sobre sockets POSIX/Winsock solo tras recuperar el contrato. Muy alta, existe dependencia externa desconocida para servicios remotos. | Dos equipos controlados, pares Windows↔Linux, desconexión/reconexión, errores y vuelta al menú. Solicitar al usuario las pruebas de juego. Para online remoto se exige un servicio identificado y una partida verificada; mantenerlo abierto mientras falte evidencia. |
| S09 · Integridad de datos y servicios criptográficos importados | PARTIAL. `K/kernel_crypto.c::xbox_XcSHAInit/xbox_XcHMAC` implementa operaciones. `xbox_XcVerifyPKCS1Signature` es un stub. `K/kernel_bridge.c::bridge_XcVerifyPKCS1Signature` publica el servicio y el informe local del parser de Game lista la importación. | Rutinas del título → ordinal y búferes en VA Xbox → funciones C o stub. El uso efectivo de cada llamador del verificador en cada modo está pendiente. | Determinar formatos y contratos realmente utilizados, usar primitivas probadas mediante API común (por ejemplo, OpenSSL EVP si las pruebas de compatibilidad lo justifican). Conservar verificadores de formato y validación independiente de los paquetes actuales. Alta, riesgo de rechazar datos históricos o dar por válidos datos alterados. | Vectores conocidos, entradas válidas/alteradas y archivos de prueba sintéticos, identificar llamadores y exigir resultados auténticos idénticos en ambas plataformas. |

### G. GPU y presentación

`N/playercreator_loading_hooks.c` enlaza la ruta USA de carga del creador
con `N/loading_hook_impl.h`, que ya usan Menu y Game. El adaptador delimita
el JPG y ajusta el abanico antes de enviarlo a un objetivo lógico completo.
Se conservan el recorte del dispositivo y la presentación original.

Los adaptadores de Carrera, Training, Shop, Online y Boot usan ese mismo
puente para los JPG de carga USA. El perfil de Boot reconoce el retorno del
escritor de vértices y la llamada que lo originó. Las rutas comparten la
configuración CMake y las pruebas de CPU en Windows y Linux.

Las rutas de este bloque y del bloque A parten de la fuente pública. Para abreviar, `SDK/` equivale a `vendor/xboxrecomp/src/` y `N/` a `native-linux/src/`. La última columna describe la comprobación exigida en Windows **y** Linux. Los resultados históricos aparecen después de las tablas. Las propuestas no se han implementado en esta revisión.

| ID y función | Estado | Entrada, dependencia activa y salida comprobadas | Cambio propuesto, complejidad y riesgo | Prueba y condición de cierre en ambas plataformas |
|---|---|---|---|---|
| G01 · Dispositivo, FIFO y comandos de dibujo | PARTIAL | El lector agrupa las escrituras contiguas de texturas antes del ejecutor por palabra. La cola sigue expresada en órdenes NV2A. `N/cmake/CommandProducers.cmake` valida los tres productores de la edición USA. `K/pc_commands.c` ordena las escrituras, publica la posición y despierta al hilo de dibujo. Partido conserva la asociación con cada escena. El lector envía índices, intervalos y datos de vértices a `K/pc_geometry.h` por tramos y conserva la lectura individual al observar argumentos. El D3D recompilado escribe las órdenes en memoria del título. `portable/install.py::launch_command` activa el ejecutor. `SDK/kernel/nv2a_pb_scan.c::nv2a_pb_run` consume GET/PUT y `nv2a_pb_segment.inc` entrega métodos a `nv2a_pb_exec.c::nv2a_pb_exec_method`. | Emitir órdenes de escena desde los productores del título, con lotes y orden explícitos. Muy alta. Se puede perder un productor de UI, vídeo o repeticiones al cortar el ring. | Menu, Game y demás imágenes alcanzables reproducen sus pases y orden de dibujo al deshabilitar el lector del ring. Buscar y medir accesos al dispositivo en todas las rutas. |
| G02 · Registros, interrupciones y sincronía CPU/GPU | PARTIAL | `N/pc_frame_queue.c::topspin_complete_frames` reconoce los dos huecos y la serie de la edición USA. Despierta al productor y publica la curva sin escribir el DAC emulado. `N/pc_frame_queue.c::display_tick` sustituye la interrupción simple y la ejecución diferida cuando no hay otras fuentes. `display_submit` entrega solicitudes de presentación al mismo consumidor sin interrumpir al título. El ejecutor retiene el turno hasta su entrega o hasta publicar el trabajo de compatibilidad. El consumidor aún actualiza la dirección observada por PCRTC. `N/main.c::run_guest` registra fences y flip. `N/hardware/nv2a_regs.c::nv2a_regs_handle_mmio` atiende registros como PFB/PTIMER. `SDK/kernel/nv2a_flip.c::nv2a_flip_wait` conserva read/write y semántica de flip. | Reemplazar cada productor/espera por transferencia de propiedad y señales de finalización Vulkan o del reloj de simulación. Alta. Un aviso prematuro permite reutilizar recursos en vuelo. | Saturar la cola, cambiar de escena y perder/restaurar la ventana. Cada liberación espera su envío real. Cero accesos MMIO/fences/IRQ Xbox en las rutas migradas y sin bloqueo. |
| G03 · Geometría, ensamblado y transformación fija | PARTIAL | `nv2a_pb_exec.c::draw_primitive` lee atributos y los entrega a `pc_vk_draw_screen` o `pc_vk_draw_mesh`. El modo Vulkan envía directamente puntos, líneas, tiras y abanicos con índices compactos. Los cuadriláteros se triangulan con su orientación. Las herramientas de captura mantienen su representación anterior. Aún se decodifica el flujo NV2A. | Crear mallas, tipos de vértice, proyección y dibujado inmutable en GPU para cancha, jugadores, UI y vídeo. Alta. Conservar W, orientación, recorte y topología de puntos/líneas/triángulos. | Comparar proyecciones de vértices y siluetas entre referencia y Vulkan en cada familia. Ningún nuevo draw necesita atributos o estados de NV097. |
| G04 · Programas de vértices e interpretación en CPU | PARTIAL | Los programas independientes aptos usan Vulkan sin variables para forzar el intérprete. El contador de la prueba separa la vía normal de los fallos de creación inyectados. Los programas y constantes se cargan en tramos con `pc_vsh_write_program` y `pc_vsh_write_constants`. Se mantienen las versiones y la observación individual. `pc_vk_prepared_vertex` busca el programa por su contenido antes de traducir. La instalación prepara 517 programas distintos del archivo Game de la edición USA con el mismo emisor. `pc_vk_prepare_program` selecciona la variante de SPIR-V antes de procesar el lote. Ante un fallo de creación se calculan los vértices en CPU para conservar el primer dibujo. Se vuelve a intentar en GPU. La traducción HLSL y el intérprete siguen activos para el microcódigo original, en especial cuando modifica constantes. | Resolver las variantes restantes y los efectos sobre constantes. Preparar fuera de ejecución la geometría y los shaders pendientes. Conservar la transformación en CPU estrictamente para referencia de desarrollo. Muy alta. Los efectos secundarios sobre constantes pueden alterar el siguiente draw. | Vectores de referencia de posiciones, niebla, UV y constantes coinciden dentro de tolerancias registradas. Todas las familias observadas ejecutan pipelines predefinidos y no invocan el intérprete ni el traductor de microcódigo. |
| G05 · Materiales, sombreado de fragmentos y estados | PARTIAL | `pc_vk_set_material`, `fragment_key` y `pc_pipeline_cache.h` separan estado, instrucciones y constantes animadas. Los fallos transitorios admiten reintento. Las configuraciones de dibujo se retiran tras completar la entrega a la GPU. `pc_material_identify` reconoce nueve programas con luz, color, reflexión o mezcla de canales. `pc_surface_shader` comprueba los tipos de textura al dibujar. La expansión diferida conserva la ruta general para otros casos y las capturas completas. | Medir cobertura real por escena. Resolver sombras, claves de color y variantes de niebla y HUD sin traducción durante el partido. Alta. Órdenes de mezcla y comparación de sombras afectan geometría aparentemente correcta. | Imágenes patrón y escenas privadas verifican alpha, niebla, Z, stencil, contraluz y superposiciones. El catálogo cuenta con materiales para cada caso admitido sin decodificar combiners. |
| G06 · Texturas, muestreo y memoria de GPU | PARTIAL | El lector entrega lotes de hasta cuatro vistas a `pc_textures_execute` y mantiene la validez al cortar un envío. `PcVkTexture` permite crear, actualizar y enlazar imágenes y cubos. El adaptador compara mipmaps, caras y paletas por contenido exacto. Los cambios durante una entrega conservan la imagen ya referenciada. Las direcciones, formatos y decisiones de alias siguen procediendo del juego. | Importar los recursos estáticos a formatos PC locales con versiones e identificadores de contenido. Mantener texturas dinámicas de vídeo/render separadas. Conservar filtros puntuales, lineales, mips y anisotropía según uso. Alta. Alias, swizzle, pitch, cubemaps y texturas dinámicas pueden invalidar una caché. | Verificar mips, seis caras, formatos comprimidos, YUV, bordes, nitidez de UI y recarga de recursos en transiciones. El registro de imágenes y su vida útil funcionan sin direcciones de consola. |
| G07 · Render targets, resolución interna, AA y efectos 2D | PARTIAL | `N/render_config.c::topspin_configure_render_scale` ajusta la densidad RGBA. Al abrir el dispositivo, `topspin_render_fit` elige el mayor tamaño viable tras medir la memoria de las superficies normales y de doble ancho. El menú usa la misma máscara de tamaños. `N/main.c::select_render_surface` y `SDK/d3d/d3d8_vk.c::d3d8_vk_rt_select` conservan descriptores color/zeta y alias. Existen objetivos de 720, 900, 1080, 1440, 1800 y 2160 líneas. Las figuras del público (RGB565 de 64×128) usan la densidad del lienzo, hasta 6×; el resto de RGB565 y la profundidad aislada siguen su tamaño lógico. Para las superficies AA1 se distingue la altura lógica de la altura de dibujo. Se conserva el contenido al crecer y se resuelve la lectura del objetivo activo. El control acepta AA original y SSAA 2×2 en las seis resoluciones, con un lienzo de hasta 7680 × 4320 y su propio presupuesto, y Super-xBR para sprites admitidos. | Grafo de pases con tamaños explícitos por recurso y opciones según capacidades Vulkan. Registrar por separado resolución interna de escena, texturas fuente y escalado final. Alta. Presupuesto de VRAM, HUD y sombras dependen de tamaño/precisión. | En 720p, 1080p y 4K registrar por pase extensión física, viewport y captura del objetivo antes de presentar. Verificar formato de color/profundidad, AA admitido, HUD y uso de VRAM en partido y menús. |
| G08 · Envío y presentación en el anfitrión | NATIVE | El selector compartido de Vulkan exige una GPU discreta o integrada y deja su identidad en el registro. El ejecutor carece de rasterizador por CPU y de ventana GDI de respaldo. La retirada de imágenes y capturas espera la confirmación de la GPU. La pérdida del dispositivo impide publicar lecturas del tenista o continuar una transición de imagen. `pc_vk_present` distingue presentación, aplazamiento, salida sin pantalla y fallo. `pc_vk_stage_display` resuelve la imagen cuando termina, antes de la siguiente selección de color. La curva de pantalla pasa a `pc_vk_set_display_curve` antes de componer el vídeo y la captura conserva el mismo resultado. Cada imagen de ventana tiene su señal Vulkan. Una entrega fallida impide volver a adquirir sobre la cadena afectada. El supervisor conserva la ventana sin enviar un cuadro vacío al cambiar de módulo. En el extremo de salida `SDK/d3d/d3d8_vk.c` llama a `vkCmdDrawIndexed` y `vkQueuePresentKHR`. `N/main.c::create_surface` usa SDL3 en Linux. `windows/native/src/host_windows.c::topspin_windows_vulkan_host` obtiene la superficie Win32. La orden superior aún depende de G01/G02. | Reutilizar Vulkan y los adaptadores de ventana. Extraer su contrato de tamaño, presentación y reinicio para enchufar pases del título. Media. Riesgo de ventana equivocada o uso de swapchain obsoleta entre módulos. | Presentar una escena propia a través del mismo adaptador, redimensionar y recorrer traspasos, minimizar y restaurar. Contar frames válidos sin pasar por PGRAPH. El estado NATIVE se refiere solo al extremo de salida acreditado históricamente. |
| G09 · Cadencia y repetición visual | PARTIAL | `N/scene_gpu_bridge.c::topspin_scene_gpu_init` liga el observador al consumo de pushbuffers. `N/scene_render_runtime.c::publish` conserva muestras con política 60 y ninguna presentación adicional. `portable/install.py::launch_command` retira las variables experimentales. `N/render_config.c` admite `frame_cap == 60` en la configuración ordinaria. | Exponer instantáneas de simulación en el productor antes de G01, interpolando cámara, raqueta, pelota y animación solo cuando exista continuidad. Alta. Dobles impactos, reloj de replay e interrupciones entre escenas. | En una secuencia reproducible medir ticks, poses diferentes, envíos GPU y presents por separado a 60/90/120. Comparar marcadores, trayectorias, colisiones y sonido. Los cuadros interpolados se informan por separado. |
| G10 · Vídeo del título y composición | PARTIAL | Los originales incluyen `Media/Videos/MainMenu.xmv`, `Credits.xmv` y clips de formación. `N/menu_movie_capture.c::topspin_menu_movie_capture_after` observa la fuente de píxeles del título y `N/menu_movie_layout.c::topspin_menu_movie_layout_begin` adapta un panel. El reproductor alternativo `SDK/video/video_player.c::video_open` usa Media Foundation en Windows y devuelve error en Linux. `SDK/kernel/kernel_bridge.c` le deriva solo archivos WMV con `RECOMP_FMV_HOST`. En Boot, `N/xdk_overlay.c` entrega las superficies YUY2 al compositor Vulkan de PC. Los dos adaptadores del título no acceden a registros de vídeo. El menú usa texturas y las pantallas de carga usan imágenes fijas. | Inventariar streams/tiempos XMV, evaluar un importador local o demux/descodificador PC común, transferir vídeo YUV y audio por marcas temporales. Alta. A/V, recorte del panel, bucles, salto y fin deben sobrevivir al cambio. | Comparar secuencia y PTS de clips de inicio, menús y tutoriales, canales de audio si están presentes, salto y bucle en ambas plataformas. Cero dependencia del decodificador/driver original. |

### A. Audio

| ID y función | Estado | Entrada, dependencia activa y salida comprobadas | Cambio propuesto, complejidad y riesgo | Prueba y condición de cierre en ambas plataformas |
|---|---|---|---|---|
| A01 · Control MCPX, AC’97 e interrupciones | EMULATED | DirectSound recompilado accede a registros. `N/main.c::run_guest` llama a `mcpx_apu_init_standalone` y `ac97_bm_init`. `handle_fault` dirige accesos a `apu_hook_handle_mmio` y `N/hardware/ac97_bm.c::ac97_bm_handle_mmio`. El worker `SDK/apu/apu_core.c::mcpx_apu_frame_thread` procesa estado/IRQ. | Localizar llamadas del motor a crear voces, reproducir, parar y notificar; sustituir por comandos de sonido PC por encima de los registros. Alta. El título espera reset, posición y eventos de fin. | Inicio y cambio de módulo, pausa, cierre, y reanudación conservan esas notificaciones. Los workers funcionan sin abrir el modelo MCPX ni las páginas AC’97. |
| A02 · Voces, mezcla, streaming, posición y remuestreo | EMULATED | `SDK/apu/apu_vp.c::voice_get_samples`, `voice_resample`, `voice_process` y `mcpx_apu_vp_frame` leen descriptores, PCM/ADPCM, segmentos DMA y posiciones de voz. Aplican envolventes, filtros, HRTF condicional y rutas a mixbins. | Modelar voces con buffers y bucles propios en un mezclador CPU común, reloj en muestras y callbacks ordenados. Reconstruir panorama, atenuación y filtros realmente usados. Alta. Reinicio de cursor, fin de stream y pitch pueden desincronizar anuncios y pelota. | Comparar PCM y posiciones para tonos conocidos, ADPCM mono/estéreo, bucles y streaming; comparar niveles y lateralización de golpe, público y árbitro en una escena acotada. Cero tablas de voces MCPX. |
| A03 · DSP global/codificador, efectos y canales | PARTIAL | `SDK/apu/apu_dsp.c::mcpx_apu_dsp_init`, `mcpx_apu_dsp_ack_poll` y `mcpx_apu_dsp_frame` aceptan órdenes y reducen mixbins a salida estéreo. El código GP/EP original se omite. `Media/Sounds/Common/GameSoundEngine.pml` referencia `TopSpin DSP.bin`. Su presencia no identifica los efectos que cada escena solicita. | Inventariar efectos mediante parámetros, bancos y referencias privadas. Implementar en CPU solo los efectos demostrados y preservar posiciones y downmix. Alta. La salida actual puede carecer de reverberación u otros efectos, y no sirve como única referencia. | Para cada efecto usado, comparar respuesta impulsional, colas, niveles por canal y mezcla con referencia original. Comprobar reproducción de música y voz y ausencia de ACK/DSP de consola en el motor. |
| A04 · Bancos, secuencias, música y formatos | PARTIAL | La copia privada contiene `Media/Sound.xsb`, `Wave.xwb` con firma WBND y bancos de pistas, público, superficies y árbitro. El bloque `SDK/apu/apu_vp.c::voice_get_samples` lee muestras ya asignadas. `SDK/audio/wma_decoder.c::xbox_wma_decode_file` usa Media Foundation, y devuelve error en Linux; el uso de esta utilidad por el juego no está demostrado. Siete modos leen los cinco bancos de música instalados mediante `pc_music.c` y evitan la copia a la caché de la consola. Falta el mapa de cues a archivos y decodificación efectiva por banco. | Importar XSB/XWB localmente desde originales validados; documentar cada codec/compresión, selección de variantes e idiomas, streaming y puntos de bucle. Alta. Una mezcla audible puede usar la voz o idioma equivocados. | Comparar índices y dependencias con los originales y detectar truncamiento. Para assets representativos verificar duración en muestras, canales, bucle y selección por evento/idioma en ambos sistemas. |
| A05 · Dispositivo de salida PCM | NATIVE | `SDK/apu/apu_core.c::mcpx_apu_monitor_frame` entrega a `SDK/apu/apu_xaudio2.c::xa2_submit_samples`. Windows usa XAudio2 con alternativa waveOut, Linux usa SDL3 (`SDL_OpenAudioDeviceStream` y `SDL_PutAudioStreamData`). El formato de salida observado es estéreo de 48 kHz/16 bits. | Conservar el dispositivo detrás de una interfaz PCM propiedad del mezclador A02. Media. Medir cola, latencia, saturación y pérdidas al cambiar de escena. | Reproducir tonos etiquetados y secuencias PCM de duración conocida directamente desde la interfaz en ambos SO; cotejar muestras previas al dispositivo y contadores de falta/saturación. La inicialización histórica acredita el backend, no la fidelidad del juego completo. |
| A06 · API DirectSound del SDK y rutas alternativas | COMPATIBILITY_LAYER | `SDK/audio/dsound_device.c::xbox_DirectSoundCreate`, `ds_CreateSoundBuffer` y `buf_Play` traducen buffers a voces de software. `ds_CreateSoundStream` devuelve un puntero nulo con éxito; existen funciones posicionales que solo devuelven éxito. El SDK incluye esta biblioteca en `vendor/xboxrecomp/CMakeLists.txt`. No se acreditó que sustituya a DirectSound estático del título en el camino común. | Distinguir llamadas resueltas por módulo de simples archivos enlazables, y redirigir los consumidores demostrados al motor A02. Media. Quitar prematuramente una operación tardía o confundir una función vacía con soporte. | Revisar mapas de enlace y trazas por módulo en los dos productos. Ningún consumidor alcanzable requiere este adaptador o sus stubs; excluirlo del producto al demostrarlo. |

**Evidencia por plataforma.** Windows y Linux compilan el programa común desde `native-linux/CMakeLists.txt`. Windows prepara en `windows/native/prepare_sdk.py` una copia con `windows/native/vulkan-backend/windows-vulkan.patch`, habilita Vulkan y recorre ese mismo CMake. El nombre histórico de `pgraph_d3d11` no determina la API final. En el archivo privado de revisión, un registro de Windows recoge PGRAPH, texturas, framebuffer Vulkan en RTX 2060, XAudio2 y GP/EP en passthrough. El de Linux recoge Vulkan RADV, PGRAPH, swizzle, APU con voces activas, DSP en passthrough y la salida SDL/PipeWire. Constituyen historial de builds concretas. La fidelidad completa y los reemplazos de las tablas quedan pendientes en ambos sistemas.

### Entrada, controles y periféricos

I02 pasa a PARTIAL tras extender la lectura directa a los nueve modos y cuatro puertos. La [primera sustitución de Confirmar y Cancelar en el menú](PROGRESS.md#primer-corte-de-i02--confirmar-y-cancelar-en-menu) queda como referencia de noviembre.

| ID y función | Estado | Evidencia, entrada → salida y dependencia | Sustitución propuesta, dificultad y riesgo | Aceptación en Windows y Linux |
|---|---|---|---|---|
| I01. Captura de mando, teclado y dispositivo activo | PARTIAL | `main.c` en `native-linux/src` llama a `topspin_controls_start` y bombea eventos SDL. En Windows llama además a `topspin_windows_poll_input` en `windows/native/src/host_windows.c`. `vendor/xboxrecomp/src/input/input_host.c` implementa `read_sdl`, `device_activity`, `hotplug_once`, `reconcile_gamepads` y `xbox_HostInputLastDevice`. El observador de SDL3 conserva los toques completos entre consultas por dispositivo sin consumir mensajes de ventana. El lector reintenta la apertura de un receptor aún inaccesible y deduce la familia de un mando estándar cuando coinciden las cuatro etiquetas físicas. Dispositivo → ejes, gatillos, botones y familia → estado de pad Xbox. El origen físico detrás de un mando virtual puede ser indeterminado. | Separar la muestra SDL3 del empaquetado Xbox. Emitir posición física, identificador, intensidad y dispositivo activo al consumidor de acciones. Dificultad media por foco, duplicados y zonas muertas. | Usuario prueba Xbox, PlayStation y Switch por USB y Bluetooth cuando estén disponibles, teclado alternado, reposo con deriva, dos dispositivos, reconexión y Steam Input activado/desactivado. Conservar respuesta analógica y cambio por actividad efectiva. Verificar el ratón sólo donde se defina una función. |
| I02. Transporte USB y vibración | PARTIAL | La primera consulta de cambios entrega la inserción de los puertos ya ocupados para habilitar al jugador en la interfaz. Los tres adaptadores de lectura por módulo toman el estado por puerto de SDL3 y escriben el resultado que consume el código recompilado. Se verifican los destinos de las 27 llamadas. `T/rumble_host.c` lleva las 18 llamadas de actualización y parada directamente al lector de SDL3. `TOPSPIN_NATIVE_RUMBLE=0` conserva el escritor anterior. `T/port_host.c` sustituye en las nueve imágenes la inicialización, enumeración, cambios, apertura, capacidades y cierre de puertos de mando en SDL3. La ruta nativa omite la inicialización del controlador USB original. El modo `live` registra las sustituciones rápidas sin perder el teclado compartido. La compatibilidad se puede activar con `TOPSPIN_NATIVE_PORTS=0`. | Validar en ambos sistemas el arranque y la reconexión con mandos físicos. Comprobar el resto de consultas de dispositivos y la salida háptica antes de eliminar la compatibilidad. | Con los mismos eventos, comparar estados, flancos y vibración por puerto. Cero al desactivar, perder foco o desconectar. Navegación, saque y pausa por el usuario. Mostrar cero lecturas/escrituras OHCI de entrada y cero informes USB sintetizados en todas las imágenes aplicables. |
| I03. Acciones, remapeo y persistencia | PARTIAL | `native-linux/src/controller_actions.c` y `controls.c`: `topspin_actions_project` proyecta menús/partido sobre botones del título y teclado. `TOPSPIN_BIND_*` y `TOPSPIN_KEY_*` configuran diez acciones. El contexto inicial depende de la imagen; `topspin_controls_context` tiene definición y declaración, sin llamada de producción localizada para pausa dentro de Game. La preferencia de familia se guarda por sesión mediante `controller_family_session.c` y `windows/native/src/controller_family_session_windows.c`. | Mover los contextos a los cambios efectivos de escena y guardar perfiles de acciones en archivos portables. Dificultad media por colisiones y reglas locales de cada modo. | Probar dos mapeos diferentes en partido, pausa, opciones, reanudación y entrenamiento. Rechazar duplicados en el mismo contexto, conservar posición y recuperar configuración tras reiniciar. |
| I04. Glifos y HUD | COMPATIBILITY_LAYER | Identidad y acciones → `topspin_prompt_labels9` y `topspin_prompt_bind_hook` en `native-linux/src/menu_prompt_runtime.c` → cabecera XPR en memoria Xbox → consumidor RUI original. `controller_rui_resources.c`, `prompt_hooks_game.c` y los adaptadores por imagen cubren sitios identificados. La documentación reconoce símbolos de mando en algunas indicaciones al usar teclado. | Conservar Xelu y su atribución, resolver acción/posición/familia a textura PC y cambiar el consumidor de UI/HUD. Dificultad media-alta por atlas y vida de recursos. | Matriz inferior/derecha/izquierda/superior Xbox A/B/X/Y, PS Cruz/Círculo/Cuadrado/Triángulo, Switch B/A/Y/X. Comprobar hombros, último dispositivo, elección manual, remapeo y cambio entre imágenes. Sin transferencia de cabeceras XPR en la ruta migrada. |

### Motor y lógica del juego

| ID y función | Estado | Evidencia, entrada → salida y dependencia | Sustitución propuesta, dificultad y riesgo | Aceptación en Windows y Linux |
|---|---|---|---|---|
| E01. Vida de modos, reglas y bucle | COMPATIBILITY_LAYER | `native-linux/config/images.json` enumera Boot, Menu, Game, Career, Training, PlayerCreator, Shop, Online y Stop. `native-linux/launch.py::supervise` y `windows/native/src/launcher_windows.c` encadenan procesos con páginas originales. `main.c::run_guest` entra por `xbe_entry_point`. Game generado en `native-linux/src/recomp/game/recomp_0041.c::sub_0018FDF0` avanza el tick antes de las fases de CMatch. El reparto completo de reglas y azar por modo queda abierto. | Conservar rutinas AOT con comportamiento probado, expresar los traspasos con objetos de sesión y eventos de modo. Alta por persistencia, orden de eventos y paso partido→resultados. | Validar todos los destinos y regreso, el marcador y resultado natural de un partido mínimo, entrenamiento y ciclo Carrera/creación con copias de partidas. Documentar qué condiciones del título llevan a Stop. En la ruta migrada comprobar transiciones sin páginas Xbox. |
| E02. Física, pelota y colisiones | RECOMPILED_NATIVE | `native-linux/src/recomp/game/recomp_0024.c::sub_000E6D60` y `recomp_0023.c::sub_000D7260/sub_000DB7C0` implementan actualización, integración y correcciones de contacto en C generado. Retienen registros, punteros y reloj del título. `native-linux/src/physics_hooks.c::__wrap_sub_000E6D60` observa después de una única actualización. La captura histórica privada U contiene 1.193 muestras válidas de una pelota con paso binario 1/60, incluidos cambios de ritmo durante repeticiones. | Mantener las ecuaciones y el orden de corrección. Extraer estado e integrar con un reloj de simulación independiente. Alta por ejes, unidades, escrituras del paso y orden de contactos. | Reproducir los mismos insumos y comparar trayectoria, velocidad, seriales, secuencia de contactos y marcador al mismo tick en ambos SO. Fijar tolerancias a partir de la variación de la referencia. El nombre semántico de cada bit de contacto queda por demostrar. |
| E03. Jugadores, esqueletos y animación | PARTIAL | `native-linux/src/crowd_pose_trace.c::sub_000B7C70` observa un escritor del público antes/después del original. `actor_draw_hooks.c` observa sitios concretos, entre ellos `sub_000862B0`. En datos de análisis de Game hay referencias a `CAnimActionContextDef`. OOO/FIG aportan mallas y paletas (R03). No se ha trazado el mezclador completo de tenistas, público y objetos. | Identificar productores de poses, clips, transiciones e impactos. Mantener lógica AOT y entregar poses tipadas al render PC. Alta por skinning, eventos y coordinación golpe→pelota. | Comparar jerarquías, matrices y poses a ticks equivalentes en saque, carrera, golpe, público y repetición. El usuario valida animaciones y transiciones. Cada pose reproducida debe tener un productor identificado. |
| E04. IA del rival y decisiones | UNKNOWN | En `native-linux/analysis/game/disasm/strings.json` constan `PlayerAI.cpp` (referencia 0x90FE8), `PlayerAIScript.cpp` (0x911AE) y `PlayerAIKernel.cpp` (0xA8D1F). Son puntos de investigación. No se verificaron el punto único de entrada, las semillas ni la ruta de scripts activa de la IA. | Partir de referencias cruzadas, identificar entradas de pista/pelota, estado de dificultad y salida de movimiento/golpe. Reutilizar decisiones originales mediante interfaz PC. Alta por azar y dependencia de animación. | Demostrar primero productor/consumidor por traza. Comparar decisiones con estado y semilla controlados si se identifica el generador, o registrar distribución y variación de referencia por dificultad cuando no sea determinista. |
| E05. Scripts, menús y eventos RUI/Rapid | INTERPRETED | `native-linux/src/menu_pc_entries.c::sub_0011D4D0` sustituye chunks acotados y devuelve control al original. En `native-linux/src/recomp/menu/recomp_0029.c`, `sub_0011D4D0_gen` llama a `sub_001253B0`. El análisis privado de Menu traza carga 0x1252E0 y ejecución 0x125380/0x124510. `native-linux/tools/rui_scene_inventory.py::decode` lee offline únicamente tablas y literales admitidos. `native-linux/tools/menu_graphics_scene.py::reset_menu_panels` normaliza las cuatro entradas y la visibilidad del selector de Carrera al preparar el menú v5. `native-linux/src/menu_loading_ball_hooks.c` retira el indicador cuando se rechaza una carga. La VM de scripting interpreta bytecode de contenido; la CPU principal sigue su ruta AOT. | Convertir tablas declarativas a datos versionados y migrar funciones y órdenes dinámicas a acciones explícitas según sus usos. Alta por callbacks, orden de ejecución y escenas que el conversor rechaza. | Comparar controles, foco, texto y acciones con la VM existente en copias privadas. Inventariar chunks dinámicos fuera del subconjunto. El usuario comprueba menú, pausa y creador. Cero entradas a la VM heredada en cada escena cerrada. |
| E06. Cámara y repetición | COMPATIBILITY_LAYER | `native-linux/src/replay_sample_hooks.c::sub_000FFBC0/sub_000FF0B0` pasan al original. En Game USA, `scene_rate_hooks.c` mantiene las 30 imágenes por segundo de repeticiones y escenas entre puntos y mide su ritmo, y `scene_rate_adapter.c` decide qué imágenes se sustituyen por la anterior en los cambios de cámara. `native-linux/src/video_hooks.c::__wrap_sub_0006D150` adapta rectángulos de repetición de 640×480 a partir del destinatario y la dirección de retorno. Estado grabado → cámara y vistas → render. La investigación privada 120 detectó desfase entre cálculo/consumo de cámara y cobertura incompleta de actores/draws. | Exponer muestras inmutables por tick y vista, conservar el orden de cortes y filtros y entregar cámara/poses a un render independiente. Alta por cortes, escalas y memoria prestada. | Comparar cuatro paneles, restablecimiento del viewport, eventos, orden de muestras y cámara en las mismas repeticiones. Medir por separado pasos de simulación, presentaciones y fotogramas distintos. |
| E07. Cinemáticas y vídeo | COMPATIBILITY_LAYER | En Boot se sustituyen las llamadas a UpdateOverlay y EnableOverlay. La decodificación y el salto de la secuencia siguen en el código recompilado. En Menu se conserva la ruta XMV → `sub_000F7EF0` (`native-linux/src/recomp/menu/recomp_0024.c`) → `sub_0016954C` (`recomp_0047.c`) → superficies YUY2 alternas → consumidor de textura. `menu_movie_capture.c::topspin_menu_movie_capture_after` observa una ruta. El player WMV optativo de `vendor/xboxrecomp/src/video/video_player.c::video_open` es otro camino. El inventario privado incluye CinematicsMen/Women.wad; su contenido y su relación con secuencias en motor requieren clasificación. | Validar, en instalación privada, conversión offline de XMV a contenedor/codec probado o decodificador compartido (candidato FFmpeg), con textura y reloj PC. Mantener las secuencias en motor como escenas. Alta por PTS, formato de color, salto e intercalado audiovisual. | Comparar número y orden de cuadros, color, duración y audio en introducción, selección y escuela; verificar skip/retorno y escenas en motor. Admitir material negro cuando el original lo sea. |

### Recursos y datos

| ID y función | Estado | Evidencia, entrada → salida y dependencia | Sustitución propuesta, dificultad y riesgo | Aceptación en Windows y Linux |
|---|---|---|---|---|
| R01. Instalación y preparación offline | NATIVE | `portable/xdvdfs.py::XboxISO` y `portable/install.py::install/prepare_resources` leen la ISO local, comprueban huellas de los XBE y preparan archivos/cachés mediante `native-linux/tools/setup_game.py::prepare`. Es una herramienta de PC. La validación de v0.1.4 registró la copia de 766 archivos con SHA256 coincidente y traslado posterior en ambos SO. | Extender ese punto para producir cachés privadas versionadas y reproducibles. Media por cancelación, falta de espacio y actualización de instalación. | Repetir ISO admitida, alterada e incompleta, cancelación/reintento, rutas Unicode y traslado. Verificar hashes, originales y partidas en los dos sistemas. |
| R02. Archivos de datos y compresión | PARTIAL | `native-linux/tools/character_formats.py::_archive/rebuild_pam/unpack_zlb/Pml` parsea PAM_PAK, PAM-ZLB y PML. `native-linux/tools/rui_scene_inventory.py::inventory` lee recursos RUI en ZIP. El preparador cubre recursos concretos. El directorio de assets y los workers todavía consumen archivos originales (E01, E05, E07). Audio XSB/XWB pertenece además al inventario de audio. | Ampliar por formato y consumidor un catálogo con fuente, versión e identidad, empleando los lectores existentes y zlib. Media-alta por jerarquía, CRC, codificación y compatibilidad de acceso. | Corpus privado con originales y archivos truncados; probar identificación correcta, reversión a original, acceso y caché reproducibles. Completar cada formato cuando todos sus consumidores estén trazados y lean su representación PC. |
| R03. Modelos, texturas, animaciones y materiales | PARTIAL | `native-linux/tools/character_formats.py::parse_model/parse_figure/parse_texpak/validate_models` valida OOO, FIG, Tex.pak, paletas, índices, pesos y niveles mip. `prepare_characters.py::prepare` usa plantillas Xbox y genera conjuntos compatibles con dos atuendos. Hay originales DDS/XPR, contenidos de cancha y clips fuera de ese conversor. Las curvas de animación y cobertura de escenarios permanecen abiertas. | Ampliar el catálogo por uso real; representar mallas, esqueletos, materiales, mips y clips con datos independientes del puntero Xbox. Conservar bloques BC y pesos cuando sean equivalentes. Alta por LOD, IDs de material compartidos y pieles/pelo. | Verificar vértices, pesos, paletas, mips y materiales con dos atletas y los LOD pertinentes. Comparar poses contra E03 y texturas/canchas en ambos SO. Sin recursos protegidos en la distribución. |
| R04. Paquetes de tenistas y vista por sesión | PARTIAL | `native-linux/tools/character_packages.py::collect_replacements/asset_session` valida el formato `maxspin-character-v1`, combina cambios y crea una vista por sesión en Linux. Windows usa el mismo compositor en `character_session.py::export_session`, `windows/native/src/character_launcher.c::topspin_windows_characters_begin` y `character_windows.c::topspin_windows_character_route` al abrir recursos del disco invitado. `slot_info` identifica el orden visual masculino confirmado y el femenino provisional. | Conservar validador y formato públicos, adaptar la salida del compositor al catálogo PC compartido. Media por remapeo de slots, originales de reserva, cambios concurrentes y retorno tras cierre o error. | Dos paquetes válidos y uno inválido, conflictos, cambio en disco a media sesión, ambas tenidas, restauración al terminar y originales/partidas íntegros. Comparar hashes y orden visible de los 32 slots en ambos sistemas. Aprobación visual por usuario. |

### Construcción y distribución de PC

| ID y función | Estado | Evidencia, entrada → salida | Propuesta, dificultad y riesgo | Aceptación en Windows y Linux |
| --- | --- | --- | --- | --- |
| T01 · Generación, builds y relink | PARTIAL | `native-linux/pipeline.py::main`, `native-linux/CMakeLists.txt::topspin_add_image`, `windows/native/prepare_sdk.py`, `tools/pack_release.py::Relink`. XBE + semillas + SDK parcheado → C → nueve ejecutables y propietario de ventana por SO. Los archivos v0.1.4 acreditan x86-64 en ambos. | Conservar compiladores nativos por plataforma y fijar inputs, parches y listas de objetos por imagen. Media-alta por generaciones privadas y diferencias de compilador. | Reproducción desde un directorio vacío en ambos equipos, relink con SDK modificado, cotejo del manifiesto de insumos y prueba de las funciones afectadas. Investigar los ocho fallos históricos del conjunto upstream. |
| T02 · Contrato de prestaciones y empaquetado | NATIVE | `tools/pack_release.py::load_feature_parity/package`, `tools/check_feature_parity.py::main`, `FEATURES.json`, `tests/test_pack_release.py`. Declaraciones de 33 prestaciones y artefactos → archivo por plataforma con manifiesto. El empaquetado y el archivado validan [Straight to Game](VALIDATION.md#inicio-directo-desde-recomplauncher) en el perfil de RecompLauncher. El archivo final se contrasta con el manifiesto y la huella del paquete. | Mantener esta puerta del empaquetado y asociar a cada revisión una evidencia funcional por plataforma. Media por falsas equivalencias de una declaración. | Rechazar una diferencia de revisión, comprobar hashes de binarios y fuente, relink y avisos de terceros. Para publicar cada prestación modificada debe superar además su caso de juego o integración bilateral. |

## Evidencia disponible por plataforma

R17 verificó en Bazzite y Windows las tres rutinas de publicación de cada modo, el orden de la cola y la instalación con recursos USA. En R18 Windows reprodujo y corrigió los fallos de recursos pendientes y las selecciones fuera de los límites de dibujo. Bazzite confirmó las correcciones de R18 en llvmpipe. R19 añadió la comparación de datos de geometría de Windows. Los ensayos sobre Vulkan y memoria sintética no cubren los relevos durante una partida.

El estado de migración común figura en cada fila. Esta tabla registra hasta dónde llega la verificación real de cada grupo. Las aceptaciones que exceden el alcance histórico siguen pendientes en ambos sistemas.

| IDs | Linux x86-64 | Windows x86-64 |
| --- | --- | --- |
| C01–C04, S01–S03 | Nueve ELF en paquete. Símbolos de ABI, inicialización y dispositivos en Game local. Existen capturas de física y tiempo Linux. | Nueve PE32+ en paquete. Código derivado con checkpoints y contratos históricos de hilos/CPU. |
| S04–S07 | Rutas, preparaciones y traslado probados en v0.1.4. Antecedentes limitados de cambios de modo y carga de Carrera. | Pruebas históricas de rutas, helper, transacciones/contratos y traslado. El saque documentado cubre un cambio de modo. Carrera completa pendiente. |
| S08–S09 | Menú de System Link documentado en una revisión privada. Uso efectivo de cada servicio de integridad pendiente. | Código/importaciones inspeccionados. Sin partida de red acreditada ni vectores completos del título. |
| G01–G10, A01–A06 | Log de la consola portátil Linux con Vulkan y PCM, raster 4K verificado históricamente en pistas concretas. Efectos, cobertura de shaders, bancos y sincronía completos pendientes. | Log con Vulkan y XAudio2. Sin evidencia equivalente de raster 4K y 120 FPS con física y sonido correctos. Stubs y caminos alternativos señalados por fila. |
| I01–I04 | Adaptadores de los nueve modos, mando virtual SDL3, foco del XID adjunto y teclas mantenidas durante el relevo. Pendientes dispositivos físicos y vibración. | Tres puntos de lectura por modo, mando virtual, teclado y foco del HWND. Pendientes puertos y familias en hardware. |
| E01–E07 | Física de pelota de una secuencia, ejemplos de repetición y vídeo, Carrera existente. IA sin mapa verificado. | Evidencia acotada de Menú → Exhibición → saque. Sin recorrido equivalente verificado para IA, repeticiones, vídeos o Carrera en v0.1.4. |
| R01–R04 | Instalación y caché trasladadas, preparador de atletas y aceptación visual histórica acotada. | Instalación y traslado, preparador compartido y prueba nativa del lector. Falta confirmar los mismos casos visuales y el orden de los 32 puestos. |
| T01–T02 | En Linux R14b se reconstruyó el runtime y se reenlazaron los diez ejecutables. Se comprobó la actualización desde R12b en el tar y en el AppImage. | En Windows R14b se reconstruyó el runtime y se reenlazaron los nueve modos y el supervisor desde una copia privada del paquete. |

Para reproducir la referencia, leer el [registro](PROGRESS.md), que resume la instalación de v0.1.4, y la página de [Windows](../windows.md). Las trazas originales de física, vídeo y menús se conservan en el archivo privado y no se publican.
