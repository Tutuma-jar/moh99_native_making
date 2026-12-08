/* Fogonazos, humo, chispas y sprites. */
#include "game.h"

void ApplyMatrixSV(MATRIX *, SVECTOR *, SVECTOR *);
void RotMatrixZ(s32, MATRIX *);
void VectorNormalS(VECTOR *, SVECTOR *);

/* SDK (libgte, libc) y funciones del juego que usan las funciones con GTE ya en C. */
void SpriteDesc_Init(void *desc, s16 texX, s16 texY, s16 texW, s32 texH, s32 frameStep, s32 clutX, s32 clutY,
    u16 blend, s32 numFrames);

#define RAND(r) (rand() * (r) >> 15)

/* Enciende el fogonazo del arma. */
void Flash_Trigger(Flash *flash) {
    flash->frames = 1;
}

/* Prepara el fogonazo de un arma: de dónde sale (vértice de `att` o articulación del dueño, más `offset`) y su imagen.
 * Enemigos y armas fijas pasan `offset` NULL: se copia lo que haya en la dirección 0. Con pieza (enemigos) no se usa;
 * sin ella (FixedGun_Create), Flash_Draw lo suma a la articulación. */
void Flash_Init(Flash *flash, Obj *obj, Attachment *att, s32 point, u8 *offset) {
    flash->point = point;
    flash->frames = 0;
#ifdef PORT
    if (offset == NULL) {
        /* En la consola se copiaba lo que hubiera en la dirección 0; aquí, ningún desplazamiento. */
        setVector(&flash->offset, 0, 0, 0);
        flash->offset.pad = 0;
    } else {
        flash->offset = *(SVECTOR *) offset;
    }
#else
    flash->offset = *(SVECTOR *) offset;
#endif
    Handle_Set(&flash->hOwner, obj);
    flash->part = att;
    SpriteDesc_Init(&flash->sprite, 0x3F0, 0x80, 0x1F, 0x1F, 8, 0x3E0, 0xF9, 2, 1);
}

/* Dibuja el fogonazo mientras le queden fotogramas (Flash_Trigger pone 1: uno solo). */
void Flash_Draw(Flash *flash, DrawCtx *ctx) {
    u8 col[4];
    s32 n = flash->frames;

    if (n > 0) {
        s32 ang;
        VECTOR v;
        SVECTOR sv;

        /* Gris 0x80 menos 0x20 por fotograma que quede (0x60 con 1); el ángulo de la imagen cambia cada fotograma. */
        col[0] = -0x80 - (flash->frames << 5);
        col[1] = -0x80 - (flash->frames << 5);
        { u8 t = -0x80 - (flash->frames << 5);
            MATCH_BARRIER(); /* barrera para el planificador (antes `.set noreorder` vacío: basta la de gcc, CA2) */
            col[2] = t; }
        ang = ((g_ObjUpdateStamp & 7) << 9) + (n << 7);
        /* Dónde: en una pieza de un modelo, en la boca del arma del jugador (con la matriz de la cámara a la altura
           del ojo y la orientación del jugador) o en un punto del dueño. */
        if (flash->part != 0) {
            Attachment_VertWorldPos(flash->part, flash->point, &sv);
        } else if (inl_ObjFromHandle(flash->hOwner)->flags & OBJ_PLAYER) {
            Obj *obj = inl_ObjFromHandle(((PlayerCtl *) inl_ObjFromHandle(flash->hOwner)->ctl)->hCamera);
            MATRIX m;
            VECTOR pos;

#ifndef LEVEL2P
            pos.vx = g_pCameraObj->pos.x;
            pos.vy = g_pCameraObj->pos.y - (((CameraCtl *) g_pCameraObj->ctl)->eyeHeight << 16);
            pos.vz = g_pCameraObj->pos.z;
            Matrix_FromPosRotScale((Vec3 *) &pos, &ObjFromHandle(flash->hOwner)->rot,
                                   &ObjFromHandle(flash->hOwner)->scale, &m);
            Obj_JointPos(ObjFromHandle(flash->hOwner), flash->point, &sv, &flash->offset, &m);
#else
            setVector(&pos, obj->pos.x, obj->pos.y - (((CameraCtl *) obj->ctl)->eyeHeight << 16), obj->pos.z);
            Matrix_FromPosRotScale((Vec3 *) &pos, &inl_ObjFromHandle(flash->hOwner)->rot,
                                   &inl_ObjFromHandle(flash->hOwner)->scale, &m);
            Obj_JointPos(inl_ObjFromHandle(flash->hOwner), flash->point, &sv, &flash->offset, &m);
#endif
        } else {
            Obj_JointPos(inl_ObjFromHandle(flash->hOwner), flash->point, &sv, &flash->offset, 0);
        }
        setVector(&v, sv.vx << 16, sv.vy << 16, sv.vz << 16);
#ifdef PORT
        /* La luz del fogonazo (solo para pintar: port/crates/moh/src/light.rs). */
        port_flash_light(&ctx->cam.m, &sv);
#endif
        Sprite_Draw((Vec3 *) &v, 0x800, ang, col, &flash->sprite, ctx, ctx->bufIdx + flash->prim, 0, 0, 0, 1);
        flash->frames--;
        return;
    }
    flash->frames = 0;
}

/* Rellena el descriptor de una imagen: tamaño, coordenadas de textura, paleta, mezcla y fotogramas. */
void SpriteDesc_Init(void *desc, s16 texX, s16 texY, s16 texW, s32 texH, s32 frameStep, s32 clutX, s32 clutY,
                     u16 blend, s32 numFrames) {
    SpriteDesc *d = desc;

    d->x0 = 0;
    d->texW = texW;
    d->w = texW;
    d->texX = texX;
    d->texY = texY;
    d->frame = 0;
    d->frameTimer = 0;
    d->texH = texH;
    d->h = texH;
    d->frameStep = frameStep;
    d->clutX = clutX;
    d->clutY = clutY;
    d->blend = blend;
    d->numFrames = numFrames;
}

#define ADD_XYZ(v, x, y, z) \
    (v)->vx += x; \
    (v)->vy += y; \
    (v)->vz += z

