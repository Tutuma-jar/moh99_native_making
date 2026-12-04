/* Choques entre objetos: piezas, cajas, rayos y daño. */
#include "game.h"

/* Producto escalar (fila 0 de la matriz del GTE); la carga del segundo vector y la operación, en una sola sentencia. */
static inline s32 inl_DotPlane(SVECTOR *n, SVECTOR *p) {
    s32 r;

    gte_ldsvrtrow0(n);
    gte_dotsv(p);
    gte_mfc2_nop(r, 25);
    return r;
}

/* Pone a 0 ObjPart.touched de cada pieza (en LEVEL2P, también las del cuerpo visible del jugador). */
#ifndef LEVEL2P
void Obj_ClearPartsTouched(Obj *obj) {
    s32 i;

    for (i = 0; i < obj->numParts; i++) {
        obj->parts[i].touched = 0;
    }
}
#else
void Obj_ClearPartsTouched(Obj *obj) {
    s32 i;

    for (i = 0; i < obj->numParts; i++) {
        obj->parts[i].touched = 0;
    }
    if (obj->flags & OBJ_PLAYER) {
        ObjDef *def = ((PlayerCtl *) obj->ctl)->body.def;

        for (i = 0; i < def->numParts; i++) {
            def->parts[i].touched = 0;
        }
    }
}
#endif

/* Con OBJ2_DISARMS las piezas que golpean (clases 5, 6 y 9) dejan de hacerlo (8). Tras dar un golpe. */
void Obj_DisarmParts(Obj *obj) {
    if (obj->flags2 & OBJ2_DISARMS) {
        s32 i;

        for (i = 0; i < obj->numParts; i++) {
            s32 kind = obj->parts[i].kind;

            if (IS_HIT_PART(kind)) {
                obj->parts[i].kind = PART_SPENT;
            }
        }
    }
}

/* Caja de choque del objeto a partir de dos esquinas, con un margen opcional en el eje más estrecho. */
void Obj_SetBoxFromPoints(Obj *obj, SVECTOR *av, SVECTOR *bv, s32 pad) {
    SVECTOR d;
    SVECTOR lo;
    SVECTOR hi;
    BoxPlane box[6] = {
        {1, 0, -0x7FFF, 0, 0, 0x3D, 0x3C, 0, 0},
        {2, 0, 0x7FFF, 0, 0, 0, 0, 0x3E, 0x3C},
        {2, -0x7FFF, 0, 0, 0, 0, 0, 0x33, 0x33},
        {2, 0x7FFF, 0, 0, 0, 0, 0, 0x33, 0x33},
        {2, 0, 0, -0x7FFF, 0, 0, 0, 0xF, 0xF},
        {2, 0, 0, 0x7FFF, 0, 0, 0, 0xF, 0xF},
    };
    SVECTOR *a;
    SVECTOR *b;
    s32 i;

    a = av;
    b = bv;
    obj->numPlanes = 6;
    setVector(&d, abs(b->vx - a->vx), abs(b->vy - a->vy), abs(b->vz - a->vz));
    /* Con margen, se ensancha el eje horizontal más estrecho (X o Z) por igual a los dos lados; si miden lo mismo,
       ninguno. */
    if (pad != -1) {
        lo = *a;
        a = &lo;
        hi = *b;
        b = &hi;
        if (d.vx < d.vz) {
            d.vx += pad;
            lo.vx -= pad >> 1;
            hi.vx += pad >> 1;
        } else if (d.vx != d.vz) {
            d.vz += pad;
            a->vz -= pad >> 1;
            b->vz += pad >> 1;
        }
    }
    /* Esfera aproximada de la caja (radio: la mitad del lado mayor más 15, que en una caja casi
       cúbica no cubre las esquinas) y los seis planos a
       la distancia de cada esquina: la cara de arriba (PLANE_FLOOR, se puede estar encima), la de abajo (PLANE_WALL) y
       los cuatro lados. La función no devuelve nada. */
    obj->boundRadius = (inl_Max3(d.vx, d.vy, d.vz) + 0x1E) >> 1;
    setVector(&obj->boundLocal, a->vx + (d.vx >> 1), a->vy + (d.vy >> 1), a->vz + (d.vz >> 1));
    for (i = 0; i < 6; i++) {
        obj->planes[i] = box[i];
    }
    obj->planes[0].d = abs(a->vy) - 1;
    obj->planes[1].d = abs(b->vy) - 1;
    obj->planes[2].d = abs(a->vx) - 1;
    obj->planes[3].d = abs(b->vx) - 1;
    obj->planes[4].d = abs(a->vz) - 1;
    obj->planes[5].d = abs(b->vz) - 1;
    obj->boxLo = *a;
    obj->boxHi = *b;
}

/* Resta salud si el objeto no es invulnerable (`invulnFrames`), ×4 si el causante es un jugador con PL_CHEAT_DAMAGE; al
   llegar a 0 marca la muerte en flags y en state (y, si el muerto no es un jugador y lleva OBJ2_COUNTS_KILL, una baja
   para el jugador, por el arma del causante: Player_AddKills). Al jugador le muestra de dónde vino (HitIndicator_Show) y le cuenta el impacto recibido; un perro, objeto o blanco alcanzado por un
   proyectil con arma (`shotWeapon`) cuenta un acierto del jugador, una vez por proyectil (OBJ2_HIT_COUNTED). */
#ifndef LEVEL2P
void Obj_Hurt(Obj *obj, s32 damage, Obj *other, s32 unused) {
#ifdef PORT
    /* Sin causante (la caída al vacío, Player_Update) se leía la RAM baja de la consola: aquí, un objeto a cero. */
    Obj noCause;

    if (other == NULL) {
        memset(&noCause, 0, sizeof(noCause));
        other = &noCause;
    }
#endif
    if (obj->invulnFrames <= 0) {
        s32 left;
        s32 f;

        if ((other->flags & OBJ_PLAYER) && (((PlayerCtl *) other->ctl)->flags & PL_CHEAT_DAMAGE)) {
            damage *= 4;
        }
        /* A cero: muerto (un no jugador que cuenta como baja la suma al jugador, por el arma del causante). */
        left = obj->health - damage;
        obj->health = left;
        if (left <= 0) {
            s32 flags = obj->flags;

            if ((flags & (OBJ_PLAYER | OBJ_DEAD)) != OBJ_DEAD) {
                if (!(flags & OBJ_PLAYER) && (obj->flags2 & OBJ2_COUNTS_KILL)) {
                    Player_AddKills(other, 1);
                }
                obj->state |= ST_DIED;
                obj->flags |= OBJ_DEAD;
            }
            obj->health = 0;
        }
        /* Al jugador, el indicador de dónde vino el golpe; un perro o un objeto alcanzado por un proyectil de
           jugador cuenta un acierto, una vez por proyectil. */
        f = obj->flags;
        if (f & OBJ_PLAYER) {
            HitIndicator_Show(obj, other);
            Player_CountHitTaken(obj);
            return;
        }
        if ((f & (OBJ_DOG | OBJ_PROP | OBJ_TARGET)) && !(other->flags & OBJ_PLAYER) &&
            !(other->flags2 & OBJ2_HIT_COUNTED) && (other->shotWeapon != -1)) {
            Player_CountHit(g_pPlayerObj);
            other->flags2 = (other->flags2 | OBJ2_HIT_COUNTED);
        }
    }
}
#else
/* En LEVEL2P: el daño sube o baja con los potenciadores del jugador causante (él mismo, o el dueño de lo que lleva
   OBJ2_PLAYER1/2); con un causante OBJ2_PLAYER1/2, la muerte del otro jugador le suma una baja y la suya propia le
   quita una, y si además lleva OBJ_HIT_COUNTED cuenta un acierto a ese jugador cuando el herido no es él. */
