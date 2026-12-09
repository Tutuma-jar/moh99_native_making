/* Compartimentos del nivel: recorte, dibujo y carga (tsp.cpp en el original). */
#include "game.h"

extern s32 g_VisDisabled;
extern s32 g_TspUnused0;
extern s32 g_TspUnused1;
extern s32 g_TspUnused2;

/* Vértice de la caja que queda más adentro según la normal de un plano. */
#define PICK_CORNER(out, n) \
    { \
        s32 x = (n).x; \
        s32 y = (n).y; \
        s32 z = (n).z; \
        if (x < 0) { \
            (out).vx = cv->min.vx; \
        } else { \
            (out).vx = cv->max.vx; \
        } \
        if (y < 0) { \
            (out).vy = cv->min.vy; \
        } else { \
            (out).vy = cv->max.vy; \
        } \
        if (z < 0) { \
            (out).vz = cv->min.vz; \
        } else { \
            (out).vz = cv->max.vz; \
        } \
    }

#ifdef PORT
/* Margen de vista (extras.rs): los bordes izquierdo y de arriba, en CullView.pad (Compartment_CullTree). */
#define CULL_MIN(cv, i) ((cv)->pad[i])
#else
#define CULL_MIN(cv, i) 0
#endif

/* Si la caja del nodo toca el volumen de visión. */
static __inline__ s32 inl_NodeInView(CullView *cv, TspNode *node) {
    SVECTOR v;
    s16 sxy[2];
    s32 flag;
    s32 mac;
    s32 r;

    r = 0;
    *(SVec3 *) &cv->min = node->min;
    *(SVec3 *) &cv->max = node->max;
    /* Para cada plano del volumen, la esquina de la caja que más adentro queda (según el signo de su normal),
       proyectada: delante de la cámara, antes del plano lejano y dentro de los cuatro bordes de la pantalla. Cada
       prueba proyecta la siguiente esquina mientras se mira la anterior. */
    PICK_CORNER(v, cv->normal[0]);
    gte_ldv0(&v);
    gte_rtps();
    PICK_CORNER(v, cv->normal[5]);
    gte_stflg(&flag);
    if (!(flag & GTE_FLAG_SZ)) {
        gte_ldv0(&v);
        gte_rtps();
        PICK_CORNER(v, cv->normal[2]);
        gte_stflg(&flag);
        gte_mfc2_nop(mac, 27);
        if (!(cv->farDist < mac << 16) && !(flag & GTE_FLAG_IR3)) {
            gte_ldv0(&v);
            gte_rtps();
            PICK_CORNER(v, cv->normal[1]);
            gte_stsxy(sxy);
            if (cv->maxX >= sxy[0]) {
                gte_ldv0(&v);
                gte_rtps();
                PICK_CORNER(v, cv->normal[4]);
                gte_stsxy(sxy);
                if (sxy[0] >= CULL_MIN(cv, 0)) {
                    gte_ldv0(&v);
                    gte_rtps();
                    PICK_CORNER(v, cv->normal[3]);
                    gte_stsxy(sxy);
                    if (cv->maxY >= sxy[1]) {
                        gte_ldv0(&v);
                        gte_rtps();
                        gte_stsxy(sxy);
                        if (sxy[1] >= CULL_MIN(cv, 1)) {
                            r = 1;
                        }
                    }
                }
            }
        }
    }
    return r;
}

/* Prueba un nodo: si se ve, apunta la hoja en la lista; 1 si hay que bajar a sus hijos. */
static __inline__ s32 inl_CullNode(CullView *cv, TspNode *node, s32 *count) {
    TspNode *nd = node;
    TspNode **list = g_VisNodes;
    s32 down;
    s32 vis;

    vis = inl_NodeInView(cv, nd);
    down = 0;
    if (vis != 0) {
        if (nd->numFaces > 0) {
            list[(*count)++] = nd;
        } else {
            down = 1;
        }
    } else {
        down = 0;
    }
    return down;
}

