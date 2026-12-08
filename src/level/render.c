/* Dibujo de los modelos. */
#include "game.h"

s32 Ot_Splice(s32, s32, s32);
s32 Ot_Splice2P(s32, s32, s32);
#ifdef LEVEL2P
#define Ot_Splice Ot_Splice2P /* en el SLUS cada overlay tiene su copia */
#endif
s32 RenderObj_DrawSkinned(RenderObj *mdl, s32 ot, s32 bufIdx, s32 bias);
extern RenderObj *g_pDepthRender;
extern u8 g_SkinSaved[];

/* Objeto dueño de la pieza, o NULL. */
static inline Obj *inl_RenderOwner(RenderObj *mdl) {
    s32 hOwner = mdl->hOwner;

    if (hOwner == 0) {
        return NULL;
    }
    return g_ObjectTable[hOwner & 0xFFFF];
}

/* RenderObj del dueño de la pieza. */
static inline RenderObj *inl_OwnerRender(RenderObj *mdl) {
    RenderObj *owner = mdl->owner;

    if (owner != NULL) {
        return owner;
    }
    return inl_RenderOwner(mdl)->render;
}

/* Mayor de los tres tamaños de la caja del modelo (ObjDef.extent, un exponente), menos 2, >= 0. */
#define CALC_SIZE(d, r)                                                               \
    {                                                                                 \
        s16 t = (d)->extent.vz;                                                                \
        s16 c = (d)->extent.vx;                                                                \
        s16 a;                                                                        \
                                                                                      \
        if ((d)->extent.vy >= (d)->extent.vz) {                                                         \
            t = (d)->extent.vy;                                                                \
        }                                                                             \
        a = t;                                                                        \
        if (c >= a) {                                                                 \
            a = c;                                                                    \
        }                                                                             \
        r = a;                                                                        \
        r -= 2;                                                                       \
        if (r < 0) {                                                                  \
            r = 0;                                                                    \
        }                                                                             \
    }

/* Profundidad con la que el RenderObj entra en la tabla de ordenación (y su desplazamiento, en `*out`): la de
   pantalla de su origen menos 1 << (tamaño + 9). Devuelve el tamaño. Con skip, 0 en los dos. */
s32 RenderObj_CalcDepth(RenderObj *mdl, s32 *out, s32 skip) {
    SVECTOR v = {0, 0, 0, 0};
    s32 r;

    if (skip == 0) {
        s32 z;

        /* El origen del modelo en pantalla: con dueño, con la matriz que ya hay en el GTE (dueño con esqueleto: la
           que dejó quien llama) o con la del objeto dueño; sin él, con la actual. El tamaño, del modelo que se dibuja o del de
           su dueño sin esqueleto. */
        if (inl_RenderOwner(mdl) != NULL) {
            RenderObj *m = inl_OwnerRender(mdl);

            if (m->skel != 0) {
                {
                    ObjDef *def = mdl->def;

                    g_pDepthRender = m;
                    CALC_SIZE(def, r);
                }
                gte_ldv0(&v);
                gte_rtps();
                gte_stsz(&z);
            } else {
                CALC_SIZE(m->def, r);
                inl_PushMatrix();
                Gte_SetObjMatrix(inl_RenderOwner(mdl));
                gte_ldv0(&v);
                gte_rtps();
                gte_stsz(&z);
                inl_PopMatrix();
            }
        } else {
            CALC_SIZE(mdl->def, r);
            gte_ldv0(&v);
            gte_rtps();
            gte_stsz(&z);
        }
        *out = z - (1 << (r + 9));
        if (*out < 0) {
            *out = 0;
        }
    } else {
        *out = 0;
        r = 0;
    }
    return r;
}

/* El modelo del que cuelga un accesorio: su dueño o, si no lo tiene puesto, el del objeto que lo lleva. */
static inline RenderObj *inl_RootModel(RenderObj *mdl) {
    if (mdl->owner) {
        return mdl->owner;
    }
    return inl_ObjFromHandle(mdl->hOwner)->render;
}

/* Carga en el GTE los tres vértices de un triángulo (10 bits por índice). */
static inline void inl_LoadTri(SVECTOR *verts, u32 idx) {
    gte_ldv3(&verts[idx & 0x3FF], &verts[(idx >> 10) & 0x3FF], &verts[(idx >> 20) & 0x3FF]);
}

/* Copia tres palabras sueltas. */
static inline void inl_Copy3(u32 *d0, u32 *d1, u32 *d2, u32 *s0, u32 *s1, u32 *s2) {
    u32 a = *s0;
    u32 b = *s1;
    u32 c = *s2;

    *d0 = a;
    *d1 = b;
    *d2 = c;
}

/* Enlaza un POLY_GT3 en la tabla de ordenación. */
static inline void inl_AddTri(u32 *ot, PolyGT3W *prim) {
    u32 len = 0x09000000;

    prim->tag = *ot | len;
    *ot = (u32) prim & 0xFFFFFF;
}

/* Valores de partida del área de trabajo del scratchpad. */
static inline void inl_InitScratch(MeshScratch *sc, AnimColor *tab, s32 anim) {
    sc->colorTable = tab;
    sc->noVertColors = 0;
    sc->zBias = 0;
    sc->rgbMask = 0xFFFFFF;
    sc->animColors = anim;
}

/* Profundidad de una pieza en la tabla de ordenación propia de su objeto. */
static inline void inl_OwnOtZ(MeshScratch *sc, s32 z, s32 bias, s32 shift) {
    sc->z = z - bias;
    if (sc->z < 0) {
        sc->z = 0;
    } else {
        sc->z >>= shift;
    }
}

