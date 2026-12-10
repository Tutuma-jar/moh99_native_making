#ifndef LEVEL_H
#define LEVEL_H

#include "common.h"

/* Acceso a un campo aún sin estructura (salida de m2c): se sustituye al tipar el objeto. */
#define FIELD(ptr, type, off) (*(type *)((u8 *)(ptr) + (off)))
#define FIELDP(ptr, ptype, off) (*(ptype)((u8 *)(ptr) + (off)))  /* ptype: tipo puntero completo (punteros a función) */

struct Obj;
struct DrawCtx;
struct RenderObj;
struct ObjPart;
struct AiBlock;
struct Entity;
struct EntityDef;

/* POLY_F3 de libgpu (triángulo plano). Va aquí y no en include/gpu.h porque shell.h ya la declara. */
typedef struct POLY_F3 {
    u32 tag;
    u8 r0, g0, b0, code;
    s16 x0, y0;
    s16 x1, y1;
    s16 x2, y2;
} POLY_F3;

/* Panel semitransparente con borde (g_Panels: 9 de 0x1EC; Panel_Create, menú de pausa): sus cuadros, en los dos búferes de
   dibujo. Sin borde son `count` cuadros; con borde, 5 × count: el interior y los bordes de arriba, izquierda, derecha y
   abajo (Panel_SetSize), los dos primeros más claros y los dos últimos más oscuros (Panel_SetColor). */
typedef struct Panel {
    POLY_F4 quad[10][2]; /* 0x0: cuadro i en el búfer de dibujo 0 y 1 */
    u16 count; /* 0x1E0: cuadros de cada parte */
    u8 border; /* 0x1E2: grosor del borde (0 = sin borde) */
    u8 used; /* 0x1E3: ocupado (Panel_Free lo pone a 0) */
    u8 abr; /* 0x1E4: modo de semitransparencia (GetTPage en Panel_DrawAll) */
    u8 r; /* 0x1E5: color del interior */
    u8 g; /* 0x1E6 */
    u8 b; /* 0x1E7 */
    s32 viewMask; /* 0x1E8: bit v = sale en la vista v (Panel_DrawAll) */
} Panel;

/* Polígono de una malla con esqueleto (SkinMesh.polys, 0x1C; RenderObj_DrawSkinMesh*): el color y la textura van tal
   cual a un POLY_GT3. */
typedef struct SkinPoly {
    u32 c0; /* 0x0: color de cada vértice */
    u32 c1; /* 0x4 */
    u32 c2; /* 0x8 */
    u32 uv0; /* 0xC: u0, v0 y clut */
    u32 uv1; /* 0x10: u1, v1 y tpage */
    u16 uv2; /* 0x14: u2, v2 */
    u8 v[6]; /* 0x16: de cada vértice, su índice en el grupo y el grupo (hueso) */
} SkinPoly;

/* Malla con esqueleto (entrada de SceneDef.skinMeshes; RenderObj.skinMesh). */
typedef struct SkinMesh {
    SkinPoly *polys; /* 0x0 */
    s32 numPolys; /* 0x4 */
} SkinMesh;

/* Un POLY_GT3 visto por palabras: así lo rellenan las dibujadoras de mallas con esqueleto (RenderObj_DrawSkinMesh*),
   copiando de un golpe las coordenadas de pantalla (sxy de la GTE), los colores y la textura de un SkinPoly. */
typedef struct PolyGT3W {
    u32 tag; /* 0x0: enlace de la tabla de orden y longitud */
    u8 r0, g0, b0, code; /* 0x4: color del vértice 0; en PolyGT3W g0 y b0 no se nombran: la palabra entera la
                            escriben gte_strgb3_gt3 (swc2 a +4, +0x10 y +0x1C), inl_Copy3 por `&r0` o PRIM_RGB, y después
                            `code`; render.c los lee viendo la primitiva como POLY_GT3 */
    s32 xy0; /* 0x8 */
    s32 uv0; /* 0xC: u0, v0 y clut */
    s32 c1; /* 0x10 */
    s32 xy1; /* 0x14 */
    s32 uv1; /* 0x18: u1, v1 y tpage */
    s32 c2; /* 0x1C */
    s32 xy2; /* 0x20 */
    u16 uv2; /* 0x24: u2, v2 */
    u16 pad; /* 0x26 */
} PolyGT3W;

/* Marca de impacto en una pared (g_Decals: 100 de 0x80, en anillo; Decal_Add, Decals_Draw). */
typedef struct Decal {
    s32 flags; /* 0x0: DECAL_* */
    SVECTOR corner[4]; /* 0x4: esquinas en el mundo (Decal_SetQuad) */
    u16 texX; /* 0x24: imagen en VRAM: x, y, ancho, alto */
    u16 texY; /* 0x26 */
    u16 texW; /* 0x28 */
    u16 texH; /* 0x2A */
    u16 clutX; /* 0x2C */
    u16 clutY; /* 0x2E */
    POLY_FT4 prim[2]; /* 0x30: una por búfer de dibujo */
} Decal;

/* Cuántas marcas de impacto caben (en anillo). En el puerto nativo, 400 en una tabla propia (src/level/decal.c): las
   100 de la consola se acababan enseguida en un tiroteo y las primeras desaparecían. */
#ifdef PORT
#define DECAL_COUNT 400
#define DECALS g_PortDecals
extern Decal g_PortDecals[];
#else
#define DECAL_COUNT 100
#define DECALS g_Decals
#endif

/* Un plano de la caja de choque de un objeto (Obj.planes[Obj.numPlanes], 0x1C bytes; Obj_Collide). Cuenta solo si las
   máscaras se cumplen: los planos por detrás de los que está el punto (insideMask/insideVal) y los que toca (nearMask/nearVal). */
typedef struct BoxPlane {
    s32 flags; /* 0x0: PLANE_* */
    s16 nx; /* 0x4: normal (1.15) */
    s16 ny; /* 0x6 */
    s16 nz; /* 0x8 */
    s16 d; /* 0xA: distancia al origen del objeto */
    s32 insideMask; /* 0xC */
    s32 insideVal; /* 0x10 */
    s32 nearMask; /* 0x14 */
    s32 nearVal; /* 0x18 */
} BoxPlane;

/* Cabecera de un archivo TSP: la geometría de un compartimento (ObjDef.tsp). Los campos `*Off` son offsets desde el
   principio del archivo (ObjDef_InitFromTSP los pasa a punteros en el ObjDef). */
typedef struct TspHeader {
    s32 version; /* 0x0: 0x20001 en los 220 archivos TSP del disco; nadie lo lee */
    s32 numNodes; /* 0x4: nodos del árbol (TspNode): en los 220 archivos, justo los que hay de nodesOff a facesOff; nadie lo lee */
    s32 nodesOff; /* 0x8: árbol de nodos (TspNode), raíz primero; ObjDef.tspNodes */
    s32 maxFaces; /* 0xC: caras: en los 220 archivos, mayor o igual que las que hay ((vertsOff − facesOff) / 16, la suma de
                     numFaces de las hojas), e igual en 76; nadie lo lee */
    s32 facesOff; /* 0x10: caras de las hojas, a las que apunta TspNode.child[0] de cada hoja */
    s32 numVerts; /* 0x14 */
    s32 vertsOff; /* 0x18: vértices (ObjDef.verts) */
    s32 numNormals; /* 0x1C */
    s32 normalsOff; /* 0x20: normales (ObjDef.normals) */
    s32 numColors; /* 0x24: colores de vértice: igual a numVerts en los archivos (4 bytes cada uno); nadie lo lee */
    s32 colorsOff; /* 0x28: colores de vértice (ObjDef.tspColors): en los 220 archivos, numColors × 4 bytes hasta texAnimsOff */
    s32 numEmpty; /* 0x2C: número de una lista que nadie lee: 0 en los 220 archivos */
    s32 emptyOff; /* 0x30: su offset: en los 220 archivos, el mismo que texAnimsOff (la lista vacía) */
    s32 numTexAnims; /* 0x34 */
    s32 texAnimsOff; /* 0x38: texturas animadas (TexAnim_Register) */
    s32 zoneOff; /* 0x3C: zonas del suelo (Zone_Register) */
} TspHeader;

/* Tres s16 seguidos. */
typedef struct SVec3 {
    s16 x;
    s16 y;
    s16 z;
} SVec3;

/* Nodo del árbol de un compartimento (TspHeader.nodesOff). Con numFaces 0 es interno (0x24 bytes) y child son sus
   hijos; si no, es una hoja (0x1C bytes) y child[0] apunta a sus caras. Compartment_CullTree lo recorre. */
typedef struct TspNode {
    SVec3 min; /* 0x0: caja del nodo */
    SVec3 max; /* 0x6 */
    s32 numFaces; /* 0xC: 0, nodo interno */
    s32 mask0; /* 0x10: máscara de visibilidad (Compartment_CullTree la cruza con g_VisMask0, que es la unión de los mask1 de
                  las hojas del ojo; los mask0 de las hojas que VisNode_Find va encontrando se suman a g_VisMask1:
                  Scene_VisAtCamera) */
    s32 mask1; /* 0x14: con g_VisMask1; el nodo se descarta si no comparte bit con g_VisMask0 o con g_VisMask1 */
    u8 *child[3]; /* 0x18: hijos (en el archivo, offsets desde el primer nodo; -1, ninguno) */
} TspNode;

/* Un triángulo de una zona del suelo (Zone.tris, 10 bytes; Walls_CollectTris, Floor_FindPoly). */
typedef struct ZoneTri {
    s16 v[3]; /* 0x0: índices en los vértices de la zona */
    s16 normal; /* 0x6: índice en sus normales */
    s16 d; /* 0x8: término independiente del plano (>> 15: Floor_HeightAt); Walls_CollectTris lo copia a la normal, +6 */
} ZoneTri;

/* Vector de 3 componentes en 16.16. */
typedef struct Vec3 {
    s32 x;
    s32 y;
    s32 z;
} Vec3;

/* Cuaternión (1.12 por componente). */
typedef struct Quat {
    s16 x;
    s16 y;
    s16 z;
    s16 w;
} Quat;

/* Programa de animación de un ObjDef (ObjDef.anims, 0x10 bytes). */
typedef struct AnimDef {
    s32 classes; /* 0x0: clase de la animación, por bits: la comparan las máscaras del canal (Obj_SetAnim) */
    u16 chance; /* 0x4: umbral acumulado (0–100) para salir al azar cuando acaba la del canal 0 (Obj_UpdateAnim) */
    u8 pad6[0x4];
    u16 numCmds; /* 0xA: palabras del programa */
    s32 *cmds; /* 0xC: órdenes (Anim_Exec) */
} AnimDef;

/* Marco de una subrutina de animación (AnimCmd_Call, 16 bytes). */
typedef struct AnimCall {
    struct AnimOp *ret; /* 0x0: orden a la que vuelve AnimCmd_Return */
    s32 *root; /* 0x4: programa de la animación del canal al llamar (nadie lo lee) */
    s32 *cmds; /* 0x8: programa de la subrutina: los saltos (AnimCmd_Goto, AnimCmd_If) cuentan desde aquí */
    u16 numCmds; /* 0xC: palabras de la subrutina: al pasarse, Obj_UpdateAnim da la animación por acabada */
    u16 padE;
} AnimCall;

/* Condiciones de un disparador (AnimTrigger.flags; 0, libre) */
#define TRIG_BUTTONS      0x1
#define TRIG_EDGE         0x2
#define TRIG_STATE_ALL    0x4
#define TRIG_STATE_NONE   0x8
#define TRIG_REQUEST_ALL  0x10
#define TRIG_REQUEST_NONE 0x20
#define TRIG_SCRIPT_ALL   0x40
#define TRIG_SCRIPT_NONE  0x80

/* Disparador de un canal de animación (0x3C bytes): condiciones de botones del mando (el del jugador que maneja el objeto, o el 0) y de los bits de estado, peticiones y guion del objeto (Obj_CheckAnimTriggers). */
typedef struct AnimTrigger {
    s32 flags; /* 0x0: TRIG_*: condiciones que mira (0, libre) */
    s32 mode; /* 0x4: con 0xC0, los botones cuentan al pulsarlos (flanco) y no mientras se mantienen */
    u32 buttons; /* 0x8: botones que tienen que estar pulsados (PadButtonsPressed) */
    s32 edge; /* 0xC: botones que tienen que acabar de soltarse en este fotograma (alguno antes, ninguno ahora; con
                 TRIG_EDGE y mode & 0xC0) */
    s32 stateAll; /* 0x10: bits de Obj.state que tienen que estar todos */
    s32 stateNone; /* 0x14: bits de Obj.state que no puede tener ninguno */
    s32 requestAll; /* 0x18: lo mismo con Obj.request */
    s32 requestNone; /* 0x1C */
    s32 scriptAll; /* 0x20: lo mismo con Obj.scriptFlags */
    s32 scriptNone; /* 0x24 */
    u16 opArg; /* 0x28: la orden de animación que ejecuta al cumplirse (0x28…0x3B, en el formato de Anim_Exec): su primer
                  argumento; con la orden 0x26 (AnimCmd_GotoB) se hace aquí mismo el salto a esa orden del programa */
    u8 pad2A;
    u8 type; /* 0x2B: número de la orden (0x38, AnimCmd_Call, no hace nada) */
    u8 pad2C[0x10];
} AnimTrigger;

typedef struct AnimOpBytes {
    u8 a; /* 0x0: primer argumento corto (selector de la orden, número de variable…) */
    u8 b; /* 0x1: segundo argumento corto */
    u8 varMask; /* 0x2: argumentos que son número de variable (bit i − 1, el argumento i). No se lee por su nombre: Anim_Exec
                   lo saca de la palabra (`(h.flags >> 16) & 0xFF`) y lo pasa a la orden, que lo da a Anim_EvalArg */
    u8 op; /* 0x3: número de la orden (índice de g_AnimCmds) */
} AnimOpBytes;

typedef union AnimOpHead {
    s32 flags; /* la palabra entera: banderas de la orden (AnimCmd_SetSpeed, _Move, _SetPartKinds) */
    u16 w; /* primer argumento de 16 bits (número de variable, mensaje, destino…) */
    AnimOpBytes b;
} AnimOpHead;

/* Una orden del programa de animación tal como la recibe su función de g_AnimCmds (Anim_Exec): la palabra de cabecera
 * y sus argumentos de 32 bits. Cada orden es de 4 + 4·n bytes y devuelve el puntero a la siguiente. Un argumento cuyo
 * bit está en varMask es el número de una variable del objeto (Anim_EvalArg). Algunas órdenes leen la cabecera
 * entera como banderas (`h.flags`) o sus dos bytes bajos como un u16 (`h.w`). */
typedef struct AnimOp {
    AnimOpHead h; /* 0x0 */
    s32 arg[7]; /* 0x4: argumentos de 32 bits */
} AnimOp;

/* La orden que sigue a una con n argumentos. */
#define ANIM_NEXT(op, n) ((AnimOp *) &(op)->arg[n])

/* Desplazamiento empaquetado de un fotograma de animación. */
typedef struct PoseVec {
    s32 x : 10;
    s32 y : 11;
    s32 z : 10;
} PoseVec;

/* Fotograma de una animación de un modelo sin esqueleto (0x18 bytes). */
typedef struct VertFrame {
    u8 pad0[0x2];
    u16 dataOff; /* 0x2: sus datos, en palabras desde VertAnim.data (0xFFFF, ninguno) */
    PoseVec motion; /* 0x4: lo que avanza el objeto en el fotograma (Obj_ApplyAnimMotion) */
    u8 pad8[0x8];
    s16 rot[3]; /* 0x10: giro de la raíz (Obj_Move lo suma al del objeto) */
    u8 pad16[0x2];
} VertFrame;

/* Animación de pose de un modelo sin esqueleto (ObjDef.vertAnims, 16 bytes): la monta ObjDef_RelocVerts a partir del
 * archivo de ObjDef.vertFile; la elige RenderObj.sel[].anim y AnimCmd_Frame avanza por sus fotogramas. */
typedef struct VertAnim {
    s16 unused0; /* 0x0: -1 al cargar (ObjDef_RelocVerts); nadie lo lee */
    s16 unused2; /* 0x2: -1 al cargar, igual; nadie lo lee */
    u16 numFrames; /* 0x4: fotogramas (0, la animación no existe: AnimCmd_Frame para el juego con Fatal_ShowCode(1, 0x100)) */
    u8 pad6[0x2];
    VertFrame *frames; /* 0x8 */
    u8 *data; /* 0xC: lo que sigue a los fotogramas en el archivo; el u16 de +2 de cada fotograma cuenta en palabras desde
                 aquí (0xFFFF, ninguno) */
} VertAnim;

/* Cabecera del archivo de ObjDef.vertFile (ObjDef_RelocVerts): detrás, desde +0x58, las animaciones de pose una tras
 * otra, cada una con su tamaño en bytes (s32), su número de fotogramas (u16 en +4) y los fotogramas desde +8. Ningún
 * ObjDef de los 94 .BSD del disco trae uno (vertFile 0 en los 1 183): el formato sale solo del código. */
typedef struct VertFile {
    s32 numAnims; /* 0x0: animaciones de pose (ObjDef.numVertAnims) */
    s32 numVerts; /* 0x4: ObjDef.numVerts */
    SVECTOR extent; /* 0x8: tamaño del modelo por eje (ObjDef.extent; por cómo se usa, un exponente y no el semieje en unidades) */
    SVECTOR unused10; /* 0x10: ObjDef_RelocVerts lo copia a ObjDef.unusedCC, que nadie lee */
    SVECTOR corners[8]; /* 0x18: las esquinas de la caja, sin escalar (ObjDef.corners) */
} VertFile;

/* Una animación del archivo de ObjDef.vertFile: la cabecera de la que ObjDef_RelocVerts saca un VertAnim. */
typedef struct VertAnimFile {
    s32 size; /* 0x0: bytes hasta la siguiente */
    u16 numFrames; /* 0x4 */
    u8 pad6[0x2];
    VertFrame frames[1]; /* 0x8: los fotogramas; detrás, sus datos */
} VertAnimFile;

/* Primer argumento de Obj_Create */
#define CREATE_RENDER 0x1 /* con RenderObj (0x4 hace lo mismo) */
#define CREATE_PARTS  0x2 /* con tantas piezas (ObjPart) como su ObjDef */
#define SHOT_ROCKET 0x1773 /* EnemyWeapon.kind: dispara cohetes; con otro valor, balas */

/* Fotograma de una animación de un modelo con esqueleto (0x14 bytes). */
typedef struct PoseFrame {
    PoseVec motion; /* 0x0: lo que avanza el objeto en el fotograma (Obj_ApplyAnimMotion) */
    PoseVec root; /* 0x4: desplazamiento de la raíz (RenderObj.rootPos) */
    s16 rot[3]; /* 0x8: giro de la raíz (Obj_Move lo suma al del objeto) */
    u8 blend; /* 0xE: fotogramas hasta el fotograma clave anterior (4 bits bajos) y hasta el siguiente (4 altos) */
    u8 numJoints; /* 0xF: articulaciones de la pose */
    s32 *quats; /* 0x10: cuaterniones comprimidos (Pose_Unpack); NULL si la pose se interpola entre las dos clave */
} PoseFrame;

/* Animación de un modelo con esqueleto (RenderObj.poseAnims). */
typedef struct PoseAnim {
    u8 numFrames; /* 0x0 */
    u8 numJoints; /* 0x1 */
    u8 altModel; /* 0x2: desde 1, el ObjDef.altModels que presta su malla; 0, la del modelo */
    u8 pad3;
    PoseFrame *frames; /* 0x4 */
} PoseAnim;

/* Hueso de un modelo con esqueleto (SceneDef.bones): Skin_TransformBones (asm del SLUS, skin_asm.h) recorre el árbol desde
   ObjDef.bones y lee joint, x, y, z por desplazamiento; el C no los lee. */
typedef struct Bone {
    u16 joint; /* 0x0: articulación: su cuaternión en la pose y su grupo de vértices */
    s16 x; /* 0x2: posición respecto al padre */
    s16 y; /* 0x4 */
    s16 z; /* 0x6 */
    u8 pad8[0x4]; /* 0x8: nadie lo lee; en los 4 323 huesos de los .bsd vale 0xCDCD0000 (memoria sin iniciar de la herramienta) */
    struct Bone *child; /* 0xC: primer hijo (hereda su matriz); NULL, no hay */
    struct Bone *sibling; /* 0x10: hermano siguiente (la matriz del padre); NULL, no hay */
} Bone;

/* Vértices de una malla con esqueleto que siguen a un mismo hueso (SceneDef.skinVertGroups). El C solo los reubica:
   los lee Skin_TransformBones (skin_asm.h), el grupo de índice Bone.joint. */
typedef struct SkinVertGroup {
    SVECTOR *verts; /* 0x0: en SceneDef.skinVerts */
    s32 numVerts; /* 0x4 */
} SkinVertGroup;

/* Los vértices de una malla con esqueleto, por hueso (SceneDef.skinVertSets; ObjDef.skinVerts). */
typedef struct SkinVertSet {
    SkinVertGroup *groups; /* 0x0: en SceneDef.skinVertGroups */
    s32 numGroups; /* 0x4 */
} SkinVertSet;

/* Datos de animación de un modelo con esqueleto (ObjDef.anim, RenderObj.skel): tabla de animaciones por número. */
typedef struct SkelAnim {
    u16 numAnims; /* 0x0: cuántas hay */
    u16 pad2;
    PoseAnim *anims[1]; /* 0x4: de largo variable (0 = no la tiene) */
} SkelAnim;

/* Canal de animación (0x74 bytes; dos en Obj +0x104): el programa de órdenes que corre y sus máscaras. Las cuatro
 * máscaras reparten las clases de animación (AnimCmd_SetMasks pone una clase en una y la quita de las otras). */
typedef struct AnimChan {
    s32 cutMask; /* 0x0: clases que pueden cortar la animación que corre */
    s32 blendMask; /* 0x4: clases que pueden cortarla mezclando la pose (cuatro fotogramas) */
    s32 lockMask; /* 0x8: clases que Obj_SetAnim no arranca ni con el canal libre (chan->anim == 0), salvo forzadas o en blendMask o cutMask (blendMask vuelve a -1 en cada arranque); con una animación en curso, como cualquier clase fuera de las máscaras de corte y mezcla */
    s32 lockMask2; /* 0xC: lo mismo que lockMask */
    AnimDef *anim; /* 0x10: programa en curso (NULL, parado) */
    struct AnimOp *pos; /* 0x14: orden por la que va */
    s16 toFrame; /* 0x18: fotograma de pose hasta el que hay que avanzar antes de seguir con las órdenes (-1, ninguno) */
    s16 animIdx; /* 0x1A: número de la animación en curso (-1, parado) */
    s16 wait; /* 0x1C: fotogramas de espera (AnimCmd_Wait) */
    s16 depth; /* 0x1E: subrutinas abiertas (AnimCmd_Call, cinco como mucho) */
    AnimTrigger *trig; /* 0x20: disparadores del canal (Obj.numTriggers; Obj_Create los reserva detrás del objeto) */
    AnimCall calls[5]; /* 0x24: marcos de las subrutinas abiertas */
} AnimChan;

/* Luz de un objeto (Obj.lights): color y dirección. La función que las usaría está vacía (ObjLights_Stub). */
typedef struct ObjLight {
    SVECTOR color; /* 0x0: orden 24 (AnimCmd_SetLightColor) */
    SVECTOR dir; /* 0x8: orden 25 (AnimCmd_SetLightDir) */
} ObjLight;

/* Impacto de un rayo contra el escenario (World_TraceLine, 0x28 bytes): punto y normal de la superficie. */
typedef struct TraceHit {
    SVECTOR point; /* 0x0 */
    SVECTOR normal; /* 0x8: (0, 0, 0) si no hay superficie: Decal_Add no pone marca */
    SVECTOR v0; /* 0x10: vértices del triángulo */
    SVECTOR v1; /* 0x18 */
    SVECTOR v2; /* 0x20 */
} TraceHit;

/* Acciones del mando (CtlSetAction, CtlActionHeld). */
#define CTL_FIRE     0
#define CTL_JUMP     1
#define CTL_HOLSTER  2 /* guarda el arma (cambio de arma) */
#define CTL_CROUCH   3
#define CTL_ACTION4  4 /* mismo botón que CTL_ACTION, nadie la lee */
#define CTL_ACTION   5 /* usar, recargar */
#define CTL_PAUSE    6
#define CTL_FREE_AIM 7 /* apuntando con arma de tiro a tiro o automática (CMODE_AIM_SINGLE/AUTO), mantenida, centra
                          la mira (Player_CenterCrosshair); en los demás modos de control, según CtlGetAimMode: en el 1,
                          mantenida, recentra el cabeceo; en el 0 y el 2, pulsada, alterna PL_PITCH_LOCK (cabeceo
                          fijo) */
#define CTL_AIM      8

/* Ejes del mando (CtlAxisSetup, CtlDigitalSetup). */
#define AXIS_WALK    0
#define AXIS_STRAFE  1
#define AXIS_PITCH   2
#define AXIS_YAW     3

/* Bits de GameOpts.cheats (trucos conseguidos) y GameOpts.cheatsOn (encendidos en SecretMenu) */
#define CHEAT_DROPS      0x1 /* dos jugadores: los potenciadores que suelta un jugador son al azar y solo valen para su dueño */
#define CHEAT_TAF        0x2 /* texturas alternativas (g_TafVariant) */
#define CHEAT_ALARM      0x4 /* «Temperamental Tocsin»: las alarmas suenan con un sonido al azar y, la mitad de las veces, con tono al azar (Alarm_Create) */
#define CHEAT_WIREFRAME  0x8 /* escenario sin relleno (g_TspDebugDraw) */
#define CHEAT_RAPID_FIRE 0x10
#define CHEAT_RICOCHET   0x20 /* los disparos rebotan */
#define CHEAT_AMMO       0x40 /* munición infinita */
#define CHEAT_INVINCIBLE 0x80

/* Bits de Obj.flags y Obj.collideMask. */
#define OBJ_PLAYER           0x1 /* su ctl es PlayerCtl */
#define OBJ_CAMERA           0x2
#define OBJ_ACTOR            0x4 /* soldado, perro o el objeto que gira de AnimSpinProp_Create (en C, solo en LEVEL; un programa de animación también puede ponerlo), o proyectil disparado por uno de ellos */
#define OBJ_COLLIDES         0x8 /* choca con las paredes y el suelo */
#define OBJ_ENEMY            0x10 /* soldado */
#define OBJ_GRAVITY          0x20 /* cae */
#define OBJ_DOG              0x40 /* perro */
#define OBJ_BOUNCES          0x80 /* rebota en vez de pararse al chocar */
#define OBJ_PROJECTILE       0x100
#define OBJ_PICKUP           0x200
#define OBJ_PROP             0x400
#define OBJ_ENEMY_SHOT       0x800 /* disparo de un enemigo */
#define OBJ_ANIM_MOTION      0x1000 /* avanza con el movimiento de la animación (Obj_ApplyAnimMotion): enemigos, perros, cámara de la muerte */
#define OBJ_PLAYER_SHOT      0x2000 /* disparo del jugador */
#define OBJ_TARGET           0x4000 /* nombre por uso: en C no la pone nadie (solo los programas de animación, AnimCmd_SetFlags);
                                       chocan con ella el jugador, enemigos, perros, explosiones y objetos del escenario, y un
                                       proyectil del jugador que la alcanza cuenta un acierto, como en un perro o un objeto */
#define OBJ_DELETE_OFFSCREEN 0x8000 /* se borra al pasar offscreenFrames fuera de la vista */
#define OBJ_FIXED_GUN        0x10000 /* ametralladora fija (FixedGun_Create): la mira la trata como un objeto del escenario */
#define OBJ_FROZEN           0x20000 /* sin movimiento ni colisión */
#define OBJ_DELETED          0x80000 /* moribundo (Obj_Delete) */
#define OBJ_BROKEN           0x100000 /* roto (objeto del escenario, prop.c). En el jugador muerto lo pone el programa 6 de animación de su arma (AnimCmd_SetFlags), que arranca un disparador con ST_DIED (research CL3); con él, Player_UpdateDead lo hace reaparecer: en LEVEL enseguida, en LEVEL2P a respawnTime o antes con un botón si el cuerpo acabó su animación */
#define OBJ_EXPLOSION        0x200000
#define OBJ_CULL_DRAW        0x1000000 /* no se dibuja fuera de la vista */
#define OBJ_CULL_POSE        0x2000000 /* no calcula la pose fuera de la vista si ya se vio */
/* 0x4000000: la ponen recogibles, granadas, cohetes y el emisor de DelayedSound; nadie la lee en C ni en el asm del SLUS
   (quizá los programas de animación): sin nombre. */
#define OBJ_SCENE            0x8000000 /* el objeto escena */
#define OBJ_HIT_COUNTED      0x10000000 /* en el jugador, su golpe cuerpo a cuerpo en curso ya se contó (Player_CountMelee; en
                                         LEVEL2P, Obj_Hurt cuenta entonces el acierto); enemigos, perros y objetos del
                                         escenario nacen con él: el proyectil que les da y estalla pasa OBJ2_HIT_COUNTED a
                                         la explosión */
#define OBJ_DEAD             0x20000000 /* muerto (salud a 0; Query_IsDead) */
#define OBJ_CENTER_SOUND     0x40000000 /* sus sonidos no tienen posición */
#define OBJ_GRENADE          0x80000000 /* granada lanzada */

/* Banderas sueltas de los efectos */
#define PUFF_USED    0x1 /* nube de humo o de polvo viva */
#define DECAL_USED   0x1
#define DECAL_DIRTY0 0x2 /* hay que rehacer la primitiva del búfer 0 (Decal_InitPrim) */
#define DECAL_DIRTY1 0x4 /* la del 1 */
#define DEBRIS_USED  0x1 /* se dibuja */
#define DEBRIS_DEAD  0x2

/* Bits de Obj.flags2. */
#define OBJ2_NO_WALLS      0x1 /* atraviesa las paredes (Obj_Move) */
#define OBJ2_NO_TOUCH      0x2 /* no choca con otros objetos (Obj_CollideAll) */
#define OBJ2_BULLET        0x4 /* choca por su trayectoria, no por su volumen */
#define OBJ2_HIT_PENDING   0x8 /* bala: choque ya visto, se resuelve en Obj_CollideAll del mismo fotograma, tras trazar la bala contra los objetos (vuelve a llamar a Projectile_OnCollide) */
#define OBJ2_NO_FLOOR      0x10 /* no se apoya en el suelo */
#define OBJ2_LEAVES_DECAL  0x20 /* bala: deja marca donde da (Decal_Add) */
#define OBJ2_TRACE_WALLS   0x40 /* choca con las paredes por su trayectoria, como las balas */
#define OBJ2_AT_POINT      0x80 /* ocupa un punto de la escena */
#define OBJ2_NO_AIM        0x200 /* la mira no lo ve */
#define OBJ2_SEMITRANS     0x400 /* medio transparente (Player_Draw) */
#define OBJ2_CROUCHED      0x800 /* agachado: para la IA mide la mitad */
#define OBJ2_PLAYER1       0x1000
#define OBJ2_PLAYER2       0x2000
#define OBJ2_BLOCKS_SIGHT  0x4000 /* tapa la vista de la IA (Ai_CanSee) */
#define OBJ2_COUNTS_KILL   0x8000 /* su muerte cuenta como baja */
#define OBJ2_LEAVES_FLOOR  0x10000 /* puede salir de donde hay suelo */
#define OBJ2_DISARMS       0x20000 /* tras golpear, sus piezas dejan de hacerlo (Obj_DisarmParts) */
#define OBJ2_YIELDS_SLOT   0x40000 /* lejos y a la espalda del jugador cuenta como fuera de la vista si hay enemigos
                                       esperando plaza (Obj_InViewDist): enemigos, objetos del escenario, recogibles */
#define OBJ2_FIRST_HIT     0x80000 /* LEVEL: toca los objetos del trayecto del más cercano al más lejano hasta que el onTouch u onDamage de la bala o el onDamage del tocado la paran (Obj_CollideAll); sin ella, todos los que cruza. En LEVEL2P solo pide la distancia a Obj_TraceFromPrev y la bala toca a todos */
#define OBJ2_HIT_COUNTED   0x100000 /* proyectil que ya contó su impacto */
#define OBJ2_STOPS_AT_EDGE 0x200000 /* no baja de un escalón de más de 0x39 */

/* Bits de Obj.state. Los golpes los pone Obj_DefaultOnDamage y los quita Obj_CheckAnimTriggers mientras duran touchMuteFrames (los toques) e invulnFrames (los golpes). */
#define ST_LEFT_GROUND   0x1 /* se quedó sin suelo */
#define ST_BUMPED        0x2 /* chocó con algo; el jugador, cayó desde alto */
#define ST_TARGET_GONE   0x10 /* IA: el objeto perseguido ya no está */
#define ST_HIT_BACK      0x20 /* golpe por detrás */
#define ST_HIT_FRONT     0x40 /* golpe por delante */
#define ST_HIT_ABOVE     0x80 /* de alguien que está más arriba */
#define ST_HIT_BELOW     0x100 /* de alguien que está más abajo */
#define ST_TOUCHED_BACK  0x200 /* una pieza que no golpea le ha tocado por detrás */
#define ST_TOUCHED_FRONT 0x400 /* y por delante */
#define ST_GOT_OFF       0x2000 /* arma fija: nadie subido, y antes sí */
#define ST_DIED          0x4000 /* salud a 0 (Obj_Hurt) */
#define ST_HIT_WALL      0x8000 /* tocó una pared o un borde sin suelo (Obj_Move), o un plano PLANE_WALL sin PLANE_HURTS de
                                     una caja yendo contra él (Obj_Collide) */
#define ST_SNAP_FLOOR    0x10000 /* la cámara se queda a la altura que tiene (Camera_Follow) */
#define ST_RESTARTED     0x20000 /* recién reiniciado (Player_Restart) */
#define ST_HIT_PART9     0x80000 /* el golpe, de una pieza PART_HIT9 */
#define ST_HIT_PART6     0x100000 /* el golpe, de una pieza PART_HIT6 */
#define ST_LANDED_HIT    0x200000 /* una de sus piezas ha golpeado */
#define ST_POINT_REACHED 0x400000 /* IA: punto alcanzado */
#define ST_PATH_START    0x800000 /* IA: principio de la ruta */
#define ST_PATH_END      0x1000000 /* IA: final de la ruta */
#define ST_EDGE          0x80000000 /* se paró en un borde o sin suelo debajo */

/* Clase de una pieza (ObjPart.kind): de 1 a 4 y de 10 a 12, cuánto daño recibe; 5, 6 y 9, la pieza golpea. */
#define PART_NORMAL        1
#define PART_THREE_QUARTER 2 /* recibe 3/4 del daño */
#define PART_HALF          3 /* la mitad */
#define PART_QUARTER       4 /* un cuarto */
#define PART_HIT5          5 /* golpea (culatazo, mordisco) */
#define PART_HIT6          6 /* golpea (ST_HIT_PART6) */
#define PART_OFF           7 /* no choca */
#define PART_SPENT         8 /* golpeaba y ya no (Obj_DisarmParts); solo cuenta contra el tipo 0x1B */
#define PART_HIT9          9 /* golpea (ST_HIT_PART9) */
#define PART_DOUBLE        10 /* recibe el doble */
#define PART_FOURFOLD      11 /* el cuádruple */
#define PART_FATAL         12 /* muere */
#define IS_HIT_PART(t) ((t) == PART_HIT9 || (t) == PART_HIT5 || (t) == PART_HIT6)

