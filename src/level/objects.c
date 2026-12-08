/* Objetos: creación, lista, actualización y dibujo (objects.cpp en el original). */
#include "game.h"
#ifdef PORT
#include "port_draw.h"
void Scene_Draw(Obj *obj, DrawCtx *ctx);
#endif

s32 Obj_Move(Obj *obj);
void Obj_DrawModel(Obj *obj, DrawCtx *ctx, s32 bias);
void Handle_Register(Obj *out, Obj *obj);
extern void *g_pObjRef0;
extern void *g_pObjRef1;
extern void *g_pObjRef2;
extern void *g_pObjRef3;
extern void *g_pObjRef5;
extern void *g_pObjRefs[];
extern s32 g_ObjectGenCounter;
extern u32 g_ObjectTableCount;
extern s32 g_ObjectGen[];
extern s32 g_ObjectDeleteFlags[];
extern s16 g_MoveFloorY;
extern char s_ObjectsCpp[];

#ifndef LEVEL2P
extern HitEntry *g_pHitList;
extern void *g_pObjRef4;
extern void *g_pObjRef6;
#else
void *calloc(s32, s32);
void Handle_MarkForDelete(void *h);
extern s32 g_NumEnemies;
extern s32 g_MaxEnemies;
extern s32 g_PushDir;
#endif

INCLUDE_RODATA("asm/level/nonmatchings/objects", s_SimpleObjectDeleteHandler);

extern char s_SimpleObjectDeleteHandler[];

/* onDelete básico: quita sus registros de mensajes, libera su AiBlock y, dos fotogramas después, el propio objeto. */
void SimpleObjectDeleteHandler(Obj *obj) {
    AiBlock *ai;

    UnregisterObjectMessages(obj, 0);
    ai = obj->ai;
    if (ai != 0) {
        free(ai);
    }
    Mem_FreeLater(obj, 2, s_SimpleObjectDeleteHandler, s_ObjectsCpp, 0xBA);
}

/* onDelete de los objetos con modelo: FreeRenderObject y SimpleObjectDeleteHandler. */
void ObjectDeleteHandler(Obj *obj) {
    if ((obj->render) != 0) {
        FreeRenderObject(obj->render, obj, 2);
    }
    SimpleObjectDeleteHandler(obj);
}

/* ¿Está el objeto dentro de la distancia de visión de la cámara `other`? Distancia aproximada: el eje mayor más un
 * cuarto de los otros dos. */
s32 Obj_InViewDist(Obj *obj, Obj *other) {
    SVECTOR d;
    s32 axCopy;
    CameraCtl *cam;
    s32 ax;
    s32 ay;
    s32 az;
    s32 t;
    s32 dist;

    cam = other->ctl;
    d.vx = (obj->pos.x >> 16) - (other->pos.x >> 16);
    ax = abs(d.vx);
    d.vy = (obj->pos.y >> 16) - (other->pos.y >> 16);
    axCopy = ax;
    ay = abs(d.vy);
    d.vz = (obj->pos.z >> 16) - (other->pos.z >> 16);
    az = abs(d.vz);
    if (axCopy < ay) {
        t = ax;
        ax = ay;
        ay = t;
    }
    if (ax < az) {
        t = ax;
        ax = az;
        az = t;
    }
    ay += az;
    dist = ax + (ay >> 2);
    /* Con los enemigos casi al máximo y otros esperando a aparecer, uno que cede su sitio, lejos (3501 o más) y
       detrás del jugador se da por fuera de la vista para que se borre. */
    if ((obj->flags2 & OBJ2_YIELDS_SLOT) && g_NumEnemies >= g_MaxEnemies - 1 && g_SpawnQueueCount != 0 &&
        dist >= 0xDAD) {
        SVECTOR v;
        Obj *target;
        s32 r;

        target = inl_ObjFromHandle(cam->hTarget);
        setVector(&v, target->m.m[0][2], target->m.m[1][2], target->m.m[2][2]);
        gte_dotrow0(&d, &v);
        gte_mfc2(r, 25);
        if (r < 0) {
            obj->seen = 1;
            obj->offscreenLeft = 1;
            return 0;
        }
    }
    return dist <= cam->viewDist;
}

/* El objeto no se ha dibujado: si además no está al alcance de la cámara (en LEVEL2P, de ninguna de las dos), le quita
   un fotograma de vida fuera de vista. */
#ifndef LEVEL2P
void Obj_TickOffscreen(Obj *obj) {
    s32 inView = Obj_InViewDist(obj, g_pCameraObj);

    if (inView == 0) {
        obj->drawn = 0;
        inView = obj->offscreenLeft - 1; /* la misma variable, ya con los fotogramas que quedan */
        obj->offscreenLeft = inView;
    }
}
#else
void Obj_TickOffscreen(Obj *obj) {
    s32 outOfView = 0;

    if (Obj_InViewDist(obj, g_pCameraObj) == 0) {
        outOfView = Obj_InViewDist(obj, g_pCameraObj2) == 0;
    }
    if (outOfView) {
        obj->drawn = 0;
        obj->offscreenLeft -= 1;
    }
}
#endif

/* onDraw por defecto: pone la pose y dibuja el modelo según las banderas de recorte (OBJ_CULL_POSE, OBJ_CULL_DRAW). */
#ifndef LEVEL2P
void Obj_DefaultDraw(Obj *obj, DrawCtx *ctx) {
    s32 doPose = 1;
    s32 visible = 1;

    /* Fuera de la vista: con OBJ_CULL_POSE la pose solo se calcula si aún no se ha visto; con OBJ_CULL_DRAW no se
       dibuja. */
    if ((obj->flags & (OBJ_CULL_DRAW | OBJ_CULL_POSE)) && (Obj_BoundsInView(obj) == 0)) {
        s32 flags = obj->flags;

        if (flags & OBJ_CULL_POSE) {
            doPose = obj->seen < 1U;
        }
        if (flags & OBJ_CULL_DRAW) {
            visible = 0;
        }
    }
    if (doPose != 0) {
        if (obj->render->skel == 0) {
            DrawNoModel_Stub(obj);
        } else {
            Obj_UpdatePose(obj);
        }
    } else {
        Obj_UpdateBounds(obj);
    }
    /* Se dibuja salvo si es el que la cámara oculta: el jugador con su propia proyección (las manos) y más cerca en la
       tabla de orden (sesgo 0xC0), uno en un punto de la escena más lejos (-0x40) y el resto normal (0x80). El sesgo
       solo cuenta en un modelo sin esqueleto, sin dueño y con tabla propia (RenderObj_Draw); el jugador va siempre a
       la casilla 1 por los dos caminos, así que su 0xC0 no actúa. Recortado por OBJ_CULL_DRAW, cuenta fuera de
       pantalla (el que oculta la cámara, no). */
    if (visible != 0) {
        s32 hHidden2 = ((CameraCtl *) g_pCameraObj->ctl)->hHidden;

        if (inl_ObjFromHandle(hHidden2) != obj) {
            if (obj->flags & OBJ_PLAYER) {
                SetGeomScreen(0x85);
                Obj_DrawModel(obj, ctx, 0xC0);
                SetGeomScreen(g_DrawCtx.projDist);
                return;
            }
            if (obj->flags2 & OBJ2_AT_POINT) {
                Obj_DrawModel(obj, ctx, -0x40);
                return;
            }
            Obj_DrawModel(obj, ctx, 0x80);
        }
    } else {
        Obj_TickOffscreen(obj);
    }
}
#else
void Obj_DefaultDraw(Obj *obj, DrawCtx *ctx) {
    s32 doPose = 1;
    s32 visible = 1;

    /* El otro jugador se dibuja solo si está en la vista (y siempre se le calcula la pose); el resto, como en LEVEL. */
    if ((obj != g_pViewPlayer) && (obj->flags & OBJ_PLAYER)) {
        visible = Obj_BoundsInView(obj);
    } else if ((obj->flags & (OBJ_CULL_DRAW | OBJ_CULL_POSE)) && (Obj_BoundsInView(obj) == 0)) {
        if ((obj->flags & OBJ_CULL_POSE) && (obj->seen != 0)) {
            doPose = 0;
        }
        if (obj->flags & OBJ_CULL_DRAW) {
            visible = 0;
        }
    }
    if (doPose != 0) {
        if (obj->render->skel == 0) {
            DrawNoModel_Stub(obj);
        } else {
            Obj_UpdatePose(obj);
        }
        /* Del otro jugador se ve el cuerpo entero (PlayerCtl.body), no las manos. */
        if ((obj != g_pViewPlayer) && (obj->flags & OBJ_PLAYER)) {
            void *ctl = obj->ctl;

            if (((PlayerCtl *) ctl)->body.skel == 0) {
                PlayerBodyPose_Stub(obj, ctl + 0xA4);
            } else {
                u8 *e = ctl + 0xA4;

                Obj_PoseSkeletonThunk(obj, e);
                Player_PoseBody(obj, e);
            }
        }
    } else {
        Obj_UpdateBounds(obj);
    }
    /* El jugador que mira, con su propia proyección (las manos); los dos jugadores, más cerca en la tabla de orden
       (sesgo 0xC0); un objeto en un punto de la escena, más lejos (-0x40); el resto normal (0x80). El sesgo solo cuenta
       en un modelo sin esqueleto, sin dueño y con tabla propia (RenderObj_Draw): con esqueleto, el jugador que mira va a
       la casilla 1 y el otro a su zMin. */
    if (visible != 0) {
        s32 hHidden2 = ((CameraCtl *) g_pDrawCamera->ctl)->hHidden;

        if (inl_ObjFromHandle(hHidden2) != obj) {
            if (obj->flags & OBJ_PLAYER) {
                if (obj == g_pViewPlayer) {
                    SetGeomScreen(0x85);
                    Obj_DrawModel(obj, ctx, 0xC0);
                    SetGeomScreen(g_DrawCtx.projDist);
                    return;
                }
                Obj_DrawModel(obj, ctx, 0xC0);
                return;
            }
            if (obj->flags2 & OBJ2_AT_POINT) {
                Obj_DrawModel(obj, ctx, -0x40);
                return;
            }
            Obj_DrawModel(obj, ctx, 0x80);
        }
    } else {
        Obj_TickOffscreen(obj);
    }
}
#endif

INCLUDE_RODATA("asm/level/nonmatchings/objects", s_ObjectsCpp);