/* Como inl_CullNode, para los nodos que tienen los bits de las máscaras de visibilidad. */
static __inline__ s32 inl_CullNodeMask(CullView *cv, TspNode *node, s32 m0, s32 m1, s32 *count) {
    TspNode *nd = node;
    TspNode **list = g_VisNodes;
    s32 down;

    if (!(nd->mask0 & m0) || !(nd->mask1 & m1) || !inl_NodeInView(cv, nd)) {
        down = 0;
    } else {
        down = 0;
        if (nd->numFaces > 0) {
            list[(*count)++] = nd;
        } else {
            down = 1;
        }
    }
    return down;
}

/* Prepara el volumen de visión. */
static __inline__ void inl_InitCullView(CullView *cv, View *view, s32 h, s32 w) {
    cv->normal[0] = view->planes[0].normal;
    cv->normal[1] = view->planes[1].normal;
    cv->normal[2] = view->planes[2].normal;
    cv->normal[3] = view->planes[3].normal;
    cv->normal[4] = view->planes[4].normal;
    cv->normal[5] = view->planes[5].normal;
    cv->maxY = h;
    cv->maxX = w;
    cv->farDist = view->farDist;
}

/* Apila los hijos del nodo. */
#define PUSH_CHILDREN() \
    if (nd->child[0] != NULL) { \
        stack[++depth] = (TspNode *) nd->child[0]; \
    } \
    if (nd->child[2] != NULL) { \
        stack[++depth] = (TspNode *) nd->child[2]; \
    } \
    if (nd->child[1] != NULL) { \
        stack[++depth] = (TspNode *) nd->child[1]; \
    }

/* Recorre el árbol del compartimento y apunta en g_VisNodes las hojas cuya caja toca el volumen de visión. */
void Compartment_CullTree(TspNode *root) {
    TspNode *stack[32];
    CullView cv;
    s32 vis;
    s32 count;
    TspNode *nd;
    s32 depth;
    View *view = ((CameraCtl *) g_pCameraObj->ctl)->view;

    inl_InitCullView(&cv, view, g_DrawCtx.viewH, g_DrawCtx.viewW);
#ifdef PORT
    /* Más lejos que la consola, solo para lo que se dibuja (port/crates/moh/src/extras.rs). */
    cv.farDist = port_world_far(cv.farDist);
    /* Y, con el margen de vista, más allá de los bordes de la pantalla. */
    cv.pad[0] = -port_view_margin(0);
    cv.pad[1] = -port_view_margin(1);
    cv.maxX += port_view_margin(0);
    cv.maxY += port_view_margin(1);
#endif
    MATCH_NOP(); /* macro vacía del original (BC2): barrera para sched1, que si no adelanta la carga de la cámara */
    vis = g_VisDisabled;
    count = 0;
    stack[0] = root;
    /* Recorrido en profundidad con pila propia: los hijos del nodo que toca la vista se apilan; las hojas se
       apuntan. Sin la visibilidad desactivada, además se descartan los nodos que no están en las máscaras de
       visibilidad del compartimento. */
    if (vis != 0) {
        s32 *pc = &count;

        gte_SetGeomScreen(0x190);
        depth = 0;
        WHILE(depth >= 0) {
            nd = stack[depth--];
            if (inl_CullNode(&cv, nd, pc)) {
                PUSH_CHILDREN();
            }
        }
        gte_SetGeomScreen(g_DrawCtx.projDist);
    } else {
        s32 *pc = &count;
        s32 visMask0 = g_VisMask0;
        s32 m1 = *(s32 *) g_VisMask1;

        gte_SetGeomScreen(0x190);
        depth = 0;
        WHILE(depth >= 0) {
            nd = stack[depth--];
            if (inl_CullNodeMask(&cv, nd, visMask0, m1, pc)) {
                PUSH_CHILDREN();
            }
        }
        gte_SetGeomScreen(g_DrawCtx.projDist);
    }
    /* La función no devuelve nada. */
    g_TspUnused2 = 0;
    g_NumVisNodes = count;
}

/* Dibuja el compartimento de la plaza `slot`: apunta sus nodos visibles y manda sus polígonos (o, con g_TspDebugDraw, su
   alambre). */
