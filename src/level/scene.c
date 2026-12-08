/* Escena: colores animados, primitivas y carga de compartimentos por zona. */
#include "game.h"

extern u8 *g_PrimLimit;
extern u32 g_MaxCompartmentSize;
extern s32 g_NumMissing;
extern s32 g_NumSpare;
extern EntityDefZone *g_LastStreamZone;
extern u8 *g_PrimPool;
extern s32 g_NumCompartmentFiles;
extern s32 g_InitialCompartments[];
extern EntityDefZone *g_pStreamZone;
extern s32 g_MissingCompartments[];
extern s32 g_SpareSlots[];

/* Avanza los colores animados de la escena. Cada uno recorre su tabla con su temporizador. */
void Scene_UpdateAnimColors(void) {
    {
        u32 i;

        for (i = 0; i < g_pScene->animColors; i++) {
            AnimColor *animColorTab = &g_pScene->animColorTab[i];

            if (animColorTab->numColors != 0) {
                if (--animColorTab->timer <= 0) {
                    if (++animColorTab->index >= animColorTab->numColors) {
                        animColorTab->index = 0;
                    }
                    animColorTab->timer = ((CVECTOR *) animColorTab->colors)[animColorTab->index].cd;
                    animColorTab->color = animColorTab->colors[animColorTab->index];
                }
            }
        }
    }
}

/* Elige la mitad de g_PrimPool del búfer de dibujo `bufIdx`: deja g_PrimNext al principio y g_PrimLimit al final. */
void Prim_SelectBuffer(s32 bufIdx) {
    u8 *first = g_PrimPool + (g_pScene->primPoolSize * bufIdx);

    g_PrimNext = first;
    g_PrimLimit = (first + g_pScene->primPoolSize) - 1;
}

/* Devuelve la primera primitiva libre y deja en `*limit` el límite de la reserva (el primer argumento no se usa). */
void *Prim_Begin(s32 unused, void *limit) {
    *(u8 **) limit = g_PrimLimit;
    return g_PrimNext;
}

/* Guarda hasta dónde se han usado las primitivas. */
void Prim_End(void *prim) {
    g_PrimNext = prim;
}

/* onUpdate del objeto escena: avanza los colores animados. */
void Scene_Update(void) {
    Scene_UpdateAnimColors();
}

/* onDraw del objeto escena: dibuja la geometría de cada compartimento cargado (salvo el que se está cargando) y las
   marcas de impacto (Decals_Draw), y entre las dos borra g_DynLightOn, la marca de luz nueva con la que el sombreado de los
   compartimentos quema los colores de vértice (la luz se sigue sumando). En LEVEL, antes,
   los indicadores de impacto y las máscaras de visibilidad desde el ojo (Scene_VisAtCamera). */
#ifndef LEVEL2P
void Scene_Draw(Obj *obj, DrawCtx *ctx) {
    HitIndicator_Draw(g_pPlayerObj);
    g_VisMask0 = Scene_VisAtCamera((s32)g_VisMask1);
    Gte_SetObjMatrix(obj);
    if (g_NumCompartments != 0) {
        s32 i;

        for (i = 0; i < g_NumCompartments; i++) {
            if (i != g_LoadingCompartment) {
                Compartment_Draw(&g_CompartmentRender[i], ((s32) ctx->ot), ctx->bufIdx, i);
            }
        }
    }
    g_DynLightOn = 0;
    Decals_Draw();
}
#else
void Scene_Draw(Obj *obj, DrawCtx *ctx) {
    s32 i;

    Gte_SetObjMatrix(obj);
    for (i = 0; i < g_NumCompartments; i++) {
        if (i != g_LoadingCompartment) {
            Compartment_Draw(&g_CompartmentRender[i], ((s32) ctx->ot), ctx->bufIdx, i);
        }
    }
    g_DynLightOn = 0;
    Decals_Draw();
}
#endif

/* Suelta el bloque propio del RenderObj del compartimento de la plaza `idx` (DeleteTSPFile), si lo tiene, y la deja
 * libre. */
void Compartment_Free(s32 idx) {
    s32 *slots = g_SlotCompartment;
    s32 *slot = &slots[idx];

    if (*slot != -1) {
        DeleteTSPFile(idx);
    }
    *slot = -1;
}