/* out = in * k (GTE, 4.12). */
static inline void inl_ScaleRow(s32 k, void *in, SVECTOR *out) {
    gte_lddp(k);
    gte_ldsv(in);
    gte_gpf12();
    gte_stsv(out);
}

/* Dibuja una imagen de cara a la cámara en un punto del mundo. Un POLY_FT4 con tamaño por distancia. */
s32 Sprite_Draw(Vec3 *pos, s32 sx, s32 ang, u8 *col, SpriteDesc *spr, DrawCtx *ctx, POLY_FT4 *prim, u8 delay, s32 zb,
                s32 sy, s32 centered) {
    MATRIX m;
    VECTOR sc;
    SVECTOR v[2];
    Scratch190 *s;
    u32 *ot;
    s32 drawn;
    SVECTOR *p;
    s32 ax, ay, bx, by;
    s32 x, y, z;
    s32 flag;

    if (prim == NULL) {
        return 0;
    }
    s = (Scratch190 *) SCRATCHPAD(0x190);
    ot = ctx->ot;
    drawn = 0;
    /* Esquinas de la imagen: centrada en el punto o con el punto en la esquina de arriba a la izquierda. */
    if (centered) {
        v[0].vx = v[1].vx = spr->w >> 1;
        v[1].vy = spr->h >> 1;
        v[0].vz = v[1].vz = 0;
        v[0].vy = -v[1].vy;
    } else {
        v[0].vx = v[1].vx = spr->w;
        v[0].vy = 0;
        v[1].vy = spr->h;
        v[0].vz = v[1].vz = 0;
    }
    sc.vx = sx;
    sc.vy = sy;
    if (sy == 0) {
        sc.vy = sx;
    }
    sc.vz = 0;
    /* Gira las esquinas en el plano de la pantalla y las escala (sy = 0: la misma escala que sx). */
    m.m[2][2] = 0x1000;
    m.m[1][1] = 0x1000;
    m.m[0][0] = 0x1000;
    m.m[2][1] = 0;
    m.m[2][0] = 0;
    m.m[1][2] = 0;
    m.m[1][0] = 0;
    m.m[0][2] = 0;
    m.m[0][1] = 0;
    RotMatrixZ(ang, &m);
    ScaleMatrix(&m, &sc);
    gte_SetRotMatrix(&m);
    gte_ldv0(&v[0]);
    gte_rtv0();
    SetPolyFT4(prim);
    gte_stsv(&v[0]);
    gte_ldv0(&v[1]);
    gte_rtv0();
    if (spr->blend != 0) {
        SetSemiTrans(prim, 1);
    }
    gte_stsv(&v[1]);
    p = &s->v0;
    /* Las lleva al mundo por los ejes x e y de la cámara (y corregida por la proporción de la pantalla) y proyecta
       el punto y las dos esquinas. */
    ax = v[0].vx;
    ay = v[0].vy * 0x600 / 960;
    bx = v[1].vx;
    by = v[1].vy * 0x600 / 960;
    inl_ScaleRow(ax, &ctx->cam.m.m[0][0], &s->vecA);
    inl_ScaleRow(ay, &ctx->cam.m.m[1][0], &s->vecC);
    ADD_XYZ(&s->vecA, s->vecC.vx, s->vecC.vy, s->vecC.vz);
    inl_ScaleRow(bx, &ctx->cam.m.m[0][0], &s->vecB);
    inl_ScaleRow(by, &ctx->cam.m.m[1][0], &s->vecC);
    ADD_XYZ(&s->vecB, s->vecC.vx, s->vecC.vy, s->vecC.vz);
    x = pos->x >> 16;
    y = pos->y >> 16;
    z = pos->z >> 16;
    setVector(p, x, y, z);
    ADD_XYZ(&s->vecA, x, y, z);
    ADD_XYZ(&s->vecB, x, y, z);
    gte_SetRotMatrix(&ctx->cam.m);
    gte_SetTransMatrix(&ctx->cam.m);
    gte_ldv3(p, &s->vecA, &s->vecB);
    gte_rtpt();
    /* Coordenadas de textura del fotograma actual. */
    if (spr->numFrames >= 2) {
        s32 u = ((spr->texX + spr->frame * spr->frameStep) & 0x3F) << 2;

        setUV3(prim, u, spr->texY, spr->texW + u, spr->texY, u, spr->texY + spr->texH);
        prim->u3 = spr->texW + u;
    } else {
        setUV3(prim, (spr->texX & 0x3F) << 2, spr->texY, spr->texW + ((spr->texX & 0x3F) << 2),
                spr->texY, (spr->texX & 0x3F) << 2, spr->texY + spr->texH);
        prim->u3 = spr->texW + ((spr->texX & 0x3F) << 2);
    }
    prim->v3 = spr->texY + spr->texH;
    prim->clut = GetClut(spr->clutX, spr->clutY);
    gte_getflg(flag);
    /* Si la proyección es válida, a la tabla de orden adelantada en `zb + 0x80`; centrada, las otras dos esquinas
       son las simétricas. */
    if (flag >= 0) {
        s32 off;

        gte_stsz(&s->z);
        off = zb + 0x80;
        s->z -= off;
        gte_stsxy3_at(s, 0x2C, 0x30, 0x34);
        if (s->z >= 0) {
            s32 t;
            s32 dx1;
            s32 dy1;
            s32 dx2;
            s32 dy2;

            if ((s->z >> 4) >= 0x200) {
                s->z = 0x1FD0;
            }
            t = spr->blend == 0 ? 1 : spr->blend - 1;
            prim->tpage = getTPage(0, t, spr->texX, spr->texY);
            dx1 = SCR_XY(s, 1).x - (s16) s->sx0;
            dx2 = SCR_XY(s, 2).x - (s16) s->sx0;
            dy1 = SCR_XY(s, 1).y - (s16) s->sy0;
            dy2 = SCR_XY(s, 2).y - (s16) s->sy0;
            setRGB0(prim, col[0], col[1], col[2]);
            if (centered) {
                setXY4(prim, s->sx0 + dx1, s->sy0 + dy1, s->sx0 + dx2, s->sy0 + dy2,
                        s->sx0 - dx2, s->sy0 - dy2, s->sx0 - dx1, s->sy0 - dy1);
            } else {
                setXY4(prim, s->sx0, s->sy0, s->sx0 + dx1, s->sy0,
                        s->sx0, s->sy0 + dy2, s->sx0 + dx2, s->sy0 + dy2);
            }
            addPrim(&ot[s->z >> 4], prim);
            drawn = 1;
        }
    }
    /* Avanza la animación cada `delay` dibujos. */
    if (spr->numFrames >= 2 && g_Paused == 0) {
        if (++spr->frameTimer == delay) {
            spr->frameTimer = 0;
            if (++spr->frame == spr->numFrames) {
                spr->frame = 0;
            }
        }
    }
    return drawn;
}

