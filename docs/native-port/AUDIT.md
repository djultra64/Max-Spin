# Auditoría de Max Spin

## 2027-01-01 · Correcciones locales posteriores a 0.4.0

El defecto en la integrada Radeon de Raphael (1002:164e) se reproduce al
dibujar con índices en la HTPC. Persiste con índices de 16 y 32 bits. El
envío de los mismos vértices en orden de dibujo elimina el defecto en las
tomas de saque, repetición y regreso. La comparación aísla el camino de
dibujo, sin determinar por sí sola si el fallo es del controlador.

La entrada en repetición reservaba un turno para una imagen intermedia
antes de disponer de dos poses válidas. Ahora se presenta el original hasta
que haya una pareja confirmada. Aún hay picos de carga y variantes de
material que requieren preparación en el primer uso.

## 2027-01-01 · Candidata 0.4.0 de Exhibición y paquetes v2

Ambos arranques preparan una sesión de Exhibición con los archivos locales.
Los parches v2 se limitan a las dos equipaciones del atleta y las propiedades
permitidas. El lector v1 mantiene el reemplazo. Ningún paquete del usuario se
incluye en los archivos de código. La auditoría de imágenes, geometría y
autorización de cada paquete es independiente de la verificación técnica.

En Windows, la validación de los tenistas fija los directorios antecesores
sin compartir escritura. Una sustitución atómica de archivos dentro del mismo
directorio fallaba con el error 32. La página de 4096 bytes ahora se escribe
en un subdirectorio independiente y se mantienen los bloqueos de los tenistas.
El empaquetador comprueba la versión de glibc de los ejecutables y bibliotecas
ELF tanto del juego como del asistente. También excluye los parches .msd de
la distribución del programa.

La exportación por partes identifica las mallas del creador por huella en la
instalación local. Los datos nuevos de pelo y cinta siguen siendo aportes de
autoría. El archivo neutro usado para la correspondencia queda fuera del
paquete.

## 2027-01-01 · Tenistas y presentación de la pista, prueba 06

La franja gris de EXHIBITION en MatchIntro.ruirr comenzaba dentro de la
pantalla. IntroHud escala el conjunto a 0,923 y la textura tiene un margen
transparente. La geometría privada prolonga solo el lado izquierdo, desde la
cuarta columna de textura, manteniendo el bisel y la animación. Los paquetes
de revisión contienen archivos de vestuario completos derivados del disco.
No incluirlos en la fuente ni en una publicación sin revisar sus componentes.

## 2027-01-01 · Selector A de Exhibición, prueba 05

La pantalla anterior incrustaba un rectángulo con el fondo de la ficha antigua.
La nueva composición Vulkan lee por separado los números de cada perfil, las
métricas de NovaBlack y las estrellas. Del fotograma previo solo toma las bandas
con el título y las indicaciones de mando. La escena del juego aún administra
confirmación, audio, diálogos y paso al partido. Los recursos se extraen de la
instalación privada. Esta prueba no completa la migración gráfica.

## 2027-01-01 · Bordes de los menús de Exhibición, prueba 04

El menú principal y Ajustes comparten el video de la derecha. Su matriz original
dejaba el límite en 319,916 en un lienzo de 640. La generación de la copia
privada conserva el extremo izquierdo y le da dos unidades más de anchura.
En la selección de estadio había una segunda causa. La posición horizontal
del video era -1,91045, independiente de la foto y de las franjas del título.
Se centra sin alterar la escala de 640 × 350 ni el recorte vertical de Vulkan.

## 2027-01-01 · Selección de tenistas B, prueba local de Linux

El menú de exhibición individual masculina toma las acciones ya resueltas por el
juego. El carrusel guarda las dos elecciones y cada variante de pose. Los retratos
proceden de mallas del usuario con piel, ropa y raqueta, renderizadas de antemano
por Vulkan. El paso de presentación de Vulkan conserva el título, los glifos y los
atributos de la escena. Siguen activos el gestor original de jugadores, su lógica
de confirmación y los diálogos originales. La migración del juego completo sigue
abierta.

## 2027-01-01 · Control del partido y compilación de vértices, revisión 10

Para Game USA se comprueban 60 funciones en Linux. La versión anterior de
53 funciones es la última comprobada en Windows. Las siete incorporaciones
cubren el formato de vértices (1B2850), modo e inicio (1AB610 y 1B5B40),
constantes por bloques (1AAC50) y orden de cuadro (1AC5D0, 1ABD40 y 1B6060).
Se actualizó también 1B6250. Los registros de posición 32 a 35 mantienen su
validación específica al ampliar los tipos hasta 42.

Cuatro funciones que consultan el progreso
del lector usan los cursores de PC una vez verificada la imagen. El canal ficticio
sigue siendo memoria normal. Las señales de finalización se publican en la referencia
que espera el juego. Se comprueban el intervalo emitido y los cinco bits de posición
incluso cuando el contador vuelve a cero.

El propietario del reloj procesa los pulsos, las presentaciones y los avisos de espera.
Las operaciones 8 y 9 solo afectaban a registros del dispositivo anterior. Vulkan
conserva el orden sin generar una interrupción. Se contabilizan por separado las
notificaciones rechazadas y las que vuelven al despachador de compatibilidad.

La independencia es parcial. El productor recompilado sigue creando paquetes con
métodos y direcciones del dispositivo. El lector de partido procesa sus cabeceras,
saltos y llamadas. Los programas preparados se convierten en planes de vértices al
cargar el catálogo. Su identificación y las ediciones parciales aún requieren
datos originales. El arranque configura páginas de registros. Las cifras de
compatibilidad del reloj solo describen ese servicio.

## 2027-01-01 · Publicación de comandos y carga, revisión 9

La compilación comprueba 49 funciones de Game USA. La ruta de carga
0x1808F0 conserva la gestión del flujo, el cierre de bloque y los errores.
El motor consume literales y coincidencias completas en ventanas válidas.
El lote se detiene antes de consumir un símbolo que no pueda resolver.

La ruta directa del partido puede ejecutar una copia de PC de las palabras
publicadas. GET y PUT todavía coordinan la reserva y el progreso con Game.
La captura exige una asignación vigente y una publicación continua. Un
cambio de asignación, un salto sin validar o la falta de espacio conservan
el lector anterior. Las llamadas indirectas y el observador mantienen su
vista original. Las pausas permiten que Game cambie comandos aún pendientes.
Esta dependencia obliga a validar de nuevo el tramo antes de reanudar.

Quedan activos los avisos del dispositivo, los registros de compatibilidad,
las referencias a recursos compartidos, los comandos escritos en sitio,
los flujos de vértices múltiples y otras imágenes del título.

## 2027-01-01 · Dependencias de Game USA, revisión 8

La compilación verifica 48 funciones de la imagen de partido. Los puntos
nuevos son la descompresión de rotaciones (0x5C3B0), su mezcla (0x5C4A0),
la paleta doble (0x645A0) y la emisión de señales (0x1AA290). La última
iteración conserva el epílogo de Game para reproducir registros y estado
de coma flotante. Una jerarquía especial puede terminar el lote antes.

