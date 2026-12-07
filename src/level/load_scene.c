/* Carga de la escena: texturas, modelos, propiedades y sonidos. */
#include "game.h"

u8 *CdLoadFile(char *name, s32 *sizep, u8 *dst);
s32 LoadImage();
s32 OpenTIM();
s32 ReadTIM();
extern s32 g_MultWeapons;
extern s32 g_MultChar1;
extern s32 g_MultChar2;
extern s32 g_HeapFree;
extern char g_SceneDir[];
extern s32 g_LevelLoaded;
extern char *g_CharFiles[];
extern s32 g_CharNames[];
extern char *g_WeaponSetFiles[];
extern s32 g_MatchChar1;
extern s32 g_MatchChar2;
extern s32 g_MatchWeaponSet;

/* Cabecera de un TIM (ReadTIM). */
typedef struct {
    u32 mode;
    RECT *crect;
    u32 *caddr;
    RECT *prect;
    u32 *paddr;
} TimImage;

#if defined(PORT) && defined(LEVEL2P)
#include "port_wset.h"
#endif

/* Sube a VRAM una serie de imágenes TIM seguidas y devuelve cuántas eran. */
s32 Tim_UploadCount(s32 *p) {
    TimImage t;
    s32 n = 0;

    while (*p == 0x10) {
        OpenTIM(p);
        ReadTIM(&t);
        n++;
        p += 2;
        LoadImage(t.prect, t.paddr);
        if ((t.mode >> 3) & 1) { /* trae CLUT */
            LoadImage(t.crect, t.caddr);
            p = OFF_PTR(p, *p);
        }
        p = OFF_PTR(p, *p);
    }
    return n;
}

#ifdef LEVEL2P
INCLUDE_RODATA("asm/level2p/nonmatchings/load_scene", s_CharFileWermA);
#endif

INCLUDE_RODATA("asm/level/nonmatchings/load_scene", s_UnableToLoadTexture);

extern char s_UnableToLoadTexture[];

/* Carga un archivo de texturas del CD y lo sube a VRAM; devuelve cuántas imágenes subió, o -1 si falla. */
s32 LoadTexture(char *name) {
    u8 *buf = CdLoadFile(name, 0, 0);

    if (buf != 0) {
        s32 r = Tim_UploadCount((s32 *) buf);

        DrawSync(0);
        free(buf);
        return r;
    }
    printf(s_UnableToLoadTexture);
    return -1;
}

/* Lee la cabecera del archivo de vértices del modelo (VertFile): número de vértices y de animaciones de vértices,
   caja y sus ocho esquinas con la escala del modelo; reserva la tabla de animaciones (VertAnim) y pasa los datos de
   cada fotograma a desplazamientos desde los de su animación. */
s32 ObjDef_RelocVerts(ObjDef *def) {
    VertFile *vertFile;
    s32 i;
    s32 j;
    VertAnimFile *t0;
    s32 size;
    s32 r = 0;

    def->vertAnims = NULL;
    if (def->vertFile == NULL) {
        goto fail;
    }
    vertFile = def->vertFile;
    def->numVertAnims = vertFile->numAnims;
    def->numVerts = vertFile->numVerts;
    def->extent = vertFile->extent;
    def->unusedCC = vertFile->unused10;
    /* Las ocho esquinas de la caja del modelo, con su escala. */
    for (i = 0; i < 8; i++) {
        def->corners[i] = vertFile->corners[i];
        def->corners[i].vx = (def->corners[i].vx * def->scale.x) >> 16;
        def->corners[i].vy = (def->corners[i].vy * def->scale.y) >> 16;
        def->corners[i].vz = (def->corners[i].vz * def->scale.z) >> 16;
    }
    if (def->numVertAnims != 0) {
        def->vertAnims = malloc(def->numVertAnims * sizeof(VertAnim));
        if (def->vertAnims == NULL) {
            goto fail;
        }
        /* Las animaciones de vértices van seguidas en el archivo; los datos de cada fotograma se pasan a
           desplazamientos desde el comienzo de los datos de su animación. */
        for (i = 0, t0 = (VertAnimFile *) (vertFile + 1); i < def->numVertAnims; t0 = OFF_PTR(t0, size), i++) {
            VertAnim *vertAnim = &def->vertAnims[i];

            vertAnim->unused0 = -1;
            vertAnim->unused2 = -1;
            size = t0->size;
            vertAnim->numFrames = t0->numFrames;
            vertAnim->frames = t0->frames;
            vertAnim->data = (u8 *) t0 + (vertAnim->numFrames * sizeof(VertFrame) + 8);
            for (j = 0; j < vertAnim->numFrames; j++) {
                VertFrame *frame = &vertAnim->frames[j];

                if (frame->dataOff != 0xFFFF) {
                    frame->dataOff -= (u32) (vertAnim->data - (u8 *) t0) >> 2;
                }
            }
        }
    } else {
        def->vertAnims = NULL;
    }
    goto out;
    /* Sin archivo o sin memoria, el modelo queda marcado como inválido (id -1). */
fail:
    r = -1;
    if (def->vertAnims != NULL) {
        free(def->vertAnims);
    }
    def->vertAnims = NULL;
    def->id = r;
out:
    return r;
}