u8 *Compartment_Draw(RenderObj *mdl, s32 ot, s32 bufIdx, s32 slot) {
    u8 *primLim;
    s32 oldSp;
    void *primEnd;
    u8 *prims = Prim_Begin(bufIdx, &primLim);

    g_TspUnused0 = 0;
    g_TspUnused1 = 0;
    g_NumVisNodes = 0;
    g_TspUnused2 = 0;
    primLim -= 0x28;
    oldSp = SetSp(SCRATCHPAD(0x3FC));
    Compartment_CullTree(mdl->def->tspNodes);
    SetSp(oldSp);
    if (g_TspDebugDraw != 0) {
        primEnd = Compartment_DrawWire(prims, primLim, mdl, ot, slot);
    } else {
        primEnd = Compartment_DrawPolys(prims, primLim, mdl, ot);
    }
    Prim_End(primEnd);
    return g_PrimNext;
}

/* Rellena el POLY_FT4 de una marca (textura y CLUT). */
void Decal_InitPrim(POLY_FT4 *prim, s32 x, s32 y, s32 w, u16 h, u16 clutX, u16 clutY) {
    u16 u;
    u16 v;

    setPolyFT4(prim);
    setRGB0(prim, 0x50, 0x50, 0x50);
    u = x;
    prim->u0 = (u & 0x3F) << 2;
    v = y;
    prim->v0 = v;
    prim->u1 = ((u + w) & 0x3F) << 2;
    prim->v1 = v;
    prim->u2 = (u & 0x3F) << 2;
    prim->v2 = v + h;
    prim->u3 = ((u + w) & 0x3F) << 2;
    prim->v3 = v + h;
    prim->tpage = GetTPage(0, 0, x & 0xFFC0, y & 0xFF00);
    prim->clut = GetClut(clutX, clutY);
}

/* Profundidad del triángulo proyectado: (3 × la mayor + la menor) / 16 de sus tres Z. */
static __inline__ s32 inl_TriDepth(void) {
    s32 a, b, c;
    s32 mn;
    s32 mx;

    gte_getsz3(a, b, c);
    if (a < b) {
        mn = inl_Min(a, c);
        mx = inl_Max(b, c);
    } else {
        mn = inl_Min(b, c);
        mx = inl_Max(a, c);
    }
    return (mx * 3 + mn) >> 4;
}

/* Si se ve el triángulo que acaba de proyectar el GTE: de cara, ni muy cerca ni muy lejos y dentro del área visible. */
static __inline__ s32 inl_TriVisible(Scratch374 *sc) {
    s32 flag;
    s32 r;

    gte_getflg(flag);
    gte_nclip();
    if (flag >= 0 || !(flag & sc->mask)) {
        gte_getmac0(r);
        if (r > 0) {
            gte_stsxy3_at(sc, 0x2C, 0x30, 0x34);
            flag = inl_TriDepth(); /* desde aquí `flag` es la profundidad, no el FLAG */
            if (flag >= 16 || inl_TriNear()) {
                if ((u32) flag >> 2 < 0x200) {
                    if (inl_TriOnScreen(sc, flag)) {
                        return 1;
                    }
                }
            }
        }
    }
    return 0;
}

/* Proyecta y dibuja las marcas de impacto visibles. */
void Decals_Draw(void) {
    s32 i;
    Scratch374 *sc = (Scratch374 *) SCRATCHPAD(0x374);
    s32 bufIdx = g_DrawCtx.bufIdx;

    sc->mask = 0x7FF98000;
    sc->ot = g_DrawCtx.ot;
    setWH(sc, g_DrawCtx.viewW, g_DrawCtx.viewH);
    i = 0;
    WHILE(i < DECAL_COUNT) {
        s32 decals;
        Decal *d;
        s32 flags;

        decals = (s32) DECALS;
        d = (Decal *) (i * sizeof(Decal) + decals);
        flags = d->flags;
        /* Los tres primeros vértices a la GTE mientras se rehace, si hace falta, la primitiva de este búfer. */
        if (flags & DECAL_USED) {
            POLY_FT4 *prim;
            Decal *e = d;

            gte_ldv3(e->corner, &e->corner[1], &e->corner[2]);
            gte_rtpt();
            prim = &e->prim[bufIdx];
            if (bufIdx == 0) {
                if (flags & DECAL_DIRTY0) {
                    Decal_InitPrim(prim, e->texX, e->texY, e->texW,
                                  e->texH, e->clutX, e->clutY);
                    e->flags &= ~DECAL_DIRTY0;
                }
            } else if (flags & DECAL_DIRTY1) {
                Decal_InitPrim(prim, e->texX, e->texY, e->texW,
                              e->texH, e->clutX, e->clutY);
                e->flags &= ~DECAL_DIRTY1;
            }
            /* De cara y en pantalla: el cuarto vértice y la profundidad algo adelantada, para que la marca quede
               sobre su pared (si se pasa de cero, va a 35 en vez de a 0). */
            if (inl_TriVisible(sc)) {
                s32 x0;
                s32 x1;
                s32 x2;

                gte_ldv0(&e->corner[3]);
                gte_rtps();
                x0 = sc->xy.w[0];
                x1 = sc->xy.w[1];
                x2 = sc->xy.w[2];
                PRIM_XY(prim, 0) = x0;
                PRIM_XY(prim, 1) = x1;
                PRIM_XY(prim, 2) = x2;
                sc->depth -= 0x23;
                if (sc->depth < 0) {
                    sc->depth = 0x23;
                }
                gte_stsxy(&prim->x3);
                addPrim(&sc->ot[sc->depth >> 2], prim);
            }
        }
        i++;
    }
}