/* Bits de Obj.rideFlags */
#define RIDE_ON       0x1 /* encima de la caja de otro (hParent) */
#define RIDE_KEEP     0x2 /* sigue subido aunque no choque con ella */
#define RIDE_JUST_ON  0x4 /* recién subido */
#define RIDE_CARRIES  0x8 /* algo se apoya en él */
#define RIDE_PUSHED   0x10 /* algo lo empuja desde abajo */
#define RIDE_NO_MOVE  0x20 /* no se mueve con el de debajo */

/* Bits de BoxPlane.flags */
#define PLANE_FLOOR   0x1 /* suelo: se puede estar encima */
#define PLANE_WALL    0x2 /* pared: empuja */
#define PLANE_HURTS   0x8 /* hace daño al que la toca */

/* Con qué ha chocado un objeto (Obj_Move, Obj_Collide; lo recibe onCollide). */
#define COLL_FLOOR 0x1 /* aterrizó: venía por el aire y ha llegado al suelo */
#define COLL_WALL  0x2 /* chocó con una pared o se quedó al borde de un vacío */
#define COLL_EDGE  0x80 /* se paró en un borde (OBJ2_STOPS_AT_EDGE) */

/* Bits de Obj.request: peticiones que miran los disparadores de animación del objeto (AnimTrigger.requestAll/requestNone) o su
   onUpdate. Cada clase de objeto usa los suyos. */
#define REQ_FIRE          0x2 /* jugador: disparar (Player_UseWeapon) */
#define REQ_MOVING        0x40 /* en marcha */
#define REQ_IDLE          0x80 /* quieto */
#define REQ_BURST_END     0x1 /* enemigo: ha acabado la ráfaga */
#define REQ_HIT_WALL      0x2 /* ha chocado con una pared */
#define REQ_GRENADE_DIVE  0x20 /* es el más cercano de tres o más a una granada */
#define REQ_GRENADE_NEAR  0x40 /* hay una granada cerca */
#define REQ_GRENADE_GRAB  0x80 /* la tiene a mano */
#define REQ_ALARM         0x100 /* ha saltado una alarma */
#define REQ_ALERTED       0x10000 /* un compañero le avisa (Enemy_AlertStep) */
#define REQ_GUN_RELEASED  0x400 /* arma fija: recién soltada */
#define REQ_GUN_TAKEN     0x4000 /* ocupada */
#define REQ_GRENADE_TOSS  0x1 /* granada: el enemigo la despide sin cogerla */
#define REQ_GRENADE_HELD  0x2 /* pegada a la mano del enemigo */
#define REQ_GRENADE_THROW 0x4 /* la devuelve */
#define REQ_GRENADE_DROP  0x8 /* la suelta */

/* Banderas (h.flags) de algunas órdenes de animación: qué argumentos traen o se saltan */
#define SPEED_NO_X     0x2 /* AnimCmd_SetSpeed y AnimCmd_AddSpeed: sin el tercer argumento */
#define SPEED_KEEP     0x4 /* SetSpeed: no toca speed */
#define SPEED_KEEP_Y   0x8 /* vel.y */
#define SPEED_KEEP_X   0x10 /* vel.x */
/* AnimCmd_SetPartKinds: cada valor (clase, radio, daño) viene en su argumento (_ARG) o es -1 (_BASE: vuelve al
   inicial de la pieza); sin ninguna marca, 0, que no lo cambia (Obj_SetPartKinds). */
#define PARTS_KIND_ARG    0x1
#define PARTS_KIND_BASE   0x2
#define PARTS_RADIUS_ARG  0x4
#define PARTS_RADIUS_BASE 0x8
#define PARTS_DAMAGE_ARG  0x10
#define PARTS_DAMAGE_BASE 0x20

/* Qué consulta AnimCmd_Query y qué cambia AnimCmd_SetOnObj (h.b.a) */
#define QRY_HEALTH        1 /* salud */
#define QRY_SCALE         2 /* escala */
#define QRY_HEIGHT        3 /* altura */
#define QRY_OFFSCREEN     4 /* fotogramas fuera de pantalla antes de borrarse */
#define QRY_TOUCH_MUTE    5 /* Obj.touchMuteFrames */
#define QRY_INVULN        6 /* fotogramas de invulnerabilidad */
#define QRY_OBJ           8 /* el objeto */
#define QRY_DIST          9 /* distancia a él */
#define QRY_DIST_ARG      10 /* distancia al objeto del argumento 2 */
#define QRY_SEES_NEAR     11 /* si lo ve dentro de detectRange (tres cuartos, si el jugador va agachado) */
#define QRY_ANGLE         12 /* ángulo hasta él */
#define QRY_SELF          13 /* el propio objeto */
#define QRY_ANIM          14 /* la animación que se ejecuta */
#define QRY_IN_SIGHTS     15 /* si el jugador le apunta */
#define QRY_SEES          16 /* si lo ve dentro de sightRange (ídem) */
#define QRY_HEARS         17 /* si oye algún sonido cerca */
#define QRY_SEES_IGNORE_OBJS 18 /* como QRY_SEES, con su fovHalf, pero sin los objetos que tapan la vista (OBJ2_BLOCKS_SIGHT) ni el alcance a tres cuartos con el jugador agachado */
#define QRY_BOUND_RADIUS  19 /* Obj.boundRadius */
#define QRY_RADIUS        20 /* Obj.radius */

/* Variables que no se guardan en el objeto: Obj_GetVar las calcula. Índices desde VAR_SYSTEM */
#define VAR_SYSTEM 0x60
#define SYS_PLAYER_BANK     0 /* banco de sonidos del jugador */
#define SYS_PLAYER_FADED    1 /* el jugador está medio transparente */
#define SYS_GOAL            2 /* puntero a Obj.goal */
#define SYS_PLAYER_BEHIND   3 /* el jugador está detrás */
#define SYS_DRAWN           4 /* se dibujó */
#define SYS_PLAYER_WEAPON   5 /* arma del jugador */
#define SYS_PLAYER_ANIM     6 /* animación del jugador */
#define SYS_FIRE_HELD       7 /* el botón de disparo está pulsado */
#define SYS_TALKING         8 /* su voz sigue sonando */
#define SYS_ALARM_POINT     9 /* g_AlarmPoint */
#define SYS_SAVED_POS       10 /* solo se escribe: 0 guarda la posición y otro valor la restaura */
#define SYS_PLAYER_LOW      11 /* el jugador, agachado para la IA */
#define SYS_PLAYER_CROUCHED 12 /* el jugador, agachado */
#define SYS_SOLDIERS_NEAR   13 /* número de soldados vivos cerca */
#define SYS_ALERT_POS       14 /* puntero a g_AlertQueue.pos */
#define SYS_DY_PLAYER       15 /* diferencia de altura con el jugador */
#define SYS_MODEL_ID        16 /* id del modelo */
#define SYS_PLAYER_SEES     17 /* el jugador lo tiene delante y sin paredes por medio */
#define SYS_MISSION         18 /* misión */
#define SYS_LEVEL           19 /* nivel */
#define SYS_GOAL_DIST       20 /* distancia del jugador a Obj.goal */

/* Y los bits: de Obj.flags, de Obj.flags2 y de Obj.varBits */
#define VAR_FLAGS  0x40
#define VAR_FLAGS2 0x80
#define VAR_BITS   0x100

/* Variables de objeto (Obj_GetVar, Obj_SetVar, Obj.vars) que usa el código. Comunes a enemigos y perros */
#define VAR_RANGE_FAR      0x5 /* alcances (Enemy_SetRangeVars) */
#define VAR_RANGE_MID      0x6
#define VAR_RANGE_NEAR     0x7
#define VAR_HIT_PART       0xC /* pieza golpeada */
#define VAR_HEALTH         0xD /* salud en porcentaje; -1, muerto */
#define VAR_HURT_BY        0x18 /* tipo del causante del último daño */

/* Del enemigo */
#define EVAR_AIM           0x8 /* acierto, de EntityDefEnemy.aimSkill */
#define EVAR_WEAPON        0xF /* arma (EnemyWeapon) */
#define EVAR_YAW           0x13 /* rot.y mientras corre la animación */
#define EVAR_FIRE          0x16 /* orden de disparo (EnemyCtl.fireState) */
#define EVAR_ATTACH        0x1A /* piezas a soltar (Enemy_SetAttachments) */
#define EVAR_ATTACH_ARG    0x1B
#define EVAR_HIT_FX        0x1C /* efecto de impacto (Enemy_SpawnHitFx) */

/* Del perro */
#define DVAR_YAW           0xE /* rot.y mientras corre la animación */
#define DVAR_HIT_FX        0x13 /* efecto de impacto */

/* Variables de objeto (Obj.vars) del jugador */
#define PVAR_FIRE          0x1 /* la animación pide disparar o lanzar (Player_UseWeapon); la pieza, en el byte bajo */
#define PVAR_MOVING        0x2 /* anda o corre */
#define PVAR_EMPTY         0x10 /* cargador vacío */
#define PVAR_NEXT_WEAPON   0x11 /* pasar al arma siguiente */

/* Del arma fija */
#define GVAR_WAS_RIDDEN    0x4 /* tenía a alguien subido en el fotograma anterior */
#define GVAR_FIRING        0x5 /* dispara */
#define GVAR_WAIT          0x6 /* fotogramas hasta el disparo siguiente */
#define GVAR_BASE_YAW      0x7 /* rumbo de partida */
#define GVAR_YAW           0x8 /* rot.y mientras corre la animación */
#define GVAR_MANNED        0x9 /* la lleva el jugador */
#define GVAR_WAS_MANNED    0xA /* la llevaba en el fotograma anterior */
#define GVAR_KICK_Z        0xB /* retroceso al disparar */
#define GVAR_KICK_X        0xC
#define GVAR_KICK_Y        0xD

/* Del V2 */
#define V2VAR_FLYING       0x2 /* en vuelo (V2_StartDive) */
#define V2VAR_SMOKE        0x3 /* pone en marcha el humo (1 o 2) */
#define V2VAR_LIGHT        0x4 /* la luz (1 o 2) */
#define V2VAR_BLAST        0x5 /* la explosión (1 o 2) */
#define V2VAR_WOBBLE       0x6 /* fase del balanceo */
#define V2VAR_ROT_X        0x7 /* rotación de partida */
#define V2VAR_ROT_Z        0x8

/* AiBlock.pathMode: cómo se recorre la ruta */
#define PATH_FORWARD 0
#define PATH_BACKWARD 1
#define PATH_PINGPONG 2 /* ida y vuelta */

/* TexAnimDef.mode: cómo se suceden las imágenes */
#define TEXANIM_ONCE 0 /* hasta la última */
#define TEXANIM_SCATTER 1 /* a saltos de 0x17 */
#define TEXANIM_LOOP 2
#define TEXANIM_PINGPONG 3

/* Comparación de AnimCmd_If */
#define CMP_EQ 1
#define CMP_GT 2
#define CMP_LT 3
#define CMP_NE 4

/* AnimCmd_SetMasks: en qué máscara del canal deja la clase */
#define MASK_NONE 0
#define MASK_CUT 1
#define MASK_BLEND 2
#define MASK_LOCK  3 /* a lockMask */
#define MASK_LOCK2 4 /* a lockMask2 */

/* Dato de un punto de la escena que leen y escriben AnimCmd_GetScenePoint y AnimCmd_SetScenePoint */
#define POINT_VAR 1 /* variable de los guiones (ScenePoint.scriptVar) */
#define POINT_ID 2
#define POINT_PARAM 3 /* dato del archivo para los guiones (ScenePoint.scriptParam) */
#define POINT_KIND 4
#define POINT_SIDE 5
#define POINT_USER 6 /* quien lo ocupa */
#define POINT_COVER 7 /* lo que vale como cobertura frente al jugador; 0x7FFD–0x7FFF, no vale */

/* Modo de Level_Exit y lo que deja en g_LevelExitReason */
#define EXIT_ENDED 1 /* lo pide LVL_RELOAD, que nadie enciende; la shell lo trata como superado */
#define EXIT_MENU 2 /* abandonado */
#define EXIT_RESTART 3 /* repetir */
#define EXIT_WON 4
#define REASON_WON 0
#define REASON_MENU 1
#define REASON_RESTART 2
#define REASON_ENDED 3

/* SprPart.state: vida de una imagen de la explosión */
#define SPR_GROWS 3
#define SPR_HOLDS 4
#define SPR_FADES 5
#define SPR_DONE 6

/* Modo de CtlDigitalSetValue y CtlAxisSetScale */
#define SET_BASE 0 /* lo pone y lo guarda como base */
#define SET_ONLY 1 /* lo pone sin tocar la base (CtlAxisApplyCalibration) */
#define SET_RESET 2 /* vuelve a la base */
#define SET_MUL 3 /* la base por el valor */
#define SET_SHR 4 /* la base desplazada */
#define SET_SHL 5

/* EntityDef.klass */
#define ECLASS_NONE 0 /* sin guion */
#define ECLASS_BASE 1 /* solo la cabecera */
#define ECLASS_PROP 2 /* objeto del escenario */
#define ECLASS_ENEMY 3
#define ECLASS_PICKUP 4
#define ECLASS_5 5
#define ECLASS_PROP2 6 /* otro objeto del escenario */

/* Filtro de un registro de mensaje (HandlerReg.filterType): a qué emisor atiende */
#define FILTER_NONE 0 /* cualquiera */
#define FILTER_VAR5 1 /* el que tenga esa variable 5 en su entidad */
#define FILTER_TAG 2 /* el que tenga esa etiqueta */
#define FILTER_WHO 3 /* ese objeto o ese disparador */
#define FILTER_VAR5B 4 /* al entregar, como FILTER_VAR5; al registrar y al quitar se compara como FILTER_WHO. Func_RegisterMsg
                         saca objeto y disparador y deja filterArg en -1 */
#define FILTER_SHARED_TAG 5 /* el que comparta etiqueta con ese */

/* Recogibles de salud (PickupCtl.kind) */
#define HEALTH_CANTEEN 0
#define HEALTH_FIRST_AID 1
#define HEALTH_SURGEON 2

/* EntityDef.var0 de un disparador: su forma */
#define SHAPE_SPHERE 0
#define SHAPE_CYLINDER 1
#define SHAPE_BOX 2

/* EnemyCtl.fireState */
#define EFIRE_NONE 0
#define EFIRE_BURSTS 1 /* a ráfagas */
#define EFIRE_ONCE 2 /* un disparo */
#define EFIRE_AHEAD 3 /* a ráfagas, al frente sin apuntar */
#define EFIRE_ANY_ANGLE 4 /* a ráfagas, aunque no esté de cara */

/* Tipos de entidad (EntityDef.type: hash del nombre) que conoce el código */
#define ETYPE_LEVEL_END 0xD1BA7D1E /* final del nivel */
#define ETYPE_ZONE      0x4D078F23 /* zona de flujo (EntityDefZone) */
#define ETYPE_LADDER    0x3011B913 /* escalera */
#define ETYPE_START     0x8877B646 /* punto del nivel que se busca por su variable 5 */
#define ETYPE_NOTHING   0x271BD574
#define ETYPE_SPAWN     0xFD092133 /* punto de salida de un jugador */

/* Modelos (ObjDef.id: hash del nombre) */
#define MODEL_CAMERA         (-0x341BD67D) /* el de la cámara animada */
#define MODEL_AMMO_BOX       0x69960D1C /* caja de los recogibles */
#define MODEL_GRENADE        0x55A51DAB
#define MODEL_GERMAN_GRENADE 0x61282777
#define MODEL_HELMET         (-0x75ADD6E0) /* casco de soldado (0x8A522920): un tiro en la cabeza lo hace saltar y suena a metal */
#define MODEL_HELMET2        (-0x55E8EB02) /* el otro casco (0xAA1714FE); Enemy_Create lo deja en g_EnemyAltHelmet con MODEL_HELMET */
#define MODEL_PARTS_OWN      0x42A7A5EF /* si el nivel trae ese ObjDef, InitRenderObject reserva 0xB0 bytes más por pieza en
                                              el bloque del modelo, que nadie usa; es también el modelo del RenderObj propio de la pieza de la explosión
                                              (Explosion_Create) */

/* Contadores de PSY-Q (libapi) */
#define RCntCNT0 0xF2000000
#define RCntCNT1 0xF2000001
#define RCntCNT2 0xF2000002
#define RCntCNT3 0xF2000003

/* Una medida de la vista de LEVEL2P: `full` con la pantalla propia del puerto nativo (vistas de 240 líneas, como las
   de LEVEL), `half` en el original (de 120). */
#ifdef PORT
#define VIEW_H2(full, half) (port_fullview() ? (full) : (half))
#else
#define VIEW_H2(full, half) (half)
#endif

/* Las ranuras de arma del jugador de un PlayerCtl: en LEVEL2P, con un juego de armas por jugador (puerto nativo,
   src/level/port_wset.h), las del jugador 2 son otras; en el original, g_SlotWeapons y g_SlotCount para los dos. */
#if defined(PORT) && defined(LEVEL2P)
extern u8 g_PortSlotWeapons2[];
extern s32 g_PortSlotCount2;
extern s32 g_PortTwoSets;
#define SLOTS(c) ((g_PortTwoSets && (c)->pad != 0) ? g_PortSlotWeapons2 : g_SlotWeapons)
#define NSLOTS(c) ((g_PortTwoSets && (c)->pad != 0) ? g_PortSlotCount2 : g_SlotCount)
#else
#define SLOTS(c) g_SlotWeapons
#define NSLOTS(c) g_SlotCount
#endif

/* Dato imposible y fallo sin remedio: paran en el depurador */
#ifdef PORT
/* Panorámico del puerto nativo: 1 si está puesto (port/crates/moh/src/gfx.rs). */
s32 port_widescreen(void);
/* Retrazados que aún tiene que durar la pantalla de carga (port/crates/moh/src/extras.rs). */
s32 port_load_hold(void);
/* Pantalla propia en LEVEL2P (en red, o MOH_FULLVIEW=1): cada vista se dibuja a pantalla completa, 512 × 240, la del
   jugador 1 en (0, 0) y la del 2 en (0, 240), y el motor enseña solo una (port/crates/moh/src/gfx.rs). */
s32 port_fullview(void);
void port_fullview_shown(void);
s32 port_fullview_player(void);
/* Distancia de dibujo del escenario (port/crates/moh/src/extras.rs): el plano lejano para recortar los compartimentos. */
s32 port_world_far(s32 far);
/* Margen de vista (port/crates/moh/src/extras.rs): los píxeles que se dibujan más allá de los bordes de la pantalla en
   X (`axis` 0) o en Y (1), para la mira inmediata del ratón; 0 sin él. */
s32 port_view_margin(s32 axis);
/* Recorte cercano (port/crates/moh/src/game/comp.rs): 1 si está puesto; un triángulo de un modelo rígido recortado y
   enlazado en `ot`, que devuelve por dónde siguen las primitivas. */
s32 port_near_clip(void);
s32 port_sky_smooth(void);
/* Las primitivas de `p` son 2D en píxeles fijos: la tarjeta no busca sus vértices entre los del GTE (gfx.rs). */
void port_gfx_plain(void *p, u32 bytes);
/* Las primitivas de `p` son del HUD pero con la X proyectada por el GTE, que en panorámico ya la estrecha (gfx.rs). */
void port_gfx_gte_hud(void *p, u32 bytes);
void port_flash_light(MATRIX *cam, SVECTOR *pos);
void *port_near_model_tri(void *prim, void *end, void *verts, void *tri, u32 *cols, u32 *ot);
void port_assert_fail(const char *file, s32 line);
#define ASSERT_FAIL() port_assert_fail(__FILE__, __LINE__)
#define FATAL_STOP() port_assert_fail(__FILE__, __LINE__)
#else
#define ASSERT_FAIL() __asm__ volatile("break 0, 1023")
#define FATAL_STOP() __asm__ volatile("break 0")
#endif

/* Bits de g_LevelFlags (Level_Run) */
#define LVL_EXIT_RESTART 0x1 /* saldría con Level_Exit(3); nadie lo enciende */
#define LVL_RESPAWN      0x2 /* vida nueva sin recargar (Level_Respawn) */
#define LVL_WON          0x4 /* nivel superado: Level_Exit(4) */
#define LVL_RELOAD       0x8 /* saldría con Level_Exit(1); nadie lo enciende */
#define LVL_EXIT_WON     0x10 /* saldría con Level_Exit(4); nadie lo enciende (ganar va por LVL_WON) */
#define LVL_QUIT         0x20 /* fuera del overlay: se acabó el bucle */
#define LVL_EXIT_MENU    0x40 /* vuelve a los menús: Level_Exit(2) */
#define LVL_EXIT_MENU2   0x80 /* lo mismo que LVL_EXIT_MENU; nadie lo enciende */
#define LVL_LOADED       0x100 /* solo se borra (InitLevel) */
#define LVL_RESPAWN_P1   0x200 /* con LVL_RESPAWN, el jugador 1 */
#define LVL_RESPAWN_P2   0x400 /* el jugador 2 */
#define LVL_EXITS (LVL_EXIT_RESTART | LVL_EXIT_WON | LVL_QUIT | LVL_EXIT_MENU | LVL_EXIT_MENU2)

/* Bits de AiBlock.modes: los comportamientos que corre Ai_Step */
#define AI_CHASE       0x1 /* persigue a targetObj (Ai_Chase) */
#define AI_PATH        0x2 /* sigue una ruta (Ai_FollowPath) */
#define AI_WALLS       0x4 /* bordea las paredes (Ai_AvoidWalls) */
#define AI_UNUSED400   0x400 /* solo se borra */
#define AI_SCENE_POINT 0x800 /* va a un punto de la escena (Ai_GoToScenePoint) */
#define AI_POINT       0x1000 /* va a goalPoint (Ai_GoToPoint) */
#define AI_CHASE2      0x4000 /* Ai_Chase de espaldas: le da la espalda a targetObj */
#define AI_MOVES (AI_CHASE | AI_PATH | AI_UNUSED400 | AI_SCENE_POINT | AI_POINT | AI_CHASE2) /* los que mueven (Ai_ClearMoveFlags) */

/* Bits de AiBlock.status: resultado del paso */
#define AIS_TURN_PLUS  0x1 /* gira sumando a rot.y */
#define AIS_TURN_MINUS 0x2 /* restando */
#define AIS_WALL_AHEAD 0x4
#define AIS_WALL_SIDE1 0x8 /* pared a un lado (walls.hit[1]) */
#define AIS_WALL_SIDE2 0x10 /* al otro (walls.hit[2]) */
#define AIS_TURNED_OBJ 0x20 /* girado al chocar con un objeto */

/* Clases de potenciador (dos jugadores); las de 0 a 2 son salud, munición y lo que suelta un jugador al morir. */
#define POWER_FIRE_RATE   3 /* dispara más deprisa */
#define POWER_ACHILLES    4 /* solo le hace daño un punto débil */
#define POWER_RICOCHET    5 /* sus balas rebotan */
#define POWER_DAMAGE_UP   6 /* hace más daño */
#define POWER_DAMAGE_DOWN 7 /* el rival hace menos */
#define POWER_AIR         8 /* cae despacio */
#define POWER_SWAP_AMMO   9 /* cambia su munición por la del rival donde este tiene más */
#define POWER_FREEZE      10 /* el rival no anda */
#define POWER_SLOW        11 /* el rival anda despacio */
#define POWER_REVERSE     12 /* controles del rival al revés */
#define POWER_RANDOM      13 /* controles del rival al azar */
#define POWER_FORCE       14 /* una fuerza empuja al rival */
#define POWER_BLINK       15 /* se transporta a un punto de salida */
#define POWER_BIT(kind) (1 << (kind)) /* bit de PlayerCtl.powerFlags */

/* Tipos de objeto (Obj.type, ObjDef.type). */
#define TYPE_NONE          0x0
#define TYPE_PLAYER        0x1
#define TYPE_CAMERA        0x2
#define TYPE_SCENE         0x3
#define TYPE_ALARM         0x20
#define TYPE_PARTICLES     0x23 /* emisores de chispas y ráfagas */
#define TYPE_EXPLOSION     0x31 /* explosión o restos */
#define TYPE_FADE          0x32 /* fundido de pantalla */
#define TYPE_LADDER        0x4C
#define TYPE_PICKUP        0x65
#define TYPE_DELAYED_SOUND 0x66
#define TYPE_ROCKET        0x13F1
#define TYPE_GRENADE       0x13F3
#define TYPE_ENEMY_BULLET  0x13F4
#define TYPE_BULLET        0x13F6
#define TYPE_PELLET        0x13F7
#define TYPE_SOLDIER       0x1402
#define TYPE_DOG           0x1405
#define TYPE_SMOKE         0x1644
#define TYPE_PROP          0x1770
#define TYPE_SPIN_PROP     0x1771
#define TYPE_FIXED_GUN     0x1772
#define TYPE_V2            0x1774
#define TYPE_ANIM_PROP     0x1775
#define TYPE_SOLID_PROP    0x1776
#define TYPE_BOX           0x1777 /* caja sin modelo que recibe daño */
#define TYPE_BREAKABLE     0x1778 /* objeto del escenario de Prop_Create que no choca con nada (collideMask 0, OBJ2_NO_TOUCH, sin onTouch): en el C, nada lo golpea; el nombre no tiene fuente */
#define TYPE_BOX_GHOST     0x1779 /* TYPE_BOX con la que no se choca */
#define TYPE_BOX2          0x177A
#define IS_PROJECTILE(o) ((o)->type >= 0x13F0 && (o)->type < 0x13FA) /* los tipos de proyectil, 0x13F0 a 0x13F9 */

/* El objeto genérico del juego. La cabeza de la lista es la cámara
   (g_pCameraObj; en LEVEL2P, g_pCameraObj y g_pCameraObj2) y el jugador es g_pPlayerObj.
   Obj_Create lo reserva con sus bloques a continuación (ctl, modelo, piezas) y lo da de alta en g_ObjectTable; lo
   enlaza en g_pObjectList quien lo crea (ObjList_InsertAfterCamera, ObjList_Append);
   Obj_UpdateAll lo recorre cada fotograma (padre antes que hijo, onUpdate, Obj_Move, matriz) y Obj_Delete lo
   marca para el barrido de Handle_DeleteMarked. */
typedef struct Obj {
    s32 handle; /* 0x0: su handle (Handle_Register): índice en g_ObjectTable y generación */
    struct Obj *next; /* 0x4: siguiente en g_pObjectList */
    u32 type; /* 0x8: tipo de objeto (TYPE_*); soldados y perros (TYPE_SOLDIER, TYPE_DOG) salen del montón de enemigos (Obj_Create: EnemyObjPool_Alloc; en LEVEL2P no se crean) */
    u32 flags; /* 0xC: OBJ_* */
    s32 flags2; /* 0x10: OBJ2_* */
    s32 collideMask; /* 0x14: máscara de colisión: bits de `flags` de los objetos contra los que choca o a los que golpea */
    s32 rideFlags; /* 0x18: RIDE_*: apoyo sobre otro objeto (Obj_Collide; Obj_UpdateAll lo suelta si deja de apoyarse) */
    struct Entity *entity; /* 0x1C: entidad de la escena de la que salió (SpawnEntity, SpawnEntityPickup); NULL en lo que sueltan los enemigos (Pickup_Drop) */
    u8 scriptBytes[8]; /* 0x20: banderas del guion del objeto (Script_FlagAddr; las de la entidad, en EntityDef.scriptFlags) */
    s32 updateStamp; /* 0x28: g_ObjUpdateStamp de su última actualización */
    s32 hParent; /* 0x2C: handle del objeto del que cuelga: se mueve y gira con él */
    s32 hAttach; /* 0x30: handle del objeto a cuya articulación va pegado */
    s8 attachJoint; /* 0x34: articulación de hAttach */
    s8 instance; /* 0x35: número de instancia dentro de su tipo (Obj_FindByType): para lo que es del jugador, su mando; para lo demás, un contador */
    u16 numParts; /* 0x36 */
    s32 state; /* 0x38: ST_* */
    s32 request; /* 0x3C: REQ_*: peticiones a la animación y a otros objetos */
    s32 scriptFlags; /* 0x40: bits que enciende el guion (instrucción 3, Obj_SetScriptFlags) y que miran los disparadores de animación (AnimTrigger.scriptAll, scriptNone) */
    s32 touchMuteFrames; /* 0x44: fotogramas en que los toques no cuentan: mientras es mayor que 0, Obj_CheckAnimTriggers borra ST_TOUCHED_BACK y ST_TOUCHED_FRONT de `state` y lo baja; lo fija AnimCmd_SetOnObj (QRY_TOUCH_MUTE) */
    s32 invulnFrames; /* 0x48: fotogramas de invulnerabilidad: mientras es mayor que 0, Obj_Hurt no resta salud y Obj_CheckAnimTriggers borra los ST_HIT_* de `state` y lo baja */
    s32 vars[40]; /* 0x4C: las variables del objeto (Obj_SetVar, Obj_GetVar; las órdenes de animación las leen y escriben por
                     número). Comunes: 0xD la salud en porcentaje (-1, muerto). En el enemigo: 5–7 alcances (Enemy_SetRangeVars),
                     0xB, 0x10, 0x22–0x26 de su definición, 0xC pieza golpeada, 0xF arma (EnemyWeapon), 0x13 giro guardado,
                     0x16 orden de disparo (EnemyCtl.fireState), 0x18 tipo del causante del último daño, 0x1A/0x1B piezas a soltar
                     (Enemy_SetAttachments), 0x1C efecto de impacto (Enemy_SpawnHitFx); 0x1F en el 0x1405, la variable 5 de su entidad */
    s32 varBits[1]; /* 0xEC: variables de un bit (índices desde 0x100 de Obj_SetVar y Obj_GetVar) */
    s32 maxHealth; /* 0xF0: salud máxima (16.16) */
    s32 health; /* 0xF4: salud; el guion la ve como porcentaje (propiedad 0xD) */
    s32 damage; /* 0xF8: daño que hace el objeto entero (cuando el golpe no viene de una pieza) */
    s32 soundVoice; /* 0xFC: voz del último sonido 3D que lanzó su programa de animación (AnimCmd_PlaySound; los planos, con `b & 3`, no se apuntan); Obj_GetVar(VAR_SYSTEM + SYS_TALKING) dice si esa voz sigue sonando */
    struct RenderObj *render; /* 0x100: objeto de dibujo (InitRenderObject / FreeRenderObject) */
    AnimChan chan[2]; /* 0x104: canales de animación: el 0 es el principal (al acabar elige otra al azar y sus disparadores salen del ObjDef), el 1 va
                         aparte (AnimCmd_SetAnim1) */
    u32 numTriggers; /* 0x1EC: número de disparadores de cada canal de animación */
    Vec3 move; /* 0x1F0: desplazamiento pendiente del fotograma, 16.16 (lo aplica Obj_Move) */
    s32 accel; /* 0x1FC: aceleración: Obj_Move la suma a `speed` cada fotograma, hasta `maxSpeed` */
    s32 speed; /* 0x200: velocidad de avance (16.16): cada fotograma pasa a velZ; la ponen el mando del jugador, las órdenes de animación, Obj_Move con accel y los proyectiles (la IA frena con velScale, no con esta) */
    s32 maxSpeed; /* 0x204: tope de `speed` cuando hay aceleración */
    s32 floorY; /* 0x208: altura del suelo bajo el objeto (la pone Obj_Move) */
    Vec3 pos; /* 0x20C */
    Vec3 vel; /* 0x218: velocidad en los ejes del objeto (16.16): x lateral; y vertical (en el aire, onGround 0 y OBJ_GRAVITY, la
                 gravedad le suma 0x20000 por fotograma, hasta 0x4B0000; con PL_CHEAT_JUMP en LEVEL o el potenciador
                 AIR en LEVEL2P, 0x2000 hasta 0x4B000); z de avance (copia de `speed` de este fotograma) */
    s32 velScale; /* 0x224: factor de la velocidad (0x10000 = 1): Obj_Move multiplica por él velX/Y/Z */
    Vec3 rot; /* 0x228: ángulos, 16.16 */
    Vec3 spin; /* 0x234: giro por fotograma (16.16): Obj_Move lo suma a rot; lo ponen las órdenes de animación 34 y 35, la puntería del jugador, Ai_AvoidWalls y los proyectiles (AnimSpinProp_Update lo copia de las variables 3–5) */
    Vec3 modelRot; /* 0x240: giro que la animación acumula en el jugador (TYPE_PLAYER, Obj_Move) en vez de en rot; Gte_SetPlayerMatrix lo suma al dibujar su modelo */
    Vec3 knock; /* 0x24C: nadie lo lee: Obj_InitDefaults lo pone a 0 y Player_Update lo divide entre 2 en los fotogramas pares
                   del empujón (el que se suma es PlayerCtl.knock, que no se amortigua: el original divide este) */
    Vec3 prevPos; /* 0x258: pos del fotograma anterior */
    Vec3 prevRot; /* 0x264: rot del fotograma anterior */
    Vec3 scale; /* 0x270: escala, 4.12 << 4 */
    u16 animStepX; /* 0x27C: desplazamiento del último fotograma de animación en ejes del objeto, ya escalado por velScale
                      (Obj_ApplyAnimMotion); Obj_Collide lo suma a la velocidad para saber hacia dónde va */
    u16 animStepY; /* 0x27E */
    u16 animStepZ; /* 0x280 */
    u8 pad282[0x2];
    s32 onGround; /* 0x284: distinto de 0, apoyado en el suelo (Obj_LeaveGround lo pone a 0; solo así salta el jugador) */
    s32 side; /* 0x288: lado: 1 o -1; multiplica el desplazamiento lateral de la cámara y, si queda negativo, el objeto gira 180 grados y vuelve a 1 */
    s32 sidePrev; /* 0x28C: el lado del fotograma anterior */
    s32 offscreenLeft; /* 0x290: fotogramas que le quedan fuera de vista: con flags & 0x8000, Obj_DrawAll lo borra cuando llega a 0 (si ya se vio alguna vez) */
    s32 offscreenFrames; /* 0x294: valor con el que se recarga offscreenLeft cada vez que se dibuja */
    s32 seen; /* 0x298: distinto de 0 si se ha visto alguna vez: lo ponen Obj_DrawModel (solo con OBJ_DELETE_OFFSCREEN y algo dibujado) y BoxProp_Draw, y Obj_InViewDist lo fuerza en un objeto que cede su sitio (OBJ2_YIELDS_SLOT), para que se borre */
    s32 drawn; /* 0x29C: resultado del último dibujo: distinto de 0 si Obj_DrawModel puso algún triángulo */
    u8 ambient[4]; /* 0x2A0: color de la luz ambiente (0x40 al crearlo; orden de animación 26). Obj_ApplyLights la pasa
                      con las tres luces a ObjLights_Stub, que está vacía */
    ObjLight lights[3]; /* 0x2A4: las tres luces (órdenes 24 y 25); al crearlo la primera es (0x80, 0x80, 0x80) y (0x1000, 0x1000,
                    0x1000) y el resto 0 */
    s32 height; /* 0x2D4: altura de choque (16.16): el centro está en pos.y − height/2 (al que se apunta) y la cabeza en pos.y − height (Ai_HasLineOfSight); en el jugador, PlayerCtl.standHeight o 0x500000 agachado */
    SVECTOR boundLocal; /* 0x2D8: centro de la esfera de límites en coordenadas del modelo */
    SVECTOR bound; /* 0x2E0: centro de la esfera de límites en el mundo (Obj_UpdateBounds; lo usa Obj_BoundsInView con boundRadius) */
    u16 boundRadius; /* 0x2E8: radio de su esfera (`bound`): medio lado mayor del modelo + 15, que en uno casi cúbico no cubre las esquinas (el jugador, 200) */
    s16 boundJoint; /* 0x2EA: articulación que hace de centro de la esfera de límites; -1, el centro del modelo */
    s16 radius; /* 0x2EC: radio de choque con las paredes del escenario (Obj_SlideOnWalls, como columna) y con otros objetos en Player_OnTouch */
    u16 numPlanes; /* 0x2EE: caras de su caja de choque (6: Obj_SetBoxFromPoints; 0, sin caja): Obj_TraceLine y Obj_Collide recorren planes */
    SVECTOR boxLo; /* 0x2F0: esquinas de la caja de choque, con el margen (Obj_SetBoxFromPoints): Obj_Collide mira si lo que
                      choca está por encima de boxLo.vy */
    SVECTOR boxHi; /* 0x2F8: nadie la lee */
    BoxPlane *planes; /* 0x300: planos de la caja de choque */
    struct ObjPart *parts; /* 0x304 */
    SVec3 partsMin; /* 0x308: caja que envuelve las piezas de choque (Obj_CalcPartsBox, Obj_CalcHitPoints): mínimo; Obj_UpdateBounds
                      la deja abierta (mínimo −0x7FFF, máximo 0x7FFF) */
    SVec3 partsMax; /* 0x30E: máximo */
    s32 partHitDepth; /* 0x314: medida del último choque con una pieza (nadie la lee): en Obj_RayParts, d² − r² (≤ 0) si el
                         origen del rayo ya estaba dentro o r² si la corta; en Obj_PartsTouch, cuánto se meten las dos
                         esferas (r² − d²) */
    TraceHit trace; /* 0x318: impacto del último World_TraceLine del objeto (Obj_Move, Ai_*, Obj_GetVar): el proyectil deja ahí su
                       marca (Decal_Add) y se pone en su punto */
    MATRIX m; /* 0x340: matriz del objeto en el mundo (Obj_UpdateMatrix, Gte_SetObjMatrix) */
    u8 pad360[0x4];
    SVECTOR hitNormal; /* 0x364: normal de la superficie del último choque (Obj_Move, Projectile_OnTouch): la explosión de un proyectil sale en esa dirección (Explosion_Create) */
    void (*onUpdate)(struct Obj *); /* 0x36C: una vez por fotograma (Obj_UpdateAll) */
    void (*onDraw)(struct Obj *, struct DrawCtx *); /* 0x370: dibujo (Obj_DrawAll lo salta si es NULL); Obj_InitDefaults lo pone a NULL; lo pone la creadora (Obj_DefaultDraw, Enemy_Draw…) o se queda sin dibujo */
    s32 (*onDamage)(struct Obj *, s32, struct Obj *, s32); /* 0x374: onDamage(self, pieza golpeada, causante, pieza del causante) */
    s32 (*onCollide)(struct Obj *, s32); /* 0x378: (obj, banderas) cuando Obj_Move choca */
    s32 (*onTouch)(struct Obj *, struct Obj *); /* 0x37C: onTouch(self, otro): choque con otro objeto; 1 si lo resolvió */
    s32 onUnused; /* 0x380: entre las ranuras de callback; solo Obj_InitDefaults lo pone a 0 */
    void (*onDelete)(struct Obj *); /* 0x384: al borrar; SimpleObjectDeleteHandler u ObjectDeleteHandler */
    void *ctl; /* 0x388: bloque propio de cada clase de objeto (PlayerCtl, CameraCtl, ProjectileCtl…), que su creadora pide a Obj_Create */
    struct AiBlock *ai; /* 0x38C: bloque de IA (AiBlock) de los objetos que se mueven solos; NULL en el resto */
    s32 cell; /* 0x390: celda del suelo en la que está el objeto (la deja Obj_FindFloor; 0xFFFF, ninguna): índice de la lista de volúmenes de entidad de la celda */
    u32 triggerMask; /* 0x394: volúmenes de entidad de su celda dentro de los que está, por bits (Obj_FindTriggers) */
    s32 prevCell; /* 0x398: celda del fotograma anterior, para avisar de las salidas (Obj_UpdateTriggers) */
    s32 prevTriggerMask; /* 0x39C: triggerMask del fotograma anterior (Obj_FindTriggers): Obj_UpdateTriggers avisa de las entradas y
                            salidas de los volúmenes */
    s32 poseStamp; /* 0x3A0: fotograma (g_FrameCount) en que se calculó la pose del esqueleto (Obj_UpdatePose) */
    SVECTOR goal; /* 0x3A4: destino que le fija el guion (instrucción 11, Obj_SetGoal) o su entidad al crearlo: posición */
    SVECTOR goalRot; /* 0x3AC: giro del destino */
    u8 pad3B4[0x8];
#ifdef LEVEL2P
    s32 boundsStamp; /* 0x3BC: g_ObjUpdateStamp de la última Obj_UpdateBounds (que no se repite en el mismo fotograma; Obj_TrackBounds la rehace a los 30) */
#endif
    Vec3 safePos; /* 0x3BC (LEVEL2P 0x3C0): posición a la que Obj_Move devuelve el objeto si el movimiento no es válido */
    s16 wallRadius; /* 0x3C8 (LEVEL2P 0x3CC): radio de choque con las caras de pared (PLANE_WALL) de la caja de otro objeto (Obj_Collide saca a este objeto hasta esa distancia); la IA lo escala con la velocidad desde AiBlock.wallRadius */
    s16 shotWeapon; /* 0x3CA (LEVEL2P 0x3CE): arma del jugador que disparó este proyectil (PlayerCtl.weapon; -1, no es suyo): Obj_Hurt solo cuenta los aciertos de los que no son -1; la explosión lo hereda */
} Obj;