void Obj_Hurt(Obj *obj, s32 dmg, Obj *other, s32 unused) {
    Obj *shooter;
#ifdef PORT
    Obj noCause; /* sin causante (la caída al vacío): en la consola se leía la RAM baja */

    if (other == NULL) {
        memset(&noCause, 0, sizeof(noCause));
        other = &noCause;
    }
#endif

    if (obj->invulnFrames > 0) {
        return;
    }
    shooter = NULL;
    if (other->flags & OBJ_PLAYER) {
        shooter = other;
    } else if (other->flags2 & OBJ2_PLAYER1) {
        shooter = g_pPlayerObj;
    } else if (other->flags2 & OBJ2_PLAYER2) {
        shooter = g_pPlayerObj2;
    }
    if (shooter != NULL) {
        PlayerCtl *ctl;

        ctl = shooter->ctl;
        if (ctl->powerFlags & POWER_BIT(POWER_DAMAGE_UP)) {
            dmg <<= ctl->damageUpShift;
        }
        if (ctl->powerFlags & POWER_BIT(POWER_DAMAGE_DOWN)) {
            dmg >>= ctl->damageDownShift;
        }
    }
    obj->health -= dmg;
    if (obj->health <= 0) {
        if (!(obj->flags & OBJ_DEAD)) {
            if (other != NULL) {
                if (other->flags2 & OBJ2_PLAYER1) {
                    if (obj == g_pPlayerObj) {
                        Player_AddKills(obj, -1);
                    } else if (obj == g_pPlayerObj2) {
                        Player_AddKills(g_pPlayerObj, 1);
                    }
                } else if (other->flags2 & OBJ2_PLAYER2) {
                    if (obj == g_pPlayerObj) {
                        Player_AddKills(g_pPlayerObj2, 1);
                    } else if (obj == g_pPlayerObj2) {
                        Player_AddKills(obj, -1);
                    }
                }
            }
            obj->state |= ST_DIED;
            obj->flags |= OBJ_DEAD;
        }
        obj->health = 0;
    }
    if (other != NULL && (other->flags & OBJ_HIT_COUNTED)) {
        if ((other->flags2 & OBJ2_PLAYER1) && obj != g_pPlayerObj) {
            Player_CountHit(g_pPlayerObj);
        } else if ((other->flags2 & OBJ2_PLAYER2) && obj != g_pPlayerObj2) {
            Player_CountHit(g_pPlayerObj2);
        }
    }
}
#endif

/* Gira un vector al espacio local del objeto (los ángulos del objeto negados, en el mismo orden YXZ: la inversa exacta
   solo si gira en un eje). */
void Obj_DirToLocal(Obj *obj, SVECTOR *vec, SVECTOR *out) {
    SVECTOR rot;
    VECTOR v;
    MATRIX m;

    setVector(&rot, -(obj->rot.x >> 16), -(obj->rot.y >> 16), -(obj->rot.z >> 16));
    RotMatrixYXZ(&rot, &m);
    gte_SetRotMatrix(&m);
    gte_ldv0(vec);
    gte_rtv0();
    gte_stlvnl(&v);
    copyVector(out, &v);
}

/* Pasa tres puntos al espacio local del objeto. */
void Obj_PointsToLocal(Obj *obj, SVECTOR *a, SVECTOR *oa, SVECTOR *b, SVECTOR *ob, SVECTOR *c, SVECTOR *oc) {
    SVECTOR sv;
    VECTOR v;
    MATRIX m;

    setVector(&sv, -(obj->rot.x >> 16), -(obj->rot.y >> 16), -(obj->rot.z >> 16));
    RotMatrixYXZ(&sv, &m);
    gte_SetRotMatrix(&m);
    setVector(&sv, a->vx - (obj->pos.x >> 16), a->vy - (obj->pos.y >> 16), a->vz - (obj->pos.z >> 16));
    gte_ldv0(&sv);
    gte_rtv0();
    gte_stlvnl(&v);
    copyVector(oa, &v);
    setVector(&sv, b->vx - (obj->pos.x >> 16), b->vy - (obj->pos.y >> 16), b->vz - (obj->pos.z >> 16));
    gte_ldv0(&sv);
    gte_rtv0();
    gte_stlvnl(&v);
    copyVector(ob, &v);
    setVector(&sv, c->vx - (obj->pos.x >> 16), c->vy - (obj->pos.y >> 16), c->vz - (obj->pos.z >> 16));
    gte_ldv0(&sv);
    gte_rtv0();
    gte_stlvnl(&v);
    copyVector(oc, &v);
}

/* El producto escalar de dos puntos (las filas 0 y 2 de la matriz del GTE) por la normal de un plano: quedan en MAC1 y
   MAC3. */
static inline void inl_DotRows(SVECTOR *a, SVECTOR *b, SVECTOR *n) {
    gte_dotrows02(a, b, n);
}

/* Guarda MAC1 en `p`. */
static inline void inl_StMac1(s32 *p) {
    gte_mfc2_nop(*p, 25);
}

/* Guarda MAC3 en `p`. */
static inline void inl_StMac3(s32 *p) {
    gte_mfc2_nop(*p, 27);
}

/* out = d * t (4.12). */
static inline void inl_ScaleSV(s32 t, SVECTOR *d, SVECTOR *out) {
    gte_lddp_n(t);
    gte_ldsv(d);
    gte_gpf12();
    gte_stsv(out);
}

/* Corta el segmento p0-p1 con la caja de choque de `obj`: 1 si la corta, con el punto y la normal del plano más cercano a
   p0 (en coordenadas del mundo), sus banderas y la distancia. Un plano solo cuenta donde el punto queda por dentro de
   los demás que lo limitan (insideMask | nearMask). */