INCLUDE_RODATA("asm/level/nonmatchings/tsp", s_DwiLogoTim);
INCLUDE_RODATA("asm/level/nonmatchings/tsp", s_AbspInitializationFailed);

extern char s_AbspInitializationFailed[];

/* Rellena un ObjDef con la geometría de un archivo TSP ya cargado (un compartimento del escenario); 0 si falla el ABSP. */
s32 ObjDef_InitFromTSP(ObjDef *def, s32 slot) {
    s32 maxOff;
    s32 ok;
    TspHeader *tsp;
    void *faces;
    void *fa;
    TspNode *nodes;
    TspNode *tspNodes;

    tsp = def->tsp;
    /* Un compartimento no tiene malla ni animaciones propias: todo a cero (verts y normals se escriben dos veces). */
    def->vertFile = 0;
    def->animFile = 0;
    def->vertAnims = NULL;
    def->normals = NULL;
    def->colors = 0;
    def->verts = NULL;
    def->trisFirst = 0;
    def->trisColored = 0;
    def->tris = 0;
    def->unused28 = 0;
    def->unused24 = 0;
    def->unused20 = 0;
    def->numVerts = 0U;
    def->verts = NULL;
    def->numNormals = 0U;
    def->normals = NULL;
    def->tspColors = NULL;
    ok = 0;
    if (tsp == NULL) {
        return ok;
    }
    /* Las tablas del archivo, de desplazamiento a puntero; las texturas animadas, registradas para este
       compartimento. */
    def->tspNodes = OFF_PTR(tsp, tsp->nodesOff);
    faces = OFF_PTR(tsp, tsp->facesOff);
    def->numVerts = tsp->numVerts;
    def->verts = OFF_PTR(tsp, tsp->vertsOff);
    def->numNormals = tsp->numNormals;
    def->normals = OFF_PTR(tsp, tsp->normalsOff);
    def->tspColors = OFF_PTR(tsp, tsp->colorsOff);
    TexAnim_Register(OFF_PTR(tsp, tsp->texAnimsOff), tsp->numTexAnims, slot);
    fa = OFF_PTR(tsp, tsp->zoneOff);
    maxOff = 0;
    tspNodes = def->tspNodes;
    nodes = tspNodes;
    /* Los nodos van seguidos y se recorren hasta pasar el mayor desplazamiento de hijo visto: en un nodo interior
       los tres hijos pasan a punteros (negativo, ninguno); en una hoja, el primero apunta a sus caras y la hoja es
       más corta. */
    while (maxOff >= (u8 *) tspNodes - (u8 *) nodes) {
        if (tspNodes->numFaces == 0) {
            s32 childR;
            s32 childL;
            s32 childC = (s32) tspNodes->child[0];

            if (maxOff < childC) {
                maxOff = childC;
            }
            childR = (s32) tspNodes->child[1];
            if (maxOff < childR) {
                maxOff = childR;
            }
            childL = (s32) tspNodes->child[2];
            if (maxOff < childL) {
                maxOff = childL;
            }
            if (childC >= 0) {
                tspNodes->child[0] = OFF_PTR(nodes, childC);
            } else {
                tspNodes->child[0] = 0;
            }
            if ((s32) tspNodes->child[2] >= 0) {
                tspNodes->child[2] = OFF_PTR(nodes, tspNodes->child[2]);
            } else {
                tspNodes->child[2] = 0;
            }
            if ((s32) tspNodes->child[1] >= 0) {
                tspNodes->child[1] = OFF_PTR(nodes, tspNodes->child[1]);
            } else {
                tspNodes->child[1] = 0;
            }
            tspNodes++;
        } else {
            tspNodes->child[0] = (faces + (s32) tspNodes->child[0]);
            tspNodes = OFF_PTR(tspNodes, 0x1C); /* una hoja no lleva child[1] ni child[2] */
        }
    }
    /* Por último, las zonas del compartimento. */
    ok = 1;
    if (Zone_Register(fa, slot) != 0) {
        return ok;
    }
    printf(s_AbspInitializationFailed);
    ok = 0;
    return ok;
}

