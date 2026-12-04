#ifndef SHELL_H
#define SHELL_H

#include "common.h"

/* Valor imposible: para en el depurador. */
#ifdef PORT
void port_assert_fail(const char *file, s32 line);
#define ASSERT_FAIL() port_assert_fail(__FILE__, __LINE__)
#else
#define ASSERT_FAIL() __asm__ volatile("break 0, 8")
#endif

/* Acceso a un campo aún sin estructura (salida de m2c): se sustituye al tipar el objeto. */
#define FIELD(ptr, type, off) (*(type *)((u8 *)(ptr) + (off)))
#define FIELDP(ptr, ptype, off) (*(ptype)((u8 *)(ptr) + (off)))  /* ptype: tipo puntero completo (punteros a función) */

/* Color de libgte (PSY-Q): `cd` es el código de la primitiva. */

/* Árbol de menús. Cada estructura es lo que reserva su creadora, y de ahí sale el
 * tamaño:
 *   Menu       0x84   Menu_New: una pantalla; lista global g_pMenuFirst/g_pMenuLast por prev/next. Sus seis
 *                     manejadores (onEnter…onDestroy) los instala la creadora de cada pantalla (`XMenu_Create`) y
 *                     `Menu_RunFrame` los llama según las banderas de +0x74…+0x79.
 *   MenuItem   0xBC   MenuItem_New(menu): elemento; lista cur/first/last/count de su pantalla. `Menu.backdrop` y
 *                     `Menu.overlay` son dos elementos sueltos (fondo y primer plano).
 *   MenuActor  0x94   MenuActor_New(menu): modelo animado de la escena, con su pista de claves (ActorTrack).
 *   MenuBox    0x8C   MenuBox_New(item): caja; se carga y se recorre, pero nadie la dibuja.
 *   MenuImage  0xDC   MenuImage_New(item): imagen (un POLY_FT4 por búfer). `label` es el rótulo fijo del elemento y
 *                     la lista son sus opciones (`Left`/`Right` en línea la recorren y copian `index` a `*pOption`).
 *   MenuModel  0x140  MenuModel_New(item): modelo 3D de un elemento (fijo o en lista).
 *   MenuMovie  0x60   MenuMovie_New(item): vídeo que reproduce `Menu_DrawBackdrop`.
 * `Menu` es el objeto que reciben los manejadores de cada pantalla y los `Next`/`Prev` en línea. */
struct Menu;
struct MenuItem;
struct MenuActor;
struct MenuBox;
struct MenuImage;
struct MenuModel;
struct MenuMovie;
struct ActorTrack;
struct ActorKey;
struct MenuTbl;

/* Vector de tres componentes de 32 bits. */
/* Resultados de las funciones Card_ */
#define CARD_OK              0 /* hecho */
#define CARD_BUSY            1 /* sigue en marcha */
#define CARD_NEW             2 /* tarjeta nueva */
#define CARD_ERR_OTHER       (-2)
#define CARD_ERR_ARGS        (-3) /* argumentos */
#define CARD_ERR_START       (-4) /* no arrancó */
#define CARD_ERR_INVALID     (-5) /* tarjeta no válida */
#define CARD_ERR_NO_CARD     (-6)
#define CARD_ERR_NO_DIR      (-7) /* sin directorio leído */
#define CARD_ERR_NO_FILE     (-8)
#define CARD_ERR_NO_MEM      (-10)
#define CARD_ERR_EXISTS      (-13)
#define CARD_ERR_UNFORMATTED (-14)
#define CARD_ERR_FULL        (-16)
#define CARD_ERR_WRITE       (-17)
/* Órdenes de Card_Command */
#define CARD_ACCEPT  0
#define CARD_READ    1
#define CARD_WRITE   2
#define CARD_FORMAT  3
#define CARD_CREATE  4
#define CARD_DELETE  5
#define CARD_CLOSE   6
/* Resultados y funciones de libmcrd */
#define McErrNone         0
#define McErrCardNotExist 1
#define McErrCardInvalid  2
#define McErrNewCard      3
#define McErrNotFormat    4
#define McErrFileNotExist 5
#define McErrAlreadyExist 6
#define McErrBlockFull    7
#define McFuncExist      1
#define McFuncAccept     2
#define McFuncReadFile   3
#define McFuncWriteFile  4
#define McFuncReadData   5
#define McFuncWriteData  6
/* Pasos de Save_Step y Load_Step (g_SaveStep, g_LoadStep) */
#define STEP_DETECT   0 /* busca la tarjeta */
#define STEP_HEADERS  1 /* lee las cabeceras */
#define STEP_POLL     2
#define STEP_FORMAT   3 /* formatea */
#define STEP_TRANSFER 4 /* escribe o lee la partida */
#define STEP_DELETE   5 /* borra la partida que se va a sustituir */
#define STEP_CLOSE    6
#define STEP_RESET    7
#define STEP_LIST     8 /* lista en pantalla */
#define STEP_ASK      9 /* pregunta si se sustituye */
#define STEP_DONE     10
/* Aviso de Save_ShowPrompt y de Load_ShowPrompt */
#define SAVE_NOTHING       (-1)
#define SAVE_CHECKING      0
#define SAVE_NO_CARD       1
#define SAVE_CHOOSE        2
#define SAVE_FORMATTING    3
#define SAVE_SAVING        4
#define SAVE_SAVED         5
#define SAVE_BAD_CARD      6
#define SAVE_FORMAT_FAILED 7
#define SAVE_FAILED        8
#define SAVE_ASK_FORMAT    9
#define SAVE_ASK_REPLACE   10
#define LOAD_NOTHING       (-1)
#define LOAD_CHECKING      0
#define LOAD_NO_CARD       1
#define LOAD_CHOOSE        2
#define LOAD_LOADING       3
#define LOAD_LOADED        4
#define LOAD_BAD_CARD      5
#define LOAD_FAILED        6
#define LOAD_UNFORMATTED   7
/* g_LaunchMode (Game_SetLaunch) */
#define LAUNCH_NONE    0
#define LAUNCH_MISSION 1
#define LAUNCH_MULTI   2
#define LAUNCH_3       3 /* sin apuntar el resultado en la partida */
/* g_LevelExitReason: de 0 a 3 la pone el nivel (Level_Exit) */
#define REASON_WON     0
#define REASON_MENU    1
#define REASON_RESTART 2
#define REASON_ENDED   3
#define REASON_TITLE   4 /* no se viene de ningún nivel */
#define REASON_DONE    5 /* ya apuntado (Progress_Update) */
/* Volumen de los efectos y del CD (g_Snd.sfxMode, g_Snd.cdMode) */
#define VOL_OFF  0
#define VOL_LOW  1
#define VOL_MID  2
#define VOL_HIGH 3
/* Tipo de modelo y banderas de Model_Create: las caras que trae su fichero */
#define MODEL_TYPE      0x3F
#define MODEL_F3        0
#define MODEL_G3        1
#define MODEL_FT3       2
#define MODEL_GT3       3
#define MODEL_GT4       4 /* GT3 con ventana de textura y desplazamiento de las UV (scrollU/V, que nadie activa): no son cuadriláteros */
#define MODEL_FT3_SPHERE 5 /* FT3 cuyas UV salen de la normal rotada de cada vértice: mapa esférico (Model_UpdateEnvMap) */
#define MODEL_FT3_ENV    6 /* FT3 con su textura y, encima, el mismo mapa esférico semitransparente y aditivo (Model_InitEnvMap) */
#define MODEL_SEMITRANS 0x40
/* Bandera de Tex_Upload: con los dos bits bajos, el modo de mezcla */
#define TEX_SEMITRANS 0x4

typedef struct Vec3 {
    s32 x, y, z;
} Vec3;

typedef struct MenuActor {
    char name[0x1C]; /* 0x0: nombre del recurso del modelo */
    u8 texName[0x1C]; /* 0x1C: nombre de su lista de texturas (vacío o el comodín: sin ella) */
    u8 tex2Name[0x1C]; /* 0x38: nombre de la segunda lista (mapa de entorno) */
    s32 flags; /* 0x54: tipo de modelo (& 0x3F) y banderas de Model_Create */
    struct ActorTrack *track; /* 0x58: pista de animación */
    struct Model *model; /* 0x5C: modelo */
    struct Model *shadow; /* 0x60: segunda copia del modelo (sombra), si hasShadow */
    struct TexList *tex; /* 0x64: lista de texturas del modelo */
    struct TexList *tex2; /* 0x68: segunda lista de texturas (mapa de entorno, tipo 6) */
    u8 hidden; /* 0x6C: 1: Menu_DrawActors ni avanza su pista ni lo dibuja (lo dibuja ActorTrack_Step); nadie lo pone */
    u8 altRsc; /* 0x6D: 1: sus recursos están en el segundo .rsc */
    u8 hasShadow; /* 0x6E: 1: lleva copia de sombra */
    u8 pad6F[0x1];
    VECTOR shadowScale; /* 0x70: escala de la copia de sombra (viene del registro y se copia a su ModelXform.scale) */
    s32 otBias; /* 0x80: se copia a Model.otBias del modelo y de la sombra */
    struct MenuActor *prev; /* 0x84: actor anterior */
    struct MenuActor *next; /* 0x88: actor siguiente */
    struct Menu *menu; /* 0x8C: pantalla dueña */
    s32 index; /* 0x90: índice en su pantalla */
} MenuActor;

/* Vaivén de color entre dos extremos (0x38 bytes): `ColorPulse_Step` avanza un paso y `ColorPulse_Setup` prepara
 * cada tramo. Lo llevan dentro las imágenes de menú (`MenuImage +0x90`) y el fundido de pantalla (el principio del
 * bloque global `g_Fade`, `FadeState`). */
typedef struct ColorPulse {
    CVECTOR from; /* 0x0: color de un extremo (r, g, b) */
    CVECTOR to; /* 0x4: color del otro extremo */
    CVECTOR cur; /* 0x8: color actual */
    s32 val[3]; /* 0xC: color actual en 16.16 */
    s32 pad18;
    s32 step[3]; /* 0x1C: incremento por paso */
    s32 pad28;
    s32 period; /* 0x2C: pasos de cada tramo (0 o menos: color fijo, el de `from`) */
    s32 pos; /* 0x30: paso dentro del tramo */
    u8 flip; /* 0x34: sentido del próximo tramo (se invierte al empezarlo): 0, el siguiente va de `from` a `to`; 1, vuelve */
} ColorPulse;

typedef struct MenuBox {
    char name[0x1C]; /* 0x0: nombre */
    u8 pad1C[0x4];
    s32 unused20; /* 0x20: MenuRecBox.unused34 (Menu_Parse); nadie lo lee: ninguna función dibuja las cajas */
    s32 unused24; /* 0x24: MenuRecBox.unused38 (Menu_Parse); nadie lo lee: ninguna función dibuja las cajas */
    s32 unused28; /* 0x28: MenuRecBox.unused24 (Menu_Parse); nadie lo lee: ninguna función dibuja las cajas */
    s32 unused2C; /* 0x2C: MenuRecBox.unused28 (Menu_Parse); nadie lo lee: ninguna función dibuja las cajas */
    s32 unused30; /* 0x30: MenuRecBox.unused2C (Menu_Parse); nadie lo lee: ninguna función dibuja las cajas */
    s32 unused34; /* 0x34: MenuRecBox.unused30 (Menu_Parse); nadie lo lee: ninguna función dibuja las cajas */
    s32 unused38; /* 0x38: MenuRecBox.unused3C (Menu_Parse); nadie lo lee: ninguna función dibuja las cajas */
    u8 unused3C; /* 0x3C: MenuRecBox.unused40 (Menu_Parse); nadie lo lee: ninguna función dibuja las cajas */
    u8 unused3D; /* 0x3D: MenuRecBox.unused41 (Menu_Parse); nadie lo lee: ninguna función dibuja las cajas */
    u8 pad3E[0x2];
    ColorPulse pulse; /* 0x40: vaivén de color de la caja (`pulse.period` -1: ninguno) */
    s32 depth; /* 0x78: viene del registro (MenuRecBox.depth) y nadie lo lee, porque ninguna función dibuja las cajas; que sea la
                   posición en la tabla de ordenación se deduce de MenuImage.depth */
    struct MenuBox *prev; /* 0x7C: caja anterior */
    struct MenuBox *next; /* 0x80: caja siguiente */
    struct MenuItem *item; /* 0x84: elemento dueño */
    s32 index; /* 0x88: índice en su elemento */
} MenuBox;

typedef struct MenuImage {
    char name[0x1C]; /* 0x0: nombre del recurso de la imagen */
    struct TexList *tex; /* 0x1C: lista de texturas (TexList) cargada, NULL si no tiene */
    u8 pad20[0x4];
    u16 subX; /* 0x24: recorte de la textura (registro 6): origen */
    u16 subY; /* 0x26: recorte de la textura: origen */
    s16 subW; /* 0x28: recorte de la textura: tamaño (-1: la textura entera) */
    s16 subH; /* 0x2A: recorte de la textura: tamaño (-1: la textura entera) */
    u8 isSub; /* 0x2C: 1: viene del registro 6 (con los cuatro datos de +0x24) */
    u8 pad2D[0x1];
    u16 x; /* 0x2E: posición en pantalla */
    u16 y; /* 0x30: posición en pantalla */
    s16 w; /* 0x32: ancho si sized (algunas pantallas lo usan como etiqueta) */
    s16 h; /* 0x34: alto si sized */
    u8 rotated; /* 0x36: 1: UV giradas 90 grados */
    u8 sized; /* 0x37: 1: tamaño de w y h, 0: el de la textura */
    u8 altRsc; /* 0x38: 1: la textura está en el segundo .rsc */
    u8 hidden; /* 0x39: 1: no se dibuja */
    u8 disabled; /* 0x3A: 1: Left/Right la saltan al cambiar de opción */
    u8 pad3B[0x1];
    POLY_FT4 prim[2]; /* 0x3C: la primitiva con que se dibuja, una por búfer de pantalla */
    u8 semi; /* 0x8C: distinto de 0: se dibuja semitransparente (código 0x2E en vez de 0x2C) */
    u8 pad8D[0x1];
    u16 abr; /* 0x8E: modo de semitransparencia (0 a 3) que, con `semi`, MenuImage_Load pasa a TexList_Load con TEX_SEMITRANS;
                 el registro no lo trae y solo CalibMenu_OnEnter lo pone (a 0): siempre 0, mitad y mitad */
    ColorPulse pulse; /* 0x90: vaivén de color de la imagen (`pulse.period` -1: ninguno); MenuImage_Draw dibuja con `from` en el modo 0, `cur` (avanzando) en el 1 y `to` en el 2 */
    s32 depth; /* 0xC8: posición en la tabla de ordenación, 0 a 0x5FF */
    struct MenuImage *prev; /* 0xCC: imagen anterior */
    struct MenuImage *next; /* 0xD0: imagen siguiente */
    struct MenuItem *item; /* 0xD4: elemento dueño */
    s32 index; /* 0xD8: índice entre las opciones de su elemento */
} MenuImage;