/* Sube a VRAM una serie de imágenes TIM seguidas y devuelve el puntero al final. */
s32 * Tim_UploadList(s32 *p) {
    TimImage t;

    while (*p == 0x10) {
        OpenTIM(p);
        ReadTIM(&t);
        LoadImage(t.prect, t.paddr);
#if defined(PORT) && defined(LEVEL2P)
        PortWset_Note(t.prect);
#endif
        p += 2;
        if ((t.mode >> 3) & 1) { /* trae CLUT */
            LoadImage(t.crect, t.caddr);
#if defined(PORT) && defined(LEVEL2P)
            PortWset_Note(t.crect);
#endif
            p = OFF_PTR(p, *p);
        }
        p = OFF_PTR(p, *p);
    }
    DrawSync(0);
    return p;
}

/* Carga los bancos de sonido de una tabla (número y desplazamiento de cada banco desde la tabla; la que sigue a las
   imágenes de un .TAF) en los bancos `first`, `first` + 1… */
void SceneDef_LoadSoundBanks(s32 *table, s32 first) {
    u8 *banksBase = (u8 *) table;
    u32 n = *table;
    u32 i = 0;

    if (n != 0) {
        u8 *entry = banksBase;

        do {
            s16 bank;
            s32 bankOff = ((s32 *) entry)[1];

            entry += 4;
            bank = i + first;
            i += 1;
            Sound_LoadBank(banksBase + bankOff, bank);
        } while (i < n);
    }
}

/* Vacía. FreeLevelData la llama al soltar el nivel. */
void SceneFree_Stub(void) {
}

extern char s_CurrFreeMemory;
extern char s_CleaningUpFontStrings;
extern char s_DeletingObjectType;
extern char s_FlushingSlowFreeList;
extern char s_ReInitHeap;
extern char s_ResettingAudioSystem;

/* Suelta el nivel cargado (con nivel > 0): textos, el onDelete de cada objeto, mensajes, la lista de liberación lenta,
   las reservas de enemigos (LEVEL) y el montón; luego la pantalla de fin (Level_ShowEndScreen) y el sonido. */
void FreeLevelData(s32 mode) {
    if (g_LevelLoaded != 0) {
        if (g_LevelParams.level > 0) {
            Obj *other;

            printf(&s_CurrFreeMemory, g_HeapFree * 0x10);
            ResetGraph(1);
            LevelFree_Stub();
            SceneFree_Stub();
            printf(&s_CleaningUpFontStrings);
            Text_Clear();
            other = g_pObjectList;
            while (other != NULL) {
                Obj *obj = other->next;

                if (other->onDelete != NULL) {
                    printf(&s_DeletingObjectType, other->type);
                    other->onDelete(other);
                }
                other = obj;
            }
            printf(&s_CurrFreeMemory, g_HeapFree * 0x10);
            MsgSys_Shutdown();
            g_pObjectList = NULL;
            g_ObjDefCount = 0;
#ifdef LEVEL2P
            g_NumExtraObjDefs = 0;
#endif
            printf(&s_FlushingSlowFreeList);
            FreeLater_Flush();
#ifndef LEVEL2P
            EnemyPools_Reset();
#endif
            printf(&s_ReInitHeap);
            ResetHeap();
            printf(&s_CurrFreeMemory, g_HeapFree * 0x10);
            Level_ShowEndScreen(mode & 0xFF);
            printf(&s_ResettingAudioSystem);
            Sound_Free();
        }
        g_LevelLoaded = 0;
    }
}