INCLUDE_RODATA("asm/level/nonmatchings/tsp", s_StartingCompartmentStream);

extern char s_StartingCompartmentStream[];

/* Abre el TSP de un compartimento como flujo 0 del CD, sin leer nada todavía: las lecturas del flujo 0 las lanza
 * CdStream_OnRead tras una de la música (CdStream_Refill deja la reanudación pendiente). */
void StartCompartmentStream(char *name, s32 i) {
    g_CompartmentDefs[i].tsp = CdStream_Open(name, 0, 10000, g_CompartmentBufs[i]);
    g_LoadingCompartment = i;
    printf(s_StartingCompartmentStream, name, g_FrameCount);
#ifdef PORT
    /* Puerto nativo: en la consola cada tramo del compartimento se leía tras una lectura de la música (unos 4 s entre
     * una y otra), y uno entero tardaba de 8 a 10 s: si el jugador iba más deprisa, llegaba a donde aún no había
     * escenario. Aquí el CD lee al instante, así que se lee entero ya; MainLoop lo monta en el fotograma siguiente. */
    {
        u8 loc[8];

        while (g_CdStreams[0].active) {
            DsIntToPos(g_CdStreams[0].loc, loc);
            CdStream_Read(loc, 0x32, 0);
        }
    }
#endif
}

INCLUDE_RODATA("asm/level/nonmatchings/tsp", s_FinishedLoadingCompartment);

extern char s_FinishedLoadingCompartment[];
extern char s_TspDataIsBogus;

/* TSP leído: ObjDef_InitFromTSP e InitRenderObject del compartimento. */
void FinishCompartmentLoad(s32 slot) {
    ObjDef *def;

    printf(s_FinishedLoadingCompartment, g_SlotCompartment[slot], g_FrameCount);
    def = slot + g_CompartmentDefs;
    if (ObjDef_InitFromTSP(def, slot) == 0) {
        printf(&s_TspDataIsBogus);
    }
    InitRenderObject(slot + g_CompartmentRender, def, RENDER_NO_OT | RENDER_SHARE_NORMALS | RENDER_SHARE_VERTS, 0);
    g_LoadingCompartment = -1;
}

/* Carga entera (sin flujo) un compartimento inicial y monta su ObjDef y su RenderObj. */
void Compartment_LoadNow(char *name, s32 i) {
    s32 size;
    ObjDef *e;
    TspHeader *r = Cd_LoadFileRetry(name, &size, g_CompartmentBufs[i]);

    {
        ObjDef *compartmentDefs = g_CompartmentDefs;
        e = compartmentDefs + i;
    }
    e->tsp = r;
    if (ObjDef_InitFromTSP(e, i) == 0) {
        printf(&s_TspDataIsBogus);
    }
    InitRenderObject(&g_CompartmentRender[i], e, RENDER_NO_OT | RENDER_SHARE_NORMALS | RENDER_SHARE_VERTS, 0);
}

INCLUDE_RODATA("asm/level/nonmatchings/tsp", s_TspDataIsBogus);
INCLUDE_RODATA("asm/level/nonmatchings/tsp", s_DeleteTSPFile);
INCLUDE_RODATA("asm/level/nonmatchings/tsp", s_TspCpp);

extern char s_DeleteTSPFile[];
extern char s_TspCpp[];

