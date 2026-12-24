# Arquitectura de ejecución y objetivo

## Alta del jugador al entrar en cada modo

El inicio consulta los puertos ya anunciados en ese proceso. La primera
actualización obtiene la lista de SDL3 y entrega las altas pendientes.
El código de cada modo abre un solo identificador por puerto y conserva
sus comprobaciones de conexión. Un mando asociado al teclado ocupa una
sola plaza. No se genera una pulsación ni se fuerza un cambio de escena.

## Vistas de textura

El lector reconoce rangos crecientes completos o parciales dentro de
cuatro bloques de 16 palabras. El ejecutor decodifica los campos escritos
en orden y valida una vez por vista afectada. Una escritura parcial de un
formato lineal mantiene las dimensiones anteriores hasta recibir el
rectángulo. La instrumentación por palabra, las escrituras repetidas y
los cruces a otra clase de comandos conservan el lector individual.

## Pulsaciones en PC

SDL notifica al observador los botones pulsados por identificador de
dispositivo. El hilo lector combina esos cambios con los botones
sostenidos bajo el bloqueo de la misma muestra SDL. Los ejes conservan
su última posición. El observador solo toca una tabla breve con un
bloqueo propio y nunca toma el bloqueo del lector. Así se conserva un
toque completo entre consultas sin reenviar un botón al soltarlo.

Los cambios de foco, asignaciones y entrada a la interfaz de PC limpian
los cambios pendientes. Se excluyen los botones ya mantenidos al recuperar
el foco. Los reintentos de apertura se espacian 500 ms si SDL enumera un
dispositivo aún inaccesible. Para un mando estándar, las cuatro etiquetas
en orden físico identifican la familia antes del primer movimiento.
La selección manual conserva prioridad.

## Entrega de una solicitud de pantalla

El ejecutor escribe una orden y libera el índice de producción. El reloj
conserva la entrada hasta completar la petición o activar su notificación
de compatibilidad. Así, una cola vacía implica que el trabajo anterior ya
es visible para el ejecutor. El aviso de progreso se envía después de
liberar la entrada.

`pc_frame_dispatch.inc` exige que el dispositivo admita trabajo, la cola
de callbacks esté vacía y el reloj pueda tomar el turno de despacho.
`display_submit` comprueba el propietario y el estado del dispositivo.
Para el tipo 1 del canal 0, separa dirección, intervalo y permiso de
entrega inmediata. Selecciona el primer pulso válido dentro del contador
de 32 bits, escribe el destino y lo ofrece al mismo consumidor que usa
`display_tick`. Las peticiones futuras esperan al reloj. Un callback de
intercambio necesita el tiempo que calculaba la rutina anterior, de modo
que conserva el camino completo. La selección de pantalla no libera
memoria de Vulkan. Cada envío sigue esperando su propia señal de GPU.

## Música instalada

Los siete lectores de `config/music-streams.json` comprueban que existe
el banco antes de preparar su ruta de lectura. En esa llamada concreta,
`pc_music.c` comprueba la identidad que validó el arranque, la dirección de
retorno, los límites de la pila y los dos nombres. Solo admite las cinco
parejas conocidas de nombre de banco y CRC32 decimal de la caché. Copia
el nombre ya validado al espacio de la ruta de lectura y deja que el lector
configure la apertura, los paquetes y la entrega a XACT como de costumbre.
El archivo y la firma de una caché anterior quedan intactos.

Boot y Stop no usan este punto de entrada. Las demás llamadas al copiador,
incluidas otras operaciones de Game, Online y Training, conservan su ruta.
Para comparar en una ejecución, `TOPSPIN_NATIVE_MUSIC=0` restaura la copia
del banco. No afecta a los efectos de sonido ni cambia el formato de audio.

## Materiales de superficie

El adaptador elige la familia del material al recibir las operaciones
de color y transparencia. Mantiene los colores animados en el búfer de
constantes. En cada dibujo comprueba de nuevo las imágenes enlazadas
antes de seleccionar el programa incorporado. Un cambio de vista,
una clave de color, una comparación de profundidad o una segunda textura
con coordenadas en píxeles pueden requerir el programa general.