/* onDelete del objeto escena: suelta todos los compartimentos. */
void Scene_OnDelete(Obj *obj) {
    s32 slot;

    for (slot = 0; slot < g_NumCompartments; slot++) {
        Compartment_Free(slot);
    }
    FileList_Free();
    SimpleObjectDeleteHandler(obj);
}

extern char s_TspPath[];

/* Carga los compartimentos con los que empieza el nivel. */
void Compartments_LoadInitial(void) {
    char buf[0x28];
    s32 i;

    g_NumCompartments = g_pScene->numStreamed;
    for (i = 0; i < g_NumCompartments; i++) {
        sprintf(buf, s_TspPath, g_pScene, g_InitialCompartments[i]);
        Compartment_LoadNow(buf, i);
        g_SlotCompartment[i] = g_InitialCompartments[i];
    }
}

/* Crea el objeto escena (tipo 3, sin modelo): reserva las primitivas g_PrimPool y da de alta los ficheros de geometría (TSP) del nivel, apuntando cuáles se cargan al empezar. */
Obj *Scene_Create(void) {
    char buf[40];
    Obj *obj;
    s32 i;
    FileEnt *file;
    s32 n = 1;
    s32 cnt = 0;

    g_MaxCompartmentSize = 0;
    obj = Obj_Create(0, sizeof(SceneCtl), -1, 0, 0, 0, 0, 0);
    i = 0;
    if (obj != NULL) {
        obj->type = TYPE_SCENE;
        obj->flags2 = OBJ2_NO_WALLS | OBJ2_NO_TOUCH | OBJ2_NO_AIM;
        obj->onUpdate = (void *) Scene_Update;
        obj->onDraw = Scene_Draw;
        obj->onDelete = Scene_OnDelete;
        setVec3(&obj->scale, 0x10000, 0x10000, 0x10000);
        obj->collideMask = 0;
        obj->onDamage = NULL;
        obj->onCollide = NULL;
        setVec3(&obj->pos, 0, 0, 0);
        setVec3(&obj->rot, 0, 0, 0);
        obj->onGround = 1;
        obj->flags |= OBJ_FROZEN | OBJ_SCENE;
        /* Primitivas de los dos búferes y los archivos de los compartimentos (TSP), numerados seguidos desde 1 y
           dados de alta tantos como diga la escena (FileList_Add reintenta sin fin si uno no está en el CD; solo se
           pasa al número siguiente si falla su malloc); los que se cargan al empezar se apuntan aparte. */
#ifdef PORT
        /* Pantalla propia en LEVEL2P (src/level2p/display.c): cada vista de pantalla completa enseña el doble de
           escena; sin sitio, Render_ se salta los modelos. La escena se lee del CD en cada LoadScene. */
        if (port_fullview()) {
            g_pScene->primPoolSize *= 2;
        }
        /* Y cuatro veces más sitio en cualquier caso: la primera misión ya llega a usar 51 000 de sus 80 000 bytes, y
           con el panorámico y la distancia de dibujo mayor (comp.rs) se quedaría corta: lo que no cabe no se dibuja
           (modelos a medias, el cielo sin estrellas). Aquí el montón tiene 4 MB, no 1,2. */
        g_pScene->primPoolSize *= 4;
#endif
        g_PrimPool = malloc(g_pScene->primPoolSize * 2);
        g_NumCompartmentFiles = g_pScene->numFiles;
        g_NumCompartments = g_pScene->numStreamed;
        i = 0;
        WHILE(i < g_NumCompartmentFiles) {
            u32 size;

            do {
                sprintf(buf, s_TspPath, g_pScene, n++);
                file = FileList_Add(buf);
            } while (file == NULL);
            if (g_pScene->firstStreamed < n && cnt < g_pScene->numStreamed) {
                g_InitialCompartments[cnt] = n - 1;
                cnt++;
            }
            size = file->info.size;
            if (g_MaxCompartmentSize < size) {
                MATCH_BLOCK_BEGIN /* sin el bucle, loop.c no saca fuera el `lui` de g_MaxCompartmentSize */
                    g_MaxCompartmentSize = size;
                MATCH_BLOCK_END;
            }
            i++;
        }
        /* Un búfer por compartimento cargado a la vez, del tamaño del mayor. */
        for (i = 0; i < g_NumCompartments; i++) {
            g_CompartmentBufs[i] = malloc(g_MaxCompartmentSize + 0x7FF);
        }
    }
    return obj;
}