/* Entornos de libgpu (PSY-Q) que lleva dentro el contexto de dibujo. */
typedef struct RECT {
    s16 x; /* 0x0 */
    s16 y; /* 0x2 */
    s16 w; /* 0x4 */
    s16 h; /* 0x6 */
} RECT;

typedef struct DRAWENV {
    RECT clip; /* 0x0: área de recorte */
    s16 ofs[2]; /* 0x8: desplazamiento del dibujo */
    RECT tw; /* 0xC: ventana de textura */
    u16 tpage; /* 0x14 */
    u8 dtd; /* 0x16: tramado */
    s8 dfe; /* 0x17: se puede dibujar en el área que se está mostrando */
    u8 isbg; /* 0x18: borra el fondo al poner el entorno */
    u8 r0; /* 0x19: color de fondo (SceneDef.backR/G/B) */
    u8 g0; /* 0x1A */
    u8 b0; /* 0x1B */
    u32 dr_env[16]; /* 0x1C */
} DRAWENV;

typedef struct DISPENV {
    RECT disp; /* 0x0: área que se muestra */
    RECT screen; /* 0x8 */
    u8 isinter; /* 0x10 */
    u8 isrgb24; /* 0x11 */
    u8 pad0; /* 0x12 */
    u8 pad1; /* 0x13 */
} DISPENV;

/* Un plano del volumen de visión: un punto, la normal (16.16, unitaria) y el término independiente. */
typedef struct Plane {
    Vec3 point; /* 0x0: un punto del plano */
    Vec3 normal; /* 0xC: normal unitaria, hacia dentro del volumen */
    s32 d; /* 0x18: -(normal · punto) (Plane_CalcD) */
} Plane;

/* La vista de la cámara (CameraCtl.view, 0xF0 bytes; View_Init): ojo, mirada y punto lateral en 16.16, la ventana de
   proyección y los planos del volumen de visión, que View_BuildFrustum recalcula cada fotograma. Con ella recortan
   Box_InView (objetos) y el recorrido del árbol del escenario. */
typedef struct View {
    Vec3 eye; /* 0x0: ojo (mundo, 16.16) */
    Vec3 look; /* 0xC: punto de mirada */
    Vec3 up; /* 0x18: vector arriba (0, -1, 0); solo se escribe (Camera_Init) */
    Vec3 side; /* 0x24: punto lateral (CameraCtl.side): con ojo y mirada fija la orientación de la ventana */
    Vec3 ext; /* 0x30: ventana de proyección entera: x, el ancho a lo largo del punto lateral (0x200); y, el alto (0x180; 0xC0 en LEVEL2P). View_BuildFrustum usa la mitad */
    s32 dist; /* 0x3C: distancia del ojo a la ventana: la de proyección (el zoom del jugador) */
    s32 farDist; /* 0x40: distancia de visión (CameraCtl.viewDist): si es mayor que 0 hay plano lejano */
    Plane planes[6]; /* 0x44: 0 el cercano (ojo, adelante), 1 a 4 los laterales (pasan por el ojo), 5 el lejano */
    s32 numPlanes; /* 0xEC: 5, o 6 con el plano lejano */
} View;

/* Volumen de visión con el que Compartment_CullTree prueba las cajas, y la caja del nodo. */
typedef struct CullView {
    Vec3 normal[6]; /* 0x0: normales de los planos de la vista */
    s32 maxY; /* 0x48 */
    s32 maxX; /* 0x4C */
    s32 farDist; /* 0x50 */
    s32 pad[2];
    SVECTOR min; /* 0x5C: caja del nodo */
    SVECTOR max; /* 0x64 */
} CullView;

/* Lo que la cámara pasa al dibujo cada fotograma: Camera_UpdateView lo rellena en CameraCtl.xform y Frame_Begin
   lo copia a g_DrawCtx.cam. */
typedef struct CamXform {
    s32 look[3]; /* 0x0: punto de mirada (mundo, enteros) */
    s32 eye[3]; /* 0xC: ojo */
    s32 twist; /* 0x18: giro sobre el eje de la vista, como el rz de GsRVIEW2 (vp, vr, rz): la parte entera de CameraCtl.twist,
                     siempre 0; el C no lo lee (el alabeo sale de CameraCtl.side) */
    MATRIX m; /* 0x1C: matriz de vista (Camera_BuildMatrix): filas derecha, arriba × 5/8 y adelante, ×2; t = -R·ojo */
} CamXform;

/* El contexto de dibujo: un bloque fijo de `.bss` con el tamaño de pantalla, los entornos de
   dibujo y de pantalla de los dos fotogramas, las dos tablas de ordenación y la vista de la cámara. Frame_Begin lo
   prepara cada fotograma y cada onDraw lo recibe como segundo argumento. Lo que antes eran símbolos sueltos
   dentro del bloque (g_ProjDist, g_DrawEnvs, g_OrderTables, g_ViewMatrix…) son campos suyos y ya no tienen nombre
   propio. */
typedef struct DrawCtx {
    s32 width; /* 0x0: ancho de la pantalla */
    s32 height; /* 0x4: alto de la pantalla (0x1E0, entrelazado) */
    s32 projDist; /* 0x8: distancia de proyección (SetGeomScreen): el zoom del jugador */
    u8 padC[0x4];
    DRAWENV drawEnv[2][2]; /* 0x10: entornos de dibujo, [fotograma][vista]; la vista 1 es la del segundo jugador en pantalla partida (solo se pone en LEVEL2P) */
    DISPENV dispEnv[2]; /* 0x180: entornos de pantalla, uno por fotograma (PutDispEnv al cambiar de búfer) */
    u32 ots[2][0x400]; /* 0x1A8: tablas de ordenación, una por fotograma: 0x200 entradas por vista (la segunda mitad, la del segundo jugador) */
    u8 pad21A8[0x20];
    CamXform cam; /* 0x21C8: mirada, ojo y matriz de vista de la cámara con la que se dibuja (copia de CameraCtl.xform) */
    u32 frame; /* 0x2204: fotograma que se monta, 0 o 1: elige la tabla de ordenación */
    s32 viewW; /* 0x2208: ancho del área visible (0x21C): límite de recorte en pantalla y rectángulo de los fundidos */
    s32 viewH; /* 0x220C: alto del área visible (0xF0; 0x78 en LEVEL2P, media pantalla) */
    u8 pad2210[0x8];
    u32 *ot; /* 0x2218: tabla de ordenación del fotograma */
    s32 bufIdx; /* 0x221C: búfer de dibujo en curso, 0 o 1: elige la copia de cada primitiva guardada (hudIcon, cruz de la mira…); en LEVEL2P, la vista (0 arriba, 1 abajo), que pone Frame_Begin */
} DrawCtx;

/* Un punto de la escena (SceneDef.points, 0x34 bytes): un sitio con posición y orientación al que la IA manda a un
   objeto (cobertura, puesto) y que solo ocupa uno a la vez. Los reparte Ai_FindScenePoint y los usa el
   comportamiento 0x800 (Ai_GoToScenePoint). */
typedef struct ScenePoint {
    s32 scriptVar; /* 0x0: variable de los guiones: la leen AnimCmd_GetScenePoint y la escribe AnimCmd_SetScenePoint (POINT_VAR);
                      0 en los 381 puntos de los .bsd; el código no la usa */
    s32 id; /* 0x4: identificador (Alarm_Start, que llama Level_SetState, busca el último punto con él) */
    s32 scriptParam; /* 0x8: dato del archivo que solo leen los guiones (AnimCmd_GetScenePoint, POINT_PARAM): en los 381 puntos de
                        los .bsd, 100 (283), 1000 (83), 50, 60, 90, 200…; el código no lo usa */
    s32 kind; /* 0xC: clases de objeto que pueden usarlo, por bits (la máscara de Ai_FindScenePoint) */
    s32 side; /* 0x10: lado por el que se entra: 1 y 2, por un lado u otro de su dirección (punto de aproximación a 100 unidades); 4, directo */
    SVECTOR pos; /* 0x14: posición */
    SVECTOR rot; /* 0x1C: giro del que lo ocupa (vy: AnimCmd_SnapToScenePoint lo pone como guiñada del objeto, modo 0 o 2, y lo copia a una variable) */
    SVECTOR dir; /* 0x24: hacia dónde mira el que lo ocupa */
    s32 entity; /* 0x2C: índice de su entidad en la lista de la escena */
    s32 hUser; /* 0x30: handle del objeto que lo ocupa */
} ScenePoint;

/* Sección de puntos de la escena (SceneDef.points). */
typedef struct PointHdr {
    s32 count; /* 0x0 */
    s32 unused4; /* 0x4: nadie lo lee (0 en 77 de los 94 .bsd) */
    ScenePoint points[1]; /* 0x8: de largo variable */
} PointHdr;

/* Cabecera de un VAB (la VabHdr de libsnd). Detrás van 128 programas (16 bytes), los tonos (0x200 bytes por programa) y,
 * en los últimos 0x200 bytes, el tamaño de cada onda en unidades de 8 bytes. */
typedef struct VabHdr {
    s32 form; /* 0x0: 'VABp' */
    s32 ver; /* 0x4 */
    s32 id; /* 0x8 */
    u32 fsize; /* 0xC: tamaño del archivo */
    u16 reserved0; /* 0x10 */
    u16 ps; /* 0x12: nº de programas */
    u16 ts; /* 0x14: nº de tonos */
    s16 vs; /* 0x16: nº de ondas */
    u8 mvol, pan, attr1, attr2; /* 0x18 */
    u32 reserved1; /* 0x1C */
} VabHdr;

/* Tono de un VAB (la VagAtr de libsnd, 0x20 bytes), desde su nota central (+4): SoundBank_TonePitch. */
typedef struct VabTone {
    u8 center; /* 0x0: nota central */
    u8 pad1[0x11];
    u8 vagLo; /* 0x12: número de muestra (desde 1), byte bajo */
    u8 vagHi; /* 0x13 */
    u8 pad14[0xC];
} VabTone;

/* Bits de Voice.flags */
#define VOICE_NOT_3D 0x1 /* sin posición: no cambia con la distancia ni la oye la IA */
#define VOICE_SILENT 0x2 /* no la oyen los enemigos (AnimCmd_Query) */
/* Mensajes de los guiones que manda el código con número fijo (los demás, los guiones entre sí: Func_SendMsg). */
#define MSG_INIT         0    /* al empezar (Msg_Initialize) */
#define MSG_HURT         1    /* le ha dado un proyectil (enemigos, objetos del escenario) */
#define MSG_OFFSCREEN    2    /* a la entidad cuyo objeto se borra por salir de la vista */
#define MSG_REMOVED      0x1A /* el objeto desaparece (UnregisterObjectMessages) */
#define MSG_ALARM        0x2B /* lo emiten los objetos de la entidad del punto donde salta una alarma (Msg_Send) */
#define MSG_PICKUP_15    0x2F /* recogibles de mensaje (MsgPickup_OnTouch): clases 15 a 19 */
#define MSG_PICKUP_16    0x30
#define MSG_PICKUP_17    0x31
#define MSG_TICK         0x59 /* a todos, cada 20 VSync (unas tres veces por segundo) */
#define MSG_PICKUP_18    0x69
#define MSG_PICKUP_19    0x6A
/* Identificadores de grupo de los textos (`id` de Text_Add, Text_RemoveById quita todos los del grupo). */
#define TEXT_ID_PAUSE    1    /* menú de pausa */
#define TEXT_ID_AMMO     2    /* aviso de munición o mensaje del recogible */
#define TEXT_ID_SCORE    3    /* LEVEL2P: marcador del jugador, + pad */
#define TEXT_ID_POWERUP  5    /* LEVEL2P: aviso del potenciador recogido o rechazado */
#define TEXT_ID_POWERUPS 6    /* LEVEL2P: lista de potenciadores activos, + pad */
#define TEXT_ID_NONE     0xFF /* sin grupo (HUD de munición, textos del guion, resultado de LEVEL2P) */
/* Muestras del banco 0 que el código pide con número fijo (el resto lo dan los datos: armas, recogibles, guiones). */
#define SND0_RICOCHET    0x0  /* rebote de bala, de 0 a 6 al azar (Projectile_Sparks; el de la clase 1 de SpawnEffect, de 0 a 3) */
#define SND0_EXPLOSION_A 0x9  /* explosión: una de las dos, al azar (Explosion_PlaySound) */
#define SND0_EXPLOSION_B 0xA
#define SND0_THUNDER     0xB  /* trueno al final de un relámpago (Sky_FillGradientAlt) */
#define SND0_HIT_A       0xC  /* impacto en carne: un proyectil da a un soldado, o al jugador algo que no es un soldado; una de las dos */
#define SND0_HIT_B       0xD
#define SND0_CASING_A    0x10 /* suena un rato después de un disparo (DelayedSound): seguramente el casquillo; una de las dos */
#define SND0_CASING_B    0x11
#define SND0_CLICK       0x13 /* X en la pausa y al saltar una alarma */
#define SND0_FALL_A      0x19 /* LEVEL2P: golpe al caer de una altura (una de las dos) */
#define SND0_FALL_B      0x1A
#define SND0_PAIN_A      0x1B /* queja del jugador herido (30 % de las veces) */
#define SND0_PAIN_B      0x1C
#define SND0_AMMO        0x20 /* munición recogida */
#define SND0_PAUSE_MOVE  0x21 /* cambiar de opción en la pausa */
#define SND0_MELEE       0x22 /* golpe cuerpo a cuerpo (culatazo) */
#define SND0_HELMET      0x23 /* bala que rebota en el casco de un soldado (Enemy_OnDamage) */
#define SND0_HEADSHOT    0x25 /* tiro en la cabeza que le quita lo que lleva y lo mata */
#define SND0_AIR         0x2E /* LEVEL2P: salto con el potenciador de aire, y al caer muerto */
#define SND0_BLINK       0x35 /* LEVEL2P: salto a otro punto de salida con el potenciador */
#define SND0_M9L4_START  0x51 /* al empezar una vida en la misión 9, nivel 4 */

/* Una voz de sonido (g_Voices, 24 entradas de 0x34 bytes): lo que suena en cada voz de la SPU, su dueño y su
   posición para el volumen por distancia (Sound_Play, Sound_PlayOnVoice, Sound_Update). */
typedef struct Voice {
    s32 flags; /* 0x0 */
    s32 obj; /* 0x4: handle del objeto que suena */
    s32 snd; /* 0x8: sonido */
    s16 bank; /* 0xC: banco */
    u8 loop; /* 0xE: en bucle: al acabar la muestra vuelve a sonar (Sound_Update) y no se corta por edad */
    u8 fadeN; /* 0xF: atenuación al empezar (sonido 3D, Sound_Update cada 4 fotogramas): mientras fadeI < fadeN, el volumen
                   por distancia se divide entre fadeN × fadeI; después, entero. Sound_FadeOutObj lo pone a 0 */
    u8 fadeI; /* 0x10: pasos de esa atenuación ya dados */
    u8 fadeOutLen; /* 0x11: fotogramas del apagado pedido (Sound_FadeOutObj; 0xFF al matarla): solo se escribe */
    u8 fadeOut; /* 0x12: apagado en curso: fotogramas que quedan (Sound_FadeOutObj); cada uno quita volumen >> (fadeOut / 7 + 3) y a 0 la mata */
    u8 range; /* 0x13: alcance, 0 a 3: distancia a la que deja de oírse (Sound_DistVolume) */
    s32 volume; /* 0x14: volumen con su variación al azar, `baseVolume` << 7 (8.16; el tope de 255, 0xFF0000, va antes de la variación) */
    s32 baseVolume; /* 0x18: volumen pedido (Sound_Play), para volver a arrancarla */
    s32 volRand; /* 0x1C: variación del volumen al azar */
    s32 pitch; /* 0x20: tono (Sound_StartVoice) */
    s32 pitchRand; /* 0x24: variación del tono al azar */
    u16 age; /* 0x28: fotogramas que lleva sonando */
    u8 pad2A[0x2];
    s16 x; /* 0x2C: posición de la fuente (enteros) */
    s16 y; /* 0x2E */
    s16 z; /* 0x30 */
    u8 pad32[0x2];
} Voice;

/* Un texto en pantalla (g_Texts, 50 entradas; Text_Add los añade, Text_Update los caduca y Text_Draw los dibuja). */
typedef struct TextEntry {
    char *src; /* 0x0: la cadena */
    s16 x; /* 0x4: posición en pantalla de la primera letra */
    s16 y; /* 0x6 */
    u8 r; /* 0x8: color */
    u8 g; /* 0x9 */
    u8 b; /* 0xA */
    u8 f; /* 0xB: distinto de 0, semitransparente */
    s32 c; /* 0xC: fotogramas que le quedan; -1, hasta que lo quiten (Text_RemoveById) */
    s32 fadeTime; /* 0x10: fundido (Text_AddFading): mientras es mayor que 0 se aclara (y baja); a 0, se oscurece; < 0, sin fundido */
    s32 fadeSteps; /* 0x14: pasos que le quedan de aclararse (0x7FFF, sin fin) */
    s32 mask; /* 0x18: vistas en las que sale (bit 0 y bit 1) */
    u8 fadeStep[3]; /* 0x1C: lo que cambia cada componente del color por paso */
    u8 id; /* 0x1F: identificador con el que se quita */
} TextEntry;

/* Sistema de mensajes. Un registro dice «este objeto (o este disparador) atiende este mensaje, con
   este filtro, en este manejador». `g_pHandlerRegTable[mensaje]` es la lista de los registros de cada mensaje y
   los libres cuelgan de `g_pHandlerRegFreeList` (reserva `g_HandlerRegPool`, 1024). `SendMessage` recorre la lista
   y `QueueMessage` copia `handler`, `hObj` y `pTrig` a un evento de `g_EventQueue`. */
typedef struct HandlerReg {
    s32 hObj; /* 0x0: handle del objeto que atiende (0 si es un disparador) */
    struct Entity *pTrig; /* 0x4: disparador que atiende, si no hay objeto */
    s32 filterType; /* 0x8: 0 sin filtro; 1–5, qué se compara al entregar (FilterType en las cadenas) */
    s32 hFilterObj; /* 0xC: handle del objeto del filtro (tipos 3–5) */
    struct Entity *pFilterTrig; /* 0x10: disparador del filtro (tipos 3–5) */
    s32 filterArg; /* 0x14: dato del filtro (tipos 1, 2 y 5; el 4 lo compara, pero Func_RegisterMsg lo deja en -1); -1 al reservar */
    s32 handler; /* 0x18: dirección del código del manejador (guion + HandlerRec.pos, Func_RegisterMsg); pasa al evento */
    s32 script; /* 0x1C: índice del guion que lo apuntó (el tercer argumento de las instrucciones, Func_RegisterMsg); -1 al
                   reservar; pasa al evento y nadie lo lee */
    struct HandlerReg *next; /* 0x20 */
} HandlerReg;

/* A quién se refiere un evento: los objetos y el disparador que nombran las instrucciones del guion (Func_*). */
typedef struct EventWho {
    s32 hObj; /* 0x0: handle del objeto que atiende */
    s32 hSender; /* 0x4: handle del objeto emisor */
    s32 hOther; /* 0x8: handle del tercer objeto (arg3 de SendMessage) */
    struct Entity *pTrig; /* 0xC: disparador que atiende */
    struct Entity *senderTrig; /* 0x10: arg2 de SendMessage (disparador emisor) */
} EventWho;

/* Un evento de g_EventQueue (cola circular de 128): lo que QueueMessage copia de un HandlerReg más el emisor y el
   mensaje. Es también lo que recibe el intérprete de guiones; Msg_SendMessageDirectly monta uno en la pila. */
typedef struct MsgEvent {
    s32 handler; /* 0x0: HandlerReg.handler (en el envío directo, la dirección del manejador en la tabla del nivel) */
    s32 hObj; /* 0x4: handle del objeto que atiende */
    s32 hSender; /* 0x8: handle del objeto emisor */
    s32 hOther; /* 0xC: handle del tercer objeto (arg3 de SendMessage) */
    struct Entity *pTrig; /* 0x10: disparador que atiende */
    struct Entity *senderTrig; /* 0x14: arg2 de SendMessage (disparador emisor) */
    s32 msg; /* 0x18: número de mensaje */
    s32 script; /* 0x1C: HandlerReg.script (no se lee) */
} MsgEvent;

/* Tipos de los valores de los guiones (ScriptVal.type). */
#define T_BYTE 0x9
#define T_INT 0xA
#define T_UINT 0xB
#define T_INT_C 0xC /* enteros con los que no se opera */
#define T_INT_D 0xD
#define T_FLOAT 0xE
#define T_STRING 0xF
#define T_PTR 0x10

/* Un valor de la pila del intérprete de guiones (g_ScriptStack, cima en g_ScriptSP). Script_Run combina los tipos
   de los dos operandos en un u16 (0xA0E = entero con float…). */
typedef struct ScriptVal {
    s32 type; /* 0x0: T_*: 0xA entero con signo, 0xB sin signo, 0xE float, 0xF cadena (strcmp), 0x10 objeto, disparador o puntero a un literal del código; 0xC y 0xD, otros enteros */
    union {
        s32 i;
        u32 u;
        float f;
        char *s;
        u8 *p;
        struct Obj *obj;
        struct Entity *ent;
    } v; /* 0x4 */
} ScriptVal;

/* Color animado de la escena (SceneDef.animColorTab; Scene_UpdateAnimColors). */
typedef struct AnimColor {
    u32 numColors; /* 0x0: colores de la tabla; 0, sin usar */
    u32 *colors; /* 0x4: r, g, b y, en el byte alto, los fotogramas que dura */
    u32 index; /* 0x8: el actual */
    u32 color; /* 0xC: su valor */
    s32 timer; /* 0x10: fotogramas que le quedan */
} AnimColor;

/* Entrada de SceneDef.unused3FC (16 bytes, 20 entradas): LoadScene pone a 0 unusedC y unusedE; nadie más la usa. */
typedef struct SceneUnusedEntry {
    u8 pad0[0xC];
    s16 unusedC; /* 0xC */
    s16 unusedE; /* 0xE */
} SceneUnusedEntry;

/* SCENE_DEF: la cabecera del `.bsd` del nivel, `0x5A4` bytes. La carga `LoadScene`, que guarda su
   dirección en `g_pScene` (la única escritura de ese global en todo el juego, y nadie toma su dirección): el valor del
   global es siempre una `SceneDef *` (el asm del dibujo del SLUS, comp_draw.h, lo lee por su dirección). El nombre es el del original (la gemela de
   Underground imprime «Size Of SCENE_DEF: %ld»). */
typedef struct SceneDef {
    u8 pad0[0x80];
    s32 numFiles; /* 0x80: ficheros de geometría del nivel (nombre de la escena + número): Scene_Create los da de alta */
    s32 numStreamed; /* 0x84: plazas de compartimento (cargados a la vez, un búfer cada una) y cuántos se cargan al empezar */
    s32 firstStreamed; /* 0x88: primer fichero de los que se cargan al empezar (los numStreamed siguientes desde él) */
    u8 pad8C[0xC];
    s32 primPoolSize; /* 0x98: bytes de primitivas por búfer de dibujo (g_PrimPool reserva el doble) */
    u8 pad9C[0x4];
    s32 noBackColor; /* 0xA0: distinto de 0, SetBackColor no pone el color de fondo de la escena; LoadScene pone a 0 unusedB0…unusedB6 */
    u8 padA4[0xC];
    s16 unusedB0; /* 0xB0: LoadScene pone los cuatro (unusedB0…unusedB6) a 0 si noBackColor; nadie los lee, y en los 94 .bsd ya
                       valen 0 */
    s16 unusedB2; /* 0xB2 */
    s16 unusedB4; /* 0xB4 */
    s16 unusedB6; /* 0xB6 */
    u8 padB8[0x14];
    s16 fogDist; /* 0xCC: distancia de la niebla (0, sin niebla) */
    u8 backR; /* 0xCE: color de fondo y de la niebla, rojo */
    u8 backG; /* 0xCF: color de fondo, verde */
    u8 backB; /* 0xD0: color de fondo, azul */
    u8 padD1[0x3];
    s16 fogGray; /* 0xD4: con niebla, distinto de 0: el color lejano (SetFarColor) es gris 0x80 en vez del de fondo */
    u8 padD6[0x2];
    s32 animColors; /* 0xD8: distinto de 0 si la escena tiene colores animados (cuántos, en animColorTab) */
    AnimColor animColorTab[40]; /* 0xDC */
    SceneUnusedEntry unused3FC[20]; /* 0x3FC: LoadScene pone a 0 los dos últimos campos de cada entrada; nadie más la usa */
    struct EntityHdr *entities; /* 0x53C: entidades de la escena; va al bloque del objeto escena (SceneCtl +0) */
    struct PointHdr *points; /* 0x540: puntos de la escena (ScenePoint): el número en +0 y las entradas desde +8; va al bloque del objeto escena */
    PoseAnim *anims; /* 0x544: tabla de animaciones (8 bytes por entrada, con puntero a sus claves); a ella apuntan las listas de ObjDef.anim */
    u32 numAnims; /* 0x548: número de animaciones */
    PoseFrame *animKeys; /* 0x54C: claves de animación (20 bytes, con puntero a sus datos) */
    s32 numAnimKeys; /* 0x550: número de claves */
    s32 *animData; /* 0x554: datos de las claves de animación */
    s32 animDataSize; /* 0x558: tamaño de los datos de animación, en unidades de 8 bytes */
    Bone *bones; /* 0x55C: huesos; a ellos apunta ObjDef.bones (RenderObj.bones) */
    u32 numBones; /* 0x560: número de huesos */
    SkinMesh *skinMeshes; /* 0x564: mallas con esqueleto (8 bytes por entrada, con el número de polígonos y un puntero a skinPolys); a ellas apunta ObjDef.skinMesh */
    u32 numSkinMeshes; /* 0x568: número de mallas con esqueleto */
    SkinPoly *skinPolys; /* 0x56C: polígonos de las mallas con esqueleto */
    s32 numSkinPolys; /* 0x570: número de polígonos */
    SkinVertSet *skinVertSets; /* 0x574: conjuntos de vértices de las mallas con esqueleto (8 bytes: un puntero a skinVertGroups y el número de grupos); a ellos apunta ObjDef.skinVerts */
    u32 numSkinVertSets; /* 0x578: número de conjuntos */
    SkinVertGroup *skinVertGroups; /* 0x57C: grupos de vértices por hueso (8 bytes, con puntero a skinVerts) */
    s32 numSkinVertGroups; /* 0x580: número de grupos */
    SVECTOR *skinVerts; /* 0x584: vértices de las mallas con esqueleto */
    s32 skinVertsSize; /* 0x588: número de vértices (SVECTOR) */
    u8 skyR; /* 0x58C: color del cielo (el degradado de Sky_InitGradient); los tres a 0, no hay degradado */
    u8 skyB; /* 0x58D: azul (Sky_InitGradient lo lleva al azul de setRGB) */
    u8 skyG; /* 0x58E: verde */
    u8 stars; /* 0x58F: distinto de 0, cielo con estrellas; × 256 es la altura mínima a la que se reparten */
    s32 viewDist; /* 0x590: distancia de visión de la cámara (CameraCtl.viewDist); 0 o menos, 0x1194 */
    s16 moonY; /* 0x594: posición de la luna, y; con moonY y moonZ a 0, no hay luna */
    s16 moonZ; /* 0x596: posición de la luna, z */
    s32 *propertySets; /* 0x598: conjuntos de propiedades (LoadPropertySets) */
    struct MsgTable *msgTable; /* 0x59C: tabla de mensajes del nivel (g_pMsgTable): el número en la primera palabra */
    s8 *paths; /* 0x5A0: rutas de la IA (LoadPaths → g_Paths); 0, no hay */
} SceneDef;

/* Conjunto de propiedades: los volúmenes (entidades) que toca una celda de la escena (g_PropertySets). */
typedef struct PropertySet {
    u8 invCount; /* 0x0: 0xFF menos el número de volúmenes */
    u8 pad1;
    s16 ents[1]; /* 0x2: número de entidad de cada volumen */
} PropertySet;

/* Bits de Entity.flags */
#define ENT_SPAWNED 0x1 /* ya tiene objeto (Obj_Delete lo quita) */
#define ENT_DEAD    0x2 /* murió y no vuelve */

/* Entidad de la escena: 8 bytes en la lista de entidades del objeto escena (SceneCtl.entityList), uno
   por cada cosa que el `.bsd` coloca en el nivel. Obj.entity apunta a la suya; un disparador de guion es una
   entidad sin objeto. */
typedef struct Entity {
    s32 flags; /* 0x0: ENT_* */
    struct EntityDef *def; /* 0x4: su definición (EntityDef y, según la clase, EntityDefProp, EntityDefEnemy, EntityDefPickup o EntityDef5) */
} Entity;