/* Matriz del objeto a partir de rot, pos y escala. */
void Obj_UpdateMatrix(Obj *obj) {
    SVECTOR r = {0, 0, 0, 0};
    VECTOR t = {0, 0, 0, 0};
    VECTOR s = {0x1000, 0x1000, 0x1000, 0};
    MATRIX *m;
    r.vx = obj->rot.x >> 16;
    r.vy = obj->rot.y >> 16;
    m = &obj->m;
    r.vz = obj->rot.z >> 16;
    RotMatrixYXZ(&r, m);
    setVector(&t, obj->pos.x >> 16, obj->pos.y >> 16, obj->pos.z >> 16);
    TransMatrix(m, &t);
    setVector(&s, obj->scale.x >> 4, obj->scale.y >> 4, obj->scale.z >> 4);
    ScaleMatrix(m, &s);
}

#ifdef LEVEL2P
/* Matriz del cuerpo visible del jugador con su giro, su posición y su escala. */
void Player_UpdateBodyMatrix(Obj *obj) {
    SVECTOR r = {0, 0, 0, 0};
    VECTOR t = {0, 0, 0, 0};
    VECTOR s = {0x1000, 0x1000, 0x1000, 0};
    PlayerCtl *ctl;
    MATRIX *bodyMtx;

    ctl = obj->ctl;
    r.vx = 0;
    r.vy = obj->rot.y >> 16;
    bodyMtx = &ctl->bodyMtx;
    r.vz = obj->rot.z >> 16;
    RotMatrixYXZ(&r, bodyMtx);
    setVector(&t, ctl->bodyMarkPos.x >> 16, ctl->bodyMarkPos.y >> 16, ctl->bodyMarkPos.z >> 16);
    TransMatrix(bodyMtx, &t);
    setVector(&s, obj->scale.x >> 4, obj->scale.y >> 4, obj->scale.z >> 4);
    ScaleMatrix(bodyMtx, &s);
}
#endif

/* Matriz solo de rotación del objeto. */
void Obj_RotMatrix(Obj *obj, MATRIX *m) {
    SVECTOR r = {0, 0, 0, 0};
    VECTOR t = {0, 0, 0, 0};

    setVector(&r, obj->rot.x >> 16, obj->rot.y >> 16, obj->rot.z >> 16);
    RotMatrixYXZ(&r, m);
    TransMatrix(m, &t);
}

/* Definición de objeto número `idx` del nivel (0x100 bytes cada una); en LEVEL2P, pasada la tabla del nivel
   (g_ObjDefCount), las de g_ExtraObjDefs. */
ObjDef *ObjDef_Get(s32 idx) {
#ifndef LEVEL2P
    return &g_pObjDefs[idx];
#else
    if (idx < g_ObjDefCount) {
        return &g_pObjDefs[idx];
    }
    return g_ExtraObjDefs + (idx - g_ObjDefCount);
#endif
}

/* Índice de la definición de objeto con ese id; -1 si no está. En LEVEL2P busca también en g_ExtraObjDefs, con índices
   desde g_ObjDefCount. */
s32 ObjDef_Find(s32 id) {
    if (id != -1) {
        u32 i;

        for (i = 0; i < g_ObjDefCount; i++) {
            if (g_pObjDefs[i].id == id) {
                return i;
            }
        }
#ifdef LEVEL2P
        for (i = 0; i < g_NumExtraObjDefs; i++) {
            if (g_ExtraObjDefs[i].id == id) {
                return i + g_ObjDefCount;
            }
        }
#endif
    }
    return -1;
}

/* Copia `size` bytes de `src` al bloque propio y avanza. */
#define COPY(src, size)     \
    {                       \
        u8 *d = buf;        \
        s32 n = size;       \
                            \
        buf += n;           \
        memcpy(d, src, n);  \
    }

/* Deja una referencia sin objeto. El do/while pesa en el reparto de registros (research BC). */
#define HANDLE_CLEAR(h) do { Handle_Set(h, 0); } while (0)