Los materiales identificados conservan una copia de las palabras de
entrada. Se expanden al consultar el estado completo o al solicitar un
programa general. Los datos de diagnóstico conservan el tamaño y el
contenido de la estructura original. Los descriptores y el estado
dinámico de Vulkan siguen siendo comunes a ambos recorridos.

El lector de comandos separa las cargas de datos del resto de métodos.
Si una publicación termina en medio de un paquete, entrega únicamente el
prefijo disponible. El resto se reanuda desde el cursor exacto. Los índices
por parejas, los índices individuales, los intervalos de vértices y los
datos en línea se incorporan al mismo lote de dibujo. Los programas y las
constantes se copian por tramos con su versión y su posición de escritura.
Un intervalo rechazado se procesa desde el primer elemento sin duplicar
ninguno. El observador individual y los métodos que cambian de función en
el mismo paquete siguen recibiendo cada escritura en su orden original.

El propietario de la ventana fija la resolución de salida para la sesión.
Con el dispositivo elegido y antes de crear el lienzo, el adaptador de
Vulkan consulta los requisitos de las imágenes de color y profundidad a
tamaño normal y doble. Se destruyen las imágenes de consulta sin asociarles
memoria. La política del título calcula qué tamaños caben en el presupuesto
de superficies y conserva esa lista para la página de opciones. Los modos
comparten la misma política. La presentación sigue usando el tamaño de la
ventana, también cuando se reduce la resolución interna.

En el hilo gráfico, la operación que envía el trabajo pendiente devuelve
éxito al confirmar la valla o si no había nada pendiente. Un tiempo de
espera agotado deja los recursos retenidos hasta la salida del proceso.
La ruta de capturas, el reciclaje de superficies y la prueba de coherencia
del jugador comprueban ese resultado antes de liberar o publicar datos.

Al terminar de escribir un lote, la CPU ordena las escrituras antes de
exponer el cursor al consumidor de PC. Hay una única posición compartida.
La escritura la publica con semántica de liberación y el lector la adquiere
antes de consultar los comandos. Si el modo es Partido, la asociación entre
escena y lote queda registrada antes de publicar. La barrera conserva el
valor de registro que espera el código recompilado sin pasar por el fallo
de página del vaciado de caché de la consola.

El hilo gráfico toma el número de aviso antes de atender trabajo. Solo
puede dormir tras alcanzar el cursor, sin métodos bloqueados ni relojes
auxiliares que requieran servicio continuo. Vuelve a comprobar el número
antes de esperar en la dirección de memoria. Cada lote, petición de trabajo
o actualización de vídeo lo despierta. La espera tiene un límite solicitado
de 1 ms para atender otros servicios. Si no se concede el temporizador fino
o falta el reloj dedicado, se conserva la cesión de CPU anterior.

El reloj monotónico del equipo entrega cada pulso simple al dispositivo
de pantalla que registró el módulo USA. La función `pc_display_deliver`
verifica que no hay trabajos aplazados anteriores ni otra fuente pendiente.
Con el bloqueo del planificador tomado, `display_tick` avanza la serie,
consume las entradas disponibles y notifica al evento ya usado por el
juego. Se comparten entre los hilos un único origen del reloj y una única
tabla de eventos. Esta vía evita construir y ejecutar la interrupción y
su rutina diferida en cada pulso simple.

Un temporizador simultáneo, trabajo gráfico pendiente, un callback propio,
una cola sin identificar o una transición de dispositivo conservan el
despacho completo. La imagen compilada conserva comprobaciones de las dos
funciones registradas y del propietario. Para comparar ambos recorridos
se puede desactivar únicamente el pulso directo con
`TOPSPIN_NATIVE_VBLANK=0`.

Las nueve imágenes USA comparten el consumidor de fotogramas de
`pc_frame_queue.c`. CMake verifica la función generada contra su huella
y deriva una unidad privada dentro del directorio de compilación. La
entrada directa cubre también las llamadas del mismo fichero. El adaptador
comprueba la identidad de la imagen y la cola en ejecución. Una disposición
desconocida conserva la ruta anterior. La simulación sigue marcando el
número de serie y el momento de cada interrupción.

Cada entrada lista actualiza la dirección que observan los lectores del
título y despierta al productor. La curva opcional de 256 colores pasa
por una copia protegida al hilo que posee Vulkan. Ese hilo toma la última
curva al presentar. La imagen del juego queda intacta para las texturas
y para el siguiente fotograma. La pasada de color precede al plano de vídeo.
La captura de salida lee el mismo resultado que consume la presentación.

