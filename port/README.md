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

`moh.exe` escribe su registro en `moh.log`, junto al ejecutable. Escape cierra la ventana.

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

- `crates/moh/build.rs` saca los datos (arriba) y compila el C del juego con clang para i686: de los overlays, todas las unidades `game` de
  `config/units.json` menos las bibliotecas de SHELL; del SLUS, solo `main_text2.c` (el resto es el SDK y el dibujo en
  asm, que pone Rust). Traduce a x86 los `.data.s` de splat y el `.rodata` que citan los `INCLUDE_RODATA`, pone a cada
  overlay un prefijo en sus símbolos (`level__…`; LEVEL y LEVEL2P comparten casi todos los nombres) y genera un stub
  en Rust para cada función del SDK que aún no está escrita (avisa la primera vez que se llama; la lista, en
  `$OUT_DIR/missing.txt`).
- Los tres overlays viven a la vez en el ejecutable. Cada uno tiene sus datos en su propia sección; cargarlo
  (`LoadOverlayFile`) es devolverlos a como venían en el disco (`src/overlay.rs`).
- Todo el ejecutable queda por debajo de 16 MB (`/FIXED /BASE:0x400000`) porque la tabla de ordenación de la GPU
  guarda punteros de 24 bits. Por lo mismo, y porque el juego guarda punteros en `u32`, de momento solo 32 bits.
- `src/psx/`: el SDK en Rust. Hecho: el GTE en software (`gte.rs`, con tests) y `VSync`. El resto, stubs.
- `c/libc.c`: la libc del juego (`printf`, `rand` igual que en la consola…), que build.rs renombra (`psx_printf`…)
  para que no choque con la de Windows.

## Estado

Fase 1 (esqueleto): compila, enlaza y arranca. `main` carga SHELL y entra en `shell_entry`, que se para en la primera
lectura del CD (`DsRead` es un stub). Siguiente: CD (sectores leídos de la imagen `.bin`), GPU por software, mando,
hasta ver el menú.