s32 Obj_TraceLine(SVECTOR *p0, SVECTOR *p1, Obj *obj, s32 *dist, SVECTOR *out, SVECTOR *nrm, s32 *outflags) {
    SVECTOR from;
    SVECTOR to;
    SVECTOR dir;
    SVECTOR at;
    s32 side[16][2];
    VECTOR v;
    s32 dotFrom;
    s32 dotTo;
    BoxPlane *planes;
    SVECTOR *pFrom;
    s32 i;
    s32 bit;
    s16 comp;
    s16 y;
    s32 crossed = 0;
    s32 hit = 0;

    *dist = 0x7FFFFFFF;
    planes = obj->planes;
    /* Los extremos, en los ejes de la caja; lado de cada extremo respecto a cada plano y qué planos cruza el
       segmento. */
    Obj_PointsToLocal(obj, p0, &from, p1, &to, &dir, &dir);
    pFrom = &from;
    comp = from.vx;
    dir.vx = to.vx - comp;
    comp = pFrom->vy;
    y = to.vy - comp;
    dir.vz = to.vz - pFrom->vz;
    dir.vy = y;
    i = 0;
    WHILE(i < obj->numPlanes) {
        inl_DotRows(&from, &to, (SVECTOR *) &planes[i].nx);
        inl_StMac1(&dotFrom);
        inl_StMac3(&dotTo);
        side[i][0] = (dotFrom >> 15) - planes[i].d;
        side[i][1] = (dotTo >> 15) - planes[i].d;
        if ((side[i][0] ^ side[i][1]) < 0) {
            bit = 1;
            bit <<= i;
            crossed |= bit;
        }
        i++;
    }
    i = 0;
    /* Planos de suelo o pared cruzados desde fuera: el punto de corte, si está por dentro de los planos vecinos y es
       el más cercano a p0. */
    for (;; i++) {
        s32 j;
        s32 enter;

        if (i >= obj->numPlanes) {
            break;
        }
        if (!(planes[i].flags & (PLANE_FLOOR | PLANE_WALL))) {
            continue;
        }
        bit = 1 << i;
        if (!(crossed & bit) || side[i][0] < 0) {
            continue;
        }
        enter = abs(side[i][0]);
        if (enter >= *dist) {
            continue;
        }
        inl_ScaleSV((enter << 12) / (enter + abs(side[i][1])), &dir, &at);
        at.vx += from.vx;
        at.vy += from.vy;
        at.vz += from.vz;
        j = 0;
        WHILE(j < obj->numPlanes) {
            if (i != j) {
                s32 bit2 = 1 << j;

                if ((planes[i].insideMask & bit2) || (planes[i].nearMask & bit2)) {
                    if ((inl_DotRow((SVECTOR *) &planes[j].nx, &at) >> 15) - planes[j].d >= 0) {
                        break;
                    }
                }
            }
            j++;
        }
        if (j < obj->numPlanes) {
            continue;
        }
        *dist = abs(side[i][0]);
        *out = at;
        *nrm = *(SVECTOR *) &planes[i].nx;
        hit = 1;
        *outflags = planes[i].flags;
    }
    /* De vuelta al mundo el punto y la normal. */
    if (hit) {
        gte_SetRotMatrix(&obj->m);
        gte_SetTransMatrix(&obj->m);
        gte_ldv0(out);
        gte_rt();
        gte_stlvnl(&v);
        gte_ldv0(nrm);
        gte_rtv0();
        copyVector(out, &v);
        gte_stlvnl(&v);
        copyVector(nrm, &v);
    }
    return hit;
}

/* Parte entera de un vector 16.16. */
static __inline__ void inl_ToSV16(SVECTOR *s, VECTOR *v) {
    s32 y;
    s32 z;

    y = v->vy;
    z = v->vz;
    setVector(s, v->vx >> 16, y >> 16, z >> 16);
}

/* Corta el movimiento del fotograma de un objeto con los planos de colisión de otro. */
s32 Obj_TraceMove(Obj *obj, Obj *other, s32 *dist, SVECTOR *out, SVECTOR *normal, s32 *outFlags) {
    s32 r = 0;

    if ((other->numPlanes) != 0 && !(obj->rideFlags & RIDE_ON)) {
        SVECTOR from;
        SVECTOR to;

        inl_ToSV16(&from, (VECTOR *) &obj->prevPos);
        inl_ToSV16(&to, (VECTOR *) &obj->pos);
        r = Obj_TraceLine(&from, &to, other, dist, out, normal, outFlags);
    }
    return r;
}