/* Convierte en punteros los desplazamientos de la tabla de animaciones (`anims`) hacia sus claves. */
void SceneDef_RelocAnims(SceneDef *scene) {
    u32 i;
    s32 numAnimKeys = scene->numAnimKeys;
    u8 *base = (u8 *) scene->animKeys;
    u32 n = scene->numAnims;
    PoseFrame *end = (PoseFrame *) (base + numAnimKeys * sizeof(PoseFrame));
    PoseAnim *anims = scene->anims;

    for (i = 0; i < n; i++) {
        RELOC_OR_NULL(anims[i].frames, base)
        if (anims[i].frames >= end) {
            ASSERT_FAIL();
        }
    }
}

/* Convierte en punteros los desplazamientos de las claves de animación (`animKeys`) hacia sus datos. */
void SceneDef_RelocAnimKeys(SceneDef *scene) {
    u32 i;
    s32 animDataSize = scene->animDataSize;
    u8 *base = (u8 *) scene->animData;
    u32 n = scene->numAnimKeys;
    s32 *end = (s32 *) (base + animDataSize * 8);
    PoseFrame *animKeys = scene->animKeys;

    for (i = 0; i < n; i++) {
        RELOC_OR_NULL(animKeys[i].quats, base)
        if (animKeys[i].quats >= end) {
            ASSERT_FAIL();
        }
    }
}

/* Convierte en punteros el hijo y el hermano de cada hueso de `bones`. */
void SceneDef_RelocBones(SceneDef *scene) {
    Bone *end;
    u32 i = 0;
    u32 n = scene->numBones;
    Bone *base = scene->bones;

    end = base + n;
    for (; i < n; i++) {
        RELOC_OR_NULL(base[i].child, base)
        if (base[i].child >= end) {
            ASSERT_FAIL();
        }
        RELOC_OR_NULL(base[i].sibling, base)
        if (base[i].sibling >= end) {
            ASSERT_FAIL();
        }
    }
}

/* Convierte en punteros las entradas de la sección skinMeshes hacia la de skinPolys. */
void SceneDef_RelocSkinMeshes(SceneDef *scene) {
    u32 i;
    s32 numSkinPolys = scene->numSkinPolys;
    u8 *base = (u8 *) scene->skinPolys;
    u32 n = scene->numSkinMeshes;
    SkinPoly *end = (SkinPoly *) (base + numSkinPolys * sizeof(SkinPoly));
    SkinMesh *skinMeshes = scene->skinMeshes;

    for (i = 0; i < n; i++) {
        RELOC_OR_NULL(skinMeshes[i].polys, base)
        if (skinMeshes[i].polys >= end) {
            ASSERT_FAIL();
        }
    }
}

/* Convierte en punteros las entradas de la sección skinVertSets hacia la de skinVertGroups. */
void SceneDef_RelocSkinVertSets(SceneDef *scene) {
    u32 i;
    s32 numSkinVertGroups = scene->numSkinVertGroups;
    u8 *base = (u8 *) scene->skinVertGroups;
    u32 n = scene->numSkinVertSets;
    SkinVertGroup *end = (SkinVertGroup *) (base + numSkinVertGroups * sizeof(SkinVertGroup));
    SkinVertSet *skinVertSets = scene->skinVertSets;

    for (i = 0; i < n; i++) {
        RELOC_OR_NULL(skinVertSets[i].groups, base)
        if (skinVertSets[i].groups >= end) {
            ASSERT_FAIL();
        }
    }
}

/* Convierte en punteros las entradas de la sección skinVertGroups hacia la de skinVerts. */
void SceneDef_RelocSkinVertGroups(SceneDef *scene) {
    u32 i;
    s32 skinVertsSize = scene->skinVertsSize;
    u8 *base = (u8 *) scene->skinVerts;
    u32 n = scene->numSkinVertGroups;
    SVECTOR *end = (SVECTOR *) (base + skinVertsSize * sizeof(SVECTOR));
    SkinVertGroup *skinVertGroups = scene->skinVertGroups;

    for (i = 0; i < n; i++) {
        RELOC_OR_NULL(skinVertGroups[i].verts, base)
        if (skinVertGroups[i].verts >= end) {
            ASSERT_FAIL();
        }
    }
}

INCLUDE_RODATA("asm/level/nonmatchings/load_scene", s_CurrFreeMemory);
INCLUDE_RODATA("asm/level/nonmatchings/load_scene", s_CleaningUpFontStrings);
INCLUDE_RODATA("asm/level/nonmatchings/load_scene", s_DeletingObjectType);
INCLUDE_RODATA("asm/level/nonmatchings/load_scene", s_FlushingSlowFreeList);
INCLUDE_RODATA("asm/level/nonmatchings/load_scene", s_ReInitHeap);
INCLUDE_RODATA("asm/level/nonmatchings/load_scene", s_ResettingAudioSystem);
INCLUDE_RODATA("asm/level/nonmatchings/load_scene", s_NoPropertySets);
INCLUDE_RODATA("asm/level/nonmatchings/load_scene", s_PropertySetsNoMemory);