/* Aspecto de un modelo de menú (0x2C bytes): color, matriz de luces, matriz de colores de las luces (por columnas)
 * y color de fondo. Un `MenuModel` lleva dos y `variant` dice cuál se usa (`MenuModel_GetPose`). */
typedef struct ModelLook {
    u8 r; /* 0x0: color del modelo */
    u8 g; /* 0x1 */
    u8 b; /* 0x2 */
    u8 pad3;
    u16 light[9]; /* 0x4: direcciones de las tres luces (se cargan cambiadas de signo) */
    u16 color[9]; /* 0x16: color de cada luz, por columnas de la matriz: R, G y B de la luz 0, de la 1 y de la 2 */
    u8 backR; /* 0x28: color de fondo */
    u8 backG; /* 0x29 */
    u8 backB; /* 0x2A */
    u8 pad2B;
} ModelLook;

typedef struct MenuModel {
    char name[0x1C]; /* 0x0: nombre del recurso del modelo */
    u8 texName[0x1C]; /* 0x1C: nombre de su lista de texturas */
    struct TexList *tex; /* 0x38: lista de texturas */
    struct TexList *tex2; /* 0x3C: segunda lista de texturas (mapa de entorno) */
    struct Model *model; /* 0x40: modelo cargado */
    u8 pad44[0x4];
    u8 fixed; /* 0x48: 1: es el modelo fijo del elemento */
    u8 altRsc; /* 0x49: 1: el modelo está en el segundo .rsc */
    u8 texAltRsc; /* 0x4A: 1: las texturas están en el segundo .rsc */
    u8 pad4B[0x1];
    s32 flags; /* 0x4C: tipo de modelo (& 0x3F) y banderas de Model_Create */
    s32 screenX; /* 0x50: centro de proyección (0x7FFFFFFF: el de la pantalla) */
    s32 screenY; /* 0x54: centro de proyección (0x7FFFFFFF: el de la pantalla) */
    Vec3 pos; /* 0x58: posición inicial del modelo */
    Vec3 rot; /* 0x64: giro inicial (solo se usa la palabra baja de cada uno) */
    ModelLook look[2]; /* 0x70: los dos aspectos */
    s32 variant; /* 0xC8: cuál de los dos bloques de pose de +0x70 se usa */
    s32 unusedCC; /* 0xCC: copia de MenuRecModel.unusedC0 (Menu_Parse); nadie lo lee */
    u8 semi; /* 0xD0: 1: semitransparente */
    u8 padD1[0x3];
    s32 otBias; /* 0xD4: quinto argumento de Model_Create (Model.otBias) */
    s32 unusedD8; /* 0xD8: copia de MenuRecModel.unusedCC; nadie lo lee */
    s32 unusedDC; /* 0xDC: copia de MenuRecModel.unusedD0; nadie lo lee */
    s32 unusedE0; /* 0xE0: copia de MenuRecModel.unusedD4; nadie lo lee */
    s32 unusedE4[3]; /* 0xE4: copia de MenuRecModel.unusedD8; nadie lo lee */
    u8 padF0[0x4];
    u16 unusedF4[3]; /* 0xF4: copia de MenuRecModel.unusedE4; nadie lo lee */
    s32 unusedFC; /* 0xFC: copia de MenuRecModel.unusedEC; nadie lo lee */
    VECTOR scale; /* 0x100: escala (0x1000 = 1) */
    u8 tex2Name[0x1C]; /* 0x110: nombre de la segunda lista (mapa de entorno) */
    u8 hidden; /* 0x12C: distinto de 0, MenuModel_Draw no lo dibuja (nadie lo pone en SHELL) */
    u8 pad12D[0x3];
    s32 index; /* 0x130: índice en su elemento */
    struct MenuModel *prev; /* 0x134: modelo anterior */
    struct MenuModel *next; /* 0x138: modelo siguiente */
    struct MenuItem *item; /* 0x13C: elemento dueño */
} MenuModel;

typedef struct MenuMovie {
    char name[0x1C]; /* 0x0: nombre del vídeo */
    s32 lastFrame; /* 0x1C: último fotograma que se reproduce (se copia a los parámetros de reproducción) */
    u8 doubleSpeed; /* 0x20: 1: el vídeo se lee a doble velocidad (g_MovieDoubleSpeed) */
    u8 pad21[0x3];
    s16 rgb24; /* 0x24: parámetros de reproducción (0x28 bytes, que Menu_DrawBackdrop copia a g_MovieParams): 1 = vídeo de 24 bits */
    u8 pad26[0x2];
    s16 screenW; /* 0x28: ancho de la pantalla */
    s16 x; /* 0x2A: dónde se dibuja */
    s16 y; /* 0x2C: dónde se dibuja */
    s16 frameW; /* 0x2E: tamaño del fotograma */
    s16 frameH; /* 0x30: tamaño del fotograma */
    u8 pad32[0x2];
    s32 paramLastFrame; /* 0x34: MovieParams.lastFrame; Menu_DrawBackdrop pone `lastFrame` (+0x1C) en la copia global */
    s32 vlcSize; /* 0x38: tamaño de los búferes de VLC (0: el de por defecto) */
    s16 volume; /* 0x3C: volumen del audio */
    u8 pad3E[0x2];
    s32 pollCb; /* 0x40: función que se llama en cada fotograma: si devuelve 2, el vídeo se corta */
    s8 keep; /* 0x44: 1: el último fotograma se copia a los dos búferes de pantalla */
    u8 pad45[0x1];
    s16 keepX; /* 0x46: adónde se copia */
    s16 keepY; /* 0x48: adónde se copia */
    u8 pad4A[0x6];
    struct MenuMovie *prev; /* 0x50: vídeo anterior */
    struct MenuMovie *next; /* 0x54: vídeo siguiente */
    struct MenuItem *item; /* 0x58: elemento dueño */
    s32 index; /* 0x5C: índice en su elemento */
} MenuMovie;

/* Un juego de luz de una pose, en 16.16. */
typedef struct PoseLight {
    VECTOR back; /* 0x0: color de fondo */
    VECTOR dir[3]; /* 0x10: direcciones de las tres luces (se cargan cambiadas de signo) */
    VECTOR color[3]; /* 0x40: color de cada luz */
} PoseLight;

/* Una pose en 16.16, tal como se interpola (0x10C bytes); Model_ApplyPose pasa al modelo la parte entera. */
typedef struct PoseFx {
    PoseLight light[2]; /* 0x0: los dos juegos de luz (ActorTrack.altLight elige) */
    VECTOR pos; /* 0xE0: posición */
    VECTOR rot; /* 0xF0: giro */
    s32 screenX; /* 0x100: centro de proyección */
    s32 screenY; /* 0x104 */
    s32 scale; /* 0x108: escala, igual en los tres ejes */
} PoseFx;

typedef struct ActorKey {
    s32 index; /* 0x0: índice en la pista */
    struct ActorKey *next; /* 0x4: clave siguiente */
    struct ActorKey *prev; /* 0x8: clave anterior */
    struct ActorTrack *track; /* 0xC: pista dueña */
    s32 blend; /* 0x10: 1: mezcla de vértices hacia el fotograma de la clave siguiente */
    s32 anim; /* 0x14: animación del modelo en esta clave (con `blend` en la clave anterior, los vértices de esa clave van hacia el primer fotograma de esta) */
    PoseFx key; /* 0x18: pose de la clave */
    PoseFx cur; /* 0x124: pose actual, que se aplica al modelo (Model_ApplyPose) */
    PoseFx step; /* 0x230: lo que cambia la pose en cada paso hasta la clave siguiente */
    s32 sfxId; /* 0x33C: sonido al llegar a la clave (> 0) */
    s32 sfxArg; /* 0x340: segundo argumento del callback de sonido */
    s32 stepNo; /* 0x344: paso actual hacia la clave siguiente (vuelve a 0 al pasar de `steps`) */
    s32 steps; /* 0x348: pasos hasta la clave siguiente */
    s32 stepShift; /* 0x34C: log2 de los pasos con que se dividen los incrementos de vértice de la mezcla; nunca se escribe (Mem_AllocZero lo deja en 0: no divide) */
} ActorKey;

typedef struct ActorTrack {
    u8 pad0[0x40];
    struct ActorKey *first; /* 0x40: primera clave */
    struct ActorKey *last; /* 0x44: última clave */
    struct ActorKey *cur; /* 0x48: clave actual */
    s32 count; /* 0x4C: nº de claves */
    s32 altLight; /* 0x50: distinto de 0: Model_ApplyPose toma el segundo juego de luz de la pose (`light[1]`) en vez del primero */
    struct Model *model; /* 0x54: modelo al que se aplica */
    u8 ready; /* 0x58: 1: ActorTrack_Prepare ya calculó los incrementos */
    u8 pad59[0x3];
    s32 (*onSound)(s32, s32); /* 0x5C: callback de sonido (Screen_PlaySfx) */
    u8 needBuffers; /* 0x60: 1: alguna clave mezcla vértices y faltan los búferes */
    u8 pad61[0x3];
    SVECTOR *vertBuf; /* 0x64: vértices mezclados en s16 que dibujan los GT3/GT4 (Model.blendVerts); al entrar en una clave que mezcla (Step o NextKey), copia de Model.drawnVerts, el fotograma de animación del último dibujo */
    VECTOR *vertCur; /* 0x68: vértices interpolados (16.16) */
    VECTOR *vertDelta; /* 0x6C: incremento por paso de cada vértice */
} ActorTrack;

typedef struct MenuTbl {
    s32 count; /* 0x0: nº de palabras */
    u8 *data; /* 0x4: las palabras (a continuación de la cabecera) */
} MenuTbl;

typedef struct MenuItem {
    char name[0x1C]; /* 0x0: nombre del elemento */
    char linkName[0x1C]; /* 0x1C: nombre de la pantalla a la que lleva (Menu_ResolveLinks pone link) */
    s32 id; /* 0x38: índice del elemento en su pantalla */
    struct Menu *link; /* 0x3C: pantalla (Menu) a la que lleva, la que nombra linkName */
    u8 pad40[0x4];
    void *onDestroy; /* 0x44: callback al destruir el elemento */
    u8 pad48[0x8];
    u8 hidden; /* 0x50: 1: no se dibuja */
    u8 disabled; /* 0x51: 1: el cursor lo salta */
    u8 pad52[0x2];
    s32 style; /* 0x54: estilo de dibujo, 1 a 15 (Menu_DrawItems) */
    u8 lit; /* 0x58: 1: se dibuja como elegido aunque no lo sea (uniformes: mientras el jugador no ha confirmado) */
    u8 pad59[0x3];
    u8 *box; /* 0x5C: caja fija (registro 4 con fixed) */
    struct MenuBox *curBox; /* 0x60: caja actual */
    struct MenuBox *firstBox; /* 0x64: primera caja */
    struct MenuBox *lastBox; /* 0x68: última caja */
    s32 boxCount; /* 0x6C: nº de cajas */
    struct MenuImage *label; /* 0x70: imagen fija: el rótulo */
    struct MenuImage *option; /* 0x74: opción actual (imagen) */
    struct MenuImage *firstOption; /* 0x78: primera opción */
    struct MenuImage *lastOption; /* 0x7C: última opción */
    s32 optionCount; /* 0x80: nº de opciones */
    s32 *pOption; /* 0x84: si no es NULL, variable enlazada con el índice de la opción actual */
    struct MenuModel *model; /* 0x88: modelo fijo */
    struct MenuModel *curModel; /* 0x8C: modelo actual */
    struct MenuModel *firstModel; /* 0x90: primer modelo */
    struct MenuModel *lastModel; /* 0x94: último modelo */
    s32 modelCount; /* 0x98: nº de modelos */
    s32 *pModel; /* 0x9C: si no es NULL, variable enlazada con el índice del modelo actual */
    struct MenuMovie *curMovie; /* 0xA0: vídeo actual */
    struct MenuMovie *firstMovie; /* 0xA4: primer vídeo */
    struct MenuMovie *lastMovie; /* 0xA8: último vídeo */
    s32 movieCount; /* 0xAC: nº de vídeos */
    struct MenuItem *prev; /* 0xB0: elemento anterior */
    struct MenuItem *next; /* 0xB4: elemento siguiente */
    struct Menu *menu; /* 0xB8: pantalla dueña */
} MenuItem;

typedef struct Menu {
    char name[0x1C]; /* 0x0: nombre de la pantalla (por él se busca en la lista global) */
    struct MenuItem *cur; /* 0x1C: elemento elegido (el cursor) */
    struct MenuItem *first; /* 0x20: primer elemento */
    struct MenuItem *last; /* 0x24: último elemento */
    s32 count; /* 0x28: nº de elementos */
    s32 *pSel; /* 0x2C: si no es NULL, variable donde se copia el id del elemento elegido */
    struct MenuActor *curActor; /* 0x30: actor actual (el primero creado; nadie lo cambia) */
    struct MenuActor *firstActor; /* 0x34: primer actor (modelo animado de la escena) */
    struct MenuActor *lastActor; /* 0x38: último actor */
    s32 actorCount; /* 0x3C: nº de actores */
    struct MenuItem *backdrop; /* 0x40: grupo suelto del registro 5: imágenes, modelos y vídeo del fondo */
    struct MenuItem *overlay; /* 0x44: grupo suelto del registro 0xC: imágenes y modelos de primer plano */
    struct MenuTbl *table; /* 0x48: tabla de palabras del registro 9 (cada pantalla la usa a su manera) */
    u8 pad4C[0x4];
    void *data; /* 0x50: datos propios de la pantalla, los reserva su creadora */
    u8 pad54[0x4];
    void (*onDestroy)(struct Menu *); /* 0x58: manejador: al destruir la pantalla */
    void (*onEnter)(struct Menu *); /* 0x5C: manejador: al entrar (carga recursos) */
    void (*onLeave)(struct Menu *); /* 0x60: manejador: al salir (libera recursos) */
    void (*onDraw)(struct Menu *); /* 0x64: manejador: dibujo por fotograma */
    void (*onUpdate)(struct Menu *); /* 0x68: manejador por fotograma que ninguna pantalla instala */
    s32 (*onInput)(struct Menu *); /* 0x6C: manejador: lee el mando y devuelve una orden */
    void (*onCommand)(struct Menu *, s32); /* 0x70: manejador: atiende la orden de onInput */
    u8 enterPending; /* 0x74: 1: Menu_RunFrame llama a onEnter */
    u8 leavePending; /* 0x75: 1: Menu_RunFrame llama a onLeave al final del fotograma */
    u8 drawOn; /* 0x76: 1: se llama a onDraw */
    u8 updateOn; /* 0x77: 1: se llama a onUpdate */
    u8 inputOn; /* 0x78: 1: se llama a onInput */
    u8 commandOn; /* 0x79: 1: se llama a onCommand */
    u8 pad7A[0x2];
    struct Menu *prev; /* 0x7C: pantalla anterior de la lista global */
    struct Menu *next; /* 0x80: pantalla siguiente de la lista global */
} Menu;