/* Color de un vértice: si es un índice de la tabla de colores animados de la escena, el de la tabla. */
#define ANIM_COLOR(c) \
    k = (c) & mask; \
    if (k < 40) { \
        (c) = ((c) & 0xFF000000) | (sc->colorTable[k].color & mask); \
    }

/* Dibuja una lista de triángulos (POLY_GT3) de un RenderObj rígido: proyecta, descarta caras traseras y recortadas, sustituye los colores animados de la escena y aplica la niebla. */
s32 RenderObj_DrawTris(RenderObj *mdl, s32 otBase, s32 bufIdx, s32 first, s32 *outZ, s32 skip) {
    s32 rgbc;
    PolyGT3W *end;
    s32 zoff;
    PolyGT3W *buf;
    PolyGT3W *prim;
    MeshTris *list;
    MeshTri *tri;
    Obj *ref;
    s32 code;
    s32 shift;
    s32 n;
    s32 otz;
    u32 k;
    s32 mac;
    s32 size;
    MeshScratch *sc = (MeshScratch *) SCRATCHPAD(0x190);
    SVECTOR *verts = mdl->verts;
    s32 fogDist = g_pScene->fogDist;
    u32 *cols = mdl->colors;
    s32 count = 0;

    /* Código de la primitiva (POLY_GT3 con textura, semitransparente o no), cargado en el GTE para que la niebla lo
       conserve. */
    if (mdl->semiTrans != 0) {
        code = 0x36;
        rgbc = 0x36000000;
    } else {
        code = 0x34;
        rgbc = 0x34000000;
    }
    gte_ldrgb(&rgbc);
    inl_InitScratch(sc, g_pScene->animColorTab, g_pScene->animColors != 0);
    buf = Prim_Begin(bufIdx, &end);
    end--;
    /* Profundidad del origen (`zoff`, que se resta a cada triángulo) y desplazamiento a la tabla: tamaño + 1, o 4. */
    size = RenderObj_CalcDepth(mdl, &zoff, skip);
    if (skip == 0) {
        shift = size + 1;
    } else {
        shift = 4;
    }
    sc->unused18 = 0xFFFF;
    sc->otBase = (u32 *) otBase;
    /* Con `first`, la lista `trisFirst` (sin colores animados de la escena); si no, `tris`. */
    if (first != 0) {
        list = (MeshTris *) mdl->trisFirst;
        n = list->num;
        tri = list->tri;
    } else {
        list = (MeshTris *) mdl->tris;
        n = list->num;
        tri = list->tri;
    }
    prim = buf;
    inl_LoadTri(verts, tri->verts);
    ref = inl_ObjFromHandle(mdl->hOwner);
    WHILE(n > 0) {
        if (prim >= end) {
            break;
        }
        /* Bucle en cadena: mientras el GTE proyecta un triángulo se copian sus UV y se carga el siguiente. */
        gte_rtpt();
        inl_Copy3(&prim->uv0, &prim->uv1, (u32 *) &prim->uv2, &tri->uv0, &tri->uv1, &tri->uv2);
        gte_stflg(sc);
        gte_nclip();
        inl_LoadTri(verts, tri[1].verts);
        if (!(sc->flag & GTE_FLAG_ANY)) {
            gte_getmac0(mac);
            /* De cara a la cámara: profundidad media; la de una pieza de un modelo con esqueleto, con el sesgo de
               este. */
            if (mac > 0) {
                gte_avsz3();
                gte_getotz(otz);
                if (ref != NULL) {
                    RenderObj *o = inl_RootModel(mdl);

                    if (o->skel != 0) {
                        inl_OwnOtZ(sc, otz * 4, o->zMin, o->zShift);
                    } else {
                        sc->z = (u32) (otz * 4 - zoff + sc->zBias) >> shift;
                    }
                } else {
                    sc->z = (u32) (otz * 4 - zoff + sc->zBias) >> shift;
                }
                if (sc->z >= 0) {
                    u32 idx;
                    u32 c0;
                    u32 c1;
                    u32 c2;

                    if (sc->z >= 0x200) {
                        sc->z = 0x1FD;
                    }
                    gte_stsxy3_gt3(prim);
                    idx = tri->verts;
                    c0 = cols[idx & 0x3FF];
                    c1 = cols[(idx >> 10) & 0x3FF];
                    c2 = cols[(idx >> 20) & 0x3FF];
                    sc->col0 = c0;
                    sc->col1 = c1;
                    sc->col2 = c2;
                    if (first == 0 && sc->animColors != 0) {
                        u32 mask = sc->rgbMask;

                        ANIM_COLOR(sc->col0);
                        ANIM_COLOR(sc->col1);
                        ANIM_COLOR(sc->col2);
                    }
                    /* Una pieza (con dueño) se adelanta 15 en la tabla para quedar delante del dueño. */
                    if (ref != NULL) {
                        sc->z -= 0xF;
                        if (sc->z <= 0) {
                            sc->z = 1;
                        }
                    }
                    /* Con niebla, el GTE mezcla los tres colores con el del fondo según la profundidad. */
                    if (fogDist != 0) {
                        gte_ldrgb3c(&sc->col0, &sc->col1, &sc->col2);
                        gte_dpct();
                        inl_AddTri(&sc->otBase[sc->z], prim);
                        count++;
                        gte_strgb3_gt3(prim);
                        prim->code = code;
                        prim++;
                    } else {
                        inl_Copy3((u32 *) &prim->r0, &prim->c1, &prim->c2, &sc->col0, &sc->col1, &sc->col2);
                        prim->code = code;
                        inl_AddTri(&sc->otBase[sc->z], prim);
                        count++;
                        prim++;
                    }
                }
            }
        }
#ifdef PORT
        else if (port_near_clip()) {
            /* Puerto nativo: lo que el GTE no supo proyectar (un vértice detrás de la cámara o demasiado cerca), que
               la consola descartaba (el modelo se abría al pegarse a él), recortado en 3D
               (port/crates/moh/src/game/comp.rs). En la misma entrada que tendría, nunca en la 0 ni la 1 (el arma);
               no cuenta en `count`, que decide qué objetos se ven. */
            u32 idx = tri->verts;
            u32 c[3];
            s32 z;

            gte_avsz3();
            gte_getotz(otz);
            z = (u32) (otz * 4 - zoff + sc->zBias) >> shift;
            if (ref != NULL && inl_RootModel(mdl)->skel != 0) {
                RenderObj *o = inl_RootModel(mdl);

                z = otz * 4 - o->zMin;
                z = z < 0 ? 0 : z >> o->zShift;
            }
            if (z < 0 || z >= 0x200) {
                z = 0x1FD;
            }
            if (ref != NULL) {
                z -= 0xF;
            }
            if (z < 2) {
                z = 2;
            }
            c[0] = cols[idx & 0x3FF];
            c[1] = cols[(idx >> 10) & 0x3FF];
            c[2] = cols[(idx >> 20) & 0x3FF];
            if (first == 0 && sc->animColors != 0) {
                u32 mask = sc->rgbMask;

                ANIM_COLOR(c[0]);
                ANIM_COLOR(c[1]);
                ANIM_COLOR(c[2]);
            }
            c[0] = (c[0] & 0xFFFFFF) | ((u32) code << 24);
            prim = port_near_model_tri(prim, end, verts, tri, c, &sc->otBase[z]);
            inl_LoadTri(verts, tri[1].verts);
        }
#endif
        n--;
        tri++;
    }
    if (outZ != NULL) {
        *outZ = zoff;
    }
    Prim_End(prim);
    return count > 0;
}