/* Choque de `obj` (un cilindro de radio boundRadius/wallRadius) con la caja de planos de `other`. Suelo (flags & 1): lo
deja encima y lo engancha a `other` (devuelve 1 si estaba en el aire). Pared (flags & 2, y solo si se mueve o con
`force`): si penetra, lo saca lo que penetra vaya hacia donde vaya; si además va hacia ella, lo para, marca el golpe y
devuelve 2, con la normal en el mundo en *outn. Con `force` no lo mueve, pero lo para y avisa aunque no penetre ni vaya
hacia ella. Los bits se suman: puede devolver 3. */
s32 Obj_Collide(Obj *obj, Obj *other, SVECTOR *outn, s32 force) {
    SVECTOR center;
    SVECTOR feet;
    SVECTOR head;
    SVECTOR vel;
    s32 distCenter[16];
    s32 distEnd[16];
    s32 bit;
    s32 close = 0;
    s32 behind = 0;
    s32 near = 0;
    s32 ret = 0;

    if (other->numPlanes != 0) {
        s32 y;
        BoxPlane *planes = other->planes;

        /* Centro, pies y cabeza del objeto, y su velocidad del fotograma (la de la animación más la propia, o lo que
           se movió), en el espacio de `other`. */
        feet.vx = head.vx = center.vx = obj->bound.vx;
        y = obj->pos.y >> 16;
        feet.vy = y;
        center.vy = obj->bound.vy;
        head.vy = y - (obj->height >> 16);
        feet.vz = head.vz = center.vz = obj->bound.vz;
        vel.vx = obj->animStepX + (obj->vel.x >> 16);
        vel.vy = obj->animStepY + (obj->vel.y >> 16);
        vel.vz = obj->animStepZ + ((obj->speed + obj->vel.z) >> 16);
        Obj_PointsToLocal(other, &center, &center, &feet, &feet, &head, &head);
        if (vel.vx == 0 && vel.vy == 0 && vel.vz == 0) {
            vel.vx = (obj->pos.x >> 16) - (obj->prevPos.x >> 16);
            vel.vy = (obj->pos.y >> 16) - (obj->prevPos.y >> 16);
            vel.vz = (obj->pos.z >> 16) - (obj->prevPos.z >> 16);
        } else {
            if (obj->flags & OBJ_PLAYER) {
                { /* con un bloque más, gcc deja libre su pila para las otras ramas (en cc1plus, sin él) */
                    MATRIX m;
                    VECTOR rot;

                    setVector(&rot, 0, obj->rot.y, obj->rot.z);
                    Matrix_FromPosRotScale(&obj->pos, (Vec3 *) &rot, &obj->scale, &m);
                    gte_SetRotMatrix(&m);
                    gte_SetTransMatrix(&m);
                }
            } else {
                gte_SetRotMatrix(&obj->m);
                gte_SetTransMatrix(&obj->m);
            }
            gte_ldv0(&vel);
            gte_rtv0();
            gte_stsv(&vel);
        }
        Obj_DirToLocal(other, &vel, &vel);
        if (!(obj->rideFlags & RIDE_ON)) {
            s32 i = 0;

            /* Por plano: la distancia del centro y la del extremo que mira al plano (pies o cabeza). `behind`, el
               centro está detrás; `close`, lo toca o lo cruzará; `near`, el extremo está dentro de wallRadius. */
            WHILE(i < other->numPlanes) {
                distCenter[i] = (inl_DotPlane((SVECTOR *) &planes[i].nx, &center) >> 15) - planes[i].d;
                if (planes[i].ny < 0) {
                    distEnd[i] = (inl_DotPlane((SVECTOR *) &planes[i].nx, &feet) >> 15) - planes[i].d;
                } else {
                    distEnd[i] = (inl_DotPlane((SVECTOR *) &planes[i].nx, &head) >> 15) - planes[i].d;
                }
                if (distCenter[i] < 0) {
                    close |= 1 << i;
                    behind |= 1 << i;
                } else if (obj->boundRadius >= distCenter[i] || distCenter[i] - inl_Dist(&vel) <= 0) {
                    close |= 1 << i;
                }
                if (obj->wallRadius >= distEnd[i]) {
                    near |= 1 << i;
                }
                i++;
            }
            i = 0;
            /* Un plano cuenta si las máscaras del plano casan con los otros (el objeto está en su cara de la caja):
               suelo, se posa en él a la altura del plano; pared, lo saca lo que penetra y, si iba hacia ella, para y
               avisa (o daña si el plano hace daño). */
            WHILE(i < other->numPlanes) {
                if (obj->vel.y >= 0 && (planes[i].flags & PLANE_FLOOR) && (close & (bit = 1 << i)) &&
                    (behind & planes[i].insideMask) == planes[i].insideVal &&
                    (close & planes[i].nearMask) == planes[i].nearVal) {
                    SVECTOR *n = (SVECTOR *) &planes[i].nx;

                    obj->pos.y = other->pos.y + ((((n->pad << 15) - (n->vx * center.vx + n->vz * center.vz)) / n->vy) << 16);
                    other->rideFlags |= RIDE_CARRIES;
                    obj->vel.y = 0;
                    obj->rideFlags |= RIDE_ON;
                    Handle_Set(&obj->hParent, other);
                    obj->rideFlags |= RIDE_JUST_ON;
                    if (obj->onGround == 0) {
                        ret |= COLL_FLOOR;
                    }
                    obj->onGround = 1;
                }
                if ((force != 0 || ((u16) vel.vx | (u16) vel.vy | (u16) vel.vz) != 0) &&
                    (planes[i].flags & PLANE_WALL) && (close & (bit = 1 << i)) && distCenter[i] >= 0 &&
                    (behind & planes[i].insideMask) == planes[i].insideVal &&
                    (close & planes[i].nearMask) == planes[i].nearVal &&
                    (near & planes[i].nearMask) == (close & planes[i].nearMask)) {
                    s32 pen;

                    MATCH_NOP(); /* macro vacía del original (BC2): sin ella cambia el reparto de toda la función */
                    pen = distCenter[i]; /* sobrescrito: la distancia que vale es la del otro extremo */
                    pen = obj->wallRadius - distEnd[i];
                    if ((pen > 0 || force != 0) && center.vy >= other->boxLo.vy) {
                        SVECTOR push;
                        VECTOR out;
                        VECTOR newPos;

                        push.vx = (planes[i].nx * pen * 2 + 0x8000) >> 16;
                        push.vy = 0;
                        push.vz = (planes[i].nz * pen * 2 + 0x8000) >> 16;
                        gte_SetRotMatrix(&other->m);
                        gte_ldv0(&push);
                        gte_rtv0();
                        push.vx = (-planes[i].nx * obj->wallRadius * 2 + 0x8000) >> 16;
                        push.vz = (-planes[i].nz * obj->wallRadius * 2 + 0x8000) >> 16;
                        gte_stlvnl(&out);
                        gte_ldv0(&push);
                        gte_rtv0();
                        if (force == 0) {
                            obj->pos.x += out.vx << 16;
                            obj->pos.z += out.vz << 16;
                        }
                        gte_stlvnl(&out);
                        newPos.vx = obj->pos.x + (out.vx << 16);
                        newPos.vy = obj->pos.y - (obj->height >> 1);
                        newPos.vz = obj->pos.z + (out.vz << 16);
                        if (force != 0 || inl_DotSV(&vel, (SVECTOR *) &planes[i].nx) < 0) {
                            if (!(planes[i].flags & PLANE_HURTS)) {
                                obj->state |= ST_HIT_WALL;
                            } else {
                                obj->state |= ST_HIT_FRONT;
                                if (obj->invulnFrames <= 0 && (obj->flags & (OBJ_PLAYER | OBJ_ACTOR))) {
                                    Obj_Hurt(obj, other->damage, other, -1);
                                }
                            }
                            if (planes[i].ny > 0 && obj->vel.y <= 0) {
                                if (obj->onGround == 0) {
                                    obj->move.y += (planes[i].ny * pen * 2 + 0x8000) & 0xFFFF0000;
                                }
                                obj->vel.y = 0;
                                other->rideFlags |= RIDE_PUSHED;
                            }
                            ret |= COLL_WALL;
                            obj->speed = 0;
                            obj->vel.x = 0;
                            obj->vel.z = 0;
                            gte_SetRotMatrix(&other->m);
                            gte_ldv0(&planes[i].nx);
                            gte_rtv0();
                            gte_stsv(outn);
                        }
                    }
                }
                i++;
            }
        }
    }
    return ret;
}

/* 1 si el vector de un punto a otro apunta hacia donde mira el objeto. */
s32 Obj_FacesAlong(Obj *obj, SVECTOR *from, SVECTOR *to) {
    s16 m[4];
    s16 v[4];
    s32 r;

    m[0] = obj->m.m[0][2];
    m[1] = obj->m.m[1][2];
    m[2] = obj->m.m[2][2];
    v[0] = to->vx - from->vx;
    v[1] = to->vy - from->vy;
    v[2] = to->vz - from->vz;
    gte_dotrow0(m, v);
    gte_mfc2(r, 25);
    return r > 0;
}

/* Daño según la zona golpeada. */
static inline s32 inl_ScaleDamage(s32 dmg, s32 zone) {
    switch (zone) {
    case PART_DOUBLE:
        dmg *= 2;
        break;
    case PART_FOURFOLD:
        dmg *= 4;
        break;
    case PART_NORMAL:
        break;
    case PART_FATAL:
        dmg = 0x7FFFFFFF;
        break;
    case PART_THREE_QUARTER:
        dmg = (dmg >> 1) + (dmg >> 2);
        break;
    case PART_HALF:
        dmg >>= 1;
        break;
    case PART_QUARTER:
        dmg >>= 2;
        break;
    }
    return dmg;
}