/* Prepara un emisor de humo: banderas, ritmo, vida, dispersión y velocidades de las partículas. */
void Smoke_Init(SmokeEmitter *op, s32 flags, u16 remaining, s16 emitDelay, s16 emitDelayRand, s16 burstCount,
               u16 burstCountRand, s16 velX, s16 velY, s16 velZ, s16 velRandX, s16 velRandY, s16 velRandZ, s16 spreadX,
               s16 spreadY, s16 spreadZ, s32 speed, s32 speedRand, s16 life, s16 lifeRand, s32 accelX, s32 accelY,
               s32 accelZ, s32 drag, s32 maxSpeed, s32 puffExtra, s32 puffExtraRand, u16 texFrames, u16 texFrameTime,
               u8 unused) {
    s32 i;
    s32 r;

    if ((flags & 7) == 0) {
        flags = 2;
    }
    op->flags = flags;
    op->emitDelay = emitDelay;
    op->emitDelayRand = emitDelayRand;
    op->burstCount = burstCount;
    op->burstCountRand = burstCountRand;
    setVec3(&op->vel, velX, velY, velZ);
    setVec3(&op->velInit, velX, velY, velZ);
    setVec3(&op->velRand, velRandX, velRandY, velRandZ);
    setVec3(&op->velRandInit, velRandX, velRandY, velRandZ);
    setVec3(&op->spread, spreadX, spreadY, spreadZ);
    setVec3(&op->spreadInit, spreadX, spreadY, spreadZ);
    op->speed = speed;
    op->speedRand = speedRand;
    op->life = life;
    op->lifeRand = lifeRand;
    setVec3(&op->accel, accelX, accelY, accelZ);
    setVec3(&op->accelInit, accelX, accelY, accelZ);
    if (accelX != 0 || accelZ != 0) {
        op->flags |= SMOKE_ACCEL;
    }
    r = maxSpeed >> 16;
    op->drag = drag;
    op->maxSpeed = maxSpeed;
    op->puffExtra = puffExtra;
    op->puffExtraRand = puffExtraRand;
    op->texFrames = texFrames;
    op->texFrameTime = texFrameTime;
    op->maxSpeedSq = r * r;
    for (i = 19; i >= 0; i--) {
        op->puffs[i].flags = 0;
    }
    op->remaining = remaining;
    op->emitTimer = 0;
    setVec3(&op->pos, 0, 0, 0);
    op->unused10 = 0;
    op->unused14 = 0;
    op->unused18 = 0;
    op->unused506 = unused;
}

/* Si el cuadrado sq pasa del de min. */
static __inline__ s32 inl_AboveSq(s32 sq, s32 min) {
    if (min != 0) {
        return min * min < sq;
    }
    return sq > 0;
}

