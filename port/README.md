# Puerto nativo (Windows)

Medal of Honor como ejecutable de Windows: un motor en Rust (`crates/moh`) con el C decompilado de `src/` enlazado
dentro. Rust pone lo que en la consola hacían el hardware y el SDK de Sony; el juego es el C de siempre, compilado con
`-DPORT -DPORTABLE`. Con el tiempo, cada subsistema del juego pasará a Rust: la unidad reescrita se apunta en
`replaced.txt` y deja de compilarse en C.

No es un build idéntico: el objetivo es que se juegue y se sienta como el original, y servir de base para mods y
multijugador. El build matching (`ninja`) sigue siendo la referencia: todo lo que el puerto cambia en `src/` e
`include/` va dentro de `#ifdef PORT`, y `tools/verify_matching.sh` comprueba que los cuatro SHA-1 no cambian.

## Qué hace falta

- Rust estable con el objetivo `i686-pc-windows-msvc` (`rustup target add i686-pc-windows-msvc`).
- LLVM para Windows (`clang`, `llvm-objcopy`, `llvm-nm`, `llvm-objdump`) en `C:\Program Files\LLVM\bin`, u otra ruta
  en `MOH_LLVM_BIN`.
- Visual Studio Build Tools (el enlazador y el SDK de Windows).
- [uv](https://docs.astral.sh/uv/) (`winget install astral-sh.uv`), u otra ruta en `MOH_UV`: pone el Python y el
  splat con los que se sacan los datos del juego.
- El disco extraído en `disc/extracted/` (README de la raíz).

No hace falta WSL ni el toolchain de PS1: eso solo es para comprobar el build matching (abajo).

## Compilar y arrancar

```powershell
cd port
cargo build
.\target\i686-pc-windows-msvc\debug\moh.exe
```

`cargo build` deja tres archivos juntos: `moh.exe` (el juego: su C, sus datos y su memoria; lo enlaza build.rs),
`moh_engine.dll` (el motor en Rust, que `moh.exe` carga al arrancar) y `moh_gfx.dll` (el renderizador por GPU). Se
arranca `moh.exe`; `cargo run` no vale, porque el crate es la DLL.

`moh.exe` escribe su registro en `moh.log`, junto al ejecutable. Lee el disco de la imagen `.bin` (MODE2/2352,
la del README de la raíz) que haya junto al ejecutable o, si no, en `disc/`; si está en otro sitio, pon la ruta del
`.bin` en `MOH_DISC`.

La imagen la pinta la tarjeta gráfica (`moh_gfx.dll`, que `cargo build` deja junto a `moh.exe`) a varias veces la
resolución de la consola y con los vértices en posiciones de subpíxel, así que el escenario no tiembla al moverse. Por
defecto la escala es la que deja la imagen al menos al doble de las líneas de la pantalla del PC (de 4 a 8), y al
reducirla a la ventana cada píxel es la media de los que cubre (hasta 4×4): los bordes salen suavizados. Las texturas
lejanas (más de un texel por píxel de la ventana) toman la media de los texels que cubre cada píxel, hasta 4×4, para
que no parpadeen al moverse; `MOH_TEXFILTER=0` las deja como en la consola (ver más abajo para las cercanas). En los niveles hay además búfer de
profundidad para lo 3D del escenario (las entradas 2-0x1FD de la tabla de ordenación, con la profundidad de todos sus
vértices; el cielo, el arma y el marcador siguen yendo por el orden de la tabla): lo que el juego pinta después gana
aunque esté hasta `MOH_DEPTH_SLACK` unidades de SZ (8 por defecto; media entrada) más lejos por cada entrada de
diferencia, así que se respetan los polígonos que los diseñadores taparon a propósito por el orden (molduras, marcas,
sangre) y solo se corrige lo que de verdad se cruza. Lo semitransparente lo mira pero no lo escribe, y se pinta después de todo lo opaco del
escenario (si no, algo opaco de detrás que la tabla ponía delante lo tapaba: el agua del desagüe del 1-3). `MOH_DEPTH=0` lo
quita. Esa ventaja tiene un tope por vértice de `MOH_DEPTH_REACH` entradas (2 por defecto), para que una pared larga
recortada junto a la cámara no tape lo que tiene delante; los triángulos casi a la misma profundidad en sus tres
vértices (restos, sprites) pueden adelantarse hasta 12, como hace el juego para que queden encima de donde caen. Los
sprites montados alrededor de un punto (humo, fogonazos, chispas, sangre) van con la profundidad de ese punto menos su
radio, y las líneas del escenario (trazadoras) con la de sus extremos. Lo de la entrada 0 (el marcador) no toma nunca
la posición de un vértice 3D que caiga en el mismo píxel. La aguja de la brújula, que el juego proyecta con el GTE (y en panorámico ya sale
estrechada), no se estrecha otra vez con el resto del marcador. Con `MOH_PERSP_STATS=1` el registro cuenta además cuánto
de lo que se pinta en el escenario va con profundidad y cuánto sin ella.
En las misiones de un jugador, entre dos fotogramas del juego (que va a 30 por segundo) se enseña uno intermedio: el
motor vuelve a pintar el último con la cámara a medio camino del anterior, cada modelo vértice a vértice entre sus dos
posiciones (los soldados también se mueven a 60), el arma con la cámara y lo 2D del mundo movido con ella; el marcador
no cambia. Las estrellas giran con el cielo en cada imagen y en su posición sin redondear (antes se quedaban quietas
una imagen de cada dos y saltaban: temblaban al girar), la luna gira entera desde su centro (rehecha vértice a vértice
se estiraba), y los sprites del humo y del polvo de los impactos se mueven
enteros con su punto central (antes una esquina podía irse con un vértice del escenario y el sprite se estiraba).
Lo que se ve a medio giro y el juego no dibujó lo pone el escenario del fotograma anterior. Sale de lo que
proyecta el GTE (de qué es cada vértice lo dice el C con `port_draw_tag`, src/level/port_draw.h) y no cambia nada del
juego. `MOH_INTERP=0` lo quita («Movimiento a 30 imágenes por segundo» en el lanzador); `MOH_INTERP_LOG=1` apunta en
el registro cada fotograma guardado y cada intermedio.

En las misiones, con el renderizador por GPU, la VRAM de la consola ya no se pinta por software (el juego no la lee):
costaba unos 20 ms por fotograma del juego y en los picos (humo, explosiones) se perdían retrazados. Las grabaciones
no comparan entonces la VRAM, y se repiten igual con un renderizador que con el otro. `MOH_SOFTRASTER=1` la sigue
pintando.

Los compartimentos del escenario se leen enteros en cuanto el juego los pide. En la consola cada trozo se leía tras una
lectura de la música, y uno entero tardaba de 8 a 10 segundos: yendo deprisa se llegaba a zonas sin escenario.

Más mejoras de imagen en las misiones (todas con su interruptor para dejarlo como en la consola):
- Distancia de dibujo (`MOH_DRAWDIST`, de 1 a 8 veces la de la consola, 4 por defecto; «Distancia de dibujo» en el
  lanzador). El escenario se ve más lejos; lo que cae detrás del final de la tabla de ordenación va a su última
  entrada antes del cielo y lo ordena el búfer de profundidad. Los objetos se ven a la distancia de siempre
  (crates/moh/src/extras.rs).
- Recorte cercano (`MOH_NEARCLIP=0` lo quita): los triángulos con un vértice detrás de la cámara se recortan en 3D en
  vez de desaparecer, así que al pegarse a un muro ya no se abre (comp.rs y `port_near_model_tri` en render.c para los
  modelos rígidos; los soldados no). Con él, los triángulos del escenario que el juego descarta por estar de espaldas
  con sus vértices en píxeles enteros se miran también con su posición exacta: los muy finos (un camino visto casi de
  canto, lo lejano en la niebla) salían del revés por el redondeo y dejaban una raya negra o del cielo entre sus
  vecinos. Las grabaciones de antes (versión 5) se repiten sin esto.
- Niebla por píxel (`MOH_FOG=0`; «Niebla y cielo como en la consola» en el lanzador): la misma curva del GTE, pero en
  cada píxel con su profundidad en vez de en cada vértice (fog.rs). Los vértices del escenario se buscan por la
  dirección de su primitiva, no por su píxel: lejos, muchos caían en el mismo píxel con el mismo color nublado y un
  polígono tomaba el color de otro (más claro, parpadeando junto al final de la niebla).
- Pantalla de carga de 3 s (`MOH_LOADHOLD=0` la quita): en el PC el nivel carga en un momento y el arte apenas se
  veía; la misión espera con la barra llena hasta los 3 s desde que se cargó el nivel (main_loop.c, extras.rs). Son
  retrazados de la partida: va en las grabaciones, y las de antes (versión 6 o menos) se repiten sin la espera.
- Cielo sin escalones (`MOH_SKYSMOOTH=0`): el horizonte del degradado sigue a la mirada de forma continua (sky.c).
- Margen de vista (`MOH_VIEWMARGIN=1`, lo pone el lanzador; solo en LEVEL): el juego dibuja también lo que queda hasta
  512 píxeles a los lados y 120 arriba y abajo de la pantalla, unos 28° de giro de más a cada lado (el volumen de visión
  de la cámara, más ancho en proporción, en camera.c; el árbol de los compartimentos en tsp.c; el descarte de triángulos en comp.rs), para que la mira inmediata
  no enseñe huecos negros al girar deprisa. Cambia qué objetos se ven, así que viaja con las grabaciones y la red.
- Luz de los fogonazos (`MOH_FLASHLIGHT=0`; «Sin luz de los disparos»): cada disparo ilumina un instante lo que tiene
  cerca, por píxel (light.rs, gfx.wgsl). Necesita los fotogramas intermedios, que saben dónde está cada vértice.
- Texturas de cerca (`MOH_TEXFILTER`: 0 pixeladas, como en la consola; 1 nítidas, con el borde entre texels
  suavizado, por defecto; 2 suaves, bilineal; «Texturas de cerca» en el lanzador), sin mezclar índices de paleta.
- 400 marcas de bala en vez de 100 (`g_PortDecals`), el cuádruple de memoria de primitivas, sprites (humo, fogonazos)
  en posiciones de subpíxel, color de 10 bits con tramado al presentar, y lo 2D y los vídeos escalados con borde nítido.
- Pantallas de más de 60 Hz (`MOH_HZ=n` la fuerza): entre dos retrazados de la consola se presentan más imágenes
  intermedias, con un retrazado de retraso.

La distancia, el recorte cercano y el cielo cambian lo que el juego escribe en su memoria: van en las grabaciones y en
la partida en red los pone el anfitrión. Las grabaciones de versiones anteriores no se repiten igual (la memoria de
primitivas creció).
`MOH_SCALE=n` fija la escala (de 1 a 8; «Resolución» en el lanzador), `MOH_SUBPIXEL=0` deja los vértices en píxeles enteros, como en la consola,
y `MOH_RENDER=soft` pinta la ventana por software, con la imagen de la consola tal cual (también si falta la DLL o no hay
tarjeta que valga). Las texturas van con corrección de perspectiva (necesita la precisión de subpíxel): la consola las
interpola en línea recta y se tuercen y resbalan en los suelos y paredes cercanos al moverse; `MOH_PERSPECTIVE=0` (o
«Texturas como en la consola» en el lanzador) las deja así. Los vértices que la consola recorta o no sabe dividir (muy
cerca de la cámara) van donde de verdad caen, para que también esos polígonos se corrijan, y cada triángulo toma solo
texels de los suyos. `MOH_PERSP_STATS=1` apunta en el registro cada 300 fotogramas cuántos polígonos con textura van
corregidos y por qué no los demás (el marcador y los sprites no tienen profundidad), y cuántos vértices caen en sitios
distintos según el polígono (grietas; tiene que ser 0). Con cualquiera de ellos el juego
hace lo mismo: una partida grabada con uno se repite con otro.

`MOH_WIDE=1` juega las misiones en panorámico (16:9): se ve más a los lados y el marcador conserva sus proporciones,
centrado en la zona 4:3. La ventana es 16:9 desde el principio y los menús, los vídeos y las pantallas de carga se
enseñan en 4:3 en medio, con bandas a los lados: solo se estira lo que muestra el escenario en 3D (psx/gpu.rs,
`shows_scene`), así que la pantalla de carga ya no se ensancha al cargarse el nivel. Esto sí cambia lo que el juego ve (la cámara recorta
menos), así que una grabación apunta si se hizo en panorámico y se repite igual.

`MOH_MOUSE=1` juega las misiones con ratón y teclado, como un shooter de PC; F2 lo enciende y apaga en marcha. El
ratón gira la vista y la mira se queda en el centro (el juego la mueve por la pantalla y solo gira la vista al llegar al
borde). Apuntando va a la mitad de velocidad, y con la mira telescópica a un sexto, para afinar; el cuerpo sigue
clavado al apuntar, como en el juego. Teclas: W/S andar, A/D de lado, botón izquierdo disparar, derecho apuntar, Espacio
saltar, C o Control agacharse, E o R usar y recargar, Q o la rueda cambiar de arma, Esc pausa. Las flechas, Intro y las demás teclas del mando siguen valiendo, y las teclas se pasan a los botones del
esquema de control elegido en el juego, así que vale con cualquiera. En los menús y fuera de las misiones el ratón no
hace nada y el cursor se ve. `MOH_MOUSE_SENS` multiplica la sensibilidad (1: 0,05° por cuenta) y `MOH_MOUSE_INVERT=1`
invierte el eje vertical. Mueve al jugador 1 (en red, al de cada PC). Cambia lo que hace el juego, así que las
grabaciones guardan el ratón.

La mira es inmediata: el juego lee el ratón a 30 fotogramas por segundo y lo que pinta llega a la pantalla unos 3
fotogramas después, pero cada imagen (también las intermedias de 60 fps) se pinta ya girada con todo lo que se ha movido
el ratón y el juego aún no ha enseñado. Solo cambia la imagen: el juego, las grabaciones y la red siguen igual. En las
misiones de un jugador (LEVEL); `MOH_MOUSE_AHEAD=0` lo quita. Con el margen de vista (arriba), el giro adelantado no
pasa de lo que ese margen cubre: cerca del tope se frena suave, sin pararse en seco (la cámara parecía atascarse a
media vuelta). Como la cámara de cada fotograma la pone el juego en el anterior, y con pantallas de más de 60 Hz se
enseña uno más tarde, al girar muy rápido ese giro adelantado son dos o tres fotogramas del juego. Subido a un arma fija, el ratón la gira y sube o baja su mirada (prop.c).

Teclas (sin el modo ratón): flechas (cruceta), Retroceso (Select), Z (✕), X (○), A (□), S (△), Q/W (L1/R1), 1/2 (L2/R2).
Intro acepta y Esc vuelve atrás en todas las pantallas, sean del juego o del motor (los menús del juego aceptan con ✕,
casi todos también con Start, y vuelven con △: en ellos Intro es ✕ y Start a la vez y Esc es △); en la misión los dos
pausan y, en la pausa, Intro elige (✕) y Esc la cierra (Start).
El segundo jugador (pantalla partida): I/J/K/L (cruceta), Y (Start), T (Select), N (✕), M (○), H (□), U (△), 7/8
(L1/R1), 9/0 (L2/R2); su mando queda conectado al pulsar una de ellas. Los mandos de Windows (XInput) también valen: el
primero es el del puerto 1 y el segundo el del puerto 2 (A ✕, B ○, X □, Y △, LB/RB L1/R1, gatillos L2/R2, el stick
izquierdo hace de cruceta), y detrás de ellos los de Sony, DualShock 4 y DualSense, por cable o Bluetooth (sus
botones; Options es Start y Share/Create, Select). F1 alterna entre la pantalla y la VRAM entera, F12 guarda una captura
(`shot_<fotograma>.bmp`). Para salir, se cierra la ventana.

La tarjeta de memoria de la ranura 1 es `tarjeta1.mcr`, junto al ejecutable (u otra ruta en `MOH_CARD`): una imagen de
128 KB con el formato de la tarjeta de verdad, la misma que usan los emuladores. Si no existe, la tarjeta está vacía y
el archivo se crea al guardar. La ranura 2 está vacía.

## Grabar y repetir partidas

El juego es determinista: el tiempo que ve (retrazados, la música, el CD, los vídeos) lo lleva su propio reloj
(`src/clock.rs`), que avanza en pasos fijos, y no el de Windows. Con la misma entrada hace siempre lo mismo, fotograma
a fotograma, vaya el PC rápido o lento (si va lento, el juego se ralentiza en vez de saltarse fotogramas).

- `MOH_RECORD=partida.rec` graba los botones de cada retrazado, la tarjeta de memoria con la que se empieza, los
  variables que cambian lo que hace el juego (`MOH_DEBUG`, `MOH_AUTOWIN`, `MOH_LEVEL`, `MOH_WIDE`, `MOH_FULLVIEW`,
  `MOH_MATCH`, `MOH_LOBBY`, `MOH_CHEATS`), las partidas a dos que empiezan sin los menús (desde la versión 5) y, en cada retrazado, la huella de la memoria del
  juego (los datos del SLUS y de cada overlay, la RAM del juego, el scratchpad, la VRAM y la RAM de sonido).
- `MOH_REPLAY=partida.rec` la repite, también las grabadas antes del ratón (sin teclado ni mandos; la tarjeta, la de la grabación y solo en memoria) y
  compara la huella en cada retrazado. Al acabar sale con código 0 si todas coinciden y 3 si no; `moh.log` dice el
  primer retrazado distinto y en qué regiones, y deja su memoria en `volcado_<retrazado>/`. `MOH_REPLAY_CONTINUE=1`
  sigue con el teclado al acabar.
- Las huellas solo se comparan con el mismo juego, `moh.exe`, que hizo la grabación (la grabación guarda la huella de
  su código y sus datos): la memoria del juego guarda punteros, y valores sacados de ellos, que cambian si cambia el C.
  El motor puede ser otro: `moh.exe` no lleva nada de Rust y no se mueve aunque el motor cambie, así que una grabación
  sirve para ver si un cambio en Rust cambia lo que hace el juego. Con otro `moh.exe` la partida se repite igual, pero
  sin comparar (lo dice `moh.log`), salvo con `MOH_REPLAY_COMPARE=1`.
- `MOH_FAST=1` no espera al tiempo real (para repetir deprisa: unos 140 retrazados por segundo).
- `MOH_DUMP=n` guarda la memoria del retrazado n en `volcado_n/` (la otra mitad de una comparación) y
  `tools/diff_dumps.py volcado_A volcado_B` dice qué símbolos cambian (con `moh.map`, que el enlace deja junto a
  `moh.exe`). `MOH_LOG=ruta` lleva `moh.log` (y los volcados) a otro sitio, para lanzar dos a la vez.

Ejemplo (desde `port/`, con `uv` para Python):

```powershell
$env:MOH_FAST=1; $env:MOH_REPLAY="partida.rec"; .\target\i686-pc-windows-msvc\release\moh.exe; $LASTEXITCODE
$env:MOH_DUMP=941; .\target\i686-pc-windows-msvc\release\moh.exe   # en las dos ejecuciones que se comparan, cada una con su MOH_LOG
uv run --no-project python tools\diff_dumps.py a\volcado_941 b\volcado_941
```

## Jugar en red

El modo de dos jugadores, con cada jugador en su PC y su vista a pantalla completa. Por la red solo van los mandos:
los dos PCs ejecutan la misma partida entera, desde el arranque, con los mismos mandos en cada retrazado (*lockstep*), así que el juego tiene que hacer
exactamente lo mismo en los dos (lo que comprueban las grabaciones, arriba).

**Desde el menú del juego** (`src/menu.rs`), sin lanzador ni variables: al abrir `moh.exe` (sin `MOH_HOST`,
`MOH_JOIN` ni las de las pruebas; `MOH_MENU=1` lo fuerza y `MOH_MENU=0` lo quita) sale un menú con los gráficos del
disco: **campaña** (el juego original con sus menús, también para dos en un PC), **jugar en red** o salir. En red:

- La **lista de partidas**: las que esperan en la red local o en una VPN (Radmin, ZeroTier, Hamachi…; se pregunta en
  cada red de este PC), con la red por la que llega cada una, y las salas públicas del servidor de partidas, si se ha
  puesto uno (su dirección se escribe en la misma pantalla). Intro o X sobre una, y se entra.
- **Crear partida**: nombre, directa (puerto 7777) o en el servidor (pública o privada), y rollback. Mientras espera,
  una directa enseña las direcciones de este PC, cada una con su red («Ethernet (red local)», «Radmin VPN (VPN)»), y
  una del servidor, su código. Escape la cancela.
- **Unirse con código o dirección**: un código de cuatro letras (una sala del servidor) o una IP (`192.168.1.20`, con
  el puerto 7777, o `ip:puerto`).
- Lo elegido se guarda en `red.ini`, junto a `moh.exe`. Si algo falla (no contesta, otra versión…), se dice abajo y se
  sigue en el menú; si en la partida el otro se va, el juego se vuelve a abrir en el menú diciendo por qué.
- En los campos de texto se escribe sin más (Z y X son letras ahí); Intro acepta y Escape vuelve atrás. Para probarlo
  sin manos: `MOH_INPUT` y `MOH_TYPE=60:texto;200:otro` (escribe en esos fotogramas); `MOH_BIND=127.0.0.1` hace que una
  partida directa escuche solo ahí (para que Windows no pregunte por el cortafuegos en las pruebas).

Con variables de entorno, como antes:

```powershell
$env:MOH_HOST=7777; $env:MOH_LOBBY=1; .\target\i686-pc-windows-msvc\release\moh.exe  # el anfitrión: jugador 1
$env:MOH_JOIN="192.168.1.20:7777"; .\target\i686-pc-windows-msvc\release\moh.exe     # el otro: jugador 2
```

- Mientras espera, el anfitrión enseña una pantalla con su IP. Con `MOH_LOBBY=1` (lo pone el lanzador), al unirse el
  otro los dos pasan a la **sala de espera** (`src/lobby.rs`), hecha con los gráficos de los menús del disco (`MUNIF`,
  `MMULTOPT`, `MLOAD`; `src/assets.rs` los lee de la imagen). Primero, el tablón de uniformes, con la IP de cada uno:
  cada jugador elige su uniforme y su juego de armas (↑↓ elige qué cambiar, ←→ lo cambia; no se puede coger el
  uniforme del otro) y X o Start (Z o Intro) marca listo. Con los dos listos se pasa a votar el mapa, en el tablón de
  opciones con los siete mapas: cada uno vota uno con las flechas y X (círculo quita el voto), y el anfitrión elige
  además el límite, debajo. Se juega el mapa votado o, si los votos no coinciden, uno de los dos a suertes. Cada botón suena con
  los sonidos de los menús (`src/sfx.rs`, del banco de la shell; se mezclan aparte, sin tocar la SPU). La partida
  empieza sin pasar por la shell, y al acabar se vuelve a la sala. Las elecciones van por la conexión TCP del saludo. Sin
  `MOH_LOBBY`, el anfitrión lleva los menús de la consola como siempre.
- **Cada jugador lleva su juego de armas** (en el original es uno para los dos): `src/level/port_wset.h` carga también
  el del jugador 2. Sus texturas van a otro sitio de la VRAM (x 832-959, y 0-255, libre en todos los escenarios; sus
  paletas, a huecos libres de los que se apuntan al cargar) y sus modelos leen de ahí; sus sonidos se mezclan muestra
  a muestra con los del primero en los bancos 1 y 2 (cada juego pone cada sonido en el mismo número de muestra). Las
  ranuras del jugador 2 son otras (`SLOTS`/`NSLOTS` en `src/level/level.h`); la munición del suelo de un arma que no
  lleva se queda para el otro, y lo que suelta al morir solo da la de las armas que tiene el que lo coge. Las 140
  combinaciones (7 escenarios × 20 parejas de juegos) caben en VRAM; si alguna no cupiera, el jugador 2 llevaría el
  del 1.
- **Cada uno ve su vista** a pantalla completa (`MOH_FULLVIEW`, que el anfitrión pone solo): LEVEL2P dibuja las dos
  vistas a 512×240 (la del 1 en y 0, la del 2 en y 240), y cada PC enseña la suya. Las dos se siguen dibujando en los
  dos PCs porque dibujar cambia la partida (la pose de los modelos, lo que se ve), y el juego lo usa para los impactos.
  Para probarlo en un PC: `MOH_FULLVIEW=1` (y `MOH_FULLVIEW_PLAYER=2` para empezar viendo al 2); F3 cambia de vista.
- `MOH_MATCH=escenario,límite,uniforme1,uniforme2,armas1[,armas2]` empieza directamente esa partida, sin sala ni
  menús (para pruebas y grabaciones); va en la grabación. Escenarios 0-6 en el orden de la shell, límites 0-7 (2, 5,
  10 y 21 minutos, sin límite, 3, 10 y 21 victorias), uniformes 0-27, juegos de armas 0-4. `MOH_CHEATS=40` enciende
  trucos (`GameOpts.cheatsOn`, en hexadecimal; 40 es munición infinita) para probar.
- Los dos tienen que tener **el mismo `moh.exe` y la misma imagen del disco** (el saludo lo comprueba): lo más fácil es
  copiar la carpeta del juego compilado de un PC al otro. El motor (`moh_engine.dll`) mejor también, aunque no lo exige.
- El anfitrión abre el puerto en TCP y UDP (en Internet, hay que redirigirlo en su router; el que se une no necesita
  nada). `MOH_HOST=127.0.0.1:7777` escucha solo en esa dirección (para probar en un mismo PC).
- Cada uno juega con su teclado, su mando o su ratón (`MOH_MOUSE`) como si fuera el jugador 1, y le llega a su
  jugador. Sin la sala, el anfitrión elige en los menús; el del otro solo cuenta en la partida.
- El anfitrión le manda al otro las variables que cambian lo que hace el juego (`MOH_WIDE`, `MOH_DEBUG`…) y su
  tarjeta de memoria, con la que juegan los dos (el otro no la guarda).
- Lo que se pulsa se aplica unos retrazados después (el retardo): tiene que bastar para que llegue al otro PC, o el
  juego espera a que llegue. Lo elige el anfitrión al arrancar: mide la ida y vuelta con 16 pings y pone lo que tarda
  un mando en llegar y leerse, con margen para lo que varía (4 retrazados, unos 67 ms, como poco). `MOH_NET_DELAY=n`
  lo fija. Para que las esperas sean raras, además:
  - los mandos solo cambian en los retrazados pares (el juego los lee a 30 por segundo; lo pulsado o movido en un
    impar pasa al siguiente), así que solo se espera en los pares;
  - cada paquete lleva el retrazado y la hora de quien lo manda: cada PC sabe cuánto va por delante del otro, y el
    que va por delante se frena 1-2 ms por retrazado hasta igualarse, en vez de toparse con una espera entera;
  - si aun así hay que esperar más de 100 ms, el sonido se apaga suave en vez de cortarse en seco.
- **Rollback** (`MOH_ROLLBACK=1` en el anfitrión; el otro lo recibe en el saludo): en la partida no se espera a los
  mandos del otro. Cada PC sigue con los que predice (los últimos que llegaron) y, cuando llegan los de verdad y no
  coinciden, vuelve al savestate del primer retrazado equivocado y rehace hasta el presente sin pintar, presentar ni
  sonar (`src/step.rs`, `Rollback`). El retardo baja a 2 retrazados (un fotograma del juego; `MOH_NET_DELAY` lo
  cambia). Solo se predice entre dos pasos del bucle, que es donde se puede guardar; en las transiciones (cargar, vida
  nueva) y fuera de la partida se espera como en el lockstep, y tampoco se va más de 16 retrazados por delante de lo
  que ha llegado. Las huellas que se comparan y lo que se graba son solo de retrazados ya confirmados, y la huella deja
  fuera la VRAM (lo grabado lleva 0 en su lugar, y al repetir no se compara). Cada 1200 retrazados, moh.log dice
  cuántas vueltas atrás ha habido, cuántos retrazados se han rehecho y lo que tardan.

  `moh.log` apunta cada 1 200 retrazados las esperas, la ida y vuelta, el retardo, cuánto va por delante y cuánto se
  ha frenado, y cada espera de más de 100 ms. Con 40 ms de retardo en cada sentido y un 5 % de paquetes perdidos,
  las esperas pasan de 56 (1 s en total) a 5 (15 ms).
- Cada PC oye desde su jugador: en la pantalla partida original cada altavoz era de un jugador (`Sound_CalcVolume`
  de LEVEL2P, `src/level/sound.c`); con la vista propia, bajo `PORT`, el volumen y el lado se calculan como en un
  jugador desde el de este PC (`port_fullview_player`). Solo cambia el volumen de las voces, que no entra en la
  partida.
- Cada 8 retrazados los dos comparan la huella de la memoria del juego: si no coincide, `moh.log` dice
  `DESINCRONIZADA` y en qué retrazado. Para buscar la causa, grabar los dos (`MOH_RECORD`): las grabaciones de los dos
  PCs tienen que ser iguales byte a byte, y cada una se repite sin red.
- Al cerrar la ventana el otro también se cierra; si el otro deja de contestar 20 s (`MOH_NET_TIMEOUT`), se cierra
  con el código 4.
- Para probar: `MOH_NET_LAG=ms` retrasa lo que manda ese PC, `MOH_NET_LOSS=n` tira el n % de sus paquetes y
  `MOH_NET_TEST_DESYNC=n` cambia un byte de su memoria en el retrazado n.
- **Por un servidor de partidas** (`crates/moh_relay`), para jugar sin abrir puertos en el router y sin pasarse la
  IP: los PCs se conectan al servidor, que reenvía lo de uno al otro. El anfitrión crea una sala con nombre
  (`MOH_ROOM_NAME`; si no, «Partida de» y el nombre del PC) y sale en la lista del servidor, donde los demás la ven
  en el lanzador y entran con un clic; `MOH_ROOM_PRIVATE=1` no la pone en la lista. Cada sala tiene además un código
  de cuatro letras (sale en la pantalla de espera, en `moh.log` y en el lanzador) para unirse con él.

  ```powershell
  .\target\i686-pc-windows-msvc\release\moh_relay.exe 7777 --nombre "Mi servidor"   # el servidor (TCP y UDP)
  $env:MOH_RELAY="servidor:7777"; $env:MOH_HOST=1; $env:MOH_LOBBY=1; .\target\i686-pc-windows-msvc\release\moh.exe
  $env:MOH_RELAY="servidor:7777"; $env:MOH_JOIN="ABCD"; .\target\i686-pc-windows-msvc\release\moh.exe
  ```

  - **La ventana del servidor** (`crates/moh_server`, «Servidor de Medal of Honor.exe» en la carpeta portátil), para
    encenderlo en un PC de casa: el nombre y el puerto, y el botón Encender. Al encender pide al router que abra el
    puerto en TCP y UDP (UPnP) y le pregunta su IP pública, que enseña como la dirección para los jugadores (y la de
    la red local); al apagar, lo cierra. Si el router no tiene una IP pública (CG-NAT, u otro router delante), lo
    dice: desde Internet no se llega a ese PC. Mira también si el cortafuegos de Windows deja entrar al servidor y, si
    no, lo arregla con un botón (pide permiso de administrador). Enseña las salas abiertas y lo que pasa. Lo elegido
    va en `servidor.ini`; «Encender al abrir» o `--encender` lo enciende al abrirse.
  - **Sin ventana** (`moh_relay`), para un servidor alquilado: lee el mismo `servidor.ini` si está junto a él;
    `--upnp` abre el router y `--router` solo dice si el router deja abrir puertos y si su IP es pública. Solo usa la
    biblioteca estándar de Rust, así que se compila igual para Linux
    (`cargo build --release -p moh_relay --target x86_64-unknown-linux-gnu`).
  - El servidor no sabe nada del juego (no necesita el disco). Salas de hasta 16 puestos, aunque el juego de momento
    las pide de 2; en la lista salen las públicas con sitio. Cada mando pasa dos veces por la red (ida al servidor y
    vuelta), así que con un servidor lejos el retardo sube; con rollback se nota menos.
  - Por dentro, `net.rs` habla con el otro PC a través de un `Link` (`src/link.rs`): datagramas (los mandos y las
    huellas, que pueden perderse) y mensajes (el saludo y la sala de espera, que llegan todos y en orden). Hay dos: el
    directo (UDP y TCP) y el del servidor. El protocolo, compartido por el juego, el lanzador y el servidor, está en
    `crates/moh_relay/src/proto.rs`; sus mensajes son los mismos que irán por WebSocket para jugar en el navegador.
- **En la red local, sin escribir la IP:** mientras el anfitrión espera (conexión directa), contesta a las búsquedas
  que llegan por UDP al puerto 7778 (`src/lan.rs`), y el menú o el lanzador del otro PC enseñan las partidas de la red
  para entrar con un clic. Va por pregunta y respuesta para que el cortafuegos no pregunte por el lanzador. `MOH_NAME`
  cambia el nombre que se ve (si no, el del PC) y `MOH_LAN=0` no contesta. La búsqueda pregunta en cada red de este PC
  (`crates/moh_relay/src/netif.rs`, con `GetAdaptersAddresses`), así que también encuentra las partidas de una VPN
  como Radmin; cada dirección lleva el nombre de su adaptador y si es la red local, una VPN o una red virtual de
  Windows (estas no se enseñan). `moh_relay --redes` las lista.

## Carpeta portátil

`tools\portable.ps1` arma `port\dist\MedalOfHonor`, una carpeta que se copia a otro PC tal cual: el lanzador
(`Medal of Honor.exe`), `moh.exe`, `moh_engine.dll`, `moh_gfx.dll`, el runtime de Visual C++ de 32 bits
(`vcruntime140.dll`, de las Build Tools: no todos los Windows lo traen), el servidor de partidas con su ventana
(`Servidor de Medal of Honor.exe`) y sin ella (`moh_relay.exe`), y un `LEEME.txt`.

```powershell
powershell -ExecutionPolicy Bypass -File port\tools\portable.ps1 -ConDisco
```

Compila en release antes de copiar (con `-SinCompilar`, no); `-ConDisco` copia también la imagen del disco de `disc\` (si no, pon el
`.bin` en la carpeta a mano o elígelo en el lanzador) y `-Zip` deja además `port\dist\MedalOfHonor.zip`. `moh.exe`
busca el disco primero junto a sí mismo.

El lanzador (`crates/moh_launcher`, con egui) elige cómo jugar: «Jugar» abre el juego en su menú (arriba, «Jugar en
red»), y lo de antes del menú sigue ahí: crear partida en red (enseña la IP local
de este PC y deja elegir el puerto, el retardo, automático por defecto, y el rollback) o unirse (la IP y el puerto del
otro, o la partida de la lista de las que hay en la red local); o, en los dos casos, por un servidor de partidas
(su dirección; el anfitrión pone nombre a su partida, o la hace privada, y el otro la elige en la lista del servidor o
escribe su código); y las opciones (ratón y
teclado con su sensibilidad, panorámico, texturas como en la consola, resolución, sin GPU). Arranca `moh.exe` con las variables de
entorno de arriba (en red, con la sala de espera: `MOH_LOBBY=1`) y, mientras el juego está abierto, enseña lo último
que `moh.log` dice de la red; al cerrarse el juego, dice por qué (el otro ha salido, no contesta, no le deja entrar…). Lo elegido se
guarda en `lanzador.ini`, junto a él; `--jugar` arranca enseguida con eso (para un acceso directo). Los dos PCs de una
partida en red necesitan la misma carpeta: mejor armarla una vez y copiarla, porque un `moh.exe` enlazado en otra
carpeta no sale igual y el saludo lo rechaza.

## Comparar C y Rust

Las unidades de `src/` que se reescriben en Rust se apuntan en `replaced.txt`. build.rs las sigue compilando en C, con
un hueco de 5 bytes al principio de cada función, y al arrancar `src/graft.rs` pone ahí un salto a su versión en Rust.
El C que las llama y los punteros a ellas que guarda el juego no cambian, y la memoria queda igual con una versión que
con la otra, así que una grabación hecha con una se repite con la otra:

```powershell
$env:MOH_C="all"; $env:MOH_RECORD="c.rec"; .\target\i686-pc-windows-msvc\release\moh.exe   # jugar con el C
Remove-Item env:MOH_C, env:MOH_RECORD; $env:MOH_FAST=1; $env:MOH_REPLAY="c.rec"; .\target\i686-pc-windows-msvc\release\moh.exe   # repetir con Rust
```

`MOH_C=all` deja todas las funciones en C; `MOH_C=DelayedSound_Update,…` solo esas, para acotar cuál hace algo distinto.
Una reescritura nueva: la unidad en `replaced.txt`, su versión en `src/game/` (genérica en LEVEL/LEVEL2P, con lo que
usa del resto del C declarado en `src/game/level.rs`) y una línea por función en la tabla de `src/graft.rs`. De momento
los datos de la unidad se quedan en C (Rust los usa como `extern`), para que la memoria no cambie de sitio.

## Depurar

- `MOH_SCREENSHOT=200,400` guarda la pantalla en esos fotogramas, `MOH_EXIT=401` cierra en ese fotograma y
  `MOH_INPUT=300:right,340:cross+start/10` pulsa botones (en el fotograma 300, durante 4 fotogramas o los que diga
  `/n`; con un 2 delante, `2cross`, los del mando del puerto 2, que queda conectado). Juntos sirven para recorrer los
  menús sin manos. `MOH_PAD2=1` conecta el mando del puerto 2 desde el principio. `MOH_HIDDEN=1` hace que la ventana no se
  vea ni se active nunca (un gancho CBT le quita `WS_VISIBLE` al crearla y no deja activarla), para que las pruebas sin
  manos no le quiten el foco a nadie; el juego corre igual y las capturas salen igual.
- `MOH_NODRAW=1` no pinta nada (`300-900,1500-1600`: en esos retrazados): el juego corre igual, solo la GPU deja de
  pintar las primitivas (es lo que hará el rollback al rehacer fotogramas). `MOH_REPLAY_IGNORE=vram` no compara esas
  regiones al repetir: así se comprueba que, sin pintar, la lógica sale igual.
- `MOH_SAVESTATE_TEST=60,20`: en LEVEL2P, cada 60 retrazados guarda la partida (`src/savestate.rs`), sigue 20, vuelve
  a donde guardó y los hace otra vez; repitiendo una grabación, replay.rs compara las huellas las dos veces. moh.log
  dice lo que tardan. `MOH_SAVESTATE_SKIP=spu,clock,scratch…` no restaura esas partes (para ver qué hace falta).
- `MOH_STEP=0`: en LEVEL2P, el bucle de siempre (los retrazados dentro de `Frame_Sync`) en vez del que lleva el motor
  (abajo). Sirve para comparar los dos con una grabación.
- `MOH_DEBUG=spawn@1200,tp@1260,aim@1290,win@1500` hace cosas en esos retrazados con LEVEL o LEVEL2P cargado: matar al
  jugador (`kill`), ganar el nivel con los objetivos cumplidos (`win`), invencible (`god`), crear los enemigos más
  cercanos (`spawn`), llevar al jugador junto a uno (`tp`) y apuntarle (`aim`), y apuntar en `moh.log` los enemigos
  (`enemies`) u objetos (`objs`). `MOH_AUTOWIN=300` gana cada nivel 300 retrazados después de cargarlo (para recorrer
  una misión entera) y `MOH_LEVEL=1.3` hace que LEVEL cargue ese nivel en vez del que eligió la shell. Lo explica
  `src/debug.rs`.
- `MOH_AVLOG=1` apunta en `moh.log` cuándo llega cada fotograma de vídeo, con qué retraso suena su audio y cuándo se
  le da al juego.
- Si se cae, `moh.log` dice dónde (con la pila, si se deja recorrer, y las direcciones de código que hay en ella: se
  traducen con `llvm-symbolizer --obj=moh.exe <dirección>`, o `--obj=moh_engine.dll` las del motor, desde
  `0x10000000`).
- `MOH_NOSOUND=1` arranca sin abrir la tarjeta de sonido, y `MOH_PCM=ruta` escribe además la mezcla de la SPU en ese
  fichero (PCM crudo, 44 100 Hz, estéreo, 16 bits), para comprobar el sonido sin oírlo.
- Si el juego se queda colgado (5 s sin un retrazado), `moh.log` dice dónde estaba (`COLGADO`, con los registros).
- `MOH_TRACE=1 cargo build` compila el C del juego con `-finstrument-functions-after-inlining`: el informe de caída
  añade las últimas 64 funciones del juego en las que se entró.

La primera vez, `cargo build` ejecuta `tools/prepare_data.py`: comprueba la huella de los cuatro ejecutables de
`disc/extracted` y saca con splat (los mismos `config/*.yaml` que el build matching) sus datos y el `.rodata` de cada
unidad a `port/gen/asm`, que no se sube nunca. Lo repite solo cuando cambian `config/*.yaml` o `config/symbols*.txt`;
para forzarlo, `uv run --no-project --python 3.12 --with "splat64[mips]==0.50.1" python port/tools/prepare_data.py
--force` desde la raíz.

## Comprobar que el build matching no cambia

Desde WSL, con un clon Linux ya preparado (`tools/setup.sh`, `python3 tools/configure.py`, con `disc/`):

```sh
port/tools/verify_matching.sh [ruta del clon]   # copia include/ y src/ de este checkout y lanza ninja
```

## Cómo está hecho

- `crates/moh/build.rs` saca los datos (arriba) y compila el C del juego con clang para i686 (`i686-pc-windows-gnu`
  con `-mno-ms-bitfields`: con el ABI de MSVC, los campos de bits de tipos mezclados de las estructuras del juego
  quedan en otros desplazamientos; el objeto sigue siendo COFF y cdecl, y enlaza con el de Rust): de los overlays, todas las unidades `game` de
  `config/units.json` menos las bibliotecas de SHELL; del SLUS, solo `main_text2.c` (el resto es el SDK y el dibujo en
  asm, que pone Rust). Traduce a x86 los `.data.s` de splat y el `.rodata` que citan los `INCLUDE_RODATA`, pone a cada
  overlay un prefijo en sus símbolos (`level__…`; LEVEL y LEVEL2P comparten casi todos los nombres) y genera un stub
  en Rust para cada función del SDK que aún no está escrita (avisa la primera vez que se llama; la lista, en
  `$OUT_DIR/missing.txt`).
- Juego y motor van por separado. build.rs enlaza `moh.exe` con link.exe: solo el C del juego, su libc, sus datos, su
  RAM (el montón) y su scratchpad, y una entrada que le pasa el control al motor (`moh_engine_main`). Así, todo lo que
  ve el juego (sus datos, su código, su montón y su pila, que Windows pone justo detrás de la imagen) está siempre en
  las mismas direcciones mientras el C no cambie, y las huellas de una grabación valen con otro motor. El C llama al
  motor por la tabla de importación de `moh_engine.dll` (build.rs hace la biblioteca de importación con llvm-dlltool,
  antes de que exista la DLL); el motor ve los símbolos del C como absolutos, en su dirección en `moh.exe` (`cabs.o`,
  sacado de `moh.map`), y por eso va en una base fija (`0x10000000`) y se enlaza con lld-link (`.cargo/config.toml`):
  link.exe calcula mal los saltos relativos a un símbolo absoluto. XInput se carga al primer uso: importada sin más,
  revienta al cargar una DLL enlazada con lld-link.
- Los tres overlays viven a la vez en el ejecutable. Cada uno tiene sus datos en su propia sección; cargarlo
  (`LoadOverlayFile`) es devolverlos a como venían en el disco (`src/overlay.rs`).
- `moh.exe` queda por debajo de 16 MB (`/FIXED /BASE:0x400000`) porque la tabla de ordenación de la GPU guarda
  punteros de 24 bits. La pila también (2 MB, `/STACK`): el juego pone primitivas en ella. Windows la pone justo
  encima de la imagen (`moh.log` avisa si la RAM del juego o la pila pasan de 16 MB). El motor no tiene ese límite.
- Solo 32 bits: el C guarda punteros en `u32` y en sus estructuras (823 campos de puntero en 292 estructuras, que en
  64 bits ocuparían 8 bytes y no cuadrarían con los datos del disco), y un proceso de 32 bits no carga una DLL de 64,
  así que el motor tampoco puede pasar solo. Los 64 bits esperan a que el juego deje de depender de eso (más
  subsistemas en Rust, o punteros de 32 bits en las estructuras del C).
- `src/psx/`: el SDK en Rust, con los nombres y firmas de PSY-Q.
  - `cd.rs` (libds): sectores de la imagen del disco. La lectura se hace dentro de `DsRead` y el callback se llama antes
    de volver, porque el juego lo espera dando vueltas sobre una variable.
  - `gpu.rs` (libgpu): la GPU en software. Interpreta las mismas órdenes GP0 que la consola (polígonos planos, Gouraud y
    con textura de 4/8/15 bits, semitransparencia, líneas, sprites, rellenos y copias) sobre una VRAM de 1024×512, y
    recorre la tabla de ordenación en `DrawOTag`. También los TIM (`OpenTIM`, `ReadTIM`, `GsGetTimInfo`).
  - `gte.rs` (el GTE en software, con tests) y `libgte.rs` (matrices, `RotTransPers`, trigonometría), que pasa por el
    GTE donde el SDK lo hacía, para dejar sus registros igual.
  - `pad.rs` (libpad): dos mandos digitales, del teclado y de los mandos de Windows (`src/gamepad.rs`, XInput). El
    del puerto 2 solo está conectado cuando hay con qué manejarlo; el multijugador lo pide.
  - `card.rs` (libmcrd): la tarjeta de memoria sobre una imagen `.mcr` (directorio, bloques encadenados, crear,
    leer, escribir, borrar y formatear). Las órdenes acaban en el momento y llaman al callback antes de volver.
  - `spu.rs` (libspu y lo que se usa de libsnd): la SPU en software. 512 KB de RAM de sonido, 24 voces ADPCM con su
    envolvente ADSR, y la IRQ por dirección con la que la música de los niveles rellena su búfer doble. Mezcla hasta la
    hora del reloj del juego (44 100 muestras por segundo, en cada retrazado y mientras se espera un fotograma de vídeo), con el audio
    del CD encima, y lo entrega a `src/audio.rs` (waveOut). Sin reverberación: la shell la enciende, pero el juego no
    le manda ninguna voz (todas las enciende con libspu, y solo libsnd las mandaba a ella), así que no se oía.
  - `stream.rs` (`DsRead2` y el anillo `St*` de libcd): la lectura continua de los vídeos, al ritmo del CD (75 o 150
    sectores por segundo, por el reloj del juego). Junta los sectores de vídeo en fotogramas para `StGetNext` y decodifica el
    audio XA hacia la SPU. Cada fotograma se le da al juego cuando suena el audio que llegó con él (lo que tarda en
    pasar por la cola del CD y por la tarjeta de sonido, que se toma fija en 100 ms), así que imagen y sonido van a la
    par. Los fotogramas esperan en memoria fija, porque el juego guarda los punteros a ellos.
  - `mdec.rs` (libpress): `DecDCTvlc` (el flujo de bits de los `.STR` versión 2, con la tabla de códigos de MPEG-1) y
    el MDEC (descuantización, IDCT y YCbCr a RGB de 15 bits). `DecDCTin` descomprime el fotograma entero y
    `DecDCTout` sirve cada franja y llama al callback antes de volver.
  - `sys.rs`: `VSync` (avanza el reloj un retrazado, presenta el fotograma, mezcla el sonido y lee el teclado),
    callbacks, contadores. LEVEL espera dando vueltas sobre `VSync(-1)` con trabajo de fondo entre vuelta y vuelta:
    el retrazado llega a la quinta vuelta, así que hace siempre el mismo trabajo y cada fotograma suyo son dos
    retrazados.
  - Lo que falta (`_96_remove`, que en la consola desmontaba el CD de la BIOS), stub.
- `src/game/`: partes del juego reescritas en Rust, las que en el original iban en asm a mano o lo transliteraban:
  `comp.rs` (`Compartment_DrawPolys`: los polígonos de los compartimentos, con niebla, colores animados, luz dinámica
  y la subdivisión de los que se acercan a la cámara), `skin.rs` (`Skin_TransformBones`: los huesos de los modelos
  con piel) y `ot.rs` (`Ot_Splice`). Exportan los mismos símbolos para LEVEL y LEVEL2P. Y las unidades del C ya
  reescritas (`replaced.txt`, arriba): `delayed_sound.rs`, con lo que usan del resto de LEVEL en `level.rs`.
- `src/clock.rs`: el reloj del juego, en muestras de audio (1/44 100 s; un retrazado son 735), que marca el paso
  esperando al tiempo real. `src/replay.rs`: grabar, repetir, la huella y los volcados. `src/graft.rs`: los injertos.
- `src/video.rs`: la ventana (minifb) y la entrada. Con `MOH_RENDER=soft`, enseña la zona de la VRAM que la GPU manda
  a la pantalla.
- `crates/moh_gfx` (`moh_gfx.dll`) y `src/gfx.rs`, que la carga: el renderizador por GPU (wgpu). La GPU por software
  sigue pintando la VRAM que ve el juego; cada primitiva que pinta (y cada copia, relleno o subida a la VRAM) se pinta
  también en una VRAM `MOH_SCALE` veces más grande en la tarjeta gráfica, y la ventana enseña la zona de pantalla de
  esa. Las texturas salen de una copia de la VRAM de la consola, puesta al día antes de cada `DrawOTag` con las filas
  que han cambiado (así vale lo que el juego pinta para usarlo de textura); la semitransparencia, con los cuatro modos
  de mezcla de la consola. Precisión de subpíxel: el GTE apunta la posición exacta de cada vértice que proyecta en una
  tabla que se busca por el valor entero de la primitiva (si dos vértices dan el mismo entero gana el último, con un
  error de menos de un píxel de la consola). Nada de esto vuelve al juego. Va en una DLL para que wgpu no agrande
  `moh_engine.dll` (arriba); la interfaz es `crates/moh_gfx/src/api.rs`. Corrección de perspectiva: el GTE apunta
  también la profundidad de cada vértice, y si la sabe de los tres de un triángulo, la tarjeta interpola textura y
  color con ella (si dos vértices dan el mismo entero con profundidades distintas, ese triángulo va en línea recta).
  Un vértice que el GTE recorta (fuera de ±1024) o no sabe dividir (más cerca que H/2) se apunta con su proyección de
  verdad, en coma flotante desde las coordenadas de la cámara, para que los polígonos más cercanos, los que más se
  tuercen, también se corrijan. Cada vértice cae en el mismo sitio en todos los polígonos que lo comparten (la
  posición sale solo de su SXY; por polígono solo se elige la profundidad), para que entre vecinos no queden grietas
  ni escalones en la textura. El sombreador no deja salir las coordenadas de textura del rectángulo de las de cada triángulo (un error de redondeo
  en un borde tomaría el texel de al lado).
- Panorámico (`MOH_WIDE`, solo con LEVEL o LEVEL2P cargado): el GTE encoge la X proyectada a 3/4 alrededor del centro
  y `camera.c` (bajo `PORT`) ensancha 4/3 el recorte horizontal de la vista, así que cabe un tercio más de escena en los
  mismos 512 píxeles, que la ventana estira a 16:9. Lo plano (marcador, textos, mira) se encoge a 3/4 en la DLL para que
  no salga ancho: en la tabla de cada vista es lo que va tras la entrada 0 (el escenario va antes), más lo que no va en
  una tabla de vista y `DrawPrim`; lo que va de borde a borde y es liso o semitransparente (los fundidos, que son de un
  trozo de textura, al morir y reaparecer o al empezar; destellos, separador de la pantalla partida) se queda como
  está, cubriendo todo el ancho.
- Ratón (`MOH_MOUSE`, `src/mouse.rs`): en cada retrazado el motor lee cuánto se ha movido el cursor y lo devuelve al
  centro de la ventana, y pasa las teclas y los botones del ratón a los botones que el esquema de control de su jugador
  usa para cada acción (`g_CtlActMask` y `g_CtlDigital` del overlay cargado). `Player_Control`, en los dos
  `player.c`, pregunta bajo `PORT` (`src/level/port_mouse.h`) si hay modo ratón; si lo hay, gira la vista con lo que
  se ha movido en vez de con los ejes del mando y deja la mira en su sitio. Lo que se ha movido y si el modo está puesto
  van en cada retrazado de la grabación (desde la versión 4, de cada jugador), y `MOH_INPUT` lo simula: `1700:mx=40/30` (40 cuentas a la derecha
  en cada uno de 30 retrazados), `my=`, `lmb`, `rmb`, `kw`, `ka`, `ks`, `kd`.
- Red (`src/net.rs`): el saludo va por TCP (la tarjeta no cabe en un paquete UDP) y los mandos por UDP: cada paquete
  repite los mandos que el otro aún no ha confirmado y lleva las últimas huellas. Se engancha en `video.rs`, justo
  antes de `replay::input`, así que una grabación hecha en red guarda los mandos de los dos. Cuando un PC espera al
  otro, `clock::forgive` perdona ese rato al reloj real: si no, correría para recuperarlo y volvería a ir por delante.
- La pila del juego empieza siempre en la misma dirección (64 KB por debajo de la base de la del hilo; `run_game` en
  `lib.rs`), no donde acaben los marcos del motor: el C guarda a veces direcciones de la pila en su memoria
  (`Zone_FloorAt` dejaba en `g_pFloorPos` el `VECTOR` de quien la llama; nadie lo lee y en el PC ya no se guarda, pero
  quedan direcciones de la pila de paso en el scratchpad), y si la pila se moviera con cada cambio en Rust, la huella
  también.
- **El motor lleva el bucle** de LEVEL2P (`src/step.rs`, fase 7): bajo `PORT`, `Level_Run` le pasa al motor
  `Level2P_Step` (`src/level2p/port_step.h`), que avanza el juego hasta el siguiente retrazado y vuelve; el motor lo
  hace (`sys::tick`) y la vuelve a llamar. Los cuatro bucles anidados de `Level_Run` son una fase, y el fotograma se
  parte donde `Frame_Sync` esperaba los retrazados: `MainLoop_Head` (con `DrawFrame_Head`), `Frame_SyncStep` (que,
  donde a `VSync(-1)` le llegaría el retrazado, devuelve 1: `port_vsync_poll`) y `MainLoop_Tail` (con
  `DrawFrame_Tail`). Hace lo mismo y en el mismo orden que el bucle de siempre. La fase y la etapa viven en el motor
  (`port_step_state`), no en la memoria del juego. Cargar, una vida nueva y salir siguen siendo llamadas de una vez,
  con sus `VSync(0)` dentro. Cada paso corre con la pila 64 KB por debajo del marco de `Level_Run`, sin depender de
  los marcos del motor que quedan en medio.
- `src/crash.rs`: el informe de caídas y el vigilante de cuelgues (arriba).
- `src/sony.rs`: los mandos de Sony, que Windows no da por XInput: un hilo los busca y otro por mando lee sus
  informes HID.
- `c/libc.c`: la libc del juego (`printf`, `rand`, `memcpy` y `memset` igual que en la consola…), que build.rs renombra (`psx_printf`…)
  para que no choque con la de Windows.
- El C se compila con `-ftrivial-auto-var-init=zero`: las variables locales que el juego no inicializa (o solo en
  parte, como el relleno de una estructura) valen 0 y no lo que dejó en la pila el código de antes, que cambia de una
  ejecución a otra. Los datos de cada grupo (el SLUS con la libc, y cada overlay) van en su propia sección, entre
  `port_ov_<grupo>_start` y `_end`, que es lo que resume la huella.

## Estado

Fase 8 (cambios en el juego que valen la pena, más allá del original), empezada. Paso 1 hecho: las texturas ya no se
tuercen ni resbalan al moverse (corrección de perspectiva por defecto, arriba). Medido con `MOH_PERSP_STATS=1` andando y
girando en la misión 1: el 94 % de los polígonos con textura iba ya corregido, el 2 % eran los más cercanos, con un
vértice recortado (ahora también se corrigen), y de lo que queda sin corregir, los grandes son el marcador (2D) y
algún triángulo de un solo texel con un vértice detrás de la cámara; los ambiguos (mismo entero, distinta
profundidad) son casi todos pequeños y lejanos. Después, una raya negra en el suelo y otra en el arma: dos polígonos
vecinos ponían el mismo vértice en sitios algo distintos; ahora cada vértice tiene una sola posición (0 de 5,6
millones de vértices en sitios distintos en los niveles 1.1-1.3, 2.1, 2.2 y 3.1).

Fase 7 (cimientos para jugar en el navegador y con más jugadores), planificada en [docs/fase7.md](docs/fase7.md),
empezada. Paso 1 hecho: el motor lleva el bucle de LEVEL2P (arriba). Comprobado con una grabación de 2 599 retrazados
(los dos jugadores andando y disparando, una muerte, la pausa): hecha con el bucle de siempre (`MOH_STEP=0`) y
repetida con el nuevo, y al revés, la memoria es la misma salvo, en 84 retrazados sueltos, unas direcciones de la pila
que quedan en el scratchpad (la pila de cada paso está 64 KB más abajo); con el nuevo, grabar y repetir da todas las
huellas iguales. En red, dos procesos con 30 ms de retardo y un 5 % de pérdidas: grabaciones iguales byte a byte, sin
desincronizarse. Una partida de 2 minutos acaba, enseña los resultados y vuelve a empezar la siguiente.
Paso 2 hecho: simular sin pintar (`gpu::set_nodraw`, `MOH_NODRAW`). El juego no lee la VRAM, así que basta con que la
GPU no pinte las primitivas; todo el C corre igual (tablas de ordenación, poses, lo que se ve). Repetida la misma
grabación sin pintar ni un fotograma, todas las huellas salen iguales menos la VRAM, y cada retrazado cuesta 0,4-0,6 ms
en vez de 6-7 (un fotograma del juego, unos 1,2 ms). Al volver a pintar, la imagen vuelve en un par de fotogramas.
Paso 4, primera parte, hecha: rollback en red (arriba). Probado con dos procesos en un PC y los dos jugadores
cambiando de mandos sin parar: con 40 ms de retardo y un 5 % de pérdidas en cada sentido, unas 25 vueltas atrás cada
1200 retrazados (de 2-5 retrazados, 4-5 ms cada una), 2-3 esperas en vez de muchas, con 2 retrazados de retardo en
vez de 6; con 100 ms en cada sentido (220 ms de ida y vuelta), sin desincronizarse, vueltas de hasta 9 retrazados
(unos 16 ms). Las grabaciones de los dos salen iguales y se repiten sin red con todas las huellas iguales; la
desincronización provocada se detecta en los dos. El lockstep sin rollback sigue igual. Falta: el transporte detrás
de un trait y el servidor de relé.
Paso 3 hecho: savestates en memoria (`src/savestate.rs`): las regiones de la memoria del juego (6,2 MB con la RAM de
sonido) y lo que el juego nota del motor (la SPU, la GPU, el GTE, el reloj, los retrazados, el CD, el flujo, el ratón
y la fase del bucle por pasos), entre dos pasos del bucle. Repitiendo la grabación y volviendo 20 retrazados atrás cada
60 (o 150 cada 200, pasando por una muerte), todas las huellas salen iguales; si no se restaura la SPU, el reloj o el
scratchpad, salen distintas en la primera vuelta. Guardar cuesta unos 1,4 ms y restaurar 1 ms.

Fase 6 (jugar en red desde la pantalla partida) cerrada. Hecho: la pantalla partida se graba y se repite igual
(2 399 retrazados de LEVEL2P desde la shell, con los dos jugadores andando, girando y disparando; grabada en tiempo
real y con sonido sale byte a byte igual que a toda velocidad y sin sonido), también con el ratón. Y el juego en red
por lockstep (arriba), probado con dos procesos en el mismo PC: las grabaciones de los dos salen iguales byte a byte,
también con 30 ms de retardo y un 10 % de paquetes perdidos en cada sentido, y con el ratón en el que se une (gira al
jugador 2); la desincronización provocada se detecta en los dos en el mismo retrazado. Y con dos PCs de verdad en la
misma red local, con la carpeta portátil (abajo): funciona. Después, la vista propia a pantalla completa, la sala de
espera y un juego de armas por jugador (arriba): comprobados con capturas de cada jugador, grabaciones que se repiten
con todas las huellas iguales y dos procesos en red sin desincronizarse. Sin probar aún: por Internet, y con dos PCs
la sala y los juegos de armas distintos. Después, cada PC oye desde su jugador, los fundidos cubren todo el
panorámico y el lockstep elige solo el retardo y se sincroniza para no tener que esperar (arriba).

*Rollback* (que cada PC siga sin esperar al otro, adivinando sus mandos, y rehaga los fotogramas si se equivoca):
medido con `MOH_PROFILE=1` (moh.log dice cada 600 retrazados en qué se va el tiempo), un fotograma de LEVEL2P con
las dos vistas cuesta unos 25 ms, y casi todo (23 ms) es el rasterizador por software que pinta en la VRAM emulada;
la lógica del juego, unos 1,4 ms. Rehacer fotogramas solo cabe sin pintarlos (la lógica no lee lo pintado). Falta
guardar y restaurar el estado entero en un retrazado, incluida la pila del C.

Cambios de esta fase en las grabaciones: la versión 4 guarda el ratón de cada jugador y la 5 las partidas que
empiezan sin los menús (las de antes se siguen leyendo). Y la pila del juego ya no se mueve con el motor (arriba): las grabaciones hechas antes de esto, al
repetirlas, pueden salir distintas desde que se carga una misión (una dirección de la pila en `g_pFloorPos`; visto
con la pantalla partida), aunque la partida es la misma.

Fase 5 (alta resolución y panorámico) cerrada. Los 64 bits quedan para cuando los subsistemas que guardan punteros
estén reescritos en Rust (arriba). Hecho: el renderizador por GPU, a 4× y con precisión de
subpíxel (comprobado con la shell, la sesión informativa y la misión 1; una grabación hecha con él se repite con la
ventana por software con todas las huellas iguales). Los vídeos de 24 bits y lo que el juego pinta para usarlo de
textura siguen a la resolución de la consola. También el panorámico (misión 1 y pantalla partida; una grabación en
panorámico se repite con todas las huellas iguales). El marcador panorámico va encogido en el centro en vez de pegado a
los bordes, y algún objeto plano que el juego pinta en la escena (la luna) sale ancho. Las texturas con corrección de
perspectiva, como opción. Y las huellas estables entre compilaciones: el juego (`moh.exe`) y el motor
(`moh_engine.dll`) van por separado, y una grabación hecha con un motor se compara con otro (comprobado con 160 KB
más de código y datos en el motor: 2 199 retrazados de la misión 1, todas las huellas iguales). Y el modo ratón y
teclado, como opción (comprobado en la misión 1: girar, andar, apuntar, disparar y de lado; una grabación con el ratón
se repite con todas las huellas iguales).

Fase 4 (determinismo) acabada: el juego hace siempre lo mismo con la misma entrada; se graban y repiten partidas con
la huella de la memoria en cada retrazado (comprobado con la intro y sus vídeos, la sesión informativa, la misión 1
jugada y ganada y la vuelta a la shell: 7 200 retrazados iguales; una grabación hecha a toda velocidad también se
repite igual a la real), y el arnés compara
una unidad en C con su reescritura en Rust (la primera, `delayed_sound.c`).
La primera partida grabada a mano destapó una caída (al crear un objeto, `Obj_SetAnim` copiaba vértices a un
`prevVerts` nulo): el `memcpy` y el `memset` de la libc de la consola no hacen nada con un destino nulo, y el puerto
usaba los de Windows; ahora usa unos como los de la consola.

Fase 3 (la misión 1) acabada: la shell arranca desde el disco con los vídeos de la intro (imagen y sonido), sus menús y
sus sonidos; la sesión informativa de la misión 1 pone su vídeo en el marco de la pared, y al empezar la misión se carga
LEVEL y se juega: el escenario con niebla y cielo, el arma en primera persona, andar, disparar, recargar, impactos y
marcas, la música del nivel en flujo desde el CD y los efectos con su volumen por distancia. Los soldados salen cuando
sus guiones los crean, disparan y hieren, y mueren de un tiro (sueltan el casco y el arma); el jugador muere y
reaparece. Al ganar un nivel salen la evaluación, el nombre del jugador, guardar en la tarjeta y el informe del nivel
siguiente; los tres niveles de la misión 1 se suceden y al acabarla salen su vídeo (M1G) y la misión 2. Cargar la
partida desde la mesa de la sala de guerra la sigue donde iba. El multijugador (LEVEL2P) se juega a pantalla partida,
con muertes, marcador y vuelta a la shell al acabar.

Lo que el C hacía con direcciones de la consola, corregido con `#ifdef PORT`: leer o escribir a través de un puntero
nulo que en la consola apuntaba a RAM baja (`Obj_Create`, `InitRenderObject`, `Obj_SetAnim` con un modelo sin
animaciones, `Obj_Hurt` sin causante al caer al vacío, `Flash_Init` sin desplazamiento al crear un enemigo,
`Obj_FindFloor` sin normal en los recogibles de LEVEL2P, `FileList_Find` sin base, `FreeRenderObject` con las piezas
de un enemigo, y `Obj_CalcHitPoints` en LEVEL2P antes de que el jugador tenga cámara), las direcciones KSEG0 (`0x80000000 | …`) del callback de retrazado, y `Vab_Load`, que se salía del
bloque que reservaba (en la consola caía en memoria libre; en el PC pisaría el montón). Y `Attachment_Fall` pasaba un
`s32` donde `Coll_WorldFloorAt` escribe una normal de 8 bytes: en la consola caía en la pila sin hacer daño; en x86
pisaba los registros guardados y el juego se caía al soltar un enemigo el casco.

Un fallo del C que solo sale en x86, corregido con `#ifdef PORT` en dos sitios: el orden de evaluación de los argumentos
(`Menu_ParseRsc` y `LOAD_STILL` leían un índice antes de que `Rsc_Find` lo escribiera: gcc de MIPS evalúa de izquierda
a derecha y clang en x86 al revés). Si algo se comporta distinto que en la consola sin motivo, mirar primero ahí.