/* onDamage genérico: daño según la pieza del causante y la golpeada, blindaje y Obj_Hurt. */
s32 Obj_DefaultOnDamage(Obj *obj, s32 hit, Obj *src, s32 part) {
    ObjPart *h;
    s32 dmg;
    s32 dy;
    s32 d;
    SVECTOR a;
    SVECTOR b;
    ObjPart *s = NULL;
    s32 byPart = 0;

    if (hit < 0) {
        return 0;
    }
#ifndef LEVEL2P
    h = hit + obj->parts;
#else
    if (part < 0 && (obj->flags & OBJ_PLAYER)) {
        h = ((PlayerCtl *) obj->ctl)->body.def->parts + hit;
    } else {
        h = hit + obj->parts;
    }
#endif
    /* Daño: el del causante, o el de su pieza que golpea; escalado por la zona golpeada. */
    if (part < 0) {
        dmg = src->damage;
    } else {
        s32 kind;

        s = part + src->parts;
        kind = s->kind;
        if (IS_HIT_PART(kind)) {
            dmg = s->damage;
        } else {
            dmg = 0;
        }
    }
#ifndef LEVEL2P
    dmg = inl_ScaleDamage(dmg, h->kind);
#else
    d = dmg;
    if (dmg != 0) {
        if ((obj->flags & OBJ_PLAYER) && (((PlayerCtl *) obj->ctl)->powerFlags & POWER_BIT(POWER_ACHILLES))) {
            /* Potenciador «ACH»: daño 1, salvo en la zona 0x200 (el doble del daño sin escalar por
               la pieza) si no es una explosión. */
            d = 1;
            if ((h->zoneMask & 0x200) && src->type != TYPE_EXPLOSION) {
                d = dmg * 2;
            }
        } else {
            d = inl_ScaleDamage(d, h->kind);
        }
        dmg = d;
    }
#endif
    if (part < 0) {
        /* Sin pieza (un disparo): golpe de frente o por la espalda según de dónde vino. */
        a.vx = src->prevPos.x >> 16;
        a.vy = src->prevPos.y >> 16;
        a.vz = src->prevPos.z >> 16;
        b.vx = h->pos.vx;
        b.vy = h->pos.vy;
        b.vz = h->pos.vz;
        if (Obj_FacesAlong(obj, &b, &a) != 0) {
            obj->state |= ST_HIT_FRONT;
        } else {
            obj->state |= ST_HIT_BACK;
        }
        Obj_Hurt(obj, dmg, src, -1);
        return 1;
    }
    /* Pieza contra pieza: una ya gastada solo cuenta con el tipo 0x1B. */
    if (s->kind == PART_SPENT || h->kind == PART_SPENT) {
        s32 x = obj->type == 0x1B; /* uno de los dos es de tipo 0x1B */
        s32 y = src->type == 0x1B;
        if (!x && !y) {
            return 0;
        }
    }
    dy = (obj->pos.y - src->pos.y) >> 16;
    a.vx = s->pos.vx;
    a.vy = s->pos.vy;
    a.vz = s->pos.vz;
    b.vx = h->pos.vx;
    b.vy = h->pos.vy;
    b.vz = h->pos.vz;
    /* Si la pieza del causante golpea: marca en `obj` el lado del golpe (y la pieza que golpeó) y en `src`
       ST_LANDED_HIT, y las piezas que golpean del causante quedan desarmadas (Obj_DisarmParts, con OBJ2_DISARMS);
       Obj_Hurt recibe luego el índice de la pieza golpeada, pero no lo usa. Si no golpea y la golpeada tampoco,
       ST_TOUCHED_*. */
    if (Obj_FacesAlong(obj, &b, &a) == 0) {
        if (IS_HIT_PART(s->kind)) {
            src->state |= ST_LANDED_HIT;
            switch (s->kind) {
            case PART_HIT9:
                obj->state |= ST_HIT_PART9 | ST_HIT_BACK;
                break;
            case PART_HIT5:
                obj->state |= ST_HIT_BACK;
                break;
            case PART_HIT6:
                obj->state |= ST_HIT_PART6 | ST_HIT_BACK;
                break;
            }
            Obj_DisarmParts(src);
            byPart = 1;
        } else if (!IS_HIT_PART(h->kind)) {
            obj->state |= ST_TOUCHED_BACK;
        }
    } else {
        if (IS_HIT_PART(s->kind)) {
            src->state |= ST_LANDED_HIT;
            switch (s->kind) {
            case PART_HIT9:
                obj->state |= ST_HIT_PART9 | ST_HIT_FRONT;
                break;
            case PART_HIT5:
                obj->state |= ST_HIT_FRONT;
                break;
            case PART_HIT6:
                obj->state |= ST_HIT_PART6 | ST_HIT_FRONT;
                break;
            }
            Obj_DisarmParts(src);
            byPart = 1;
        } else if (!IS_HIT_PART(h->kind)) {
            obj->state |= ST_TOUCHED_FRONT;
        }
    }
    if (dy > 0 && IS_HIT_PART(s->kind)) {
        obj->state |= ST_HIT_ABOVE;
    }
    if (dy < 0 && IS_HIT_PART(s->kind)) {
        obj->state |= ST_HIT_BELOW;
    }
    if (byPart) {
        if (dmg != 0) {
            Obj_Hurt(obj, dmg, src, hit);
        }
    } else if (dmg != 0) {
        Obj_Hurt(obj, dmg, src, -1);
    }
    return 1;
}

/* Cambia la clase, el radio y el daño de las piezas de la máscara: un valor positivo se pone, uno negativo devuelve el
 * inicial y 0 no lo toca. */
void Obj_SetPartKinds(Obj *obj, s32 zoneMask, s32 kind, s32 newRadius, s32 damage) {
    s32 i;

    for (i = 0; i < obj->numParts; i++) {
        if (obj->parts[i].zoneMask & zoneMask) {
            if (kind > 0) {
                obj->parts[i].kind = kind;
            } else if (kind < 0) {
                obj->parts[i].kind = obj->parts[i].baseKind;
            }
            if (damage > 0) {
                obj->parts[i].damage = damage;
            } else if (damage < 0) {
                obj->parts[i].damage = obj->parts[i].baseDamage;
            }
            if (newRadius > 0) {
                obj->parts[i].radius = newRadius;
                obj->parts[i].radiusSq = newRadius * newRadius;
            } else if (newRadius < 0) {
                obj->parts[i].radius = obj->parts[i].baseRadius;
                obj->parts[i].radiusSq = obj->parts[i].radius * obj->parts[i].radius;
            }
        }
    }

}

/* Rayo contra las piezas de un objeto: marca todas las esferas que corta pos + dir (las que tengan d² - r² <= `maxSq`,
   con d la distancia del origen al centro) y devuelve en `out` la primera por orden de pieza, no la más cercana. */
