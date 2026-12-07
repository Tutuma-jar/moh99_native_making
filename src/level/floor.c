/* Suelo bajo un objeto: zonas y triángulos. */
#include "game.h"

extern s32 g_NumFloorZones;
extern Zone *g_FloorZones[];
extern Zone *g_pFloorZone;
extern VECTOR *g_pFloorPos;
extern s32 g_FloorCell;
extern s32 g_FloorAtTri;

/* Hace la lista de zonas del módulo del suelo (g_FloorZones): las de los compartimentos, salvo el que se está cargando. */
void Floor_ListZones(void) {
    s32 i;

    g_NumFloorZones = 0;
    for (i = 0; i < g_NumCompartments; i++) {
        if (i != g_LoadingCompartment) {
            g_FloorZones[g_NumFloorZones] = &g_Zones[i];
            g_NumFloorZones++;
        }
    }
}

/* La zona `i` de la lista del suelo si (x, z) cae dentro de sus límites; si no, NULL. */
Zone *Floor_ZoneAt(s32 x, s32 z, s32 i) {
    Zone *zone = g_FloorZones[i];
    s32 lo = zone->x0;
    s32 hi = zone->x1;

    if (x < lo) {
        return 0;
    }
    if (hi < x) {
        return 0;
    }
    x = z; /* `x` pasa a guardar la z */
    lo = zone->z0;
    hi = zone->z1;
    if (x < lo) {
        return 0;
    }
    if (hi < x) {
        return 0;
    }
    return zone;
}

/* Si un punto cae dentro de un triángulo del suelo visto desde arriba. */
s32 Floor_PointInTri(SVECTOR *pos, ZoneTri *tri) {
    SVECTOR *v0 = &g_pFloorZone->verts[tri->v[0]];
    SVECTOR *v1 = &g_pFloorZone->verts[tri->v[1]];
    SVECTOR *v2 = &g_pFloorZone->verts[tri->v[2]];
    s32 x = pos->vx;
    s32 z = pos->vz;
    s32 out = 0;
    SVECTOR *n = &g_pFloorZone->normals[tri->normal];

    /* Descarte rápido: un triángulo que mira hacia abajo (n.vy > 0) o un punto fuera de su caja en X-Z (para el mínimo
       en X solo mira v0: los datos lo ponen el primero). Después, dentro si queda del mismo lado de las tres aristas
       (NCLIP en X-Z). */
    if (n->vy > 0 || x < v0->vx || inl_Max(v1->vx, v2->vx) < x
        || z < inl_Min3(v0->vz, v1->vz, v2->vz) || inl_Max3(v0->vz, v1->vz, v2->vz) < z) {
        out = 1;
    }
    if (!out) {
        s32 r0;
        s32 x0;
        s32 z0;
        s32 x1;
        s32 z1;
        Vec2 pt;
        Vec2 a;
        Vec2 b;
        Vec2 c;

        pt.x = x;
        pt.y = z;
        x0 = v0->vx;
        z0 = v0->vz;
        x1 = v1->vx;
        z1 = v1->vz;
        a.x = x0;
        a.y = z0;
        b.x = x1;
        b.y = z1;
        gte_ldsxy3(&a, &b, &pt);
        gte_nclip();
        x0 = v2->vx;
        z0 = v2->vz;
        c.x = x0;
        c.y = z0;
        gte_getmac0(r0);
        if (r0 <= 0) {
            s32 r1;

            gte_ldsxy3(&b, &c, &pt);
            gte_nclip();
            gte_getmac0(r1);
            if (r1 <= 0) {
                s32 r2;

                gte_ldsxy3(&c, &a, &pt);
                gte_nclip();
                gte_getmac0(r2);
                if (r2 <= 0) {
                    return 1;
                }
            }
        }
    }
    return 0;
}