/* Acumula en minz y maxz la profundidad de un vértice proyectado (-1, recortado). */
#define MIN_MAX_Z(p) \
    if ((p)->vz != -1) { \
        if ((p)->vz < minz) { \
            minz = (p)->vz; \
        } \
        if (maxz < (p)->vz) { \
            maxz = (p)->vz; \
        } \
    }

/* Guarda en el vértice su proyección: x e y de pantalla y la profundidad, o -1 si queda recortado; done, lo que
 * sigue en los dos casos. */
#define STORE_VERT(p, done) \
    gte_getflg(fl); \
    if ((fl & (GTE_FLAG_ERROR | GTE_FLAG_DIV)) != GTE_FLAG_ERROR) { \
        gte_stsxy(p); \
        gte_stsz(&(p)->vz); \
        done; \
    } else { \
        (p)->vz = -1; \
        done; \
    }

/* Dibuja la malla con esqueleto de un RenderObj: transforma los vértices con la pose (RenderObj_SkinVerts) y emite sus polígonos. */
s32 RenderObj_DrawSkinMesh(RenderObj *mdl, s32 ot, s32 unused, s32 direct) {
    PolyGT3W *lim;
    SkinMesh *mesh;
    s32 npoly;
    Bone *bones;
    PoseFrame *pose;
    SkinVertSet *hdr;
    PolyGT3W *prim;
    PolyGT3W *end;
    SVECTOR **lists;
    s32 count;
    s32 zmin;
    s32 sh;
    u8 code;
    SVECTOR *v;
    SVECTOR *p;
    s16 minz;
    s16 maxz;
    s32 fl;
    s32 i;
    s32 *zrange;
    SkinPoly *poly;
    Obj *owner;

    if (mdl->pose == NULL) {
        return 0;
    }
    bones = mdl->bones;
    mesh = mdl->skinMesh;
    pose = mdl->skel->anims[0]->frames;
    hdr = mdl->skinVerts;
    /* Sitio en el búfer de primitivas para un GT3 por polígono, y detrás las listas de vértices ya girados por
       hueso. */
    prim = Prim_Begin(g_DrawCtx.bufIdx, &lim);
    count = 0;
    zmin = 1;
    npoly = mesh->numPolys;
    lim--;
    end = prim + npoly;
    if (lim < end) {
        return 0;
    }
    code = 0x34;
    if (mdl->semiTrans != 0) {
        code = 0x36;
    }
    lists = (SVECTOR **) end;
    if ((u32) lim < (u32) &lists[hdr->numGroups * 4]) {
        return 0;
    }
    /* Vértices de cada hueso con la pose, y todos a pantalla con el GTE (minz/maxz: el tramo de profundidad). */
    inl_PushMatrix();
    RenderObj_SkinVerts(mdl, bones, pose, lists);
    zrange = (s32 *) SKIN_ZRANGE; /* antes de los mínimo y máximo, el número de vértices (ZRange) */
    inl_PopMatrix();
    v = lists[0];
    gte_ldv0(v);
    gte_rtps();
    minz = 0x7FFF;
    maxz = -0x8000;
    STORE_VERT(v, p = v);
    v = p + 1;
    gte_ldv0(v);
    gte_rtps();
    i = 1;
    WHILE(i < *zrange - 1) {
        MIN_MAX_Z(p);
        STORE_VERT(v, p = v);
        v = p + 1;
        gte_ldv0(v);
        gte_rtps();
        i++;
    }
    MIN_MAX_Z(p);
    STORE_VERT(v, );
    MIN_MAX_Z(v);
    /* Profundidad: dibujado directo, z/16 en la tabla de la escena; si no, en su propia tabla, desde minz y desplazada
       (maxz - minz) >> 9 bits: ese cociente va como número de bits, no como divisor, así que nunca pasa de 0x1FF pero
       un tramo de 1024 en adelante usa en general menos casillas (1024: 256; 4096: 16). */
    sh = 4;
    if (direct == 0) {
        zmin = 2;
        sh = (maxz - minz) >> 9;
    }
    /* Cada polígono delante de la cámara y de cara: GT3 con textura y sus colores de vértice, mezclados con la niebla
       si la hay; el arma que lleva otro (con dueño) un poco más cerca. */
    poly = mesh->polys;
    owner = inl_ObjFromHandle(mdl->hOwner);
    i = 0;
    while (1) {
        SVECTOR *v0, *v1, *v2;
        s32 z;
        s32 mac;
        s32 fog;
        s32 d;
        u32 k0, k1, k2;

        if (i >= npoly) {
            break;
        }
        v0 = &lists[poly->v[1]][poly->v[0]];
        v1 = &lists[poly->v[3]][poly->v[2]];
        v2 = &lists[poly->v[5]][poly->v[4]];
        if (v0->vz >= 0 && v1->vz >= 0 && v2->vz >= 0) {
            gte_ldsxy3_r(SV_XY(v0), SV_XY(v1), SV_XY(v2));
            gte_nclip();
            gte_getmac0(mac);
            if (mac > 0) {
                u32 c0;
                u32 c1;
                u32 c2;

                gte_ldsz3(v0->vz, v1->vz, v2->vz);
                gte_avsz3();
                gte_getotz(z);
                z <<= 2;
                if (direct == 0) {
                    z = z < minz ? minz : z;
                    z -= minz;
                    d = z >> sh;
                } else {
                    d = z >> sh;
                }
                k0 = poly->c0;
                k1 = poly->c1;
                k2 = poly->c2;
                c0 = k0;
                c1 = k1;
                c2 = k2;
                fog = g_pScene->fogDist;
                prim->xy0 = SV_XY(v0);
                prim->xy1 = SV_XY(v1);
                prim->xy2 = SV_XY(v2);
#ifdef PORT
                port_gte_sxy_moved((u32 *) &prim->xy0, (u32 *) v0);
                port_gte_sxy_moved((u32 *) &prim->xy1, (u32 *) v1);
                port_gte_sxy_moved((u32 *) &prim->xy2, (u32 *) v2);
#endif
                if (fog != 0) {
                    gte_ldrgb3c(&c0, &c1, &c2);
                    gte_dpct();
                    gte_strgb3_gt3(prim);
                } else {
                    PRIM_RGB(prim, 0) = poly->c0;
                    prim->c1 = poly->c1;
                    prim->c2 = poly->c2;
                }
                setlen(prim, 9);
                prim->code = code;
                prim->uv0 = poly->uv0;
                prim->uv1 = poly->uv1;
                prim->uv2 = poly->uv2;
                if (owner != NULL) {
                    d -= 15;
                }
                if (d < zmin) {
                    d = zmin;
                }
                if (d >= 0x200) {
                    d = 0x1FF;
                }
                addPrim((u32 *) ot + d, prim);
                prim++;
                count++;
            }
        }
        poly++;
        i++;
    }
    /* El tramo de profundidad queda en el modelo para ordenarlo después. */
    *zrange = (u16) minz | (maxz << 16);
    mdl->zMin = minz;
    mdl->zShift = sh;
    mdl->zMax &= ZMAX_TWO_PASS;
    mdl->zMax |= maxz;
    Prim_End(prim);
    return count > 0;
}