/* Cabecera común de los datos de una pantalla (`Menu.data`; en m_eval y m_pmeval va tras una palabra propia): es lo
 * que reciben `Screen_Enter`, `Screen_Leave` y `Screen_Draw`. Detrás siguen los datos propios de cada pantalla. */
typedef struct ScreenData {
    struct SfxBank *sfx; /* 0x0: banco de sonidos de la pantalla (g_pSfxBank al crearla; lo usa PlaySfx) */
    struct Rsc *rsc; /* 0x4: el .rsc de la pantalla (lo carga Screen_Enter) */
    struct Menu *menu; /* 0x8: la pantalla */
    u8 padC[0x4];
    s32 inputDelay; /* 0x10: fotogramas que faltan para habilitar el mando */
} ScreenData;

/* Datos propios de algunas pantallas, detrás de la cabecera común. */
typedef struct GalleryData {
    ScreenData hdr;
    s32 set; /* 0x14: colección de la galería elegida (0 a 9; -1: ninguna disponible) */
    u8 exitPending; /* 0x18: 1 al salir con la orden 7 (CMD_EXIT): el fundido vuelve al título */
    u8 pad19[3];
} GalleryData;

typedef struct CalibData {
    ScreenData hdr; /* inputDelay: pausa para leer un aviso (punto rechazado, o calibrado acabado) */
    u8 advance; /* 0x14: 1 tras la última esquina: al acabar la pausa se vuelve al paso 0 y, con la palanca izquierda recién hecha, el cursor pasa a la derecha */
    u8 pad15[3];
    s32 leaveDelay; /* 0x18: fotogramas de espera antes de salir si el mando deja de ser analógico */
} CalibData;

typedef struct ConfigData {
    ScreenData hdr;
    s32 config; /* 0x14: disposición de botones que había al entrar; triángulo (CONFIG_KEEP) la restaura */
    s32 *pConfig; /* 0x18: dónde se guarda en GameOpts (la del jugador 1 o la del 2) */
} ConfigData;

/* Bloque de trabajo de la pantalla de estadísticas de la partida (m_eval, `EvalMenu_OnEnter`, 0x18BC): los 13
 * números pasados a texto y, por búfer de pantalla, un POLY_FT4 por cifra. */
typedef struct EvalWork {
    POLY_FT4 prim[2][13][6]; /* 0x0: [búfer][número][cifra]: Eval_BuildNumber, una por carácter del texto */
    u8 text[13][7]; /* 0x1860: cada número en decimal (Eval_FormatStats): disparos, aciertos, % de puntería,
                     * impactos recibidos, objetos alcanzados, bajas y las siete zonas de impacto */
} EvalWork;

/* Bloque de trabajo de la valoración tras la misión (m_pmeval, `PmEvalMenu_OnEnter`, 0x1C8C): lo mismo con 15
 * números (los del nivel recién jugado). */
typedef struct PmEvalWork {
    POLY_FT4 prim[2][15][6]; /* 0x0: [búfer][número][cifra] */
    u8 text[15][7]; /* 0x1C20: objetivos cumplidos, objetivos, disparos, aciertos, % de puntería, impactos
                     * recibidos, objetos alcanzados, bajas y las siete agrupaciones de zonas de impacto */
} PmEvalWork;

/* Datos de las dos pantallas de evaluación (m_eval y m_pmeval, 0x1C bytes): el bloque de trabajo y, detrás, la
 * cabecera común. */
typedef struct EvalData {
    EvalWork *work; /* 0x0: bloque de trabajo (lo reserva OnEnter y lo suelta OnLeave) */
    ScreenData hdr; /* 0x4 */
    u8 toTitle; /* 0x18: 1: al acabar el fundido se va al título en vez de seguir el enlace del elemento (orden 7,
                 * que OnInput no devuelve) */
} EvalData;

typedef struct PmEvalData {
    PmEvalWork *work; /* 0x0: bloque de trabajo (lo reserva OnEnter y lo suelta OnLeave) */
    ScreenData hdr; /* 0x4 */
    u8 toTitle; /* 0x18: como EvalData.toTitle */
} PmEvalData;

/* Datos de la pantalla de título (`TitleMenu_Create`, 0x1C bytes). */
typedef struct TitleData {
    ScreenData hdr;
    struct MenuItem *chosen; /* 0x14: elemento elegido (el primero al crear la pantalla; el actual al salir) */
} TitleData;

typedef struct PlayData {
    ScreenData hdr;
    struct MenuImage *frames[6]; /* 0x14: las seis imágenes de la animación del fondo (MenuImage) */
    s32 cur; /* 0x2C: cuál se ve */
    s32 timer; /* 0x30: fotogramas hasta pasar a la siguiente */
} PlayData;

/* Pantallas cuyo único dato propio es una bandera de salida (sonido, opciones, opciones multijugador, sala de guerra,
 * opciones de imagen, trucos, fin de misión y condecoraciones). */
typedef struct LeaveData {
    ScreenData hdr;
    u8 leaving; /* 0x14: 1 tras CMD_EXIT: al acabar el fundido se va al título (a la sala de guerra en condecoraciones)
                   en vez de seguir el enlace. En opciones multijugador y trucos OnInput no devuelve CMD_EXIT, y en
                   sonido, opciones de imagen y fin de misión nadie la pone a 1 */
} LeaveData;

typedef struct SlideData {
    ScreenData hdr;
    u8 pad14[0x4];
    u8 leaving; /* 0x18: 1: la orden ya está aceptada y no se repite */
} SlideData;

/* Descripción del archivo de partida que se va a escribir o leer (`g_CardFile`): la rellena `Save_MakeTitle` y la
 * usan `Card_SaveFile` y `Card_LoadFile`. */
typedef struct CardFile {
    char name[0x18]; /* 0x0: nombre del archivo en la tarjeta */
    void *data; /* 0x18: búfer de los datos: los que se escriben (Card_SaveFile lo cambia por cabecera + partida) o donde se leen (Card_LoadFile) */
    u32 size; /* 0x1C: tamaño de los datos (hasta 0x1E00 al entrar en Card_SaveFile, que lo pone a 0x2000 con la cabecera; Card_LoadFile, el del archivo entero) */
    s32 offset; /* 0x20: tiene que ser 0 */
    u8 title[0x20]; /* 0x24: título de la partida en ASCII */
    u8 titleSjis[0x40]; /* 0x44: el título pasado a SJIS, como va en la cabecera */
    void *iconClut; /* 0x84: CLUT del icono (0x20 bytes) para la cabecera */
    void *icon0; /* 0x88: primer fotograma del icono (0x80 bytes) */
    void *icon1; /* 0x8C: segundo fotograma del icono, si lo hay */
    void *icon2; /* 0x90: tercer fotograma del icono, si lo hay */
} CardFile;

/* Bloque de trabajo de las listas de guardar y cargar (0x4B6C bytes): los títulos se dibujan letra a letra. */
typedef struct ListWork {
    POLY_FT4 prim[2][15][16]; /* 0x0: una primitiva por letra: búfer, línea y letra */
    struct MenuImage *glyph[27]; /* 0x4B00: imagen (MenuImage) de cada letra */
} ListWork;

/* Datos de la pantalla de guardar partida (`SaveMenu_Create`, 0x15C) y de la de cargar (`LoadMenu_Create`, 0x150):
 * la cabecera `ScreenData` y lo propio de la lista de archivos de la tarjeta. */
typedef struct SaveData {
    ScreenData hdr;
    struct ListWork *work; /* 0x14: bloque de 0x4B6C: las primitivas de los títulos (2 búferes, 15 líneas de 16 letras) y, en +0x4B00, las 27 imágenes de las letras */
    u8 lineName[15][16]; /* 0x18: nombre de cada línea (10 letras del título de la partida, CardDir.title[i] + 4) */
    s32 lineNum[15]; /* 0x108: porcentaje que lleva el título de la partida de cada línea («MOH-%s (%d%%)»: dos cifras en CardDir.title[i] + 0x10; -1: ninguno) */
    s32 lineCount; /* 0x144: líneas de la lista: archivos de la tarjeta más las libres */
    s32 (*linePos)[2]; /* 0x148: posición (x, y) de cada línea, de la tabla del guion */
    void *iconClut; /* 0x14C: CLUT del icono de la partida (para la cabecera del archivo) */
    void *icon0; /* 0x150: píxeles del primer fotograma del icono */
    void *icon1; /* 0x154: píxeles del segundo fotograma del icono */
    void *icon2; /* 0x158: píxeles del tercer fotograma del icono */
} SaveData;

typedef struct LoadData {
    ScreenData hdr;
    struct ListWork *work; /* 0x14: bloque de trabajo: primitivas de los títulos e imágenes de las letras */
    u8 lineName[15][16]; /* 0x18: nombre de cada línea (10 letras del título de la partida, CardDir.title[i] + 4) */
    s32 lineNum[15]; /* 0x108: porcentaje que lleva el título de la partida de cada línea («MOH-%s (%d%%)»: dos cifras en CardDir.title[i] + 0x10; -1: ninguno) */
    s32 lineCount; /* 0x144: líneas de la lista: archivos de la tarjeta más las libres */
    s32 (*linePos)[2]; /* 0x148: posición (x, y) de cada línea, de la tabla del guion */
    u8 *fileBuf; /* 0x14C: archivo leído de la tarjeta (cabecera de 0x200 y, detrás, la partida), hasta copiarlo */
} LoadData;

/* Registros del guion de una pantalla (un `.sst` del .rsc global): la constructora `Menu_Parse` lo
 * recorre con `p`; el primer `s32` es el tipo y de él sale el tamaño (`p += sizeof`). Cada uno crea o rellena un nodo:
 *   1   Menu: pantalla nueva (nombre).
 *   2   MenuItem: elemento de la pantalla en curso (nombre, nombre de la pantalla a la que lleva y estilo).
 *   3   MenuImage del elemento en curso: textura entera. `fixed` = es su rótulo; si no, una opción más.
 *   6   MenuImage recortada: como el 3, con un rectángulo de la textura.
 *   4   MenuBox: caja del elemento en curso.
 *   5   solo la etiqueta (4 bytes): abre el elemento suelto `Menu.backdrop`; lo que sigue va a él.
 *   0xC solo la etiqueta: abre el elemento suelto `Menu.overlay`.
 *   7   MenuMovie: vídeo del elemento en curso.
 *   8   MenuModel: modelo 3D del elemento en curso.
 *   9   MenuTbl: tabla de `n` palabras de la pantalla (`p += n * 4 + 0xC`).
 *   0xA MenuActor: actor de la pantalla, con su pista vacía.
 *   0xB ActorKey: una clave más para la pista del último actor. */
#define REC_MENU      0x1
#define REC_ITEM      0x2
#define REC_IMAGE     0x3
#define REC_BOX       0x4
#define REC_BACKDROP  0x5
#define REC_SUB_IMAGE 0x6
#define REC_MOVIE     0x7
#define REC_MODEL     0x8
#define REC_TABLE     0x9
#define REC_ACTOR     0xA
#define REC_KEY       0xB
#define REC_OVERLAY   0xC

typedef struct MenuRecMenu {
    s32 type; /* 0x0: REC_* */
    char name[0x1C]; /* 0x4: nombre */
} MenuRecMenu;

typedef struct MenuRecItem {
    s32 type; /* 0x0: REC_* */
    char name[0x1C]; /* 0x4: nombre */
    char linkName[0x1C]; /* 0x20: pantalla a la que lleva */
    s32 style; /* 0x3C: estilo de dibujo del elemento */
} MenuRecItem;

typedef struct MenuRecImage {
    s32 type; /* 0x0: REC_* */
    char name[0x1C]; /* 0x4: nombre */
    u8 fixed; /* 0x20: 1: es el rótulo del elemento */
    u8 pad21[0x3];
    s32 x; /* 0x24: posición */
    s32 y; /* 0x28: posición */
    s32 w; /* 0x2C: tamaño */
    s32 h; /* 0x30: tamaño */
    u8 rotated; /* 0x34: UV giradas */
    u8 sized; /* 0x35: usa w y h */
    u8 altRsc; /* 0x36: textura en el segundo .rsc */
    u8 pad37[0x1];
    s32 depth; /* 0x38: posición en la tabla de ordenación */
    CVECTOR from; /* 0x3C: los dos extremos del vaivén de color */
    CVECTOR to; /* 0x40 */
    s32 pulsePeriod; /* 0x44: pasos del vaivén de color */
} MenuRecImage;

typedef struct MenuRecBox {
    s32 type; /* 0x0: REC_* */
    char name[0x1C]; /* 0x4: nombre */
    u8 fixed; /* 0x20: 1: es la caja fija del elemento */
    u8 pad21[0x3];
    s32 unused24; /* 0x24: de 0x24 a 0x41, Menu_Parse los copia a MenuBox.unused20…unused3D (que nadie lee); ningún
                        .sst del disco trae registros de caja */
    s32 unused28; /* 0x28 */
    s32 unused2C; /* 0x2C */
    s32 unused30; /* 0x30 */
    s32 unused34; /* 0x34 */
    s32 unused38; /* 0x38 */
    s32 unused3C; /* 0x3C */
    u8 unused40; /* 0x40 */
    u8 unused41; /* 0x41 */
    u8 pad42[0x2];
    s32 depth; /* 0x44: MenuBox.depth */
    CVECTOR color; /* 0x48: color de la caja (los tres de MenuBox.pulse) */
} MenuRecBox;