/* Altura del plano de un polígono del suelo en un punto. */
s32 Floor_HeightAt(ZoneTri *tri, SVECTOR *pos) {
    s16 r;
    SVECTOR *v = &g_pFloorZone->verts[tri->v[0]];
    SVECTOR *n = &g_pFloorZone->normals[tri->normal];
    s32 ny = n->vy;

    if ((ny < 0 ? -ny : ny) > 0x100) {
        r = -(n->vx * pos->vx + n->vz * pos->vz + (tri->d << 15)) / ny;
    } else {
        r = v->vy;
    }
    return r;
}

/* Polígono del suelo bajo un punto entre los de una hoja de la rejilla: uno en el que el punto se ha hundido (hasta 32)
   o el más cercano por debajo. Devuelve su altura (-0x7FFF, ninguno) y el triángulo en *out. */
s16 Floor_FindPoly(SVECTOR *pt, ZoneTri *tris, s16 *indices, s16 count, s32 *out) {
    s32 best = -0x7FFF;
    s32 idx = -1;
    s32 under = 0;
    s32 near = 0;
    s32 bestd = 0x7FFF;
    s32 i = 0;

    WHILE(i < count) {
        /* Con Y hacia abajo: valen los suelos que quedan por debajo del punto y aquellos en los que se ha hundido 32
           como mucho. Tras uno por debajo, entra otro por debajo más alto o cualquier hundido; tras uno hundido, el
           más cercano en altura de los dos tipos (el resultado depende del orden de la lista). */
        if (Floor_PointInTri(pt, &tris[indices[i]]) != 0) {
            s32 h = (s16) Floor_HeightAt(&tris[indices[i]], pt);
            s32 take = 0;
            s32 below = 0;
            s32 y = pt->vy;
            s32 ad = abs(h - y);
            s32 nr = y >= h && h + 0x20 >= y;

            if (!nr) {
                below = y < h;
            }
            if (below || nr) {
                if (under) {
                    take = 1;
                    if (below) {
                        take = h < best;
                    }
                } else {
                    take = 1;
                    if (near) {
                        take = ad < bestd;
                    }
                }
            }
            if (take) {
                under = below;
                near = nr;
                bestd = ad;
                best = h;
                idx = indices[i];
            }
        }
        i++;
    }
    *out = idx;
    return best;
}

/* Busca el suelo bajo un punto en la rejilla de una zona: la celda de la hoja en *outCell y el triángulo en *outTri.
   Devuelve la altura de Floor_FindPoly, que Zone_FloorAt usa (en el build normal, sin `return` con valor: sigue en
   v0). */
s32 Zone_FindFloor(SVECTOR *pt, s32 *outCell, s32 *outTri) {
    s32 v;
    s32 px = pt->vx;
    s32 pz = pt->vz;
    s32 x0 = g_pFloorZone->x0;
    s32 z0 = g_pFloorZone->z0;
    FloorNode *nodes = g_pFloorZone->nodes;
    ZoneTri *tris = g_pFloorZone->tris;
    FloorNode *n = nodes;

    while (1) {
        /* Árbol binario: en una hoja (lo < 0), su lista de triángulos (~lo de ellos desde `hi`); si no, se parte en
           X (hi >= 0) o en Z (~hi) por `split` desde la esquina del nodo. */
        if (n->lo < 0) {
            *outCell = n->data;
#ifndef PORTABLE
            /* Con `return Floor_FindPoly(…)`, gcc vuelve a extender el s16 (research CE3): el valor sigue en v0. */
            Floor_FindPoly(pt, tris, g_pFloorZone->indices + n->hi, ~n->lo, outTri);
            return;
#else
            return Floor_FindPoly(pt, tris, g_pFloorZone->indices + n->hi, ~n->lo, outTri);
#endif
        }
        if (n->hi >= 0) {
            v = x0 + n->split;
            if (px < v) {
                n = &nodes[n->lo];
            } else {
                x0 = v;
                n = &nodes[n->hi];
            }
        } else {
            v = z0 + n->split;
            if (pz < v) {
                n = &nodes[n->lo];
            } else {
                z0 = v;
                n = &nodes[~n->hi];
            }
        }
    }
}