extern char s_NoPropertySets[];
extern char s_PropertySetsNoMemory[];

/* Tabla de punteros a los Property Set del archivo. */
void LoadPropertySets(s32 *file) {
    s32 *d = file;
    s32 i;
    u8 *s = (u8 *) (d + 1);
    u8 *t = (u8 *) d + 6;

    if (d[0] == -1) {
        printf(s_NoPropertySets);
        g_PropertySets = NULL;
        return;
    }
    g_PropertySets = malloc((d[0] + 1) * sizeof(PropertySet *));
    if (g_PropertySets == NULL) {
        printf(s_PropertySetsNoMemory);
        FATAL_STOP();
    }
    /* Tras la palabra del número, cada conjunto ocupa 2 bytes más 2 por cada volumen (su primer byte, invCount, es
       0xFF menos el número). */
    for (i = 0; i < d[0] + 1; i++) {
        g_PropertySets[i] = (PropertySet *) s;
        s = t + (0xFF - *s) * 2;
        t = s + 2;
    }
}

/* Vacía. La llama LoadScene tras leer el .bsd. */
void CreatePlayer_Stub(void) {
}

s32 ObjDef_RelocVerts(ObjDef *def);

/* Convierte en punteros los desplazamientos de un ObjDef recién cargado. */
void ObjDef_Relocate(ObjDef *def, SceneDef *sdef, s32 base) {
    if ((s32) def->anim == -1) {
        def->anim = 0;
    } else {
        SkelAnim *skel;
        s32 *anims;
        u16 i = 0;

        skel = def->anim = OFF_PTR(base, def->anim);
        anims = (s32 *) skel->anims;
        for (; i < skel->numAnims; i++) {
            if (anims[i] != -1) {
                anims[i] += (s32) sdef->anims;
            } else {
                anims[i] = 0;
            }
        }
    }
    RELOC_SECTION(def->skinMesh, sdef->skinMeshes)
    RELOC_SECTION(def->skinVerts, sdef->skinVertSets)
    RELOC_SECTION(def->bones, sdef->bones)
    RELOC(def->triggers, base)
    RELOC(def->verts, base)
    RELOC(def->normals, base)
    RELOC(def->colors, base)
    if (def->vertFile != NULL) {
        def->vertFile = OFF_PTR(base, def->vertFile);
        ObjDef_RelocVerts(def);
    }
    if (def->animFile != NULL) {
        def->animFile = OFF_PTR(base, def->animFile);
        ObjDef_RelocAnims(def);
    }
    if (def->unused24 != 0) {
        def->unused24 = base + def->unused24;
    }
    RELOC(def->tris, base)
    RELOC(def->trisColored, base)
    RELOC(def->trisFirst, base)
    RELOC(def->parts, base)
}

#ifndef LEVEL2P
/* Crea la cámara (cabeza de la lista) y el jugador y los une con Camera_SetTarget. */
void CreateCameraAndPlayer(void) {
    Obj *obj;
    Obj *other = Camera_Create();
    void *objectList = g_pObjectList;

    g_pCameraObj = other;
    g_pObjectList = other;
    other->next = objectList;
    obj = SpawnEntity(1, FindPlayerStart(0, objectList));
    g_pPlayerObj = obj;
    Player_Init(obj);
    Camera_SetTarget(g_pCameraObj, g_pPlayerObj, NULL);
}
#endif

#ifdef LEVEL2P
/* Crea las dos cámaras y los dos jugadores y los une. */
void CreateCamerasAndPlayers(void) {

    g_pCameraObj = Camera_Create();
    g_pCameraObj2 = Camera_Create();
    g_pCameraObj->next = g_pCameraObj2;
    g_pCameraObj2->next = g_pObjectList;
    g_pObjectList = g_pCameraObj;
    g_pPlayerObj = SpawnEntity(1, FindPlayerStart(0));
    Player_Init(g_pPlayerObj);
    g_pPlayerObj2 = SpawnEntity(1, FindPlayerStart(1));
    Player_Init(g_pPlayerObj2);
    Camera_SetTarget(g_pCameraObj, g_pPlayerObj, NULL);
    Camera_SetTarget(g_pCameraObj2, g_pPlayerObj2, NULL);
}