/* Como RenderObj_DrawSkinMesh, atenuando los colores con la opacidad del modelo. */
s32 RenderObj_DrawSkinMeshAlpha(RenderObj *mdl, s32 ot, s32 unused, s32 direct) {
    PolyGT3W *lim;
    s32 *zrange;
    SkinMesh *mesh;
    s32 npoly;
    Bone *bones;
    PoseFrame *pose;
    SkinVertSet *hdr;
    PolyGT3W *prim;
    PolyGT3W *end;
    SVECTOR **lists;
    s32 count;
    s32 zmin;
    s32 sh;
    u8 code;
    SVECTOR *v;
    SVECTOR *p;
    s16 minz;
    s16 maxz;
    s32 fl;
    s32 i;
    SkinPoly *poly;
    Obj *owner;

    if (mdl->pose == NULL) {
        return 0;
    }
    bones = mdl->bones;
    mesh = mdl->skinMesh;
    pose = mdl->skel->anims[0]->frames;
    hdr = mdl->skinVerts;

    /* Sitio en el búfer de primitivas para un GT3 por polígono, y detrás las listas de vértices ya girados por
       hueso. */
    prim = Prim_Begin(g_DrawCtx.bufIdx, &lim);
    count = 0;
    zmin = 1;
    npoly = mesh->numPolys;
    lim--;
    end = prim + npoly;
    if (lim < end) {
        return 0;
    }
    code = 0x34;
    if (mdl->semiTrans != 0) {
        code = 0x36;
    }
    lists = (SVECTOR **) end;
    if ((u32) lim < (u32) &lists[hdr->numGroups * 4]) {
        return 0;
    }
    /* Vértices de cada hueso con la pose, y todos a pantalla con el GTE (minz/maxz: el tramo de profundidad). */
    inl_PushMatrix();
    RenderObj_SkinVerts(mdl, bones, pose, lists);
    zrange = (s32 *) SKIN_ZRANGE; /* antes de los mínimo y máximo, el número de vértices (ZRange) */
    inl_PopMatrix();
    v = lists[0];
    gte_ldv0(v);
    gte_rtps();
    minz = 0x7FFF;
    maxz = -0x8000;
    STORE_VERT(v, p = v);
    v = p + 1;
    gte_ldv0(v);
    gte_rtps();
    i = 1;
    WHILE(i < *zrange - 1) {
        MIN_MAX_Z(p);
        STORE_VERT(v, p = v);
        v = p + 1;
        gte_ldv0(v);
        gte_rtps();
        i++;
    }
    MIN_MAX_Z(p);
    STORE_VERT(v, );
    MIN_MAX_Z(v);
    /* Profundidad: dibujado directo, z/16 en la tabla de la escena; si no, en su propia tabla, desde minz y desplazada
       (maxz - minz) >> 9 bits: ese cociente va como número de bits, no como divisor, así que nunca pasa de 0x1FF pero
       un tramo de 1024 en adelante usa en general menos casillas (1024: 256; 4096: 16). */
    sh = 4;
    if (direct == 0) {
        zmin = 2;
        sh = (maxz - minz) >> 9;
    }
    /* Cada polígono delante de la cámara y de cara: GT3 con textura y sus colores de vértice, mezclados con la niebla
       si la hay; el arma que lleva otro (con dueño) un poco más cerca. */
    poly = mesh->polys;
    owner = inl_ObjFromHandle(mdl->hOwner);
    i = 0;
    while (1) {
        SVECTOR *v0, *v1, *v2;
        POLY_GT3 *gt3;
        s32 z;
        s32 mac;
        s32 fog;
        u32 alpha;
        s32 d;
        u32 k0, k1, k2;

        if (i >= npoly) {
            break;
        }
        v0 = &lists[poly->v[1]][poly->v[0]];
        v1 = &lists[poly->v[3]][poly->v[2]];
        v2 = &lists[poly->v[5]][poly->v[4]];
        if (v0->vz >= 0 && v1->vz >= 0 && v2->vz >= 0) {
            gte_ldsxy3_r(SV_XY(v0), SV_XY(v1), SV_XY(v2));
            gte_nclip();
            gte_getmac0(mac);
            if (mac > 0) {
                u32 c0;
                u32 c1;
                u32 c2;

                gte_ldsz3(v0->vz, v1->vz, v2->vz);
                gte_avsz3();
                gte_getotz(z);
                z <<= 2;
                if (direct == 0) {
                    z = z < minz ? minz : z;
                    z -= minz;
                    d = z >> sh;
                } else {
                    d = z >> sh;
                }
                k0 = poly->c0;
                k1 = poly->c1;
                k2 = poly->c2;
                c0 = k0;
                c1 = k1;
                c2 = k2;
                alpha = mdl->alpha;
                fog = g_pScene->fogDist;
                prim->xy0 = SV_XY(v0);
                prim->xy1 = SV_XY(v1);
                prim->xy2 = SV_XY(v2);
#ifdef PORT
                port_gte_sxy_moved((u32 *) &prim->xy0, (u32 *) v0);
                port_gte_sxy_moved((u32 *) &prim->xy1, (u32 *) v1);
                port_gte_sxy_moved((u32 *) &prim->xy2, (u32 *) v2);
#endif
                if (fog != 0) {
                    gte_ldrgb3c(&c0, &c1, &c2);
                    gte_dpct();
                    gte_strgb3_gt3(prim);
                } else {
                    PRIM_RGB(prim, 0) = poly->c0;
                    prim->c1 = poly->c1;
                    prim->c2 = poly->c2;
                }
                setlen(prim, 9);
                prim->code = code;
                prim->uv0 = poly->uv0;
                prim->uv1 = poly->uv1;
                prim->uv2 = poly->uv2;
                if (alpha != 0x80) {
                    gt3 = (POLY_GT3 *) prim;
                    setRGB0(gt3, (gt3->r0 * alpha) >> 7, (gt3->g0 * alpha) >> 7, (gt3->b0 * alpha) >> 7);
                    setRGB1(gt3, (gt3->r1 * alpha) >> 7, (gt3->g1 * alpha) >> 7, (gt3->b1 * alpha) >> 7);
                    setRGB2(gt3, (gt3->r2 * alpha) >> 7, (gt3->g2 * alpha) >> 7, (gt3->b2 * alpha) >> 7);
                }
                if (owner != NULL) {
                    d -= 15;
                }
                if (d < zmin) {
                    d = zmin;
                }
                if (d >= 0x200) {
                    d = 0x1FF;
                }
                addPrim((u32 *) ot + d, prim);
                prim++;
                count++;
            }
        }
        poly++;
        i++;
    }
    /* El tramo de profundidad queda en el modelo para ordenarlo después. */
    *zrange = (u16) minz | (maxz << 16);
    mdl->zMin = minz;
    mdl->zShift = sh;
    mdl->zMax &= ZMAX_TWO_PASS;
    mdl->zMax |= maxz;
    Prim_End(prim);
    return count > 0;
}