La ruta nativa de señales evita modificar los métodos publicados. Sigue
reservando 32 bytes con cuatro posiciones de lectura visibles para Game.
El consumidor refleja el progreso, el semáforo y los avisos en el dispositivo
de compatibilidad. Una ranura ocupada o el puente VPLI conservan la ruta
previa. Siguen pendientes las reservas y los cursores GET/PUT, las escrituras
directas y los saltos a bloques indirectos. La independencia del dispositivo
exige también resolver las vistas de memoria compartida, las texturas, los
dibujos con varios flujos y las demás imágenes del juego.

## 2027-01-01 · Límites de la cola de PC, revisión 7

El motor es dueño del contenido de los envíos por clave y de los vértices
que puede validar. Sigue dependiendo del orden de publicación de Game.
Las señales que el productor puede reescribir después de publicar obligan
a conservar el cursor compartido. Una copia indiscriminada del flujo
congelaría esas señales y podría bloquear una espera.

La migración aún requiere sustituir la reserva y las señales del juego,
los comandos pequeños escritos en sitio, los bloques indirectos y las
referencias a asignaciones de imágenes. La captura de geometría se limita
a un flujo intercalado. Los formatos incompatibles, los accesos dispersos,
las combinaciones de varios flujos y las rutas de CPU conservan la lectura
validada anterior. Quedan también las cargas de texturas y las copias con
alias. Los demás ejecutables conservan su ruta gráfica.

El contador de despertar anterior sumaba el exceso del temporizador aunque
no hubiera datos disponibles. Desde esta revisión mide el tiempo entre la
primera publicación detectada durante el reposo y la vuelta del lector.
Los valores antiguos y nuevos de ese contador no son comparables. Los
intervalos de presentación siguen medidos con el mismo reloj.

## 2027-01-01 · Entrada de imágenes y recursos de transición, revisión 6

El renderizador de partido trabaja con una descripción de almacenamiento
y una vista de muestreo por uso. El tamaño de un recorte no redefine una
imagen mayor ya existente. Las vistas de color que leen la propia imagen
en escritura conservan una copia independiente. La identidad de una
asignación se vuelve a comprobar para no leer una generación anterior.
Las pasadas de Game ya no necesitan el callback de selección de superficie
ni el callback de alias del adaptador anterior en la ruta de PC.

La entrada mantiene una frontera de compatibilidad. Los productores
interceptados aún reservan memoria y publican sus registros en la cola del
juego. El importador lee formatos de origen, direcciones y programas de la
instalación local. Siguen existiendo escrituras parciales de estado y rutas
de diagnóstico. Las demás imágenes del juego conservan su renderizador.
La precarga reduce la compilación de escenas conocidas. No reemplaza
la carga de animaciones ni la planificación de la simulación.

## 2027-01-01 · Qué se ha separado de Game en la revisión 5

El partido usa renderizado dinámico de Vulkan, un compilador de materiales
con operaciones tipadas y estados nativos de rasterización. La biblioteca
local evita volver a interpretar un programa de vértices conocido en cada
dibujo. Las mallas, poses, materiales y grupos de comandos interceptados
tienen entradas directas con validación de tamaño y límites.

Todavía hay dependencias del formato original. Los recursos y la identidad de
los programas se importan de la copia del usuario. Las escrituras de estado
no interceptadas, los cambios parciales de programa y los alias de destinos
dependen de memoria, posiciones de publicación y formatos del juego. El
lector de PC conserva compatibilidad con esos paquetes. El menú y las demás
imágenes conservan su ruta actual. Cero paquetes desconocidos y cero caídas a
CPU en una muestra no prueban independencia total ni cobertura de cada efecto.

## 2027-01-01 · Pose y transformaciones de vértices, revisión 4

Game USA entrega poses al renderizador de PC. La ruta cubierta resuelve la
jerarquía de articulaciones, la relación con la pose de referencia, el orden
de los huesos de cada malla y la transformación al espacio de dibujo. El
controlador de animación conserva la selección del gesto y el movimiento de
la raíz. Los controladores especializados pueden seguir haciendo parte del
trabajo en las rutinas recompiladas.

La ruta de PC resuelve las declaraciones de atributos, el desplazamiento
del primer vértice y la selección del programa. Reconoce las acumulaciones
afines y la proyección por flujo de datos. No requiere una tabla de números
de programa por tenista. Los restantes cálculos de material e iluminación
siguen usando la traducción de instrucciones y estados del juego.

La independencia completa sigue pendiente. Game conserva el formato de
recursos, código de entrada de los shaders, parte de los comandos y estados
de rasterización, la memoria y publicación de la cola, el controlador de
animación y la simulación. Las rutas de diagnóstico y las entradas fuera de
los límites conservan su comportamiento anterior. Las mediciones de GPU
en superficies fuera de pantalla no acreditan estabilidad de presentación.

La preparación local tiene una clave de SPIR-V propia para el compilador
de partido. La identidad incluye los atributos y el código hasta la marca
de fin. No depende de la posición de carga ni de las constantes de pose.
El juego todavía identifica los programas por la subida original y lee los
atributos requeridos. Los puntos, los fallos de caché y los programas
modificados se resuelven durante la ejecución.

## 2027-01-01 · Productores de escena y entrega de repeticiones, revisión 3

En Game USA se verifican las tres funciones recompiladas antes de derivarlas.
La ruta Vulkan experimental sustituye la escritura de índices de triángulos
y tiras que caben en la reserva, las cargas de una a cuatro filas completas
y los enlaces de textura cubiertos. La ruta comparte la cola y su orden de
publicación. Cada registro de PC contiene los datos necesarios para sobrevivir
a una publicación parcial. La prueba de memoria modifica la fuente antes
de terminar de leer la orden.

La cámara conserva objeto, ojo y objetivo como información del dibujo.
La pose son matrices de la paleta ya calculada. Quedan pendientes el árbol
de huesos, el cálculo de la vista y de la proyección, las declaraciones y
los datos de vértices, los programas originales y parte de los estados de
material, mezcla y profundidad. Se mantienen las instrucciones originales
para dibujos grandes o tipos no cubiertos. Aún hay dependencias de Xbox.

La temporización abandona el retardo adicional en una toma cuando ya ha
terminado el plan de interpolación y se han perdido originales. Se conservan
las pausas breves, el ritmo de la simulación y la prioridad del regreso a juego.

## 2027-01-01 · Lector y shaders del partido, revisión 2

El juego recompilado sigue produciendo órdenes, direcciones, constantes y
programas en formato Xbox. En el modo experimental el lector de Game interpreta
esa entrada y elige las operaciones de dibujo. Genera los shaders de vértices
y de materiales dinámicos y los compila con shaderc para Vulkan. Las nueve
familias de materiales de PC siguen disponibles. El modo de referencia permite
volver a probar los mismos datos con el lector y los traductores anteriores.

La revisión conserva la memoria del juego, los bancos de programas y constantes,
las operaciones matemáticas del evaluador, el estado de rasterización, las
subidas de recursos y la sincronización. También conserva el procesado de
superficies, las etiquetas de escena y la presentación. Eliminar el formato
Xbox de la entrada exige obtener mallas, poses y materiales antes de su
codificación. El trabajo actual no demuestra que todas las variantes de esos
datos estén cubiertas. Las secciones de la revisión 1 describen su estado previo.

