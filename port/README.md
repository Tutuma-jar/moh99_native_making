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

`moh.exe` escribe su registro en `moh.log`, junto al ejecutable. Lee el disco de la imagen `disc/*.bin` (MODE2/2352,
la del README de la raíz); si está en otro sitio, pon la ruta del `.bin` en `MOH_DISC`.

Teclas: flechas (cruceta), Intro (Start), Retroceso (Select), Z (✕), X (○), A (□), S (△), Q/W (L1/R1), 1/2 (L2/R2).
F1 alterna entre la pantalla y la VRAM entera, F12 guarda una captura (`shot_<fotograma>.bmp`) y Escape cierra.

Para depurar:

- `MOH_SCREENSHOT=200,400` guarda la pantalla en esos fotogramas, `MOH_EXIT=401` cierra en ese fotograma y
  `MOH_INPUT=300:right,340:cross+start/10` pulsa botones (en el fotograma 300, durante 4 fotogramas o los que diga
  `/n`). Juntos sirven para recorrer los menús sin manos.
- Si se cae, `moh.log` dice dónde (con la pila, si se deja recorrer, y las direcciones de código que hay en ella: se
  traducen con `llvm-symbolizer --obj=moh.exe <dirección>`).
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
- Los tres overlays viven a la vez en el ejecutable. Cada uno tiene sus datos en su propia sección; cargarlo
  (`LoadOverlayFile`) es devolverlos a como venían en el disco (`src/overlay.rs`).
- Todo el ejecutable queda por debajo de 16 MB (`/FIXED /BASE:0x400000`) porque la tabla de ordenación de la GPU
  guarda punteros de 24 bits. Por lo mismo, y porque el juego guarda punteros en `u32`, de momento solo 32 bits.
- `src/psx/`: el SDK en Rust, con los nombres y firmas de PSY-Q.
  - `cd.rs` (libds): sectores de la imagen del disco. La lectura se hace dentro de `DsRead` y el callback se llama antes
    de volver, porque el juego lo espera dando vueltas sobre una variable.
  - `gpu.rs` (libgpu): la GPU en software. Interpreta las mismas órdenes GP0 que la consola (polígonos planos, Gouraud y
    con textura de 4/8/15 bits, semitransparencia, líneas, sprites, rellenos y copias) sobre una VRAM de 1024×512, y
    recorre la tabla de ordenación en `DrawOTag`. También los TIM (`OpenTIM`, `ReadTIM`, `GsGetTimInfo`).
  - `gte.rs` (el GTE en software, con tests) y `libgte.rs` (matrices, `RotTransPers`, trigonometría), que pasa por el
    GTE donde el SDK lo hacía, para dejar sus registros igual.
  - `pad.rs` (libpad): un mando digital en el puerto 1, desde el teclado.
  - `spu.rs` (libspu y lo que se usa de libsnd): la SPU en software. 512 KB de RAM de sonido, 24 voces ADPCM con su
    envolvente ADSR, y la IRQ por dirección con la que la música de los niveles rellena su búfer doble. Mezcla por el
    reloj (44 100 muestras por segundo, en cada retrazado y mientras se espera un fotograma de vídeo), con el audio
    del CD encima, y lo entrega a `src/audio.rs` (waveOut). Sin reverberación todavía.
  - `stream.rs` (`DsRead2` y el anillo `St*` de libcd): la lectura continua de los vídeos, al ritmo del CD (75 o 150
    sectores por segundo, por el reloj). Junta los sectores de vídeo en fotogramas para `StGetNext` y decodifica el
    audio XA hacia la SPU, así que imagen y sonido van a la par.
  - `mdec.rs` (libpress): `DecDCTvlc` (el flujo de bits de los `.STR` versión 2, con la tabla de códigos de MPEG-1) y
    el MDEC (descuantización, IDCT y YCbCr a RGB de 15 bits). `DecDCTin` descomprime el fotograma entero y
    `DecDCTout` sirve cada franja y llama al callback antes de volver.
  - `sys.rs`: `VSync` (60 Hz, presenta el fotograma, mezcla el sonido y lee el teclado), callbacks, contadores.
    `VSync(-1)` da el retrazado si ya toca, porque LEVEL espera dando vueltas sobre el contador.
  - Lo demás (la tarjeta de memoria), stubs.
- `src/game/`: partes del juego reescritas en Rust, las que en el original iban en asm a mano o lo transliteraban:
  `comp.rs` (`Compartment_DrawPolys`: los polígonos de los compartimentos, con niebla, colores animados, luz dinámica
  y la subdivisión de los que se acercan a la cámara), `skin.rs` (`Skin_TransformBones`: los huesos de los modelos
  con piel) y `ot.rs` (`Ot_Splice`). Exportan los mismos símbolos para LEVEL y LEVEL2P.
- `src/video.rs`: la ventana (minifb); enseña la zona de la VRAM que la GPU manda a la pantalla.
- `src/crash.rs`: el informe de caídas y el vigilante de cuelgues (arriba).
- `c/libc.c`: la libc del juego (`printf`, `rand` igual que en la consola…), que build.rs renombra (`psx_printf`…)
  para que no choque con la de Windows.

## Estado

Fase 3 (la misión 1): la shell arranca desde el disco con los vídeos de la intro (imagen y sonido), sus menús y sus
sonidos; la sesión informativa de la misión 1 pone su vídeo en el marco de la pared, y al empezar la misión se carga
LEVEL y se juega: el escenario con niebla y cielo, el arma en primera persona, andar, disparar, recargar, impactos y
marcas, la música del nivel en flujo desde el CD y los efectos con su volumen por distancia. Falta, y por eso se salta
o no hace nada: la reverberación y la tarjeta de memoria (`MemCard*`).

Lo que el C hacía con direcciones de la consola, corregido con `#ifdef PORT`: leer o escribir a través de un puntero
nulo que en la consola apuntaba a RAM baja (`Obj_Create`, `InitRenderObject`, `Obj_SetAnim` con un modelo sin
animaciones), las direcciones KSEG0 (`0x80000000 | …`) del callback de retrazado, y `Vab_Load`, que se salía del
bloque que reservaba (en la consola caía en memoria libre; en el PC pisaría el montón).

Un fallo del C que solo sale en x86, corregido con `#ifdef PORT` en dos sitios: el orden de evaluación de los argumentos
(`Menu_ParseRsc` y `LOAD_STILL` leían un índice antes de que `Rsc_Find` lo escribiera: gcc de MIPS evalúa de izquierda
a derecha y clang en x86 al revés). Si algo se comporta distinto que en la consola sin motivo, mirar primero ahí.