/* Como inl_InitScratch, sin tocar zBias. */
static inline void inl_InitScratchPart(MeshScratch *sc, AnimColor *tab, s32 anim) {
    sc->colorTable = tab;
    sc->noVertColors = 0;
    sc->rgbMask = 0xFFFFFF;
    sc->animColors = anim;
}
/* Con opacidad menor que la completa (alpha != 0x80), atenúa los colores del POLY_GT3 por alpha/128 y pone en la tpage
 * el modo de mezcla semiTrans & 3 (solo cuenta con el código semitransparente). */
#define SCALE_COLORS() \
    if (alpha != 0x80) { \
        gt3 = (POLY_GT3 *) prim; \
        gt3->r0 = (gt3->r0 * alpha) >> 7; \
        gt3->g0 = (gt3->g0 * alpha) >> 7; \
        gt3->b0 = (gt3->b0 * alpha) >> 7; \
        gt3->r1 = (gt3->r1 * alpha) >> 7; \
        gt3->g1 = (gt3->g1 * alpha) >> 7; \
        gt3->b1 = (gt3->b1 * alpha) >> 7; \
        gt3->r2 = (gt3->r2 * alpha) >> 7; \
        gt3->g2 = (gt3->g2 * alpha) >> 7; \
        gt3->b2 = (gt3->b2 * alpha) >> 7; \
        gt3->tpage = (gt3->tpage & 0xFF9F) | ((mdl->semiTrans & 3) << 5); \
    }