El menú preparado en el equipo del jugador tiene versión propia. El
instalador y RecompLauncher usan la misma transformación de la escena
USA. Los cuatro caminos de entrada restablecen el panel de Carrera
mientras sigue bloqueada la entrada. La versión de la escena y sus
huellas se comprueban antes de habilitar las opciones de PC.

El arranque Boot entrega al compositor Vulkan la parte visible de cada
superficie YUY2 del decodificador. La copia en CPU termina antes de que el
decodificador vuelva a usar su memoria. El hilo de renderizado toma la imagen
más reciente al presentar o cuando no tiene trabajo pendiente. El mismo
camino de presentación registra los tiempos, el primer fotograma de la
ventana y las capturas. La imagen del juego se conserva bajo el vídeo.

La compilación nativa genera 17 módulos de SPIR-V a partir del código
gráfico incluido en el proyecto. Durante la instalación, el asistente y
RecompLauncher usan el mismo [lector](../../portable/shader_cache.py) y
el preparador de CPU `MaxSpin-ShaderPrep`. Este último no abre una ventana
ni necesita una GPU. Los programas derivados del disco permanecen en el
directorio de caché de cada instalación. La clave incluye las instrucciones
hasta FINAL, los atributos, la revisión del emisor y los parámetros de
compilación. El lector estático de instalación inspecciona las tablas con
cabecera, las matrices crudas en D3D y las escrituras de constantes de un
constructor de programas en la sección de código. No ejecuta el archivo
del jugador. Las constantes se actualizan al dibujar. Una caché ausente o
con un hash incorrecto permite la traducción dinámica. Un error de memoria
o la pérdida de la GPU conservan el tratamiento de fallos del dispositivo.

## Desde la instalación hasta el primer fotograma

```mermaid
flowchart TD
    ISO["Top Spin USA · ISO, XISO o carpeta extraída"] --> EX["XDVDFS, certificado y nueve identidades"]
    RL["RecompLauncher · Easy Setup"] --> EX
    RL --> PLAY["Play · supervisión hasta el cierre del último modo"]
    PLAY --> HOST
    XBE["Nueve XBE y semillas · desarrollo"] --> AOT["xboxrecomp · traducción offline a C"]
    AOT --> CC["CMake y compilador de PC"]
    CC --> L["Nueve ejecutables ELF64"]
    CC --> W["Nueve ejecutables PE32+"]
    EX --> INST["Assets y recursos preparados · Saves y Settings separados"]
    INST --> HOST["Supervisor Linux o Windows · ventana persistente"]
    L --> HOST
    W --> HOST
    HOST --> GAME["Trabajador del modo · lógica x86 recompilada"]
    INST --> MAP["Mapa Xbox de RAM, secciones del XBE, VA y MMIO"]
    GAME <--> MAP
    GAME --> K["Compatibilidad · kernel, hilos, reloj e importaciones"]
    K --> OS["POSIX / Win32"]
    K --> HAND["Página de firmware · transición exacta de 4096 bytes"]
    HAND --> HOST
    GAME --> UI["Scripts y UI del título · interpretación y recursos"]
    GAME --> PB["Emulación · comandos y estado NV2A"]
    PB --> VS["Traducción o interpretación de shaders originales"]
    VS --> GEOM["PcVkMesh y vértices de pantalla · validación del programa y topología"]
    GEOM --> VK["Vulkan · pases, profundidad, texturas, composición y presentación"]
    VK --> WIN["Ventana persistente · HWND o X11"]
    GAME --> APU["Emulación · voces MCPX y AC’97 · efectos GP/EP parciales"]
    APU --> PCM["Mezcla de un período de 256 tramas y acumulación PCM"]
    PCM --> AUDIO["Salida de PC · SDL3 / XAudio2 o waveOut"]
    PAD["Mando físico o teclado"] --> SDL["Entrada del host y acciones"]
    SDL --> USB["Compatibilidad USB y OHCI · diagnóstico y consumidores pendientes"]
    USB --> GAME
    SDL --> DIRECT["Detección, puertos, acciones y lectura directa en los nueve modos"]
    DIRECT --> GAME
    GAME --> RUMBLE["Vibración por puerto · actualización y parada para SDL3"]
    GAME -.-> USB
    RUMBLE --> SDL
```