/* Altura y normal del suelo de una zona bajo un punto. Marca en la normal si es demasiado inclinado. */
s32 Zone_FloorAt(VECTOR *pos, s32 *outCell, SVECTOR *out) {
    SVECTOR sv;
    s32 r;

    sv.vx = pos->vx >> 16;
    sv.vy = pos->vy >> 16;
#ifndef PORT
    /* Nadie lo lee. En el PC no se guarda: es una dirección de la pila (el VECTOR de quien llama), y con ella la memoria
       del juego dependería de dónde está la pila (el bucle por pasos de step.rs la mueve; los savestates no la copian). */
    g_pFloorPos = pos;
#endif
    sv.vz = pos->vz >> 16;
    r = Zone_FindFloor(&sv, outCell, &g_FloorAtTri);
    if (out != NULL && r != -0x7FFF) {
        s32 y;

        *out = g_pFloorZone->normals[g_pFloorZone->tris[g_FloorAtTri].normal];
        y = out->vy;
        out->pad = 0;
        if (y < 0) {
            s32 m = inl_Max(abs(out->vx), abs(out->vz));

            if ((s16) m > 0 && (-y << 4) / (s16) m < 0x1C) {
                out->pad = 1;
            }
        }
    }
    return r;
}

/* Altura y normal del suelo bajo un punto mirando todas las zonas que lo contienen. */
s32 World_FloorAt(VECTOR *pos, s32 *outCell, SVECTOR *outv) {
    s32 best;
    s32 i;
    s32 tmp;
    SVECTOR sv;

    Floor_ListZones();
    best = -0x7FFF;
    i = 0;
    WHILE(i < g_NumFloorZones) {
        Zone *zone;

        zone = Floor_ZoneAt(pos->vx >> 16, pos->vz >> 16, i);
        g_pFloorZone = zone;
        /* Entre las zonas, la idea es el suelo más cercano por debajo del punto o, si no, el más cercano en altura (el
           primero vale siempre); pero `y` es la del punto en 16.16 contra alturas enteras (así en el original): por
           encima del origen (y < 0) gana el suelo más alto y por debajo, la última zona. */
        if (zone != NULL) {
            s32 r = (s16) Zone_FloorAt(pos, &tmp, &sv);
            s32 take = 0;

            if (best == -0x7FFF) {
                take = 1;
            } else if (r != -0x7FFF) {
                s32 y = pos->vy;

                if (y < r && y < best) {
                    take = r < best;
                } else if (r - y < abs(best - y)) {
                    take = 1;
                }
            }
            if (take) {
                if (outCell != NULL) {
                    *outCell = tmp;
                }
                best = r;
                if (outv != NULL) {
                    *outv = sv;
                }
            }
        }
        i++;
    }
    return best;
}

/* Altura y normal del suelo bajo el objeto; la celda queda en Obj.cell. Escribe *outNormal sin mirar si es NULL:
   LEVEL2P la llama con 0 (Obj_FloorHeight(o, 0) de los objetos que se recogen), y la normal va a la dirección 0. */
s16 Obj_FindFloor(Obj *obj, SVECTOR *outNormal) {
    Vec3 t;
    SVECTOR sv;
    s32 r;

    t = obj->pos;
    g_FloorCell = 0xFFFF;
    r = World_FloorAt((VECTOR *) &t, &g_FloorCell, &sv);
#ifdef PORT
    if (outNormal != NULL) { /* en la consola, la normal iba a la dirección 0 */
        *outNormal = sv;
    }
#else
    *outNormal = sv;
#endif
    obj->cell = g_FloorCell;
    return r;
}

/* Como Obj_FindFloor con la pila en el scratchpad. */
s16 Obj_FloorHeight(Obj *obj, void *outNormal) {
    s32 oldSp = SetSp(SCRATCHPAD(0x3F8));
    s16 y = Obj_FindFloor(obj, outNormal);

    SetSp(oldSp);
    return y;
}