## 2027-01-01 · Prueba del partido en Vulkan 1.3

El proceso de `TopSpin(Game).xbe` elige el renderizador una vez, antes de
abrir el dispositivo. Con `MAXSPIN_VK_MATCH=1` todas las órdenes de dibujo
del partido pasan por `pc_match_vk.inc`, incluidas las que esperan la
compilación y las que producen otra imagen para la repetición. No hay
selección por objeto. Sin esa variable se conserva la ruta Vulkan 1.1.
Si la GPU no admite renderizado dinámico en Vulkan 1.3 la prueba falla y
lo indica en el registro.

Se conservan la interpretación de comandos Xbox, la traducción de programas
de vértices y píxeles, la carga de recursos, el control temporal y la ventana.
Un error anterior al envío del dibujo puede afectar a ambos modos. El recuento
de dibujos omitidos solo detecta fallos al enlazar un pipeline en esta etapa.
La prueba es local y sigue pendiente la validación de juego en Linux.

**Versión 0.3.0.** Añade idioma del juego (inglés, francés o alemán),
`Settings/controls.ini`, límite de las reservas del montón invitado para el
fallo del Creador de jugadores y un resumen de tiempos de fotograma por
modo. En Game USA, las repeticiones y las escenas entre puntos conservan sus 30
pasos por segundo. G08 puede añadir imágenes en la presentación. SSAA 2×2 llega a un lienzo de
7680 × 4320. [Alcance y decisiones](PROGRESS.md) ·
[Estado de la validación](VALIDATION.md).

**S07 y G08 · Elección de interpolación.** El selector anterior del lanzador
controlaba `cinematic_fps` y el menú mostraba un límite que no se podía
ajustar. Ambos permiten elegir `interpolation`. Los archivos nuevos de Max Spin
guardan `on`. El lector y RecompLauncher interpretan la ausencia de la clave
como `pan` porque versiones anteriores omitían esa elección. La copia de
sesión y el valor efectivo de diagnóstico siguen separados del archivo editable.

**G08 · Presentación a 60 Hz.** La simulación conserva sus pasos originales.
En las trazas anteriores de Windows, cinco de 27 escenas abandonaron la
interpolación tras dos avisos de la pantalla. En los cinco casos, la segunda
imagen ya estaba en cola al llegar el primer aviso. La revisión 12 de
`native-frame-pacing` agrupa esos avisos para decidir la pausa y conserva
el recuento de imágenes tardías. Las esperas y los excesos de tiempo del
propio presentador se evalúan por separado. La cadencia visible sigue abierta.

Una recreación de la cadena, una pausa del reloj y un traslado a otra
pantalla invalidan las mediciones por igual. El bloqueo por retrasos de
pantalla sobrevivía incluso a un traslado real. La recuperación compara
la salida comunicada por la ventana y exige seis originales puntuales.
Una sustitución confirmada de un original sigue impidiendo el reintento.
El host puede mover la ventana mientras llega un aviso. El planificador
atribuye el retraso a la salida que originó la muestra. Una recuperación
acreditada en otra pantalla caduca al abandonarla.

En un modo de 50 Hz caben cinco refrescos por cada seis entregas a 60.
Con MAILBOX, una imagen adicional puede sustituir al propio original
antes del refresco. La decisión usa la frecuencia activa del monitor,
independiente de los 30 pasos de una repetición. Una frecuencia desconocida
o el primer intervalo aislado del controlador no justifican el veto.

**G08 · Reducción de ventana.** Tras fallar la reserva del filtro de
área, el original usaba la copia lineal. La comprobación previa de
ambas rutas intermedias exigía el filtro que el renderizador ya no
volvería a reservar para ese tamaño. Esto producía un rechazo persistente
por tamaño incluso sin cambiar de ventana.

**G08 · Regreso a la cancha.** Diez de once salidas de una repetición
en la traza W1 anterior dejaron dos refrescos entre los dos primeros
originales, aunque la ventana los recibió con unos 17 ms de separación.
El primero repite el lienzo por decisión de cámara. El siguiente tiene
que volver a dibujar la cancha. Su copia ya está grabada al empezar la
espera del juego. Un dibujo posterior o el reinicio de esa grabación
invalida el adelanto aunque se reutilice la dirección de color.

**G08 · Correspondencia entre mallas.** El paso anterior se recorría al
terminar la captura y al comenzar la búsqueda siguiente para borrar una
asignación que ya no se consultaba. La búsqueda solo necesita saber si una
malla se ha utilizado en ese intento. Las coincidencias de color, sombra y
proyección siguen dependiendo de la misma vista y del mismo jugador.

**G08 · Corte de cámara.** En una vista con un número par de puntos, el
empate descarta la pareja. Para comparar la mediana superior con 0,2
basta contar cuántos movimientos caben en ese límite. La constante
`0.2f` lo supera por redondeo. Un punto con profundidad homogénea no
finita tampoco puede aportar una referencia de movimiento.

**G08 · Cambio de plano y velocímetro.** `164AB0` puede dejar la toma de
la celebración justo en su duración. `164900` la da por terminada y
`165B80` cambia de hijo al entrar en el siguiente paso. Rechazarla antes de
esa llamada también hacía perder la primera referencia de la copa. El evento
`90002` con argumento 6 selecciona el grupo hexadecimal `19` del velocímetro,
cuya cámara puede detenerse antes de que deje de avanzar el grupo.

**G08 · Señales y último original.** Una consulta de señal pendiente y
un error de dispositivo seguían la misma ruta. Al recuperar superficies
se podía volver a esperar tras agotar el plazo. El traspaso entre modos
leía el tamaño de la ventana antes de que terminara el último usuario
de la cola. Una entrega diferida aún podía cambiar la fuente y su tamaño.

**G08 · Entrega rechazada.** La rotación de poses ocurre antes de que
`pc_vk_present` conozca el resultado. Una llamada rechazada dejaba una hora
de entrada a la cola y una pose anterior aparentemente válida. Tampoco se
puede deducir un rechazo de la ausencia de reloj. Al salir, el cierre
podía leer el último original retenido antes de terminar su registro.

**G08 · Cámaras de repetición.** `EB620` dibuja la vista principal y
`F0330` los recuadros. El tamaño de la superficie de profundidad de
`70A60` puede superar al de la pantalla. Incluirla al ordenar las vistas
podía descartar un buen paneo o aceptar solo el movimiento del recuadro.
Un número de cámara de la lista de 64 tampoco cabe siempre en una máscara
de 32 bits. Una sombra prestada entre vistas puede quedar a destiempo en
ambos sentidos.

**G08 · Tiempo de la segunda imagen.** La espera del bloqueo de la cola
puede consumir el margen calculado antes de enviar los comandos. Una
espera de la señal que termina por plazo solo mide una parte del trabajo.
Si el original se envía por partes y fallan las consultas, la hora del
último envío por sí sola tampoco mide el original entero.

**G08 · Fin de partido de Game USA.** El evento `B0007` identifica los
grupos `16` y `17` hexadecimales. `162830` avanza el grupo, pero `1646F0`
puede detener la cámara y devolver el contador del plano a duración menos
dos. `164AB0` lo incrementa y se repite el mismo paso. Marcar el grupo
entero como detenido también quitaría el movimiento de la celebración.
Se comprueban el grupo y el plano activo por separado.