/* Definición de una entidad: registro del `.bsd` que Entity_RelocBase reubica. Cabecera común a las seis
   clases (`klass`) hasta +0x58; lo que sigue depende de la clase y lo declaran EntityDefProp (2 y 6), EntityDefEnemy
   (3), EntityDefPickup (4) y EntityDef5 (5); la 1 no tiene más. Las variables 0–5 y 13–18 que el guion lee de una
   entidad (Script_PushVarClass1…6) son estos campos de la cabecera; las 19 y siguientes, los de su clase. */
typedef struct EntityDef {
    u32 type; /* 0x0: tipo (hash): 0x3011B913 escalera (SpawnEntity 0x4C), 0x4D078F23 zona de flujo (CompStream_SetZone), 0xD1BA7D1E pone 0x24 en g_LevelFlags (Entity_OnPlayerEnter) */
    u8 pad4[0x8];
    s32 klass; /* 0xC: clase 1–6 (Script_PushVar, Entity_Spawn, Obj_Delete): 2 y 6 objeto del escenario, 3 enemigo, 4 recogible; 0, sin guion */
    SVECTOR pos; /* 0x10: posición en unidades del mundo (Obj_PlaceAtEntity la pasa a 16.16) */
    SVECTOR rot; /* 0x18: ángulos */
    u8 scriptFlags[8]; /* 0x20: banderas del guion de la entidad (Script_FlagAddr) */
    s16 var0; /* 0x28: variable 0 del guion */
    s16 sizeX; /* 0x2A: ancho de la caja (BoxProp_Create) o radio (Ladder_Create); variable 1 */
    s16 sizeY; /* 0x2C: alto de la caja, o de la escalera; variable 2 */
    s16 sizeZ; /* 0x2E: fondo de la caja; variable 3 */
    u8 var14 : 1; /* 0x30, bit 0: variable 14 del guion (leída como byte) */
    u32 var15 : 1; /* bit 1: variable 15 */
    u32 var16 : 1; /* bit 2: variable 16 */
    u32 respawns : 1; /* bit 3: variable 17; vuelve a salir (Obj_Delete no marca la entidad como muerta); en un recogible, a los `var18`. Obj_Delete y Pickup_Create lo prueban con `& 8` (ENTITYDEF_RESPAWNS) */
    s16 var4; /* 0x32: variable 4 */
    s16 var5; /* 0x34: variable 5; en AnimSpinProp_Create, la variable 1 del objeto */
    s16 var18; /* 0x36: variable 18 */
    u8 *onEnterPlayer; /* 0x38: mensajes que manda el disparador cuando entra un jugador (Trigger_SendEnterPlayer). 0x38…0x44 son offsets en el fichero que Entity_RelocBase pasa a punteros */
    u8 *onLeavePlayer; /* 0x3C: cuando sale un jugador (Trigger_SendLeavePlayer) */
    u8 *onEnterOther; /* 0x40: cuando entra otro objeto (Trigger_SendEnterOther) */
    u8 *onLeaveOther; /* 0x44: cuando sale otro objeto (Trigger_SendLeaveOther) */
    s32 *tags; /* 0x48: lista de etiquetas: [0] número y después una por palabra, ordenadas, con el grupo en los 16 bits
                  altos; Entity_HasTag compara el byte bajo y Entity_ShareTag la palabra entera dentro de un grupo */
    u8 *onAction; /* 0x4C: mensajes que manda cuando el jugador pulsa la acción dentro del volumen o se sube a un arma fija en él
                     (Obj_NotifyTriggers → Trigger_SendAction): [0] número y después uno por palabra */
    u8 *ptr50; /* 0x50: Entity_RelocBase lo reubica; nadie más lo lee */
    s32 script; /* 0x54: guion de un disparador (Script_FindIndex); variable 13 */
} EntityDef;

/* EntityDef.respawns como bit 3 en su sitio: el original prueba la palabra con `& 8`; con el campo solo, gcc lo baja a
   0/1 (o reparte otros registros en Obj_Delete). */
#define ENTITYDEF_RESPAWNS(def) ((def)->respawns << 3)

/* Zona de flujo (tipo 0x4D078F23): un EntityDef que en +0x30 lleva los cuatro compartimentos que deben estar cargados
   mientras el jugador está en ella (CompStream_SetZone). */
typedef struct EntityDefZone {
    u32 type; /* 0x0: EntityDef.type, 0x4D078F23 (ETYPE_ZONE); no se lee por aquí: Entity_OnPlayerEnter lo mira en el EntityDef antes de
                 llamar a CompStream_SetZone */
    u8 pad4[0x2C];
    s16 comps[4]; /* 0x30 */
} EntityDefZone;

/* Clases 2 y 6: objeto del escenario. Entity_Spawn crea el ObjDef de `objDefs[1]`, y SpawnByType va a
   Prop_Create, FixedGun_Create, BoxProp_Create… según su tipo. La 6 solo añade `x6C`. */
typedef struct EntityDefProp {
    EntityDef hdr; /* 0x0 */
    u8 offscreen : 1; /* 0x58, bit 0: variable 19; se borra fuera de pantalla a los `offscreenFrames` */
    u8 x59; /* 0x59: variable 21 */
    u8 x5A; /* 0x5A: variable 24 */
    u8 x5B; /* 0x5B: variable 25 */
    u8 health; /* 0x5C: salud (Obj.health y maxHealth en 16.16: Prop_Create, FixedGun_Create, AnimProp_Create, SolidProp_Create, BoxProp_Create, AnimSpinProp_Create, V2_Create); variable 26 */
    u8 dropAmount; /* 0x5D: cantidad de lo que suelta al romperse (Pickup_DropFromProp); variable 28 */
    s16 offscreenFrames; /* 0x5E: Obj.offscreenFrames; variable 20 */
    u32 *objDefs; /* 0x60: [1] id del ObjDef que se crea (Entity_Spawn → SpawnEntityDef) */
    s32 script; /* 0x64: guion (Script_FindIndex); variable 23 */
    u32 dropKind; /* 0x68: tipo (hash) del recogible que suelta al romperse (Pickup_DropFromProp); variable 27 */
    s32 x6C; /* 0x6C: solo en la clase 6; variable 29 */
} EntityDefProp;

/* Clase 3: enemigo. Entity_Spawn crea el ObjDef de `objDefs[1]` (Enemy_Create; el perro, Dog_Create); los
   bytes de +0x59 a +0x66 son variables 21–40 del guion, sin orden de offset. */
typedef struct EntityDefEnemy {
    EntityDef hdr; /* 0x0 */
    u8 offscreen : 1; /* 0x58, bit 0: variable 19; se borra fuera de pantalla a los `offscreenFrames` */
    u8 x59; /* 0x59: variable 21 */
    u8 x5A; /* 0x5A: variable 29 */
    u8 aimSkill; /* 0x5B: variable 31; Enemy_Create da a la variable 8 del objeto 0x21 (0), 0x64 (2) u 0x43 */
    u8 x5C; /* 0x5C: variable 33; Enemy_Create da a la variable 0x24 del objeto 10 (0), 20 (1), 1000 (2) o 100 */
    u8 x5D; /* 0x5D: variable 37 */
    u8 x5E; /* 0x5E: variable 40; va a la variable 0x10 del objeto (0x1D en un perro: Dog_Create) */
    u8 x5F; /* 0x5F: variable 24 */
    u8 x60; /* 0x60: variable 25 */
    u8 health; /* 0x61: salud (Obj.health en 16.16); variable 26 */
    u8 dropAmount; /* 0x62: cantidad de lo que suelta al morir (Pickup_Drop); variable 28 */
    u8 spread; /* 0x63: dispersión de sus disparos (AiBlock.aimSpread, Enemy_Fire); variable 30 */
    u8 damage; /* 0x64: daño de sus balas (Enemy_Fire → Bullet_Create, en 16.16); variable 32 */
    u8 x65; /* 0x65: variable 35; va a la variable 0x26 del objeto */
    u8 x66; /* 0x66: variable 36; va a la variable 0xB del objeto (30 cuenta como 1) */
    u8 pad67;
    s16 offscreenFrames; /* 0x68: Obj.offscreenFrames; variable 20 */
    s16 fov; /* 0x6A: medio campo de visión en grados (se compara con el desvío respecto al frente): ×11 (unidades de ángulo) a AiBlock.fovHalf; variable 34 */
    s16 detectRange; /* 0x6C: AiBlock.detectRange; variable 38 */
    s16 x6E; /* 0x6E: variable 39; va a la variable 0x22 del objeto (0x1C en un perro: Dog_Create) */
    s16 sightRange; /* 0x70: AiBlock.sightRange (menos de 10 vale 0xAF0) y, entero, la mitad y un tercio, variables 5–7 del objeto; variable 41 */
    u8 pad72[0x2];
    u32 *objDefs; /* 0x74: [0] número; [1] id del ObjDef que se crea (Entity_Spawn); [2] y [3] claves de su equipo (Enemy_Create) */
    s32 script; /* 0x78: guion (Script_FindIndex); variable 23 */
    u32 dropKind; /* 0x7C: tipo (hash) del recogible que suelta al morir (Pickup_Drop, Enemy_UpdateAttachments); variable 27 */
} EntityDefEnemy;

/* Clase 4: recogible. Entity_Spawn crea el objeto con Pickup_CreateForEntity y `kind`; Pickup_Drop y
   Pickup_DropFromProp montan una igual en la pila para lo que sueltan enemigos y objetos. */
typedef struct EntityDefPickup {
    EntityDef hdr; /* 0x0 */
    u32 offscreen : 1; /* 0x58, bit 0: variable 19; se borra fuera de pantalla a los `offscreenFrames`. Palabra en Pickup_Create y Pickup_Drop; Script_PushVarClass4 lo lee como byte (EntityDefProp) */
    u8 x59; /* 0x59: variable 21 */
    u8 x5A; /* 0x5A: variable 24 */
    u8 x5B; /* 0x5B: variable 25 */
    u8 amount; /* 0x5C: cantidad (Pickup_InitAmount); variable 26 */
    u8 pad5D;
    s16 offscreenFrames; /* 0x5E: Obj.offscreenFrames; variable 20 */
    u32 kind; /* 0x60: tipo (hash) del recogible (Entity_Spawn → Pickup_CreateForEntity); variable 22 */
    s32 script; /* 0x64: guion (Script_FindIndex); variable 23 */
} EntityDefPickup;

/* Clase 5: solo un s32 tras la cabecera. */
typedef struct EntityDef5 {
    EntityDef hdr; /* 0x0 */
    s32 x58; /* 0x58: variable 19 */
} EntityDef5;

#ifdef PORT
extern u8 g_PortScratchpad[0x400]; /* puerto nativo: el scratchpad es un búfer normal */
#define SCRATCHPAD(off) ((u32) g_PortScratchpad + (off))
#else
#define SCRATCHPAD(off) (0x1F800000 + (off)) /* memoria rápida de la consola */
#endif

/* El scratchpad de los renderizadores: memoria rápida de la consola en 0x1F800190, que cada
   función de dibujo usa como espacio de trabajo. Esta es la vista de los que dibujan sprites y líneas: bandera del
   GTE, profundidad, las coordenadas de pantalla que deja el GTE y los vectores que se le cargan. El renderizador de
   mallas reutiliza los mismos bytes con otro reparto (MeshScratch). */
typedef struct Scratch190 {
    s32 flag; /* 0x0: bandera del GTE tras la proyección (gte_stflg): negativa o con bits de recorte, no se dibuja */
    u8 pad4[0x4];
    s32 z; /* 0x8: profundidad (gte_stsz) ya con el sesgo de cada renderizador; z >> 4 es el índice en la tabla de ordenación (0…0x1FF) */
    u8 padC[0x20];
    u16 sx0; /* 0x2C: pantalla del primer vértice (SXY0), x */
    u16 sy0; /* 0x2E: pantalla del primer vértice, y */
    s32 sxy1; /* 0x30: pantalla del segundo vértice (x en los 16 bits bajos, y en los altos) */
    s32 sxy2; /* 0x34: pantalla del tercer vértice */
    s32 sxy3; /* 0x38: pantalla del cuarto vértice (segunda proyección) */
    SVECTOR v0; /* 0x3C: vértice que se carga al GTE */
    u8 pad44[0x18];
    SVECTOR vecA; /* 0x5C: vector de trabajo: desplazamiento del sprite a lo largo de la primera fila de la matriz de vista, o primer vértice de gte_ldv3 */
    SVECTOR vecB; /* 0x64: segundo vector de trabajo (segunda fila, o segundo vértice) */
    SVECTOR vecC; /* 0x6C: tercer vector de trabajo */
    u8 pad74[0xC];
    s32 w; /* 0x80: tamaño del sprite de DustPuffs_Draw, ancho */
    s32 h; /* 0x84: alto */
} Scratch190;

/* Triángulo de una malla rígida: uv (con la paleta y la página) e índices de sus tres vértices, 10 bits cada uno. */
typedef struct MeshTri {
    s32 uv0; /* 0x0: u, v y paleta */
    s32 uv1; /* 0x4: u, v y página */
    s32 uv2; /* 0x8: u, v */
    u32 verts; /* 0xC: los tres vértices: bits 0–9, 10–19 y 20–29 */
} MeshTri;

/* Lista de triángulos (RenderObj.tris, trisFirst). */
typedef struct MeshTris {
    s32 num; /* 0x0 */
    MeshTri tri[1]; /* 0x4 */
} MeshTris;

/* La vista que el renderizador de mallas (RenderObj_DrawTris y RenderObj_DrawPartTris) tiene del mismo scratchpad. */
typedef struct MeshScratch {
    s32 flag; /* 0x0: bandera del GTE del triángulo */
    u8 pad4[0x4];
    s32 z; /* 0x8: índice del triángulo en la tabla de ordenación */
    u8 padC[0xC];
    s32 unused18; /* 0x18: RenderObj_DrawTris pone 0xFFFF; nadie lo lee */
    s32 animColors; /* 0x1C: distinto de 0 si la escena tiene colores animados (SceneDef +0xD8) */
    AnimColor *colorTable; /* 0x20: tabla de colores animados de la escena */
    u32 col0; /* 0x24: color del primer vértice; si sus 24 bits bajos son menores que 0x28 es un índice en colorTable */
    u32 col1; /* 0x28: color del segundo vértice */
    u32 col2; /* 0x2C: color del tercer vértice */
    s32 noVertColors; /* 0x30: distinto de 0, sin colores de vértice; siempre 0 */
    s32 zBias; /* 0x34: se suma a la profundidad antes de desplazarla (0) */
    u32 rgbMask; /* 0x38: 0xFFFFFF: separa el color del código de la primitiva */
    u8 pad3C[0x4];
    u32 *otBase; /* 0x40: tabla de ordenación en la que se enlazan los triángulos (la del objeto, o la del fotograma) */
} MeshScratch;

/* Un triángulo de una tira del escenario: tres índices de vértice. */
typedef struct StripTri {
    u16 a, b, c;
} StripTri;

/* El espacio de trabajo del dibujo del escenario, en el scratchpad a continuación de Scratch190 (0x1F800374; lo usan
   Compartment_DrawWire y Decals_Draw, que no cambian de pila). Compartment_Draw (alrededor de Compartment_CullTree),
   Coll_TraceTree y Coll_FloorAt (si se le pide) ponen la pila en 0x1F8003FC, y Obj_FloorHeight en 0x1F8003F8: crece
   hacia abajo, sobre esta zona. */
typedef struct Scratch374 {
    u8 pad0[8];
    s32 depth;   /* 0x08: profundidad del triángulo */
    s32 sz[3];   /* 0x0C: profundidad de cada vértice */
    s32 nearz;   /* 0x18: g_TspNearZ: inl_StripVisible marca los vértices a menos de nearz × 4 (bits 1-3 del resultado), para partir el triángulo */
    u8 pad1c[8];
    s32 w;       /* 0x24: ancho del área visible (DrawCtx.viewW) */
    s32 h;       /* 0x28: alto del área visible */
    union {
        s32 w[3];
        s16 h[6];
    } xy;        /* 0x2C: pantalla de los tres vértices */
    u8 pad38[4];
    u32 col[3];  /* 0x3C: color de cada vértice */
    u32 *ot;     /* 0x48: tabla de ordenación del fotograma */
    u8 pad4c[4];
    s32 fogDist;       /* 0x50: SceneDef.fogDist; solo se escribe */
    void *animColorTab;     /* 0x54: SceneDef.animColorTab; solo se escribe */
    u32 mask;    /* 0x58: bits de la bandera del GTE que descartan el triángulo (0x7FF98000) */
    u8 pad5c[0x18];
    StripTri prev; /* 0x74 */
    StripTri cur;  /* 0x7A */
    s32 numDrawn;     /* 0x80: triángulos dibujados; solo se escribe */
    s32 numFaces;   /* 0x84: triángulos de los nodos recorridos; solo se escribe */
    void *dynLightObj;     /* 0x88: g_pDynLightObj; solo se escribe */
} Scratch374;

/* Bloques `ctl` por clase de objeto: `ctl` apunta a un bloque distinto según quién crea el objeto. El nombre es su creadora. */

/* Bits de ProjectileCtl.flags. */
#define PROJ_ACCEL_Y      0x1 /* su velocidad vertical gana accelY cada fotograma */
#define PROJ_HIT_NOW      0x2 /* ha chocado en este fotograma */
#define PROJ_STOPS        0x4 /* deja de rebotar al tocar el suelo */
#define PROJ_BOUNCES      0x8 /* rebota y suena */
#define PROJ_SMOKE        0x10 /* lleva emisor de humo */
#define PROJ_TRACER_READY 0x20 /* la estela está preparada */
#define PROJ_FUSE         0x40 /* lleva espoleta */
#define PROJ_TRACER       0x80 /* lleva estela */
#define PROJ_EXPLODES     0x100 /* estalla (Explosion_Create) en vez de deshacerse: con espoleta (PROJ_FUSE), al acabarse sin onFuse; sin ella, al chocar con el escenario; y al tocar un objeto que no sea caja o recibir daño (Projectile_OnTouch, Projectile_OnDamage, Grenade_OnDamage) */
#define PROJ_RICOCHETS    0x200 /* al chocar toma la dirección reflejada */
#define PROJ_ROLLING      0x400 /* rueda por el suelo */
#define PROJ_KEEPS_SPEED  0x800 /* no pierde velocidad al chocar */
#define PROJ_ALERTS       0x4000 /* avisa una vez a los enemigos cercanos (Obj.request) */
#define PROJ_FROM_START    0x2000 /* la estela sale de startPos, solo el primer fotograma (Bullet_PullBack) */

/* Clase de Obj.ctl: la reserva Obj_Create en Projectile_Create */
typedef struct ProjectileCtl {
    struct SmokeEmitter *smoke; /* 0x0: en un cohete, su emisor de humo (a continuación del bloque, +0x90) */
    LINE_G2 tracer[2]; /* 0x4: el trazador, una línea por búfer (Projectile_SetTracer les da sus colores: r0/g0/b0 en la punta, la posición actual, y r1/g1/b1 en la cola) */
    s32 deleted; /* 0x2C: 1 en cuanto Projectile_OnDelete lo ha procesado (no se repite) */
    s32 voice; /* 0x30: voz de su sonido (Projectile_OnDelete la para) */
    s32 accelY; /* 0x34: lo que se suma a vel.y cada fotograma con PROJ_ACCEL_Y (gravedad propia: 0x10000 al crearlo, 0x30000 la granada, 0xA0000 tras rebotar) */
    u16 flags; /* 0x38: PROJ_* */
    u16 life; /* 0x3A: fotogramas de vida que le quedan */
    s32 savedMask; /* 0x3C: collideMask que recupera cuando noCollide llega a 0 */
    u8 noCollide; /* 0x40: fotogramas sin chocar con recogibles ni escenario (en LEVEL2P, ni OBJ_PROP) al salir (Projectile_AimFromCamera: la distancia a la mira entre la velocidad) */
    u8 fuse; /* 0x41: fotogramas de espoleta (con PROJ_FUSE): al acabar, onFuse o la explosión */
    u8 unused42; /* 0x42: 0, o 0x78 en la granada (Grenade_Create); nadie lo lee */
    u8 pad43[0x1];
    void (*onFuse)(struct Obj *); /* 0x44: función que se llama al acabar la espoleta (NULL: con PROJ_EXPLODES, la explosión) */
    u8 pad48[0xC];
    s32 hShooter; /* 0x54: handle del que lo disparó */
    s32 unused58; /* 0x58: handle (Handle_Set a 0 al crearlo); nadie lo lee */
    s32 hitFlags; /* 0x5C: banderas del primer choque: Projectile_OnCollide las guarda y las usa en el siguiente */
    u8 pad60[0x8];
    Vec3 spin; /* 0x68: giro de la granada mientras vuela y rebota */
    Vec3 spinVel; /* 0x74: lo que se suma a spin cada fotograma (se divide entre 2 en cada rebote) */
    s32 prevSpeed; /* 0x80: Obj.speed al acabar el fotograma anterior (Projectile_Update); al rebotar se repone (0x1E0000 al empezar a rodar) */
    Vec3 startPos; /* 0x84: posición al dispararlo */
} ProjectileCtl;

/* ScreenFadeCtl.flags */
#define FADE_ON 0x1 /* el color avanza paso a paso; en ScreenFadeCtl además se dibuja */
#define FADE_RAMP 0x4 /* baja además ramp */
#define FADE_PLAYER(pad) (8 << (pad)) /* en la pantalla de ese jugador (LEVEL2P) */

/* Clase de Obj.ctl: la reserva Obj_Create en ScreenFade_Create */
typedef struct ScreenFadeCtl {
    s32 flags; /* 0x0: FADE_ON: el color avanza y se dibuja (ScreenFade_Draw); FADE_RAMP, FADE_PLAYER */
    s32 delay; /* 0x4: fotogramas de espera antes de empezar */
    s32 steps; /* 0x8: pasos que quedan */
    s32 hold; /* 0xC: fotogramas que se queda con el color final antes de borrarse */
    s16 stepR; /* 0x10: lo que cambia el color en cada paso, r */
    s16 stepG; /* 0x12 */
    s16 stepB; /* 0x14 */
    u8 pad16[0x2];
    u8 r; /* 0x18: color actual, r */
    u8 g; /* 0x19 */
    u8 b; /* 0x1A */
    u8 pad1B[0x1];
    POLY_FT4 prim[2]; /* 0x1C: el rectángulo de la pantalla, uno por búfer de dibujo (ScreenFade_Draw) */
    s32 ramp; /* 0x6C: con flags 4: empieza en 0x300000 y baja rampStep en cada paso hasta 0; solo se lee para bajarlo */
    u32 rampStep; /* 0x70: 0x300000 / steps */
} ScreenFadeCtl;

/* Clase de Obj.ctl: la reserva Obj_Create en ScreenFlash_Create */
typedef struct ScreenFlashCtl {
    s32 flags; /* 0x0: FADE_ON: el color avanza paso a paso (ScreenFlash_Update); sin él, se queda en el inicial. Se dibuja siempre que delay es 0 */
    s32 delay; /* 0x4: fotogramas de espera antes de empezar */
    s32 steps; /* 0x8: pasos que quedan */
    s32 hold; /* 0xC: fotogramas que se queda con el color al que ha llegado antes de borrarse */
    s16 stepR; /* 0x10: lo que cambia el color en cada paso, r */
    s16 stepG; /* 0x12 */
    s16 stepB; /* 0x14 */
    u8 pad16[0x2];
    u8 r; /* 0x18: color actual, r */
    u8 g; /* 0x19 */
    u8 b; /* 0x1A */
    u8 pad1B[0x1];
    DR_TPAGE tpage[2]; /* 0x1C: modo de mezcla (aditiva: GetTPage(2, 1, …), abr 1), uno por búfer de dibujo */
    POLY_F4 prim[2]; /* 0x2C: el rectángulo de la pantalla, uno por búfer de dibujo (ScreenFlash_Draw) */
    u8 pad5C[0x8];
} ScreenFlashCtl;

/* El toque de la alarma (AlarmCtl.tone, 0x24): Alarm_Update lo lee por un puntero propio. */
typedef struct AlarmTone {
    s32 nextTime; /* 0x0: VSync(-1) en el que vuelve a sonar */
    s32 interval; /* 0x4: VSyncs entre un toque y el siguiente */
    s32 jitter; /* 0x8: hasta tantos VSyncs de más, al azar (0, ninguno) */
    s32 vol; /* 0xC: volumen (Sound_Play) */
    s32 volRand; /* 0x10: variación del volumen al azar */
    s32 pitch; /* 0x14: tono; según la misión (Alarm_Create) y, con el truco de sonidos, al azar */
    s32 pitchRand; /* 0x18: variación del tono al azar */
    s16 snd; /* 0x1C: sonido */
    s8 voice; /* 0x1E: voz que suena (-1, ninguna) */
    s8 bank; /* 0x1F: banco del sonido */
    s8 armed; /* 0x20: bit 0x80: ya tiene la hora del próximo toque */
    u8 pad21[0x3];
} AlarmTone;

/* Bloque de la alarma de un punto de la escena (Alarm_Create, 0x2C): suena cada interval (+ jitter) VSyncs. */
/* Clase de Obj.ctl: la reserva Obj_Create en Alarm_Create */
typedef struct AlarmCtl {
    s32 point; /* 0x0: índice del punto de la escena que la hizo sonar (Alarm_Start) */
    s32 frames; /* 0x4: fotogramas que lleva; a 0x709 se borra */
    AlarmTone tone; /* 0x8 */
} AlarmCtl;

/* Textura de una de las dos tandas de partículas de un BurstCtl: Burst_Create la fija y Burst_Draw la lee. */
typedef struct BurstSprite {
    u16 w; /* 0x0: ancho en la textura */
    u16 h; /* 0x2: alto */
    u16 texX; /* 0x4: x de la textura en la VRAM, en unidades de 16 bits: bits 0–5 la u (×4), 6–9 la página */
    u16 texY; /* 0x6: y: el byte bajo es la v */
    u16 clutX; /* 0x8: paleta */
    u16 clutY; /* 0xA */
    u16 blend; /* 0xC: 0 opaca; si no, semitransparente con el modo blend − 1 */
    u8 padE[0x2];
} BurstSprite;

/* Clase de Obj.ctl: la reserva Obj_Create en Burst_Create */
typedef struct BurstCtl {
    s32 count; /* 0x0: partículas (dos tandas de n, cada una con su textura) */
    s32 life; /* 0x4: fotogramas que le quedan al grupo (Burst_Update lo borra al llegar a 0) */
    s32 widthShift; /* 0x8: grosor de cada estela en pantalla: su largo >> widthShift */
    BurstSprite spr[2]; /* 0xC: textura de cada tanda */
    struct Spark *parts; /* 0x2C: las partículas, justo detrás del bloque */
} BurstCtl;

/* Grupo de imágenes de un efecto: cabecera de las partículas de fuego y de humo de la explosión
   (ExplosionCtl) y de las del impacto (DebrisCtl); detrás del bloque, las partículas (SprPart, DebrisPart).
   De +0x18 a +0x26, la imagen: lo que Explosion_Draw copia al descriptor de Sprite_Draw (SpriteDesc). */
typedef struct SprGroup {
    s32 state; /* 0x0: 1 vivo, 2 ya no queda ninguna partícula (Explosion_UpdateParts, Debris_UpdateParts) */
    s16 count; /* 0x4: partículas del grupo */
    s16 live; /* 0x6: las que siguen en pantalla: Explosion_UpdateParts la baja; a 0, la explosión deja de chocar */
    s32 burstDelay; /* 0x8: fotogramas hasta que el fuego suelta una ráfaga de chispas (Explosion_Update → Burst_Spawn); 0, ya está */
    s32 scale; /* 0xC: tamaño de las imágenes (Sprite_Draw, >> 4) */
    s32 drag; /* 0x10: freno de la velocidad por fotograma */
    s32 gravity; /* 0x14: se suma cada fotograma a la velocidad vertical */
    u16 texX; /* 0x18: SpriteDesc.texX */
    u16 texY; /* 0x1A: SpriteDesc.texY */
    u16 clutX; /* 0x1C */
    u16 clutY; /* 0x1E */
    u16 texW; /* 0x20 */
    u16 texH; /* 0x22 */
    u16 frameStep; /* 0x24 */
    s16 blend; /* 0x26: modo de transparencia (SpriteDesc.blend: se lee el byte bajo) */
    struct SprPart *parts; /* 0x28: sus partículas */
} SprGroup;

/* Clase de Obj.ctl: la reserva Obj_Create en Explosion_Create */
typedef struct ExplosionCtl {
    s32 fireDone; /* 0x0: el fuego ya no tiene partículas */
    s32 smokeDone; /* 0x4: el humo ya no tiene partículas */
    u8 pad8[0x4];
    SprGroup fire; /* 0xC: imágenes de fuego (SprPart) */
    SprGroup smoke; /* 0x38: imágenes de humo */
} ExplosionCtl;

/* Grupo de partículas de un impacto: como SprGroup, pero con el número en un s32 y el tamaño en +8. */
typedef struct DebrisGroup {
    s32 state; /* 0x0: 1 vivo, 2 ya no queda ninguna partícula (Debris_UpdateParts) */
    s32 count; /* 0x4: partículas del grupo */
    s32 scale; /* 0x8: tamaño de las imágenes (Sprite_Draw, >> 4) */
    s32 drag; /* 0xC: freno de la velocidad horizontal por fotograma */
    s32 gravity; /* 0x10: se suma a la velocidad vertical mientras no pase de maxFall */
    s32 maxFall; /* 0x14: velocidad vertical máxima */
    u16 texX; /* 0x18: SpriteDesc.texX */
    u16 texY; /* 0x1A */
    u16 clutX; /* 0x1C */
    u16 clutY; /* 0x1E */
    u16 texW; /* 0x20 */
    u16 texH; /* 0x22 */
    u16 frameStep; /* 0x24 */
    s16 blend; /* 0x26: modo de transparencia (se lee el byte bajo) */
    struct DebrisPart *parts; /* 0x28: sus partículas */
} DebrisGroup;

/* Partícula de imagen: 0x3C bytes. Las de la explosión van detrás
   del bloque ExplosionCtl, primero las del fuego y luego las del humo (SprGroup.parts: Explosion_UpdateParts las avanza y
   Explosion_Draw las dibuja con Sprite_Draw); las del tipo 0x1774, dentro de sus emisores (SparkEmitter). */
typedef struct SprPart {
    u8 state; /* 0x0: 3 crece, 4 se mantiene, 5 se apaga, 6 apagada (no se dibuja) */
    u8 holdTime; /* 0x1: fotogramas que se mantiene (Explosion_Create, V2_Emit*): el valor inicial de holdLeft; nadie lo lee */
    u8 holdLeft; /* 0x2: los que le quedan */
    u8 reps; /* 0x3: veces que vuelve a empezar (V2_UpdateEmitter; 0xFF, siempre) */
    u16 kind; /* 0x4: 1 fuego (se hincha mientras no se apaga; al apagarse baja SprGroup.live, cambia algo de tamaño y
                 sube), 2 humo */
    s16 delay; /* 0x6: fotogramas antes de aparecer */
    u16 spin; /* 0x8: giro por fotograma */
    s16 angle; /* 0xA: ángulo de la imagen (Sprite_Draw) */
    u16 w; /* 0xC: ancho de la imagen */
    u16 h; /* 0xE: alto */
    s32 growRate; /* 0x10: lo que sube el brillo por fotograma al crecer */
    s32 x14; /* 0x14: el mismo valor que maxBright al crearla; nadie lo lee */
    s32 maxBright; /* 0x18: brillo al que deja de crecer */
    s32 fadeRate; /* 0x1C: lo que baja el brillo por fotograma al apagarse */
    s32 bright; /* 0x20: brillo en 16.16 (Explosion_Draw usa la parte entera como color) */
    Vec3 pos; /* 0x24: posición en 16.16 (Sprite_Draw) */
    Vec3 vel; /* 0x30: velocidad; SprGroup.drag la frena y SprGroup.gravity se suma a vel.y */
} SprPart;

/* Emisor de partículas del tipo 0x1774: dos en su bloque (V2Ctl +0x44 y
   +0x9C4), con 40 partículas dentro cada uno. Como SprGroup, pero con la imagen desde +0x10 y las partículas en el
   propio bloque. */
typedef struct SparkEmitter {
    u8 active; /* 0x0: 1, le quedan partículas vivas; 2, acabado (V2_UpdateEmitter lo pone a 2 y vuelve a 1 si alguna sigue: V2_Update da entonces el emisor por hecho) */
    u8 count; /* 0x1: partículas del emisor */
    u8 pad2[0x2];
    s32 scale; /* 0x4: tamaño de las imágenes (Sprite_Draw, >> 4) */
    s32 drag; /* 0x8: freno de la velocidad por fotograma */
    s32 gravity; /* 0xC: se suma a la velocidad vertical */
    u16 texX; /* 0x10: SpriteDesc.texX */
    u16 texY; /* 0x12 */
    u16 clutX; /* 0x14 */
    u16 clutY; /* 0x16 */
    u16 texW; /* 0x18 */
    u16 texH; /* 0x1A */
    u16 frameStep; /* 0x1C */
    s16 blend; /* 0x1E: modo de transparencia */
    SprPart parts[40]; /* 0x20 */
} SparkEmitter;

/* Partícula de un impacto: 0x34 bytes (DebrisGroup.parts). */
typedef struct DebrisPart {
    u8 flags; /* 0x0: DEBRIS_* */
    u8 wait; /* 0x1: fotogramas antes de moverse (y de dibujarse) */
    u8 life; /* 0x2: fotogramas de vida; el doble es su brillo (Debris_Draw) */
    u8 tri; /* 0x3: triángulo en vez de cuadrado (el cuarto vértice repite el tercero) */
    Vec3 pos; /* 0x4: posición en 16.16 (Sprite_Draw) */
    Vec3 vel; /* 0x10: velocidad; DebrisGroup.drag frena x y z, DebrisGroup.gravity se suma a y */
    SVec3 ang; /* 0x1C: ángulo de la imagen (Sprite_Draw) */
    u16 pad22;
    u16 spinX; /* 0x24: lo que gira ang.x por fotograma */
    u16 spinY; /* 0x26 */
    u16 spinZ; /* 0x28 */
    u8 pad2A[0x2];
    u8 r; /* 0x2C: color (gris al azar: Debris_Create) */
    u8 g; /* 0x2D */
    u8 b; /* 0x2E */
    u8 pad2F;
    u16 w; /* 0x30: ancho de la imagen */
    u16 h; /* 0x32: alto */
} DebrisPart;

/* Descriptor de una imagen para Sprite_Draw: tamaño, sitio de la
   textura en la VRAM, paleta, transparencia y animación por fotogramas. Lo rellena SpriteDesc_Init. */