/* Como RenderObj_DrawTris, para una pieza rígida que cuelga de un modelo con esqueleto: los triángulos van a la tabla
   propia del modelo raíz, desde su zMin (con el desplazamiento de RenderObj_DrawSkinMesh), con la opacidad de la pieza
   (`alpha`). Sin niebla, el color y el código del GT3 solo se escriben con colores animados (lista `tris`): si no,
   se quedan los que hubiera en el búfer de primitivas (así en el original). Deja zMin del raíz en *outZ. */
s32 RenderObj_DrawPartTris(RenderObj *mdl, s32 otBase, s32 bufIdx, s32 first, s32 *outZ, s32 unused) {
    s32 xy[3];
    PolyGT3W *end;
    PolyGT3W *prim;
    PolyGT3W *buf;
    POLY_GT3 *gt3;
    MeshTris *list;
    MeshTri *tri;
    s32 n;
    s32 otz;
    u32 k;
    s32 mac;
    u32 uv0;
    u32 uv1;
    u32 uv2;
    MeshScratch *sc = (MeshScratch *) SCRATCHPAD(0x190);
    SVECTOR *verts = mdl->verts;
    s32 fogDist = g_pScene->fogDist;
    u32 *cols = mdl->colors;
    s32 count = 0;
    RenderObj *owner = inl_RootModel(mdl);
    RenderObj *ref = owner;
    s16 zbase = ref->zMin;
    u32 alpha = mdl->alpha;
    s32 code = 0x34;

    if (mdl->semiTrans != 0) {
        code = 0x36;
    }
    buf = Prim_Begin(bufIdx, &end);
    end--;
    inl_InitScratchPart(sc, g_pScene->animColorTab, g_pScene->animColors != 0);
    sc->otBase = (u32 *) otBase;
    if (first != 0) {
        list = (MeshTris *) mdl->trisFirst;
        n = list->num;
        tri = list->tri;
    } else {
        list = (MeshTris *) mdl->tris;
        n = list->num;
        tri = list->tri;
    }
    prim = buf;
    inl_LoadTri(verts, tri->verts);
    WHILE(n > 0) {
        MeshTri *cur;
        s32 z;
        s32 zmax;
        s32 sh;

        if (prim >= end) {
            break;
        }
        gte_rtpt();
        setlen(prim, 9);
        cur = tri;
        /* Las coordenadas de textura del triángulo, con `tri` y `n` avanzados entre las lecturas y las escrituras.
           `MATCH_BARRIER()` (BL7) no deja código: es una barrera para el planificador, que sin ella sube `tri++`
           por encima de las lecturas (el original deja dos instrucciones entre lecturas y escrituras). */
        uv0 = cur->uv0;
        uv1 = cur->uv1;
        uv2 = *(u32 *) &cur->uv2;
        MATCH_BARRIER();
        tri++;
        n--;
        prim->uv0 = uv0;
        prim->uv1 = uv1;
        *(u32 *) &prim->uv2 = uv2;
        gte_stflg(sc);
        gte_nclip();
        if (n > 0) {
            inl_LoadTri(verts, tri->verts);
        }
        if ((sc->flag & (GTE_FLAG_ERROR | GTE_FLAG_DIV)) == GTE_FLAG_ERROR) {
            continue;
        }
        gte_getmac0(mac);
        if (mac <= 0) {
            continue;
        }
        /* La profundidad va a la tabla propia del modelo raíz: desde `zMin`, desplazada (zMax - zMin) >> 9 bits, como en
           RenderObj_DrawSkinMesh. */
        zmax = ref->zMax & 0x7FFF;
        gte_stsxy3_m(xy[0], xy[1], xy[2]);
        gte_avsz3();
        gte_getotz(otz);
        z = otz * 4;
        z = z < zbase ? zbase : z;
        sh = (zmax - zbase) >> 9;
        sc->z = (z - zbase) >> sh;
        /* Colores de los vértices, o uno solo para todos. */
        if (sc->noVertColors == 0) {
            u32 idx = cur->verts;
            u32 c0 = cols[idx & 0x3FF];
            u32 c1 = cols[(idx >> 10) & 0x3FF];
            u32 c2 = cols[(idx >> 20) & 0x3FF];

            sc->col0 = c0;
            sc->col1 = c1;
            sc->col2 = c2;
        } else {
            sc->col2 = sc->col1 = sc->col0 = sc->rgbMask;
        }
        sc->z -= 0xF;
        if (sc->z <= 0) {
            sc->z = 1;
        }
        if (sc->z >= 0x200) {
            sc->z = 0x1FF;
        }
        if (first == 0 && sc->animColors != 0) {
            u32 mask = sc->rgbMask;

            ANIM_COLOR(sc->col0);
            ANIM_COLOR(sc->col1);
            ANIM_COLOR(sc->col2);
            if (fogDist == 0) {
                PRIM_RGB(prim, 0) = sc->col0;
                prim->c1 = sc->col1;
                prim->c2 = sc->col2;
                prim->code = code;
            }
        }
        /* Con niebla, el GTE mezcla con el fondo; en los dos casos SCALE_COLORS aplica la transparencia de la pieza. */
        if (fogDist != 0) {
            gte_ldrgb3c(&sc->col0, &sc->col1, &sc->col2);
            gte_dpct();
            gte_strgb3_gt3(prim);
            prim->code = code;
            SCALE_COLORS();
            count++;
            addPrim(&sc->otBase[sc->z], prim);
        } else {
            addPrim(&sc->otBase[sc->z], prim);
            SCALE_COLORS();
            count++;
        }
        inl_Copy3(&prim->xy0, &prim->xy1, &prim->xy2, &xy[0], &xy[1], &xy[2]);
#ifdef PORT
        port_gte_sxy_moved((u32 *) &prim->xy0, (u32 *) &xy[0]);
        port_gte_sxy_moved((u32 *) &prim->xy1, (u32 *) &xy[1]);
        port_gte_sxy_moved((u32 *) &prim->xy2, (u32 *) &xy[2]);
#endif
        prim++;
    }
    if (outZ != NULL) {
        *outZ = zbase;
    }
    Prim_End(prim);
    return count > 0;
}