**G08 · Cámara de Training.** El mismo movimiento de cámara (`745F0`)
puede formar parte de la lección. Solo las dos llamadas de `40CF0`,
con retornos `40EBA` y `40FDF`, identifican la carga y la espera. En
`3E470` la cancha termina antes de la transición y los avisos. El punto
de retorno, el dueño de la escena y la ausencia de transición se validan
en cada paso. Una etiqueta imprecisa podría aplicar la cámara a la interfaz.
Se exige una marca posterior en la misma actualización y se abandona la
pareja si falta. Durante la carga marcada, un original tardío anterior al
primer intento imponía la misma pausa que un problema de presentación.
Queda por observar la cobertura en una sesión del usuario.

**G08 · Resultado de Training.** En `1E140` la lección activa entrega
1/60 s al reloj y `12770` alterna actualización y dibujo. La petición
de dos refrescos de `405F0` también sirve para una repetición. Para
distinguir el resultado se exige la entrada de clase 1 de `49370`,
grupo 16 o 17 en hexadecimal, y el avance simultáneo de grupo y plano
en `490DC`. Los nueve planos locales de los dos conjuntos de animaciones
terminan en una pose fija. `12C7E0` vuelve a escribir el penúltimo paso
antes del incremento común. El siguiente dibujo de esa pose ya no puede
ser el segundo extremo de un par.

**G08 · Paneo de entrada.** En W1 hubo 2585 imágenes intermedias para
2645 pasos de cámara. La pausa tras la carga ocupó los pasos 62 a 67.
Los dos primeros tenían −7339 y 2814 µs libres. Los cuatro restantes
tenían entre 9142 y 9381 µs. El 68 necesitó preparar superficies y el
69 añadió una imagen. En otros tres registros los cuatro últimos pasos
de esta pausa también disponían de más de 8 ms. La revisión 30 permite
evaluar la entrega antes sin omitir el control de cortes ni de plazos.

**G08 · Giros de la raqueta.** El promedio de dos orientaciones de un
objeto rígido acorta los ejes perpendiculares al giro. Con un cuarto de
vuelta la longitud intermedia baja a 0,707 de la original. También se
acortan las sombras. La revisión 25 corrige las tres representaciones
juntas si el mismo objeto explica las proyecciones de ambos pasos.

**G08 · Otros módulos.** Arranque, menús, Carrera, Tienda y Creador
inicializan el intervalo `80000001`. Los bucles examinados de Arranque,
menús y Carrera alternan actualización y dibujo. En Tienda y Creador
las rutas `5F470` y `89090` dibujan el modelo activo sin una condición
que alterne imágenes. Los valores transitorios del selector del dispositivo
no acreditan una animación a 30 Hz. La frecuencia efectiva en pantalla
sigue sin medirse aquí. Los vídeos conservan el reloj de su pista.

**G08 · Margen de repetición.** Con adelanto confirmado, el presentador
espera el turno para entregar la imagen intermedia. Se descontaba el
coste de entrega antes del turno incluso cuando cabía después con los
2 ms de reserva intactos. El plazo de dibujo ahora puede llegar hasta el
turno en ese caso. La comprobación final de Vulkan conserva sus 500 µs.
La revisión 26 separa los tiempos reales de las estimaciones de reintento.
Los descartes repetidos reducían ambos y un despertar tardío podía gastar
el margen concedido. El nuevo cálculo exige que la reserva siga disponible
al terminar la espera en la misma pantalla.

**G08 · Destino de los pases.** Una ventana de 60 originales de una
repetición anterior registró 263,5 pases por imagen y 2 357,4 dibujos.
La selección de superficies, su verificación y la grabación volvían a
recorrer las listas de color y profundidad. Esas listas son estables
durante el intento. Se conserva cada resultado solo hasta que termine.

En las repeticiones, varios espectadores usan imágenes distintas con
la misma profundidad. Volver a buscar desde el principio para cada
superficie de igual formato examinaba también las ya asignadas. La lista
de disponibles conserva el mismo orden y retira cada una al asignarla.

**G08 · Lectura de la imagen presentada.** El lienzo reutilizaba su
lectura, pero cada consulta de un píxel de la intermedia volvía a copiar
la imagen entera. Además, la intermedia sin ventana podía devolver el
mismo número que el original anterior. Las capturas comprueban ahora
la identidad de la presentación y la finalización de la transferencia.

**G08 · Originales sin tiempo de pantalla.** Los registros W1 y W2 suman
96 y 21 resultados `no_time` respectivamente y cero sustituciones
confirmadas en ambos. Si entre dos refrescos consecutivos falta un único
original y el siguiente dibujo es su intermedia, el controlador sí aporta
una prueba de sustitución. Antes esa señal no llegaba al programador.
La revisión 27 conserva la distinción sin deducir una hora de pantalla.

**G08 · Pelota en las repeticiones.** En los registros históricos W1 y W2
hubo 5022 imágenes de repetición y 4980 aplicaciones de un registro. Una
posición presente en memoria no basta para identificar una muestra nueva.
Además, el umbral general de 30 cm por paso deja fuera una pelota rápida.
La revisión 19 admite hasta 300 cm únicamente para su modelo visible, con
los dos registros, el grupo de materiales y el cambio de cámara confirmados.
La sombra proyectada y la estela siguen rutas distintas.
Dos programas pueden escribir la cámara sola o el producto completo en
los mismos registros. Con una pelota a 1 cm del origen y 1000 unidades
de profundidad, la comprobación de consenso de la cámara aceptaba ambas
rutas. La revisión 20 contrasta el producto seleccionado por el título
con cada componente de la proyección recibida.
Los punteros que usa el programa se eligen dentro del recorrido de
materiales. A su entrada todavía pueden apuntar al pase anterior. La
revisión 21 observa el modo de cámara que preparó las matrices y comprueba
después las constantes recibidas. Separa la proyección de la pelota sobre
el suelo del grupo visible y de las referencias de cámara.

`F2210` añade una posición por recorrido de la vista a un anillo de 40.
En el modo cero, `135030` calcula diez copias a intervalos de una quinta
parte de muestra y las ordena por profundidad. Su posición en la lista
puede cambiar de un paso al otro. El registro histórico W1 contiene
3287 imágenes con dos vistas, 248 con tres y 20 con una. La revisión 23
comprueba los recorridos repetidos y distingue el tiempo de cada copia
de su orden de dibujo. La tira de `135550`, los cuadriláteros de `134900`
y el destello de impacto en `F2428` siguen sus rutas originales.

`F2BD0` elige una proyección distinta durante el saque. Con el indicador
`+31` activo, `146950` recibe en `F2F5A` el mismo modelo que usa `135030`
para la estela. Puede conservar la posición de la última copia dibujada.
La revisión 28 distingue los retornos `1469B1` y `146B54` del retorno
`13529A`. Contrasta la posición aplicada y el tenista elegido. `146C00`
ordena las luces de nuevo para cada tenista, por lo que el índice de una
luz en ese paso no demuestra que sea la misma en el siguiente. Los registros
anteriores no permiten medir la frecuencia de esta proyección en repetición.