typedef struct MenuRecSubImage {
    s32 type; /* 0x0: REC_* */
    char name[0x1C]; /* 0x4: nombre */
    u8 fixed; /* 0x20: 1: es el rótulo del elemento */
    u8 pad21[0x3];
    s32 x; /* 0x24: posición */
    s32 y; /* 0x28: posición */
    s32 w; /* 0x2C: tamaño */
    s32 h; /* 0x30: tamaño */
    s32 subX; /* 0x34: MenuImage.subX */
    s32 subY; /* 0x38: MenuImage.subY */
    s32 subW; /* 0x3C: MenuImage.subW */
    s32 subH; /* 0x40: MenuImage.subH */
    u8 sized; /* 0x44: MenuImage.sized */
    u8 altRsc; /* 0x45: textura en el segundo .rsc */
    u8 pad46[0x2];
    s32 depth; /* 0x48: posición en la tabla de ordenación */
    CVECTOR color; /* 0x4C: color de la imagen (los tres de MenuImage.pulse) */
} MenuRecSubImage;

typedef struct MenuRecMovie {
    s32 type; /* 0x0: REC_* */
    char name[0x1C]; /* 0x4: nombre */
    s32 lastFrame; /* 0x20: MenuMovie.lastFrame */
    s32 doubleSpeed; /* 0x24: MenuMovie.doubleSpeed */
} MenuRecMovie;

typedef struct MenuRecModel {
    s32 type; /* 0x0 */
    u8 fixed; /* 0x4: 1: es el modelo fijo del elemento */
    u8 altRsc; /* 0x5: modelo en el segundo .rsc */
    u8 texAltRsc; /* 0x6: texturas en el segundo .rsc */
    char name[0x1C]; /* 0x7: nombre del recurso del modelo */
    u8 texName[0x1C]; /* 0x23: lista de texturas */
    u8 pad3F[0x1];
    s32 flags; /* 0x40: tipo y banderas del modelo */
    s32 screenX; /* 0x44: MenuModel.screenX */
    s32 screenY; /* 0x48: MenuModel.screenY */
    Vec3 pos; /* 0x4C: MenuModel.pos */
    Vec3 rot; /* 0x58: MenuModel.rot */
    ModelLook look[2]; /* 0x64: MenuModel.look */
    s32 variant; /* 0xBC: MenuModel.variant */
    s32 unusedC0; /* 0xC0: Menu_Parse lo copia a MenuModel.unusedCC (que nadie lee); igual unusedCC…unusedEC. En los
                         dos registros de modelo del disco (mtitle1/2.sst): -1, y 0, -1, -1, ceros y 1 */
    u8 semi; /* 0xC4: MenuModel.semi */
    u8 padC5[0x3];
    s32 otBias; /* 0xC8: MenuModel.otBias */
    s32 unusedCC; /* 0xCC */
    s32 unusedD0; /* 0xD0 */
    s32 unusedD4; /* 0xD4 */
    s32 unusedD8[3]; /* 0xD8 */
    u16 unusedE4[3]; /* 0xE4 */
    s32 unusedEC; /* 0xEC */
    Vec3 scale; /* 0xF0: escala; pasa a MenuModel.scale */
    u8 tex2Name[0x1C]; /* 0xFC: segunda lista de texturas */
} MenuRecModel;

typedef struct MenuRecActor {
    s32 type; /* 0x0: REC_* */
    char name[0x1C]; /* 0x4: nombre del recurso del modelo */
    u8 texName[0x1C]; /* 0x20: lista de texturas */
    u8 tex2Name[0x1C]; /* 0x3C: segunda lista de texturas */
    s32 flags; /* 0x58: tipo y banderas del modelo */
    u8 altRsc; /* 0x5C: recursos en el segundo .rsc */
    u8 hasShadow; /* 0x5D: lleva copia de sombra */
    u8 pad5E[0x2];
    VECTOR shadowScale; /* 0x60: MenuActor.shadowScale */
    s32 otBias; /* 0x70: MenuActor.otBias */
} MenuRecActor;

typedef struct MenuRecKey {
    s32 type; /* 0x0 */
    s32 steps; /* 0x4: pasos hasta la clave siguiente */
    s32 anim; /* 0x8: animación del modelo (ActorKey.anim) */
    s32 blend; /* 0xC: mezcla de vértices */
    PoseFx pose; /* 0x10: pose de la clave */
    s32 sfxId; /* 0x11C: sonido de la clave */
    s32 sfxArg; /* 0x120: argumento del sonido */
} MenuRecKey;

typedef struct MenuRecTable {
    s32 type; /* 0x0 */
    s32 count; /* 0x4: nº de palabras */
    u8 *data; /* 0x8: puntero a las palabras (lo rellena Menu_Parse) */
} MenuRecTable;

/* Estado de la memory card (game_800768D0.c): el bloque de `.data` de `g_CardState` a 0x8008F8BF
 * (`_mc_savedCallback` ya es otra global). Los cuatro primeros campos son `volatile`: los cambia la tarea de VSync. */
typedef struct CardState {
    volatile s32 cmd; /* 0x0: orden en curso (0: ninguna) */
    volatile s32 result; /* 0x4: resultado de la orden en curso */
    volatile s32 done; /* 0x8: 1: hay un resultado sin recoger */
    volatile u32 changed; /* 0xC: un bit por puerto: lo ponen _card_accept_back (tarjeta nueva aceptada), MemCardGetDirentry y MemCardCreateFile; sin él, _card_exist_back da por nueva la tarjeta presente (evento 4) */
    s32 chan; /* 0x10: puerto de la orden */
    s32 fd; /* 0x14: descriptor del archivo abierto (-1: ninguno) */
    s32 offset; /* 0x18: posición del archivo donde lee o escribe la orden (lseek) */
    s32 len; /* 0x1C: bytes de la orden de lectura o escritura */
    s32 buf; /* 0x20: búfer de la orden de lectura o escritura */
    char path[0x20]; /* 0x24: ruta (buXY:nombre) de MemCardReadFile y MemCardWriteFile */
    void (*callback)(); /* 0x44: callback de fin de orden (MemCardCallback) */
    s32 absent[2]; /* 0x48: por puerto, 1 si la última comprobación no encontró la tarjeta (o era nueva) */
    volatile s32 idle[2]; /* 0x50: por puerto, VSync desde la última comprobación */
} CardState;

/* El par (evento, resultado) que deja la interrupción de la tarjeta para `MemCardSync`. */
typedef struct CardEvt {
    volatile s32 cmd; /* 0x0: orden que terminó */
    volatile s32 result; /* 0x4: su resultado */
} CardEvt;

/* Rectángulo de libgpu (PSY-Q). */
typedef struct {
    s16 x, y, w, h;
} RECT;

/* Entorno de pantalla de libgpu (PSY-Q). */
typedef struct {
    RECT disp;
    RECT screen;
    u8 isinter;
    u8 isrgb24;
    u8 pad[2];
} DISPENV;

/* Entorno de dibujo de libgpu (PSY-Q). */
typedef struct {
    RECT clip;
    s16 ofs[2];
    RECT tw;
    u16 tpage;
    u8 dtd;
    u8 dfe;
    u8 isbg; /* 0x18: 1: se borra con r0, g0, b0 al empezar a dibujar */
    u8 r0, g0, b0;
    u32 dr_env[16];
} DRAWENV;

/* Cabecera de un sector de vídeo del CD (la StHEADER de libcd, PSY-Q), que entrega StGetNext. */
typedef struct StHEADER {
    u16 id; /* 0x0 */
    u16 type; /* 0x2 */
    u16 secCount; /* 0x4: nº de este sector dentro del fotograma */
    u16 nSectors; /* 0x6: sectores del fotograma */
    u32 frameCount; /* 0x8: nº del fotograma */
    u32 frameSize; /* 0xC: tamaño del fotograma comprimido */
    u16 width; /* 0x10: tamaño del fotograma */
    u16 height; /* 0x12 */
    u32 dummy1; /* 0x14 */
    u32 dummy2; /* 0x18 */
    u32 loc; /* 0x1C */
} StHEADER;

/* Parámetros de reproducción de un vídeo (0x28 bytes): los que `Menu_SetMovieParams` copia a `MenuMovie +0x24`,
 * `Menu_DrawBackdrop` a `g_MovieParams` (su propio dato, fuera de `g_Fade`) y `Movie_Init` lee de ahí. */
typedef struct MovieParams {
    s16 rgb24; /* 0x0: 1 = vídeo de 24 bits */
    s16 clear; /* 0x2: distinto de 0: Movie_Init borra los dos búferes de pantalla antes de empezar (nadie lo pone en SHELL; con rgb24 también se borran) */
    s16 screenW; /* 0x4: ancho de la pantalla */
    s16 x; /* 0x6: dónde se dibuja */
    s16 y; /* 0x8 */
    s16 frameW; /* 0xA: tamaño del fotograma */
    u16 frameH; /* 0xC */
    s16 padE;
    s32 lastFrame; /* 0x10: último fotograma que se reproduce */
    s32 vlcSize; /* 0x14: tamaño de los búferes de VLC (0: el de por defecto) */
    u16 volume; /* 0x18: volumen del audio */
    s16 pad1A;
    s32 (*pollCb)(void); /* 0x1C: función que se llama en cada fotograma; si devuelve 2, el vídeo se corta */
    u8 keep; /* 0x20: 1: el último fotograma se copia a los dos búferes de pantalla */
    u8 pad21;
    s16 keepX; /* 0x22: adónde se copia */
    s16 keepY; /* 0x24 */
} MovieParams;

/* Estado del reproductor de vídeo. `Movie_Init` lo rellena con los parámetros de `g_MovieParams` (su propio dato).
 * El vídeo se decodifica por franjas verticales de 16 píxeles (`Movie_OnDecoded`) sobre el búfer
 * de pantalla que no se ve. Los índices 0x34…0x38 los toca el callback de MDEC: sus lecturas son `volatile`. */
typedef struct MovieState {
    volatile u16 rgb24; /* 0x0: 1 = vídeo de 24 bits (3 bytes por píxel); 0 = de 16 */
    volatile u16 screenW; /* 0x2: ancho de la pantalla */
    volatile u16 x; /* 0x4: dónde se dibuja */
    volatile u16 y; /* 0x6 */
    volatile u16 frameW; /* 0x8: tamaño del fotograma, que debe coincidir con el de la cabecera de cada sector */
    volatile u16 frameH; /* 0xA */
    u32 lastFrame; /* 0xC: nº del último fotograma que se reproduce */
    volatile u16 volume; /* 0x10: volumen del audio del CD */
    s16 pad12;
    volatile u32 frameCount; /* 0x14: fotogramas leídos */
    RECT dest[2]; /* 0x18: rectángulo del vídeo en cada uno de los dos búferes de pantalla */
    RECT slice; /* 0x28: franja que se sube ahora a VRAM */
    volatile u16 done; /* 0x30: 1 = se acabó (último fotograma o cabecera que no cuadra) */
    volatile u16 frameReady; /* 0x32: 1 = el fotograma está entero en VRAM */
    volatile u16 dispIdx; /* 0x34: búfer de pantalla en que se dibuja */
    volatile u16 vlcIdx; /* 0x36: cuál de los dos búferes de VLC se está decodificando */
    volatile u16 imgIdx; /* 0x38: cuál de los dos búferes de franja recibe la salida de MDEC */
    s16 pad3A;
    void *vlcBuf[2]; /* 0x3C: búferes del fotograma tras el VLC */
    void *imgBuf[2]; /* 0x44: búferes de una franja decodificada */
    DISPENV disp[2]; /* 0x4C: entorno de pantalla de cada búfer */
} MovieState;

/* Archivo del CD que devuelve CdSearchFile (la CdlFILE de libcd, PSY-Q; `pos` es una CdlLOC de 4 bytes). */
typedef struct CdlFILE {
    s32 pos; /* 0x0: minuto, segundo, sector y pista */
    s32 size; /* 0x4: tamaño en bytes */
    char name[16]; /* 0x8 */
} CdlFILE;

/* Cabecera de un VAB (la VabHdr de libsnd, PSY-Q). Detrás van los programas (16 bytes cada uno, 128), los tonos
 * (0x200 bytes por programa) y, en los últimos 0x200 bytes, el tamaño de cada onda en unidades de 8 bytes. */
typedef struct VabHdr {
    s32 form; /* 0x0: 'VABp' */
    s32 ver; /* 0x4 */
    s32 id; /* 0x8 */
    u32 fsize; /* 0xC */
    u16 reserved0; /* 0x10 */
    u16 ps; /* 0x12: nº de programas */
    u16 ts; /* 0x14: nº de tonos */
    s16 vs; /* 0x16: nº de ondas (los sonidos del banco) */
    u8 mvol, pan, attr1, attr2; /* 0x18 */
    u32 reserved1; /* 0x1C */
} VabHdr;

/* Las 16 ranuras de VAB (`g_VabSlots`, 0x124 bytes), una por banco de sonidos abierto: `Vab_Load` reserva la copia
 * de la cabecera y `Vab_Open` la rellena y sube las ondas a la SPU; `Sfx_KeyOn` saca de aquí la dirección de cada onda. */
typedef struct VabSlots {
    s32 vbaddr[16]; /* 0x0: dirección de las ondas del VAB en la memoria de la SPU */
    u16 *vagSizes[16]; /* 0x40: tamaño de cada onda en unidades de 8 bytes (los últimos 0x200 bytes de la cabecera) */
    u8 *hdr[16]; /* 0x80: copia de la cabecera del VAB */
    s32 loaded[16]; /* 0xC0: 1: la ranura tiene un VAB abierto */
    s16 vab[16]; /* 0x100: identificador que devolvió SsVabOpenHead */
    u8 pad120[0x4]; /* 0x120: Snd_Init lo borra con el resto (memset); nadie más lo usa */
} VabSlots;

/* Tono de un VAB (la VagAtr de libsnd, 0x20 bytes), desde su nota central (+4). Van tras la cabecera (0x20) y los 128
 * programas (0x800), 16 por programa. */