/* Avanza las partículas de un emisor de humo y emite las nuevas. Devuelve si queda alguna viva. */
s32 Smoke_Update(SmokeEmitter *smoke) {
    VECTOR v;
    SVECTOR n;
    SVECTOR a;
    SVECTOR nb;
    SVECTOR sv;
    VECTOR r;
    s32 flag;
    s32 t;
    s32 h;
    s32 k;
    s32 ret = 0;
    s32 i = 0;

    /* Cada bocanada viva avanza, acelera (en las tres direcciones hasta maxSpeed, o solo en vertical) y frena (a lo
       largo de su velocidad o en horizontal); la que agota su vida se libera. */
    WHILE(i < 20) {
        SmokePuff *pt;

        pt = &smoke->puffs[i];
        if (pt->flags & PUFF_USED) {
            s32 sq;

            ret = 1;
            sq = -1;
            if (pt->life > 0) {
                if (pt->life < 0x7D00) {
                    pt->life--;
                }
                copyVec3(&pt->old, &pt->pos);
                pt->pos.x += pt->vel.x;
                pt->pos.y += pt->vel.y;
                pt->pos.z += pt->vel.z;
                if (smoke->flags & SMOKE_ACCEL) {
                    s32 x;
                    s32 y;
                    s32 z;

                    gte_ldir(pt->vel.x >> 16, pt->vel.y >> 16, pt->vel.z >> 16);
                    gte_sqr0();
                    gte_stmac(x, y, z);
                    sq = x + y + z;
                    if (sq < smoke->maxSpeedSq) {
                        if (smoke->accel.x != 0) {
                            pt->vel.x += smoke->accel.x;
                        }
                        if (smoke->accel.y != 0) {
                            pt->vel.y += smoke->accel.y;
                        }
                        if (smoke->accel.z != 0) {
                            pt->vel.z += smoke->accel.z;
                        }
                    }
                } else {
                    if (abs(pt->vel.y) < smoke->maxSpeed || (pt->vel.y ^ smoke->accel.y) < 0) {
                        if (smoke->accel.y != 0) {
                            pt->vel.y += smoke->accel.y;
                        }
                    }
                }
                if (smoke->flags & SMOKE_DRAG) {
                    if (sq < 0) {
                        s32 x;
                        s32 y;
                        s32 z;

                        gte_ldir(pt->vel.x >> 16, pt->vel.y >> 16, pt->vel.z >> 16);
                        gte_sqr0();
                        gte_stmac(x, y, z);
                        sq = x + y + z;
                    }
                    if (inl_AboveSq(sq, smoke->drag >> 16)) {
                        setVector(&a, pt->vel.x >> 16, pt->vel.y >> 16, pt->vel.z >> 16);
                        VectorNormalSS(&a, &nb);
                        pt->vel.x -= nb.vx * (smoke->drag >> 12);
                        pt->vel.y -= nb.vy * (smoke->drag >> 12);
                        pt->vel.z -= nb.vz * (smoke->drag >> 12);
                    } else {
                        setVec3(&pt->vel, 0, 0, 0);
                    }
                } else {
                    if (abs(pt->vel.x) > smoke->drag) {
                        if (pt->vel.x > 0) {
                            pt->vel.x -= smoke->drag;
                        } else {
                            pt->vel.x += smoke->drag;
                        }
                    } else {
                        pt->vel.x = 0;
                    }
                    if (abs(pt->vel.z) > smoke->drag) {
                        if (pt->vel.z > 0) {
                            pt->vel.z -= smoke->drag;
                        } else {
                            pt->vel.z += smoke->drag;
                        }
                    } else {
                        pt->vel.z = 0;
                    }
                }
            } else {
                pt->flags &= ~PUFF_USED;
            }
        }
        i++;
    }
    if (smoke->flags & SMOKE_MATRIX) {
        inl_PushMatrix();
        gte_SetRotMatrix(&smoke->m);
        gte_SetTransMatrix(&smoke->m);
    }
    /* Mientras le queden: cada emitDelay fotogramas, una tanda de bocanadas en huecos libres. Con SMOKE_MATRIX,
       posición y velocidad en el espacio del emisor (rama sin uso: ningún emisor lleva SMOKE_MATRIX, y la velocidad
       pasaría también por la traslación de RotTrans); si no, en el mundo. Rapidez, vida y extra con su parte al azar
       (extra solo si puffExtraRand > 0). */
    if (smoke->remaining > 0) {
        ret = 1;
        if (smoke->flags & SMOKE_FINITE) {
            smoke->remaining--;
        }
        if (smoke->emitTimer == 0) {
            s32 cnt;
            s32 start;

            if (smoke->flags & SMOKE_PER_BURST) {
                smoke->remaining--;
            }
            cnt = smoke->burstCount;
            if (smoke->burstCountRand != 0) {
                cnt += RAND(smoke->burstCountRand);
            }
            start = 0;
            i = 0;
            WHILE(i < cnt) {
                SmokePuff *puff;
                s32 idx;
                s32 sp;

                idx = -1;
                for (t = start; t < 20; t++) {
                    if (!(smoke->puffs[t].flags & PUFF_USED)) {
                        idx = t;
                        break;
                    }
                }
                if (idx < 0) {
                    break;
                }
                puff = &smoke->puffs[idx];
                puff->flags |= PUFF_USED;
                start = idx + 1;
                if (smoke->flags & SMOKE_MATRIX) {
                    if (smoke->flags & SMOKE_CENTERED) {
                        h = -(smoke->spread.x >> 1);
                        sv.vx = smoke->spread.x != 0 ? h + RAND(smoke->spread.x) : h;
                        h = -(smoke->spread.y >> 1);
                        sv.vy = smoke->spread.y != 0 ? h + RAND(smoke->spread.y) : h;
                        h = -(smoke->spread.z >> 1);
                        sv.vz = smoke->spread.z != 0 ? h + RAND(smoke->spread.z) : h;
                    } else {
                        sv.vx = smoke->spread.x != 0 ? (rand() * smoke->spread.x) >> 15 : 0;
                        sv.vy = smoke->spread.y != 0 ? (rand() * smoke->spread.y) >> 15 : 0;
                        sv.vz = smoke->spread.z != 0 ? (rand() * smoke->spread.z) >> 15 : 0;
                    }
                    RotTrans(&sv, &r, &flag);
                    puff->pos.x = smoke->pos.x + (r.vx << 16);
                    puff->pos.y = smoke->pos.y + (r.vy << 16);
                    puff->pos.z = smoke->pos.z + (r.vz << 16);
                    copyVec3(&puff->old, &puff->pos);
                    h = (u16) smoke->vel.x;
                    if (smoke->velRand.x != 0) {
                        h += RAND(smoke->velRand.x);
                    }
                    sv.vx = h;
                    h = (u16) smoke->vel.y;
                    if (smoke->velRand.y != 0) {
                        h += RAND(smoke->velRand.y);
                    }
                    sv.vy = h;
                    h = (u16) smoke->vel.z;
                    if (smoke->velRand.z != 0) {
                        h += RAND(smoke->velRand.z);
                    }
                    sv.vz = h;
                    RotTrans(&sv, &v, &flag);
                } else {
                    if (smoke->flags & SMOKE_CENTERED) {
                        puff->pos.x = smoke->spread.x == 0 ? ((smoke->pos.x >> 16) - (smoke->spread.x >> 1)) << 16 : ((smoke->pos.x >> 16) - (smoke->spread.x >> 1) + RAND(smoke->spread.x)) << 16;
                        puff->pos.y = smoke->spread.y == 0 ? ((smoke->pos.y >> 16) - (smoke->spread.y >> 1)) << 16 : ((smoke->pos.y >> 16) - (smoke->spread.y >> 1) + RAND(smoke->spread.y)) << 16;
                        puff->pos.z = smoke->spread.z == 0 ? ((smoke->pos.z >> 16) - (smoke->spread.z >> 1)) << 16 : ((smoke->pos.z >> 16) - (smoke->spread.z >> 1) + RAND(smoke->spread.z)) << 16;
                    } else {
                        puff->pos.x = smoke->spread.x == 0 ? (smoke->pos.x >> 16) << 16 : ((smoke->pos.x >> 16) + RAND(smoke->spread.x)) << 16;
                        puff->pos.y = smoke->spread.y == 0 ? (smoke->pos.y >> 16) << 16 : ((smoke->pos.y >> 16) + RAND(smoke->spread.y)) << 16;
                        puff->pos.z = smoke->spread.z == 0 ? (smoke->pos.z >> 16) << 16 : ((smoke->pos.z >> 16) + RAND(smoke->spread.z)) << 16;
                    }
                    copyVec3(&puff->old, &puff->pos);
                    if (smoke->velRand.x == 0) {
                        k = smoke->vel.x;
                    } else {
                        k = smoke->vel.x + RAND(smoke->velRand.x);
                    }
                    v.vx = k;
                    if (smoke->velRand.y == 0) {
                        k = smoke->vel.y;
                    } else {
                        k = smoke->vel.y + RAND(smoke->velRand.y);
                    }
                    v.vy = k;
                    if (smoke->velRand.z == 0) {
                        k = smoke->vel.z;
                    } else {
                        k = smoke->vel.z + RAND(smoke->velRand.z);
                    }
                    v.vz = k;
                }
                VectorNormalS(&v, &n);
                sp = (smoke->speedRand >> 16) == 0 ? (smoke->speed >> 16) << 16 : ((smoke->speed >> 16) + RAND(smoke->speedRand >> 16)) << 16;
                sp >>= 12;
                setVec3(&puff->vel, n.vx * sp, n.vy * sp, n.vz * sp);
                if (smoke->lifeRand == 0) {
                    k = smoke->life;
                } else {
                    k = smoke->life + RAND(smoke->lifeRand);
                }
                puff->life = k;
                if (smoke->puffExtraRand > 0) {
                    h = smoke->puffExtra;
                    h += RAND(smoke->puffExtraRand);
                    puff->extra = h;
                }
                if (smoke->flags & SMOKE_PER_PUFF) {
                    smoke->remaining--;
                }
                h = smoke->emitDelay;
                if (smoke->emitDelayRand != 0) {
                    h += RAND(smoke->emitDelayRand);
                }
                smoke->emitTimer = h;
                i++;
            }
        } else {
            smoke->emitTimer--;
        }
    }
    if (smoke->flags & SMOKE_MATRIX) {
        inl_PopMatrix();
    }
    return ret;
}