s32 Obj_RayParts(VECTOR *pos, SVECTOR *dir, s32 maxSq, Obj *obj, s32 *out) {
    SVECTOR s;
    SVECTOR ds;
    VECTOR d;
    s32 i;
#ifdef LEVEL2P
    ObjPart *parts;
    u16 cnt;
#endif
    s32 x;
    s32 y;
    s32 z;
    s32 found = 0;
#ifndef LEVEL2P
    ObjPart *parts = obj->parts;
    u16 cnt = obj->numParts;

#else

    if (obj->flags & OBJ_PLAYER) {
        ObjDef *def = ((PlayerCtl *) obj->ctl)->body.def;

        parts = def->parts;
        cnt = def->numParts;
    } else {
        parts = obj->parts;
        cnt = obj->numParts;
    }
#endif
    setVector(&s, pos->vx >> 16, pos->vy >> 16, pos->vz >> 16);
    i = 0;
    WHILE(i < cnt) {
        ObjPart *part;

        part = &parts[i];
        if (part->kind != PART_OFF) {
            s32 t;
            VECTOR *p = &part->pos;

            ds.vx = d.vx = p->vx - s.vx;
            ds.vy = d.vy = p->vy - s.vy;
            ds.vz = d.vz = p->vz - s.vz;
            gte_ldlvl(&d);
            gte_sqr0();
            t = part->radiusSq;
            gte_stmac(x, y, z);
            t = x + y + z - t;
            /* El origen del rayo ya está dentro de la esfera. */
            if (t <= 0) {
                part->touched = 1;
                obj->partHitDepth = t;
                if (!found) {
                    found = 1;
                    *out = i;
                }
            } else {
                SVECTOR *q = &ds;

                /* Si no, solo si la pieza está por delante (producto escalar positivo) y d² - r² <= maxSq:
                   distancia al cuadrado del centro al rayo (producto vectorial) contra el radio. */
                gte_ldsvrtrow0(q);
                gte_ldsv(dir);
                gte_rtir_sf0();
                gte_mfc2_nop(x, 25);
                if (x > 0 && t <= maxSq) {
                    gte_ldopv1SV(q);
                    gte_ldopv2SV(dir);
                    gte_op12();
                    gte_stsv(q);
                    gte_ldsv(q);
                    gte_sqr0();
                    t = part->radiusSq;
                    gte_stmac(x, y, z);
                    if (t >= x + y + z) {
                        part->touched = 1;
                        obj->partHitDepth = t;
                        if (!found) {
                            found = 1;
                            *out = i;
                        }
                    }
                }
            }
        }
        i++;
    }
    return found;
}

/* Obj_RayParts desde la posición del fotograma anterior (Obj.prevPos) de `obj` contra las piezas de `other`. */
s32 Obj_RayPartsFromPrev(Obj *obj, SVECTOR *dir, s32 maxSq, Obj *other, s32 *out) {
    return Obj_RayParts((VECTOR *) &obj->prevPos, dir, maxSq, other, out);
}

/* Marca (`touched`) las piezas de todas las parejas de dos objetos cuyas esferas se tocan (sin las PART_OFF); devuelve
   si hubo alguna, con la primera pareja en *out1/*out2, y deja en partHitDepth de los dos la medida de la última. */
s32 Obj_PartsTouch(Obj *obj, s32 *out1, Obj *other, s32 *out2) {
    s32 found = 0;
    s32 i;
    s32 j;

    for (i = 0; i < obj->numParts; i++) {
        VECTOR *p;
        s32 radius;
        ObjPart *e = ELEM(obj->parts, i);

        if (e->kind == PART_OFF) {
            continue;
        }
        radius = e->radius;
        p = &e->pos;
        for (j = 0; j < other->numParts; j++) {
            VECTOR *q;
            s32 x;
            s32 y;
            s32 z;
            s32 r;
            ObjPart *f = ELEM(other->parts, j);

            if (f->kind == PART_OFF) {
                continue;
            }
            q = &f->pos;
            x = q->vx - p->vx;
            y = q->vy - p->vy;
            z = q->vz - p->vz;
            gte_sqr_r(x, y, z);
            r = radius + f->radius;
            r *= r;
            gte_stmac(x, y, z);
            r -= x + y + z;
            if (r > 0) {
                obj->parts[i].touched = 1;
                other->parts[j].touched = 1;
                obj->partHitDepth = r;
                other->partHitDepth = r;
                if (!found) {
                    found = 1;
                    *out1 = i;
                    *out2 = j;
                }
            }
        }
    }
    return found;
}

/* 1 si las esferas de límites de dos objetos se tocan. */
s32 Obj_BoundsTouch(Obj *obj, Obj *other) {
    s32 ret = 0;
    s32 x;
    s32 y;
    s32 z;
    s32 r;

    if ((other->boundRadius) == 0 || (obj->boundRadius) == 0) {
        return 0;
    }
    x = other->bound.vx - (obj->bound.vx);
    y = other->bound.vy - (obj->bound.vy);
    z = other->bound.vz - (obj->bound.vz);
    gte_sqr_r(x, y, z);
    r = other->boundRadius + obj->boundRadius;
    r *= r;
    gte_stmac(x, y, z);
    if (r - (x + y + z) > 0) {
        ret = 1;
    }
    return ret;
}

/* Corta la recta que pasa por `pos` en la dirección `dir` (delante o detrás) con la esfera de `obj`; deja la distancia
   en `dist`. */
s32 Obj_TraceSphere(VECTOR *pos, Obj *obj, SVECTOR *dir, s32 *dist) {
    s32 ret = 0;

    if (obj->boundRadius != 0)
    {
        SVECTOR a;
        SVECTOR s;
        SVECTOR b;
        VECTOR d;
        s32 boundRadius;
        s32 x;
        s32 y;
        s32 z;

        setVector(&a, pos->vx >> 16, pos->vy >> 16, pos->vz >> 16);
        copyVector(&b, &obj->bound);
        /* Distancia al cuadrado del centro de la esfera a la recta (producto vectorial con la dirección unitaria)
           contra el radio; no mira si la esfera está detrás. */
        s.vx = (d.vx = b.vx - a.vx);
        s.vy = (d.vy = b.vy - a.vy);
        s.vz = (d.vz = b.vz - a.vz);
        gte_ldopv1SV(&s);
        gte_ldopv2SV(dir);
        gte_op12();
        gte_stsv(&s);
        gte_ldsv(&s);
        gte_sqr0();
        boundRadius = obj->boundRadius;
        boundRadius *= boundRadius;
        gte_stmac(x, y, z);
        if (boundRadius >= ((x + y) + z))
        {
            ret = 1;
            /* Distancia aproximada al centro: el eje mayor más un cuarto de los otros dos. */
            if (dist != NULL)
            {
                {
                    s32 tt;
                    s32 ax = abs(d.vx);
                    s32 dist2 = ax;
                    s32 ay = abs(d.vy);
                    s32 az = abs(d.vz);

                    if (dist2 < ay)
                    {
                        tt = dist2;
                        ax = ay;
                        ay = tt;
                    }
                    if (ax < az)
                    {
                        tt = ax;
                        ax = az;
                        az = tt;
                    }
                    ay += az;
                    ax += ay >> 2;
                    *dist = ax;
                }
            }
        }
    }
    return ret;
}