typedef struct VabTone {
    u8 center; /* 0x0: nota central */
    u8 pad1[0x11];
    u8 vagLo; /* 0x12: número de muestra (desde 1), byte bajo */
    u8 vagHi; /* 0x13 */
    u8 pad14[0xC];
} VabTone;

/* Bits de SpuVoiceAttr.mask: qué atributos se aplican (libspu). */
#define SPU_VOICE_VOLL (1 << 0)
#define SPU_VOICE_VOLR (1 << 1)
#define SPU_VOICE_PITCH (1 << 4)
#define SPU_VOICE_WDSA (1 << 7)
#define SPU_VOICE_ADSR_AMODE (1 << 8)
#define SPU_VOICE_ADSR_SMODE (1 << 9)
#define SPU_VOICE_ADSR_RMODE (1 << 10)
#define SPU_VOICE_ADSR_AR (1 << 11)
#define SPU_VOICE_ADSR_DR (1 << 12)
#define SPU_VOICE_ADSR_SR (1 << 13)
#define SPU_VOICE_ADSR_RR (1 << 14)
#define SPU_VOICE_ADSR_SL (1 << 15)
/* Modos de las fases de la envolvente (SpuVoiceAttr.a_mode, s_mode, r_mode). */
#define SPU_VOICE_LINEARIncN 1
#define SPU_VOICE_LINEARDecN 3
#define SPU_VOICE_EXPIncN 5

/* Atributos de una voz (la SpuVoiceAttr de libspu, PSY-Q). */
typedef struct SpuVoiceAttr {
    u32 voice;
    u32 mask;
    s16 vl, vr;
    s16 ml, mr;
    s16 xl, xr;
    u16 pitch;
    u16 note;
    u16 snote;
    s16 envx;
    u32 addr;
    u32 loop;
    s32 a_mode;
    s32 s_mode;
    s32 r_mode;
    u16 ar, dr, sr, rr, sl;
    u16 adsr1, adsr2;
} SpuVoiceAttr;

/* Estado del sonido de SHELL (lo inicializa `shell_entry`; `Snd_ApplyOptions` lo ajusta a las opciones). Los dos
 * modos arrancan en 0x6E, que no es ninguno de los casos de sus `switch`: en SHELL el volumen queda tal cual. Varios
 * campos tienen además símbolo propio (`g_SfxMode`, `g_SndStereo`, `g_SndMute`). */
typedef struct SndState {
    u8 cdMode; /* 0x0: Snd_SetCdVolume: 0 calla el CD, 1 le resta 0x10, 3 le suma 0x10 */
    u8 sfxMode; /* 0x1: Sfx_KeyOn: 0 calla la voz, 1 mitad de volumen, 3 el doble */
    u8 stereoInit; /* 0x2: Snd_Init: distinto de 0 = estéreo, 0 = mono (Shell_Init lo pone a 1) */
    u8 pad3;
    s16 unused4; /* 0x4: Shell_Init lo pone a 0x20, como sfxVol; nadie lo lee */
    s16 sfxVol; /* 0x6: volumen de las voces (GameOpts.sfxVolume * 21) */
    u8 stereo; /* 0x8: 1: estéreo (SsSetStereo), 0: mono */
    u8 mute; /* 0x9: 1: sin sonido (SsSetMute) */
    u8 masterVol; /* 0xA: volumen general (SsSetMVol) */
    u8 padB;
} SndState;

/* Banco de sonidos abierto (`Sfx_OpenBank`): la cabecera y, detrás, una palabra por sonido. Las pantallas guardan
 * un puntero a él al principio de sus datos y tocan sus sonidos con las copias en línea de `PlaySfx`. */
typedef struct SfxBank {
    s16 slot; /* 0x0: ranura de VAB (0 a 15) */
    u16 count; /* 0x2: nº de sonidos del banco */
    s32 pitchScale; /* 0x4: escala del tono, 16.16 (0x10000 = el del banco) */
    s32 pitchRandom; /* 0x8: variación aleatoria del tono (0 ninguna) */
    s32 *voices; /* 0xC: por sonido, la voz de la SPU con que se tocó la última vez */
    u8 volL; /* 0x10: volumen izquierdo */
    u8 volR; /* 0x11: volumen derecho */
    u8 pad[2];
} SfxBank;

/* Archivo de recursos `.rsc` (`Rsc_Load`): una cabecera con el nº de entradas y, detrás, el índice (`RscEntry`, 0x50
 * bytes cada una) y los datos. `Rsc_Find` busca por nombre y devuelve `base + offset`; el tamaño de una entrada se
 * lee con `((RscEntry *) (i * 0x50 + rsc->entries))->size`, que es la forma en que el original calcula la dirección. */
typedef struct RscEntry {
    char name[0x44]; /* 0x0: nombre del recurso */
    s32 size; /* 0x44: tamaño de los datos */
    s32 offset; /* 0x48: dónde empiezan, desde el principio del archivo */
    u8 pad4C[0x4];
} RscEntry;

typedef struct Rsc {
    u8 pad0[0x40];
    s32 count; /* 0x40: nº de entradas */
    struct RscEntry *entries; /* 0x44: el índice (lo pone Rsc_Load: base + 0x48) */
} Rsc;

/* Texturas: una `TexList` por recurso, con una `Tex` por cada TIM encadenada (`TexList_Create`). La `Tex` empieza
 * con la cabecera que rellena `GsGetTimInfo` (GsIMAGE) y sigue con lo que `Tex_Upload` calcula al subirla a VRAM. */
typedef struct Tex {
    u32 pmode; /* 0x0: modo de color de la TIM */
    s16 px; /* 0x4: posición de la imagen en VRAM */
    s16 py; /* 0x6: posición de la imagen en VRAM */
    u16 pixW; /* 0x8: ancho de la imagen en VRAM, en palabras de 16 bits (cabecera de la TIM) */
    u16 pixH; /* 0xA: alto de la imagen */
    u8 *pixels; /* 0xC: datos de la imagen dentro del recurso */
    s16 cx; /* 0x10: posición de la CLUT en VRAM */
    s16 cy; /* 0x12: posición de la CLUT en VRAM */
    u16 cw; /* 0x14: tamaño de la CLUT */
    u16 ch; /* 0x16: tamaño de la CLUT */
    u16 *clutData; /* 0x18: datos de la CLUT dentro del recurso */
    u8 hasClut; /* 0x1C: 1: imagen de 4 u 8 bits, con CLUT */
    u8 pad1D[0x3];
    s32 w; /* 0x20: ancho en píxeles según el modo de color */
    s32 h; /* 0x24: alto en píxeles */
    s32 mode; /* 0x28: bits de color (pmode & 7) */
    s32 abr; /* 0x2C: modo de semitransparencia (8: ninguno) */
    u16 clut; /* 0x30: id de CLUT para la primitiva */
    u16 tpage; /* 0x32: página de textura para la primitiva */
    u8 uv[8]; /* 0x34: las cuatro esquinas (u, v) de la textura dentro de su página */
    struct Tex *prev; /* 0x3C: textura anterior */
    struct Tex *next; /* 0x40: textura siguiente */
    struct TexList *list; /* 0x44: lista dueña */
} Tex;

typedef struct TexList {
    struct Tex *first; /* 0x0: primera textura */
    struct Tex *last; /* 0x4: última textura */
    s32 count; /* 0x8: nº de texturas */
} TexList;

/* Cabecera del archivo de un modelo (lo que recibe `Model_Load`): los cinco punteros los rellena la carga. */
typedef struct ModelHdr {
    s32 vertCount; /* 0x0: nº de vértices del modelo (8 bytes cada uno); cada fotograma trae otros tantos */
    s32 normCount; /* 0x4: nº de entradas de la tabla de normales (8 bytes cada una) */
    s32 faceCount; /* 0x8: nº de caras (0x24 bytes cada una) */
    u8 padC[0x4];
    s32 animCount; /* 0x10: nº de animaciones */
    s32 *animFrameCounts; /* 0x14: tabla con el nº de fotogramas de cada animación */
    SVECTOR *verts; /* 0x18: vértices */
    SVECTOR *norms; /* 0x1C: tabla de normales (Model.srcNorms): las caras con luz las indexan por sus índices de normal;
                       con mapa de entorno Model_Load además promedia las de las caras de cada vértice */
    struct ModelFileFace *faces; /* 0x20: caras (ModelFileFace) */
    SVECTOR *animVerts; /* 0x24: vértices de los fotogramas de las animaciones (vertCount por fotograma) */
} ModelHdr;

/* Una animación del modelo (`Model_AddAnim`) y cada uno de sus fotogramas (`ModelAnim_AddFrame`). La animación es
 * por vértices: cada fotograma es un juego completo de posiciones (`Model.vertCount`), y `Model_Draw` dibuja el
 * fotograma actual de la animación actual y pasa al siguiente (AB7; en AB4 estaban nombradas un nivel por debajo). */
typedef struct ModelAnim {
    struct ModelAnim *prev; /* 0x0: animación anterior */
    struct ModelAnim *next; /* 0x4: animación siguiente */
    s32 index; /* 0x8: índice de la animación */
    struct ModelFrame *firstFrame; /* 0xC: primer fotograma */
    struct ModelFrame *lastFrame; /* 0x10: último fotograma */
    struct ModelFrame *curFrame; /* 0x14: fotograma actual (el primero al crear; Model_Draw avanza uno por dibujo y vuelve al primero) */
    s32 frameCount; /* 0x18: nº de fotogramas */
    struct Model *model; /* 0x1C: modelo dueño */
} ModelAnim;

typedef struct ModelFrame {
    struct ModelFrame *prev; /* 0x0: fotograma anterior */
    struct ModelFrame *next; /* 0x4: fotograma siguiente */
    s32 index; /* 0x8: índice del fotograma en su animación */
    SVECTOR *verts; /* 0xC: sus vértices (Model.vertCount, de 8 bytes), dentro de los datos del modelo */
    struct ModelAnim *anim; /* 0x10: animación dueña */
} ModelFrame;

/* La vista de los modelos de los menús (`g_ViewState`): la pone View_Set y Pose_SetMatrix monta con ella la matriz de
 * cada modelo. Mismo reparto que el principio de ModelXform: matriz, traslación, posición y ángulos. */
typedef struct ViewState {
    MATRIX mat; /* 0x0: matriz de giro de la vista (RotMatrix de `rot`), con la fila 1 corregida por la relación de aspecto; al final de Pose_SetMatrix, vista × modelo con `trans`, la que se carga en el GTE */
    VECTOR trans; /* 0x20: traslación del modelo ya en el espacio de la vista (la que Pose_SetMatrix carga en el GTE) */
    VECTOR pos; /* 0x30: posición de la vista (primer bloque de View_Set) */
    SVECTOR rot; /* 0x40: ángulos de la vista (segundo bloque de View_Set) */
    s16 rowSum[3]; /* 0x48: suma de cada fila de `mat` antes de la corrección de aspecto (nadie la lee) */
    u8 pad4E[0x56];
} ViewState;

/* Transformación y luz de un modelo: el bloque de 0xA0 bytes de `Model +0x248` (`Model_Load` lo copia entero del
 * que monta `MenuModel_GetPose`). */
typedef struct ModelXform {
    MATRIX mat; /* 0x0: giro y escala del modelo (Pose_SetMatrix: RotMatrix de `rot` y, con `scaled`, ScaleMatrix); la vista y la traslación se combinan en g_ViewState.mat, no aquí */
    u8 pad20[0x10];
    VECTOR pos; /* 0x30: posición (se suma a la traslación en Pose_SetMatrix) */
    SVECTOR rot; /* 0x40: giro: los tres ángulos que Pose_SetMatrix pasa a RotMatrix */
    u8 scaled; /* 0x48: 1: se aplica `scale` */
    u8 pad49[0x3];
    VECTOR scale; /* 0x4C: escala por eje (0x1000 = 1) */
    MATRIX light; /* 0x5C: matriz de luz: una fila por luz, su dirección cambiada de signo */
    MATRIX color; /* 0x7C: matriz de color: una columna por luz (filas R, G y B) */
    CVECTOR back; /* 0x9C: color de fondo de la luz */
} ModelXform;

/* Primitivas del SDK que `include/gpu.h` no trae. */
typedef struct POLY_F3 {
    u32 tag;
    u8 r0, g0, b0, code;
    s16 x0, y0;
    s16 x1, y1;
    s16 x2, y2;
} POLY_F3;

typedef struct POLY_FT3 {
    u32 tag;
    u8 r0, g0, b0, code;
    s16 x0, y0;
    u8 u0, v0;
    u16 clut;
    s16 x1, y1;
    u8 u1, v1;
    u16 tpage;
    s16 x2, y2;
    u8 u2, v2;
    u16 pad1;
} POLY_FT3;

/* Caras de un modelo ya cargado (Model_Load): cada una lleva su primitiva por duplicado, una por búfer de
 * pantalla, y detrás los seis índices que trae el archivo (tres de vértice y tres de normal). */
typedef struct FaceF3 {
    POLY_F3 prim[2]; /* 0x0 */
    s16 vert[3]; /* 0x28: índices de vértice en el fotograma */
    s16 norm[3]; /* 0x2E: índices de normal */
} FaceF3; /* tipo 0, Model.flatFaces */

typedef struct FaceG3 {
    POLY_G3 prim[2]; /* 0x0 */
    s16 vert[3]; /* 0x38 */
    s16 norm[3]; /* 0x3E */
} FaceG3; /* tipo 1, Model.gouraudFaces */

typedef struct FaceFT3 {
    POLY_FT3 prim[2]; /* 0x0 */
    s16 vert[3]; /* 0x40 */
    s16 norm[3]; /* 0x46 */
    s16 env[3]; /* 0x4C: tipos 5 y 6: por vértice, su entrada en Model.norms y Model.envUV (la normal media del vértice) */
    u8 pad52[0x2];
} FaceFT3; /* tipos 2, 5 y 6, Model.texFaces y Model.envPrims */

typedef struct FaceGT3 {
    DR_TWIN twin[2]; /* 0x0: tipo 4: ventana de textura del modelo (Model.texWin), que la GPU recibe justo antes de la
                      * cara para que la UV desplazada dé la vuelta dentro de la textura; por búfer */
    DR_TWIN twinReset[2]; /* 0x18: tipo 4: ventana a cero, que la GPU recibe justo después de la cara; por búfer */
    POLY_GT3 prim[2]; /* 0x30 */
    s16 vert[3]; /* 0x80 */
    s16 norm[3]; /* 0x86 */
} FaceGT3; /* tipo 3, Model.gtFaces */