typedef struct SpriteDesc {
    s16 x0; /* 0x0: siempre 0 */
    u16 w; /* 0x2: ancho en el mundo antes de escalar */
    u16 h; /* 0x4: alto */
    u16 texX; /* 0x6: x de la textura en la VRAM, en unidades de 16 bits: bits 0–5 la u (×4), 6–9 la página */
    u16 texY; /* 0x8: y: el byte bajo es la v; 0x100 y 0x200, la página */
    u16 frameStep; /* 0xA: lo que avanza texX por fotograma de la animación */
    u16 clutX; /* 0xC: paleta (GetClut) */
    u16 clutY; /* 0xE */
    u16 texW; /* 0x10: ancho en la textura */
    u16 texH; /* 0x12: alto en la textura */
    u8 blend; /* 0x14: 0 opaca; si no, semitransparente con el modo blend − 1 */
    u8 numFrames; /* 0x15: 2 o más, animada */
    u8 frame; /* 0x16: fotograma actual */
    u8 frameTimer; /* 0x17: fotogramas desde el último cambio de imagen (Sprite_Draw, que cambia al llegar a su `delay`) */
} SpriteDesc;

/* Fogonazo de un arma (0x88): el del jugador (PlayerCtl.flash), el del enemigo (EnemyCtl.flash) y el del arma fija
   (todo su Obj.ctl). Flash_Init lo prepara, Flash_Trigger lo enciende y Flash_Draw lo dibuja mientras se apaga. */
typedef struct Flash {
    u16 point; /* 0x0: de dónde sale: con part, un vértice del modelo de la pieza (Attachment_VertWorldPos); si no, una
                  articulación del dueño (Obj_JointPos) */
    s16 frames; /* 0x2: fotogramas que le quedan (Flash_Trigger lo pone a 1); también apaga el color */
    SVECTOR offset; /* 0x4: desplazamiento respecto a la articulación (WeaponDef.flashPos en el jugador) */
    u8 padC[0xC];
    s32 hOwner; /* 0x18: handle del objeto que dispara */
    struct Attachment *part; /* 0x1C: pieza del enemigo de la que sale (el arma), o NULL */
    POLY_FT4 prim[2]; /* 0x20: la primitiva de cada búfer (Sprite_Draw) */
    SpriteDesc sprite; /* 0x70: la imagen (SpriteDesc_Init) */
} Flash;

/* Clase de Obj.ctl: la reserva Obj_Create en Debris_Create */
typedef struct DebrisCtl {
    s32 chunksDone; /* 0x0: los trozos ya acabaron */
    s32 smokeDone; /* 0x4: el segundo grupo (el humo) ya no tiene partículas */
    u8 pad8[0x4];
    DebrisGroup chunks; /* 0xC: los trozos del impacto */
    DebrisGroup smoke; /* 0x38: humo */
} DebrisCtl;

/* Clase de Obj.ctl: la reserva Obj_Create en V2_Create */
typedef struct V2Ctl {
    s16 blastDone; /* 0x0: el emisor blast ha acabado (SparkEmitter.active 2) */
    s16 smokeDone; /* 0x2: el emisor smoke ha acabado */
    u8 pad4[0x2];
    SVec3 smokeVel; /* 0x6: velocidad al azar de cada partícula de smoke (V2_EmitSmoke): ± x, hacia abajo (+Y) de 1 a y, ± z */
    s16 smokeSpread; /* 0xC: dispersión de su posición en x y z */
    s16 smokeY; /* 0xE: desplazamiento en y desde smokePos (positivo: por debajo, +Y baja) */
    u8 pad10[0x2];
    SVec3 blastVel; /* 0x12: lo mismo para blast (V2_EmitBlast) */
    u16 blastSpread; /* 0x18: dispersión en x y z; desde 0x191 sacude además la cámara, y ×4 da el radio de la luz */
    s16 blastY; /* 0x1A */
    s16 blastReps; /* 0x1C: SprPart.reps de sus partículas */
    s16 unused1E; /* 0x1E: solo se escribe (0x28, con el número de partículas) */
    s16 lightOn; /* 0x20: distinto de 0, la luz parpadea (variable 4 del objeto) */
    s16 lightFlicker; /* 0x22: cuánto varía al azar su radio */
    s16 lightRadius; /* 0x24: radio de la luz */
    u16 lightHalfW; /* 0x26: medio ancho del cuadro de la luz (100); el alto es lightCur */
    u16 lightCur; /* 0x28: radio de este fotograma */
    u8 pad2A[0x2];
    SVECTOR emitLocal; /* 0x2C: punto de emisión en el modelo: el medio de los vértices 16 y 32 */
    SVECTOR smokePos; /* 0x34: emitLocal en el mundo, cada fotograma: de ahí sale smoke y ahí va la luz */
    SVECTOR blastPos; /* 0x3C: smokePos al crearlo: de ahí sale blast */
    SparkEmitter blast; /* 0x44: chispas que salen de blastPos, el punto de creación (variable 5 del objeto, 1 o 2: las dos sacuden la cámara y el mando, la 1 con más fuerza) */
    SparkEmitter smoke; /* 0x9C4: el humo de la estela (variable 3) */
} V2Ctl;

/* Una chispa del grupo de Sparks_Create (0x24 bytes): un trazo de from a to con un color en cada punta. */
typedef struct Spark {
    s32 kind; /* 0x0: en Burst_Draw, de qué tanda es (1 o 2, su textura); las chispas no lo usan */
    Vec3 from; /* 0x4: punto de salida (al azar alrededor del de creación) */
    Vec3 to; /* 0x10: from más la dirección de salida por la velocidad */
    u8 col0[4]; /* 0x1C: color en from (r, g, b) */
    u8 col1[4]; /* 0x20: color en to */
} Spark;

/* Bloque del grupo de chispas (Sparks_Create, 0x130): la textura de todas y sitio para 8 trazos. */
/* Clase de Obj.ctl: la reserva Obj_Create en Sparks_Create */
typedef struct SparksCtl {
    u8 count; /* 0x0: chispas (sitio para 8; Sparks_Create no limita n) */
    u8 life; /* 0x1: fotogramas que le quedan (Sparks_Update; con menos de 3, los colores bajan a la mitad cada uno) */
    s16 texW; /* 0x2: ancho de la textura (Sparks_Draw) */
    s16 texH; /* 0x4: alto */
    s16 texX; /* 0x6: x en la VRAM, como SpriteDesc.texX: u en los 6 bits bajos (×4) y la página en los bits 6–9 */
    s16 texY; /* 0x8: y en la VRAM: v en el byte bajo; bits 8 y 9, los de la página */
    s16 clutX; /* 0xA */
    s16 clutY; /* 0xC */
    s16 blend; /* 0xE: 0, opaca; si no, semitransparente con el modo abr = blend - 1 */
    Spark sparks[8]; /* 0x10 */
} SparksCtl;

/* Sección de entidades de la escena (SceneDef.entities): detrás de la lista van las definiciones. */
typedef struct EntityHdr {
    s32 numEntities; /* 0x0 */
    s32 pad4[3];
    Entity entities[0]; /* 0x10 */
} EntityHdr;

/* Clase de Obj.ctl: la reserva Obj_Create en Scene_Create */
typedef struct SceneCtl {
    EntityHdr *entityHdr; /* 0x0: sección de entidades de la escena (SceneDef.entities) */
    struct PointHdr *pointHdr; /* 0x4: sección de puntos de la escena (SceneDef.points) */
    ScenePoint *points; /* 0x8: puntos de la escena (numPoints) */
    u32 numPoints; /* 0xC: número de puntos de la escena */
    s32 numEntities; /* 0x10: número de entidades */
    Entity *entityList; /* 0x14: lista de entidades */
    u8 *entityData; /* 0x18: principio de las definiciones de las entidades */
} SceneCtl;

/* Una partícula de humo (SmokeEmitter.puffs, 0x38; Smoke_Update la mueve, SmokeObj_DrawPuffs la dibuja). */
typedef struct SmokePuff {
    s32 flags; /* 0x0: PUFF_USED */
    Vec3 vel; /* 0x4: velocidad (16.16) */
    Vec3 pos; /* 0x10: posición (16.16) */
    Vec3 old; /* 0x1C: posición del fotograma anterior (Smoke_Update la copia); nadie la lee */
    s32 life; /* 0x28: fotogramas que le quedan (0x7D00 o más, sin fin); también da el gris al dibujarla: life << 4 en SmokeObj_DrawPuffs, life × 2 + 10 (y el tamaño) en la estela del cohete (Projectile_DrawSmoke) */
    u16 frame; /* 0x2C: fotograma de la textura animada */
    u16 frameTime; /* 0x2E: tiempo en el fotograma (hasta SmokeEmitter.texFrameTime) */
    s32 extra; /* 0x30: SmokeEmitter.puffExtra más un azar de puffExtraRand; nadie lo lee */
    s32 u34; /* 0x34: nadie lo usa */
} SmokePuff;

/* Bits de SmokeEmitter.flags: lo que resta de `remaining` y cómo se mueven las partículas */
#define SMOKE_FINITE    0x1 /* resta uno por fotograma */
#define SMOKE_PER_PUFF  0x2 /* resta uno por partícula */
#define SMOKE_PER_BURST 0x4 /* resta uno por tanda */
#define SMOKE_DRAG      0x8 /* freno a lo largo de la velocidad hasta pararla; sin él, el freno va en x y z por separado */
#define SMOKE_ACCEL     0x10 /* aceleración en x o z: se acelera en los tres ejes mientras la rapidez no pase de maxSpeed; sin él, solo en y mientras |vel.y| < maxSpeed o la aceleración vaya contra vel.y */
#define SMOKE_MATRIX    0x20 /* salen según la matriz del emisor */
#define SMOKE_CENTERED  0x40 /* dispersión centrada en el emisor */

/* Clase de Obj.ctl: la reserva Obj_Create en SmokeObj_Create */
typedef struct SmokeEmitter {
    s32 flags; /* 0x0: SMOKE_* */
    Vec3 pos; /* 0x4: posición del emisor (16.16). Smoke_SetPos */
    s32 unused10; /* 0x10: Smoke_Init lo pone a 0 con unused14 y unused18; nadie los lee */
    s32 unused14; /* 0x14 */
    s32 unused18; /* 0x18 */
    MATRIX m; /* 0x1C: matriz de las partículas con la bandera 0x20 (Smoke_Update) */
    SmokePuff puffs[20]; /* 0x3C */
    u16 emitDelay; /* 0x49C: fotogramas entre tandas, más un azar de emitDelayRand */
    u16 emitDelayRand; /* 0x49E */
    u16 burstCount; /* 0x4A0: partículas por tanda, más un azar de burstCountRand */
    u16 burstCountRand; /* 0x4A2 */
    SVec3 vel; /* 0x4A4: velocidad inicial de la partícula, más un azar de velRand */
    SVec3 velInit; /* 0x4AA: copia de vel que guarda Smoke_Init; nadie la lee */
    SVec3 velRand; /* 0x4B0 */
    SVec3 velRandInit; /* 0x4B6: copia de velRand que guarda Smoke_Init; nadie la lee */
    SVec3 spread; /* 0x4BC: dispersión de la posición inicial */
    SVec3 spreadInit; /* 0x4C2: copia de spread que guarda Smoke_Init; nadie la lee */
    s32 speed; /* 0x4C8: rapidez inicial (16.16), más un azar de speedRand */
    s32 speedRand; /* 0x4CC */
    u16 life; /* 0x4D0: vida de la partícula en fotogramas, más un azar de lifeRand */
    u16 lifeRand; /* 0x4D2 */
    s32 puffExtra; /* 0x4D4: valor de SmokePuff.extra al emitirla, más un azar de puffExtraRand (si es mayor que 0) */
    s32 puffExtraRand; /* 0x4D8 */
    u16 texFrames; /* 0x4DC: fotogramas de la textura animada */
    u16 texFrameTime; /* 0x4DE: tiempo de cada fotograma de la textura */
    Vec3 accel; /* 0x4E0: aceleración por fotograma (16.16), solo por debajo de maxSpeed */
    Vec3 accelInit; /* 0x4EC: copia de accel que guarda Smoke_Init; nadie la lee */
    s32 drag; /* 0x4F8: freno por fotograma (bandera 8) */
    s32 maxSpeed; /* 0x4FC */
    u16 maxSpeedSq; /* 0x500: cuadrado de la parte entera de maxSpeed */
    u16 emitTimer; /* 0x502: fotogramas que faltan para la tanda siguiente */
    s16 remaining; /* 0x504: emisiones que quedan. 0x7FFF, sin fin */
    u8 unused506; /* 0x506: último argumento de Smoke_Init; nadie lo lee */
    u8 pad507[0x1];
    POLY_FT4 prim[20][2]; /* 0x508: la de cada partícula, una por búfer de dibujo (Smoke_SetTexture fija su textura) */
    s32 unusedB48; /* 0xB48: SmokeObj_Create lo pone a 0; nadie lo lee */
    u16 puffSizeX; /* 0xB4C: semiancho de la partícula en el mundo (Smoke_SetTexture): SmokeObj_DrawPuffs lo lleva a pantalla con la fila x de la cámara */
    u16 puffSizeY; /* 0xB4E: semialto, corregido por 0x600 / 960 (aspecto) con la fila y de la cámara */
    u16 texU; /* 0xB50: esquina de la textura en la página */
    u16 texV; /* 0xB52: y de la textura: el byte bajo es la v */
    u8 padB54[0xA];
    u16 corners; /* 0xB5E: orden de las esquinas del cuadro en SmokeObj_DrawPuffs (0–3, giros o espejos); Smoke_SetTexture lo pone a 0 y nadie más lo escribe */
    u8 padB60[0x4];
} SmokeEmitter;

/* Bloque del recogible o potenciador. Tamaño mínimo: el real es `g_PickupKinds[k].ctlSize`, distinto por tipo; estos campos los escriben la creadora y el init de su clase. */
/* Clase de Obj.ctl: la reserva Obj_Create en Pickup_Create */
#ifndef LEVEL2P
typedef struct PickupCtl {
    s32 kind; /* 0x0: clase (índice de g_PickupKinds); 0, 1 y 2 son de salud (HealthPickup_Init) */
    s32 model; /* 0x4: modelo (tercer argumento de Pickup_Create); en LEVEL no se lee */
    s32 life; /* 0x8: 900 al crearlo, como PickupCtl.life de LEVEL2P; en LEVEL no se lee */
    s32 respawn; /* 0xC: EntityDef.var18 si la entidad reaparece; -1, si no (como en LEVEL2P); en LEVEL no se lee */
    u8 pad10[0x4];
    s32 amount; /* 0x14: lo que da: salud en 16.16, como Obj.health (HealthPickup_Init) o munición (Pickup_InitAmount) */
} PickupCtl;
#else
typedef struct PickupCtl {
    s32 kind; /* 0x0: clase del potenciador (PickupKind.kind) */
    s32 index; /* 0x4: su entrada en g_PickupKinds */
    s32 model; /* 0x8: modelo (tercer argumento de Pickup_Create); no se lee */
    s32 timer; /* 0xC: cuenta atrás: de vida mientras se ve (-1, sin fin; Powerup_Update) y de reaparición mientras está escondido (Powerup_UpdateHidden) */
    s32 life; /* 0x10: fotogramas que se ve (900; -1, siempre; 0, la clase no vale y no se crea: Powerup_InitAmmo) */
    s32 respawn; /* 0x14: fotogramas hasta reaparecer tras recogerlo (EntityDef.var18; -1, no reaparece: Powerup_Taken lo borra) */
    u8 *name; /* 0x18: nombre de la clase (PickupKind.name) */
    s32 announceSnd; /* 0x1C: muestra del banco 0 que suena al recogerlo (PickupKind.announceSnd; -1, ninguna) */
    s32 hPlayer; /* 0x20: handle del dueño, g_pDropOwner (solo lo pone Player_DropPowerup: el otro jugador la primera vez y luego
                         alternando, muera quien muera); Powerup_Grant da los buenos al dueño y los malos al otro */
    union {
        struct {
            u16 time; /* 0x24: duración del efecto (Powerup_Grant) */
            u16 param; /* 0x26: parámetro del efecto (PickupKind.param) */
        } fx;
        s32 health; /* 0x24: en los de salud, la que da (16.16) */
        struct {
            u16 count; /* 0x24: en los de munición, la que da (PickupKind.ammo) */
            u8 weapon; /* 0x26: y el arma */
        } ammo;
    } u;
} PickupCtl;
#endif

/* Recogibles que suelta un jugador (PickupKind.type: hash del nombre) */
#define PICKUP_FIRE_RATE   0xE4F2812F
#define PICKUP_ACHILLES    0x0BD11E86
#define PICKUP_RICOCHET    0xD7D56DF3
#define PICKUP_DAMAGE_UP   0x82292D75
#define PICKUP_DAMAGE_DOWN 0x7995EE22
#define PICKUP_AIR         0x30C394AB
#define PICKUP_SWAP_AMMO   0x5EDAF160
#define PICKUP_FREEZE      0xB669339C
#define PICKUP_SLOW        0x03929C69
#define PICKUP_REVERSE     0x98CD33D8
#define PICKUP_RANDOM      0x839771D3
#define PICKUP_FORCE       0x745C9F92
#define PICKUP_BLINK       0xC56C576D
#define PICKUP_DROP        0x4EFA45A0

/* Recogibles (PickupKind.type: hash del nombre) */
#define PICKUP_CANTEEN     0x6C8F8AA8
#define PICKUP_FIRST_AID   0x37C82DE4
#define PICKUP_SURGEON     0x08E34FAC
#define PICKUP_MSG1        0x25C50BD4
#define PICKUP_MSG2        0x933987E0
#define PICKUP_MSG3        0x96593A51

/* Una clase de recogible (g_PickupKinds): Pickup_Create reserva el bloque ctl de su tamaño, le pone su onTouch y llama
 * a su init. En LEVEL, 0x14 bytes; en LEVEL2P (recogibles y potenciadores), 0x34 bytes y 0x2B entradas. */
#ifndef LEVEL2P
typedef struct PickupKind {
    s32 type; /* 0x0: tipo de la entidad que la pide (Pickup_FindKind) */
    s32 model; /* 0x4: su modelo (hash); lo devuelve Pickup_FindKind */
    u16 ctlSize; /* 0x8: tamaño del bloque ctl (Obj_Create) */
    u16 weapon; /* 0xA: arma cuya munición da (Pickup_OnTouch) */
    void (*init)(Obj *, Obj *, EntityDefPickup *, PickupCtl *); /* 0xC: rellena PickupCtl (HealthPickup_Init, Pickup_InitAmount; MsgPickup_Init, la vacía de los de mensaje) */
    void *onTouch; /* 0x10: Obj.onTouch del recogible */
} PickupKind;
#else
typedef struct PickupKind {
    s32 type; /* 0x0: tipo de la entidad que la pide (Pickup_FindKind) */
    s32 model; /* 0x4: su modelo (hash); lo devuelve Pickup_FindKind (tercer argumento de Pickup_Create si es -1) */
    u16 ctlSize; /* 0x8: tamaño del bloque ctl (Obj_Create) */
    u16 kind; /* 0xA: clase del potenciador (PickupCtl.kind, Powerup_Grant) */
    u16 param; /* 0xC: parámetro (PickupCtl.u.fx.param); en los de munición, el arma en el byte bajo */
    u16 ammo; /* 0xE: munición que da */
    void (*init)(EntityDefPickup *, PickupCtl *); /* 0x10: rellena PickupCtl (Powerup_Init*) */
    void *onTouch; /* 0x14: Obj.onTouch del recogible (Powerup_OnTouch*) */
    u8 name[0x14]; /* 0x18: nombre (PickupCtl.name) */
    s32 announceSnd; /* 0x2C: muestra del banco 0 que suena al recogerlo (Powerup_Announce); -1, ninguna */
    u8 pad30[0x4];
} PickupKind;
#endif

/* El bloque `ctl` de la cámara (Camera_Create). El objeto cámara está en el ojo (`Obj.pos`) y este bloque
   dice a quién sigue, hacia dónde mira y en qué modo. */
/* Modos de la cámara (CameraCtl.mode). */
#define CAM_FIXED        0x1 /* en un punto fijo */
#define CAM_OFFSET       0x2 /* a una distancia fija del objeto */
#define CAM_ORBIT        0x4 /* el ojo en eyeOff, girando tras la guiñada del objetivo (CAM_SIDE_EYE sin el lado) */
#define CAM_CHASE        0x40 /* persecución */
#define CAM_FIRST_PERSON 0x80
#define CAM_ANIM         0x800 /* la de la animación (muerte, secuencias) */
#define CAM_SMOOTH_LOOK  0x8 /* la mirada va a lookGoal */
#define CAM_FOLLOW_LOOK  0x10 /* la mirada sigue al objetivo */
#define CAM_TURN_LOOK    0x20 /* y gira con él */
#define CAM_SIDE_LOOK    0x100 /* ídem, por el lado Obj.side */
#define CAM_SIDE_EYE     0x200 /* el ojo, por el lado Obj.side */
#define CAM_TWO_PLAYER   0x400 /* primera persona en LEVEL2P */
#define CAM_BODY         0x1000 /* la del cuerpo visible, al morir (LEVEL2P) */

/* Clase de Obj.ctl: la reserva Obj_Create en Camera_Create (0x120 bytes, visto también en ejecución) */
typedef struct CameraCtl {
    Vec3 look; /* 0x0: punto al que mira (mundo, 16.16); lo calcula Camera_UpdateLookAt */
    s32 hTarget; /* 0xC: handle del objeto al que sigue (Camera_SetTarget) */
    s32 offShift; /* 0x10: desplazamiento con que cada offset se acerca a su meta (Camera_StepOffsets): 0 en Camera_Init (de golpe); al morir el jugador, 3 en LEVEL (cámara de animación: Player_Die) y 0 en LEVEL2P (Player_StartDeath) */
    s32 yawShift; /* 0x14: desplazamiento con que las guiñadas se acercan a la del objetivo; siempre 0 (Camera_Init): de golpe */
    Vec3 lookOff; /* 0x18: offset actual del punto de mirada respecto al objetivo */
    Vec3 lookGoal; /* 0x24: meta del offset de mirada */
    Vec3 lookBase; /* 0x30: offset de mirada de base (el lado lo pone el objetivo: × Obj.side) */
    Vec3 animEye; /* 0x3C: ojo en el modo animado (0x800): eyeOff girado y trasladado con la matriz de la cámara, sin bajar de 0x55 sobre el suelo (la meta de eyeOff, eyeGoal, sale de la articulación: Camera_FromAnim); en LEVEL2P, también en CAM_BODY (0x1000): eyeOff girado con PlayerCtl.bodyMtx */
    Vec3 eyeOff; /* 0x48: offset actual del ojo respecto al objetivo */
    Vec3 eyeGoal; /* 0x54: meta del offset del ojo (en el modo 1, punto fijo al que va) */
    Vec3 eyeBase; /* 0x60: offset del ojo de base */
    Vec3 side; /* 0x6C: punto lateral (mundo): con ojo y mirada fija el alabeo en Camera_BuildMatrix */
    Vec3 sideOff; /* 0x78: offset actual del punto lateral */
    Vec3 sideGoal; /* 0x84: meta del offset lateral */
    s32 twist; /* 0x90: giro sobre el eje de la vista (16.16), siempre 0 (Camera_Init); va a CamXform.twist */
    s32 eyeHeight; /* 0x94: altura del ojo sobre el objetivo en primera persona (-0xF0) */
    s32 lookHeight; /* 0x98: altura del punto de mirada (-0xEE) */
    s32 mode; /* 0x9C: CAM_* */
    s32 hHidden; /* 0xA0: handle del objeto que Obj_DefaultDraw no dibuja para esta cámara */
    u8 padA4[0xC];
    s32 eyeYaw; /* 0xB0: guiñada con que se gira el offset del ojo */
    u8 padB4[0x8];
    s32 lookYaw; /* 0xBC: guiñada con que se gira el offset de mirada */
    u8 padC0[0x4];
    s32 viewDist; /* 0xC4: distancia de visión (SceneDef.viewDist, o 0x1194; en LEVEL2P DrawFrame la copia a la segunda cámara): View.farDist y recorte de Obj_InViewDist */
    struct View *view; /* 0xC8: la vista (View, 0xF0 bytes): ojo, mirada, punto lateral, ventana y planos del volumen de visión */
    s16 shakeAmp; /* 0xCC: sacudida: desplazamiento en y de este fotograma (positivo baja: +Y abajo); cambia de signo y se parte por 2 */
    s16 shakeFrames; /* 0xCE: sacudida: fotogramas que quedan (Camera_Shake) */
    s16 eyeExtraX; /* 0xD0: offset extra del ojo en persecución (Camera_SetEyeExtra) */
    s16 eyeExtraY; /* 0xD2 */
    s16 eyeExtraZ; /* 0xD4 */
    u8 padD6[0x2];
    s16 smoothEye; /* 0xD8: suavizado del ojo (desplazamiento) */
    s16 smoothLook; /* 0xDA: y el de la mirada */
    s16 floorY; /* 0xDC: altura del suelo bajo el ojo en persecución */
    s16 floorYPrev; /* 0xDE */
    s16 snapShift; /* 0xE0: con Obj.state & ST_SNAP_FLOOR, Camera_Follow mueve el ojo en x/z move >> snapShift (2) de golpe y sin seguir el suelo */
    u8 padE2[0x2];
    CamXform xform; /* 0xE4: mirada, ojo y matriz de vista (Camera_UpdateView, Camera_BuildMatrix); Frame_Begin la copia a g_DrawCtx.cam */
} CameraCtl;

/* Bits de PlayerCtl.flags. */
#define PL_CROUCHED       0x2 /* agachado */
#define PL_CLIMB_UP       0x4 /* sube una escalera (Player_ClimbLadder) */
#define PL_CLIMB_DOWN     0x8 /* la baja */
#define PL_PITCH_LOCK     0x10 /* cabeceo bloqueado */
#define PL_AIMING         0x20 /* apuntando, con los pies quietos */
#define PL_SCOPE          0x40 /* mira telescópica */
#define PL_SCOPE_MASK     0x100 /* máscara de la mira dibujada */
#define PL_HOLSTERING     0x800 /* guardando el arma */
#define PL_HURT           0x200 /* acaba de recibir daño (animación del cuerpo) */
#define PL_HURT_HARD      0x400 /* bastante daño */
#define PL_DEAD_BODY      0x1000 /* muerto: no se calcula la pose del cuerpo */
#define PL_MOUNTED        0x4000 /* subido a un arma fija */
#define PL_DEATH_FADE_OUT 0x8000 /* fundido de la muerte */
#define PL_DEATH_FADED    0x10000
#define PL_AIM_NEAR       0x20000 /* el punto de mira está más cerca que el cañón */
#define PL_FIRED          0x40000 /* ha disparado en este fotograma */
#define PL_SLOW_AIM       0x80000 /* opción FAST AIM apagada: el giro con la mira móvil baja a 3/8 (PlayerScaleAim) */
#define PL_ON_ENEMY       0x100000 /* enemigo bajo la mira (frena el giro) */
#define PL_SMOOTH_ZOOM    0x200000
#define PL_ZOOM_AIM       0x400000 /* opción ZOOM AIM: apuntar con un arma con aimZoom acerca la vista (PL_SMOOTH_ZOOM); y mira de recorrido amplio */
#define PL_ANIM_NO_AIM    0x800000 /* animación que suelta la mira */
#define PL_TAUNT_MASK     0x6000000 /* burla pedida, de 1 a 3 (animación del cuerpo 0x2A + burla) */
#define PL_TAUNT_SHIFT    25
#define PL_CAN_TAUNT      0x8000000 /* ha sumado un punto y puede burlarse (Player_Taunt) */
#define PL_CHEAT_JUMP     0x10000000 /* truco: cae más despacio */
#define PL_CHEAT_DAMAGE   0x20000000 /* truco: el daño por cuatro */
#define PL_FALL_SOUND     0x40000000 /* ya sonó la caída del cuerpo */
#define PL_ENEMY_FAR      0x80000000 /* el enemigo bajo la mira está lejos */

typedef struct BodyAnimDef {
    s32 flags; /* 0x0: BODY_*: PlayerBody_SetAnim las copia a PlayerCtl.bodyAnimFlags */
    u16 anim; /* 0x4: animación de pose */
    s32 speedKind; /* 0x8: de qué sale su velocidad (PlayerBody_AnimSpeed): del desplazamiento del fotograma 1 lateral (andar de lado), 2 vertical (escaleras), 3 de avance (adelante y atrás), 4 a 6 del giro extra en X, Y o Z (girar en el sitio, 5); otro, quieta */
    s32 factorIdx; /* 0xC: factor de la velocidad (PlayerCtl.bodySpeedFactors) */
    s32 speedScale; /* 0x10: multiplicador de la velocidad (>> 10) */
    s32 fixedSpeed; /* 0x14: si es 0 o más, su velocidad */
} BodyAnimDef;

/* Sitio de una cámara en un modelo (0x14; PlayerCtl.cam de LEVEL2P): PlayerBody_InitCam lo llena con un
   puntero al bloque (por eso es una estructura y no tres campos) y Camera_FromTargetAnim pone la cámara. */
typedef struct CamMount {
    s32 joint; /* 0x0: articulación de la que sale (0xD, la cabeza) */
    SVECTOR look; /* 0x4: punto al que mira, respecto a la articulación */
    SVECTOR side; /* 0xC: su vector lateral, respecto a la articulación */
} CamMount;

/* Ranura de potenciador del jugador (12 bytes, PlayerCtl.powerups): Powerup_Grant la llena, Powerups_Update la descuenta
   y Powerups_ShowList pinta su nombre. */
typedef struct PowerupSlot {
    s32 kind; /* 0x0: clase del potenciador (g_PickupKinds) */
    s16 time; /* 0x4: fotogramas que le quedan; negativa mientras está pausado: el rival de su dueño muerto (Player_StartDeath: Powerups_Pause del otro jugador) o alguno de los dos muerto al dárselo (Powerup_Grant); a 200 empieza a apagarse el texto */
    u16 pad6;
    char name[4]; /* 0x8: texto que se muestra */
} PowerupSlot;

/* Bits de PlayerCtl.bodyAnimFlags (BodyAnimDef.flags) */
#define BODY_STAYS     0x1 /* se queda en el último fotograma */
#define BODY_ENDED     0x2 /* ha llegado al final */
#define BODY_LOCKED    0x4 /* no se cambia hasta que acabe */
#define BODY_NO_RESTART 0x8

/* Animaciones del modelo del jugador en primera persona (las manos y el arma; Obj_SetAnim). */
#define PANIM_DRAW        0x2 /* sacar el arma (Player_SelectWeapon) */
#define PANIM_RELOAD      0x9 /* recargar (Player_Reload) */
#define PANIM_HOLSTER     0xA /* guardarla (Player_HolsterWeapon) */
#define PANIM_THROW_SHORT 0xC /* lanzar con poca carga (Player_ThrowGrenade) */
#define PANIM_THROW_LONG  0xE /* lanzar con mucha carga */
#define PANIM_DEATH       0xF /* morir (Player_Die) */

/* Animaciones del cuerpo visible de LEVEL2P (PlayerCtl.bodyAnim, índice de g_BodyAnims). Avance (+z) y lado (+x) en
   los ejes del jugador; los giros por el signo de spin.y. HURT_*: las mismas con PL_HURT. Al morir, de pie (DIE_1..3),
   derribado (DOWN_*) o lanzado por el aire (BLOWN_*, que al dar en una pared pasan a *_WALL y luego a *_WALL_END);
   FWD/BACK es hacia dónde cae. */
#define BANIM_IDLE              0x0
#define BANIM_FWD               0x2
#define BANIM_BACK              0x3
#define BANIM_LEFT              0x4
#define BANIM_RIGHT             0x5
#define BANIM_TURN_NEG          0x6
#define BANIM_TURN_POS          0x7
#define BANIM_HOLSTER           0x8
#define BANIM_CROUCH            0x9
#define BANIM_CROUCH_FWD        0xA
#define BANIM_CROUCH_BACK       0xB
#define BANIM_CROUCH_LEFT       0xC
#define BANIM_CROUCH_RIGHT      0xD
#define BANIM_CROUCH_TURN_NEG   0xE
#define BANIM_CROUCH_TURN_POS   0xF
#define BANIM_CROUCH_HOLSTER    0x10
#define BANIM_JUMP              0x11 /* despega */
#define BANIM_FALL              0x12 /* en el aire */
#define BANIM_LAND              0x13
#define BANIM_LADDER_UP         0x14
#define BANIM_LADDER_DOWN       0x15
#define BANIM_HURT              0x16
#define BANIM_HURT_FWD          0x17
#define BANIM_HURT_BACK         0x18
#define BANIM_HURT_LEFT         0x19
#define BANIM_HURT_RIGHT        0x1A
#define BANIM_HURT_CROUCH       0x1B
#define BANIM_HURT_CROUCH_FWD   0x1C
#define BANIM_HURT_CROUCH_BACK  0x1D
#define BANIM_HURT_CROUCH_LEFT  0x1E
#define BANIM_HURT_CROUCH_RIGHT 0x1F
#define BANIM_DIE_1             0x20
#define BANIM_DIE_2             0x21
#define BANIM_DIE_3             0x22
#define BANIM_DOWN_BACK         0x23
#define BANIM_DOWN_FWD          0x24
#define BANIM_BLOWN_BACK        0x25
#define BANIM_BLOWN_FWD         0x26
#define BANIM_BLOWN_BACK_WALL   0x27
#define BANIM_BLOWN_FWD_WALL    0x28
#define BANIM_BLOWN_BACK_WALL_END 0x29
#define BANIM_BLOWN_FWD_WALL_END  0x2A
#define BANIM_TAUNT_BASE        0x2A /* + burla (1 a 3) */

/* Clase de Obj.ctl: la reserva Obj_Create en DelayedSound_Create (0xC bytes, visto también en ejecución) */
typedef struct DelayedSoundCtl {
    s32 delay; /* 0x0: fotogramas que faltan */
    s32 hOwner; /* 0x4: handle del que dispara (DelayedSound_Create); nadie lo lee */
    s32 pitch; /* 0x8: tono con que suena (16.16, 0x10000 el normal: Sound_Play) */
} DelayedSoundCtl;

/* Fichero de animaciones de un modelo (ObjDef.animFile, ObjDef_RelocAnims). */
typedef struct AnimFile {
    u16 numAnims; /* 0x0 */
    u16 pad2;
    u16 firstAnim; /* 0x4: animación con la que arranca el objeto */
    u16 pad6;
    AnimDef anims[1]; /* 0x8: de largo variable; sus cmds, como desplazamiento desde el principio del fichero */
} AnimFile;

/* Definición de objeto del nivel (g_pObjDefs, 0x100 bytes): la geometría y la animación de las que
   InitRenderObject saca un RenderObj. Antes `Mesh`. */