**G08 · Preparación de superficies.** Un registro anterior de Windows contiene
88 descartes por superficies ausentes. En 47 de ellos ocurrió lo mismo en el
paso anterior. Los 65 casos de repetición suman 91 220 dibujos. Si quedaba
tiempo, el presentador recorría de nuevo la lista ya validada para deducir
qué superficies faltaban. La revisión 18 conserva las dimensiones y formatos
para esa espera. En una secuencia que ya solo puede mostrar originales se
evitan además las copias de poses destinadas a la interpolación.

**G08 · Comandos de Vulkan.** En el objeto de Windows con optimización
`-O2`, `between_record` copiaba seis bloques de 16 bytes y otro de ocho
a la pila antes de consultar el plazo y el tipo de comando. `put_vertices`
y `put_draw` hacían otra copia completa al guardar las órdenes. En 13
repeticiones históricas de W1 hubo 3141 intentos y 3 976 946 ajustes de
constantes. Estos recuentos indican la frecuencia de la ruta. La duración
de las copias no se midió en esas partidas.

**G08 · Constantes de geometría.** En W1, `banks` suma 5 844 765 cambios
de banco, 4 093 625 de ellos en repeticiones. No se registraba cuántos
solo conservaban una pose. Se copiaban las 192 filas incluso en esos pasos.
Al preparar un jugador se volvía a copiar el banco entero antes de
sobrescribir los huesos. La revisión 29 reduce ambas copias. No cambia el
tamaño del banco recibido por Vulkan.

**G02 y G08 · Turnos de pantalla.** En una repetición de dobles en Windows,
17 cálculos de coste descartaron la imagen extra antes del envío a la GPU.
Las pausas posteriores ocuparon 198 de 250 pasos. En Linux, 78 de 1832 pasos
de repetición carecían de turno confirmado. La cola ya actualizaba su número
de serie al atender varias interrupciones juntas, pero esa ruta no publicaba
el turno. La revisión 13 recupera la información cuando la solicitud y el
pulso coinciden. El registro anterior no identifica qué ruta tomó cada caso.

**G08 · Rechazo de una imagen intermedia.** Si el presentador estaba ocupado,
la copia del siguiente original podía recoger la imagen ya rechazada. También
podía faltar el original anterior mientras se calculaba la interpolación.
En ambos casos la revisión 14 cancela la entrega intermedia. Al minimizar
o redimensionar la ventana se conserva la señal de la imagen retirada para
la siguiente copia. Un cambio de reloj por sí solo conserva el original.

**G08 · Coste de diagnóstico.** En una repetición de dobles de 250 pasos
del registro anterior de Windows, 225 búsquedas de cámara servían solo
para completar el registro. La revisión 15 elimina ese trabajo. Se
desconoce cuánto tiempo consumía y cuántos plazos se recuperan en juego.

**G08 · Apertura del partido.** En el registro anterior de Windows Vulkan
creaba una cadena de tres imágenes, vaciaba la cola y pedía cuatro al
activarse la primera repetición de comandos. La revisión 16 realiza la
petición al abrir el partido. Un límite de tres imágenes del controlador
sigue impidiendo reservar el original en una repetición.

**G08 · Movimiento del jugador.** En las capturas anteriores de Linux no
cambiaron las posiciones locales muestreadas en 106 362 dibujos de
jugadores de repeticiones. La referencia de Windows tampoco mostró cambios
en los jugadores. En las gradas y los efectos sí cambian. La revisión 17
usa muestras de posiciones locales, índices y huesos solo en los jugadores
para descartar emparejamientos incompatibles entre mallas del mismo tamaño.
Las muestras por sí solas no prueban que dos mallas sean idénticas.

**Base 0.2.0.** Se priorizaron la instalación de la ISO USA, la
entrada desde el menú, el reinicio, la persistencia de Carrera y el
acceso a Exhibición. [Pruebas en juego de la base R26](PC-2026-12.md).
La prueba del saque de riesgo cubre el impacto y la estela en ambas GPU.
Se conserva como incidencia la corrupción geométrica observada en la
integrada Raphael de Linux. Falta validar una temporada y el modo en línea.

**R26 · Partidas.** En Windows, crear un perfil solo acredita una
partida utilizable cuando la recarga desde un proceso nuevo recupera
Pack.wad, Sizing.pam y los datos del mapa. Las pruebas de almacenamiento
20–21 ejercitan la enumeración sin filtro y las rutas Unicode largas. El
turno de CPU se comprueba con competencia entre dos hilos y suspensión.
Los controles de publicación, permisos y conservación siguen activos.

**Transiciones de carga USA.** Carrera puede presentar un JPG de consejo de
640 × 480 con la pelota inscrita en la imagen y un indicador animado
posicionado sobre el lienzo panorámico. El fondo conserva las dimensiones
del respaldo de textura y ambas pelotas quedan a distinta escala. Carrera,
Training, Shop, Online y Boot pasan por el mismo tipo de dibujo. El puente
acota la corrección al JPG identificado, al destino lógico de 1280 × 720
y al abanico original. Boot comprueba dos retornos porque su cargador
comparte unidad de compilación con el paso intermedio.

**R25 · Fondo de carga de PlayerCreator.** El cargador USA prepara los dos
búferes con un abanico cuyo tamaño procedía de la textura. Con un respaldo
de 1024 × 512, solo los primeros 640 × 480 contienen el JPG. El adaptador
usa el lienzo lógico de 1280 × 720 y limita las UV al contenido del JPG.
La animación Progress conserva su posición normalizada. La confirmación
visual de la transición de ADN está pendiente en ambos sistemas.

**Almacenamiento y reinicio.** Al abrir la raíz TDATA, el montaje anterior
creaba una carpeta en la vista de lectura. El siguiente arranque Linux fallaba
al cotejar el inventario, incluso si se mantenía la resolución original.
Las dos rutas de archivos usan ahora los mismos límites de componente.

**G08 · Selección de GPU.** Antes de R24, el dispositivo de Vulkan podía
ser un adaptador por software. Una segunda ruta de diagnóstico podía
escribir directamente en memoria y abrir una ventana de GDI. Se retiraron
el rasterizador de CPU, el evaluador de color por píxel y la ventana
adicional. Los tres puntos de creación de dispositivo comparten el selector
`pc_gpu.h`. Las pruebas conservan el registro de la GPU y de su controlador.
Los vértices con escrituras de constantes y la recuperación tras un fallo
al crear el pipeline aún pueden necesitar transformación en CPU antes del
dibujo Vulkan. Ese límite se sigue en G04.