/* Suelta el bloque propio (RenderObj.buf, las copias de InitRenderObject) del compartimento `slot`; el TSP sigue en su
 * búfer, g_CompartmentBufs[slot]. */
void DeleteTSPFile(s32 slot) {
    RenderObj *compartmentRender = g_CompartmentRender;
    RenderObj *p = &compartmentRender[slot];

    if (p->buf != 0) {
        Mem_FreeLater(p->buf, 0, s_DeleteTSPFile, s_TspCpp, 0xE3B);
    }
    p->buf = 0;
}

/* 1 si el punto cae en la planta (x, z) de la caja del nodo, por encima de su suelo (max.y), y el techo de la caja (min.y)
   no queda por debajo del mejor suelo hallado (*bestY). */
s32 VisNode_Contains(TspNode *node, s32 x, s32 y, s32 z, s32 *bestY) {
    s32 inside = 0;

    if ((node != NULL) && (node->max.y >= y) && (x >= node->min.x) && (node->max.x >= x) && (z >= node->min.z) &&
        (node->max.z >= z)) {
        inside = *bestY >= node->min.y;
    }
    return inside;
}

/* Baja por el árbol buscando, entre las hojas cuya caja contiene el punto, la de fondo (max.y) más alto: cada vez
   que una mejora la anterior, su mask0 se suma a *outFlags; devuelve el mask1 de la última (el `mask1` que recibe si ninguna). */
s32 VisNode_Find(TspNode *node, s32 x, s32 y, s32 z, s32 *bestY, s32 mask1, s32 *outFlags) {
    if (VisNode_Contains(node, x, y, z, bestY) != 0) {
        if (node->numFaces > 0) {
            s32 maxY = node->max.y;

            if (maxY < *bestY) {
                *bestY = maxY;
                mask1 = node->mask1;
                *outFlags |= node->mask0;
            }
        } else {
            mask1 = VisNode_Find((TspNode *) node->child[1], x, y, z, bestY, mask1, outFlags);
            mask1 = VisNode_Find((TspNode *) node->child[0], x, y, z, bestY, mask1, outFlags);
            mask1 = VisNode_Find((TspNode *) node->child[2], x, y, z, bestY, mask1, outFlags);
        }
    }
    return mask1;
}

/* VisNode_Find desde la raíz para un punto: devuelve lo que devuelve VisNode_Find, que Compartment_VisAtCamera deja
   pasar y Scene_VisAtCamera usa. */
s32 VisTree_FindAt(TspNode *node, s16 *pos, void *outFlags) {
    s32 best = 0x8001;

    return VisNode_Find(node, pos[0], pos[1], pos[2], &best, 0, outFlags);
}

/* Banderas de visibilidad del compartimento en la posición del ojo: suma a *outFlags los mask0 de VisNode_Find y
   devuelve, vía VisTree_FindAt, el mask1 de la hoja del ojo (0 si ninguna). */
s32 Compartment_VisAtCamera(RenderObj *mdl, s32 outFlags) {
    Vec3 b;
    s16 s[3];
    Vec3 eye = ((CameraCtl *) g_pCameraObj->ctl)->view->eye;

    b = eye;
    s[0] = b.x >> 16;
    s[1] = b.y >> 16;
    s[2] = b.z >> 16;
    return VisTree_FindAt(mdl->def->tspNodes, s, (void *) outFlags);
}

/* Une las banderas de visibilidad de todos los compartimentos cargados: devuelve la unión de los mask1 de las hojas
   del ojo y suma sus mask0 a *outFlags. Scene_Draw deja la primera en g_VisMask0 y pasa g_VisMask1 como outFlags, que
   en el C nadie vuelve a poner a cero. */
s32 Scene_VisAtCamera(s32 outFlags) {
    s32 r = 0;

    if (g_NumCompartments != 0) {
        s32 i;

        for (i = 0; i < g_NumCompartments - 1; i++) {
            if (i != g_LoadingCompartment) {
                r |= Compartment_VisAtCamera(&g_CompartmentRender[i], outFlags);
            }
        }
        if (i != g_LoadingCompartment) {
            r |= Compartment_VisAtCamera(&g_CompartmentRender[i], outFlags);
        }
    }
    return r;
}