/* El mayor de dos medidas. */
static inline s16 inl_MaxS16(s16 a, s16 b) {
    if (a >= b) {
        b = a;
    }
    return b;
}

/* Profundidad (de 0 a 0x1FF) dentro de la tabla de ordenación. */
static inline s32 inl_OtClamp(s32 z) {
    s32 r = 0;

    if (z >= 0) {
        r = z;
        if (r >= 0x200) {
            r = 0x1FF;
        }
    }
    return r;
}

/* El mayor de dos valores. */
static inline s32 inl_OtMax(s32 a, s32 b) {
    if (a < b) {
        a = b;
    }
    return a;
}

/* Cierto si lo es alguno de los dos. */
static inline s32 inl_Or(s32 a, s32 b) {
    s32 r;

    if (a || b) {
        r = 1;
    } else {
        r = 0;
    }
    return r;
}

/* Dibuja un RenderObj: con esqueleto, RenderObj_DrawSkinned; si no, sus dos listas de triángulos en la tabla de
 * ordenación propia del objeto (o la de su dueño), que luego enlaza en la del fotograma a la profundidad mínima menos el sesgo `bias`,
 * repartida en más o menos niveles según el tamaño del modelo. */
s32 RenderObj_Draw(RenderObj *mdl, void *ot, s32 bufIdx, s32 bias) {
    s32 zOut;
    s32 subOt;
    s32 z;
    s32 drawn;
    s32 direct;
    s32 onSkin;

    if (mdl->skel != 0) {
        if (mdl->flags & RENDER_TWO_PASS) {
            return RenderObj_DrawSkinnedTwoPass(mdl, (s32) ot, bufIdx, bias);
        }
        return RenderObj_DrawSkinned(mdl, (s32) ot, bufIdx, bias);
    }
    z = 0xFFFF;
    onSkin = 0;
    drawn = 0;
    direct = 0;
    /* Tabla de orden: la del modelo raíz de su dueño (si este tiene esqueleto, con RenderObj_DrawPartTris), la propia,
       o directamente la del fotograma si no tiene. */
    if (inl_ObjFromHandle(mdl->hOwner) != NULL) {
        RenderObj *owner = inl_RootModel(mdl);

        if (owner->skel != 0) {
            onSkin = 1;
        }
        subOt = (s32) owner->ownOt[bufIdx];
        if (!(owner->flags & RENDER_OT_CLEARED)) {
            ClearOTagR(subOt, 0x200);
            owner->flags |= RENDER_OT_CLEARED;
        }
    } else {
        subOt = (s32) mdl->ownOt[bufIdx];
        if (subOt == 0) {
            direct = 1;
            subOt = (s32) ot;
        } else if (!(mdl->flags & RENDER_OT_CLEARED)) {
            ClearOTagR(subOt, 0x200);
            mdl->flags |= RENDER_OT_CLEARED;
        }
    }
    /* Las dos listas de triángulos: `trisFirst` (sin colores animados) y `tris`. */
    if (mdl->trisFirst != 0) {
        if (onSkin != 0) {
            drawn = inl_Or(RenderObj_DrawPartTris(mdl, subOt, bufIdx, 1, &zOut, direct), drawn);
        } else {
            drawn = inl_Or(RenderObj_DrawTris(mdl, subOt, bufIdx, 1, &zOut, direct), drawn);
        }
        z = inl_Min(z, zOut);
    }
    if (mdl->tris != 0) {
        if (onSkin != 0) {
            drawn = inl_Or(RenderObj_DrawPartTris(mdl, subOt, bufIdx, 0, &zOut, direct), drawn);
        } else {
            drawn = inl_Or(RenderObj_DrawTris(mdl, subOt, bufIdx, 0, &zOut, direct), drawn);
        }
        z = inl_Min(z, zOut);
    }
    /* Enlaza la tabla propia en la del fotograma en tramos desde la profundidad más cercana: cuanto mayor el modelo,
       más tramos y más hondo llegan. El jugador, siempre delante (casilla 1). */
    if (direct == 0 && drawn && inl_ObjFromHandle(mdl->hOwner) == NULL) {
        ObjDef *def;
        s32 shift;
        s32 levelShift;
        s32 step;
        s32 i;
        s32 k;
        s32 prev;
        s16 x;
        s16 y;
        s32 d = (z - bias) >> 4;

        z = 0;
        if (d >= 0) {
            z = d;
            if (z >= 0x200) {
                z = 0x1FF;
            }
        }
        def = mdl->def;
        x = def->extent.vx;
        y = def->extent.vz;
        if (def->extent.vy >= def->extent.vz) {
            y = def->extent.vy;
        }
        shift = inl_MaxS16(x, y);
        shift -= 4;
        if (shift < 0) {
            shift = 0;
        }
        i = 0;
        levelShift = 3 - shift;
        step = 8 >> shift;
        WHILE(i < 0x200) {
            if (mdl != g_pPlayerObj->render) {
                k = inl_Min(z + (i >> levelShift), 0x1FF);
            } else {
                k = 1;
            }
            prev = 0;
            if (i != 0) {
                prev = i - 1;
            }
            Ot_Splice((s32) ot + k * 4, (s32) &((s32 *) subOt)[(i + step) - 1], subOt + prev * 4);
            i += step;
        }
    }
    return drawn;
}