/* Posición desde la que emite. */
void Smoke_SetPos(SmokeEmitter *smoke, s32 posX, s32 posY, s32 posZ) {
    setVec3(&smoke->pos, posX, posY, posZ);
}

/* OnDraw de un grupo de chispas (Sparks_Create): cada una es un triángulo de `from` (la base) a `to` (la punta), un
 * dieciseisavo de su largo a cada lado. */
void Sparks_Draw(Obj *obj, DrawCtx *ctx) {
    u8 *end;
    SparksCtl *ctl;
    u32 *ot;
    POLY_GT3 *prim;
    s32 i;
    s32 flag;
    s32 mode;
    u16 tx, ty, w, h, clutX, clutY, blend;
    s16 u;
    u16 v;
    Scratch190 *sc = (Scratch190 *) SCRATCHPAD(0x190);

    ctl = obj->ctl;
    ot = ctx->ot;
    prim = Prim_Begin(ctx->bufIdx, &end);
    end -= 0x28;
    if (end < (u8 *) prim) {
        return;
    }
    mode = 1;
    tx = ctl->texX;
    u = (tx & 0x3F) << 2;
    ty = ctl->texY;
    blend = ctl->blend;
    w = ctl->texW;
    h = ctl->texH;
    clutX = ctl->clutX;
    clutY = ctl->clutY;
    v = ty & 0xFF;
    if (blend != 0) {
        mode = blend - 1;
    }
    gte_SetRotMatrix(&ctx->cam.m);
    gte_SetTransMatrix(&ctx->cam.m);
    i = 0;
    for (;; i++) {
        SVECTOR v0;
        SVECTOR v1;
        Vec2 center;
        Spark *spark;
        s32 dx;
        s32 dy;

        if (i >= ctl->count) {
            break;
        }
        spark = &ctl->sparks[i];
        setVector(&v0, spark->from.x >> 16, spark->from.y >> 16, spark->from.z >> 16);
        setVector(&v1, spark->to.x >> 16, spark->to.y >> 16, spark->to.z >> 16);
        /* Se proyecta la base dos veces y la punta; la textura va de la base a la punta. */
        gte_ldv3(&v0, &v0, &v1);
        gte_rtpt();
        setPolyGT3(prim);
        setUV3(prim, u, v + h - 1, u + w - 1, v + h - 1, u + (w >> 1), v);
        prim->tpage = getTPage(0, mode, tx, ty);
        gte_getflg_n(flag);
        if (flag < 0) {
            continue;
        }
        gte_stsxy3(&SCR_XY(sc, 0), &SCR_XY(sc, 1), &SCR_XY(sc, 2));
        gte_stsz(&sc->z);
        /* Adelantada 0x96 en la tabla de orden; fuera de ella, no se dibuja. */
        sc->z -= 0x96;
        if (sc->z < 0) {
            continue;
        }
        if ((sc->z >> 4) >= 0x200) {
            continue;
        }
        /* Las dos copias de la base se separan en perpendicular a la chispa, un dieciseisavo de su largo a cada
           lado. */
        center = SCR_XY(sc, 0);
        dx = center.x - SCR_XY(sc, 2).x;
        dy = center.y - SCR_XY(sc, 2).y;
        dx >>= 4;
        dy >>= 4;
        SCR_XY(sc, 0).x = center.x + dy;
        SCR_XY(sc, 0).y = center.y - dx;
        SCR_XY(sc, 1).x = center.x - dy;
        SCR_XY(sc, 1).y = center.y + dx;
        {
            s32 xy0 = SCR_XYW(sc, 0);
            s32 xy1 = SCR_XYW(sc, 1);
            s32 xy2 = SCR_XYW(sc, 2);

            PRIM_XY(prim, 0) = xy0;
            PRIM_XY(prim, 1) = xy1;
            PRIM_XY(prim, 2) = xy2;
        }
        setRGB0(prim, spark->col0[0], spark->col0[1], spark->col0[2]);
        setRGB1(prim, spark->col0[0], spark->col0[1], spark->col0[2]);
        setRGB2(prim, spark->col1[0], spark->col1[1], spark->col1[2]);
        if (blend != 0) {
            prim->code |= 2;
        }
        prim->clut = getClut(clutX, clutY);
        addPrim(ot + (sc->z >> 4), prim);
        prim++;
        if (end < (u8 *) prim) {
            break;
        }
    }
    Prim_End(prim);
}

/* OnDraw de un estallido de estelas (Burst_Create): cada una es un cuadrilátero de `from` a `to`, abierto a cada lado
 * su largo >> widthShift. */