**Ruta trazada en fuente.** `portable/install.py::launch_command` fija el entorno y el estado portátil. En Linux, `native-linux/launch.py::supervise` coordina el proceso de cada modo y el propietario SDL de ventana X11. En Windows, `windows/native/src/launcher_windows.c::wWinMain` crea el HWND y los procesos. `native-linux/src/main.c::run_guest` configura RAM, APU, AC’97, NV2A, el dispositivo gráfico, el kernel y la página de arranque antes de llamar a la entrada AOT. En el disco USA verificado, [el adaptador de puertos](../../native-linux/src/port_host.c) arranca con SDL3. El concentrador OHCI se inicia solo cuando se requiere la ruta USB de compatibilidad. La ventana de PC puede sobrevivir a un cambio de imagen mientras se reemplaza el trabajador. [Entrada portátil](../../portable/install.py) · [Arranque del juego](../../native-linux/src/main.c) · [CMake compartido](../../native-linux/CMakeLists.txt)

**Diciembre de 2026.** El asistente autónomo conserva la instalación y sus partidas. Con RecompLauncher, [el supervisor del perfil](../../portable/recomplauncher.py) espera hasta que termina el último modo y devuelve el código de salida. Los datos administrados, el registro rotativo y la caché quedan separados del paquete. Las dos rutas comparten validación de disco y selección del mando. Una opción de glifos por sí sola mantiene la ruta de guardado elegida.

[La interfaz de dibujo de PC](../../vendor/xboxrecomp/src/d3d/pc_vulkan.h) permite enviar geometría, texturas y estados sin construir objetos COM en los pasos migrados. La lectura anterior de comandos, los formatos de recurso del título y las equivalencias de sus programas todavía forman parte del motor. Los lectores de mando nativos conservan la estructura de salida esperada por la lógica recompilada. La [matriz de diciembre](PC-2026-12.md) distingue lo que se midió de lo que falta observar en el juego.