/* Segunda cargadora: lee otro .bsd, reubica sus secciones como LoadScene y añade sus ObjDef a los del nivel. */
void LoadExtraObjDefs(char *path) {
    s32 size;
    ExtraDefsFile *buf;
    SceneDef *base;
    u32 i;
    u32 n;
    ObjDef *defs;
    SceneDef *orig;
    s32 off;

    buf = (ExtraDefsFile *) CdLoadFile(path, &size, 0);
    base = &buf->scene;
    orig = base;
    off = ((s32) base->anims);
    n = buf->numDefs;
    defs = buf->defs;
    if (off != 0) {
        base->anims = OFF_PTR(base, off);
    }
    RELOC(base->animKeys, base)
    RELOC(base->animData, base)
    RELOC(base->bones, base)
    RELOC(base->skinMeshes, base)
    RELOC(base->skinPolys, base)
    RELOC(base->skinVertSets, base)
    RELOC(base->skinVertGroups, base)
    RELOC(base->skinVerts, base)
#if defined(PORT) && defined(LEVEL2P)
    if (s_PortPatchPolys) {
        PortWset_PatchPolys(base);
    }
#endif
    SceneDef_RelocAnims(base);
    SceneDef_RelocAnimKeys(base);
    SceneDef_RelocBones(base);
    SceneDef_RelocSkinMeshes(base);
    SceneDef_RelocSkinVertSets(base);
    SceneDef_RelocSkinVertGroups(base);
    for (i = 0; i < n; i++) {
        ObjDef_Relocate(&defs[i], orig, (s32) base);
    }
    memcpy(&g_ExtraObjDefs[g_NumExtraObjDefs], defs, n * sizeof(ObjDef));
    g_NumExtraObjDefs += n;
}
#endif

INCLUDE_RODATA("asm/level/nonmatchings/load_scene", s_TafPath);
INCLUDE_RODATA("asm/level/nonmatchings/load_scene", s_TafPathDir);

#ifdef LEVEL2P
INCLUDE_RODATA("asm/level2p/nonmatchings/load_scene", s_CharTafPath1);
INCLUDE_RODATA("asm/level2p/nonmatchings/load_scene", s_PlayersDir);
INCLUDE_RODATA("asm/level2p/nonmatchings/load_scene", s_CharTafPath2);
INCLUDE_RODATA("asm/level2p/nonmatchings/load_scene", s_WeaponsTafPath);
INCLUDE_RODATA("asm/level2p/nonmatchings/load_scene", s_WeaponsDir);
#endif

INCLUDE_RODATA("asm/level/nonmatchings/load_scene", s_BsdPath);
INCLUDE_RODATA("asm/level/nonmatchings/load_scene", s_BsdPathDir);

#ifdef LEVEL2P
INCLUDE_RODATA("asm/level2p/nonmatchings/load_scene", s_CharBsdPath1);
INCLUDE_RODATA("asm/level2p/nonmatchings/load_scene", s_CharBsdPath2);
INCLUDE_RODATA("asm/level2p/nonmatchings/load_scene", s_WeaponsBsdPath);
#endif

extern char s_TafPath[];

extern char s_TafPathDir[];
extern char s_CharTafPath1[];
extern char s_PlayersDir[];
extern char s_CharTafPath2[];
extern char s_WeaponsTafPath[];
extern char s_WeaponsDir[];
extern char s_BsdPath[];
extern char s_BsdPathDir[];
extern char s_CharBsdPath1[];
extern char s_CharBsdPath2[];
extern char s_WeaponsBsdPath[];

#define DRAW_BAR(W) \
    rc[0] = 0x8E; \
    rc[1] = 0xCF; \
    rc[2] = W; \
    rc[3] = 6; \
    ClearImage(rc, g_LoadBarR, g_LoadBarG, g_LoadBarB); \
    DrawSync(0)

/* Reubica un puntero de SceneDef si no es nulo. */
#define RELOC_FIELD(f) \
    if (g_pScene->f != 0) { \
        g_pScene->f = OFF_PTR(base, g_pScene->f); \
    }

/* Hereda un campo del ObjDef padre si está a 0. */
#define INHERIT_FIELD(f) \
    if (def->f == 0) { \
        def->f = src->f; \
    }

/* Modelos cargados: los del nivel y, en LEVEL2P, los de los personajes y las armas. */
#ifndef LEVEL2P
#define NUM_OBJ_DEFS g_ObjDefCount
#else
#define NUM_OBJ_DEFS (g_ObjDefCount + g_NumExtraObjDefs)
#endif