/* Monta el objeto de dibujo (modelo, piezas, animación) a partir de una definición; pareja de FreeRenderObject. */
s32 InitRenderObject(RenderObj *inst, ObjDef *def, s32 flags, Obj *obj) {
    s32 i;
    s32 size = 0;
    u8 *buf = NULL;
    s32 ok = 1;

    inst->alpha = 0x80;
    inst->buf = 0;
    inst->semiTrans = 0;
    inst->flags = flags;
    inst->def = def;
    /* Tamaño del bloque propio: lo que no se comparte con la definición (triángulos si otro ya los tomó, vértices y,
       sin nodos del TSP, los anteriores y los colores, normales, tabla de orden, 0xB0 por pieza si el nivel trae
       MODEL_PARTS_OWN, y esqueleto). */
    if (!(flags & RENDER_SHARE_GEOM) && def->geomTaken != 0) {
        if (def->tris != NULL) {
            size = *def->tris * 16 + 0x14;
        }
        if (def->trisColored != NULL) {
            size += *def->trisColored * 4 + 8;
        }
        if (def->trisFirst != NULL) {
            size += *def->trisFirst * 16 + 0x14;
        }
    }
    if (!(flags & RENDER_SHARE_VERTS)) {
        size += def->numVerts * 8;
    }
    if (def->tspNodes == 0) {
        if (!(flags & RENDER_NO_PREV)) {
            size += def->numVerts * 8;
        }
        if (!(flags & RENDER_SHARE_COLORS)) {
            size += def->numVerts * 4;
        }
    }
    if (!(flags & RENDER_SHARE_NORMALS)) {
        size += def->numNormals * 8;
    }
    if (!(flags & RENDER_NO_OT)) {
        size += 0x1000;
    }
    if (ObjDef_Find(MODEL_PARTS_OWN) >= 0) {
        size += def->numParts * 0xB0;
    }
    if (def->anim != NULL) {
        size += def->anim->anims[0]->numJoints * 8;
        size += def->anim->anims[0]->numJoints * 8;
        size += def->anim->anims[0]->numJoints * 8;
    } else {
        inst->skel = 0;
        inst->numAnims = 0;
        inst->numJoints = 0;
        inst->skinMesh = 0;
        inst->bones = 0;
        inst->pose = 0;
        inst->poseBuf = 0;
        inst->poseAnims = 0;
        inst->skinVerts = 0;
        inst->prevPose = 0;
        inst->jointPos = 0;
    }
    /* Un bloque para todo (los soldados y perros de LEVEL, de su reserva; en LEVEL2P no hay reserva y fallaría, pero
       no se crean soldados ni perros). */
    if (size > 0) {
        s32 type = def->type;

        if (type == TYPE_SOLDIER || type == TYPE_DOG) {
#ifndef LEVEL2P
            buf = ((u8 * (*) (s32)) EnemyMeshPool_Alloc)(size);
#else
            buf = NULL;
#endif
        } else {
            buf = malloc(size);
        }
        if (buf == NULL) {
            goto fail;
        }
        inst->buf = buf;
    }
    /* Esqueleto: poses actual y anterior y posiciones de las articulaciones, empezando en el fotograma 0 de la primera
       animación. */
    if (def->anim != NULL) {
        inst->numAnims = def->anim->numAnims;
        inst->poseAnims = def->anim->anims;
        inst->numJoints = inst->poseAnims[0]->numJoints;
        inst->skel = def->anim;
        inst->skinMesh = def->skinMesh;
        inst->skinVerts = def->skinVerts;
        inst->bones = def->bones;
        inst->poseBuf = (Quat *) buf;
        buf += inst->numJoints * 8;
        inst->prevPose = (Quat *) buf;
        buf += inst->numJoints * 8;
        inst->jointPos = (SVECTOR *) buf;
        buf += inst->numJoints * 8;
        memcpy(inst->prevPose, inst->poseAnims[0]->frames[0].quats, inst->numJoints * sizeof(Quat));
        memcpy(inst->poseBuf, inst->poseAnims[0]->frames[0].quats, inst->numJoints * sizeof(Quat));
        inst->pose = 0;
        inst->rootPos.vx = inst->poseAnims[0]->frames[0].root.x;
        inst->rootPos.vy = inst->poseAnims[0]->frames[0].root.y;
        inst->rootPos.vz = inst->poseAnims[0]->frames[0].root.z;
        inst->prevRootPos = inst->rootPos;
    }
    /* El primero que la pide se queda con la geometría de la definición; los demás copian los triángulos con color. */
    if ((flags & RENDER_SHARE_GEOM) || def->geomTaken == 0) {
        inst->unused14 = def->unused20;
        inst->unused1C = def->unused28;
        inst->unused18 = def->unused24;
        inst->tris = def->tris;
        inst->trisColored = def->trisColored;
        inst->trisFirst = def->trisFirst;
        if (def->geomTaken == 0) {
            def->geomTaken = 1;
            inst->flags |= RENDER_OWNS_GEOM;
        }
    } else {
        inst->unused14 = 0;
        inst->unused18 = 0;
        inst->unused1C = 0;
        inst->tris = 0;
        inst->trisColored = 0;
        inst->trisFirst = 0;
        if (def->tris != NULL) {
            inst->tris = def->tris;
        }
        if (def->trisColored != NULL) {
            inst->trisColored = (s32 *) buf;
            COPY(def->trisColored, *def->trisColored * 4 + 8);
        }
        if (def->trisFirst != NULL) {
            inst->trisFirst = def->trisFirst;
        }
    }
    /* Vértices, colores y normales: los de la definición o copias propias. */
    inst->numVerts = def->numVerts;
    if (flags & RENDER_SHARE_VERTS) {
        inst->verts = def->verts;
    } else {
        inst->verts = (SVECTOR *) buf;
        COPY(def->verts, def->numVerts * 8);
    }
    if (def->tspNodes == 0) {
        if (!(flags & RENDER_NO_PREV)) {
            inst->prevVerts = (SVECTOR *) buf;
            buf += def->numVerts * 8;
        }
        inst->blendAnim = -1;
        inst->blendFrame = -1;
        if (flags & RENDER_SHARE_COLORS) {
            inst->colors = def->colors;
        } else {
            inst->colors = (u32 *) buf;
            memcpy(buf, def->colors, def->numVerts * 4);
            buf += def->numVerts * 4;
        }
    }
    inst->numNormals = def->numNormals;
    if (flags & RENDER_SHARE_NORMALS) {
        inst->normals = def->normals;
    } else if (inst->normals != 0) {
        inst->normals = (SVECTOR *) buf;
        COPY(def->normals, def->numNormals * 8);
    } else {
        inst->normals = 0;
    }
    /* Tabla de orden propia, de dos fotogramas. */
    if (!(flags & RENDER_NO_OT)) {
        inst->ownOt[0] = buf;
        buf += 0x800;
        inst->ownOt[1] = buf;
    } else {
        inst->ownOt[0] = 0;
        inst->ownOt[1] = 0;
    }
    for (i = 0; i < 1; i++) {
        inst->sel[i].anim = -1;
        inst->sel[i].frame = 0;
    }
    HANDLE_CLEAR(&inst->hOwner);
    inst->owner = 0;
    /* El objeto toma altura, escala y piezas de choque de la definición. */
    if (obj != NULL) {
        obj->height = def->height;
        copyVec3(&obj->scale, &def->scale);
        obj->numParts = def->numParts;
#ifdef PORT
        /* Sin CREATE_PARTS el objeto no tiene piezas (parts es NULL) y el original escribía en la memoria baja de la
           PS1 (la cámara). */
        if (obj->parts == NULL) {
            obj->numParts = 0;
        }
        for (i = 0; i < obj->numParts; i++) {
#else
        for (i = 0; i < def->numParts; i++) {
#endif
            obj->parts[i].zoneMask = def->parts[i].zoneMask;
            obj->parts[i].kind = def->parts[i].baseKind;
            obj->parts[i].baseKind = def->parts[i].baseKind;
            obj->parts[i].joint0 = def->parts[i].joint0;
            obj->parts[i].joint1 = def->parts[i].joint1;
            obj->parts[i].radius = def->parts[i].radius;
            obj->parts[i].baseRadius = def->parts[i].baseRadius;
            obj->parts[i].radiusSq = def->parts[i].radiusSq;
            obj->parts[i].damage = def->parts[i].damage;
            obj->parts[i].baseDamage = def->parts[i].baseDamage;
            copyVector(&obj->parts[i].offset, &def->parts[i].offset);
            obj->parts[i].render = inst;
            if (flags & RENDER_WIDE_PARTS) {
                obj->parts[i].radius *= 2;
                obj->parts[i].baseRadius *= 2;
                obj->parts[i].radiusSq *= 2;
            }
            obj->parts[i].ownRender = 0;
        }
#ifdef LEVEL2P
    } else if (def->id == 0xB94537A4 || def->id == 0x96FE167F) {
        for (i = 0; i < def->numParts; i++) {
            def->parts[i].render = inst;
        }
#endif
    }
    goto end;
    fail:
    ok = 0;
    end:
    return ok;
}

#undef COPY

/* InitRenderObject con el ObjDef de un tipo, 0 si no está cargado. */
s32 RenderObj_InitByType(RenderObj *mdl, s32 id, s32 flags, Obj *obj) {
    s32 defIdx = ObjDef_Find(id);

    if (defIdx >= 0) {
        return InitRenderObject(mdl, ObjDef_Get(defIdx), flags, obj);
    }
    mdl->buf = NULL;
    return 0;
}

INCLUDE_RODATA("asm/level/nonmatchings/objects", s_FreeRenderObject);

extern char s_FreeRenderObject[];

/* Libera el objeto de dibujo y los de sus piezas. */
#ifndef LEVEL2P
void FreeRenderObject(RenderObj *mdl, Obj *obj, s32 frames) {
    if (mdl != NULL) {
        s32 flags;
        s32 type;

        if (obj != NULL) {
            s32 i;

            for (i = 0; i < obj->numParts; i++) {
                FreeRenderObject((i + obj->parts)->ownRender, NULL, 2);
            }
        }
        flags = mdl->flags;
        if (flags & RENDER_OWNS_GEOM) {
            mdl->flags = (flags & ~RENDER_OWNS_GEOM);
            mdl->def->geomTaken = 0;
        }
        /* En las llamadas por las piezas `obj` es NULL y el original lee igualmente `obj->type` (en la PS1, memoria
           baja: no falla). */
#ifdef PORT
        /* En la PS1 la memoria baja nunca tiene el tipo de un enemigo: las piezas van por Mem_FreeLater. */
        type = (obj != NULL) ? obj->type : 0;
#else
        type = obj->type;
#endif
        if ((type == TYPE_SOLDIER) || (type == TYPE_DOG)) {
            EnemyMeshPool_Release(mdl->buf, frames);
            return;
        }
        if (mdl->buf != 0) {
            Mem_FreeLater(mdl->buf, frames, s_FreeRenderObject, s_ObjectsCpp, 0x56A);
        }
        mdl->buf = 0;
    }
}
#else
void FreeRenderObject(RenderObj *mdl, Obj *obj, s32 frames) {
    if (mdl != NULL) {
        s32 flags;
        s32 type;

        if (obj != NULL) {
            s32 i;

            for (i = 0; i < obj->numParts; i++) {
                FreeRenderObject((i + obj->parts)->ownRender, NULL, 2);
            }
        }
        flags = mdl->flags;
        if (flags & RENDER_OWNS_GEOM) {
            mdl->flags = (flags & ~RENDER_OWNS_GEOM);
            mdl->def->geomTaken = 0;
        }
#ifdef PORT
        /* En la PS1 la memoria baja nunca tiene el tipo de un enemigo: las piezas van por Mem_FreeLater. */
        type = (obj != NULL) ? obj->type : 0;
#else
        type = obj->type;
#endif
        if ((type != TYPE_SOLDIER) && (type != TYPE_DOG)) {
            if (mdl->buf != 0) {
                Mem_FreeLater(mdl->buf, frames, s_FreeRenderObject, s_ObjectsCpp, 0x56A);
            }
            mdl->buf = 0;
        }
    }
}
#endif

/* Valores iniciales de un objeto recién reservado: sin tipo ni manejadores, salud 100, escala 1, sin animación (el
   original pone `chan[i].anim` dos veces), luz ambiente gris y una sola luz blanca. */
#ifndef LEVEL2P
void Obj_InitDefaults(Obj *obj) {
#else
void Obj_InitDefaults(Obj *obj, s32 unused, s32 unused2) {
#endif
    s32 i;

    obj->type = TYPE_NONE;
    obj->flags = 0;
    obj->flags2 = 0;
    obj->rideFlags = 0;
    obj->updateStamp = 0;
#ifdef LEVEL2P
    obj->boundsStamp = -1;
#endif
    Handle_Set(&obj->hParent, 0);
    Handle_Set(&obj->hAttach, 0);
    obj->health = 0x640000;
    obj->offscreenFrames = 1;
    obj->offscreenLeft = 1;
    obj->damage = 0;
    obj->seen = 0;
    obj->onUpdate = 0;
    obj->onDraw = 0;
    obj->onDamage = 0;
    obj->onCollide = 0;
    obj->onTouch = 0;
    obj->onUnused = 0;
    obj->onDelete = 0;
    setVec3(&obj->pos, 0, 0, 0);
    setVec3(&obj->rot, 0, 0, 0);
    setVec3(&obj->scale, 0x10000, 0x10000, 0x10000);
    setVec3(&obj->vel, 0, 0, 0);
    obj->speed = 0;
    obj->maxSpeed = 0;
    obj->accel = 0;
    if (obj->render != NULL) {
        for (i = 0; i <= 0; i++) {
            obj->render->sel[i].anim = -1;
            obj->render->sel[i].frame = 0;
            obj->render->sel[i].shownAnim = -1;
            obj->render->sel[i].shownFrame = 0;
        }
        obj->render->blend = 0;
        obj->render->def = 0;
    }
    for (i = 0; i < 2; i++) {
        obj->chan[i].anim = 0;
        obj->chan[i].animIdx = -1;
        obj->chan[i].cutMask = 0;
        obj->chan[i].blendMask = 0;
        obj->chan[i].lockMask = 0;
        obj->chan[i].lockMask2 = 0;
        obj->chan[i].depth = 0;
        obj->chan[i].anim = 0;
        obj->chan[i].wait = 0;
        obj->chan[i].toFrame = -1;
    }
    obj->side = 1;
    obj->sidePrev = 1;
    obj->onGround = 1;
    setVec3(&obj->knock, 0, 0, 0);
    obj->move.y = 0;
    obj->numParts = 0;
    obj->boundLocal.vz = 0;
    obj->boundLocal.vy = 0;
    obj->boundLocal.vx = 0;
    obj->bound.vz = 0;
    obj->bound.vy = 0;
    obj->bound.vx = 0;
    obj->boundRadius = 0x64;
    obj->radius = 0;
    obj->height = 0;
    Obj_ClearVars(obj);
    obj->ambient[0] = 0x40;
    obj->ambient[1] = 0x40;
    obj->ambient[2] = 0x40;
    setVector(&obj->lights[0].color, 0x80, 0x80, 0x80);
    setVector(&obj->lights[0].dir, 0x1000, 0x1000, 0x1000);
    obj->velScale = 0x10000;
    setVector(&obj->lights[1].color, 0, 0, 0);
    setVector(&obj->lights[1].dir, 0, 0, 0);
    setVector(&obj->lights[2].color, 0, 0, 0);
    setVector(&obj->lights[2].dir, 0, 0, 0);
    obj->touchMuteFrames = 0;
    obj->invulnFrames = 0;
    obj->request = 0;
    obj->scriptFlags = 0;
    obj->state = 0;
    obj->poseStamp = 0;
    obj->boundJoint = -1;
    obj->wallRadius = 0x64;
    obj->shotWeapon = -1;
}

/* Reserva un objeto y, a continuación en el mismo bloque, su ctl (ctlSize bytes), su modelo, sus piezas, sus planos y
   sus disparadores; lo da de alta en g_ObjectTable. `model` es el id de su definición (-1: sin modelo; la definición de
   índice 0 tampoco vale). Soldados y perros salen de su reserva (en LEVEL2P, ninguno: NULL). */
Obj *Obj_Create(s32 createFlags, s32 ctlSize, s32 model, s32 renderFlags, s32 numParts, s32 numTriggers, s32 numPlanes,
                ObjDef *objDef) {
    Obj *obj;
    s32 size;
    s32 type;
    ObjDef *def;
    s32 special;

    def = objDef;
    if (model != -1 && def == 0) {
        s32 defIdx = ObjDef_Find(model);

        if (defIdx <= 0) {
            return NULL;
        }
        def = ObjDef_Get(defIdx);
    }
    special = createFlags & (CREATE_RENDER | 0x4);
    size = ctlSize + sizeof(Obj);
    if (special != 0) {
        size = ctlSize + (sizeof(Obj) + sizeof(RenderObj));
    }
    if ((createFlags & CREATE_PARTS) && model != -1) {
        numParts = def->numParts;
    }
    size += numParts * sizeof(ObjPart);
    size += numPlanes * sizeof(BoxPlane);
    size += numTriggers * (2 * sizeof(AnimTrigger));
    /* Sin modelo (-1) y sin objDef, def es NULL y esto lee la dirección 0xFC (memoria baja de la PS1; la cámara, los efectos,
       Ladder_Create…): un puerto tiene que mirarlo. */
#ifdef PORT
    type = (def != NULL) ? def->type : 0; /* en la PS1, lo que hubiera en 0xFC: nunca un soldado ni un perro */
#else
    type = def->type;
#endif
    if ((type == TYPE_SOLDIER) || (type == TYPE_DOG)) {
#ifndef LEVEL2P
        obj = EnemyObjPool_Alloc(size);
#else
        obj = NULL;
#endif
    } else {
        obj = calloc(size, 1);
    }
    if (obj != NULL) {
        s32 trigSize;
        s32 i;
        u8 *tail;

        Handle_Register(obj, obj);
        tail = (u8 *) (obj + 1);
        obj->cell = 0xFFFF;
        obj->triggerMask = 0;
        obj->prevCell = 0xFFFF;
        obj->prevTriggerMask = 0;
        if (ctlSize != 0) {
            obj->ctl = tail;
            tail = &tail[ctlSize];
        } else {
            obj->ctl = NULL;
        }
        if (createFlags & (CREATE_RENDER | 0x4)) {
            obj->render = (RenderObj *) tail;
            tail += sizeof(RenderObj);
        } else {
            obj->render = NULL;
        }
        if (numParts != 0) {
            obj->parts = (ObjPart *) tail;
            tail += numParts * sizeof(ObjPart);
        } else {
            obj->parts = NULL;
        }
        if (numPlanes != 0) {
            obj->planes = (BoxPlane *) tail;
            tail += numPlanes * sizeof(BoxPlane);
            obj->numPlanes = numPlanes;
        } else {
            obj->planes = NULL;
            obj->numPlanes = 0;
        }
        i = 0;
        trigSize = numTriggers * sizeof(AnimTrigger);
        for (; i < 2; i += 1) {
            if (numTriggers != 0) {
                obj->chan[i].trig = (AnimTrigger *) tail;
                tail += trigSize;
                obj->numTriggers = numTriggers;
            } else {
                obj->chan[i].trig = NULL;
                obj->numTriggers = 0;
            }
        }
#ifndef LEVEL2P
        Obj_InitDefaults(obj);
#else
        Obj_InitDefaults(obj, i, trigSize);
#endif
        if ((model == -1) || ((createFlags & (CREATE_RENDER | 0x4)) &&
                              (InitRenderObject(obj->render, def, renderFlags, obj) != 0))) {
            obj->ai = 0;
        } else {
            if (obj != NULL) {
                free(obj);
            }
            goto fail;
        }
    } else {
fail:
        obj = NULL;
    }
    return obj;
}

/* Enlaza el objeto justo detrás de la cámara en la lista (en LEVEL2P, de la segunda). */
#ifndef LEVEL2P
void ObjList_InsertAfterCamera(Obj *obj) {
    obj->next = g_pCameraObj->next;
    g_pCameraObj->next = obj;
}
#else
void ObjList_InsertAfterCamera(Obj *obj) {
    obj->next = g_pCameraObj2->next;
    g_pCameraObj2->next = obj;
}
#endif

/* Enlaza el objeto al final de la lista. */
void ObjList_Append(Obj *obj) {
    Obj *other = g_pObjectList;

    while ((other->next) != 0) {
        other = other->next;
    }
    obj->next = 0;
    other->next = obj;
}

/* Vacía. MainLoop la llama al acabar el fotograma y Level_Run durante la carga. */
void FrameEnd_Stub(void) {
}

/* Saca el objeto de la lista. */
void ObjList_Remove(Obj *obj)
{
    if (obj != NULL) {
        if (obj == g_pObjectList) {
            g_pObjectList = obj->next;
        } else {
            Obj *node;
            Obj *next;

            for (node = g_pObjectList; node != NULL; node = next) {
                next = node->next;
                if (next == obj) {
                    node->next = next->next;
                    return;
                }
            }
        }
    }
}

/* Borrado diferido: marca el objeto como moribundo (OBJ_DELETED), lo saca de la lista, marca su handle (Handle_DeleteMarked
   lo quitará de g_ObjectTable) y llama a onDelete, que es quien la libera (Mem_FreeLater; soldados y perros vuelven a
   su reserva con EnemyObjPool_Release). */
void Obj_Delete(Obj *obj) {
    if (obj != NULL && !(obj->flags & OBJ_DELETED)) {
        obj->flags |= OBJ_DELETED;
        /* La entidad queda muerta (no vuelve) si el objeto murió (OBJ_DEAD) y es de clase 2, 3 o 6 sin `respawns`; en
           todo caso, ya sin objeto. */
        if (obj->entity != NULL) {
            EntityDef *def = obj->entity->def;
            u32 dead = obj->flags >> 29;

            dead &= 1;
            switch (def->klass) {
            case ECLASS_PROP:
                dead = ENTITYDEF_RESPAWNS(def) ? 0 : dead & 1;
                break;
            case ECLASS_ENEMY:
                dead = ENTITYDEF_RESPAWNS(def) ? 0 : dead & 1;
                break;
            case ECLASS_PROP2:
                dead = ENTITYDEF_RESPAWNS(def) ? 0 : dead & 1;
                break;
            default:
                dead = 0;
                break;
            }
            if (dead) {
                obj->entity->flags |= ENT_DEAD;
            }
            obj->entity->flags &= ~ENT_SPAWNED;
        }
        Sound_DetachObj(obj);
        ObjList_Remove(obj);
        Handle_MarkForDelete(obj);
        if (obj->onDelete != NULL) {
            obj->onDelete(obj);
        }
    }
}

/* Una pasada por la lista de objetos (en LEVEL, antes Enemy_AlertStep): el padre antes que el hijo (hParent), arrastre
   del hijo; con onUpdate, onUpdate y luego pegado a la articulación de otro (hAttach) o, salvo OBJ_FROZEN, Obj_Move
   con disparadores (solo OBJ_PLAYER y OBJ_ACTOR) y onCollide, y la IA (Ai_Step); en todos, la matriz, el arma del
   jugador (Player_UseWeapon) y la caja envolvente. La cámara rehace su vista. */
void Obj_UpdateAll(Obj *obj) {
    Obj *stack[16];
    MATRIX m;
    SVECTOR sv;
    VECTOR out;
    s32 dx;
    Obj **sp = stack;

    g_ObjUpdateStamp++;
#ifndef LEVEL2P
    Enemy_AlertStep();
#endif
    WHILE(obj != NULL) {
        Obj *next;

        next = obj->next;
        if (obj->updateStamp != g_ObjUpdateStamp) {
            /* Si tiene un padre aún sin actualizar, primero el padre (el hijo se apila y se retoma después). */
            while (1) {
                Obj *p = inl_ObjFromHandle(obj->hParent);
                if (inl_ObjFromHandle(obj->hParent) == NULL || p->updateStamp == g_ObjUpdateStamp) {
                    break;
                }
                *sp++ = obj;
                obj = p;
            }
            obj->updateStamp = g_ObjUpdateStamp;
            Obj_ClearPartsTouched(obj);
            /* Lo que va montado en otro se mueve y gira con lo que se movió y giró el padre en el fotograma (o se
               suelta si ya no va montado). */
            if (inl_ObjFromHandle(obj->hParent) != NULL) {
                Obj *p2 = inl_ObjFromHandle(obj->hParent);
                s32 rideFlags = obj->rideFlags;

                if (!(rideFlags & RIDE_ON) || (p2->flags & OBJ_DELETED)) {
                    obj->rideFlags = 0;
                    Handle_Set(&obj->hParent, 0);
                } else if (!(rideFlags & RIDE_NO_MOVE)) {
                    s32 dy;
                    s32 dz;
                    Obj *parent = inl_ObjFromHandle(obj->hParent);

                    obj->move.x += parent->pos.x - parent->prevPos.x;
                    obj->move.y += parent->pos.y - parent->prevPos.y;
                    obj->move.z += parent->pos.z - parent->prevPos.z;
                    dx = parent->rot.x - parent->prevRot.x;
                    dy = parent->rot.y - parent->prevRot.y;
                    dz = parent->rot.z - parent->prevRot.z;
                    if (dx != 0 || dy != 0 || dz != 0) {
                        setVector(&sv, dx >> 16, dy >> 16, dz >> 16);
                        RotMatrix(&sv, &m);
                        m.t[2] = 0;
                        m.t[1] = 0;
                        m.t[0] = 0;
                        gte_SetRotMatrix(&m);
                        gte_SetTransMatrix(&m);
                        sv.vx = (obj->pos.x - parent->prevPos.x) >> 16;
                        sv.vy = (obj->pos.y - parent->prevPos.y) >> 16;
                        sv.vz = (obj->pos.z - parent->prevPos.z) >> 16;
                        gte_ldv0(&sv);
                        gte_rtv0();
                        gte_stlvnl(&out);
                        obj->rot.x += dx;
                        obj->rot.y += dy;
                        obj->rot.z += dz;
                        obj->move.x += (out.vx - sv.vx) << 16;
                        obj->move.y += (out.vy - sv.vy) << 16;
                        obj->move.z += (out.vz - sv.vz) << 16;
                    }
                    obj->rideFlags &= ~RIDE_JUST_ON;
                }
            }
            /* Su onUpdate; luego, pegado a la articulación de otro objeto, o se mueve con choques (y disparadores,
               si es jugador o actor); y su IA. */
            if (obj->onUpdate != NULL) {
                obj->onUpdate(obj);
                obj->state = 0;
                obj->request = 0;
                obj->scriptFlags = 0;
                if (inl_ObjFromHandle(obj->hAttach) != NULL) {
                    Obj *host = inl_ObjFromHandle(obj->hAttach);

                    if (Handle_IsStale(&obj->hAttach) != 0 || (host->flags & OBJ_DELETED)) {
                        Handle_Set(&obj->hAttach, 0);
                    } else {
                        Obj *par = inl_ObjFromHandle(obj->hAttach);

                        RenderObj_JointToWorld(inl_ObjFromHandle(obj->hAttach), par->render, obj->attachJoint,
                                               (SVECTOR *) &m, 0, 0);
                        obj->pos.x = ((SVECTOR *)&m)->vx << 16;
                        obj->pos.y = ((SVECTOR *)&m)->vy << 16;
                        obj->pos.z = ((SVECTOR *)&m)->vz << 16;
                    }
                }
                if (inl_ObjFromHandle(obj->hAttach) == NULL && !(obj->flags & OBJ_FROZEN)) {
                    s32 r = Obj_Move(obj);

                    if (obj->flags & (OBJ_PLAYER | OBJ_ACTOR)) {
                        Obj_CheckTriggers(obj);
                    }
                    if (r != 0 && obj->onCollide != NULL) {
                        obj->onCollide(obj, r);
                    }
                }
                if (!(obj->flags & OBJ_DELETED) && (obj->ai) != 0) {
                    Ai_Step(obj);
                }
            }
            /* Matriz, el arma del jugador y la caja envolvente. */
            if (!(obj->rideFlags & RIDE_KEEP)) {
                obj->rideFlags &= ~RIDE_ON;
            }
            Obj_UpdateMatrix(obj);
            if (obj->flags & OBJ_PLAYER) {
#ifdef LEVEL2P
                Player_UpdateBodyMatrix(obj);
#endif
                Player_UseWeapon(obj);
            }
#ifndef LEVEL2P
            Obj_UpdateBounds(obj);
#else
            Obj_TrackBounds(obj);
#endif
        }
        /* La cámara recalcula la vista cada vez que pasa, aunque ya estuviera actualizada. */
        if (obj->type == TYPE_CAMERA) {
            Camera_UpdateView(obj);
        }
        if (stack < sp) {
            obj = (Obj *) *--sp;
        } else {
            obj = next;
        }
    }
}

/* Pasada de choques entre objetos, por parejas con sus esferas de límites (onTouch) y luego pieza a pieza (onDamage). */
#ifndef LEVEL2P
void Obj_CollideAll(Obj *head) {
    s32 partA;
    s32 partB;
    s32 dist;
    Obj *other;
    Obj *otherNext;
    s32 rayLenSq;
    s32 stopTouch;
    s32 k;
    Obj *obj;
    Obj *next;

    for (obj = head;; obj = next) {
        if (obj != NULL) {
            SVECTOR dir;
            Obj *best;
            s32 bestDist;
            s32 bestPart;
            s32 n;
            s32 bestIdx;
            s32 *pDist;
            s32 flags2;

            next = obj->next;
            if (obj->flags & OBJ_DELETED) {
                continue;
            }
            flags2 = obj->flags2;
            if (flags2 & OBJ2_NO_TOUCH) {
                continue;
            }
            /* Un objeto normal se prueba con los que le siguen en la lista: esferas (onTouch) y piezas (onDamage), en
               los dos sentidos. */
            if (!(flags2 & OBJ2_BULLET)) {
                for (other = next; other != NULL; other = otherNext) {
                    otherNext = other->next;
                    if (other->flags & OBJ_DELETED) {
                        continue;
                    }
                    if (other->flags2 & (OBJ2_NO_TOUCH | OBJ2_BULLET)) {
                        continue;
                    }
                    if (!(obj->collideMask & other->flags)) {
                        continue;
                    }
                    if (Obj_BoundsTouch(obj, other) == 0) {
                        continue;
                    }
                    if (obj->onTouch != NULL) {
                        obj->onTouch(obj, other);
                    }
                    if (other->onTouch != NULL) {
                        other->onTouch(other, obj);
                    }
                    if (Obj_PartsTouch(obj, &partA, other, &partB) == 0) {
                        continue;
                    }
                    if (obj->onDamage != NULL) {
                        obj->onDamage(obj, partA, other, partB);
                    }
                    if (other->onDamage != NULL) {
                        other->onDamage(other, partB, obj, partA);
                    }
                    if (obj->flags & OBJ_DELETED) {
                        break;
                    }
                }
                continue;
            }
            /* Una bala traza su recorrido del fotograma (de prevPos a pos) contra todos los objetos. */
            bestDist = 999999999;
            bestPart = -1;
            n = 0;
            best = NULL;
            bestIdx = 0;
            pDist = NULL;
            if (flags2 & OBJ2_FIRST_HIT) {
                pDist = &dist;
            }
            dir.vx = (obj->pos.x - obj->prevPos.x) >> 16;
            dir.vy = (obj->pos.y - obj->prevPos.y) >> 16;
            dir.vz = (obj->pos.z - obj->prevPos.z) >> 16;
            gte_ldsv(&dir);
            gte_sqr0();
            {
                s32 x, y, z;
                gte_stmac(x, y, z);
                rayLenSq = x + y + z;
            }
            VectorNormalSS(&dir, &dir);
            if (dir.vx == 0 && dir.vy == 0 && dir.vz == 0) {
                setVector(&dir, obj->m.m[0][2], obj->m.m[1][2], obj->m.m[2][2]);
            }
            for (other = head; other != NULL; other = otherNext) {
                otherNext = other->next;
                if (other->flags & OBJ_DELETED) {
                    continue;
                }
                if (other->flags2 & (OBJ2_NO_TOUCH | OBJ2_BULLET)) {
                    continue;
                }
                if (!(obj->collideMask & other->flags)) {
                    continue;
                }
                if (other == obj) {
                    continue;
                }
                if (Obj_TraceFromPrev(obj, other, &dir, pDist) == 0) {
                    continue;
                }
                /* Sin OBJ2_FIRST_HIT toca a todos los que cruza; con ella se apuntan en g_pHitList con su distancia. */
                if (!(obj->flags2 & OBJ2_FIRST_HIT)) {
                    if (obj->onTouch != NULL) {
                        obj->onTouch(obj, other);
                    }
                    if (Obj_RayPartsFromPrev(obj, &dir, rayLenSq, other, &partB) == 0) {
                        continue;
                    }
                    if (obj->onDamage != NULL) {
                        obj->onDamage(obj, -1, other, partB);
                    }
                    if (other->onDamage != NULL) {
                        other->onDamage(other, partB, obj, -1);
                    }
                    if (obj->flags & OBJ_DELETED) {
                        break;
                    }
                } else if (n < 159) {
                    if ((other->numParts) != 0) {
                        if (Obj_RayPartsFromPrev(obj, &dir, rayLenSq, other, &partB) == 0) {
                            continue;
                        }
                        if (dist < bestDist) {
                            bestDist = dist;
                            bestPart = partB;
                            best = other;
                            bestIdx = n;
                        }
                        g_pHitList[n].obj = other;
                        g_pHitList[n].dist = dist;
                        g_pHitList[n].used = 0;
                        g_pHitList[n].part = partB;
                        n++;
                    } else {
                        if (dist < bestDist) {
                            bestDist = dist;
                            best = other;
                            bestPart = -1;
                            bestIdx = n;
                        }
                        g_pHitList[n].dist = dist;
                        g_pHitList[n].obj = other;
                        g_pHitList[n].used = 0;
                        g_pHitList[n].part = -1;
                        n++;
                    }
                }
            }
            /* Del más cercano al más lejano, hasta que un onTouch u onDamage diga que la bala se para. */
            if (best != NULL && (obj->flags2 & OBJ2_FIRST_HIT)) {
                s32 stopDamage = 0;
                s32 stopDamaged = 0;
                u16 part = 0;

                while (1) {
                    s32 nextDist;
                    Obj *nextBest;

                    g_pHitList[bestIdx].used = 1;
                    if (obj->onTouch != NULL) {
                        stopTouch = obj->onTouch(obj, best);
                    } else {
                        stopTouch = 0;
                    }
                    if ((best->numParts) != 0 && bestPart != -1) {
                        if (obj->onDamage != NULL) {
                            stopDamage = obj->onDamage(obj, -1, best, bestPart);
                        }
                        if (best->onDamage != NULL) {
                            stopDamaged = best->onDamage(best, bestPart, obj, -1);
                        }
                    } else {
                        stopDamaged = 0;
                        stopDamage = 0;
                    }
                    if (stopTouch != 0 || stopDamage != 0 || stopDamaged != 0) {
                        break;
                    }
                    nextDist = 999999999;
                    nextBest = NULL;
                    for (k = 0; k < n; k++) {
                        if (g_pHitList[k].used == 0 && g_pHitList[k].dist >= (s16)bestDist &&
                            g_pHitList[k].dist < nextDist && g_pHitList[k].obj != best) {
                            nextBest = g_pHitList[k].obj;
                            part = g_pHitList[k].part;
                            nextDist = g_pHitList[k].dist;
                            bestIdx = k;
                        }
                    }
                    best = nextBest;
                    if (nextBest == NULL) {
                        break;
                    }
                    bestDist = nextDist;
                    bestPart = (s16)part;
                }
            }
            /* Si chocó con el escenario, su onCollide ahora, tras los objetos. */
            if (!(obj->flags & OBJ_DELETED) && (obj->flags2 & OBJ2_HIT_PENDING)) {
                obj->onCollide(obj, 0);
            }
        } else {
            break;
        }
    }

}
#else
void Obj_CollideAll(Obj *head) {
    s32 partA;
    s32 partB;
    s32 dist;
    Obj *other;
    Obj *otherNext;
    s32 rayLenSq;
    Obj *obj = head;

    WHILE(obj != NULL) {
        s32 flags2;
        Obj *next;
        s32 *pDist;
        SVECTOR dir;

        next = obj->next;
        if (obj->flags & OBJ_DELETED) {
            goto next_o;
        }
        flags2 = obj->flags2;
        if (flags2 & OBJ2_NO_TOUCH) {
            goto next_o;
        }
        /* Un objeto normal se prueba con los que le siguen en la lista: esferas (onTouch) y piezas (onDamage), en los
           dos sentidos. */
        if (!(flags2 & OBJ2_BULLET)) {
            for (other = next; other != NULL; other = otherNext) {
                otherNext = other->next;
                if (other->flags & OBJ_DELETED) {
                    continue;
                }
                if (other->flags2 & (OBJ2_NO_TOUCH | OBJ2_BULLET)) {
                    continue;
                }
                if (!(obj->collideMask & other->flags)) {
                    continue;
                }
                if (Obj_BoundsTouch(obj, other) == 0) {
                    continue;
                }
                if (obj->onTouch != NULL) {
                    obj->onTouch(obj, other);
                }
                if (other->onTouch != NULL) {
                    other->onTouch(other, obj);
                }
                Obj_UpdateBounds(obj);
                Obj_UpdateBounds(other);
                if (Obj_PartsTouch(obj, &partA, other, &partB) == 0) {
                    continue;
                }
                if (obj->onDamage != NULL) {
                    obj->onDamage(obj, partA, other, partB);
                }
                if (other->onDamage != NULL) {
                    other->onDamage(other, partB, obj, partA);
                }
                if (obj->flags & OBJ_DELETED) {
                    break;
                }
            }
            goto next_o;
        }
        /* Una bala traza su recorrido del fotograma (de prevPos a pos) contra todos los objetos y toca a todos los que
           cruza. */
        pDist = NULL;
        if (flags2 & OBJ2_FIRST_HIT) {
            pDist = &dist;
        }
        dir.vx = (obj->pos.x - obj->prevPos.x) >> 16;
        dir.vy = (obj->pos.y - obj->prevPos.y) >> 16;
        dir.vz = (obj->pos.z - obj->prevPos.z) >> 16;
        gte_ldsv(&dir);
        gte_sqr0();
        {
            s32 x, y, z;
#ifdef PORT
            gte_stmac(x, y, z);
#else
            __asm__ volatile(GTE_INSNS("mfc2 %0, $25\n mfc2 %1, $26\n mfc2 %2, $27") : "=r"(x), "=r"(y), "=r"(z));
#endif
            rayLenSq = x + y + z;
        }
        VectorNormalSS(&dir, &dir);
        if (dir.vx == 0 && dir.vy == 0 && dir.vz == 0) {
            setVector(&dir, obj->m.m[0][2], obj->m.m[1][2], obj->m.m[2][2]);
        }
        for (other = head; other != NULL; other = otherNext) {
            otherNext = other->next;
            if (other->flags & OBJ_DELETED) {
                continue;
            }
            if (other->flags2 & (OBJ2_NO_TOUCH | OBJ2_BULLET)) {
                continue;
            }
            if (!(obj->collideMask & other->flags)) {
                continue;
            }
            if (other == obj) {
                continue;
            }
            if (Obj_TraceFromPrev(obj, other, &dir, pDist) == 0) {
                continue;
            }
            if (obj->onTouch != NULL) {
                obj->onTouch(obj, other);
            }
            Obj_UpdateBounds(obj);
            Obj_UpdateBounds(other);
            if (Obj_RayPartsFromPrev(obj, &dir, rayLenSq, other, &partB) == 0) {
                continue;
            }
            if (obj->onDamage != NULL) {
                obj->onDamage(obj, -1, other, partB);
            }
            if (other->onDamage != NULL) {
                other->onDamage(other, partB, obj, -1);
            }
            if (obj->flags & OBJ_DELETED) {
                break;
            }
        }
        /* Si chocó con el escenario, su onCollide ahora, tras los objetos. */
        if (!(obj->flags & OBJ_DELETED) && (obj->flags2 & OBJ2_HIT_PENDING)) {
            obj->onCollide(obj, 0);
        }
    next_o:
        obj = next;
    }
}
#endif

/* La pasada de dibujo: llama al onDraw de cada objeto de la lista con el contexto de dibujo y borra (avisando a su entidad) los de OBJ_DELETE_OFFSCREEN que agotaron sus fotogramas fuera de vista. */
void Obj_DrawAll(DrawCtx *ctx, Obj *obj) {
    void (*onDraw)(Obj *, DrawCtx *);
    s32 flags;
    Entity *ent;
    Obj *other;
    RenderObj *mdl;
    Obj *obj2;

    for (obj2 = obj; obj2 != NULL; obj2 = other) {
        onDraw = obj2->onDraw;
        other = obj2->next;
        if (onDraw != NULL) {
#ifdef PORT
            {
                s32 kind = PORT_DRAW_OBJ;

                if (onDraw == Scene_Draw) {
                    kind = PORT_DRAW_WORLD;
#ifndef LEVEL2P
                } else if (obj2->type == TYPE_PLAYER) {
#else
                } else if (obj2 == g_pViewPlayer) {
#endif
                    kind = PORT_DRAW_VIEW;
                }
                port_draw_tag(kind, obj2);
            }
#endif
            onDraw(obj2, ctx);
        }
        mdl = obj2->render;
        if (mdl != NULL) {
            flags = mdl->flags;
            if (!(flags & RENDER_NO_OT)) {
                mdl->flags = (flags & ~RENDER_OT_CLEARED);
            }
        }
        /* Los que se borran fuera de pantalla, vistos alguna vez y con la cuenta agotada: avisan a su entidad
           (mensaje 2) y se borran. */
        if ((obj2->flags & OBJ_DELETE_OFFSCREEN) && (obj2->offscreenLeft <= 0) && (obj2->seen != 0)) {
            ent = obj2->entity;
            if ((ent != NULL) && (ent->def->klass != 0)) {
                Msg_SendMessageDirectly(0, ent, MSG_OFFSCREEN);
            }
            Obj_Delete(obj2);
        }
    }
#ifdef PORT
    port_draw_tag(PORT_DRAW_NONE, NULL);
#endif
}

/* Copia posición y giro a prevPos y prevRot. */
void Obj_SavePrevPos(Obj *obj) {
    copyVec3(&obj->prevPos, &obj->pos);
    copyVec3(&obj->prevRot, &obj->rot);
}

/* Mueve el objeto un fotograma: giro (spin y el que trae la pose), velocidad con aceleración y gravedad (en LEVEL2P,
   el empujón del potenciador de fuerza), paso al mundo con `move`, choque con el escenario y suelo; devuelve las banderas
   de choque (COLL_*) que recibe onCollide. */
s32 Obj_Move(Obj *obj) {
    VECTOR mv;
    Vec3 old;
    SVECTOR dv;
    SVECTOR hitp;
    SVECTOR vel;
    MATRIX m;
    s32 res;
    s16 x, y, z;
    s32 tmp;
    RenderObj *mdl;
    s16 *rot;
    s32 ret;
    s32 was;
    s32 hit;
    s32 isPlayer, slides, traces;
    s32 f;
    s32 h;
    s32 d;

    /* Giro propio del fotograma y, si el modelo se anima, el que trae la pose (al jugador va a modelRot). */
    Obj_SavePrevPos(obj);
    old = obj->pos;
    obj->rot.x += obj->spin.x;
    was = obj->onGround;
    ret = 0;
    obj->rot.y += obj->spin.y;
    obj->rot.z += obj->spin.z;
    mdl = obj->render;
    if (mdl != NULL && mdl->sel[0].frame >= 0 && mdl->sel[0].anim >= 0) {
        if (mdl->skel != 0) {
            rot = mdl->poseAnims[mdl->sel[0].anim]->frames[mdl->sel[0].frame].rot;
        } else {
            rot = mdl->def->vertAnims[mdl->sel[0].anim].frames[mdl->sel[0].frame].rot;
        }
        if (obj->type == TYPE_PLAYER) {
            obj->modelRot.x += rot[0] << 16;
            obj->modelRot.y += rot[1] << 16;
            obj->modelRot.z += rot[2] << 16;
            obj->modelRot.x &= 0xFFFFFFF;
            obj->modelRot.y &= 0xFFFFFFF;
            obj->modelRot.z &= 0xFFFFFFF;
        } else {
            obj->rot.x += rot[0] << 16;
            obj->rot.y += rot[1] << 16;
            obj->rot.z += rot[2] << 16;
            obj->rot.x &= 0xFFF0000;
            obj->rot.y &= 0xFFF0000;
            obj->rot.z &= 0xFFF0000;
        }
    }
    /* Velocidad hacia delante con su aceleración, y gravedad si está en el aire. */
    if (obj->accel != 0) {
        s32 v = obj->speed + obj->accel;

        if (obj->maxSpeed < v) {
            v = obj->maxSpeed;
        }
        obj->speed = v;
    }
    obj->vel.z = obj->speed;
#ifndef LEVEL2P
    if (obj->onGround == 0 && (obj->flags & OBJ_GRAVITY)) {
        if ((obj->flags & OBJ_PLAYER) && (((PlayerCtl *) obj->ctl)->flags & PL_CHEAT_JUMP)) {
#else
    /* LEVEL2P: el potenciador de fuerza empuja al jugador que lo tiene en la dirección de g_PushDir. */
    if ((g_PushDir) != 0) {
        s32 hit = 0;
        if ((((PlayerCtl *) g_pPlayerObj->ctl)->powerFlags & POWER_BIT(POWER_FORCE)) &&
            (obj == g_pPlayerObj || (obj->flags2 & OBJ2_PLAYER1))) {
            hit = 1;
        }
        if ((((PlayerCtl *) g_pPlayerObj2->ctl)->powerFlags & POWER_BIT(POWER_FORCE)) &&
            (obj == g_pPlayerObj2 || (obj->flags2 & OBJ2_PLAYER2))) {
            hit = 1;
        }
        if (hit) {
            switch (g_PushDir) {
            case 2:
                obj->move.x += 0xA0000;
                break;
            case 3:
                obj->move.x -= 0xA0000;
                break;
            case 4:
                obj->move.z += 0xA0000;
                break;
            case 5:
                obj->move.z -= 0xA0000;
                break;
            case 0:
                break;
            }
        }
    }
    if (obj->onGround == 0 && (obj->flags & OBJ_GRAVITY)) {
        if ((obj->flags & OBJ_PLAYER) && (((PlayerCtl *) obj->ctl)->powerFlags & POWER_BIT(POWER_AIR))) {
#endif
            obj->vel.y += 0x2000;
            if (obj->vel.y > 0x4B000) {
                obj->vel.y = 0x4B000;
            }
        } else {
            obj->vel.y += 0x20000;
            if (obj->vel.y > 0x4B0000) {
                obj->vel.y = 0x4B0000;
            }
        }
    }
    /* Velocidad en el espacio del objeto (escalada por velScale), girada al mundo con el GTE y sumada a la posición
       junto con `move`. */
    if (obj->velScale == 0x10000) {
        x = obj->vel.x >> 12;
        y = obj->vel.y >> 12;
        z = obj->vel.z >> 12;
    } else {
        x = ((obj->vel.x >> 16) * obj->velScale) >> 12;
        y = ((obj->vel.y >> 16) * obj->velScale) >> 12;
        z = ((obj->vel.z >> 16) * obj->velScale) >> 12;
    }
    setVector(&vel, x, y, z);
    if (obj->flags & OBJ_PLAYER) {
        PlayerCtl *ctl = obj->ctl;
        VECTOR rv;

        setVector(&rv, 0, ctl->yaw, obj->rot.z);
        Matrix_FromPosRotScale(&obj->pos, (Vec3 *) &rv, &obj->scale, &m);
    } else {
        Obj_RotMatrix(obj, &m);
    }
    gte_SetRotMatrix(&m);
    gte_SetTransMatrix(&m);
    gte_ldv0(&vel);
    gte_rtv0();
    gte_stlvnl(&mv);
    obj->pos.x += (mv.vx << 12) + obj->move.x;
    obj->pos.y += (mv.vy << 12) + obj->move.y;
    obj->pos.z += (mv.vz << 12) + obj->move.z;
    mv.vx >>= 4;
    mv.vy >>= 4;
    mv.vz >>= 4;
    hit = 0;
    /* Choque con el escenario desde safePos: el jugador y los objetos sólidos se deslizan por las paredes; balas y lo
       que traza, un rayo. */
    if (!(obj->collideMask & g_pSceneObj->flags)) {
        goto out;
    }
    isPlayer = hit;
    slides = hit;
    traces = hit;
    dv.vx = (obj->pos.x >> 16) - (obj->safePos.x >> 16);
    dv.vy = (obj->pos.y >> 16) - (obj->safePos.y >> 16);
    dv.vz = (obj->pos.z >> 16) - (obj->safePos.z >> 16);
    f = obj->flags;
    res = 0;
    if (f & OBJ_COLLIDES) {
        if (f & OBJ_PLAYER) {
            isPlayer = 1;
        } else {
            f = obj->flags2;
            if (!(f & OBJ2_NO_WALLS)) {
                if (!(f & (OBJ2_BULLET | OBJ2_TRACE_WALLS))) {
                    slides = 1;
                } else {
                    traces = 1;
                }
            }
        }
    }
    /* Respuesta al choque: vuelta a safePos, velocidad horizontal a 0 y normal en hitNormal (lo que rebota sigue por el
       rayo). */
    if (isPlayer != 0) {
        hit = Obj_SlideOnWalls(obj, &dv, &obj->safePos, &res) > 0;
    } else if (slides != 0) {
        hit = Obj_SlideOnWalls(obj, &dv, &obj->safePos, &res) > 0;
    } else if (traces != 0) {
        hit = World_TraceLine(&obj->pos, (VECTOR *) &old, &dv, &hitp, &tmp, &obj->trace, 0) >= 0;
    }
    if (isPlayer != 0) {
        if (res == 1) {
            obj->pos = obj->safePos;
            obj->onGround = was;
        } else if (res == 2) {
            ret |= COLL_WALL;
            obj->state |= ST_HIT_WALL;
        }
        if (hit) {
            if (dv.vy > 0x800 && mv.vy < 0 && obj->vel.y > 0) {
                obj->vel.y = 0;
                obj->pos.y = obj->safePos.y;
            }
            obj->vel.x = 0;
            obj->vel.z = 0;
            obj->hitNormal = dv;
            ret |= COLL_WALL;
            obj->state |= ST_HIT_WALL;
        }
    } else {
        if (res == 2) {
            ret |= COLL_WALL;
            obj->state |= ST_HIT_WALL;
        }
        if (hit) {
            if (dv.vy > 0x800 && mv.vy < 0 && obj->vel.y > 0) {
                obj->vel.y = 0;
                obj->pos.y = obj->safePos.y;
            }
            ret |= COLL_WALL;
            obj->vel.x = 0;
            obj->vel.z = 0;
            obj->hitNormal = dv;
            obj->state |= ST_HIT_WALL;
            if (!(obj->flags & OBJ_BOUNCES)) {
                if (obj->flags2 & (OBJ2_BULLET | OBJ2_TRACE_WALLS)) {
                    setVec3(&obj->pos, hitp.vx << 16, hitp.vy << 16, hitp.vz << 16);
                } else if (res < 0) {
                    obj->pos = obj->safePos;
                    obj->onGround = was;
                }
            } else {
                obj->pos.x = old.x + (((dv.vx << 5) + 0x8000) & 0xFFFF0000);
                obj->pos.z = old.z + (((dv.vz << 5) + 0x8000) & 0xFFFF0000);
            }
        }
    }
    /* Suelo: sin suelo debajo, vuelve atrás (borde). En el suelo lo sigue si el suelo queda por encima (a cualquier
       altura) o hasta 0x20 por debajo; si queda más abajo, sale al aire, salvo con OBJ2_STOPS_AT_EDGE y más de 0x39, que
       se para. */
    if ((obj->rideFlags & RIDE_ON) || (obj->flags2 & OBJ2_NO_FLOOR)) {
        goto out;
    }
    if (obj->onGround == 0 && !(obj->flags & OBJ_COLLIDES)) {
        goto out;
    }
    h = g_MoveFloorY = Obj_FloorHeight(obj, &vel); /* desde aquí `vel` es la normal del suelo */
    if (h == -0x7FFF) {
        if (!(obj->flags & (OBJ_PLAYER | OBJ_CAMERA | OBJ_ACTOR)) || (obj->flags2 & OBJ2_LEAVES_FLOOR)) {
            goto out;
        }
        if (was != 0) {
            obj->pos = obj->safePos;
        } else {
            obj->pos = obj->safePos;
            obj->pos.y = obj->floorY;
        }
        obj->onGround = 1;
        obj->state |= ST_HIT_WALL | ST_EDGE;
        ret |= COLL_WALL;
        goto out;
    }
    d = (obj->pos.y >> 16) - h;
    obj->floorY = h << 16;
    if (obj->onGround != 0) {
        if (d >= -0x20 && d <= 0x100) {
            obj->pos.y = h << 16;
        } else if (d >= 0) {
            obj->pos.y = h << 16;
        } else if ((obj->flags2 & OBJ2_STOPS_AT_EDGE) && d < -0x39) {
            ret |= COLL_EDGE;
            obj->vel.z = 0;
            obj->vel.y = 0;
            obj->vel.x = 0;
            obj->speed = 0;
            obj->pos = obj->safePos;
            obj->onGround = was;
            obj->state |= ST_EDGE;
        } else {
            obj->onGround = 0;
            obj->state |= ST_LEFT_GROUND;
        }
        goto out;
    }
    /* En el aire: aterriza si cruza el suelo (lo que rebota invierte la velocidad vertical). */
    if (!(obj->flags & OBJ_GRAVITY)) {
        goto out;
    }
    if (d < 0) {
        s32 lim = 0x30;

        if (abs(d) > (mv.vy < lim ? mv.vy : lim) + 0x10) {
            goto out;
        }
    }
    f = obj->flags;
    if (f & OBJ_PLAYER) {
        if (mv.vy < 0) {
            goto out;
        }
        ret |= COLL_FLOOR;
        obj->pos.y = g_MoveFloorY << 16;
        obj->move.y = 0;
        obj->vel.y = 0;
        obj->onGround = 1;
        obj->state &= ~ST_LEFT_GROUND;
    } else if ((f & OBJ_BOUNCES) && abs(mv.vy) >= 8) {
        if (!hit) {
            obj->hitNormal = vel;
        }
        ret |= COLL_FLOOR;
        obj->onGround = 0;
        obj->pos.y = g_MoveFloorY << 16;
        obj->vel.y = -abs(obj->vel.y);
    } else {
        ret |= COLL_FLOOR;
        obj->pos.y = g_MoveFloorY << 16;
        obj->move.y = 0;
        obj->vel.y = 0;
        obj->onGround = 1;
        obj->state &= ~ST_LEFT_GROUND;
    }
    /* El desplazamiento forzado se consume y la posición queda como la última segura. */
out:
    obj->move.y = 0;
    obj->move.x = 0;
    obj->move.z = 0;
    obj->safePos = obj->pos;
    return ret;
}

/* Pone la posición del objeto. */
void Obj_SetPos(Obj *obj, s32 x, s32 y, s32 z) {
    setVec3(&obj->pos, x, y, z);
}

/* Pone en el GTE la matriz del objeto (la del jugador, si type == 1; en LEVEL2P, la del que mira) y dibuja su RenderObj
   (del otro jugador de LEVEL2P, su cuerpo) con el sesgo de profundidad `bias`; apunta si se dibujó algo (drawn) y, con
   OBJ_DELETE_OFFSCREEN, renueva la cuenta fuera de vista si se dibujó o la descuenta si no y ya se había visto. */
void Obj_DrawModel(Obj *obj, DrawCtx *ctx, s32 bias) {
    s32 drawn2;
    RenderObj *mdl;

#ifndef LEVEL2P
    if (obj->type == TYPE_PLAYER) {
#else
    if (obj == g_pViewPlayer) {
#endif
        Gte_SetPlayerMatrix(obj);
    } else {
        Gte_SetObjMatrix(obj);
    }
#ifndef LEVEL2P
    drawn2 = RenderObj_Draw(obj->render, ctx->ot, ctx->bufIdx, bias);
#else
    if ((obj != g_pViewPlayer) && (obj->flags & OBJ_PLAYER)) {
        mdl = &((PlayerCtl *) obj->ctl)->body;
    } else {
        mdl = obj->render;
    }
    drawn2 = RenderObj_Draw(mdl, ctx->ot, ctx->bufIdx, bias);
#endif
    obj->drawn = drawn2;
    /* Visto este fotograma, la cuenta fuera de pantalla vuelve a empezar; si no, avanza. */
    if (obj->flags & OBJ_DELETE_OFFSCREEN) {
        if (drawn2 != 0) {
            obj->seen = 1;
            obj->offscreenLeft = obj->offscreenFrames;
            return;
        }
        if (obj->seen != 0) {
            Obj_TickOffscreen(obj);
        }
    }
}

/* Carga en el GTE la matriz del accesorio por la de vista. */
void Attachment_SetGteMatrix(Attachment *att) {
    MATRIX m;
    VECTOR v;
    MATRIX *d = &g_DrawCtx.cam.m;

    memcpy(&m, &att->mtx, sizeof(MATRIX));
    ApplyMatrixLV(d, m.t, &v);
    MulMatrix2(d, &m);
    m.t[0] = v.vx + d->t[0];
    m.t[1] = v.vy + d->t[1];
    m.t[2] = v.vz + d->t[2];
    gte_SetRotMatrix(&m);
    gte_SetTransMatrix(&m);
}

/* Dibuja el modelo de un accesorio con su matriz o con posición, giro y escala. */
s32 Attachment_Draw(Attachment *att, DrawCtx *ctx) {
    s32 drawn = att->flags & ATT_SHOWN;

    if (drawn != 0) {
        RenderObj *mdl;

        if (att->joint != 0) {
            Attachment_SetGteMatrix(att);
            mdl = &att->render;
        } else {
            Gte_SetPosRotScale(&att->pos, &att->rot, &att->scale);
            mdl = &att->render;
        }
        drawn = RenderObj_Draw(mdl, ctx->ot, ctx->bufIdx, 0x80);
    }
    return drawn;
}

#ifndef LEVEL2P
/* Dibuja los accesorios de una lista (número y entradas de 0x144 bytes). */
void Attachments_Draw(AttachList *list, DrawCtx *ctx) {
    Attachment *att = list->part;
    s32 count = list->n;
    s32 i;

    for (i = 0; i < count; i++, att++) {
        Attachment_Draw(att, ctx);
    }
}
#endif

/* Pasa la luz ambiente, las direcciones y los colores de las luces del objeto a una función vacía. */
void Obj_ApplyLights(Obj *obj) {
    ObjLights_Stub(obj, obj->ambient, &obj->lights[0].dir, &obj->lights[0].color, 0, 0);
}

/* Crea el objeto de una entidad con la creadora de su tipo y arranca su animación inicial. */
Obj *SpawnEntityByType(s32 type, Entity *ent) {
    Obj *obj = SpawnBuiltin(type, ent);

    if (obj != NULL) {
        RenderObj *mdl = obj->render;

        if (mdl != NULL) {
            if (mdl->def != NULL) {
                s16 anim;

                Obj_UpdateMatrix(obj);
                anim = obj->render->def->firstAnim;
                if (anim >= 0) {
                    Obj_SetAnim(obj, anim, 1, 0);
                    Obj_UpdateAnim(obj);
                }
            }
        }
    }
    return obj;
}

/* Primer objeto vivo de ese tipo y con ese número de instancia (Obj.instance). */
Obj *Obj_FindByType(s32 type, s8 id) {
    Obj *obj;

    for (obj = g_pObjectList; obj != NULL; obj = obj->next) {
        if (obj->type == type && (obj->instance) == id && !(obj->flags & (OBJ_DELETED | OBJ_DEAD))) {
            return obj;
        }
    }
    return NULL;
}

#ifndef LEVEL2P
/* Reserva a cero el bloque de IA (AiBlock, 0x124 bytes) y lo devuelve en v0: la llaman las tres creadoras con IA. */
AiBlock *AiBlock_Alloc(void) {
    AiBlock *ai = calloc(sizeof(AiBlock), 1);

    if (ai != NULL) {
        ai->modes = 0;
    }
    return ai;
}
#endif

/* Distancia aproximada en XZ entre dos puntos: el mayor más medio menor (|dx| + |dz| - min/2). */
s32 Vec_ApproxDistXZ(Vec3 *vec, Vec3 *vec2) {
    s32 dx = vec2->x;
    s32 t = vec->x;
    s32 dz = vec2->z;

    dx -= t;
    t = vec->z;
    if (dx < 0) {
        dx = -dx;
    }
    dz -= t;
    t = dz < dx;
    if (dz < 0) {
        dz = -dz;
        t = dz < dx;
    }
    /* `vec` hace de el menor de los dos, como en el original: con una variable propia cambia el reparto. */
    vec = (Vec3 *) dz;
    if (t == 0) {
        vec = (Vec3 *) dx;
    }
    return dx + dz - ((s32) vec >> 1);
}

#ifdef LEVEL2P
/* Distancia aproximada en XZ entre dos objetos, como Vec_ApproxDistXZ. */
s32 Obj_ApproxDistXZ(Obj *obj, Obj *other) {
    s32 dx = other->pos.x;
    s32 t = obj->pos.x;
    s32 dz = other->pos.z;

    dx -= t;
    t = obj->pos.z;
    if (dx < 0) {
        dx = -dx;
    }
    dz -= t;
    t = dz < dx;
    if (dz < 0) {
        dz = -dz;
        t = dz < dx;
    }
    obj = (Obj *) dz;
    if (t == 0) {
        obj = (Obj *) dx;
    }
    return dx + dz - ((s32) obj >> 1);
}
#endif

/* SpawnByType y, si el objeto tiene modelo, lo deja en la animación inicial de su definición. */
Obj *Entity_SpawnPosed(ObjDef *def, Entity *ent) {
    Obj *obj = SpawnByType(ent, def);

    if (obj != NULL) {
        RenderObj *mdl = obj->render;

        if (mdl != NULL) {
            if (mdl->def != NULL) {
                s16 anim;

                Obj_UpdateMatrix(obj);
                anim = obj->render->def->firstAnim;
                if (anim >= 0) {
                    Obj_SetAnim(obj, anim, 1, 0);
                    Obj_UpdateAnim(obj);
                }
            }
        }
    }
    return obj;
}

/* Aviso, según el tipo del objeto, de que el guion le ha cambiado el destino. */
#ifndef LEVEL2P
void Obj_OnGoalSet(Obj *obj, Entity *goal) {
    s32 type = obj->type;

    switch (type) {                              /* irregular */
    case TYPE_V2:
        V2_StartDive(obj);
        return;
    case TYPE_SOLDIER:
        Enemy_OnGoalSet(obj);
        return;
    }
}
#endif

#ifdef LEVEL2P
/* Dirección en que empuja el potenciador 14 (g_PushDir): pone `dir` y devuelve la que había. */
s32 SetPushDir(s32 dir) {
    s32 oldDir = g_PushDir;

    g_PushDir = dir;
    return oldDir;
}
#endif

#ifdef LEVEL2P
ASM_PAD(1);
#endif

/* El handle apunta al objeto *pObj; un handle caducado equivale a NULL. */
s32 Handle_IsObject(s32 *h, Obj **pObj) {
    Obj *obj;
    s32 handle;

    if (Handle_IsStale(h) != 0) {
        return *pObj == 0;
    }
    handle = *h;
    obj = NULL;
    if (handle != 0) {
        obj = g_ObjectTable[handle & 0xFFFF];
    }
    return *pObj == obj;
}

/* Guarda en *h el handle del objeto `obj` (su primera palabra) o lo borra si `obj` es NULL. */
Obj *Handle_Set(s32 *h, Obj *obj) {
    if (obj != 0) {
        *h = obj->handle;
    } else {
        Handle_Clear(h);
    }
    return obj;
}

/* Compone un handle: índice de g_ObjectTable en la mitad baja y generación en la alta. */
s32 Handle_Make(Obj *unused, s32 idx, s32 gen) {
    s32 handle = gen << 0x10;
    s32 lo = idx & 0xFFFF;

    handle |= lo;
    return handle;
}

/* Mitad baja del handle: índice en g_ObjectTable. */
s32 Handle_Index(u16 *h) {
    return *h;
}

/* Handle nulo. */
void Handle_Clear(s32 *h) {
    *h = 0;
}

/* Handle nulo o de otra generación. La última prueba, la marca 0xDEDEDEDE en el handle del objeto, no se cumple nunca:
   nada la escribe (ni en src/ ni en asm/). */
s32 Handle_IsStale(s32 *h) {
    s32 i;

    if (*h == 0) {
        return 1;
    }
    i = Handle_Index((u16 *) h);
    if (g_ObjectGen[i] != ((u16 *) h)[1]) {
        return 1;
    }
    return g_ObjectTable[i]->handle == 0xDEDEDEDE;
}

/* Da de alta el objeto en g_ObjectTable (primer hueco libre si ya hay 0x100) y le escribe su handle en la primera palabra. */
void Handle_Register(Obj *out, Obj *obj) {
    /* Mientras la tabla crece, al final; llena, en el primer hueco (sin hueco, el handle se queda el que tenía). La
       generación hace únicos los handles de una misma ranura. */
    if (g_ObjectTableCount < 0x100) {
        s32 r;
        s32 n;

        g_ObjectTable[g_ObjectTableCount] = obj;
        g_ObjectGen[g_ObjectTableCount] = ++g_ObjectGenCounter;
        r = Handle_Make(out, g_ObjectTableCount, g_ObjectGenCounter);
        n = g_ObjectTableCount;
        obj->handle = r;
        g_ObjectDeleteFlags[n] = 0;
        g_ObjectTableCount = n + 1;
    } else {
        s32 i;

        for (i = 0; i < 0x100; i++) {
            if (g_ObjectTable[i] == NULL) {
                g_ObjectTable[i] = obj;
                g_ObjectGen[i] = ++g_ObjectGenCounter;
                obj->handle = Handle_Make(out, i, g_ObjectGenCounter);
                g_ObjectDeleteFlags[i] = 0;
                break;
            }
        }
    }
    out->handle = obj->handle;
}

/* Marca el hueco del handle para el barrido de Handle_DeleteMarked. */
void Handle_MarkForDelete(void *h) {
    g_ObjectDeleteFlags[Handle_Index(h)] = 1;
}

/* Barre los objetos marcados: los quita de g_ObjectTable y borra las referencias globales que los apuntan (no los libera:
   eso lo hace su onDelete); luego recorta la tabla por el final. */
void Handle_DeleteMarked() {
    Obj *q;
    s32 j;
    u32 i = 0;

    WHILE(i < g_ObjectTableCount) {
        if (g_ObjectDeleteFlags[i] != 0 && (q = g_ObjectTable[i]) != NULL) {
            Obj *p = q;

            g_ObjectTable[i] = NULL;
            g_ObjectGen[i] = 0;
            g_ObjectDeleteFlags[i] = 0;
            /* La llave de más deja la nota que cc1plus pone por sentencia: sin ella loop.c saca 4 `lui` del bucle y no 6 (research X3). */
            if (p == g_pObjRef0) {
                { g_pObjRef0 = 0; }
            }
            if (p == g_pObjRef1) {
                { g_pObjRef1 = 0; }
            }
            if (p == g_pObjRef2) {
                { g_pObjRef2 = 0; }
            }
            if (p == g_pObjRef3) {
                { g_pObjRef3 = 0; }
            }
#ifndef LEVEL2P
            if (p == g_pCameraObj) {
                { g_pCameraObj = 0; }
            }
            if (p == g_pObjRef4) {
                { g_pObjRef4 = 0; }
#else
            if (p == g_pCameraObj) {
                { g_pCameraObj = 0; }
            }
            if (p == g_pCameraObj2) {
                { g_pCameraObj2 = 0; }
#endif
            }
            if (p == g_pObjRef5) {
                { g_pObjRef5 = 0; }
            }
            if (p == g_pDogObj) {
                { g_pDogObj = 0; }
            }
            if (p == g_pSceneObj) {
                { g_pSceneObj = 0; }
            }
            if (p == g_pObjectList) {
                { g_pObjectList = 0; }
            }
            if (p == g_pDynLightObj) {
                { g_pDynLightObj = 0; }
            }
#ifndef LEVEL2P
            if (p == g_pPlayerObj) {
                { g_pPlayerObj = 0; }
            }
            if (p == g_pObjRef6) {
                { g_pObjRef6 = 0; }
#else
            if (p == g_pPlayerObj) {
                { g_pPlayerObj = 0; }
            }
            if (p == g_pPlayerObj2) {
                { g_pPlayerObj2 = 0; }
#endif
            }
            for (j = 0; j < 4; j++) {
                if (p == g_pObjRefs[j]) {
                    g_pObjRefs[j] = NULL;
                }
            }
        }
        i++;
    }
    /* El original no guarda el contador cuando encuentra la entrada ocupada. */
    while (g_ObjectTableCount != 0) {
        if (g_ObjectTable[g_ObjectTableCount - 1] != NULL) {
            break;
        }
        g_ObjectTableCount--;
    }
}

ASM_PAD(1);