typedef struct FaceGT4 {
    FaceGT3 f; /* 0x0 */
    u8 u[3]; /* 0x8C: coordenada U de cada vértice, a la que Model_Draw suma el desplazamiento */
    u8 v[3]; /* 0x8F: coordenada V de cada vértice */
    u8 pad92[0x2];
} FaceGT4; /* tipo 4 (textura que se desplaza), Model.gt4Faces */

/* Una cara tal como viene en el archivo del modelo (`ModelHdr.faces`, 0x24 bytes): `Model_Load` la copia a la cara
 * del tipo de malla (FaceF3…FaceGT4). */
typedef struct ModelFileFace {
    u8 pad0[0x2];
    s16 vert[3]; /* 0x2: índices de vértice */
    s16 norm[3]; /* 0x8: índices de normal */
    u8 uv[3][2]; /* 0xE: (u, v) de cada vértice (caras con textura) */
    CVECTOR col[3]; /* 0x14: color de cada vértice (las caras lisas usan el primero) */
    u16 tpage; /* 0x20: página de textura (caras con textura) */
    u16 clut; /* 0x22: CLUT (caras con textura) */
} ModelFileFace;

/* Una pose de luz: lo que Model_StepLightBlend mezcla en el tiempo (Model_Draw la llama, pero nadie prepara la mezcla). */
typedef struct LightPose {
    MATRIX light; /* 0x0: matriz de luz (ModelXform +0x5C) */
    MATRIX color; /* 0x20: matriz de color (ModelXform +0x7C) */
    u8 back[4]; /* 0x40: color de fondo de la luz */
    u8 col[4]; /* 0x44: color del modelo */
} LightPose;

/* La misma pose en coma fija (Lights_ToFixed / Lights_FromFixed): un VECTOR por fila de matriz y por color. */
typedef struct LightFixed {
    VECTOR light[3]; /* 0x0 */
    VECTOR color[3]; /* 0x30 */
    VECTOR back; /* 0x60 */
    VECTOR col; /* 0x70 */
} LightFixed;

/* Mezcla temporizada entre dos poses de luz (LightBlend_Setup calcula los incrementos, Model_StepLightBlend avanza). */
typedef struct LightBlend {
    u8 on; /* 0x0: 0: sin mezcla */
    u8 pad1[0x3];
    s32 mode; /* 0x4: 0: parada; 2: al llegar al final vuelve hacia la otra pose (vaivén) */
    LightPose a; /* 0x8: pose de un extremo */
    LightPose b; /* 0x50: pose del otro extremo */
    s32 steps; /* 0x98: pasos de un extremo a otro */
    LightPose cur; /* 0x9C: pose actual, la que se copia a ModelXform y al color del modelo */
    LightFixed fix; /* 0xE4: pose actual en coma fija */
    LightFixed delta; /* 0x164: incremento por paso */
    s32 step; /* 0x1E4: paso actual (0: toca calcular los incrementos) */
    u8 flip; /* 0x1E8: sentido del próximo tramo (se invierte al empezarlo): 0, el siguiente va de `a` a `b`; 1, vuelve */
    u8 pad1E9[0x3];
} LightBlend;

/* El modelo animado: lo crea `Model_Load` (`Mem_AllocZero(0x500)`, tamaño único) y lo devuelve por
 * `Model_Create`; `Menu_LoadActors` lo guarda en `MenuActor.model/shadow` y de ahí pasa a `ActorTrack.model`. */
typedef struct Model {
    struct ModelAnim *firstAnim; /* 0x0: primera animación (ModelAnim) */
    struct ModelAnim *lastAnim; /* 0x4: última animación */
    struct ModelAnim *curAnim; /* 0x8: animación actual */
    s32 animCount; /* 0xC: nº de animaciones (ModelAnim de la lista: Model_AddAnim lo sube y ModelAnim_Free lo baja) */
    s8 looped; /* 0x10: 1: la animación acaba de dar la vuelta (Model_Draw lo pone a 0 en cada dibujo y al cambiar de animación) */
    u8 sharedData; /* 0x11: sexto argumento de Model_Load: 1 = los vértices animados y la tabla de normales del archivo (`srcNorms`) son los del recurso y Model_Free no los libera (todos pasan 1, por Model_Create) */
    u8 pad12[0x2];
    s32 type; /* 0x14: tipo de malla (MODEL_*, 0 a 6: 5 y 6 con mapa de entorno) */
    CVECTOR col; /* 0x18: color del modelo (el argumento `col` de Model_Load o gris 0x80) */
    u8 gouraud; /* 0x1C: 1: tipos 1 y 3 (sombreado por vértice) */
    u8 pad1D[0x3];
    s32 unused20; /* 0x20: Model_Load pone 5 y nadie lo lee */
    struct FaceF3 *flatFaces; /* 0x24: caras de la malla de tipo 0: dos POLY_F3 (una por búfer) y los índices de vértice y de normal; 0x34 bytes cada una */
    s32 flatCount; /* 0x28: nº de caras de tipo 0 */
    struct FaceG3 *gouraudFaces; /* 0x2C: caras de tipo 1: dos POLY_G3 y los índices; 0x44 bytes */
    s32 gouraudCount; /* 0x30: nº de caras de tipo 1 */
    struct FaceFT3 *texFaces; /* 0x34: caras de los tipos 2, 5 y 6: dos POLY_FT3, índices de vértice (+0x40), de normal (+0x46) y de UV de entorno (+0x4C); 0x54 bytes */
    s32 texCount; /* 0x38: nº de caras de los tipos 2, 5 y 6 */
    struct FaceGT3 *gtFaces; /* 0x3C: caras de tipo 3: dos POLY_GT3 en +0x30 y los índices en +0x80; 0x8C bytes */
    s32 gtCount; /* 0x40: nº de caras de tipo 3 */
    struct FaceGT4 *gt4Faces; /* 0x44: caras de tipo 4 (FaceGT4): como las de tipo 3 más las UV de partida en +0x8C; 0x94 bytes */
    s32 gt4Count; /* 0x48: nº de caras de tipo 4 */
    s32 scrollU; /* 0x4C: tipo 4: desplazamiento de la textura en 16.16; cada dibujo suma scrollDU */
    s32 scrollV; /* 0x50 */
    s32 scrollDU; /* 0x54: tipo 4: incremento del desplazamiento por dibujo */
    s32 scrollDV; /* 0x58 */
    u8 scrollMaskU; /* 0x5C: tipo 4: máscara de la parte entera del desplazamiento (nadie la pone: queda a 0 y la textura no se mueve) */
    u8 scrollMaskV; /* 0x5D */
    RECT texWin; /* 0x5E: tipo 4: ventana de textura de las caras (FaceGT3.twin; nadie la pone: queda a 0) */
    u8 pad66[0x2];
    SVECTOR *animVerts; /* 0x68: vértices de los fotogramas (ModelHdr.animVerts); Model_Free los libera solo sin `sharedData`, y nadie lo pasa a 0 */
    SVECTOR *srcNorms; /* 0x6C: segunda tabla del archivo (ModelHdr.norms), que se indexa con los índices de normal de las caras */
    s32 vertCount; /* 0x70: nº de vértices (los de cada fotograma) */
    void *envUV; /* 0x74: mapa de entorno: una coordenada UV (4 bytes) por normal, que recalcula Model_UpdateEnvMap */
    SVECTOR *norms; /* 0x78: normales del modelo (4 palabras de 16 bits cada una) */
    s32 normCount; /* 0x7C: nº de normales */
    struct TexList *texList; /* 0x80: textura del mapa de entorno (solo los tipos 5 y 6: MenuModel_Load y los actores la ponen; la leen Model_InitEnvMap y Model_UpdateEnvMap); NULL en los demás */
    struct FaceFT3 *envPrims; /* 0x84: tipo 6: segundo juego de primitivas, del mismo tamaño que texFaces (la pasada del mapa de entorno) */
    SVECTOR box[8]; /* 0x88: las ocho esquinas de la caja que envuelve los vértices de los fotogramas de la primera animación (Model_Load) */
    LINE_F2 bounds[2][12]; /* 0xC8: las 12 aristas de la caja (box) por búfer, de Model_DrawBounds (depuración) */
    ModelXform xform; /* 0x248: transformación y luz (posición, giro, escala, matrices de luz y de color) */
    LightBlend lightBlend; /* 0x2E8: mezcla temporizada de la luz (Model_StepLightBlend) */
    s32 otBias; /* 0x4D4: se resta a la profundidad al meter las caras en la tabla de ordenación (quinto argumento de Model_Create) */
    u8 backLayer; /* 0x4D8: distinto de 0: se dibuja en la segunda tabla de ordenación del búfer (DrawBuf.otBack), si la hay */
    u8 pad4D9[0x3];
    s32 tickMax; /* 0x4DC: reloj de la animación: al pasar de tickMax (1) se avanza un fotograma */
    s32 tickStart; /* 0x4E0: valor al que vuelve el reloj (0) */
    s32 tick; /* 0x4E4: reloj: cada dibujo suma tickStep */
    s32 tickStep; /* 0x4E8: incremento del reloj por dibujo (2: un fotograma por dibujo) */
    u8 skipBoxTest; /* 0x4EC: 0: Model_Draw proyecta antes la caja (`box`) y no dibuja si cae entera fuera de pantalla */
    u8 pad4ED[0x3];
    s32 trackVertCount; /* 0x4F0: nº de vértices (otra copia de ModelHdr.vertCount): tamaño de los búferes de las pistas */
    SVECTOR *drawnVerts; /* 0x4F4: vértices del fotograma dibujado la última vez; de ahí parten las mezclas de ActorTrack */
    u8 blendOn; /* 0x4F8: distinto de 0: Model_Draw usa blendVerts y no avanza la animación */
    u8 pad4F9[0x3];
    SVECTOR *blendVerts; /* 0x4FC: vértices mezclados por la pista (ActorTrack.vertBuf) */
} Model;

/* Primitiva de libgpu (PSY-Q) que cambia la página de textura: la DR_TPAGE (8 bytes). */
typedef struct DrTPage {
    u32 tag; /* 0x0 */
    u32 code; /* 0x4: 0xE1000000 | página y banderas */
} DrTPage;

/* La imagen fija a pantalla completa (aviso del arranque o pantalla de carga): el bloque de `0x100` bytes de
 * `g_Still` (`Shell_ShowStill` lo pone a cero con `memset(…, 0x100)` y el símbolo siguiente es
 * `g_ToneRateTbl`). La imagen son dos texturas de 256 de ancho, una por mitad de pantalla; encima va un cuadrilátero
 * de color que hace el fundido. */
typedef struct StillState {
    u8 first; /* 0x0: 1: es la imagen del arranque; 0: pantalla de carga (Shell_ShowStill elige el recurso) */
    u8 pad1[0x3];
    s32 step; /* 0x4: orden recibida por Shell_ShowStill (el símbolo `g_StillStep`); queda en 1 al mostrar y en 2 al quitar */
    struct TexList *texLeft; /* 0x8: lista de texturas de la mitad izquierda */
    struct TexList *texRight; /* 0xC: lista de texturas de la mitad derecha */
    s32 barW; /* 0x10: ancho de la barra de carga, crece con cada orden 3 o 4 hasta 0xF1 */
    u8 fadeR; /* 0x14: color del cuadrilátero de fundido */
    u8 fadeG; /* 0x15 */
    u8 fadeB; /* 0x16 */
    u8 pad17[0x5];
    POLY_FT4 poly[2][2]; /* 0x1C: las dos mitades, una copia por búfer de pantalla: [mitad][búfer] */
    DrTPage mode[2]; /* 0xBC: cambio de página de textura (modo de mezcla) previo al fundido, por búfer */
    POLY_F4 fade[2]; /* 0xCC: cuadrilátero de fundido, por búfer */
    u32 tpage; /* 0xFC: página de textura del modo de mezcla */
} StillState;
extern StillState g_Still;

/* El estado global de la shell en `g_Gfx`. Extensión: el mayor offset literal leído desde el propio
 * símbolo (`FIELD(&g_Gfx, s32, 0x148)`), `0x14C` bytes; los símbolos intermedios (`g_GfxDisp1`, `g_GfxCenterX`…)
 * son campos suyos con nombre propio. */
/* Uno de los dos búferes de dibujo de `GfxState` (0x78 bytes): los entornos de dibujo y de pantalla de libgpu
 * (0x5C + 0x14 bytes) y sus tablas de ordenación. `GfxState.cur` apunta al que se está rellenando. */
typedef struct DrawBuf {
    DRAWENV draw; /* 0x0: entorno de dibujo */
    DISPENV disp; /* 0x5C: entorno de pantalla */
    u32 *otBack; /* 0x70: segunda tabla de ordenación, solo con Gfx_Init(…, full) (la shell llama a Gfx_Init(0, 0)); Model_Draw pone ahí los modelos con backLayer si existe, pero ningún DrawOTag la dibuja */
    u32 *ot; /* 0x74: tabla de ordenación, 0x600 entradas */
} DrawBuf;

/* Una carga a VRAM pendiente (GfxState.uploads): shell_entry las hace todas con LoadImage al final del fotograma. */
typedef struct GfxUpload {
    RECT rect; /* 0x0: destino en VRAM */
    void *data; /* 0x8: píxeles */
} GfxUpload;