El renderizador ajusta la orientación de la imagen mediante una altura
negativa en [VkViewport](https://docs.vulkan.org/refpages/latest/refpages/source/VkViewport.html).
No habilita las extensiones para Vulkan 1.0. La selección exige por ello
Vulkan 1.1 en el adaptador, incluso si el cargador anuncia una versión más
moderna. Una GPU discreta antigua se descarta antes de evaluar el resto.

**R23 · Entrada tras el arranque.** R22 en Bazzite registró un mando SDL
y una entrega al título con foco. La escena permaneció en `start`, incluso
al alternar entre el aviso inicial y el vídeo. El adaptador anunciaba los
puertos ya conectados durante la enumeración y consumía el cambio. En la
edición USA, el menú inicia el estado lógico en 1 y omite al jugador
mientras siga activo ese bit. Un identificador válido y una lectura con
éxito son insuficientes. La primera consulta de cambios ahora entrega la
inserción a la lógica del título. Sigue pendiente la confirmación jugable.

**G01 y G06.** Las escrituras consecutivas de texturas de los cuatro
canales se convierten por lote en vistas de PC. Se conservan los metadatos
de inspección y la ruta de referencia para comandos no compatibles.
Las órdenes de origen aún tienen el formato de consola.

**I01 e I02, R22.** Con un receptor XInput que SDL presenta como
`standard`, la revisión anterior perdía la familia aunque el mapa diera
las cuatro etiquetas. Si una pulsación completa cabía en un ciclo de SDL
tampoco llegaba al estado consultado cada 2 ms. Ambas rutas fallan de
forma independiente en el ensayo de Windows. Una tercera ruta, el
intento de apertura antes de que el dispositivo esté listo, podía quedar
sin reintentos. El registro de la prueba R19 sí muestra un puerto abierto.

**G02, R22.** El orden de publicación dejaba un intervalo con la cola vacía
y el estado de interrupción aún a cero. Se podía leer el siguiente tramo
de comandos antes de aplicar su corrección. La prueba detiene al receptor
antes de cada escritura y consulta las condiciones que observan los dos
hilos. El consumidor publica el espacio libre al final.

El método de presentación de la edición USA selecciona una de dos entradas
y calcula un número de pulso objetivo. El reloj de PC recibe directamente
las peticiones sin otros eventos pendientes. Se mantienen el cálculo con
vuelta del contador, el modo de presentación inmediata y la actualización
de la curva. Quedan el resto de notificaciones, el reflejo de la dirección
de imagen y los lectores de registros de la consola.

**A04, R21.** En siete modos, el lector USA copiaba los bancos de música al
disco de la consola y mantenía una firma por copia. La instalación de PC ya
contiene los mismos archivos. La ruta nueva lee los bancos instalados,
incluso si hay una copia temporal truncada. El informe 3 documenta un
fallo después de la copia en Menú. Falta comprobar la reproducción de
audio y el cambio de modo en el equipo afectado. La apertura y la mezcla
todavía dependen de las interfaces de audio originales.

**G05, R20.** Antes de dibujar por primera vez un material ya conocido,
el motor seguía generando el programa de fragmento aunque pudiera leer el
resultado compilado del disco. Las nueve configuraciones identificadas
disponen de programas incluidos en el ejecutable. Las texturas se validan
al enlazar, ya que pueden cambiar entre dos llamadas con el mismo material.
Los cálculos de color, transparencia e iluminación se comparan con la
ruta anterior en una imagen de prueba. La selección contempla solamente
las operaciones vistas y verificadas. Las demás conservan el traductor.

**G01 y G04, R19.** Para procesar 164 palabras de geometría en 17
paquetes el ejecutor recorría la lógica general 164 veces. Además, el
consumidor secundario copiaba los vértices en línea a un búfer que no
se usa en el dibujo normal. La ruta de PC acepta los cuatro formatos
de geometría por tramos y las cargas consecutivas de programas y
constantes. La captura individual de argumentos conserva sus llamadas.

Se comprobó la imagen con un corte en cada posición de los vértices y
con una instrucción de programa repartida entre dos envíos. Los índices
empaquetados admiten una última entrada suelta. La lectura de cabeceras,
los saltos, las órdenes de estado y las interrupciones siguen vinculados
al formato original del título.

**G07 y G08, R18.** Con un límite de 4096 columnas, Vulkan permitía
crear el lienzo de 3840 × 2160 y rechazaba después el menú de doble
ancho. Con el límite de 128 MiB aplicado solo al conjunto de superficies
fallaban selecciones posteriores. Los mismos ensayos en Windows pasan
al negociar el tamaño antes de reservar memoria. Las medidas incluyen
el formato de profundidad que eligió el dispositivo.

Se reprodujo otra diferencia entre terminar de grabar una orden y recibir
confirmación de su ejecución. Tras agotar el plazo de la cola se podían
destruir la imagen de un pase o un búfer de captura. Al fallar el reinicio
de la cola se seguían emitiendo barreras. La prueba ahora impide las tres
operaciones. Son fallos inducidos. Se desconoce si se dieron en la RTX 4070
del informe o si dependían de la configuración gráfica.

**G01 y S03, R17.** La barrera de escrituras de CPU y el envío del cursor
funcionan en PC en las tres rutinas revisadas de cada modo. Dos de ellas
publican comandos. Se conserva una sola escritura bajo el observador de
escenas. La secuencia de avisos se toma antes de comprobar las colas para
que un pedido de trabajo simultáneo impida bloquearse. Se probó la
publicación con dos hilos, datos conocidos y ambas opciones de espera.

El consumidor aún lee paquetes de la GPU original y sigue atendiendo
señales de los dispositivos virtuales. El cambio de productor no acredita
ejecución nativa de esos paquetes. Al simular una interrupción entre el
muestreo y la escritura del reloj se observó que el hilo gráfico podía
sobrescribir 102 ms con 100 ms. El nuevo escritor único y la retención de
memoria si tarda en salir un hilo pasan en Windows. No se ha confirmado
que el cierre de la memoria del SDK intervenga en el fallo del issue 3.

**S02, S03 y G02, R16.** Dos hilos que usaban por primera vez el mismo
evento podían obtener objetos distintos. Se reprodujo en Windows al
intercalar el registro de un segundo hilo y el borrado inicial de la
tabla. La inicialización única conserva el objeto registrado. También se
reprodujo una lectura del contador entre la publicación de la frecuencia
y la del origen. La nueva inicialización los publica juntos.

El informe de arranque del menú muestra la fuente de pantalla sola con
la misma dirección de ejecución aplazada que identifica el perfil USA.
Las nueve imágenes comparten las instrucciones del servicio salvo sus
direcciones. El reloj de PC puede prescindir de ambas llamadas en este
caso. Permanecen el aviso de actividad, la dirección observada por
lectores de compatibilidad y la conversión de tiempo para la simulación.

**G02 y G08, R15.** Las dos llamadas por imagen al consumidor de pantalla
coinciden en las nueve XBE USA verificadas. El adaptador usa el contador de
lectura directamente y entrega la curva al dueño del dispositivo. Mantiene
la dirección PCRTC para lectores antiguos. El productor, las interrupciones
y otras esperas aún dependen del estado de la consola. La prueba diferencial
cubre la cola, los registros de salida y la curva en datos sintéticos.

**E05, R15.** Al devolver cero, cinco caminos de prueba dejaban la pelota
activa tras intentar leer un torneo guardado. La llamada de Menú en
`0x0008AD40` tiene cinco sitios de uso. Se conserva el resultado, se
desactiva la animación antes de seguir leyendo y se deja al diálogo su
propio ciclo de vida. La causa de los avisos superpuestos sigue abierta.

**E05, R14.** En el paquete USA el panel LoadSaveCareer es independiente
de las páginas de opciones. Solo OnShowLoadSaveCareer escribe sus canales
de visibilidad y opacidad. Las cuatro acciones de inicio preparadas fijan
el extremo oculto. Las acciones de apertura y cierre conservan su secuencia.
Esta comprobación estática deja pendiente el comportamiento de los demás
avisos en ejecución.

**G10 y E07, R13.** Reproducida la espera sin fin del segundo clip con las
funciones de Boot en una prueba de memoria sintética. El adaptador directo
lee superficies y rectángulos y conserva las marcas del reproductor. El
decodificador XMV y las texturas de Menu siguen en la ruta anterior. Las
162 pantallas de carga localizadas son JPEG y no pasan por el compositor.

**G04, R13.** La preparación encuentra cinco programas adicionales en la
copia USA verificada. La caché local cubre los 47 identificadores observados
en los registros disponibles. Estos registros muestrean las compilaciones.
Falta comprobar con una sesión real las traducciones dinámicas restantes.

**G04, 13 de diciembre.** El compilador de la instalación reutiliza el
emisor de vértices del motor. El renderizador omite la generación de HLSL
en las coincidencias exactas de la caché local. Siguen pendientes las
variantes creadas en ejecución y los programas que escriben constantes.
Las [mediciones de desarrollo](PC-2026-12.md) distinguen el corpus de la
edición USA de las familias observadas en una partida.

**Actualización del 13 de diciembre de 2026.** La [matriz de diciembre](PC-2026-12.md) recoge la integración de RecompLauncher y las comprobaciones de las rutas de PC. La auditoría de noviembre se conserva como referencia del punto de partida. Las nueve imágenes siguen dependiendo de servicios de compatibilidad. No se ha certificado la versión 1.0.

La entrega de G08 y el reloj de S03 se revisaron de nuevo en R10. Se reprodujo la reutilización de una imagen pendiente después de dos errores seguidos de la ventana. Se corrigió también un éxito falso al perder el dispositivo durante la apertura. El recuento de fotogramas aceptados por Vulkan sigue separado del de imágenes visibles.

Documentación del proyecto por djultra64. Las dependencias y el juego original conservan sus respectivos créditos.

**Top Spin, Xbox original → PC x86-64.** El juego tiene nueve módulos recompilados por adelantado y distribuidos tanto para Windows como para Linux. El port sigue incompleto. Para sacar a pista un partido cada módulo inicia un mapa de memoria Xbox, servicios de kernel y dispositivos virtuales. Vulkan dibuja la imagen final y hay salida de audio de PC, pero el juego todavía entrega trabajo en los formatos de la consola.

Esta primera revisión corresponde al árbol público `29df597a5f9f0848096a0c32668759a6a8d35a4e`. La etiqueta local v0.1.4 apunta a `1557ab7`. La diferencia hasta el árbol revisado afecta a tres archivos de documentación. Se inspeccionaron el contenido de los dos paquetes v0.1.4 conservados, la fuente, C local generado y referencias históricas. En este directorio, «histórico» siempre indica una revisión anterior con su alcance original.

| Pregunta | Dónde continuar |
| --- | --- |
| ¿Qué hace cada componente y cómo se probará su reemplazo? | [Inventario y fichas por subsistema](SUBSYSTEMS.md) |
| ¿Qué pasa desde que se pulsa Jugar y qué cambia en el motor final? | [Diagramas actual y objetivo](ARCHITECTURE.md) |
| ¿En qué orden se trabaja y cuál es el primer cambio? | [Roadmap por dependencias](ROADMAP.md) |
| ¿Qué se comprobó, en qué equipo y qué queda abierto? | [Registro y métricas](PROGRESS.md) · [Matriz de validación](VALIDATION.md) |

## Procedencia y reproducción

| Árbol revisado | Función y límite de la evidencia |
| --- | --- |
| Raíz pública, `native-linux/`, `windows/native/`, `vendor/xboxrecomp/` | El nombre `native-linux` incluye gran parte del motor que enlaza Windows. En Windows, `prepare_sdk.py` prepara una copia del SDK con cuatro parches ordenados (Vulkan, runtime, guardado, host) antes de añadir el mismo proyecto CMake. La revisión de una sola rama de preprocesador daría una imagen incompleta. |
| `portable/`, `tools/`, `characters/`, `FEATURES.json` | Instalador compartido, preparación de recursos, dos supervisores, contrato de 33 prestaciones y empaquetado/relink. `pack_release.py::package` comprueba las revisiones y `check_launcher` exige que el perfil declare el inicio directo con `--play`. La instalación usa la ISO del usuario. |
| Generados locales `native-linux/src/recomp/<imagen>/`, análisis, `build/`, `reports/native-*-recomp.log` | Se contrastaron entradas del generador, salida y enlace. El C derivado de la copia del juego, las cachés preparadas y los binarios tienen otra procedencia que la fuente redistribuible. |
| Espacio de trabajo privado | Conserva evidencia experimental y copias de revisiones anteriores. El CMake de su raíz también define un traductor C++ con Zydis/toml++ y un diagnóstico opcional. La compilación pública usa el pipeline Python/C descrito abajo. La adaptación histórica del juego de PC es otra línea. |
| Entregas y excepciones locales | El archivo privado conserva el acta de v0.1.4 y una corrección local de ventana X11 sobre v0.1.3, que entró en la base pública con 0.2.0. Conviene reproducir su contrato antes de modificar el propietario de ventana. |

## CPU, compilación y distribución

La entrada es código x86 de 32 bits, little-endian. El catálogo y las identidades de las nueve imágenes admitidas están en `native-linux/config/images.json` y `original-images.json`. En `native-linux/pipeline.py::main`, pyxbe 1.0.4, Capstone 5.0.9 y herramientas de xboxrecomp leen el XBE, desensamblan, identifican funciones, analizan la ABI y emiten C en grupos de 250 funciones. Las semillas recuperan destinos conocidos. Hay envoltorios manuales específicos de cada imagen. CMake compila y enlaza el C a código x86-64. El punto de partida del SDK incorporado figura en `vendor/xboxrecomp/SOURCE_REVISION` (`32aab4d`), con modificaciones del proyecto. [Compilación Linux](../build.md) · [Compilación Windows](../windows.md) · [Créditos y licencias](../../THIRD_PARTY.md)

| Imagen | Funciones emitidas / detectadas | Destinos sin resolver según el log | Instrucciones marcadas por el traductor |
| --- | ---: | ---: | ---: |
| Boot | 5 725 / 5 725 | 16 | 1 113 |
| Menu | 13 573 / 13 573 | 35 | 68 |
| Game | 14 979 / 14 979 | 66 | 681 |
| Career | 13 171 / 13 171 | 46 | 79 |
| Training | 15 466 / 15 466 | 69 | 641 |
| PlayerCreator | 13 762 / 13 762 | 32 | 76 |
| Shop | 12 884 / 12 884 | 41 | 62 |
| Online | 22 002 / 22 004 | 71 | 221 |
| Stop | 4 544 / 4 544 | 24 | 574 |

**Actualización de 0.3.0.** El traductor da ahora una entrada propia a los saltos directos que salen de una rutina hacia código sin función (`discover_branch_entries` y `rejoin_split_instructions` en `vendor/xboxrecomp/tools/recomp/translator.py`). Uno de esos destinos, `0003CA55` de Career, cerraba el juego al abrir un torneo. Los destinos sin resolver bajan de 400 a 160: Boot 2, Menu 15, Game 33, Career 10, Training 35, PlayerCreator 9, Shop 20, Online 25 y Stop 11. Los que quedan son en su mayoría datos leídos como saltos y siguen terminando el proceso con 126 si se alcanzan. Las entradas nuevas se escriben en un último archivo por imagen. Solo cambian dos cuerpos anteriores, `000A929F` de Boot y `002F5BE8` de Online, que el generador cortaba dentro de una instrucción.

Los recuentos proceden de los nueve registros de generación `reports/native-<imagen>-recomp.log`. La alcanzabilidad en una revisión concreta se prueba aparte. El C generado muestra llamadas directas, despacho de direcciones originales a funciones compiladas, pila y registros representados en software. Aunque el registro histórico dice «no-op comments», el C generado de Game contiene `RECOMP_UNIMPL`. En `native-linux/src/main.c`, una instrucción emitida por esa vía y sin tratamiento específico termina el proceso con código 125. Un destino indirecto no resuelto puede terminarlo con 126. Una instrucción marcada puede ser datos mal clasificados, una ruta inactiva o un defecto alcanzable. Elegir entre esas causas exige examinar la entrada y una traza.

Se leyeron directamente las cabeceras de los nueve trabajadores y del propietario de ventana de cada paquete. Los diez de Linux son ELF64, máquina 62 (x86-64). Los diez de Windows son PE32+, máquina 0x8664 (AMD64). El manifiesto de Linux incluye SDL3, Vulkan, shaderc y SPIRV-Tools, entre otras bibliotecas. El de Windows incluye SDL3, Vulkan, shaderc, winpthreads e iconv. La tabla dinámica de una copia local de `build/topspin_game` identifica SDL3, Vulkan, shaderc, libm y libc. En su tabla de símbolos coexisten `xbe_entry_point`, `nv2a_vsh_run`, `mcpx_apu_init_standalone` y `xbox_OhciInit`. El motor de compatibilidad está enlazado también de forma estática. El archivo de formato correcto demuestra arquitectura y destino, no un partido completado.

## Dependencias que aún ejecuta o puede ejecutar el juego

| Dependencia | Evidencia y consecuencia para la migración |
| --- | --- |
| ABI, memoria y excepciones de Xbox | `run_guest` vuelve a leer el XBE como datos, crea el mapa virtual y llama a `xbe_entry_point`. El C usa registros invitados, punteros de 32 bits y despacho por VA. Las páginas protegidas permiten encaminar accesos a dispositivos. Hace falta extraer contratos tipados antes de retirar esas páginas. |
| Kernel, temporización, servicios y modos | El puente de importaciones, objetos, esperas e interrupciones, VBlank, rutas de volumen, archivos y página de lanzamiento de 4096 bytes sostienen cambios de modo y guardados. Windows introduce además puntos de cesión en el C generado. Faltan garantías sobre integridad y servicios online. |
| Gráficos | La ruta portátil habilita `RECOMP_PB_EXEC` y `RECOMP_VBLANK`. Se decodifican comandos NV2A, registros y memoria, formatos de texturas, transformaciones y combinadores. Hay traducción de shaders y un intérprete de microcódigo de vértices alcanzable como alternativa. El siguiente nivel de abstracción son mallas, materiales y pases Vulkan. |
| Audio | Se inicializan el procesador de voces MCPX y AC’97. GP/EP tienen procesamiento parcial y bypass de efectos. El monitor acumula los períodos PCM de 256 tramas en bloques del tamaño que consume la salida de PC. Los bancos reales aún necesitan identificación de efectos, formatos y sincronía por escena. |
| Entrada | SDL3 entrega mandos y teclado al sistema de acciones. Cada módulo usa tres lecturas directas y dos solicitudes de vibración con identidad, puerto y destino verificados. El hilo principal recibe los eventos de ventana y el de mandos concilia dispositivos después de cada cambio. Las nueve imágenes verificadas pueden iniciar los mandos, enumerarlos, abrirlos y consultar sus capacidades sin ejecutar el controlador OHCI. La ruta de compatibilidad sigue disponible con `TOPSPIN_NATIVE_PORTS=0`. |
| Motor, interfaz y contenido | Los nueve modos tienen código recompilado. Jugabilidad, IA, colisiones y cámara siguen teniendo límites de cobertura. Las rutas de scripts/UI y del decodificador XMV requieren tratar por separado el lenguaje del juego, los formatos de datos y los dispositivos. La interpretación de scripts de aplicación no implica interpretación de la CPU x86. |
| Formatos y herramientas | XDVDFS, WAD, paquetes de tenis o texturas pueden procesarse durante la instalación. La dependencia que hay que retirar es la que obliga al consumidor en ejecución a reproducir estructuras o hardware Xbox. Conservar los originales, las partidas, el esquema de paquetes y los avisos de terceros en toda conversión. |

## Evidencia funcional y límites

**Guardados importados en Linux.** El SDK POSIX resuelve el marcador Windows de UserData para todos los trabajadores. El intercambio del creador publica en el directorio referenciado y conserva la generación anterior. Los contratos CPU de S04 y S05 usan archivos sintéticos. [Evidencia de guardados](PROGRESS.md#guardados-importados-en-linux--12-de-diciembre-de-2026)

**Seguimiento de entrada.** Se comprueba el destino de los 27 puntos de lectura en los binarios y se ensayan eventos sintéticos por modo. Quedan pendientes la matriz física de familias y puertos, la vibración real y la prueba de los relevos de sesión en el escritorio del jugador.

- **Windows.** Se documentó Menú → Exhibición → partido → saque en una revisión anterior. v0.1.4 verificó el instalador, reubicación y herramientas. Siguen abiertos partido completo, Carrera, audio y mandos físicos sobre el mismo binario. [Estado de Windows](../windows.md)
- **Linux.** Hubo revisión previa de repeticiones, carga de una Carrera existente y evidencia privada de un partido con raster 3840 × 2160 en la consola portátil Linux. La pantalla local podía presentar una salida menor. “4K” requiere anotar por separado raster interno, texturas y salida. El límite normal es 60 FPS. La captura experimental de escenas rindió 14,75 FPS frente a 59,69 y 59,65 sin captura en una ventana concreta a 720p. Faltan movimientos nuevos a 120, paridad en Windows y cobertura de modos. [Gráficos](../graphics.md)
- **Hipótesis de trabajo.** La frontera más pequeña donde se puede retirar un dispositivo es la entrada de un jugador en el menú. Existe un productor SDL y un modelo de acciones. Todavía hay que identificar el consumidor exacto del juego antes de diseñar el adaptador. [Primer corte y prueba de salida](ROADMAP.md)
- **Desconocido.** Alcanzabilidad de todos los destinos sin resolver, fidelidad completa de scripts/IA/efectos, progreso de Carrera de principio a fin, cobertura de controladores físicos y servicios de red. Los hallazgos históricos sobre el aspecto de los tenistas y selección de atletas femeninas requieren repetirse por versión. [.recomp.json](../../.recomp.json) · [Paquetes de tenistas](../../characters/AUTHORING.md)