/* Obj_TraceSphere desde la posición del fotograma anterior (Obj.prevPos) de `obj` contra la esfera de `other`. */
s32 Obj_TraceFromPrev(Obj *obj, Obj *other, SVECTOR *dir, s32 *dist) {
    return Obj_TraceSphere((VECTOR *) &obj->prevPos, other, dir, dist);
}

/* Caja (partsMin/partsMax) que encierra todas las piezas del objeto. */
void Obj_CalcPartsBox(Obj *obj) {
    s32 i = 0;

    setVec3(&obj->partsMin, 0x7FFF, 0x7FFF, 0x7FFF);
    setVec3(&obj->partsMax, -0x7FFF, -0x7FFF, -0x7FFF);
    WHILE(i < obj->numParts) {
        ObjPart *part;

        part = &obj->parts[i];
        obj->partsMin.x = inl_Min(obj->partsMin.x, part->pos.vx - (s16) part->radius);
        obj->partsMin.y = inl_Min(obj->partsMin.y, part->pos.vy - (s16) part->radius);
        obj->partsMin.z = inl_Min(obj->partsMin.z, part->pos.vz - (s16) part->radius);
        obj->partsMax.x = inl_Max(obj->partsMax.x, part->pos.vx + (s16) part->radius);
        obj->partsMax.y = inl_Max(obj->partsMax.y, part->pos.vy + (s16) part->radius);
        obj->partsMax.z = inl_Max(obj->partsMax.z, part->pos.vz + (s16) part->radius);
        i++;
    }
}

#ifndef PORTABLE
/* inl_QuatToMatrix con `qw` en un s16 y `ww` calculado de `w1`: el mismo código, pero la copia `qw = w1 >> 16`
   (`(s16)` deja una copia que combine no quita, porque `w1 >> 16` sigue vivo hasta `ww`) suma dos referencias a `qw`
   y local-alloc le da registro antes que a `w1`/`qz` (prioridad refs × log2(refs) / vida), como el original. Truco
   entero: con PORTABLE es inl_QuatToMatrix. */
static inline void inl_QuatToMatrixW(Quat *q, MATRIX *m) {
    s32 w0 = ((s32 *) q)[0];
    s32 w1 = ((s32 *) q)[1];
    s32 qx;
    s32 qy;
    s32 qz;
    s16 qw;
    s32 x2;
    s32 y2;
    s32 w2;
    s32 a;
    s32 b;
    s32 c;
    s32 t;
    s32 ww;
    s32 zz;

    qy = w0 >> 16;
    qx = (w0 << 16) >> 16;
    qw = w1 >> 16;
    qz = (w1 << 16) >> 16;
    gte_ctc2_n((qw << 16) | (qx & 0xFFFF), 0);
    gte_ctc2_2((qy << 16) | (qz & 0xFFFF), 1, 3);
    gte_ctc2_n((-qz & 0xFFFF) | (qw << 16), 2);
    gte_ctc2_n(-qx, 4);
    x2 = qx * 2;
    w2 = qw * 2;
    gte_ldv0_xy((qw << 17) | (x2 & 0xFFFF));
    y2 = qy * 2;
    gte_rtv0_n();
    ww = (w1 >> 16) * (w1 >> 16);
    t = y2 & 0xFFFF;
    gte_mfc2(a, 25);
    gte_mfc2(b, 26);
    gte_mfc2(c, 27);
    gte_ldv0_r(t, w2);
    a -= 0x1000;
    gte_rtv0_n();
    y2 = -y2 << 16;
    m->m[0][0] = a;
    m->m[1][0] = b;
    m->m[2][0] = c;
    gte_nop();
    gte_mfc2(c, 25);
    gte_mfc2(b, 26);
    gte_mfc2(w2, 27);
    zz = qz * qz;
    gte_ldv0_r(y2, x2);
    b -= 0x1000;
    t = ww >> 12;
    gte_rtv0_n();
    a = (((zz >> 12) + t) << 1) - 0x1000;
    m->m[0][1] = c;
    m->m[1][1] = b;
    m->m[2][1] = w2;
    gte_mfc2(t, 25);
    gte_mfc2(x2, 26);
    m->m[0][2] = t;
    m->m[1][2] = x2;
    m->m[2][2] = a;
}
#else
#define inl_QuatToMatrixW inl_QuatToMatrix
#endif

/* Centro de cada pieza de choque, un punto fijo o el punto medio de dos articulaciones; con `addEye` (el jugador), a los
   puntos medios se les suma CameraCtl.eyeHeight en y (0xFFFE la suma siempre; 0xFFFF, nunca). */
void Obj_CalcHitPoints(Obj *obj, RenderObj *mdl, void *mat, ObjPart *parts, u16 n, s32 addEye) {
    SVECTOR v;
    SVECTOR w;
    MATRIX m;
    s32 i = 0;

    WHILE(i < n) {
        ObjPart *part;

        part = &parts[i];
        if (part->render != 0) {
            u16 joint0 = part->joint0;
            u16 joint1 = part->joint1;
            CameraCtl *cam;
            SVECTOR *p0;
            SVECTOR *p1;

            /* 0xFFFE: punto fijo a la altura del ojo de la cámara; 0xFFFF: punto fijo; si no, punto medio de dos
               articulaciones (más el desplazamiento girado con la de la primera) o de dos vértices del modelo sin
               esqueleto. */
            switch (joint0) {
            case 0xFFFE:
#ifndef LEVEL2P
                cam = g_pCameraObj->ctl;
#elif defined(PORT)
                /* En Player_Init la cámara aún no existe: el original leía de la memoria baja. */
                {
                    Obj *camObj = inl_ObjFromHandle(((PlayerCtl *) obj->ctl)->hCamera);

                    if (camObj == NULL) {
                        copyVector(&v, &part->offset);
                        break;
                    }
                    cam = camObj->ctl;
                }
#else
                cam = inl_ObjFromHandle(((PlayerCtl *) obj->ctl)->hCamera)->ctl;
#endif
                setVector(&v, part->offset.vx, part->offset.vy + cam->eyeHeight, part->offset.vz);
                break;
            case 0xFFFF:
                copyVector(&v, &part->offset);
                break;
            default:
                if (mdl->bones != 0) {
                    memset(&w, 0, sizeof(w));
                    p0 = &mdl->jointPos[joint0];
                    p1 = &mdl->jointPos[joint1];
                    if ((part->offset.vx != 0 || part->offset.vy != 0 || part->offset.vz != 0) && mdl->pose != NULL) {
                        inl_QuatToMatrixW(&mdl->pose[joint0], &m);
                        m.t[0] = 0;
                        m.t[1] = 0;
                        m.t[2] = 0;
                        gte_SetRotMatrix(&m);
                        gte_SetTransMatrix(&m);
                        gte_ldv0(&part->offset);
                        gte_rt();
                        gte_stsv_mac(&w);
                    }
                    v.vx = w.vx + ((p0->vx + p1->vx) >> 1);
                    v.vy = w.vy + ((p0->vy + p1->vy) >> 1);
                    v.vz = w.vz + ((p0->vz + p1->vz) >> 1);
                } else {
                    p0 = &part->render->verts[joint0];
                    p1 = &part->render->verts[joint1];
                    setVector(&v, (p0->vx + p1->vx) >> 1, (p0->vy + p1->vy) >> 1, (p0->vz + p1->vz) >> 1);
                }
                if (addEye) {
#ifndef LEVEL2P
                    v.vy += ((CameraCtl *) g_pCameraObj->ctl)->eyeHeight;
#elif defined(PORT)
                    /* En Player_Init la cámara aún no existe: el original leía de la memoria baja. */
                    {
                        Obj *cam = inl_ObjFromHandle(((PlayerCtl *) obj->ctl)->hCamera);

                        if (cam != NULL) {
                            v.vy += ((CameraCtl *) cam->ctl)->eyeHeight;
                        }
                    }
#else
                    v.vy += ((CameraCtl *) inl_ObjFromHandle(((PlayerCtl *) obj->ctl)->hCamera)->ctl)->eyeHeight;
#endif
                }
                break;
            }
            /* Al mundo con la matriz del objeto, y la caja de las piezas crece con cada esfera. */
            gte_SetRotMatrix(mat);
            gte_SetTransMatrix(mat);
            gte_ldv0(&v);
            gte_rt();
            gte_stlvnl(&part->pos);
            obj->partsMin.x = inl_Min(obj->partsMin.x, part->pos.vx - (s16) part->radius);
            obj->partsMin.y = inl_Min(obj->partsMin.y, part->pos.vy - (s16) part->radius);
            obj->partsMin.z = inl_Min(obj->partsMin.z, part->pos.vz - (s16) part->radius);
            obj->partsMax.x = inl_Max(obj->partsMax.x, part->pos.vx + (s16) part->radius);
            obj->partsMax.y = inl_Max(obj->partsMax.y, part->pos.vy + (s16) part->radius);
            obj->partsMax.z = inl_Max(obj->partsMax.z, part->pos.vz + (s16) part->radius);
        }

        i++;
    }
}