typedef struct GfxState {
    DrawBuf buf[2]; /* 0x0: los dos búferes de dibujo */
    struct DrawBuf *cur; /* 0xF0: búfer actual (entornos y tabla de ordenación) */
    s32 mode; /* 0xF4: modo de Gfx_SetMode: 0 = 256, 1 = 320, 2 = 512 de ancho; 3 = 512 x 256 */
    u8 bgOn; /* 0xF8: 1: Gfx_SetMode pidió fondo de color */
    u8 unusedF9; /* 0xF9: Gfx_SetMode pone los tres a 0xFF si no hay fondo; nadie los lee */
    u8 unusedFA; /* 0xFA */
    u8 unusedFB; /* 0xFB */
    s32 width; /* 0xFC: ancho de la pantalla */
    s32 height; /* 0x100: alto de la pantalla */
    s32 x; /* 0x104: origen de la pantalla */
    s32 y; /* 0x108 */
    s32 xEnd; /* 0x10C: última columna (x + ancho - 1) */
    s32 yEnd; /* 0x110: última fila */
    s32 centerX; /* 0x114: centro de proyección de la pantalla */
    s32 centerY; /* 0x118: centro de proyección de la pantalla */
    s32 projDist; /* 0x11C: distancia de proyección: ancho x raíz de 3 / 2 (campo de visión de 60 grados) */
    u8 aspectOn; /* 0x120: 1: modos 2 y 3, Pose_SetMatrix corrige la proporción */
    u8 pad121[0x3];
    s32 aspectNum; /* 0x124: numerador de la corrección (5 en el modo 2, 2 en el 3) */
    s32 aspectDen; /* 0x128: denominador (8 en el modo 2, 3 en el 3) */
    s32 drawSync; /* 0x12C: lo que devolvió DrawSync(0) en el último fotograma */
    s32 vsync; /* 0x130: lo que devolvió VSync(2) en el último fotograma */
    u8 bufIdx; /* 0x134: índice del búfer actual, 0 o 1 */
    u8 hasOtBack; /* 0x135: 1: se usan las segundas tablas de ordenación */
    u8 pad136[0x6];
    u8 uploadOn; /* 0x13C: 1: hay lista de cargas a VRAM */
    u8 pad13D[0x3];
    GfxUpload *uploads; /* 0x140: lista de cargas a VRAM pendientes, 12 bytes cada una (rectángulo y puntero a los datos); se vuelca en cada fotograma */
    s32 uploadMax; /* 0x144: capacidad de la lista (argumento de Gfx_Init) */
    s32 uploadCount; /* 0x148: cargas pendientes */
} GfxState;

/* Sentido del fundido de la pantalla (FadeState.dir). */
#define FADE_IN  1
#define FADE_OUT 2
/* El fundido de pantalla en curso (g_Fade). */
typedef struct FadeState {
    u8 fromR; /* 0x0: el fundido es un ColorPulse (0x38 bytes): color del que parte */
    u8 fromG; /* 0x1 */
    u8 fromB; /* 0x2 */
    u8 pad3[0x1];
    u8 toR; /* 0x4: color al que va */
    u8 toG; /* 0x5 */
    u8 toB; /* 0x6 */
    u8 pad7[0x1];
    u8 curR; /* 0x8: color actual, el que dibuja Fade_Draw */
    u8 curG; /* 0x9 */
    u8 curB; /* 0xA */
    u8 padB[0x21];
    s32 frames; /* 0x2C: duración del fundido en fotogramas */
    s32 pos; /* 0x30: paso dentro del fundido */
    u8 flip; /* 0x34: sentido del tramo (ColorPulse.flip) */
    u8 pad35[0x3];
    DrTPage mode[2]; /* 0x38: página de textura (modo de mezcla) del cuadrilátero, por búfer */
    POLY_F4 quad[2]; /* 0x48: cuadrilátero que tapa la pantalla, por búfer */
    u8 done; /* 0x78: 1: el fundido ha terminado */
    u8 pad79[0x3];
    s32 dir; /* 0x7C: 1: entrada, 2: salida */
} FadeState;

/* Una entrada del directorio de la tarjeta (la DIRENTRY del núcleo, 0x28 bytes). */
typedef struct CardEnt {
    char name[0x14]; /* 0x0: nombre del archivo */
    s32 attr; /* 0x14 */
    s32 size; /* 0x18: tamaño en bytes */
    u8 pad1C[0xC];
} CardEnt;

/* La tabla de `g_CardDir`: `Card_LoadFile` la pone a cero con `memset(…, 0x12B8)`. */
typedef struct CardDir {
    s32 port; /* 0x0: puerto leído */
    CardEnt ent[15]; /* 0x4: los archivos de la tarjeta (hasta 15) */
    s32 count; /* 0x25C: nº de archivos */
    s32 usedBytes; /* 0x260: bytes ocupados por los archivos */
    u8 valid; /* 0x264: 1: el directorio está leído */
    u8 pad265[0x3];
    u8 *hdr[15]; /* 0x268: cabecera (0x200 bytes) de cada archivo; su byte 3 es el nº de bloques que ocupa */
    s32 usedBlocks; /* 0x2A4: bloques ocupados, sumados de las cabeceras */
    s32 freeBlocks; /* 0x2A8: bloques libres (15 menos los ocupados) */
    u8 title[15][0x20]; /* 0x2AC: título de cada archivo, pasado de SJIS (Card_TitleFromSjis) */
    u8 hasHdr[15]; /* 0x48C: 1: el archivo mide 0x200 bytes o más y se lee su cabecera */
    u8 pad49B[0xE11];
    s32 hdrIdx; /* 0x12AC: archivo cuya cabecera lee la próxima llamada a Card_LoadNextHeader */
    u8 hdrDone; /* 0x12B0: 1: ya están leídas todas las cabeceras */
    u8 pad12B1[0x3];
    void *data; /* 0x12B4: búfer del archivo que se carga o se guarda */
} CardDir;

/* Progreso guardado de un nivel (0x24 bytes) y de una misión (0x98: cuatro niveles), dentro de `GameOpts`. */
typedef struct LevelRec {
    s16 ammo[13]; /* 0x0: munición de las 13 armas con que se empieza el nivel (Progress_SaveWeapons) */
    s16 rating; /* 0x1A: mejor nota conseguida en el nivel (-1: sin evaluar; Mission_LevelStars devuelve nota + 1) */
    s32 health; /* 0x1C: salud del jugador al acabar el nivel anterior de la misión, en 16.16 (Progress_SaveWeapons la copia de
                     g_LevelResult.health; 0x800000 en el primero). Player_NewLife de LEVEL la da al jugador solo con medalCode */
    s32 open; /* 0x20: 1: el nivel se puede jugar */
} LevelRec;

typedef struct MisRec {
    LevelRec lv[4]; /* 0x0 */
    s32 done; /* 0x90: 1: misión completada (todos sus niveles superados, o por contraseña) */
    s32 played; /* 0x94: 1: su último nivel se superó jugando (Progress_Update); es lo que mira Progress_MedalMask, no `done` */
} MisRec;

/* Bits de GameOpts.cheats (trucos conseguidos) y GameOpts.cheatsOn (encendidos en SecretMenu) */
#define CHEAT_DROPS      0x1 /* dos jugadores: los potenciadores que suelta un jugador son al azar y solo valen para su dueño */
#define CHEAT_TAF        0x2 /* texturas alternativas (g_TafVariant) */
#define CHEAT_ALARM      0x4 /* «Temperamental Tocsin»: las alarmas suenan con un sonido al azar y, la mitad de las veces, con tono al azar (Alarm_Create) */
#define CHEAT_WIREFRAME  0x8 /* escenario sin relleno (g_TspDebugDraw) */
#define CHEAT_RAPID_FIRE 0x10
#define CHEAT_RICOCHET   0x20 /* los disparos rebotan */
#define CHEAT_AMMO       0x40 /* munición infinita */
#define CHEAT_INVINCIBLE 0x80

/* Bits de GameOpts.medals: los 8 bajos, uno por misión (el 6 no se usa: la campaña se salta esa misión). Los cuatro altos
   son las medallas de la campaña, que se dan al acabar las siete misiones (Progress_MedalMask); sus nombres son los de
   las imágenes de la pantalla de medallas (m_medals_dwi, _brz, _sil, _moh). Bronce, plata y Medal of Honor son grados
   de la misma: MedalsMenu_OnEnter y Commend_ShowMedals solo enseñan la mayor ganada. */
/* La de DreamWorks Interactive: las 7 misiones con la nota máxima en todos sus niveles, o por código; abre el conjunto 9
   de la galería. */
#define MEDAL_DWI    0x100
#define MEDAL_BRONZE 0x200 /* estrella de bronce: la campaña acabada */
#define MEDAL_SILVER 0x400 /* estrella de plata: 4 misiones con su medalla */
/* Medal of Honor: las 7 misiones con su medalla; abre el conjunto 8 de la galería y la invencibilidad. */
#define MEDAL_MOH    0x800

/* Opciones y partida: la global `g_GameOpts` del SLUS, que usan también LEVEL y LEVEL2P. */
typedef struct GameOpts {
    u8 magic[4]; /* 0x0: firma del archivo de partida (s_Load_Magic; se repite en 0x77C, donde acaba lo que se guarda) */
    char name[0xB]; /* 0x4: nombre del jugador (g_GameOpts_name) */
    u8 playerMode; /* 0xF: game_player_mode (cadena de Shell_Exit) */
    u32 shots; /* 0x10: disparos hechos en la partida (Progress_AddStats suma los del nivel; denominador del % de aciertos) */
    u32 hits; /* 0x14: disparos acertados */
    s32 hitsTaken; /* 0x18: impactos recibidos en la partida (suma `g_LevelHitsTaken` del SLUS; 4.º número de la evaluación) */
    s32 propsBroken; /* 0x1C: objetos del escenario rotos (suma `g_LevelPropsBroken`; 5.º número de la evaluación general) */
    s32 kills; /* 0x20: bajas (suma `g_LevelKills`; 6.º número de la evaluación) */
    s32 hitsHead; /* 0x24: impactos en la cabeza (`g_LevelHitsHead`). Estos siete son los impactos por zona, que cuenta Enemy_OnDamage por pieza del enemigo; la evaluación elige la imagen por la mayor zona */
    s32 hitsTorso; /* 0x28: impactos en el tronco menos los de la pieza 8 (`g_LevelHitsTorso` - `g_LevelHitsPart8`) */
    s32 hitsPart8; /* 0x2C: impactos en la pieza 8, la entrepierna, que se cuenta aparte del tronco (`g_LevelHitsPart8`) */
    s32 hitsLegA; /* 0x30: impactos en una pierna: piezas 10, 12, 14 y 16 (cuál es izquierda y cuál derecha, sin confirmar) */
    s32 hitsArmA; /* 0x34: impactos en un brazo: piezas 2 y 6 */
    s32 hitsLegB; /* 0x38: impactos en la otra pierna: piezas 9, 11, 13 y 15 */
    s32 hitsArmB; /* 0x3C: impactos en el otro brazo: piezas 1 y 5 */
    s32 weaponKills[13]; /* 0x40: bajas de cada arma en la partida (Progress_AddStats suma las `g_LevelResult.weapons[i].kills` de cada nivel; Eval_ShowFavWeapon) */
    s32 medalCode; /* 0x74: 1: una contraseña (Code_SetMedalCode); en la condición de la medalla 0x100 cuenta como tener todas las misiones con la mejor nota (numAll >= 7) y en LEVEL Player_NewLife da la salud guardada del nivel (LevelRec.health) en vez de 128; el SLUS lo ve como `g_GameOpts_medalCode` */
    s32 unlocked; /* 0x78: bits de extras abiertos (uniformes de multijugador y otros) */
    u32 mpStages; /* 0x7C: un bit por opción de un elemento de la pantalla de multijugador (los escenarios: MultOpt_EnableStages): 0x1F de inicio, 0x20 y 0x40 al completar misiones o con las contraseñas 0x38 y 0x39 (Code_OpenMpStage) */
    s32 musicVolume; /* 0x80: music_volume (cadena de Shell_Exit) */
    s32 sfxStatus; /* 0x84: sound_fx_status (cadena de Shell_Exit) */
    s32 sfxVolume; /* 0x88: sound_fx_volume (cadena de Shell_Exit) */
    s32 ambienceOnly; /* 0x8C: opción BACKGROUND del menú de sonido: 0 música y ambiente (M%d_%d.VB), distinto de 0 solo ambiente (M%d_%dA.VB, s_AmbienceVbPath) */
    u8 pad90[0x4];
    s32 mission; /* 0x94: mission (cadena de Shell_Exit): Game_SetLaunch pone el MisEntry.slot de la misión, o 0xB en multijugador */
    u32 level; /* 0x98: level (cadena de Shell_Exit) */
    s32 lives; /* 0x9C: lives (cadena de Shell_Exit) */
    s32 evalPicNew; /* 0xA0: 1: hay estadísticas nuevas y la evaluación elige otra imagen (`g_GameOpts_evalPicNew`) */
    s32 evalPic; /* 0xA4: imagen de puntería elegida la última vez (`g_GameOpts_evalPic`) */
    s32 curMission; /* 0xA8: misión en curso de la campaña (índice de la tabla de misiones) */
    s32 curLevel; /* 0xAC: nivel en curso dentro de la misión */
    s32 videoCamera; /* 0xB0: opción m_video_camera */
    s32 videoShake; /* 0xB4: opción m_video_shake */
    s32 videoFlash; /* 0xB8: opción m_video_flash */
    u8 padBC[0x14];
    s32 medals; /* 0xD0: medallas ganadas: 1 << misión y MEDAL_* (Progress_AwardMedals) */
    s32 cheats; /* 0xD4: bits de trucos conseguidos (por contraseña, medalla o misión con todos sus niveles a la mejor nota: Progress_CompleteMission); los encendidos van en `cheatsOn` */
    s32 cheatsOn; /* 0xD8: bits de trucos encendidos en la pantalla de códigos (`cheats` dice cuáles aparecen) */
    s32 p1InvertY; /* 0xDC: player_1_invert_y_axis (cadena de Shell_Exit) */
    s32 p1AutoAim; /* 0xE0: player_1_auto_aim (cadena de Shell_Exit) */
    s32 p1Vibration; /* 0xE4: player_1_vibration (cadena de Shell_Exit) */
    s32 p1FastAim; /* 0xE8: opción FAST AIM del menú de control (Ctrl_BindItems): distinto de 0, el giro con la mira móvil baja a 9/16 y no a 3/8 (sin ella, PlayerApplyOptions pone PlayerCtl.flags PL_SLOW_AIM, 0x80000); 0 por defecto (Opts_SetDefaults) */
    s32 p1ZoomAim; /* 0xEC: opción ZOOM AIM del menú de control: distinto de 0, apuntar con un arma con aimZoom acerca la vista (PlayerCtl.flags PL_ZOOM_AIM, 0x400000; también crossRangeX/Y mayores) */
    s32 p2InvertY; /* 0xF0: player_2_invert_y_axis (cadena de Shell_Exit) */
    s32 p2AutoAim; /* 0xF4: player_2_auto_aim (cadena de Shell_Exit) */
    s32 p2Vibration; /* 0xF8: player_2_vibration (cadena de Shell_Exit) */
    s32 p2FastAim; /* 0xFC: p1FastAim del jugador 2 */
    s32 p2ZoomAim; /* 0x100: p1ZoomAim del jugador 2 */
    s32 curPlayer; /* 0x104: current_player (cadena de Shell_Exit) */
    s32 p1Config; /* 0x108: player_1_control_config (cadena de Shell_Exit) */
    s32 p2Config; /* 0x10C: player_2_control_config (cadena de Shell_Exit) */
    s8 difficulty; /* 0x110: difficulty (cadena de Shell_Exit) */
    u8 pad111[0x2];
    u8 p1DualShock; /* 0x113: player_1_dual_shock (cadena de Shell_Exit) */
    /* Calibrado de las palancas: un bloque de 10 bytes por jugador y palanca (p1Pad1, p1Pad2, p2Pad1, p2Pad2),
       x e y del centro y de las cuatro esquinas en el sentido de las agujas del reloj desde arriba a la izquierda
       (Calib_ResetRange lo llena entero por g_CalibRange y CalibMenu_OnCommand marca cada punto); Shell_Exit
       solo imprime el centro y dos esquinas. */
    u8 p1Pad1CenterX; /* 0x114: player_1_pad_1_center_x (cadena de Shell_Exit) */
    u8 p1Pad1CenterY; /* 0x115: player_1_pad_1_center_y (cadena de Shell_Exit) */
    u8 p1Pad1MinX; /* 0x116: player_1_pad_1_upper_left_x (cadena de Shell_Exit) */
    u8 p1Pad1MinY; /* 0x117: player_1_pad_1_upper_left_y (cadena de Shell_Exit) */
    u8 p1Pad1UpRightX; /* 0x118: esquina de arriba a la derecha (sin cadena en Shell_Exit) */
    u8 p1Pad1UpRightY; /* 0x119 */
    u8 p1Pad1MaxX; /* 0x11A: player_1_pad_1_lower_right_x (cadena de Shell_Exit) */
    u8 p1Pad1MaxY; /* 0x11B: player_1_pad_1_lower_right_y (cadena de Shell_Exit) */
    u8 p1Pad1LowLeftX; /* 0x11C: esquina de abajo a la izquierda (sin cadena en Shell_Exit) */
    u8 p1Pad1LowLeftY; /* 0x11D */
    u8 p1Pad2CenterX; /* 0x11E: player_1_pad_2_center_x (cadena de Shell_Exit) */
    u8 p1Pad2CenterY; /* 0x11F: player_1_pad_2_center_y (cadena de Shell_Exit) */
    u8 p1Pad2MinX; /* 0x120: player_1_pad_2_upper_left_x (cadena de Shell_Exit) */
    u8 p1Pad2MinY; /* 0x121: player_1_pad_2_upper_left_y (cadena de Shell_Exit) */
    u8 p1Pad2UpRightX; /* 0x122: esquina de arriba a la derecha (sin cadena en Shell_Exit) */
    u8 p1Pad2UpRightY; /* 0x123 */
    u8 p1Pad2MaxX; /* 0x124: player_1_pad_2_lower_right_x (cadena de Shell_Exit) */
    u8 p1Pad2MaxY; /* 0x125: player_1_pad_2_lower_right_y (cadena de Shell_Exit) */
    u8 p1Pad2LowLeftX; /* 0x126: esquina de abajo a la izquierda (sin cadena en Shell_Exit) */
    u8 p1Pad2LowLeftY; /* 0x127 */
    u8 p2DualShock; /* 0x128: player_2_dual_shock (cadena de Shell_Exit) */
    u8 p2Pad1CenterX; /* 0x129: player_2_pad_1_center_x (cadena de Shell_Exit) */
    u8 p2Pad1CenterY; /* 0x12A: player_2_pad_1_center_y (cadena de Shell_Exit) */
    u8 p2Pad1MinX; /* 0x12B: player_2_pad_1_upper_left_x (cadena de Shell_Exit) */
    u8 p2Pad1MinY; /* 0x12C: player_2_pad_1_upper_left_y (cadena de Shell_Exit) */
    u8 p2Pad1UpRightX; /* 0x12D: esquina de arriba a la derecha (sin cadena en Shell_Exit) */
    u8 p2Pad1UpRightY; /* 0x12E */
    u8 p2Pad1MaxX; /* 0x12F: player_2_pad_1_lower_right_x (cadena de Shell_Exit) */
    u8 p2Pad1MaxY; /* 0x130: player_2_pad_1_lower_right_y (cadena de Shell_Exit) */
    u8 p2Pad1LowLeftX; /* 0x131: esquina de abajo a la izquierda (sin cadena en Shell_Exit) */
    u8 p2Pad1LowLeftY; /* 0x132 */
    u8 p2Pad2CenterX; /* 0x133: player_2_pad_2_center_x (cadena de Shell_Exit) */
    u8 p2Pad2CenterY; /* 0x134: player_2_pad_2_center_y (cadena de Shell_Exit) */
    u8 p2Pad2MinX; /* 0x135: player_2_pad_2_upper_left_x (cadena de Shell_Exit) */
    u8 p2Pad2MinY; /* 0x136: player_2_pad_2_upper_left_y (cadena de Shell_Exit) */
    u8 p2Pad2UpRightX; /* 0x137: esquina de arriba a la derecha (sin cadena en Shell_Exit) */
    u8 p2Pad2UpRightY; /* 0x138 */
    u8 p2Pad2MaxX; /* 0x139: player_2_pad_2_lower_right_x (cadena de Shell_Exit) */
    u8 p2Pad2MaxY; /* 0x13A: player_2_pad_2_lower_right_y (cadena de Shell_Exit) */
    u8 p2Pad2LowLeftX; /* 0x13B: esquina de abajo a la izquierda (sin cadena en Shell_Exit) */
    u8 p2Pad2LowLeftY; /* 0x13C */
    u8 pad13D[0x4F];
    MisRec mis[10]; /* 0x18C: progreso de cada misión (el índice es MisEntry.slot, hasta 8; Opts_NewGame borra 10) */
    u8 magicEnd[4]; /* 0x77C: la misma firma que magic, al final de lo que se guarda */
    u8 pad780[0x8];
    s32 resultHealth; /* 0x788: es g_LevelResult.health (g_LevelResult está en GameOpts +0x780); la shell lo usa por g_LevelResult */
    s32 resultComplete; /* 0x78C: es g_LevelResult.complete; la shell lo usa por g_LevelResult (Game_SetLaunch lo borra) */
} GameOpts;