/* Dibuja un RenderObj con esqueleto. El sesgo `bias` no cuenta: el tramo de la tabla del fotograma sale de las
   profundidades de la malla (el valor calculado con él se pisa). */
s32 RenderObj_DrawSkinned(RenderObj *mdl, s32 ot, s32 bufIdx, s32 bias) {
    s32 subOt;
    s32 layer = 0;
    s32 drawn = 0;
    s32 direct = 0;

    /* La tabla de orden propia (la del modelo raíz si cuelga de otro), limpia una vez por fotograma; sin ella,
       directo a la del fotograma. */
    if (inl_ObjFromHandle(mdl->hOwner) != NULL) {
        RenderObj *owner = inl_RootModel(mdl);
        subOt = (s32) owner->ownOt[bufIdx];
        if (!(owner->flags & RENDER_OT_CLEARED)) {
            ClearOTagR(subOt, 0x200);
            owner->flags |= RENDER_OT_CLEARED;
        }
    } else {
        subOt = (s32) mdl->ownOt[bufIdx];
        if (subOt == 0) {
            direct = 1;
            subOt = (s32) ot;
        } else if (!(mdl->flags & RENDER_OT_CLEARED)) {
            ClearOTagR(subOt, 0x200);
            mdl->flags |= RENDER_OT_CLEARED;
        }
    }
    if (mdl->alpha == 0x80) {
        drawn = inl_Or(RenderObj_DrawSkinMesh(mdl, subOt, bufIdx, direct), drawn);
    } else {
        drawn = inl_Or(RenderObj_DrawSkinMeshAlpha(mdl, subOt, bufIdx, direct), drawn);
    }
    /* Se empalma la tabla propia en la del fotograma: el jugador que mira, entera delante de todo; el resto, por
       tramos repartidos entre las profundidades que ocupa la malla, para que se mezcle con lo que tiene alrededor. */
    if (direct == 0 && drawn && inl_ObjFromHandle(mdl->hOwner) == NULL) {
        ZRange *r = SKIN_ZRANGE;
        s32 d;
        s16 step;
        s16 min;
        s16 max;
        s32 i;
        s32 prev;
        s32 end;
        s32 k;

        layer = inl_OtClamp((layer - bias) >> 4);
        max = r->max;
        d = (max - r->min) >> 4;
        min = r->min;
        if (d >= 2) {
            step = 0x1FF / d;
        } else {
            step = 0x1FF;
        }
        layer = min >> 4;
#ifndef LEVEL2P
        if (mdl == g_pPlayerObj->render) {
#else
        if (mdl == g_pViewPlayer->render) {
#endif
            Ot_Splice(ot + 4, subOt + 0x7FC, subOt);
            return drawn;
        }
        k = layer;
        k = inl_OtMax(k, 2);
        i = 0;
        WHILE(i < 0x200) {
            k = inl_Min(k, 0x1FF);
            prev = 0;
            if (i != 0) {
                prev = i - 1;
            }
            end = i + step;
            if (end - 1 >= 0x1FF) {
                Ot_Splice(ot + k * 4, subOt + 0x7FC, subOt + prev * 4);
            } else {
                Ot_Splice(ot + k * 4, (s32) &((s32 *) subOt)[end - 1], subOt + prev * 4);
            }
            k++;
            i += step;
        }
    }
    return drawn;
}

/* Dibujo en dos pasadas del modelo con esqueleto. Con ZMAX_TWO_PASS monta la malla en la tabla propia, sin él la
 * reparte en la del fotograma (entre las dos se dibujan los accesorios). Como en RenderObj_DrawSkinned, `bias` no cuenta. */
s32 RenderObj_DrawSkinnedTwoPass(RenderObj *mdl, s32 ot, s32 bufIdx, s32 bias) {
    s32 subOt = (s32) mdl->ownOt[bufIdx];
    s32 drawn = 0;
    s32 layer = 0;

    /* Primera pasada: la malla a la tabla propia, guardando las profundidades que ocupa. */
    if (mdl->zMax & ZMAX_TWO_PASS) {
        if (!(mdl->flags & RENDER_OT_CLEARED)) {
            ClearOTagR(subOt, 0x200);
            mdl->flags |= RENDER_OT_CLEARED;
        }
        mdl->zMax &= 0x7FFF;
        drawn = RenderObj_DrawSkinMesh(mdl, subOt, bufIdx, 0) != 0;
        *(s32 *) g_SkinSaved = *(s32 *) SKIN_ZRANGE;
    /* Segunda: la tabla propia, por tramos, en la del fotograma entre esas profundidades. */
    } else {
        ZRange *skinSaved = (ZRange *) g_SkinSaved;
        s32 d;
        s16 step;
        s16 min;
        s32 i;
        s32 prev;
        s32 end;

        layer = inl_OtClamp((layer - bias) >> 4);
        d = (skinSaved->max - skinSaved->min) >> 4;
        min = skinSaved->min;
        if (d >= 2) {
            step = 0x1FF / d;
        } else {
            step = 0x1FF;
        }
        layer = min >> 4;
        layer = inl_OtMax(layer, 2);
        i = 0;
        WHILE(i < 0x200) {
            layer = inl_Min(layer, 0x1FF);
            prev = 0;
            if (i != 0) {
                prev = i - 1;
            }
            end = i + step;
            if (end - 1 >= 0x1FF) {
                Ot_Splice(ot + layer * 4, subOt + 0x7FC, subOt + prev * 4);
            } else {
                Ot_Splice(ot + layer * 4, (s32) &((s32 *) subOt)[end - 1], subOt + prev * 4);
            }
            layer++;
            i += step;
        }
    }
    return drawn;
}
