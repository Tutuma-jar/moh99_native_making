#ifndef INCLUDE_ASM_H
#define INCLUDE_ASM_H

/*
 * INCLUDE_ASM / INCLUDE_RODATA (adaptado de la plantilla de splat).
 * - Build normal: incluye el ensamblador original generado por splat en asm/ (no versionado).
 * - SKIP_ASM (CI, research R4): no incluye nada, para compilar solo el C sin archivos del juego.
 * - M2CTX / PERMUTER: herramientas de decompilación que no deben ver el asm.
 * splat NO regenera este archivo (generate_asm_macros_files: False en la config de splat).
 * - PORT (puerto nativo, port/): no hay asm de MIPS; todo lo de este archivo queda vacío.
 */
#ifdef PORT

#define INCLUDE_ASM(FOLDER, NAME)
/* Las cadenas y tablas de `.rodata` las traduce port/crates/moh/build.rs desde el asm de splat: en una pasada solo
   de preprocesador (PORT_LIST_RODATA) cada INCLUDE_RODATA deja una marca con su archivo, y en la compilación nada. */
#ifdef PORT_LIST_RODATA
#define INCLUDE_RODATA(FOLDER, NAME) PORT_RODATA_MARK FOLDER #NAME
#else
#define INCLUDE_RODATA(FOLDER, NAME)
#endif
#define ASM_PAD(N)
#define RODATA_PAD(N)

#else /* !PORT */

#if !defined(M2CTX) && !defined(PERMUTER) && !defined(SKIP_ASM)

#ifndef INCLUDE_ASM
#define INCLUDE_ASM(FOLDER, NAME) \
    __asm__( \
        ".section .text\n" \
        "    .set noat\n" \
        "    .set noreorder\n" \
        "    .include \"" FOLDER "/" #NAME ".s\"\n" \
        "    .set reorder\n" \
        "    .set at\n" \
    )
#endif
#ifndef INCLUDE_RODATA
#define INCLUDE_RODATA(FOLDER, NAME) \
    __asm__( \
        ".section .rodata\n" \
        "    .include \"" FOLDER "/" #NAME ".s\"\n" \
        ".section .text" \
    )
#endif

__asm__(".include \"include/macro.inc\"\n");

#else

#ifndef INCLUDE_ASM
#define INCLUDE_ASM(FOLDER, NAME)
#endif
#ifndef INCLUDE_RODATA
#define INCLUDE_RODATA(FOLDER, NAME)
#endif

#endif

/*
 * ASM_PAD(N): N instrucciones `nop` de relleno detrás de una función ya escrita en C.
 * En el original algunas funciones van seguidas de `nop` que no pertenecen a ninguna función
 * (final de un archivo objeto original); splat los deja en el `.s` de la función anterior, tras
 * su `endlabel`, así que al pasarla a C se perderían y todo lo que sigue se desplazaría.
 * Se emite también con SKIP_ASM: no depende de ningún archivo del juego.
 * N tiene que ser un número literal (se pasa tal cual a `.rept`, sin expandir macros).
 * Usa .pushsection/.popsection para no cambiar la sección en la que gcc cree estar.
 */
#define ASM_PAD(N) \
    __asm__( \
        ".pushsection .text\n" \
        "    .rept " #N "\n" \
        "    nop\n" \
        "    .endr\n" \
        ".popsection\n" \
    )

/*
 * RODATA_PAD(N): N palabras a cero en `.rodata` detrás de la tabla de saltos de la función
 * anterior. En el original algunas tablas llevan una palabra a cero de relleno que gcc no emite
 * (research G3); sin ella, todo el `.rodata` que sigue se desplaza. Va justo después de la
 * función: gcc escribe la tabla al terminar la función y el `__asm__` de nivel superior detrás.
 */
#define RODATA_PAD(N) \
    __asm__( \
        ".pushsection .rodata\n" \
        "    .rept " #N "\n" \
        "    .word 0\n" \
        "    .endr\n" \
        ".popsection\n" \
    )

#endif /* PORT */

#endif /* INCLUDE_ASM_H */