typedef struct ObjDef {
    s32 id; /* 0x0: identificador (ObjDef_Find) */
    struct VertFile *vertFile; /* 0x4: archivo de las animaciones de pose (VertFile), ya reubicado (ObjDef_Relocate) */
    SkelAnim *anim; /* 0x8: datos de animación; NULL si el objeto no se anima */
    struct AnimFile *animFile; /* 0xC: fichero de animaciones del modelo (ObjDef_RelocAnims): número de programas, animación inicial y la tabla desde +8 */
    struct TspHeader *tsp; /* 0x10: en un compartimento, el archivo TSP leído (Compartment_LoadNow, o el flujo de StartCompartmentStream); ObjDef_InitFromTSP saca de él la geometría */
    struct TspNode *tspNodes; /* 0x14: en un compartimento, la raíz de su árbol TSP (TspNode; TspHeader.nodesOff) */
    void *tspColors; /* 0x18: en un compartimento, los colores de vértice del archivo TSP (TspHeader.colorsOff; ObjDef_InitFromTSP) */
    s32 geomTaken; /* 0x1C: 0 hasta que un RenderObj toma la geometría del ObjDef sin copiarla (InitRenderObject lo pone a 1 y marca ese RenderObj con RENDER_OWNS_GEOM; FreeRenderObject lo devuelve a 0); los siguientes se copian trisColored */
    s32 unused20; /* 0x20: InitRenderObject lo pasa a RenderObj.unused14 y LoadScene lo hereda del padre; nadie lo lee */
    s32 unused24; /* 0x24: puntero (ObjDef_Relocate lo reubica); InitRenderObject lo pasa a RenderObj.unused18; nadie lo lee */
    s32 unused28; /* 0x28: InitRenderObject lo pasa a RenderObj.unused1C; nadie lo lee */
    s32 *tris; /* 0x2C: lista principal de triángulos: número y 0x10 bytes por triángulo */
    s32 *trisColored; /* 0x30: triángulos sin textura, con color por vértice: el número y 4 bytes por triángulo con los tres índices de vértice (10 bits cada uno); Player_DrawScope los dibuja como POLY_G3 */
    s32 *trisFirst; /* 0x34: otra lista de triángulos, la que RenderObj_Draw dibuja primero y sin colores animados de la escena */
    struct SkinMesh *skinMesh; /* 0x38: malla con esqueleto: entrada de SceneDef.skinMeshes */
    SVECTOR extent; /* 0x3C: VertFile.extent: tamaño de la caja por eje. Se usa como exponente, no en unidades: RenderObj_CalcDepth toma el mayor menos 2 y resta 1 << (eso + 9), RenderObj_Draw el mayor menos 4 como desplazamiento. En los 94 .BSD del disco ningún ObjDef trae vertFile y extent vale 0 en los 1 183: los dos ven siempre 0 */
    SVECTOR corners[8]; /* 0x44: las 8 esquinas de la caja del modelo, ya escaladas (ObjDef_RelocVerts); [0] y [7] son el mínimo y el máximo (Obj_SetBoxFromPoints) */
    struct SkinVertSet *skinVerts; /* 0x84: conjunto de vértices de la malla con esqueleto: entrada de SceneDef.skinVertSets */
    SVECTOR *verts; /* 0x88: vértices del modelo, 8 bytes cada uno */
    u16 numVerts; /* 0x8C */
    u16 numNormals; /* 0x8E */
    SVECTOR *normals; /* 0x90: normales, 8 bytes cada una */
    s16 firstAnim; /* 0x94: animación con la que arranca el objeto (menor que 0, ninguna) */
    u16 numVertAnims; /* 0x96 */
    VertAnim *vertAnims; /* 0x98: animaciones de pose del modelo sin esqueleto (numVertAnims; ObjDef_RelocVerts) */
    Bone *bones; /* 0x9C: hueso raíz del modelo, en SceneDef.bones */
    s32 height; /* 0xA0: altura del objeto: InitRenderObject la copia a Obj.height; LoadScene la hereda del padre si es 0 */
    Vec3 scale; /* 0xA4: escala inicial del objeto (Obj.scale) */
    s32 numTriggers; /* 0xB0: número de disparadores iniciales */
    struct AnimTrigger *triggers; /* 0xB4: disparadores iniciales (0x3C bytes): Obj_SetAnim los copia al canal 0 */
    AnimDef *anims; /* 0xB8: programas de animación */
    u16 numAnims; /* 0xBC: número de programas de animación */
    u16 numParts; /* 0xBE: piezas (ObjPart) que cuelgan del objeto */
    struct ObjPart *parts; /* 0xC0: plantillas de las piezas, 0x48 bytes cada una */
    u32 *colors; /* 0xC4: color de cada vértice (4 bytes): RenderObj.colors, copiado o compartido (flags 0x100) */
    u16 soundBank; /* 0xC8: banco de sonidos del modelo (el que usan sus sonidos cuando el suyo es -1) */
    u8 padCA[0x2];
    SVECTOR unusedCC; /* 0xCC: VertFile.unused10; LoadScene lo hereda del padre; nadie lo lee */
    s16 throwJoint; /* 0xD4: articulación de atrás del cañón o de la mano del arma del jugador (`rear` de Bullet_Create y Grenade_Create, con el desplazamiento SVECTOR de +0xD8): con la de +0xD6 da la dirección del disparo; menor que 0, se hereda del padre. En el modelo de la cámara, la del ojo (Camera_FromAnim: throwPoint[0] es la mirada y [1] el punto lateral) */
    s16 throwJoint2; /* 0xD6: articulación de la boca (`tip`), con su desplazamiento en +0xE0: de ahí sale el proyectil */
    SVECTOR throwPoint[2]; /* 0xD8: punto de salida en las articulaciones throwJoint y throwJoint2 (Weapon_GetBarrelPoints) */
    s32 parentId; /* 0xE8: id del ObjDef del que hereda lo que deja a 0 (LoadScene); -1 si no hereda */
    s32 altModels[4]; /* 0xEC: ids de los ObjDef que prestan su malla con piel a las animaciones con selector (byte 2 de poseAnims, desde 1); -1, se heredan los cuatro del padre (LoadScene) */
    s32 type; /* 0xFC: tipo del objeto que se crea (TYPE_*: SpawnByType elige la creadora; TYPE_PLAYER en las armas del
                 jugador, LoadScene); con TYPE_SOLDIER y TYPE_DOG, InitRenderObject toma el bloque de la reserva de enemigos
                 (EnemyMeshPool_Alloc; en LEVEL2P, ninguno); -1, se hereda del padre */
} ObjDef;

/* El archivo de las definiciones de objeto añadidas (LoadExtraObjDefs). */
typedef struct ExtraDefsFile {
    u8 pad0[0x800];
    SceneDef scene; /* 0x800: la misma cabecera que carga LoadScene */
    u32 numDefs; /* 0xDA4 */
    struct ObjDef defs[1]; /* 0xDA8 */
} ExtraDefsFile;

/* Pose que muestra un RenderObj (RenderObj.sel): la elige AnimCmd_Frame y Obj_PoseSkeleton calcula con ella la pose de los
   huesos (y apunta en shownAnim/shownFrame la que ha calculado). */
typedef struct PoseSel {
    s16 anim; /* 0x0: animación de pose (-1, ninguna) */
    s16 frame; /* 0x2: fotograma de esa animación */
    s16 blendFrame; /* 0x4: fotograma al que va la mezcla: frame, como mínimo el 3 */
    s16 shownAnim; /* 0x6: animación de la última pose calculada (-1, ninguna): si no cambia, no se recalcula */
    s16 shownFrame; /* 0x8: su fotograma */
    s16 padA; /* 0xA */
} PoseSel;

/* Profundidades mínima y máxima (en el OTZ del GTE) de lo que dibuja la última malla con esqueleto, en 0x1F8003FC. Antes,
   la misma palabra cuenta los vértices: RenderObj_SkinVerts la pone a 0, Skin_TransformBones (asm del SLUS) le suma los de
   cada hueso y RenderObj_DrawSkinMesh(Alpha) la lee como el número de vértices que proyecta y escribe encima el mínimo y el
   máximo. RenderObj_DrawSkinnedTwoPass la guarda en g_SkinSaved. */
typedef struct ZRange {
    s16 min; /* 0x0 */
    s16 max; /* 0x2 */
} ZRange;

#define SKIN_ZRANGE ((ZRange *) SCRATCHPAD(0x3FC))

/* Bits de RenderObj.flags. */
#define RENDER_SHARE_GEOM    0x1 /* usa la geometría del ObjDef sin copiarla */
#define RENDER_SHARE_VERTS   0x2 /* ídem los vértices */
#define RENDER_SHARE_NORMALS 0x4 /* ídem las normales */
#define RENDER_OWNS_GEOM  0x8 /* dueño de la geometría compartida */
#define RENDER_NO_OT      0x10 /* sin tabla de ordenación propia */
#define RENDER_OT_CLEARED 0x20 /* la tabla propia ya está limpia en este fotograma */
#define RENDER_NO_PREV    0x40 /* sin copia de los vértices para las mezclas (prevVerts) */
#define RENDER_TWO_PASS   0x80 /* RenderObj_DrawSkinnedTwoPass */
#define RENDER_SHARE_COLORS  0x100 /* usa los colores del ObjDef sin copiarlos */
#define ZMAX_TWO_PASS     0x8000 /* RenderObj.zMax: bit 15 */
#define RENDER_WIDE_PARTS    0x200 /* piezas de choque más anchas (InitRenderObject): radius y baseRadius × 2, pero radiusSq solo × 2 (para Obj_RayParts, radio × √2) */
#define RENDER_SHARED (RENDER_SHARE_GEOM | RENDER_SHARE_VERTS | RENDER_SHARE_NORMALS | RENDER_NO_PREV | RENDER_SHARE_COLORS) /* sin copias */

/* El objeto de dibujo de un Obj (Obj.render, 0xB0 bytes a continuación del objeto; «render object» en las
   cadenas del juego). InitRenderObject lo monta a partir de un ObjDef, con sus copias de vértices y normales en
   `buf`; FreeRenderObject lo libera. Antes `Model`. El asm de Skin_TransformBones (SLUS, skin_asm.h) lee por
   desplazamiento skinVerts (+0x80), pose (+0x88) y jointPos (+0x94). */
typedef struct RenderObj {
    u8 *buf; /* 0x0: bloque propio con las copias (malloc en InitRenderObject) */
    s32 flags; /* 0x4: RENDER_* (el f de InitRenderObject) */
    ObjDef *def; /* 0x8: su ObjDef */
    u8 padC[0x8];
    s32 unused14; /* 0x14: ObjDef.unused20 si comparte la geometría o se queda con ella; 0 si no. Nadie lo lee */
    s32 unused18; /* 0x18: ObjDef.unused24, igual; nadie lo lee */
    s32 unused1C; /* 0x1C: ObjDef.unused28, igual; nadie lo lee */
    s32 *tris; /* 0x20: lista principal de triángulos (del ObjDef, o copia): el número y 0x10 bytes por triángulo (uv de los tres vértices y sus índices empaquetados) */
    s32 *trisColored; /* 0x24: triángulos sin textura (ObjDef.trisColored, o su copia en buf); nadie lo lee (Player_DrawScope usa los del ObjDef) */
    s32 *trisFirst; /* 0x28: otra lista de triángulos: se dibuja antes que `tris` y sin colores animados de la escena */
    SVECTOR *verts; /* 0x2C: vértices (copia, o los del ObjDef con RENDER_SHARE_VERTS) */
    SVECTOR *prevVerts; /* 0x30: copia de los vértices al arrancar una animación con mezcla (modelo sin esqueleto) */
    s32 blendAnim; /* 0x34: animación de la pose de destino durante la mezcla (Obj_PoseSkeleton); -1 al crear; nadie lo lee */
    s32 blendFrame; /* 0x38: fotograma de esa pose; -1 al crear; nadie lo lee */
    u16 numVerts; /* 0x3C */
    s16 blend; /* 0x3E: fotogramas que quedan de mezcla entre la pose anterior y la nueva (4 al cortar una animación con mezcla) */
    s16 blendFrameFix; /* 0x40: si es 0 o más, el fotograma que Obj_PoseSkeleton usa en la mezcla en vez del suyo; AnimCmd_Frame lo pone a -1 al arrancar una mezcla */
    u16 numNormals; /* 0x42: ObjDef.numNormals; nadie lo lee */
    SVECTOR *normals; /* 0x44: normales (copia, o las del ObjDef con RENDER_SHARE_NORMALS) */
    u32 *colors; /* 0x48: color de cada vértice (4 bytes); con colores animados en la escena, un valor menor que 0x28 es un índice en su tabla */
    u8 *ownOt[2]; /* 0x4C: tabla de ordenación propia (0x200 entradas) de cada búfer: los triángulos se ordenan dentro del objeto y RenderObj_Draw la enlaza entera en la del fotograma */
    s32 hOwner; /* 0x54: handle del objeto dueño cuando este RenderObj es una pieza: se dibuja en la tabla de ordenación del dueño */
    struct RenderObj *owner; /* 0x58: RenderObj del dueño (si es 0 se busca por hOwner) */
    PoseSel sel[1]; /* 0x5C: pose que se muestra (un solo elemento: Obj_InitDefaults lo recorre como array) */
    s32 semiTrans; /* 0x68: distinto de 0, semitransparente (código 0x36 en vez de 0x34) */
    u32 alpha; /* 0x6C: opacidad del modelo con esqueleto: 0x80 opaco (InitRenderObject), menos, semitransparente (RenderObj_DrawSkinMeshAlpha, RenderObj_DrawSkinned) */
    u16 numAnims; /* 0x70: animaciones de pose (SkelAnim.numAnims); nadie lo lee */
    u16 numJoints; /* 0x72: articulaciones de la animación */
    SkelAnim *skel; /* 0x74: datos de animación del ObjDef; distinto de 0 = modelo con esqueleto (RenderObj_DrawSkinned, Obj_UpdatePose) */
    PoseAnim **poseAnims; /* 0x78: animaciones de pose del modelo con esqueleto, por número (0 = no la tiene) */
    struct SkinMesh *skinMesh; /* 0x7C: malla con esqueleto (de ObjDef.skinMesh): número de polígonos en +4 */
    struct SkinVertSet *skinVerts; /* 0x80: conjunto de vértices de la malla con esqueleto (de ObjDef.skinVerts): número de grupos en +4 (SkinVertSet.numGroups) */
    Bone *bones; /* 0x84: hueso raíz (de ObjDef.bones) */
    Quat *pose; /* 0x88: pose actual: un cuaternión por articulación */
    Quat *prevPose; /* 0x8C: pose al arrancar la animación, para la mezcla */
    Quat *poseBuf; /* 0x90: pose interpolada; pose apunta aquí cuando la pose se calcula */
    SVECTOR *jointPos; /* 0x94: posición de cada articulación (8 bytes: x, y, z de 16 bits) en el espacio del modelo: la leen la cámara de animación, las piezas y las armas */
    SVECTOR rootPos; /* 0x98: desplazamiento de la raíz en el fotograma actual (modelo con esqueleto; Obj_ApplyAnimMotion) */
    SVECTOR prevRootPos; /* 0xA0: desplazamiento de la raíz al arrancar la animación, para la mezcla */
    s16 zMin; /* 0xA8: profundidad mínima de las primitivas del objeto en el último dibujo (RenderObj_DrawSkinMesh y RenderObj_DrawSkinMeshAlpha); las piezas la restan antes de ordenarse en la tabla propia (+0xAC, el desplazamiento) */
    s16 zMax; /* 0xAA: ZMAX_TWO_PASS; bits 0–14: profundidad máxima de las primitivas del objeto en el último dibujo (RenderObj_DrawSkinMesh y RenderObj_DrawSkinMeshAlpha); bit 15: RenderObj_DrawSkinnedTwoPass dibuja la malla en la tabla propia y lo borra */
    s32 zShift; /* 0xAC: desplazamiento de la profundidad a la tabla de ordenación propia (lo escriben RenderObj_DrawSkinMesh y RenderObj_DrawSkinMeshAlpha; la única lectura, en RenderObj_DrawTris con raíz con esqueleto, no se alcanza: RenderObj_Draw manda ese caso a RenderObj_DrawPartTris) */
} RenderObj;

/* Un fichero del disco (CdStream.file, FileList_Find). */
typedef struct FileInfo {
    s32 pos; /* 0x0: posición en el disco (DsIntToPos) */
    s32 size; /* 0x4: tamaño en bytes */
    char name[16]; /* 0x8 */
} FileInfo;

/* Nodo de la lista de ficheros (g_FileList, FileList_Add). */
typedef struct FileEnt {
    struct FileEnt *next; /* 0x0 */
    FileInfo info; /* 0x4 */
} FileEnt;

/* Un flujo de lectura del CD (g_CdStreams[2]: 0 los compartimentos, 1 la música). CdStream_Open lo abre, CdStream_Read
   lee el tramo siguiente (en el callback de DsRead: los campos se leen como `volatile`) y CdStream_Refill vuelve a llenar
   el búfer desde su principio. */
typedef struct CdStream {
    FileInfo *file; /* 0x0: su entrada en la lista de ficheros */
    s32 loc; /* 0x4: sector siguiente que leer */
    s32 size; /* 0x8: tamaño del fichero en sectores */
    s32 done; /* 0xC: sectores leídos */
    s32 left; /* 0x10: sectores pedidos que quedan: CdStream_Open y CdStream_Refill lo ponen, CdStream_Read lo descuenta; nadie lo compara */
    u8 *buf; /* 0x14: dónde va el sector siguiente en el búfer */
    u8 *bufStart; /* 0x18: principio del búfer */
    s8 active; /* 0x1C: flujo abierto y con sectores por leer (CdStream_Open lo pone; 0 al acabar el fichero en CdStream_Read, o Music_Stop) */
    s8 unused1D; /* 0x1D: CdStream_Refill lo pone a 0; nadie más lo lee */
    u8 pad1E[2];
} CdStream;

/* Un suceso de la cola del locutor (g_SoundQueue: 8 entradas circulares, SoundQueue_Push / SoundQueue_Update):
   los argumentos de Sound_Play guardados hasta que acaba el sonido anterior y pasa su retardo. Los campos sin
   nombre claro llevan el de la Voice donde acaban. */
typedef struct SoundQueueEntry {
    s8 bank; /* 0x0: banco (Sound_Play a) */
    s8 snd; /* 0x1: muestra */
    u8 fadeN; /* 0x2: Voice.fadeN */
    u8 loop; /* 0x3: Voice.loop */
    s32 hOwner; /* 0x4: handle del objeto que suena (Handle_Set); 0, sin posición */
    s32 volume; /* 0x8: volumen */
    s32 volRand; /* 0xC: variación aleatoria del volumen (Voice.volRand) */
    s32 pitch; /* 0x10: Voice.pitch */
    s32 pitchRand; /* 0x14: Voice.pitchRand */
    s32 range; /* 0x18: Voice.range */
    s32 flags; /* 0x1C: Voice.flags */
    s16 used; /* 0x20: entrada ocupada */
    s16 delay; /* 0x22: fotogramas de espera tras el anterior; negativo, sin esperar a que acabe */
} SoundQueueEntry;

/* Bits de Attachment.flags. */
/* Banderas de AttachmentDef (Attachment_Launch) */
#define ATTL_SCATTER 0x80000000 /* en una dirección al azar, no hacia delante */
#define ATTL_DROP    0x20000000 /* se deja caer, sin velocidad ni giro */
#define ATTL_MASK    0xE0000000

/* Orden de Enemy_SetAttachments (EVAR_ATTACH); los bits bajos dicen a qué accesorios. Sin ninguna, lo suelta. */
#define ATTC_THROW_FWD    0x1000000 /* lanza la granada hacia el jugador, sin apuntar a su altura */
#define ATTC_THROW        0x2000000 /* lanza la granada al jugador */
#define ATTC_SHOW         0x4000000
#define ATTC_HIDE         0x8000000
#define ATTC_JOINT        0x10000000 /* lo pasa a otra articulación */
#define ATTC_DROP_GRENADE 0x20000000 /* deja caer la granada (accesorio 2) */

/* Attachment.flags */
#define ATT_SHOWN      0x1 /* se dibuja y puede soltarse */
#define ATT_FALLING    0x2 /* en el aire (Attachment_Fall) */
#define ATT_LANDED     0x4 /* ya soltado y en el suelo (Attachment_Fall, con ATT_ON_GROUND): no se vuelve a soltar */
#define ATT_SWAP_MODEL 0x8 /* cambia de modelo al morir */
#define ATT_ON_GROUND  0x10 /* en el suelo */
#define ATT_USED       0x20 /* granada ya soltada */
#define ATT_DROP       0x40 /* suelta el recogible de EntityDefEnemy.dropKind */

/* Accesorio de un modelo (0x144): un modelo propio puesto en una articulación de
   otro (Attachment_Place, Attachment_Draw). Las piezas del enemigo (en LEVEL, EnemyCtl.parts: arma, casco y granada), que salen
   despedidas al recibir un tiro o al morir (las lanza Attachment_Launch y las mueve Attachment_Fall hasta que se quedan
   en el suelo), y en LEVEL2P el arma y el casco del cuerpo visible del jugador. */
typedef struct Attachment {
    s32 flags; /* 0x0: ATT_* */
    s32 life; /* 0x4: fotogramas de vuelo que le quedan; a 0 se posa en el suelo */
    s32 joint; /* 0x8: articulación del enemigo en la que va (Attachment_Place; 0, ninguna: sale de la pieza del Obj); el arma
                  en 0x15, el casco en 0xD (la de los ojos) y la granada en 0x11 (Enemy_Create); de ella salen granada y
                  disparo (Grenade_Create, Bullet_Create); con ella distinta de 0, al soltarse toma los ángulos de su matriz */
    s32 maxBounces; /* 0xC: botes que da antes de pararse */
    s32 bounces; /* 0x10: botes dados */
    SVECTOR offset; /* 0x14: posición respecto a la articulación (Attachment_Place) */
    s32 friction; /* 0x1C: freno de la velocidad horizontal; cada bote lo divide entre 4 */
    s32 gravity; /* 0x20: se suma a vel.y (hasta 0x4B0000); cada bote lo divide entre 2 */
    Vec3 scale; /* 0x24: escala del modelo (la del enemigo: Enemy_InitAttachments) */
    Vec3 vel; /* 0x30: velocidad en 16.16 */
    Vec3 pos; /* 0x3C: posición en 16.16 */
    Vec3 prevPos; /* 0x48: posición del fotograma anterior: vuelve a ella (e invierte vel.x/z) si la nueva queda sin
                     suelo debajo (Attachment_Fall); con speed -1, Attachment_Launch saca de ella la velocidad */
    Vec3 spin; /* 0x54: giro por fotograma */
    Vec3 rot; /* 0x60: ángulos (se normalizan al posarse) */
    s16 axisJoints[4]; /* 0x6C: en un modelo sin esqueleto, dos pares de articulaciones que dan los ejes z (0x70→0x72) e y
                          (0x6C→0x6E) de su matriz (Attachment_Place) */
    MATRIX mtx; /* 0x74: su matriz en el mundo mientras va puesta (Attachment_Place, Attachment_SetGteMatrix) */
    RenderObj render; /* 0x94: su modelo (RenderObj_InitByType); render.hOwner es el enemigo y render.owner su RenderObj */
} Attachment;

/* PlayerCtl.ctlMode (Player_GetCtlMode): cómo mueve el stick la vista y la mira. En los dos primeros la mira se mueve
   libre por la pantalla y la vista solo gira al llegar al borde; en los demás el stick gira la vista. Con la mira
   libre (0, 1, 7, 8), el disparo va adonde apunta la mira. */
#define CMODE_AIM_SINGLE  0 /* apuntando con arma de tiro a tiro (pistolas, escopeta, Garand) */
#define CMODE_AIM_AUTO    1 /* apuntando con arma automática (subfusiles, BAR) */
#define CMODE_AIM_SNIPER  2 /* apuntando con el fusil de precisión (mira telescópica) */
#define CMODE_3           3 /* no los devuelve Player_GetCtlMode */
#define CMODE_4           4
#define CMODE_AIM_ROCKET  5 /* apuntando con el lanzacohetes (su mira, más a la derecha y arriba) */
#define CMODE_AIM_THROW   6 /* apuntando con granada o saludo: sin mira */
#define CMODE_SINGLE      7 /* sin apuntar, arma de tiro a tiro o de precisión (y por defecto) */
#define CMODE_AUTO        8 /* sin apuntar, arma automática */
#define CMODE_HEAVY       9 /* sin apuntar, lanzacohetes, granadas o saludo */