/* Una entrada de la tabla de misiones (`g_Missions` del SLUS, que rellena `MisTbl_Init`). */
typedef struct MisEntry {
    s32 slot; /* 0x0: índice de su registro de progreso (`GameOpts.mis`) */
    s32 level; /* 0x4: nivel de la misión en que va el jugador */
    s32 levelCount; /* 0x8: nº de niveles de la misión */
} MisEntry;

/* La tabla de misiones `g_Missions` del SLUS: 8 entradas de 3 palabras, hasta el símbolo siguiente
 * (`g_PadBufs`). */
typedef struct MisTbl {
    MisEntry e[8]; /* 0x0 */
} MisTbl;

/* Elementos que se activan en cada paso del calibrado (`k_CalibSetStep_Tbl`, Calib_SetStep). */
typedef struct CalibSteps {
    u8 on[2][7]; /* [paso][elemento] */
} CalibSteps;

/* Nombres de las cuatro imágenes del marco de los vídeos (`s_MovieEnter_Str1`, MovieMenu_OnEnter). */
typedef struct MovieBorderNames {
    char name[4][0x40];
} MovieBorderNames;

/* Tramo de caracteres ASCII seguidos en la tabla SJIS (`g_SjisRanges`, Ascii_ToSjis). */
typedef struct SjisRange {
    u16 sjis; /* 0x0: código SJIS del primero */
    u16 ascii; /* 0x2: su código ASCII */
} SjisRange;

/* Tablas de la pantalla de misiones (por misión, 0 a 6; los niveles, 0 a 3). */
typedef struct MissionCounts {
    s32 n[7]; /* nº de niveles */
} MissionCounts; /* k_MissionLevelCount */

typedef struct LevelStarPos {
    s32 pos[28][2]; /* x, y de la primera estrella de cada nivel (cuatro por misión) */
} LevelStarPos; /* k_LevelStarPos */

typedef struct MissionMedalPos {
    s32 pos[7][2]; /* x, y de la medalla de cada misión */
} MissionMedalPos; /* k_MissionMedalPos (lista de misiones) y k_MissionMedalPosLevels (lista de niveles) */

/* Las 12 aristas de la caja de un modelo (`k_BoundsEdges`, Model_DrawBounds). */
typedef struct BoundsEdges {
    struct {
        s32 a, b; /* esquinas de Model.box */
    } edge[12];
} BoundsEdges;

/* Niveles de cada misión que se pueden elegir en el menú de desarrollo (`k_DevSetPage_Tbl`, Dev_SetPage). */
typedef struct DevLevels {
    u8 on[8][4]; /* [misión][nivel] */
} DevLevels;

/* Bajas que pide cada nivel para la valoración (`k_LevelKillsGoal`, PmEval_ShowOverall). */
typedef struct LevelKillsGoal {
    s32 n[8][4]; /* [misión][nivel] */
} LevelKillsGoal;

/* g_PadType: el mando de cada puerto (Pad_CheckMode). */
#define PADTYPE_DIGITAL   0
#define PADTYPE_ANALOG    1 /* analógico sin vibración: el que se calibra */
#define PADTYPE_DUALSHOCK 2 /* con modo extendido (vibración) */
#define PADTYPE_NONE      3 /* sin mando */

/* Botones lógicos de la shell (Pad_Pressed): los de cualquiera de los dos mandos y, desde 18, los de cada uno. */
enum {
    BTN_UP = 0,
    BTN_DOWN,
    BTN_LEFT,
    BTN_RIGHT,
    BTN_L1,
    BTN_L2,
    BTN_TRIANGLE,
    BTN_CROSS,
    BTN_SQUARE,
    BTN_CIRCLE,
    BTN_R1,
    BTN_R2,
    BTN_START,
    BTN_SELECT,
    BTN_STICK_LEFT,
    BTN_STICK_RIGHT,
    BTN_STICK_UP,
    BTN_STICK_DOWN,
    BTN1_LEFT,
    BTN1_RIGHT,
    BTN1_STICK_LEFT,
    BTN1_STICK_RIGHT,
    BTN1_CROSS,
    BTN1_TRIANGLE,
    BTN1_START,
    BTN1_SELECT,
    BTN2_LEFT,
    BTN2_RIGHT,
    BTN2_STICK_LEFT,
    BTN2_STICK_RIGHT,
    BTN2_CROSS,
    BTN2_TRIANGLE,
    BTN2_START,
    BTN2_SELECT
};
/* Sonidos de los menús (PlaySfx) */
#define SFX_MOVE   5
#define SFX_ACCEPT 6
#define SFX_BACK   7 /* y errores */
#define SFX_DENIED 0x17
/* Órdenes de los menús que son iguales en todos (lo que devuelve onInput); de 5 en adelante, las de cada menú. */
#define CMD_LEAVE 2
#define CMD_PREV  3
#define CMD_NEXT  4
/* Y las de algunas pantallas */
#define CMD_RIGHT         5 /* opción siguiente */
#define CMD_LEFT          6 /* opción anterior del elemento */
#define CMD_EXIT          7 /* sale a otra pantalla */
#define CMD_UP            7
#define CMD_SELECT        7 /* elige */
#define CMD_DOWN          8
#define CMD_PRESS         10
#define AUDIO_CHANGE      5
#define BRIEF_PREV        5
#define BRIEF_EXIT        6
#define CALIB_ACCEPT      5
#define CALIB_RETRY       6
#define CONFIG_KEEP       5
#define CTRL_BACK         7
#define DEV_LAUNCH        5
#define DEV_EXIT          6
#define GALLERY_NEXT_SET  5
#define GALLERY_PREV_SET  6
#define GALLERY_BACK      8
#define GALLERY_ENTER     9
#define GALLERY_TOGGLE    10
#define MISSION_LAUNCH    5
#define MISSION_BACK      6
#define MISSION_CHOOSE    7
#define PNAME_ACCEPT      11
#define POSTMIS_ASK_CONT  5
#define POSTMIS_REPLAY    6
#define POSTMIS_ASK_EXIT  7
#define POSTMIS_BACK      8
#define POSTMIS_QUIT      9
#define POSTMIS_RIGHT     10
#define POSTMIS_LEFT      11
#define POSTMIS_CONTINUE  12
#define TITLE_TO_DEV      5
#define TITLE_TIMEOUT     10
#define UNIFORM_RIGHT1    5
#define UNIFORM_LEFT1     6
#define UNIFORM_RIGHT2    7
#define UNIFORM_LEFT2     8
#define UNIFORM_PICK1     9
#define UNIFORM_PICK2     10
#define UNIFORM_UNDO1     11
#define UNIFORM_UNDO2     12
#define WAR_ASK_NEW       10 /* abre la pregunta de partida nueva con progreso sin guardar */
#define WAR_CANCEL_NEW    11
#define WAR_TOGGLE        12
#define WAR_CONFIRM_NEW   13 /* sí: partida nueva */
/* Estado de un botón lógico de la shell (`g_PadBtn1` y `g_PadBtn2`, 34 por mando; Pad_Update). */
typedef struct PadBtn {
    u8 down; /* 0x0: 1: está pulsado */
    u8 prev; /* 0x1: lo mismo en el fotograma anterior */
    u8 changed; /* 0x2: se invierte en cada flanco (1 tras pulsar, 0 tras soltar): Pad_Pressed lo mira */
    u8 used; /* 0x3: 1: Pad_Pressed ya ha consumido la pulsación */
} PadBtn;

/* Resultado del nivel, del SLUS (`g_LevelResult`; lo rellena UpdateLevelStats de LEVEL y el shell lo lee al volver). */
typedef struct LevelResult {
    u8 numObjectives; /* 0x0 */
    u8 numDone; /* 0x1: objetivos cumplidos */
    u8 unused2[4]; /* 0x2: Game_SetLaunch los pone a 0 y nadie los lee */
    u8 pad6[2];
    s32 health; /* 0x8: salud del jugador */
    s32 complete; /* 0xC: objetivos principales cumplidos */
    struct {
        s16 ammo;
        s16 kills;
    } weapons[13]; /* 0x10: munición y bajas de cada arma */
} LevelResult;

s32 Ascii_ToSjis(u8 ch);
#endif /* SHELL_H */