La cola Vulkan recibe un semáforo por imagen de la ventana. El envío gráfico espera a adquirir la imagen y señala el semáforo para que la presentación pueda encolarse antes de la espera de CPU. La CPU sigue esperando la finalización para reutilizar sus búferes. Al cambiar de cadena se retiran todas las señales anteriores. Si el controlador rechaza una presentación, no se vuelve a adquirir sobre esa cadena. La [guía del grupo Khronos](https://docs.vulkan.org/guide/latest/swapchain_semaphore_reuse.html) explica por qué la espera de dibujo por sí sola no acredita el consumo del semáforo por el compositor.

**Cuándo hay interpretación.** En la CPU principal se siguieron llamadas compiladas y tablas de destinos. En GPU, `nv2a_pb_exec.c` procesa órdenes del chip y una alternativa evalúa instrucciones de vértice en software. En los scripts se ejecuta lógica del título de otra naturaleza. En audio los stubs GP/EP reconstruyen parcialmente la salida, sin acreditar que se esté ejecutando el programa DSP original. La presencia de código de referencia, servicios opcionales o pruebas del SDK no los convierte en rutas activas de cada escena. [Inventario con entradas y condiciones por ruta](SUBSYSTEMS.md)

## Motor propuesto para Windows y Linux

```mermaid
flowchart LR
    DISC["Instalación · ISO del usuario y paquetes válidos"] --> COOK["Conversión local por versión, manifest y hashes"]
    COOK --> DATA["Datos PC · mallas, texturas, UI, clips y bancos"]
    ACT["SDL3 · dispositivo, posición, ejes y vibración"] <--> GAME["Lógica del juego compilada · acciones y servicios tipados"]
    DATA --> GAME
    SYS["Servicios PC · ficheros, tareas, reloj y guardado"] <--> GAME
    GAME --> SIM["Simulación con paso medido y estados por tick"]
    SIM --> SCENE["Escena · cámara, piel, pelota, UI y efectos"]
    SCENE --> R["Renderizador Vulkan · materiales y pases explícitos"]
    R --> FRAME["Presentación y ventana PC"]
    SIM --> MIX["Eventos, voces y mezcla DSP en CPU"]
    MIX --> OUT["Dispositivo de audio de PC"]
    GAME --> MODE["Cambio de modo tipado"]
    MODE --> GAME
```

| Contrato propuesto | Productor, consumidor y decisión |
| --- | --- |
| Código y servicios | Mantener funciones AOT puras. Convertir una frontera a la vez a argumentos, retornos y recursos tipados. Sustituir objetos de kernel, direcciones físicas, registros guardados y accesos a dispositivos al migrar el último consumidor. No hace falta unir los nueve procesos para obtener natividad. |
| Entrada, UI y vibración | Un estado por jugador con secuencia, foco y contexto de menú/partido. Acciones y glifos consultan el mismo vínculo físico. SDL3 ya ofrece la etiqueta del botón del dispositivo cuando está disponible. El selector manual resuelve un dispositivo virtual ambiguo. [Consulta de etiquetas de SDL3](https://wiki.libsdl.org/SDL3/SDL_GetGamepadButtonLabel) |
| Render | Conservar la inversión en Vulkan en ambos sistemas. El motor envía una escena o un pase tipado, el backend elige buffers, imágenes, barreras y presentación. Preparar variantes SPIR-V durante la conversión local o el build según la procedencia del shader. Medir por separado los recursos creados, el tamaño de los pases y la salida. [Formato de shaders de Vulkan](https://docs.vulkan.org/guide/latest/what_is_spirv.html) |
| Audio y vídeo | Un reloj de muestras gobierna voces y streaming. Reconstruir en CPU los efectos efectivamente identificados, decodificar contenido a PCM y vídeo con tiempos conocidos. SDL3 es candidata compartida para dispositivo, conversión y canales. La selección final exige comparar muestras, latencia y costes en ambos equipos. [Flujos de audio de SDL3](https://wiki.libsdl.org/SDL3/SDL_AudioStream) |
| Archivo y estado | Catálogo local de recursos inmutables, capas de sustitución aprobadas y carpetas separadas de usuario. Un servicio de guardado valida y publica transacciones de forma atómica. La lectura de partidas históricas y el retorno a la versión anterior son condiciones de cierre. |
| Sesiones y modos | Un mensaje de transición de PC debe contener modo de destino, participantes, reglas y estado probado. Hasta conocer todos los consumidores, conservar la página original como oráculo privado. La migración empieza por una transición medible y conserva ventana, control activo y sesión de tenistas. |
| Tiempo y modernización | Medir simulación, envío a la GPU y presentación por separado. Los estados de cámara, pose, pelota y efectos deben conservar identidad y tiempos entre ticks. Interpolar imagen o estado visual se declarará como tal. El modo original seguirá disponible. |
| Generación y distribución | Mantener CMake y los dos artefactos nativos. Regenerar usando recursos del usuario, guardar versión de esquema y hashes de entrada/salida. El instalador compartido puede seguir usando Python y Qt: es una herramienta del anfitrión, ajena a la CPU Xbox. Mantener las condiciones de relink y el contrato de paridad del repositorio. |

Durante la transición, cada adaptador debe tener un punto observable de entrada y una prueba que falle si el consumidor migrado vuelve a entrar en el dispositivo antiguo. El orden y las condiciones de retiro están en el [roadmap](ROADMAP.md).

## Opciones gráficas que debe conservar el diseño

Partir de un modo de fidelidad con filtros, mezcla y cadencia del original. Ofrecer bilineal, trilineal, anisotropía y AA según capacidades y tipo de recurso. Mantener direccionamiento de texeles y filtrado puntual en UI o arte que lo requiera. En el menú actual Super-xBR 2×/4× afecta a sprites seleccionados. La configuración actual acepta SSAA 2×2 en los seis tamaños nominales, hasta 2160p. Medir nitidez y coste antes de ofrecer otra combinación.

16:9 y resoluciones internas hasta 3840 × 2160 son el objetivo común. Ultrawide queda como ampliación opcional tras validar proyección, HUD, zonas seguras, repeticiones y paneles de vídeo. Evaluar Steam Deck por separado con el mismo binario Linux y anotar dispositivo, resolución y frecuencia probados. El resultado de la consola portátil Linux corresponde al hardware de esa captura.