void Burst_Draw(Obj *obj, DrawCtx *ctx) {
    u8 *end;
    BurstCtl *ctl;
    u32 *ot;
    POLY_GT4 *prim;
    s32 i;
    s32 flag;
    s32 shift;
    u16 w0, h0, tx0, ty0, clutX0, clutY0, blend0;
    u16 w1, h1, tx1, ty1, clutX1, clutY1, blend1;
    s16 ua;
    s16 ub;
    u16 va;
    u16 vb;
    s32 mode0, mode1;
    Scratch190 *sc = (Scratch190 *) SCRATCHPAD(0x190);

    ctl = obj->ctl;
    shift = ctl->widthShift;
    ot = ctx->ot;
    prim = Prim_Begin(ctx->bufIdx, &end);
    end -= 0x34;
    if (end < (u8 *) prim) {
        return;
    }
    gte_SetRotMatrix(&ctx->cam.m);
    gte_SetTransMatrix(&ctx->cam.m);
    /* Las dos texturas del grupo (clase 1 y las demás): coordenadas, página, paleta y mezcla. */
    mode0 = 1;
    tx0 = ctl->spr[0].texX;
    ua = (tx0 & 0x3F) << 2;
    ty0 = ctl->spr[0].texY;
    blend0 = ctl->spr[0].blend;
    w0 = ctl->spr[0].w;
    h0 = ctl->spr[0].h;
    clutX0 = ctl->spr[0].clutX;
    clutY0 = ctl->spr[0].clutY;
    va = ty0 & 0xFF;
    if (blend0 != 0) {
        mode0 = blend0 - 1;
    }
    mode1 = 1;
    tx1 = ctl->spr[1].texX;
    ub = (tx1 & 0x3F) << 2;
    ty1 = ctl->spr[1].texY;
    blend1 = ctl->spr[1].blend;
    w1 = ctl->spr[1].w;
    h1 = ctl->spr[1].h;
    clutX1 = ctl->spr[1].clutX;
    clutY1 = ctl->spr[1].clutY;
    vb = ty1 & 0xFF;
    if (blend1 != 0) {
        mode1 = blend1 - 1;
    }
    i = 0;
    for (;; i++) {
        SVECTOR v0;
        SVECTOR v1;
        Vec2 center;
        Spark *spark;
        s32 kind;
        s32 dx;
        s32 dy;

        if (i >= ctl->count) {
            break;
        }
        spark = ctl->parts + i;
        kind = spark->kind & 3;
        setVector(&v0, spark->from.x >> 16, spark->from.y >> 16, spark->from.z >> 16);
        setVector(&v1, spark->to.x >> 16, spark->to.y >> 16, spark->to.z >> 16);
        gte_ldv3(&v0, &v0, &v1);
        gte_rtpt();
        setPolyGT4(prim);
        if (kind == 1) {
            setUV4(prim, ua, va + h0 - 1, ua + w0 - 1, va + h0 - 1, ua, va, ua + w0 - 1, va);
            prim->tpage = getTPage(0, mode0, tx0, ty0);
        } else {
            setUV4(prim, ub, vb + h1 - 1, ub + w1 - 1, vb + h1 - 1, ub, vb, ub + w1 - 1, vb);
            prim->tpage = getTPage(0, mode1, tx1, ty1);
        }
        gte_getflg_n(flag);
        if (flag < 0) {
            continue;
        }
        gte_stsxy3(&SCR_XY(sc, 0), &SCR_XY(sc, 1), &SCR_XY(sc, 2));
        gte_stsz(&sc->z);
        sc->z -= 0x80;
        if (sc->z < 0) {
            continue;
        }
        if ((sc->z >> 4) >= 0x200) {
            continue;
        }
        center = SCR_XY(sc, 0);
        /* Los dos extremos en pantalla se abren en perpendicular a la estela, su largo >> widthShift a cada lado. */
        dx = center.x - SCR_XY(sc, 2).x;
        dy = center.y - SCR_XY(sc, 2).y;
        dx >>= shift;
        dy >>= shift;
        SCR_XY(sc, 0).x = center.x + dy;
        SCR_XY(sc, 0).y = center.y - dx;
        SCR_XY(sc, 1).x = center.x - dy;
        SCR_XY(sc, 1).y = center.y + dx;
        center = SCR_XY(sc, 2);
        SCR_XY(sc, 2).x = center.x + dy;
        SCR_XY(sc, 2).y = center.y - dx;
        SCR_XY(sc, 3).x = center.x - dy;
        SCR_XY(sc, 3).y = center.y + dx;
        {
            s32 xy0 = SCR_XYW(sc, 0);
            s32 xy1 = SCR_XYW(sc, 1);
            s32 xy2 = SCR_XYW(sc, 2);
            s32 xy3 = SCR_XYW(sc, 3);

            PRIM_XY(prim, 0) = xy0;
            PRIM_XY(prim, 1) = xy1;
            PRIM_XY(prim, 2) = xy2;
            PRIM_XY(prim, 3) = xy3;
        }
        setRGB0(prim, spark->col0[0], spark->col0[1], spark->col0[2]);
        setRGB1(prim, spark->col0[0], spark->col0[1], spark->col0[2]);
        setRGB2(prim, spark->col1[0], spark->col1[1], spark->col1[2]);
        setRGB3(prim, spark->col1[0], spark->col1[1], spark->col1[2]);
        if (kind == 1) {
            if (blend0 != 0) {
                prim->code |= 2;
            }
            prim->clut = getClut(clutX0, clutY0);
        } else {
            if (blend1 != 0) {
                prim->code |= 2;
            }
            prim->clut = getClut(clutX1, clutY1);
        }
        addPrim(ot + (sc->z >> 4), prim);
        prim++;
        if (end < (u8 *) prim) {
            break;
        }
    }
    Prim_End(prim);
}

/* OnUpdate de un grupo de chispas. En sus 3 últimos fotogramas el color baja a la mitad en cada uno; al acabar, se
 * borra. */