/* Clase de Obj.ctl: la reserva Obj_Create en Player_Create (0x310 bytes, visto también en ejecución) */
#ifndef LEVEL2P
typedef struct PlayerCtl {
    s32 flags; /* 0x0: PL_* */
    s32 flagsPrev; /* 0x4: flags del fotograma anterior */
    s32 lives; /* 0x8: LevelParams.lives al crearlo (Player_Init); nadie lo lee */
    u8 padC[0x28];
    s32 standHeight; /* 0x34: altura de colisión de pie (Obj.height; agachado, 0x500000) */
    s32 spentTimer; /* 0x38: fotogramas que quedan con todas las piezas en PART_SPENT (Obj_SetPartKinds, máscara 0xFFFF), 4 desde el fotograma 0 de una animación del canal 0 con el bit 0x8 de classes */
    s32 eyeHeightGoal; /* 0x3C: altura del ojo a la que va la cámara: -240 de pie, -80 agachado (-150 en la misión 5, nivel 4) */
    s32 fireDelay; /* 0x40: cadencia del arma actual (WeaponDef.fireDelay) */
    s32 autoFire; /* 0x44: cadencia del último disparo: positiva, el botón mantenido sigue disparando */
    s32 fireWait; /* 0x48: fotogramas hasta poder disparar otra vez */
    s32 recoil; /* 0x4C: retroceso acumulado: sube la mira (la parte alta, +0x4E, en píxeles); máximo 0xF0000 */
    s32 recoilAdd; /* 0x50: retroceso que añade cada fotograma: lo suben las ráfagas (armas 1, 6 y 11) */
    s8 slot; /* 0x54: ranura de arma actual (índice de ammo y clip) */
    u8 weapon; /* 0x55: arma actual: índice de la tabla de armas g_Weapons */
    s16 ammo[4]; /* 0x56: munición de reserva por ranura (-1, ranura vacía) */
    s16 ammoMax[4]; /* 0x5E: máximo de reserva de cada ranura (Player_AddAmmo; WeaponDef.ammoMax al empezar) */
    s16 clip[5]; /* 0x66: balas en el cargador por ranura */
    s32 ladderTop; /* 0x70: distinto de 0, el jugador está en una escalera: altura de su tope (Ladder_Update). Sin gravedad, el control de avance sube y baja (Player_ClimbLadder) y el jugador se pone de pie */
    s32 ladderTopPrev; /* 0x74: el ladderTop del fotograma anterior: al salir de la escalera se anula velY */
    u8 pad78[0x8];
    Vec3 knock; /* 0x80: empujón al recibir daño, x: dirección del causante */
    s32 wasOnGround; /* 0x8C: Obj.onGround del fotograma anterior; en LEVEL nadie lo lee (en LEVEL2P, PlayerBody_Update) */
    Vec3 aimAnchor; /* 0x90: posición al empezar a apuntar: mientras apunta se queda en ella */
    s32 aimStrafe; /* 0x9C: velocidad lateral suavizada mientras apunta */
    s32 hCamera; /* 0xA0: handle de su cámara (Camera_SetTarget) */
    u32 zoom; /* 0xA4: distancia de proyección (H) de su cámara: SetGeomScreen en Frame_Begin y la vista en Camera_UpdateView (400 al crear; más, campo más cerrado) */
    u32 zoomGoal; /* 0xA8: distancia de proyección a la que va el zoom: 0x98F la mira telescópica, 0x1DB el zoom suave */
    u32 zoomStep; /* 0xAC: paso del zoom: empieza en 1 y crece 2 por fotograma mientras es menor que 0x40 (se queda en 0x41) */
    void *savedOnDraw; /* 0xB0: el onDraw que tenía el objeto al inicializarse (Player_Init); nadie lo lee */
    s16 crossRangeX; /* 0xB4: recorrido máximo de la mira en x desde el centro: 0xD0 con ZOOM AIM, 0x40 sin ella */
    s16 crossRangeY; /* 0xB6: recorrido máximo de la mira en y: 0x56 o 0x1E */
    POLY_FT4 hudIcon[2]; /* 0xB8: icono del arma del HUD, uno por búfer de dibujo (Player_InitHud, Player_SetHudIcon) */
    char clipText[4]; /* 0x108: texto del HUD: balas en el cargador */
    char ammoText[4]; /* 0x10C: texto del HUD: munición de reserva */
    u8 pad110[0x8];
    s32 unused118; /* 0x118: -1 al inicializar (Player_Init); nadie más lo lee ni lo escribe en LEVEL ni en LEVEL2P (allí +0x6EC) */
    s32 throwCharge; /* 0x11C: carga del lanzamiento de granada: fotogramas con el botón mantenido, hasta 30 */
    s32 throwDelay; /* 0x120: fotogramas de animación antes de soltar la granada */
    s32 throwTimer; /* 0x124: lanzamiento en marcha: fotogramas desde que empezó (0, ninguno) */
    s32 fireHeld; /* 0x128: el botón de disparo estaba pulsado el fotograma anterior (granadas) */
    s32 unused12C; /* 0x12C: 0 en Player_Init y Player_Reset; nadie lo lee (LEVEL2P +0x700) */
    void *scopeDef; /* 0x130: ObjDef de la máscara de la mira telescópica (id 0x3C8662), o NULL */
    s32 optionsWait; /* 0x134: espera (30) que deja PlayerApplyOptions; corre en el cambio de mando siguiente (Player_Init la
                        borra), poniendo a cero velocidad y avance al empezar cada fotograma */
    s32 unused138; /* 0x138: 0 en Player_Init; nadie lo lee (LEVEL2P +0x70C) */
    s32 switching; /* 0x13C: cambio de arma en marcha (Player_HolsterWeapon → Player_SelectWeapon) */
    s16 restarts; /* 0x140: veces que ha empezado el nivel */
    s16 kills; /* 0x142: bajas */
    s32 hitsTaken; /* 0x144: impactos recibidos */
    s32 hits; /* 0x148: proyectiles del jugador que han dado en un perro, un objeto del escenario o un OBJ_TARGET (Player_CountHit, desde Obj_Hurt) */
    s32 meleeCount; /* 0x14C: contador que sube Player_CountMelee a la vez que la global g_LevelMelee (que no lee nadie, tampoco SHELL); lo pone a 0 Player_NewLife; nadie lo lee (LEVEL2P +0x720) */
    u8 pad150[0x2];
    u8 pad; /* 0x152: mando que lo maneja (0 o 1) */
    s8 padType; /* 0x153: tipo de mando con el que se aplicaron las opciones (0 digital); si cambia, PlayerApplyOptions */
    u16 knockFrames; /* 0x154: fotogramas que le quedan al empujón */
    u16 aimZoom; /* 0x156: copia de WeaponDef.aimZoom del arma actual (Player_SelectWeapon); nadie la lee */
    u8 pad158[0x20];
    s32 pitch; /* 0x178: cabeceo de la mirada, limitado a ±0x2AA0000 */
    s32 aimPitch; /* 0x17C: desvío de la mira en cabeceo, en unidades del stick. En los modos 0 y 1 lo acumula el stick y de él sale crossY (recortado a crossRangeY), y el cuerpo apunta a pitch - aimPitch × 4, más pitchOff. Con CTL_FREE_AIM mantenido, Player_CenterCrosshair lo amortigua a 3/4 por fotograma. En los demás modos vale 0 */
    s32 pitchOff; /* 0x180: diferencia entre el giro del objeto y el cabeceo */
    s32 yaw; /* 0x184: guiñada de la mirada; la cámara en primera persona la copia a lookYaw */
    s32 aimYaw; /* 0x188: desvío de la mira en guiñada, como aimPitch (crossX, crossRangeX) y con el cuerpo a yaw + aimYaw × 8. En los demás modos guarda el stick suavizado, que no se lee */
    s32 yawOff; /* 0x18C: diferencia entre el giro del objeto y la guiñada */
    s16 crossX; /* 0x190: mira en pantalla, x (0x100 el centro) */
    s16 crossY; /* 0x192: mira en pantalla, y (0x83 en reposo, 11 por debajo del centro de la vista, 0x78 más la parte alta de recoil) */
    s16 crossDX; /* 0x194: desplazamiento de la cruz proyectada respecto a la mira, x */
    s16 crossDY; /* 0x196: desplazamiento de la cruz proyectada, y */
    Vec3 aimFrom; /* 0x198: origen del rayo de la mira (Player_UpdateAim); Projectile_AimFromCamera pone ahí el proyectil y lo orienta hacia `aim` */
    Vec3 aim; /* 0x1A4: punto del mundo al que apunta la mira (Player_UpdateAim) */
    s32 hMount; /* 0x1B0: handle del arma fija a la que está subido (objeto de tipo 0x1772) */
    Vec3 mountSavedPos; /* 0x1B4: posición que tenía al subirse: vuelve a ella al bajar */
    s32 lastHitBy; /* 0x1C0: tipo del objeto que le hizo el último daño (va a Player_Die) */
    s32 dismountStamp; /* 0x1C4: fotograma en que se bajó del arma fija: ese fotograma no vuelve a subirse */
    u32 ctlMode; /* 0x1C8: modo de control (CMODE_*, Player_GetCtlMode), según el arma y si apunta */
    u32 ctlModePrev; /* 0x1CC: modo de control anterior */
    s16 unused1D0; /* 0x1D0: 0 en Player_Init; nadie lo lee (LEVEL2P +0x84C) */
    s16 unused1D2; /* 0x1D2: 0 en Player_Init; nadie lo lee (LEVEL2P +0x84E) */
    Flash flash; /* 0x1D4: fogonazo del arma (Flash_Init, Flash_Trigger, Flash_Draw) */
    u8 pad25C[0xB4];
} PlayerCtl;
#else
typedef struct PlayerCtl {
    s32 flags; /* 0x0: PL_* */
    s32 flagsPrev; /* 0x4: flags del fotograma anterior */
    s32 lives; /* 0x8: LevelParams.lives al crearlo (Player_Init); nadie lo lee */
    u8 padC[0x28];
    s32 standHeight; /* 0x34: altura de colisión de pie (Obj.height; agachado, 0x960000) */
    s32 spentTimer; /* 0x38: fotogramas que quedan con todas las piezas en PART_SPENT (Obj_SetPartKinds, máscara 0xFFFF), 4 desde el fotograma 0 de una animación del canal 0 con el bit 0x8 de classes */
    s32 eyeHeightGoal; /* 0x3C: altura del ojo a la que va la cámara: -240 de pie, -150 agachado */
    s32 fireDelay; /* 0x40: cadencia del arma actual (WeaponDef.fireDelay) */
    s32 autoFire; /* 0x44: cadencia del último disparo: positiva, el botón mantenido sigue disparando */
    s32 fireWait; /* 0x48: fotogramas hasta poder disparar otra vez */
    s32 recoil; /* 0x4C: retroceso acumulado: sube la mira (la parte alta, +0x4E, en píxeles); máximo 0xF0000 */
    s32 recoilAdd; /* 0x50: retroceso que añade cada fotograma: lo suben las ráfagas (armas 1, 6 y 11) */
    s8 slot; /* 0x54: ranura de arma actual (índice de ammo y clip) */
    u8 weapon; /* 0x55: arma actual: índice de la tabla de armas g_Weapons */
    s16 ammo[4]; /* 0x56: munición de reserva por ranura (-1, ranura vacía) */
    s16 ammoMax[4]; /* 0x5E: máximo de reserva de cada ranura (Player_AddAmmo; WeaponDef.ammoMax al empezar) */
    s16 clip[5]; /* 0x66: balas en el cargador por ranura */
    s32 ladderTop; /* 0x70: distinto de 0, el jugador está en una escalera: altura de su tope (Ladder_Update). Sin gravedad, el control de avance sube y baja (Player_ClimbLadder) y el jugador se pone de pie */
    s32 ladderTopPrev; /* 0x74: el ladderTop del fotograma anterior: al salir de la escalera se anula velY */
    u8 pad78[0x8];
    Vec3 knock; /* 0x80: empujón al recibir daño, x: dirección del causante */
    s32 wasOnGround; /* 0x8C: Obj.onGround del fotograma anterior; en LEVEL nadie lo lee (en LEVEL2P, PlayerBody_Update) */
    Vec3 aimAnchor; /* 0x90: posición al empezar a apuntar: mientras apunta se queda en ella */
    s32 aimStrafe; /* 0x9C: velocidad lateral suavizada mientras apunta */
    s32 hCamera; /* 0xA0: handle de su cámara (Camera_SetTarget) */
    RenderObj body; /* 0xA4: el cuerpo visible del jugador, el que ve el otro (Player_InitBody): por eso lo que en LEVEL va desde +0xA4 está aquí 0x5D4 más arriba, y desde `pitch`, 0x67C */
    MATRIX bodyMtx; /* 0x154: matriz del cuerpo visible: Player_Draw la pone en la del objeto (+0x340) mientras lo dibuja */
    s32 bodyFrame; /* 0x174: fotograma de la animación del cuerpo visible (16.16). PlayerBody_Advance */
    s32 bodyAnimSpeed; /* 0x178: velocidad de la animación del cuerpo visible (16.16 por fotograma). PlayerBody_AnimSpeed */
    u8 pad17C[0x74];
    s32 bodyAnim; /* 0x1F0: animación pedida para el cuerpo visible (índice de la tabla de PlayerBody_SetAnim) */
    Attachment bodyWeapon; /* 0x1F4: el arma del cuerpo visible (Player_InitBodyWeapon, de g_BodyWeapons por arma) */
    u8 pad338[0x4];
    s32 unused33C; /* 0x33C: -1 en Player_Init; nadie lo lee */
    Quat *basePose; /* 0x340: pose del cuerpo visible de la que parte Player_PoseBody (la de su RenderObj si no es la copia de +0x348) */
    u8 pad344[0x4];
    Quat pose[22]; /* 0x348: pose del cuerpo visible que monta Player_PoseBody */
    Quat armPose[22]; /* 0x3F8: pose de los brazos según la carga de la granada (Player_PoseBody) */
    s32 bodyAnimFlags; /* 0x4A8: banderas de la animación del cuerpo en curso (BODY_*) */
    s32 bodySpeedFactors[13]; /* 0x4AC: factores de la velocidad de las animaciones del cuerpo (BodyAnimDef.factorIdx; el 0 no se usa): 0x10000000 / (máximo + 1) de los ejes lateral (1 y 4), de avance (3 y 6) y de giro (8 y 11), con su opuesto, y ceros (Player_SetStanding, Player_SetCrouching) */
    Vec3 bodyMarkPos; /* 0x4E0: posición del objeto en el fotograma bodyMarkFrame de la animación del cuerpo (PlayerBody_Update, PlayerBody_UpdateDead) */
    s16 bodyMarkFrame; /* 0x4EC: -1 en Player_Init */
    u8 pad4EE[0x2];
    Attachment bodyHead; /* 0x4F0: lo que lleva el cuerpo visible en la cabeza (articulación 0xD: PlayerBody_InitHead) */
    CamMount cam; /* 0x634: de dónde sale la cámara que sigue al cuerpo visible (Camera_FromTargetAnim) */
    u8 pad648[0x18];
    s16 bodyLastFrame; /* 0x660: último fotograma de la animación del cuerpo en curso */
    u8 pad662[0x2];
    s16 armFrame; /* 0x664: fotograma de la pose de los brazos (animación 0x17) con las armas 3 y 10: sube de 2 en 2 hasta armFrameGoal (Player_PoseBody) */
    s16 armFrameGoal; /* 0x666: 0x18 o 0x30 (Player_ThrowGrenade, Player_Update) */
    Vec3 hitFrom; /* 0x668: posición (prevPos) del que le dio el último golpe (Player_OnDamage): PlayerBody_StartDeath orienta la caída con ella */
    s32 hurtAccum; /* 0x674: salud perdida hace poco: Player_OnDamage la suma (más de 0x5FFFF, PL_HURT_HARD; si no, PL_HURT) y se divide entre 2 cada fotograma */
    u32 zoom; /* 0x678: distancia de proyección (H) de su cámara: SetGeomScreen en Frame_Begin y la vista en Camera_UpdateView (400 al crear; más, campo más cerrado) */
    s32 zoomGoal; /* 0x67C: distancia de proyección a la que va el zoom: 0x98F la mira telescópica, 0x1DB el zoom suave */
    u32 zoomStep; /* 0x680: paso del zoom: empieza en 1 y crece 2 por fotograma mientras es menor que 0x40 (se queda en 0x41) */
    void *savedOnDraw; /* 0x684: el onDraw que tenía el objeto al inicializarse (Player_Init); nadie lo lee */
    s16 crossRangeX; /* 0x688: recorrido máximo de la mira en x desde el centro: 0xD0 con ZOOM AIM, 0x40 sin ella */
    s16 crossRangeY; /* 0x68A: recorrido máximo de la mira en y: 0x2B o 0xF (la mitad que en LEVEL: media pantalla) */
    POLY_FT4 hudIcon[2]; /* 0x68C: icono del arma del HUD, uno por DrawCtx.bufIdx, que en LEVEL2P es la vista: el jugador 1 usa el [0] y el 2 el [1] (Player_InitHud, Player_SetHudIcon) */
    char clipText[4]; /* 0x6DC: texto del HUD: balas en el cargador */
    char ammoText[4]; /* 0x6E0: texto del HUD: munición de reserva */
    u8 pad6E4[0x8];
    s32 unused6EC; /* 0x6EC: -1 al inicializar; nadie lo lee (LEVEL +0x118) */
    s32 throwCharge; /* 0x6F0: carga del lanzamiento de granada: fotogramas con el botón mantenido, hasta 30 */
    s32 throwDelay; /* 0x6F4: fotogramas de animación antes de soltar la granada */
    s32 throwTimer; /* 0x6F8: lanzamiento en marcha: fotogramas desde que empezó (0, ninguno) */
    s32 fireHeld; /* 0x6FC: el botón de disparo estaba pulsado el fotograma anterior (granadas) */
    s32 unused700; /* 0x700: 0 en Player_Init y Player_Reset; nadie lo lee (LEVEL +0x12C) */
    void *scopeDef; /* 0x704: ObjDef de la máscara de la mira telescópica (id 0x3C8662), o NULL */
    s32 optionsWait; /* 0x708: como en LEVEL (+0x134) */
    s32 unused70C; /* 0x70C: 0 en Player_Init; nadie lo lee (LEVEL +0x138) */
    s32 switching; /* 0x710: cambio de arma en marcha (Player_HolsterWeapon → Player_SelectWeapon) */
    s16 restarts; /* 0x714: vidas empezadas: Player_Init lo pone a 0 y Player_NewLife lo sube; en LEVEL2P nadie lo lee */
    s16 kills; /* 0x716: bajas */
    u8 pad718[0x4];
    s32 hits; /* 0x71C: aciertos (Player_CountHit, desde Obj_Hurt); nadie lo lee */
    s32 meleeCount; /* 0x720: lo sube Player_CountMelee (que en LEVEL2P no suma g_LevelMelee: solo la pone a 0 ResetLevelStats); nadie lo lee (LEVEL +0x14C) */
    u8 pad724[0x2];
    u8 pad; /* 0x726: mando que lo maneja (0 o 1) */
    s8 padType; /* 0x727: tipo de mando con el que se aplicaron las opciones (0 digital); si cambia, PlayerApplyOptions */
    u16 knockFrames; /* 0x728: fotogramas que le quedan al empujón */
    u16 aimZoom; /* 0x72A: copia de WeaponDef.aimZoom del arma actual (Player_SelectWeapon); nadie la lee */
    s32 powerFlags; /* 0x72C: potenciadores activos, un bit por clase (1 << clase). Lo ponen Powerup_Grant y lo quita Powerup_Expire */
    PowerupSlot powerups[4]; /* 0x730: potenciadores activos (Powerup_Grant; los cuenta numPowerups) */
    s16 numPowerups; /* 0x760: número de ranuras de potenciador ocupadas (powerups, hasta 4) */
    s16 fireShift; /* 0x762: potenciador «FIR» (powerFlags 8): Player_Fire divide el tiempo entre disparos por 2^fireShift (PickupCtl.u.fx.param) */
    s16 damageUpShift; /* 0x764: potenciador «DMX» (powerFlags 0x40): el daño que hace se multiplica por 2^damageUpShift */
    s16 damageDownShift; /* 0x766: potenciador «DMD» (powerFlags 0x80): el daño se divide por 2^damageDownShift */
    u16 airParam; /* 0x768: potenciador «AIR» (powerFlags 0x100): su PickupCtl.u.fx.param; nadie lo lee (con el potenciador, el salto sale a 1/4 de velocidad y la gravedad y su tope son 1/16: Obj_Move) */
    s16 slowShift; /* 0x76A: potenciador «SLW» (powerFlags 0x800): la velocidad se divide por 2^slowShift (Player_ClimbLadder y el movimiento con el mando) */
    s16 ctlScheme; /* 0x76C: esquema de mando cargado (PlayerApplyOptions; 5 si no es un mando analógico); los potenciadores «REV» y «RND» lo recargan */
    s16 ctlInvert; /* 0x76E: eje y invertido con que se cargó ctlScheme */
    char scoreText[3][0x20]; /* 0x770: textos del marcador: bajas de cada jugador y tiempo (Player_ShowScore) */
    s32 scoreShown; /* 0x7D0: 1 mientras se ve el marcador (Player_ShowScore); Player_Update lo abre o cierra con el botón 0x100 */
    u8 pad7D4[0x20];
    s32 pitch; /* 0x7F4: cabeceo de la mirada, limitado a ±0x2AA0000 */
    s32 aimPitch; /* 0x7F8: desvío de la mira en cabeceo, en unidades del stick. En los modos 0 y 1 lo acumula el stick y de él sale crossY (recortado a crossRangeY), y el cuerpo apunta a pitch - aimPitch × 4, más pitchOff. Con CTL_FREE_AIM mantenido, Player_CenterCrosshair lo amortigua a 3/4 por fotograma. En los demás modos vale 0 */
    s32 pitchOff; /* 0x7FC: diferencia entre el giro del objeto y el cabeceo */
    s32 yaw; /* 0x800: guiñada de la mirada; la cámara en primera persona la copia a lookYaw */
    s32 aimYaw; /* 0x804: desvío de la mira en guiñada, como aimPitch (crossX, crossRangeX) y con el cuerpo a yaw + aimYaw × 8. En los demás modos guarda el stick suavizado, que no se lee */
    s32 yawOff; /* 0x808: diferencia entre el giro del objeto y la guiñada */
    s16 crossX; /* 0x80C: mira en pantalla, x (0x100 el centro) */
    s16 crossY; /* 0x80E: mira en pantalla, y (0x47 en reposo, 11 por debajo del centro de la vista, 0x3C más la parte alta de recoil) */
    s16 crossDX; /* 0x810: desplazamiento de la cruz proyectada respecto a la mira, x */
    s16 crossDY; /* 0x812: desplazamiento de la cruz proyectada, y */
    Vec3 aimFrom; /* 0x814: origen del rayo de la mira (Player_UpdateAim); Projectile_AimFromCamera pone ahí el proyectil y lo orienta hacia `aim` */
    Vec3 aim; /* 0x820: punto del mundo al que apunta la mira (Player_UpdateAim) */
    s32 hMount; /* 0x82C: handle del arma fija a la que está subido (objeto de tipo 0x1772) */
    Vec3 mountSavedPos; /* 0x830: posición que tenía al subirse: vuelve a ella al bajar */
    s32 lastHitBy; /* 0x83C: tipo del objeto que le hizo el último daño (va a Player_StartDeath) */
    s32 dismountStamp; /* 0x840: fotograma en que se bajó del arma fija: ese fotograma no vuelve a subirse */
    u32 ctlMode; /* 0x844: modo de control (Player_GetCtlMode), el mismo reparto que en LEVEL */
    u32 ctlModePrev; /* 0x848: modo de control anterior */
    s16 unused84C; /* 0x84C: 0 en Player_Init; nadie lo lee (LEVEL +0x1D0) */
    s16 unused84E; /* 0x84E: 0 en Player_Init; nadie lo lee (LEVEL +0x1D2) */
    Flash flash; /* 0x850: fogonazo del arma (Flash_Init, Flash_Trigger, Flash_Draw) */
    u8 pad8D8[0x4];
    u32 respawnTime; /* 0x8DC: g_TickCount en que el jugador muerto vuelve solo (muerte + 300); antes, con un botón si la animación del cuerpo acabó */
    s32 killsBlockUntil; /* 0x8E0: momento (g_TickCount) hasta el que dura la espera tras quedar en negativo (150): en ella, la primera baja con kills a 0 no cuenta y solo acaba la espera (Player_AddKills) */
    u8 pad8E4[0xB0];
} PlayerCtl;
#endif

/* Lista de piezas de un enemigo (EnemyCtl +0x18): las recorren Attachments_Draw, Enemy_SetAttachments y Enemy_UpdateAttachments. */
typedef struct AttachList {
    s32 n; /* 0x0: piezas en uso (Enemy_InitAttachments: como mucho 3) */
    Attachment part[3]; /* 0x4: arma, casco y granada */
} AttachList;

/* Nube de polvo de un impacto en un enemigo (0x24; EnemyCtl.dust): DustPuff_Add, DustPuffs_Update, DustPuffs_Draw. */
typedef struct DustPuff {
    s32 flags; /* 0x0: PUFF_USED */
    s32 life; /* 0x4: fotogramas que le quedan (60 al salir) */
    s32 angle; /* 0x8: giro en la pantalla (RotMatrixZ) */
    s32 spin; /* 0xC: lo que se suma a angle cada fotograma */
    Vec3 pos; /* 0x10: posición en 16.16; sube una unidad por fotograma */
    s32 scale; /* 0x1C: escala en 16.16 (0x20000) */
    u8 r; /* 0x20: color, se apaga un octavo por fotograma */
    u8 g; /* 0x21 */
    u8 b; /* 0x22 */
    u8 pad23;
} DustPuff;

/* Bits de BloodDrop.flags */
#define BLOOD_USED   0x1
#define BLOOD_LINE   0x4 /* en el aire: se dibuja como un rectángulo con textura (POLY_FT4) estirado entre la posición anterior y el doble del paso */
#define BLOOD_LANDED 0x8 /* en el suelo */

/* Gota de sangre de un enemigo que recibe un tiro (0x74; EnemyCtl.blood): Blood_Add, Blood_Update,
   Blood_Land, Blood_Draw. Cae hasta el suelo del enemigo (Obj.floorY) y allí se queda como una mancha (un cuadrado plano). */
typedef struct BloodDrop {
    s32 flags; /* 0x0: BLOOD_*; 0x30 y el fl de Blood_Add al salir */
    s32 life; /* 0x4: fotogramas que le quedan */
    s32 angle; /* 0x8: al azar al salir; Blood_Update le suma spin; nadie lo lee */
    s32 spin; /* 0xC: lo que se suma a angle cada fotograma en el aire (0: Blood_Add) */
    s32 unused10; /* 0x10: 0x10000 al salir; nadie lo lee */
    s32 friction; /* 0x14: freno de vel.x y vel.z */
    s32 gravity; /* 0x18: se suma a vel.y, que no pasa del doble */
    Vec3 vel; /* 0x1C: velocidad en 16.16 */
    Vec3 startPos; /* 0x28: posición al salir */
    Vec3 pos; /* 0x34: posición en 16.16 */
    Vec3 prevPos; /* 0x40: posición del fotograma anterior: el rectángulo de la gota en el aire va de ella al doble del paso */
    s8 unused4C; /* 0x4C: 0x3C al salir; nadie lo lee */
    s8 unused4D; /* 0x4D: 0 al salir; nadie lo lee */
    s8 unused4E; /* 0x4E: 0 al salir; nadie lo lee */
    u8 pad4F;
    SVECTOR quad[4]; /* 0x50: esquinas del cuadrado en el suelo (Blood_Land las gira y las lleva a pos) */
    u8 w; /* 0x70: medio lado del cuadrado, en x (Blood_Add pone size + 15; Blood_Draw lo pisa a 12 en cada fotograma en el aire con BLOOD_LINE) */
    u8 h; /* 0x71: en z */
    u8 pad72[2];
} BloodDrop;

/* Bloque de control de un enemigo (Obj.ctl, 0xBF0; antes Ctl_54E4C): lo crean Enemy_Create (tipo 0x1402) y
   Dog_Create (el perro, 0x1405, que solo usa el polvo y la sangre). */
/* Arma de un enemigo (g_EnemyWeapons, 0x30 bytes, cuatro): la variable 0xF del enemigo la elige (Enemy_Create busca la de
 * su modelo de arma) y Enemy_Fire dispara con ella. */
typedef struct EnemyWeapon {
    s32 model; /* 0x0: modelo del arma (ObjDef): Enemy_Create elige el arma por él y Pickup_Drop lo suelta al morir */
    s32 kind; /* 0x4: proyectil: 0x1773 cohete (Rocket_Create); el resto, bala (Bullet_Create) */
    s32 barrelRear; /* 0x8: punto de atrás del cañón (Weapon_GetBarrelPoints): con barrelTip da la dirección del disparo */
    s32 barrelTip; /* 0xC: punto de la boca del cañón: de ahí sale el proyectil, y su mitad baja es el vértice del fogonazo
                      (Flash_Init) */
    u8 shotWait; /* 0x10: espera entre disparos de una ráfaga (+ azar de shotWaitRnd) */
    u8 pad11[3];
    s32 shotWaitRnd; /* 0x14 */
    u8 burst; /* 0x18: disparos por ráfaga (+ azar de burstRnd) */
    u8 pad19[3];
    s32 burstRnd; /* 0x1C */
    u8 pause; /* 0x20: espera entre ráfagas (+ azar de pauseRnd) */
    u8 pad21[3];
    s32 pauseRnd; /* 0x24 */
    s32 snd; /* 0x28: sonido del disparo (< 0: ninguno) */
    s32 sndBank; /* 0x2C: banco del sonido (< 0: el del modelo) */
} EnemyWeapon;

/* Accesorio suelto de un enemigo (g_AttachmentDefs, 0x3C bytes, una por accesorio de EnemyCtl.parts: arma, casco, granada): cómo
 * sale despedida (Attachment_Launch), con qué modelo, cómo suena al caer y cómo se queda (Enemy_SetAttachments, Enemy_UpdateAttachments,
 * Enemy_OnDamage). */
typedef struct AttachmentDef {
    s32 life; /* 0x0: fotogramas que dura suelta */
    s32 maxBounces; /* 0x4: botes */
    s32 friction; /* 0x8 */
    s32 gravity; /* 0xC */
    s32 speed; /* 0x10: velocidad horizontal al soltarla, hacia donde mira el jugador (16.16; -1, la que llevaba) */
    s32 velY; /* 0x14: velocidad vertical al soltarla */
    s32 launchArg6; /* 0x18: séptimo parámetro de Attachment_Launch (`unused`, el 6 contando desde 0), que no lo usa */
    s32 spin; /* 0x1C: giro al azar por fotograma, como mucho */
    s32 model; /* 0x20: modelo que pasa a tener al soltarla o al morir el enemigo (0, el mismo) */
    s32 sound; /* 0x24: sonido al caer (-1, ninguno) */
    s32 soundRnd; /* 0x28: azar que se suma al sonido */
    s32 soundBank; /* 0x2C: banco del sonido (< 0, el del modelo del enemigo) */
    Vec3 restRot; /* 0x30: ángulo en el que se queda al pararse (Enemy_UpdateAttachments): x; y no se lee; z con el signo del
                     que llevaba */
} AttachmentDef;

/* Datos de control de un enemigo. Los enemigos no salen en el modo de dos jugadores: de la clase de LEVEL solo queda lo
 * que lee Enemy_Fire (arma y fogonazo), en los mismos offsets. */
#ifndef LEVEL2P
typedef struct EnemyCtl {
    s32 bloodLive; /* 0x0: quedan gotas por dibujar (Blood_Update): se dibujan */
    s32 dustLive; /* 0x4: quedan nubes de polvo (DustPuffs_Update) */
    u8 pad8[0x8];
    u8 fireStatePrev; /* 0x10: fireState del fotograma anterior (Enemy_Fire); nadie lo lee */
    u8 fireState; /* 0x11: orden de disparo de la animación (EVAR_FIRE): EFIRE_*: 0 nada, 2 un tiro apuntado, 1/3/4 ráfaga
                     (3 sin apuntar, 4 sin mirar el ángulo); Enemy_Fire la vuelve a 0 tras el tiro único */
    u8 pauseLeft; /* 0x12: fotogramas que faltan para la siguiente ráfaga (EnemyWeapon.pause + azar) */
    u8 burstLeft; /* 0x13: tiros que le quedan a la ráfaga; a 0 pide a la animación que pare (Obj.request REQ_BURST_END) */
    u8 shotWait; /* 0x14: fotogramas hasta el siguiente tiro de la ráfaga */
    u8 pad15[0x3];
    AttachList parts; /* 0x18: arma, casco y granada (Enemy_InitAttachments) */
    DustPuff dust[5]; /* 0x3E8: nubes de polvo (Enemy_SpawnHitFx) */
    BloodDrop blood[15]; /* 0x49C: gotas de sangre (Enemy_SpawnHitFx) */
    Flash flash; /* 0xB68: fogonazo del arma (sale del vértice EnemyWeapon +0xC del modelo del arma) */
} EnemyCtl;
#else
typedef struct EnemyCtl {
    u8 pad0[0x10];
    u8 fireStatePrev; /* 0x10: fireState del fotograma anterior (Enemy_Fire); nadie lo lee */
    u8 fireState; /* 0x11: orden de disparo de la animación (EVAR_FIRE): EFIRE_*: 0 nada, 2 un tiro apuntado, 1/3/4 ráfaga
                     (3 sin apuntar, 4 sin mirar el ángulo); Enemy_Fire la vuelve a 0 tras el tiro único */
    u8 pauseLeft; /* 0x12: fotogramas que faltan para la siguiente ráfaga (EnemyWeapon.pause + azar) */
    u8 burstLeft; /* 0x13: tiros que le quedan a la ráfaga; a 0 pide a la animación que pare (Obj.request REQ_BURST_END) */
    u8 shotWait; /* 0x14: fotogramas hasta el siguiente tiro de la ráfaga */
    u8 pad15[0xB53];
    Flash flash; /* 0xB68: fogonazo del arma */
} EnemyCtl;
#endif

/* Arma del cuerpo visible (g_BodyWeapons, por arma; Player_InitBodyWeapon). */
typedef struct BodyWeapon {
    s32 model; /* 0x0 */
    s32 joint; /* 0x4: articulación en la que va */
    SVECTOR offset; /* 0x8: su posición */
} BodyWeapon;

/* Animación del cuerpo visible (g_BodyAnims; PlayerBody_SetAnim). */

/* PickupCtl del recogible que suelta un jugador al morir (Player_DropPowerup; lo lee Powerup_OnTouchDrop): desde +0x24
 * lleva su munición en lugar del efecto. */
typedef struct DropCtl {
    u8 pad0[0x20]; /* como en PickupCtl */
    s32 hPlayer; /* 0x20: dueño (g_pDropOwner, que va alternando entre los dos) */
    u16 ammo[4]; /* 0x24: munición de cada arma (0, no la lleva) */
    u8 slots[4]; /* 0x2C: ranura de cada una */
} DropCtl;

/* Una pieza de un Obj (Obj.parts[Obj.numParts], 0x48 bytes): copia de la pieza de su ObjDef (+0xC0) con su propio
   RenderObj en +0x3C. Antes `Obj304`. */
typedef struct ObjPart {
    s32 touched; /* 0x0: 1 si ha tocado una pieza de otro objeto (Obj_PartsTouch); Obj_ClearPartsTouched lo pone a 0 */
    s32 zoneMask; /* 0x4: bits de zona del cuerpo: Obj_SetPartKinds cambia las piezas cuyo zoneMask cruza su máscara; en LEVEL2P, con el potenciador «ACH», la zona 0x200 recibe el doble del daño sin escalar (salvo una explosión) y las demás 1 */
    s32 kind; /* 0x8: clase de pieza: 5, 6 y 9 hacen daño (golpe, disparo); 8 solo cuenta contra el tipo 0x1B; 7, sin choque */
    s32 baseKind; /* 0xC: clase original: Obj_SetPartKinds la restaura con un argumento menor que 0 */
    s32 damage; /* 0x10: daño que hace la pieza (16.16) */
    s32 baseDamage; /* 0x14: daño original, que Obj_SetPartKinds restaura igual */
    struct RenderObj *render; /* 0x18: el RenderObj del objeto (Obj_Create); 0, la pieza no tiene punto (Obj_CalcHitPoints la salta) */
    u16 joint0; /* 0x1C: el punto es el medio de las articulaciones joint0 y joint1; 0xFFFF, el fijo `offset`; 0xFFFE, el fijo a la altura del ojo */
    u16 joint1; /* 0x1E */
    VECTOR pos; /* 0x20: posición de la pieza en el mundo (enteros; Obj_CalcHitPoints), para la línea de visión del golpe */
    s32 baseRadius; /* 0x30: radio original, que Obj_SetPartKinds restaura igual */
    s32 radius; /* 0x34: radio de la esfera de choque */
    s32 radiusSq; /* 0x38: su cuadrado (Obj_RayParts) */
    struct RenderObj *ownRender; /* 0x3C: RenderObj propio de la pieza (la explosión crea uno con RenderObj_InitByType; Explosion_OnDelete lo libera), o 0 */
    SVECTOR offset; /* 0x40: desplazamiento del punto desde la articulación joint0 (girado con ella) */
} ObjPart;

/* Pared que ve la sonda de Obj_SlideOnWalls (0x10 bytes). */
typedef struct AiWallHit {
    SVECTOR plane; /* 0x0: normal del plano de la pared (en .pad, el término independiente del plano, ZoneTri.d) */
    s32 dist; /* 0x8: distancia del objeto al plano */
    s32 cross; /* 0xC: componente y del producto vectorial del frente por la normal: de qué lado queda (Ai_AvoidWalls gira
                  hacia el otro) */
} AiWallHit;

/* Paredes cercanas de un objeto con IA (AiBlock +0xEC): Obj_SlideOnWalls se queda con la más cercana de cada dirección y
 * enciende su bit de AiBlock.status; Ai_AvoidWalls gira un cuarto de vuelta respecto a ella. */
typedef struct AiWalls {
    SVECTOR dir; /* 0x0: frente con el que se sondeó (el del objeto, al revés con AiBlock.wallReverse); nadie lo lee */
    AiWallHit hit[3]; /* 0x8: la pared de delante (status 4), la de un lado (8) y la del otro (0x10) */
} AiWalls;

/* Lo que cuelga de Obj + 0x38C: el bloque de IA, `calloc(0x124)` de AiBlock_Alloc (solo las tres creadoras de
   IA de LEVEL lo piden; en LEVEL2P queda a 0 y el código que lo lee no se ejecuta). */
typedef struct AiBlock {
    s32 unused0; /* 0x0: solo lo escribe AnimCmd_SetBehaviour (-10, al empezar a bordear paredes); nadie lo lee */
    s32 modes; /* 0x4: AI_*: comportamientos que corre Ai_Step cada fotograma */
    s32 status; /* 0x8: AIS_*: resultado del paso; Ai_Step limpia 1, 2 y 0x20 cada fotograma */
    u8 padC[0x4];
    struct Obj *targetObj; /* 0x10: objeto al que persigue o del que huye (Ai_Chase) */
    u8 pad14[0x4];
    s32 speed; /* 0x18: cruiseSpeed, o el factor 16.16 (dist << 16) / slowDist al acercarse (Ai_TurnToward); solo llega al parámetro sin usar de Ai_AvoidWalls: sin efecto */
    u8 pad1C[0x20];
    s32 pointIdx; /* 0x3C: punto de la escena al que va (comportamiento 0x800, Ai_GoToScenePoint): índice de ScenePoint */
    s32 goalPoint; /* 0x40: punto al que va (SVECTOR *; Ai_GoToPoint) */
    u8 pad44[0xC];
    s32 chaseVar; /* 0x50: variable del objeto de Ai_Chase (orden de comportamiento 0x4000, su tercer parámetro): Ai_Step se la
                       pasa y Ai_Chase no la usa. Las de cada comportamiento van en +0x50 + 4 × su bit (pointDistVar, goalDistVar) */
    u8 pad54[0x28];
    s32 pointDistVar; /* 0x7C: variable del objeto donde Ai_GoToScenePoint escribe la distancia que falta (0 al llegar) */
    s32 goalDistVar; /* 0x80: variable del objeto donde Ai_GoToPoint escribe la distancia que falta (0 al llegar) */
    u8 pad84[0x8];
    s32 approach; /* 0x8C: distinto de 0 mientras va al punto de aproximación (approachX/Z), antes de ir al punto de la escena */
    u8 pad90[0x4];
    Vec3 last; /* 0x94: posición del objeto al empezar el paso (Ai_Step la copia); nadie la lee */
    SVECTOR target; /* 0xA0: punto de la escena de pointIdx al que se dirige el objeto (Ai_SetScenePoint); Ai_GoToPoint va a goalPoint */
    s16 arriveDist; /* 0xA8: distancia a la que da el punto por alcanzado (Obj.state 0x400000) */
    s16 eyeJoint; /* 0xAA: articulación desde la que mira (0xD en los enemigos: Ai_CanSee, Obj_JointPos) */
    s16 approachX; /* 0xAC: punto de aproximación al punto de la escena (Ai_SetScenePoint), x */
    s16 approachZ; /* 0xAE: punto de aproximación, z */
    s16 detectRange; /* 0xB0: alcance con el que percibe al jugador (EntityDefEnemy.detectRange; un cuarto menos si va agachado: AnimCmd_Query 11) */
    s16 sightRange; /* 0xB2: alcance de la vista (EntityDefEnemy.sightRange, Ai_CanSee) */
    s16 fovHalf; /* 0xB4: medio campo de visión en unidades de ángulo: Ai_CanSee no ve lo que queda más lejos del frente */
    s16 heldPoint; /* 0xB6: punto de la escena que tiene ocupado (-1, ninguno): Ai_ReleaseScenePoint lo suelta */
    s16 path; /* 0xB8: ruta que sigue: índice de g_Paths */
    s16 pathMode; /* 0xBA: cómo recorre la ruta: 0 en bucle hacia delante, 1 en bucle hacia atrás, 2 ida y vuelta */
    s16 waypoint; /* 0xBC: punto de la ruta al que va */
    s16 pathStep; /* 0xBE: paso entre puntos de la ruta: 1 o -1 */
    s16 wallSide; /* 0xC0: lado de la pared que bordea (comportamiento 4: 0 o 1): índice de wallProbe; va a Ai_AvoidWalls */
    s16 slowDist; /* 0xC2: distancia a la que empieza a frenar (0, no frena) */
    s16 radius; /* 0xC4: Obj.radius al crear: Ai_ResetSize lo devuelve y Ai_TurnToward lo escala por Obj.velScale al frenar */
    s16 boundRadius; /* 0xC6: Obj.boundRadius al crear: Ai_ResetSize y Ai_TurnToward (sin frenar) lo devuelven, AnimCmd_SnapToScenePoint pone la mitad en un punto con id; Ai_InSightsOf */
    u16 aimSpread; /* 0xC8: dispersión de sus disparos (EntityDefEnemy.spread, Enemy_Fire) */
    s16 wallRadius; /* 0xCA: Obj.wallRadius sin escalar (al crear; Ai_ResetSize lo devuelve, Ai_TurnToward lo escala por Obj.velScale y AnimCmd_SnapToScenePoint pone la mitad) */
    s16 wallProbe[2]; /* 0xCC: al bordear paredes (comportamiento 4), alcance de la sonda de cada lado (wallSide) en este paso:
                         Ai_TurnToward lo escala con la velocidad y Obj_SlideOnWalls lo usa y lo devuelve a wallProbeBase */
    s16 wallProbeBase[2]; /* 0xD0: alcance de la sonda de cada lado sin escalar (100 en los enemigos; Ai_ResetSize) */
    s16 turnRate; /* 0xD4: giro máximo por fotograma al perseguir */
    u8 padD6[0x2];
    s32 wallReverse; /* 0xD8: distinto de 0, al bordear paredes sondea hacia atrás (Obj_SlideOnWalls invierte el frente) */
    s32 cruiseSpeed; /* 0xDC: velocidad de crucero (0x10000 al crear): solo pasa a `speed`, que no tiene efecto */
    Vec3 savedPos; /* 0xE0: posición guardada (variable 0x6A de Obj_SetVar: 0 la guarda, otro valor devuelve el objeto a ella) */
    AiWalls walls; /* 0xEC: paredes cercanas del último paso (Obj_SlideOnWalls; las lee Ai_AvoidWalls) */
} AiBlock;

/* Ctl.flags: qué hace al soltar los botones */
#define CTL_VALUE_MASK  0x6
#define CTL_VALUE_RESET 0x2 /* el valor vuelve a 0 */
#define CTL_SPEED_MASK  0x18
#define CTL_SPEED_BRAKE 0x8 /* frena; con 0, para en seco */

typedef struct Ctl {
    u32 btnNeg;   /* con invert a 0, este botón da el sentido negativo */
    u32 btnPos;
    u32 button;   /* si no es 0 (y se pide), solo cuenta según este botón: */
    s32 buttonHeld; /* 1, pulsado; 0, suelto */
    s32 valueNeg; /* el máximo con el signo de cada botón; nadie los lee */
    s32 valuePos;
    s32 base;     /* valor de referencia para las operaciones de CtlDigitalSetValue */
    s32 max;
    s32 invert;
    s32 value;
    s32 accel;
    s32 speed;
    s32 flags;    /* CTL_VALUE_*, CTL_SPEED_* */
} Ctl;

/* Los cuatro ejes de los sticks de un mando (g_PadSticks). */
typedef union PadSticks {
    u8 axis[4]; /* 0x80 en el centro */
    s32 all;
} PadSticks;

/* Configuración de un eje analógico. 4 por mando. */
typedef struct AxisCfg {
    s32 stick;    /* eje del stick que lee (byte 0–3 de g_PadSticks); su calibración en g_CtlAxisCalib da min/max/center */
    u32 button;   /* si no es 0 (y se pide), el eje solo cuenta según este botón: */
    s32 buttonHeld; /* 1, pulsado; 0, suelto */
    u8 min;
    u8 max;
    u8 center;    /* por debajo, valor negativo; de 0xA6 en adelante, positivo */
    u8 unusedF;  /* bytes 3 y 4 de la calibración (por defecto, el centro, como `center`); se copian y no se leen */
    u8 unused10;
    s32 gainLo;   /* 0x7FFF / (center - min) */
    s32 gainHi;   /* 0x7FFF / (max - center) */
    s32 base;
    s32 scale;
    s32 invert;
} AxisCfg;

