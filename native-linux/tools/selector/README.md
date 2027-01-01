# Selector A para Linux

Prueba privada de djultra64. El acceso Max Spin Selector A abre la copia
independiente con Vulkan. En Exhibition, elige individuales masculinos y
asigna el mando al lado que quieras controlar.

- Arriba y abajo o izquierda y derecha recorren los nombres de forma circular.
- Confirmar fija la selección. Si juegas contra la máquina, el foco pasa al rival.
- Los gatillos cambian la categoría compartida de las dos columnas. Las filas
  comparan saque, derecha, revés y volea. Cada punto del perfil equivale a
  media estrella.
- Custom lleva al primer paquete válido de la carpeta characters. Career abre
  la selección de carrera del juego. Random presenta un tenista al azar,
  incluidos los importados. Confirma de nuevo para elegirlo.

## Preparación de la copia local

El adaptador de escena requiere regenerar Menu con las funciones manuales de
pipeline.py. Copia Jugar-Selector-A a la raíz de la instalación junto a
Jugar-Vulkan. Se necesitan Python 3 y Pillow para preparar los datos del usuario.
El ejecutable de partido es el del prototipo Linux con Vulkan 10.

```sh
install -m 700 native-linux/tools/selector/Jugar-Selector-A "$ROOT/Jugar-Selector-A"
"$ROOT/Jugar-Selector-A" --prepare-only
```

El arranque prepara un índice en native-linux/cache/selector-a con textos del
juego, métricas de la fuente, banderas, iconos y los perfiles de los tenistas.
Vulkan compone las listas y el cuadro central. El selector A prescinde de los
retratos y de la biblioteca de poses de la prueba B.

Los paquetes pasan por el validador compartido. Se añaden los dos uniformes
de cada tenista aceptado con identificadores propios en una vista temporal.
Se conserva el catálogo original. Los cambios en las carpetas numeradas de
characters preparan un índice aparte en el siguiente arranque.

La selección femenina, dobles, los diálogos y los demás modos conservan su
presentación habitual. La verificación de Windows queda pendiente antes
de publicar.