void Sparks_Update(Obj *obj) {
    SparksCtl *ctl = obj->ctl;

    if (ctl->life != 0) {
        if (--ctl->life < 3) {
            s32 i;

            for (i = 0; i < ctl->count; i++) {
                Spark *spark = &ctl->sparks[i];

                spark->col0[0] >>= 1;
                spark->col0[1] >>= 1;
                spark->col0[2] >>= 1;
                spark->col1[0] >>= 1;
                spark->col1[1] >>= 1;
                spark->col1[2] >>= 1;
            }
        }
    } else {
        Obj_Delete(obj);
    }
}

/* OnUpdate de un estallido de estelas. Cuenta su vida y se borra. */
void Burst_Update(Obj *obj) {
    s32 lifeLeft;
    BurstCtl *ctl;

    ctl = obj->ctl;
    lifeLeft = ctl->life - 1;
    ctl->life = lifeLeft;
    if (lifeLeft <= 0) {
        Obj_Delete(obj);
    }
}

/* Crea un grupo de `n` chispas (SparksCtl tiene sitio para 8 y n no se limita; Sparks_Spawn pasa 8) que viven `k`
 * fotogramas y salen de (x, y, z) ± 8 en la dirección `dir` desviada al azar. Son de un solo color: r2, g2 y b2 no
 * se usan (así en el original). */
Obj *Sparks_Create(s32 x, s32 y, s32 z, SVECTOR *dir, s32 rArg, s32 gArg, s32 bArg, s32 r2, s32 g2, s32 b2, s32 n, s32 k,
                   s32 unused) {
    /* Los colores llegan como enteros y se guardan en bytes. */
    u8 r = rArg, g = gArg, b = bArg;
    SVECTOR a;
    MATRIX m;
    Obj *p;
    SparksCtl *q;
    Spark *e;
    s32 i;
    s32 rnd;
    s32 s;
    SVECTOR *pa;
    MATRIX *pm;

    p = Obj_Create(0, sizeof(SparksCtl), -1, 0, 0, 0, 0, 0);
    i = 0;
    if (p != NULL) {
        q = p->ctl;
        pm = &m;
        q->life = k;
        q->count = n;
        p->type = TYPE_PARTICLES;
        p->flags2 = OBJ2_NO_WALLS | OBJ2_NO_TOUCH | OBJ2_NO_AIM;
        p->onUpdate = Sparks_Update;
        p->onDraw = Sparks_Draw;
        p->collideMask = 0;
        p->flags = 0;
        p->onDamage = 0;
        p->onCollide = 0;
        p->onDelete = SimpleObjectDeleteHandler;
        setVec3(&p->pos, x, y, z);
        setVec3(&p->scale, 0x10000, 0x10000, 0x10000);
        setVec3(&p->rot, 0, 0, 0);
        p->onGround = 0;
        q->texX = 0x3FF;
        q->texW = 1;
        q->texH = 1;
        q->clutX = 0x3E0;
        q->texY = 0;
        q->clutY = 0xFD;
        q->blend = 4;
        pa = &a;
        WHILE(i < n) {
            e = &q->sparks[i];
            rnd = rand();
            e->from.x = x + (((rnd & 0xF) - 8) << 16);
            e->from.y = y + ((((rnd >> 4) & 0xF) - 8) << 16);
            e->from.z = z + ((((rnd >> 8) & 0xF) - 8) << 16);
            s = (rand() & 0x4B) + 0x10;
            rnd = rand();
            a.vx = ((rnd & 0x1F) - 0x10) << 5;
            a.vy = (((rnd >> 5) & 0x1F) - 0x10) << 5;
            a.vz = (((rnd >> 10) & 0x1F) - 0x10) << 5;
            RotMatrix(&a, pm);
            ApplyMatrixSV(pm, dir, &a);
            gte_lddp(s);
            gte_ldsv(pa);
            gte_gpf12();
            gte_stsv(pa);
            e->to.x = e->from.x + (a.vx << 16);
            e->to.y = e->from.y + (a.vy << 16);
            e->to.z = e->from.z + (a.vz << 16);
            e->col0[0] = r;
            e->col0[1] = g;
            e->col0[2] = b;
            e->col1[0] = r;
            e->col1[1] = g;
            e->col1[2] = b;
            i++;
        }
    } else {
        p = NULL;
    }
    return p;
}

/* Crea 8 chispas de 4 fotogramas en `pos` hacia `normal` (normalizada y escalada por `scale`, 4.12) y las mete en la
 * lista. color2 no llega a usarse (Sparks_Create). */
Obj *Sparks_Spawn(s32 *pos, void *normal, s32 scale, s8 *color1, s8 *color2) {
    SVECTOR v;
    Obj *ret;
    SVECTOR *p;

    VectorNormalSS(normal, &v);
    p = &v;
    gte_lddp(scale);
    gte_ldsv(p);
    gte_gpf12();
    gte_stsv(p);
    ret = Sparks_Create(pos[0], pos[1], pos[2], p, color1[0], color1[1], color1[2], color2[0], color2[1], color2[2], 8,
                        4, 0);
    if (ret != NULL) {
        ObjList_InsertAfterCamera(ret);
    }
    return ret;
}

/* Textura y tamaño de las partículas de un emisor de humo. */
void Smoke_SetTexture(SmokeEmitter *smoke, u16 texX, u16 texY, u16 w, u16 h, u16 clutX, u16 clutY, u16 blend) {
    s32 i;
    s32 off = 0x508;

    smoke->texU = texX;
    smoke->texV = texY;
    smoke->puffSizeX = w;
    smoke->puffSizeY = h;
    smoke->corners = 0;
    /* Las 20 bocanadas, con las dos copias (una por búfer): el mismo rectángulo de textura; con `blend`,
       semitransparentes con el modo blend - 1. */
    for (i = 0; i < 20; i++) {
        POLY_FT4 *p0 = OFF_PTR(smoke, off);
        POLY_FT4 *p1 = &p0[1];
        u8 u0;
        u8 u1;
        u8 v1;
        s32 abr;
        u16 tpage;

        SetPolyFT4(p0);
        SetPolyFT4(p1);
        setRGB0(&smoke->prim[i][0], 0x80, 0x80, 0x80);
        setRGB0(&smoke->prim[i][1], 0x80, 0x80, 0x80);
        u0 = (texX & 0x3F) << 2;
        u1 = w + u0;
        v1 = texY + h;
        setUV4(&smoke->prim[i][0], u0, texY, u1, texY, u0, v1, u1, v1);
        setUV4(&smoke->prim[i][1], u0, texY, u1, texY, u0, v1, u1, v1);
        abr = blend == 0 ? 1 : blend - 1;
        tpage = getTPage(0, abr, texX, texY);
        smoke->prim[i][0].tpage = tpage;
        smoke->prim[i][1].tpage = tpage;
        if (blend) {
            SetSemiTrans(p0, 1);
            SetSemiTrans(p1, 1);
        }
        smoke->prim[i][0].clut = GetClut(clutX, clutY);
        smoke->prim[i][1].clut = GetClut(clutX, clutY);
        off += sizeof(smoke->prim[0]);
    }
}