/* Nodo del árbol de la rejilla de suelo de una zona (Zone.nodes, 8 bytes; Coll_FindFloor, Zone_FindFloor). Con lo < 0 es
   una hoja: ~lo polígonos desde Zone.indices[hi] y `data` es lo que devuelve; si no, corta en x (hi >= 0) o en z (hi < 0)
   a `split` del borde de la celda, con los hijos en lo y hi (o ~hi). */
typedef struct FloorNode {
    s16 lo; /* 0x0 */
    s16 hi; /* 0x2 */
    u16 split; /* 0x4 */
    u16 data; /* 0x6 */
} FloorNode;

/* Triángulo de pared que toca el objeto (g_WallHits; Walls_CollectTris lo llena y Obj_SlideOnWalls lo lee). */
typedef struct WallHit {
    SVECTOR v[3]; /* 0x0 */
    SVECTOR normal; /* 0x18: con el término independiente del plano en pad (Walls_CollectTris); nadie la lee */
} WallHit;

/* Zona de colisión de un compartimento (0x28 bytes; Zone_Init la rellena con la cabecera de su archivo): el rectángulo y
   la rejilla de suelo, con sus tablas detrás de la cabecera. */
typedef struct Zone {
    s16 x0; /* 0x0: rectángulo en x y z (Zone_FindFloor parte de x0, z0) */
    s16 z0; /* 0x2 */
    s16 x1; /* 0x4 */
    s16 z1; /* 0x6 */
    s16 numNodes; /* 0x8 */
    s16 numIndices; /* 0xA */
    u16 numTris; /* 0xC: ZoneFile.numTris; nadie lo lee */
    s16 numVerts; /* 0xE */
    s16 numNormals; /* 0x10 */
    u8 pad12[0x2];
    FloorNode *nodes; /* 0x14: árbol de la rejilla */
    s16 *indices; /* 0x18: listas de polígonos de las hojas */
    SVECTOR *verts; /* 0x1C: vértices */
    SVECTOR *normals; /* 0x20: normales (1.15): y < 0 mira hacia arriba (suelo), y > 0 hacia abajo; pared si |y| es menor
                         que la mayor horizontal (Wall_TestTri) */
    ZoneTri *tris; /* 0x24: triángulos */
} Zone;

/* Tramo que Coll_RayTris corta con los triángulos de una hoja del árbol de colisión (en el scratchpad, 0x1F800000). */
typedef struct CollRay {
    SVECTOR p0;     /* 0x0: extremos */
    SVECTOR p1;     /* 0x8 */
    SVECTOR hit;    /* 0x10: punto de corte (respecto a p0, y luego absoluto) */
    SVECTOR dir;    /* 0x18: p1 - p0 */
    SVECTOR e1;     /* 0x20: del vértice al punto */
    SVECTOR e2;     /* 0x28: lado del triángulo */
    SVECTOR cross;  /* 0x30: e1 x e2 */
    ZoneTri *tris;  /* 0x38 */
    s16 *list;      /* 0x3C: triángulos de la hoja */
    s32 count;      /* 0x40 */
    SVECTOR *outNrm; /* 0x44: normal del triángulo, con su término independiente en pad */
    SVECTOR *outHit; /* 0x48 */
    s32 limit;      /* 0x4C: fracción del tramo (4.12) del corte más cercano hasta ahora */
    s32 best;       /* 0x50: igual, en esta hoja */
    s32 found;      /* 0x54: triángulo cortado (-1, ninguno) */
    s32 minY;       /* 0x58 */
    s32 maxY;       /* 0x5C */
    SVECTOR *nrm;   /* 0x60: normal y vértices del triángulo */
    SVECTOR *v0;    /* 0x64 */
    SVECTOR *v1;    /* 0x68 */
    SVECTOR *v2;    /* 0x6C */
    TraceHit *outInfo; /* 0x70 */
    s32 mask;       /* 0x74: el `mask` de Coll_TraceTree; nadie la lee (y todos los World_TraceLine pasan 0) */
} CollRay;

/* Lo que queda por recorrer del árbol de una zona: el nodo, su rectángulo y el trozo de tramo que cae en él. */
typedef struct CollNode {
    s16 pad0;
    s16 node;  /* 0x2 */
    s16 x0;    /* 0x4 */
    s16 x1;    /* 0x6 */
    s16 z0;    /* 0x8 */
    s16 z1;    /* 0xA */
    s32 sx;    /* 0xC */
    s32 ex;    /* 0x10 */
    s32 sz;    /* 0x14 */
    s32 ez;    /* 0x18 */
} CollNode;

/* Cabecera del archivo de una zona de colisión (Zone_Init, 0x12 bytes): los contadores, en otro orden que en Zone;
 * detrás van los nodos, los índices, los vértices (alineados a 4), las normales y los triángulos. */
typedef struct ZoneFile {
    u16 x0; /* 0x0 */
    u16 z0; /* 0x2 */
    u16 x1; /* 0x4 */
    u16 z1; /* 0x6 */
    u16 numNodes; /* 0x8 */
    u16 numIndices; /* 0xA */
    u16 numVerts; /* 0xC */
    u16 numNormals; /* 0xE */
    u16 numTris; /* 0x10 */
} ZoneFile;

/* Bloque ctl de una escalera (Ladder_Create). */
typedef struct LadderCtl {
    s32 radius; /* 0x0: distancia en XZ hasta la que el jugador la usa (EntityDef.sizeX) */
    s32 top; /* 0x4: altura del tope (la de la entidad menos EntityDef.sizeY): va a PlayerCtl.ladderTop */
} LadderCtl;

/* Una cara del TSP de un compartimento (TspHeader.facesOff, 16 bytes): TexAnim_ApplyFrame le cambia coordenadas, CLUT y página. */
typedef struct TspFace {
    StripTri tri; /* 0x0: vértices */
    u16 uv0; /* 0x6 */
    u16 clut; /* 0x8 */
    u16 uv1; /* 0xA */
    u16 tpage; /* 0xC */
    u16 uv2; /* 0xE */
} TspFace;

/* Una textura animada del TSP (TspHeader.texAnimsOff; una tras otra, `size` bytes cada una): las caras que cambia y,
 * por fotograma, cinco u16 por cara (TspFace desde uv0). */
typedef struct TexAnimDef {
    s32 size; /* 0x0: bytes hasta la siguiente */
    u8 pad4[0x4];
    s32 mode; /* 0x8: cómo avanza */
    u32 id; /* 0xC: la que nombra el guion; con id < 0x63 su fotograma se guarda en g_TexAnimFrames, con más no */
    u16 frames; /* 0x10: número de fotogramas */
    u16 numFaces; /* 0x12: caras que cambia */
    u16 facesOff; /* 0x14: índices de sus caras (u16), desde la definición */
    u16 uvsOff; /* 0x16: los fotogramas (numFaces * 10 bytes cada uno), desde la definición */
} TexAnimDef;

/* Estado de una textura animada de un compartimento (TexAnim_Register). */
typedef struct TexAnim {
    TexAnimDef *def; /* 0x0 */
    u16 *faces; /* 0x4: índices de sus caras en TspHeader.facesOff */
    u16 *uvs; /* 0x8: los fotogramas */
    s32 frame; /* 0xC: fotograma actual */
    s32 dir; /* 0x10: sentido del avance (1 al darla de alta) */
} TexAnim;

/* Las texturas animadas de un compartimento (una por cada uno de los cuatro). */
typedef struct TexAnimZone {
    TexAnim anim[32]; /* 0x0 */
    u32 n; /* 0x280 */
    s32 active; /* 0x284 */
} TexAnimZone;

/* Los ocho bancos de sonidos (VAB) cargados en la SPU (g_SoundBanks): Sound_LoadBank sube las muestras y copia la tabla
 * de tamaños de la cabecera; un sonido es (banco, tono), y el tono n usa la muestra n + 1. */
typedef struct SoundBanks {
    s32 addr[8]; /* 0x0: dirección de las muestras del banco en la RAM de sonido */
    u16 *vagSizes[8]; /* 0x20: tabla de tamaños de las muestras (/8; la 0 vale 0): la muestra n empieza tras sumar [0..n-1] */
    s32 loaded[8]; /* 0x40: banco cargado (Sound_FreeBank lo devuelve y lo borra) */
    s16 id[8]; /* 0x60: lo que devuelve Sound_LoadBank; solo lo escribe Sound_ResetBanks (-1 en los bancos 1–7; el 0 sigue a 0 del .data) */
} SoundBanks;

/* Estado de la música en flujo desde el CD (g_MusicStream): dos medios búferes de 0x5000 en la SPU que se rellenan por turnos
 * desde un búfer en RAM (Music_Start, Music_OnTransfer, MainLoop). */
typedef struct MusicStream {
    s32 addr[2]; /* 0x0: direcciones de las dos mitades en la RAM de sonido (Music_AllocSpu) */
    u8 pad8[0x8];
    u8 *buf; /* 0x10: búfer del flujo en RAM */
    u8 *cur; /* 0x14: lo siguiente que se sube a la SPU (avanza 0x5000; vuelve a buf al acabarse el búfer) */
    s32 size; /* 0x18: tamaño del fichero de música (Music_Start, Music_Rewind); nadie lo lee */
    u8 half; /* 0x1C: mitad que se sube ahora (0 o 1) */
    u8 pad1D[0x3];
} MusicStream;

/* La luz puntual que encienden la explosión, el cohete y el tipo 0x1774 (g_DynLight en LEVEL): color y alcance; la
 * posición es la de su dueño (g_pDynLightObj), y la explosión la sube y la baja fotograma a fotograma (Explosion_Update). La lee por su dirección el asm del dibujo de
 * los compartimentos (comp_draw.h, en el SLUS): r, g, b, radius y radiusSq. */
typedef struct DynLight {
    u8 r; /* 0x0 */
    u8 g; /* 0x1 */
    u8 b; /* 0x2 */
    u8 pad3;
    s16 radius; /* 0x4: alcance */
    u8 pad6[0x2];
    s32 radiusSq; /* 0x8: radius al cuadrado */
} DynLight;

/* Progreso de un nivel y de una misión en GameOpts.mis (como en shell.h). */
typedef struct LevelRec {
    u16 ammo[13]; /* 0x0: munición de las 13 armas con que se empieza el nivel (Progress_SaveWeapons) */
    s16 rating; /* 0x1A: mejor nota conseguida en el nivel (-1: sin evaluar; Mission_LevelStars devuelve nota + 1) */
    s32 health; /* 0x1C: salud con que se empieza el nivel, en 16.16: SHELL guarda la que quedó al acabar el anterior (g_LevelResult.health;
                     0x800000 en el primero de cada misión) y Player_NewLife la usa si GameOpts.medalCode no es 0 */
    s32 open; /* 0x20: 1: el nivel se puede jugar */
} LevelRec;

typedef struct MisRec {
    LevelRec lv[4]; /* 0x0 */
    s32 done; /* 0x90: 1: misión completada (todos sus niveles superados, o por contraseña) */
    s32 played; /* 0x94: 1: su último nivel se superó jugando (Progress_Update); es lo que mira Progress_MedalMask, no `done` */
} MisRec;

/* Voz de alerta: el enemigo que la da y hasta cinco compañeros que pueden oírla (Enemy_AlertOthers). */
typedef struct {
    s32 others[5];  /* 0x00: handles de los compañeros */
    s32 caller;     /* 0x14: handle del que da la voz */
    SVECTOR pos;    /* 0x18: dónde estaba al darla */
    u8 count;       /* 0x20: compañeros apuntados */
} AlertQueue;

/* Parámetros de la partida que el nivel copia de GameOpts al empezar (Level_ReadOptions, que los vuelca con
 * printf: «MODE», «MISSION», «LEVEL», «MUSIC», «SOUND», «STEREO», «DIFF», «LIFE», «GAME», «PERFECT»). */
typedef struct LevelParams {
    s32 mission; /* 0x0: misión, desde 1 (GameOpts.mission + 1) */
    s32 level; /* 0x4: nivel de la misión, desde 1 */
    u8 mode; /* 0x8: «MODE»: 0 al empezar; Level_Exit lo pone a su argumento (cómo se sale del nivel) */
    u8 music; /* 0x9: «MUSIC»: el byte bajo de GameOpts.musicVolume */
    u8 sound; /* 0xA: «SOUND»: GameOpts.sfxVolume * 42; escala el volumen de las voces */
    u8 difficulty; /* 0xB: «DIFF» */
    u8 lives; /* 0xC: «LIFE»: el byte bajo de GameOpts.lives */
    u8 perfect; /* 0xD: «PERFECT»: GameOpts.perfect */
    u8 game; /* 0xE: «GAME»: 1 */
    u8 stereo; /* 0xF: «STEREO»: GameOpts.sfxStatus == 0; con 0 el sonido sale en mono */
    u8 vibration; /* 0x10: vibración: 0 no, 1 baja, 2 media, 3 alta; empieza en 3 */
    u8 goreLevel; /* 0x11: efectos de impacto en los enemigos (Enemy_SpawnHitFx): 0 rebaja las clases 1, 4 y 8 a la 2; 1, las 4 y 8 a la 1; 2, todas. Level_ReadOptions lo pone a 0 */
    u8 autoAim; /* 0x12: el byte bajo de GameOpts.p1AutoAim; con él, los enemigos se crean con la bandera 0x200 (Dog_Create, Enemy_Create) */
} LevelParams;

/* Opciones y partida: la global `g_GameOpts` del SLUS, que usan también LEVEL y LEVEL2P (misma
 * estructura que en `shell.h`, más `perfect`). Extensión: el mayor offset literal leído desde el símbolo (`+0x78C`); la tabla de
 * misiones `g_Missions` (`+0x7C4`) queda fuera. */
typedef struct GameOpts {
    u8 pad0[0xF];
    u8 playerMode; /* 0xF */
    s32 shots; /* 0x10 */
    s32 hits; /* 0x14 */
    s32 hitsTaken; /* 0x18 */
    s32 propsBroken; /* 0x1C: objetos del escenario rotos (la suma de g_LevelPropsBroken) */
    s32 kills; /* 0x20 */
    s32 hitsHead; /* 0x24 */
    s32 hitsTorso; /* 0x28 */
    s32 hitsPart8; /* 0x2C */
    s32 hitsLegA; /* 0x30 */
    s32 hitsArmA; /* 0x34 */
    s32 hitsLegB; /* 0x38 */
    s32 hitsArmB; /* 0x3C */
    u8 pad40[0x34];
    s32 medalCode; /* 0x74: de la contraseña de la shell (Code_SetMedalCode): Player_NewLife da la salud guardada del nivel (LevelRec.health) en vez de 128 */
    s32 unlocked; /* 0x78 */
    s32 mpStages; /* 0x7C */
    s32 musicVolume; /* 0x80 */
    s32 sfxStatus; /* 0x84 */
    s32 sfxVolume; /* 0x88 */
    s32 ambienceOnly; /* 0x8C: opción BACKGROUND del menú de sonido: 0 música y ambiente (M%d_%d.VB), distinto de 0 solo ambiente (M%d_%dA.VB, s_AmbienceVbPath) */
    u8 pad90[0x4];
    s32 mission; /* 0x94 */
    s32 level; /* 0x98 */
    s32 lives; /* 0x9C */
    s32 evalPicNew; /* 0xA0 */
    s32 evalPic; /* 0xA4 */
    s32 curMission; /* 0xA8 */
    s32 curLevel; /* 0xAC */
    u8 padB0[0x20];
    s32 medals; /* 0xD0 */
    s32 cheats; /* 0xD4 */
    s32 cheatsOn; /* 0xD8 */
    s32 p1InvertY; /* 0xDC */
    s32 p1AutoAim; /* 0xE0 */
    s32 p1Vibration; /* 0xE4 */
    s32 p1FastAim; /* 0xE8: opción FAST AIM del menú de control (Ctrl_BindItems): distinto de 0, el giro con la mira móvil baja a 9/16 y no a 3/8 (sin ella, PlayerApplyOptions pone PlayerCtl.flags PL_SLOW_AIM, 0x80000); 0 por defecto (Opts_SetDefaults) */
    s32 p1ZoomAim; /* 0xEC: opción ZOOM AIM del menú de control: distinto de 0, apuntar con un arma con aimZoom acerca la vista (PlayerCtl.flags PL_ZOOM_AIM, 0x400000; también crossRangeX/Y mayores) */
    s32 p2InvertY; /* 0xF0 */
    s32 p2AutoAim; /* 0xF4 */
    s32 p2Vibration; /* 0xF8 */
    s32 p2FastAim; /* 0xFC: p1FastAim del jugador 2 */
    s32 p2ZoomAim; /* 0x100: p1ZoomAim del jugador 2 */
    s32 curPlayer; /* 0x104 */
    s32 p1Config; /* 0x108 */
    s32 p2Config; /* 0x10C */
    s8 difficulty; /* 0x110 */
    u8 pad111[0x1];
    u8 perfect; /* 0x112: «PERFECT» en el volcado de Level_ReadOptions; la shell no lo escribe */
    u8 p1DualShock; /* 0x113 */
    /* Calibrado de las palancas: 10 bytes por jugador y palanca, centro y cuatro esquinas (shell.h). */
    u8 p1Pad1CenterX; /* 0x114 */
    u8 p1Pad1CenterY; /* 0x115 */
    u8 p1Pad1MinX; /* 0x116 */
    u8 p1Pad1MinY; /* 0x117 */
    u8 p1Pad1UpRightX; /* 0x118: esquina de arriba a la derecha */
    u8 p1Pad1UpRightY; /* 0x119 */
    u8 p1Pad1MaxX; /* 0x11A */
    u8 p1Pad1MaxY; /* 0x11B */
    u8 p1Pad1LowLeftX; /* 0x11C: esquina de abajo a la izquierda */
    u8 p1Pad1LowLeftY; /* 0x11D */
    u8 p1Pad2CenterX; /* 0x11E */
    u8 p1Pad2CenterY; /* 0x11F */
    u8 p1Pad2MinX; /* 0x120 */
    u8 p1Pad2MinY; /* 0x121 */
    u8 p1Pad2UpRightX; /* 0x122: esquina de arriba a la derecha */
    u8 p1Pad2UpRightY; /* 0x123 */
    u8 p1Pad2MaxX; /* 0x124 */
    u8 p1Pad2MaxY; /* 0x125 */
    u8 p1Pad2LowLeftX; /* 0x126: esquina de abajo a la izquierda */
    u8 p1Pad2LowLeftY; /* 0x127 */
    u8 p2DualShock; /* 0x128 */
    u8 p2Pad1CenterX; /* 0x129 */
    u8 p2Pad1CenterY; /* 0x12A */
    u8 p2Pad1MinX; /* 0x12B */
    u8 p2Pad1MinY; /* 0x12C */
    u8 p2Pad1UpRightX; /* 0x12D: esquina de arriba a la derecha */
    u8 p2Pad1UpRightY; /* 0x12E */
    u8 p2Pad1MaxX; /* 0x12F */
    u8 p2Pad1MaxY; /* 0x130 */
    u8 p2Pad1LowLeftX; /* 0x131: esquina de abajo a la izquierda */
    u8 p2Pad1LowLeftY; /* 0x132 */
    u8 p2Pad2CenterX; /* 0x133 */
    u8 p2Pad2CenterY; /* 0x134 */
    u8 p2Pad2MinX; /* 0x135 */
    u8 p2Pad2MinY; /* 0x136 */
    u8 p2Pad2UpRightX; /* 0x137: esquina de arriba a la derecha */
    u8 p2Pad2UpRightY; /* 0x138 */
    u8 p2Pad2MaxX; /* 0x139 */
    u8 p2Pad2MaxY; /* 0x13A */
    u8 p2Pad2LowLeftX; /* 0x13B: esquina de abajo a la izquierda */
    u8 p2Pad2LowLeftY; /* 0x13C */
    u8 pad13D[0x4F];
    MisRec mis[9]; /* 0x18C: progreso de cada misión (shell.h declara 10; aquí 9, y la décima cae en pad6E4) */
    u8 pad6E4[0xA4];
    s32 resultHealth; /* 0x788 */
    s32 resultComplete; /* 0x78C */
} GameOpts;

/* Bits de WeaponDef.flags. */
/* Números de arma (índice de g_Weapons, PlayerCtl.weapon, g_SlotWeapons): los nombres de PickupKind.name en LEVEL2P. */
#define WPN_PISTOL         0
#define WPN_SMG            1
#define WPN_BAZOOKA        2
#define WPN_GRENADE        3
#define WPN_SHOTGUN        4
#define WPN_SNIPER         5 /* «RIFLE» en la tabla: la de mira telescópica */
#define WPN_THOMPSON       6
#define WPN_SALUTE         7 /* saluda, no dispara */
#define WPN_COLT45         8
#define WPN_SILENCER       9
#define WPN_GERMAN_GRENADE 10
#define WPN_BAR            11
#define WPN_GARAND         12
#define WEAPON_NO_CLIP 0x1 /* sin cargador ni recarga */
#define WEAPON_PULL_BACK 0x2 /* arma del jugador: Projectile_Create retrasa el proyectil tres cuartos de la distancia de la boca al cuerpo (lo mismo que Bullet_PullBack hace con las balas de los enemigos, sin PROJ_FROM_START) */
#define WEAPON_LAST_RESORT 0x8 /* la que se lleva en la mano si ninguna otra tiene munición (Player_Restart) */
#define WEAPON_QUIET   0x10 /* Player_Fire: el disparo no lo oyen los enemigos (VOICE_SILENT a Sound_Play) y no suenan los casquillos (DelayedSound_Create) */

/* Un arma del jugador: una entrada de g_Weapons (13, de 0x44 bytes). */
typedef struct WeaponDef {
    s32 defId; /* 0x0: id del ObjDef del modelo del arma en primera persona */
    s16 fireDelay; /* 0x4: fotogramas entre disparos (PlayerCtl.fireDelay); positivo, automática: dispara con el botón mantenido */
    u16 ammo; /* 0x6: munición con la que empieza el nivel; al acabarlo, la que queda (UpdateLevelStats) */
    s16 ammoMax; /* 0x8: munición máxima de reserva: Player_Restart la copia a PlayerCtl.ammoMax (y a PlayerCtl.ammo con CHEAT_AMMO); 0 en las WEAPON_NO_CLIP */
    s16 clipSize; /* 0xA: balas del cargador */
    s16 rearJoint; /* 0xC: articulación de atrás del cañón (Bullet_Create y demás: rear) si el modelo no trae esqueleto; la usan también Ai_InSightsOf y Player_ThrowGrenade */
    s16 tipJoint; /* 0xE: articulación de la boca (tip): de ahí sale el proyectil */
    u8 pad10[0x4];
    s16 fireSnd; /* 0x14: sonido del disparo (-1, ninguno) */
    s16 fireBank; /* 0x16: banco del sonido del disparo (negativo, el del modelo) */
    s16 drawSnd; /* 0x18: sonido al sacar el arma */
    s16 drawBank; /* 0x1A: banco del sonido al sacarla */
    s16 holsterSnd; /* 0x1C: sonido al guardarla */
    s16 holsterBank; /* 0x1E: banco del sonido al guardarla */
    s16 reloadSnd; /* 0x20: sonido de recarga y de recoger munición */
    s16 reloadBank; /* 0x22: banco del sonido de recarga */
    u8 pad24[0x4];
    s16 aimZoom; /* 0x28: distinto de 0, el arma acerca la vista al apuntar (con PL_ZOOM_AIM, zoom suave PL_SMOOTH_ZOOM: Player_Update) */
    u16 flags; /* 0x2A: WEAPON_*; WEAPON_QUIET (>> 3) pasa como bandera 2 a Sound_Play en los sonidos del arma */
    s32 damage; /* 0x2C: daño de cada bala, en 16.16 (Player_Fire lo pasa a Bullet_Create) */
    u16 kills; /* 0x30: bajas hechas con el arma en el nivel (Player_AddKills) */
    u8 pad32[0x2];
    u16 flashJoint; /* 0x34: articulación del jugador de la que sale el fogonazo (Flash.point, Flash_Init) */
    u8 flashPos[6]; /* 0x36: posición del fogonazo en el modelo (tres s16) */
    char *ammoText; /* 0x3C: texto de su munición al recogerla («PISTOL ROUNDS»…; Weapons_SetAmmoText) */
    ObjDef *def; /* 0x40: su ObjDef (LoadScene) */
} WeaponDef;

s32 Sound_FreeBank(s32 bank);
s32 Sound_FreeBanks(void);
void Sound_ResetBanks(void);
Obj *Projectile_Create(Obj *shooter, s32 type, s32 modelHash, s32 speed, s32 rear, s32 tip, SVECTOR *target,
                       s32 unused, s32 damage, s32 life, s32 ctlExtra, Attachment *part, SVECTOR *rearOff,
                       SVECTOR *tipOff, s32 alt, s32 flags, s32 flags2, s32 collideMask);
void Projectile_SetTracer(Obj *obj, s32 r0, s32 g0, s32 b0, s32 r1, s32 g1, s32 b1);
s32 DsInit();
s32 DsReadSync(s32 *);
void *malloc(s32);
void PadInitDirect(u8 *pad1, u8 *pad2);
void PadStartCom(void);
void PadStopCom(void);
s32 PadMaskTest(u32 buttons, u32 mask, s32 none);
s32 PadSetMainMode(s32 port, s32 offs, s32 lock);
s32 PadInfoMode(s32 port, s32 term, s32 offs);
s32 PadGetState(s32 port);
void PadSetAct(s32 port, u8 *data, s32 len);
s32 PadSetActAlign(s32 port, u8 *data);
s32 EnterCriticalSection();
s32 ExitCriticalSection();
s32 SetDefDispEnv(void *, s32, s32, s32, s32);
s32 SetDefDrawEnv(void *, s32, s32, s32, s32);
s32 DrawSyncCallback(void (*f)(void));
s32 SetDispMask(s32);
s32 DrawSync(s32);
void DrawSplitLine(DrawCtx *ctx, s32 view);
void Frame_Flush(void);
void Scene_UpdateAnimColors(void);
void Compartment_Free(s32 idx);
s32 Ai_InSightsOf(Obj *va0, Obj *va1);
s32 Anim_EvalArg(s32 bit, s32 mask, s32 v, Obj *obj);
AnimOp *Anim_SetTrigger(Obj *obj, s32 *cmd);
s16 Obj_FindFloor(Obj *obj, SVECTOR *outNormal);
void PendingEntity_Drop(void);
s32 ResetGraph(s32);
s32 SetGraphDebug(s32);
s32 DisableEvent(s32);
s32 VSync(s32);
s32 StopRCnt(s32);
s32 StopCallback();
s32 DsDataCallback(s32);
s32 DsSyncCallback(s32);
s32 SsQuit();
s32 DsClose();
s32 DsReadyCallback(s32);
s32 Player_Respawn(Obj *obj);
void InitNewLife(void);
void FreeHandlerRegData(void);
void Script_Run(MsgEvent *event);
s32 MsgEvent_HasReceiver(MsgEvent *event);
void *calloc(s32, s32);
void CtlAxisApplyCalibration(s32 pad, s32 axis);
void CtlSetAction(s32 pad, s32 action, u32 mask, u32 excl);
Zone *Walls_ZoneAt(s32 x, s32 z, s32 i);
s32 Walls_CollectInZone(SVECTOR *pos, s32 radius, s32 height, SVECTOR *dir, s16 *outTris, SVECTOR **outNormals,
                        s16 *outDists, s32 max, s32 skipFloors, s32 mode);
void Player_Stand(Obj *obj, s32 pad);
void Player_Crouch(Obj *obj, s32 pad);
void PlayerApplyOptions(Obj *obj, PlayerCtl *ctl, s32 pad);
s32 Player_Die(Obj *obj, s32 pad, s32 cause);
void Player_Update(Obj *obj);
void Player_OnDelete(Obj *obj);
void Player_ThrowGrenade(Obj *obj, s32 joint, s32 joint2, s32 released, s32 throwCharge);
void Player_Fire(Obj *obj, s32 rear, s32 tip, s32 fire);
void Player_DrawScope(Obj *obj);
void Player_DrawCrosshair(Obj *obj, s32 a, s32 b);
void Player_Draw(Obj *obj, DrawCtx *ctx);
s32 Player_OnDamage(Obj *self, s32 hit, Obj *src, s32 part);
s32 Player_OnTouch(Obj *obj, Obj *other);
u32 Player_GetCtlMode(Obj *obj, PlayerCtl *ctl);
s32 libc_abs(s32 a);     /* del SLUS (abs) */
void Trigger_SendEnterPlayer(Obj *obj, Entity *ent);
void Trigger_SendEnterOther(Obj *obj, Entity *ent);
void Obj_FindTriggers(Obj *obj);
void Obj_PoseSkeleton(Obj *unused, RenderObj *mdl);
s32 ResetHeap();
s32 Screen_ShowImage(s32 vx, s32 vy, u32 w, u32 h, u8 fadeIn, u8 fadeOut, s32 time, s32 minTime, u8 start, u8 end,
                     s32 padMask);
u8 *Compartment_DrawPolys(void *, void *, void *, s32);
void Compartment_CullTree(TspNode *root);
Plane *Plane_Init(Plane *plane);
s32 EnemyMeshPool_FreeSlot(s32 slot);
void EnemyObjPool_FreeSlot(s32 i);
void V2_DrawParticles(Obj *obj, DrawCtx *ctx);

/* Handle de objeto (índice en los 16 bits bajos) -> puntero; 0 = ninguno. Es una función inline del
   original: como macro con ?: gcc ordena las ramas de otra forma. */
extern Obj *g_ObjectTable[];

static __inline__ Obj *ObjFromHandle(s32 h) {
    if (h == 0) {
        return NULL;
    }
    return g_ObjectTable[h & 0xFFFF];
}

/* Bloque que se libera dentro de unos fotogramas (g_FreeLater, 275; Mem_FreeLater). */
typedef struct DelayedFree {
    void *ptr; /* 0x0 */
    s32 frames; /* 0x4: fotogramas que faltan */
} DelayedFree;

/* Punto de una ruta de la IA (0x14 bytes). */
typedef struct PathPoint {
    s16 x; /* 0x0 */
    s16 y; /* 0x2 */
    s16 z; /* 0x4 */
    u8 pad6[0xE];
} PathPoint;

/* Ruta de la IA (g_Paths, g_PathCount; LoadPaths las monta con las de la escena). */
typedef struct Path {
    u16 key; /* 0x0: clave con la que se busca (Path_FindByKey) */
    s16 numPoints; /* 0x2 */
    PathPoint *points; /* 0x4 */
} Path;

/* Imagen del menú de pausa (g_PauseSprites, 12 de 0x58 bytes). Nada en el C pone `active`: siguen a 0 del .data. */
typedef struct PauseSprite {
    s32 flags; /* 0x0: 8, no se engancha (PauseSprites_Link) */
    u8 active; /* 0x4: distinto de 0 en uso (PauseSprites_Reset lo apaga) */
    u8 pad5[2];
    s8 layer; /* 0x7: entrada de la tabla de ordenación */
    u8 prim[2][0x28]; /* 0x8: POLY_FT4 de cada buffer */
} PauseSprite;

/* Volumen (izquierda, derecha) de una voz del SPU (g_PauseVoiceVol: el que tenía al pausar). */
typedef struct SpuVol {
    s16 l;
    s16 r;
} SpuVol;

/* Tabla de mensajes del nivel (g_pMsgTable; SceneDef.msgTable): detrás, el desplazamiento de cada guion. */
typedef struct MsgTable {
    s32 count; /* 0x0: número de mensajes (tope de los id de mensaje; no limita offsets[]) */
    s32 unused4; /* 0x4: nadie lo lee */
    s32 offsets[1]; /* 0x8: desplazamiento de cada guion desde el principio de la tabla, por el número de guion de Script_FindIndex, sin límite */
} MsgTable;

/* Plaza de g_EnemyObjPool (5): un objeto enemigo entero (EnemyObjPool_Alloc). */
typedef struct EnemyObjSlot {
    u8 data[0x280C];
    s32 framesLeft; /* 0x280C: fotogramas hasta soltarla (EnemyObjPool_Release); -0x43 recién tomada */
    s32 isFree; /* 0x2810: distinto de 0, libre */
} EnemyObjSlot;

/* Plaza de g_EnemyMeshPool (5): búfer de malla de un enemigo (EnemyMeshPool_Alloc). */
typedef struct EnemyMeshSlot {
    u8 data[0x1300];
    s32 framesLeft; /* 0x1300: fotogramas hasta soltarla; -0x43 recién tomada */
    s32 isFree; /* 0x1304: distinto de 0, libre */
} EnemyMeshSlot;

/* Punto de pantalla o de planta (s16, s16). */
typedef struct Vec2 {
    s16 x;
    s16 y;
} Vec2;

/* Definición de un recogible que se suelta (Pickup_Drop, Pickup_DropFromProp): un EntityDefPickup sin guion. */
typedef struct PickupDrop {
    EntityDef hdr; /* 0x0 */
    u32 offscreen : 1; /* 0x58 */
    u8 pad59[3];
    u8 amount; /* 0x5C */
    u8 pad5D;
    s16 offscreenFrames; /* 0x5E */
    u32 kind; /* 0x60 */
} PickupDrop;

/* Resultado del nivel, del SLUS (g_LevelResult): en LEVEL, Level_ReadOptions lo inicializa al empezar (munición -1, lo
   demás 0) y UpdateLevelStats lo rellena al salir; LEVEL2P no lo toca. El shell lo lee. */
typedef struct LevelResult {
    u8 numObjectives; /* 0x0 */
    u8 numDone; /* 0x1: objetivos cumplidos */
    u8 pad2[6];
    s32 health; /* 0x8: salud del jugador */
    s32 complete; /* 0xC: objetivos principales cumplidos */
    struct {
        s16 ammo;
        s16 kills;
    } weapons[13]; /* 0x10: munición y bajas de cada arma */
} LevelResult;

/* Golpe de una bala a un objeto (g_pHitList; Obj_CollideAll). */
typedef struct HitEntry {
    void *obj; /* 0x0 */
    s16 dist; /* 0x4: distancia a la que está */
    s16 part; /* 0x6: pieza alcanzada (-1, ninguna) */
    s32 used; /* 0x8: ya elegido */
} HitEntry;

void Handle_Clear(s32 *h);
void SmokeObj_Update(Obj *obj);
void Handle_MarkForDelete(void *h);
void Music_Rewind(void);
void Player_Control(Obj *obj, s32 pad);
void Projectile_DrawSmoke(Obj *obj, DrawCtx *ctx);
u16 SoundBank_TonePitch(s32 vag, s32 programs, void *base);
void SpriteDesc_Init(void *desc, s16 texX, s16 texY, s16 texW, s32 texH, s32 frameStep, s32 clutX, s32 clutY,
                     u16 blend, s32 numFrames);

#endif /* LEVEL_H */