/* Carga el .bsd de la misión y el nivel: reubica SceneDef y los ObjDef que la siguen, resuelve la herencia entre ObjDef (parentId) y crea lo que la escena describe. */
s32 LoadScene(s32 msn, s32 lvl) {
    char path[0x80];
    s16 rc[4];
    s32 part; /* tramo del .bsd que cupo (CdLoadFileBestFit) */
    u8 *buf;
    u8 *base;
    u8 *p;
    SceneCtl *ctl;
    u32 i;
    u32 j; /* también guarda base */
    s32 k;
    s32 cnt;
    SceneDef *scene;
    s32 fog;

#ifdef LEVEL2P
    g_MatchChar1 = g_MultChar1;
    g_MatchChar2 = g_MultChar2;
    g_MatchWeaponSet = g_MultWeapons;
#ifdef PORT
    PortWset_Begin();
#endif
#endif
    /* Fuera el nivel anterior; texturas y bancos de sonido del nivel (.TAF) y, en LEVEL2P, los de los dos personajes
       y los del juego de armas elegido. */
    FreeLevelData(0);
    if (g_SceneDir[0] == 0) {
        sprintf(path, s_TafPath, msn, lvl, msn, lvl, g_TafVariant);
    } else {
        sprintf(path, s_TafPathDir, g_SceneDir, msn, lvl);
    }
    buf = CdLoadFile(path, 0, 0);
    if (buf != NULL) {
        SceneDef_LoadSoundBanks(Tim_UploadList((s32 *) buf), 0);
        free(buf);
    }
    DRAW_BAR(0x5A);
#ifdef LEVEL2P
    sprintf(path, s_CharTafPath1, s_PlayersDir, g_CharFiles[g_MatchChar1]);
    buf = CdLoadFile(path, 0, 0);
    SceneDef_LoadSoundBanks(Tim_UploadList((s32 *) buf), 4);
    free(buf);
    sprintf(path, s_CharTafPath2, s_PlayersDir, g_CharFiles[g_MatchChar2]);
    buf = CdLoadFile(path, 0, 0);
    SceneDef_LoadSoundBanks(Tim_UploadList((s32 *) buf), 5);
    free(buf);
    sprintf(path, s_WeaponsTafPath, s_WeaponsDir, g_WeaponSetFiles[g_MatchWeaponSet]);
    buf = CdLoadFile(path, 0, 0);
#ifdef PORT
    PortWset_LoadTaf((s32 *) buf, path);
#else
    SceneDef_LoadSoundBanks(Tim_UploadList((s32 *) buf), 1);
#endif
    free(buf);
#endif
    /* El .BSD: SceneDef seguido de las ObjDef; en LEVEL2P se añaden las de los personajes y las armas. */
    if (g_SceneDir[0] == 0) {
        sprintf(path, s_BsdPath, msn, lvl, msn, lvl);
    } else {
        sprintf(path, s_BsdPathDir, g_SceneDir, msn, lvl);
    }
    base = CdLoadFileBestFit(path, &part);
    DRAW_BAR(0x78);
    g_pScene = (SceneDef *) base;
    CreatePlayer_Stub();
#ifndef LEVEL2P
    j = (u32) base;
#else
    p = base;
#endif
    base += sizeof(SceneDef);
    if (g_pScene->noBackColor != 0) {
        g_pScene->unusedB0 = 0;
        g_pScene->unusedB2 = 0;
        g_pScene->unusedB4 = 0;
        g_pScene->unusedB6 = 0;
    }
    base += 4;
#ifndef LEVEL2P
    g_pObjDefs = (ObjDef *) base;
    base = (u8 *) j;
    g_ObjDefCount = part + 1;
#else
    g_NumExtraObjDefs = 0;
    g_ObjDefCount = part + 1;
    sprintf(path, s_CharBsdPath1, s_PlayersDir, g_CharFiles[g_MatchChar1]);
    LoadExtraObjDefs(path);
    sprintf(path, s_CharBsdPath2, s_PlayersDir, g_CharFiles[g_MatchChar2]);
    LoadExtraObjDefs(path);
    sprintf(path, s_WeaponsBsdPath, s_WeaponsDir, g_WeaponSetFiles[g_MatchWeaponSet]);
    LoadExtraObjDefs(path);
#ifdef PORT
    s_PortDefs2 = 0x7FFFFFFF;
    if (g_PortTwoSets) {
        s_PortDefs2 = g_ObjDefCount + g_NumExtraObjDefs;
        sprintf(path, s_WeaponsBsdPath, s_WeaponsDir, g_WeaponSetFiles[s_PortSet2]);
        s_PortPatchPolys = 1;
        LoadExtraObjDefs(path);
        s_PortPatchPolys = 0;
    }
#endif
    g_pObjDefs = (ObjDef *) base;
    base = p;
#endif
    /* Desplazamientos del archivo a punteros: colores animados, animaciones, esqueletos y mallas, y cada ObjDef. */
    for (i = 0; i < 40; i++) {
        if (g_pScene->animColorTab[i].numColors != 0) {
            g_pScene->animColorTab[i].colors = OFF_PTR(base, g_pScene->animColorTab[i].colors);
        } else {
            g_pScene->animColorTab[i].colors = 0;
        }
        g_pScene->animColorTab[i].timer = 0;
    }
    for (i = 0; i < 20; i++) {
        g_pScene->unused3FC[i].unusedE = 0;
        g_pScene->unused3FC[i].unusedC = 0;
    }
    RELOC_FIELD(anims);
    RELOC_FIELD(animKeys);
    RELOC_FIELD(animData);
    RELOC_FIELD(bones);
    RELOC_FIELD(skinMeshes);
    RELOC_FIELD(skinPolys);
    RELOC_FIELD(skinVertSets);
    RELOC_FIELD(skinVertGroups);
    RELOC_FIELD(skinVerts);
    DRAW_BAR(0x96);
    SceneDef_RelocAnims(g_pScene);
    SceneDef_RelocAnimKeys(g_pScene);
    SceneDef_RelocBones(g_pScene);
    SceneDef_RelocSkinMeshes(g_pScene);
    SceneDef_RelocSkinVertSets(g_pScene);
    SceneDef_RelocSkinVertGroups(g_pScene);
    for (i = 0; i < g_ObjDefCount; i++) {
        ObjDef_Relocate(ObjDef_Get(i), g_pScene, (s32) base);
    }
    /* Cada ObjDef con padre hereda de él lo que no trae; las del jugador dan los huecos de arma del nivel
       (g_SlotWeapons). */
    cnt = 0;
    i = 0;
    WHILE(i < NUM_OBJ_DEFS) {
        ObjDef *def;

        def = ObjDef_Get(i);
        if (def->parentId != -1) {
            ObjDef *src = NULL;

            for (j = 0; j < NUM_OBJ_DEFS; j++) {
                src = ObjDef_Get(j);
                if (src->id == def->parentId) {
                    break;
                }
            }
            if (def->numTriggers == 0) {
                def->numTriggers = src->numTriggers;
                def->triggers = src->triggers;
            }
            if (def->height == 0) {
                def->height = src->height;
                if (def->height == 0) {
                    def->height = src->height;
                }
            }
            if (def->scale.x == 0 && def->scale.y == 0 && def->scale.z == 0) {
                copyVec3(&def->scale, &src->scale);
            }
            if (def->soundBank == 0) {
                def->soundBank = src->soundBank;
            }
            if (def->vertFile == 0) {
                s32 k;

                def->vertFile = src->vertFile;
                def->extent = src->extent;
                for (k = 0; k < 8; k++) {
                    def->corners[k].vx = src->corners[k].vx;
                    def->corners[k].vy = src->corners[k].vy;
                    def->corners[k].vz = src->corners[k].vz;
                }
                def->verts = src->verts;
                def->numVerts = src->numVerts;
                def->numNormals = src->numNormals;
                def->normals = src->normals;
                def->numVertAnims = src->numVertAnims;
                def->vertAnims = src->vertAnims;
                copyVector(&def->unusedCC, &src->unusedCC);
            }
            if (def->animFile == 0) {
                def->animFile = src->animFile;
                def->firstAnim = src->firstAnim;
            }
            if (def->throwJoint < 0) {
                def->throwJoint = src->throwJoint;
                def->throwPoint[0] = src->throwPoint[0];
                if (def->throwJoint < 0) {
                    def->throwJoint2 = src->throwJoint2;
                    def->throwPoint[1] = src->throwPoint[1];
                }
            }
            if (def->parts == 0) {
                def->parts = src->parts;
                def->numParts = src->numParts;
            }
            if (def->anims == 0) {
                def->anims = src->anims;
                def->numAnims = src->numAnims;
            }
            if (def->tsp == 0) {
                def->tsp = src->tsp;
                def->tspNodes = src->tspNodes;
            }
            INHERIT_FIELD(anim);
            INHERIT_FIELD(tspColors);
            INHERIT_FIELD(unused20);
            INHERIT_FIELD(unused24);
            INHERIT_FIELD(unused28);
            INHERIT_FIELD(tris);
            INHERIT_FIELD(trisColored);
            INHERIT_FIELD(trisFirst);
            INHERIT_FIELD(skinMesh);
            INHERIT_FIELD(skinVerts);
            INHERIT_FIELD(bones);
            INHERIT_FIELD(colors);
            if (def->type == -1) {
                def->type = src->type;
            }
            for (k = 0; k < 4; k++) {
                if (def->altModels[k] == -1) {
                    for (k = 0; k < 4; k++) {
                        def->altModels[k] = src->altModels[k];
                    }
                    break;
                }
            }
        }
        if (def->type == TYPE_PLAYER) {
            u32 w;

            for (w = 0; w < 13; w++) {
                if (g_Weapons[w].defId == def->id) {
#if defined(PORT) && defined(LEVEL2P)
                    /* Las del segundo juego, a las ranuras del jugador 2; su modelo, si el primero no la tiene. */
                    if ((s32) i >= s_PortDefs2) {
                        s32 c;

                        g_PortSlotWeapons2[g_PortSlotCount2++] = w;
                        for (c = 0; c < cnt && g_SlotWeapons[c] != w; c++) {
                        }
                        if (c == cnt) {
                            g_Weapons[w].def = def;
                        }
                        break;
                    }
#endif
                    g_SlotWeapons[cnt++] = w;
                    g_Weapons[w].def = def;
                    break;
                }
            }
        }
        i++;
    }
    DRAW_BAR(0xB4);
    g_SlotCount = cnt;
    /* Objeto de la escena: entidades, conjuntos de propiedades, puntos y caminos. */
    g_pSceneObj = Scene_Create();
    ctl = g_pSceneObj->ctl;
    RELOC_FIELD(msgTable);
    if (g_pScene->entities != NULL) {
        ctl->entityHdr = g_pScene->entities = OFF_PTR(base, g_pScene->entities);
        Scene_InitEntities(g_pSceneObj);
    }
    if (g_pScene->propertySets != NULL) {
        LoadPropertySets(g_pScene->propertySets = OFF_PTR(base, g_pScene->propertySets));
    }
    if (g_pScene->points != NULL) {
        ctl->pointHdr = g_pScene->points = OFF_PTR(base, g_pScene->points);
        ctl->points = ctl->pointHdr->points;
        ctl->numPoints = ctl->pointHdr->count;
    }
    if (g_pScene->paths != NULL) {
        LoadPaths(g_pScene->paths = OFF_PTR(base, g_pScene->paths));
    } else {
        g_Paths = 0;
        g_PathCount = 0;
    }
    /* Niebla y colores de fondo y lejanía del GTE. */
    scene = g_pScene;
    if (scene->fogDist != 0) {
        gte_SetBackColor(scene->backR, scene->backG, scene->backB);
        if (scene->fogGray != 0) {
            gte_SetFarColor(0x80, 0x80, 0x80);
        } else {
            gte_SetFarColor(scene->backR, scene->backG, scene->backB);
        }
        fog = g_pScene->fogDist;
    } else {
        gte_SetBackColor(0, 0, 0);
        gte_SetFarColor(scene->backR, scene->backG, scene->backB);
        fog = 0;
    }
    SetFogNear(fog, 0x190);
    /* Mensajes, cámara y jugador(es) y marcador; se paran todas las voces. */
    MsgSys_Init();
#ifndef LEVEL2P
    CreateCameraAndPlayer();
#else
    CreateCamerasAndPlayers();
#endif
    ObjList_InsertAfterCamera(g_pSceneObj);
    Level_InitHud();
    DRAW_BAR(0xD2);
    Sound_StopAll();
    g_LevelLoaded = 1;
    return 0;
}

#ifndef LEVEL2P
ASM_PAD(1);
#endif

#ifdef LEVEL2P
/* Nombre del personaje elegido por el jugador 1 o 2. */
s32 Match_CharacterName(s32 player) {
    if ((u8) player == 0) {
        return g_CharNames[g_MatchChar1];
    }
    return g_CharNames[g_MatchChar2];
}

/* Índice del juego de armas elegido en la shell (0 a 4: Set1 a Set5). */
s32 Match_WeaponSet(void) {
    return g_MatchWeaponSet;
}
#endif