void Obj_CalcHitPoints(Obj *obj, RenderObj *mdl, void *mat, ObjPart *parts, u16 n, s32 addEye);

/* Actualiza sin dibujar: centro de la esfera de límites en el mundo (o la articulación boundJoint) y, si tiene piezas, sus posiciones. */
#ifndef LEVEL2P
void Obj_UpdateBounds(Obj *obj) {
    /* Centro de la esfera de límites: el jugador sin su cabeceo (solo giro y alabeo), el resto con su matriz; o una
       articulación. */
    if (obj->boundJoint == -1) {
        MATRIX *mp;

        if (obj->flags & OBJ_PLAYER) {
            MATRIX m;
            VECTOR v;

            setVector(&v, 0, obj->rot.y, obj->rot.z);
            Matrix_FromPosRotScale(&obj->pos, (Vec3 *) &v, &obj->scale, &m);
            mp = &m;
        } else {
            mp = &obj->m;
        }
        gte_SetRotMatrix(mp);
        gte_SetTransMatrix(mp);
        gte_ldv0(&obj->boundLocal);
        gte_rt();
        gte_stsv_mac(&obj->bound);
    } else {
        Obj_JointPos(obj, obj->boundJoint, &obj->bound, 0, 0);
    }
    /* Las piezas de choque. La caja se abre al máximo antes de calcularlas en vez de cerrarse, así que
       Obj_CalcHitPoints no la estrecha: queda siempre abierta. */
    if ((obj->numParts) != 0) {
        setVec3(&obj->partsMin, -0x7FFF, -0x7FFF, -0x7FFF);
        setVec3(&obj->partsMax, 0x7FFF, 0x7FFF, 0x7FFF);
        Obj_CalcHitPoints(obj, obj->render, &obj->m, obj->parts, obj->numParts, obj->flags & OBJ_PLAYER);
    }
}
#else
/* En LEVEL2P, una vez por fotograma (boundsStamp; sin piezas sale antes de sellar y repite en cada llamada) y también
   con las piezas del cuerpo visible del jugador; devuelve -1 si ya estaba hecho, -0x7FFF sin piezas o el sello (nadie
   lo mira). */
s32 Obj_UpdateBounds(Obj *obj) {
    MATRIX m;
    s32 v[3];

    if (obj->boundsStamp == g_ObjUpdateStamp) {
        return -1;
    }
    {
        s16 node = obj->boundJoint;

        if (node == -1) {
            MATRIX *mp;

            if (obj->flags & OBJ_PLAYER) {
                v[0] = 0;
                v[1] = obj->rot.y;
                v[2] = obj->rot.z;
                Matrix_FromPosRotScale(&obj->pos, (Vec3 *) v, &obj->scale, &m);
                mp = &m;
            } else {
                mp = &obj->m;
            }
            gte_SetRotMatrix(mp);
            gte_SetTransMatrix(mp);
            gte_ldv0(&obj->boundLocal);
            gte_rt();
            gte_stsv_mac(&obj->bound);
        } else {
            Obj_JointPos(obj, node, &obj->bound, 0, 0);
        }
        if ((obj->numParts) == 0) {
            return -0x7FFF;
        }
        {
            s32 lim = 0x7FFF;

            setVec3(&obj->partsMin, -lim, -0x7FFF, -0x7FFF);
            setVec3(&obj->partsMax, 0x7FFF, 0x7FFF, 0x7FFF);
            Obj_CalcHitPoints(obj, obj->render, &obj->m, obj->parts,
                          (obj->numParts), obj->flags & OBJ_PLAYER);
            if (obj->flags & OBJ_PLAYER) {
                PlayerCtl *ctl;
                ObjDef *def;
                RenderObj *mdl;

                ctl = obj->ctl;
                mdl = &ctl->body;
                def = mdl->def;
                Obj_CalcHitPoints(obj, mdl, &ctl->bodyMtx, def->parts, def->numParts, 0);
            }
            return obj->boundsStamp = g_ObjUpdateStamp;
        }
    }
}
#endif

#ifdef LEVEL2P
/* Entre dos Obj_UpdateBounds (cada 30 fotogramas) mueve el centro de choque con el objeto o con su articulación. */
void Obj_TrackBounds(Obj *obj) {
    s32 hAttach = obj->hAttach;

    if ((inl_ObjFromHandle(hAttach) == NULL) && !(obj->flags & OBJ_FROZEN)) {
        s16 boundJoint;

        if ((g_ObjUpdateStamp - obj->boundsStamp) >= 0x1EU) {
            Obj_UpdateBounds(obj);
            return;
        }
        boundJoint = obj->boundJoint;
        if (boundJoint != -1) {
            Obj_JointPos(obj, boundJoint, &obj->bound, 0, 0);
            return;
        }
        obj->bound.vx = (obj->bound.vx + ((obj->pos.x - obj->prevPos.x) >> 0x10));
        obj->bound.vy = (obj->bound.vy + ((obj->pos.y - obj->prevPos.y) >> 0x10));
        obj->bound.vz = (obj->bound.vz + ((obj->pos.z - obj->prevPos.z) >> 0x10));
    }
}
#endif