/* Pone la estela k del grupo: sale de (x, y, z) ± 8 en la dirección dir girada al azar (de 0 a 0xF80 en cada eje: en
   la práctica, cualquiera). Es de la tanda st. */
#define INIT_BURST_SPRITE(k, st) \
    { \
        Spark *p = &c->parts[k]; \
\
        r = rand(); \
        p->from.x = x + (((r & 0xF) - 8) << 16); \
        p->from.y = y + ((((r >> 4) & 0xF) - 8) << 16); \
        p->from.z = z + ((((r >> 8) & 0xF) - 8) << 16); \
        s = ((rand() & 0xFF) + 0x20) << 2; \
        r = rand(); \
        a.vx = (r & 0x1F) << 7; \
        a.vy = (r << 2) & 0xF80; \
        a.vz = (r >> 3) & 0xF80; \
        RotMatrix(&a, &m); \
        ApplyMatrixSV(&m, dir, &a); \
        gte_lddp(s); \
        gte_ldsv(&a); \
        gte_gpf12(); \
        gte_stsv(&a); \
        p->to.x = p->from.x + (a.vx << 16); \
        p->to.y = p->from.y + (a.vy << 16); \
        p->to.z = p->from.z + (a.vz << 16); \
        p->col0[0] = r0; \
        p->col0[1] = g0; \
        p->col0[2] = b0; \
        p->col1[0] = r1; \
        p->col1[1] = g1; \
        p->col1[2] = b1; \
        p->kind = st; \
    }

/* Crea un grupo de 2 · n estelas (Burst_Draw), del color 0 en la base al 1 en la punta: n de la tanda 1 y n de la 2. */
Obj *Burst_Create(s32 x, s32 y, s32 z, SVECTOR *dir, s32 r0Arg, s32 g0Arg, s32 b0Arg, s32 r1Arg, s32 g1Arg, s32 b1Arg,
                  s32 n, s32 life, s32 widthShift, s32 unused) {
    /* Los colores llegan como enteros y se guardan en bytes. */
    u8 r0 = r0Arg, g0 = g0Arg, b0 = b0Arg, r1 = r1Arg, g1 = g1Arg, b1 = b1Arg;
    SVECTOR a;
    MATRIX m;
    Obj *o;
    BurstCtl *c;
    s32 count;
    s32 r;
    s32 s;
    s32 i;
    s32 j;

    j = n;
    count = n * 2;
    o = Obj_Create(0, count * sizeof(Spark) + sizeof(BurstCtl), -1, 0, 0, 0, 0, 0);
    if (o != NULL) {
        c = o->ctl;
        c->life = life;
        c->widthShift = widthShift;
        c->count = count;
        c->parts = (Spark *) (c + 1);
        o->type = TYPE_PARTICLES;
        o->flags2 = OBJ2_NO_WALLS | OBJ2_NO_TOUCH | OBJ2_NO_AIM;
        o->onUpdate = Burst_Update;
        o->onDraw = Burst_Draw;
        o->flags = 0;
        o->onDamage = NULL;
        o->onCollide = NULL;
        o->onDelete = SimpleObjectDeleteHandler;
        setVec3(&o->pos, x, y, z);
        setVec3(&o->scale, 0x10000, 0x10000, 0x10000);
        setVec3(&o->rot, 0, 0, 0);
        o->onGround = 0;
        setWH(&c->spr[0], 0x1F, 0x1F);
        c->spr[0].texX = 0x3F0;
        c->spr[0].texY = 0x20;
        c->spr[0].clutX = 0x3F0;
        c->spr[0].clutY = 0xFC;
        c->spr[0].blend = 2;
        setWH(&c->spr[1], 0x1F, 0x1F);
        c->spr[1].texX = 0x3F0;
        c->spr[1].texY = 0x40;
        c->spr[1].clutX = 0x3F0;
        c->spr[1].clutY = 0xFD;
        c->spr[1].blend = 2;
        i = 0;
        WHILE(i < n) {
            INIT_BURST_SPRITE(i, 1)
            INIT_BURST_SPRITE(j, 2)
            j++;
            i++;
        }
    } else {
        o = NULL;
    }
    return o;
}

#undef INIT_BURST_SPRITE

/* Crea un estallido de 2 · count estelas en `pos` y lo mete en la lista. `normal` (normalizada y escalada por `scale`,
 * 4.12) solo da el largo: INIT_BURST_SPRITE la gira al azar en los tres ejes, en cualquier dirección. */
Obj *Burst_Spawn(s32 *pos, void *normal, s32 scale, s32 count, s32 life, s32 widthShift, s8 *color1, s8 *color2) {
    SVECTOR v;

    VectorNormalSS(normal, &v);
    /* El bucle (una macro del original, BC2) dobla el peso de lo de dentro: sin él `pos` y `scale` cambian de
       registro. */
    MATCH_BLOCK_BEGIN
        Obj *ret;
        SVECTOR *p = &v;

        gte_lddp(scale);
        gte_ldsv(p);
        gte_gpf12();
        gte_stsv(p);
        ret = Burst_Create(pos[0], pos[1], pos[2], p, color1[0], color1[1], color1[2], color2[0], color2[1], color2[2],
                           count, life, widthShift, 0);
        if (ret != NULL) {
            ObjList_InsertAfterCamera(ret);
        }
        return ret;
    MATCH_BLOCK_END;
}