/* Sin zona ni compartimentos pendientes. */
void CompStream_Reset(void) {
    g_pStreamZone = NULL;
    g_NumMissing = 0;
    g_NumSpare = 0;
}

/* 1 si el compartimento está en alguna de las 4 plazas. */
s32 CompStream_IsLoaded(s32 x) {
    s32 i = 0;
    s32 *slotCompartment = g_SlotCompartment;

    while (i < 4) {
        i++;
        if (*slotCompartment != x) {
            slotCompartment++;
            continue;
        }
        return 1;
    }
    return 0;
}

/* Lista los compartimentos que pide la zona actual y no están cargados. */
void CompStream_ListMissing(void) {
    s32 i;
    s32 m = -1;

    for (i = 3; i >= 0; i--) {
        g_MissingCompartments[i] = m;
    }
    if (g_pStreamZone != NULL) {
        i = 0;
        if (CompStream_IsLoaded(g_pStreamZone->comps[0]) == 0) {
            g_MissingCompartments[i++] = g_pStreamZone->comps[0];
        }
        if (CompStream_IsLoaded(g_pStreamZone->comps[1]) == 0) {
            g_MissingCompartments[i++] = g_pStreamZone->comps[1];
        }
        if (CompStream_IsLoaded(g_pStreamZone->comps[2]) == 0) {
            g_MissingCompartments[i++] = g_pStreamZone->comps[2];
        }
        if (CompStream_IsLoaded(g_pStreamZone->comps[3]) == 0) {
            g_MissingCompartments[i++] = g_pStreamZone->comps[3];
        }
        g_NumMissing = i;
    }
}

/* 0 si el compartimento es uno de los cuatro que pide la zona actual. */
s32 CompStream_NotWanted(s32 comp) {
    if (g_pStreamZone->comps[0] == comp) {
        return 0;
    }
    if (g_pStreamZone->comps[1] == comp) {
        return 0;
    }
    if (g_pStreamZone->comps[2] == comp) {
        return 0;
    }
    return g_pStreamZone->comps[3] != comp;
}

/* Lista las plazas cuyo compartimento ya no pide la zona. */
void CompStream_ListSpare(void) {
    s32 i;
    s32 m;

    g_NumSpare = 0;
    m = -1;
    for (i = 3; i >= 0; i--) {
        g_SpareSlots[i] = m;
    }
    if (g_pStreamZone != NULL) {
        for (i = 0; i < 4; i++) {
            if (g_SlotCompartment[i] != -1 && CompStream_NotWanted(g_SlotCompartment[i]) != 0) {
                g_SpareSlots[g_NumSpare] = i;
                g_NumSpare++;
            }
        }
    }
}

/* Cambia la zona actual (la entidad que dice qué compartimentos hacen falta) y da un paso. */
void CompStream_SetZone(EntityDef *edef) {
    g_pStreamZone = (EntityDefZone *) edef;
    CompStream_Step();
}

INCLUDE_RODATA("asm/level/nonmatchings/scene", s_TspPath);
INCLUDE_RODATA("asm/level/nonmatchings/scene", s_InterruptCompartment);

extern char s_InterruptCompartment[];

/* Si no hay lectura en curso que siga haciendo falta, descarga una plaza sobrante y empieza a leer en ella el primer compartimento que falta. */
void CompStream_Step(void) {
    char buf[0x40];

    if (g_LoadingCompartment != -1) {
        if (CompStream_NotWanted(g_SlotCompartment[g_LoadingCompartment]) == 0) {
            return;
        }
        printf(s_InterruptCompartment);
    }
    g_LastStreamZone = g_pStreamZone;
    CompStream_ListMissing();
    CompStream_ListSpare();
    if (g_NumMissing != 0) {
        s32 z;

        if (g_NumMissing != g_NumSpare) {
            Fatal_ShowCode(5, 0x20);
        }
        z = *g_SpareSlots;
        DeleteTSPFile(z);
        sprintf(buf, s_TspPath, g_pScene, g_MissingCompartments[0]);
        StartCompartmentStream(buf, z);
        g_SlotCompartment[z] = g_MissingCompartments[0];
    }
}
