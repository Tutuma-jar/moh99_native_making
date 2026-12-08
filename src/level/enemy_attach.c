/* Piezas que llevan los enemigos (casco, arma), disparo y alerta. */
#include "game.h"

#ifndef LEVEL2P
#define MIN(a, b) ((a) > (b) ? (b) : (a))
#endif

#ifdef LEVEL2P
#define RAND_SIGNED(r) ((r) * 2 == 0 ? -(r) : ((rand() * ((r) << 1)) >> 15) - (r))
#endif

/* Distancia aproximada (enteros) entre dos objetos en el plano XZ: |dx| + |dz| - max/2. */
s32 Obj_DistXZ(Obj *obj, Obj *other) {
    s32 maxd;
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
    maxd = dz;
    if (t == 0) {
        maxd = dx;
    }
    t = dx >> 0x10;
    dz = dz >> 0x10;
    t += dz;
    dz = maxd >> 0x11;
    t -= dz;
    return t;
}

#ifndef LEVEL2P
/* Libera los RenderObj de los accesorios del enemigo (hasta 3, 0x144 bytes cada uno en su bloque). */
void Enemy_FreeAttachments(Obj *obj) {
    EnemyCtl *ctl = obj->ctl;
    s32 i;
    Attachment *att;
    s32 *n;

    for (i = 0, att = ctl->parts.part, n = &ctl->parts.n; i < *n; i++, att++) {
        FreeRenderObject(&att->render, NULL, 2);
    }
}

/* Crea los accesorios del enemigo a partir de una lista de tipos de modelo (como mucho 3). */
s32 Enemy_InitAttachments(Obj *obj, s32 *list) {
    s32 i = 0;
    s32 *type = list;
    AttachList *parts = &((EnemyCtl *) obj->ctl)->parts;
    Attachment *att = parts->part;

    parts->n = 0;
    /* Hasta el 0 de la lista (con un cuarto, se para y devuelve 0); -1 deja la plaza sin modelo. Cada uno cuelga del
       modelo del enemigo con su escala. */
    WHILE(*type != 0) {
        if (i == 3) {
            return 0;
        }
        parts->n++;
        if (*type != -1) {
            RenderObj_InitByType(&att->render, *type, RENDER_SHARED | RENDER_NO_OT, NULL);
        }
        Handle_Set(&att->render.hOwner, obj);
        att->render.owner = obj->render;
        copyVec3(&att->scale, &obj->scale);
        att->joint = 0;
        att->flags = 0;
        type++;
        i++;
        att++;
    }
    return 1;
}
#endif

/* Coloca un accesorio en una articulación del modelo de su objeto (en LEVEL, el enemigo; en LEVEL2P, solo el arma
   del cuerpo del jugador, desde Player_Draw): deja su matriz y su posición. */
void Attachment_Place(Obj *obj, RenderObj *mdl, Attachment *att, s32 idx) {
    SVECTOR tmp;

    if (att == NULL) {
        return;
    }
    att->prevPos = att->pos;
    /* Con esqueleto: la matriz de la articulación con el desplazamiento del accesorio, compuesta con la del objeto. */
    if (mdl->bones != 0) {
        { /* con un bloque más, gcc deja libre su pila para las otras ramas (en cc1plus, sin él) */
            MATRIX m;
            VECTOR t;

            copyVec3(&att->rot, &obj->rot);
            if (mdl->pose == NULL) {
                return;
            }
            inl_QuatToMatrix(&mdl->pose[idx], &m);
            m.t[0] = mdl->jointPos[idx].vx;
            m.t[1] = mdl->jointPos[idx].vy;
            m.t[2] = mdl->jointPos[idx].vz;
            gte_SetRotMatrix(&m);
            gte_SetTransMatrix(&m);
            gte_ldv0(&att->offset);
            gte_rt();
            gte_stlvnl(m.t);
            ApplyMatrixLV(&obj->m, m.t, &t);
            MulMatrix2(&obj->m, &m);
            m.t[0] = t.vx + obj->m.t[0];
            m.t[1] = t.vy + obj->m.t[1];
            m.t[2] = t.vz + obj->m.t[2];
            setVec3(&att->pos, m.t[0] << 16, m.t[1] << 16, m.t[2] << 16);
            memcpy(&att->mtx, &m, sizeof(att->mtx));
        }
    } else {
        SVECTOR y;
        SVECTOR x;
        SVECTOR z;
        SVECTOR p0;
        SVECTOR p1;
        MATRIX m;
        VECTOR v;

        /* Sin esqueleto: posición en el vértice `idx` y ejes de dos parejas de vértices (Z y una Y aproximada, que
           se rehace perpendicular), con la escala del accesorio. Con idx 0 solo la posición. */
        RenderObj_JointToWorld(obj, mdl, idx, &tmp, 0, 0);
        setVec3(&att->pos, tmp.vx << 16, tmp.vy << 16, tmp.vz << 16);
        copyVec3(&att->rot, &obj->rot);
        if (idx == 0) {
            return;
        }
        RenderObj_JointToWorld(obj, mdl, att->axisJoints[2], &p0, 0, 0);
        RenderObj_JointToWorld(obj, mdl, att->axisJoints[3], &p1, 0, 0);
        setVector(&z, p1.vx - p0.vx, p1.vy - p0.vy, p1.vz - p0.vz);
        VectorNormalSS(&z, &z);
        RenderObj_JointToWorld(obj, mdl, att->axisJoints[0], &p0, 0, 0);
        RenderObj_JointToWorld(obj, mdl, att->axisJoints[1], &p1, 0, 0);
        setVector(&y, p1.vx - p0.vx, p1.vy - p0.vy, p1.vz - p0.vz);
        VectorNormalSS(&y, &y);
        gte_ldopv1SV(&z);
        gte_ldopv2SV(&y);
        gte_op12();
        gte_stsv(&x);
        gte_ldopv1SV(&z);
        gte_ldopv2SV(&x);
        gte_op12();
        gte_stsv(&y);
        m.m[0][0] = y.vx;
        m.m[1][0] = y.vy;
        m.m[2][0] = y.vz;
        m.m[0][1] = x.vx;
        m.m[1][1] = x.vy;
        m.m[2][1] = x.vz;
        m.m[0][2] = z.vx;
        m.m[1][2] = z.vy;
        m.m[2][2] = z.vz;
        setVector(&v, att->pos.x >> 16, att->pos.y >> 16, att->pos.z >> 16);
        TransMatrix(&m, &v);
        setVector(&v, att->scale.x >> 4, att->scale.y >> 4, att->scale.z >> 4);
        ScaleMatrix(&m, &v);
        memcpy(&att->mtx, &m, sizeof(att->mtx));
    }
}

#ifndef LEVEL2P
/* Attachment_Place con el RenderObj del enemigo. */
void Enemy_PlaceAttachment(Obj *obj, Attachment *att, s32 idx) {
    Attachment_Place(obj, obj->render, att, idx);
}

/* Avanza un accesorio suelto. 1 si bota. Al acabar lo deja en el suelo con los ángulos normalizados. */
s32 Attachment_Fall(Attachment *att, s32 floor) {
#ifdef PORT
    /* Coll_WorldFloorAt deja ahí la normal del suelo (8 bytes): con un s32 pisaba los registros guardados. */
    SVECTOR t;
#else
    s32 t;
#endif
    s32 r = 0;

    att->prevPos = att->pos;
    /* Acabado: se posa 15 por encima del suelo con los ángulos en ±media vuelta. */
    if (--att->life <= 0) {
        s32 rx;
        s32 ry;
        s32 rz;

        att->pos.y = (Coll_WorldFloorAt((VECTOR *) &att->pos, 0, 1, (SVECTOR *) &t, 0, 0) << 16) - 0xF0000;
        rx = att->rot.x;
        WRAP_ANGLE(rx);
        att->rot.x = rx;
        ry = att->rot.y;
        WRAP_ANGLE(ry);
        att->rot.y = ry;
        rz = att->rot.z;
        WRAP_ANGLE(rz);
        att->rot.z = rz;
        att->life = 0;
        att->flags = (att->flags | (ATT_ON_GROUND | ATT_LANDED)) & ~ATT_FALLING;
        return 0;
    }
    /* Gira y avanza; el rozamiento resta del paso horizontal, no de la velocidad. Fuera del suelo del mundo, rebota
       hacia atrás. */
    att->rot.x += att->spin.x;
    att->rot.y += att->spin.y;
    att->rot.z += att->spin.z;
    att->pos.x += att->vel.x > 0 ? att->vel.x - att->friction : att->vel.x + att->friction;
    att->pos.y += att->vel.y;
    att->pos.z += att->vel.z > 0 ? att->vel.z - att->friction : att->vel.z + att->friction;
    if (Coll_WorldFloorAt((VECTOR *) &att->pos, 0, 1, (SVECTOR *) &t, 0, 0) == -0x7FFF) {
        att->pos = att->prevPos;
        att->vel.x = -att->vel.x;
        att->vel.z = -att->vel.z;
    }
    att->vel.y += att->gravity;
    if (att->vel.y > 0x4B0000) {
        att->vel.y = 0x4B0000;
    }
    if (floor >= att->pos.y) {
        return r;
    }
    /* Al tocar el suelo bota (gravedad a la mitad y el resto a la cuarta parte) hasta maxBounces; luego, o si ya
       casi no se mueve, se acaba. */
    att->pos.y = floor;
    if (att->bounces < att->maxBounces) {
        r = 1;
        att->gravity >>= 1;
        att->vel.y = -(att->vel.y >> 2);
        att->vel.x >>= 2;
        att->vel.z >>= 2;
        att->spin.x = -(att->spin.x >> 2);
        att->friction >>= 2;
        att->spin.y >>= 2;
        att->spin.z = -(att->spin.z >> 2);
        att->bounces++;
    } else {
        att->life = 0;
    }
    if (abs(att->vel.x) > 0xFFFF) {
        return r;
    }
    if (abs(att->vel.z) > 0xFFFF) {
        return r;
    }
    att->life = 0;
    return r;
}

/* Al azar en [-r, r). */
static inline s32 inl_RandSigned(s32 r) {
    s32 m = r * 2;
    s32 v = -r;

    if (m != 0) {
        v += inl_Rand(m);
    }
    return v;
}

/* Lanza un accesorio suelto con velocidad, giro al azar (± spinRange en cada eje) y duración. */
void Attachment_Launch(Attachment *att, Obj *obj, s32 speed, s32 velY, s32 life, s32 friction, s32 unused, s32 gravity,
                       s32 maxBounces, s32 spinRange, s32 flags) {
    s32 vx;
    s32 vz;

    flags &= ATTL_MASK;
    /* Soltado, cae sin velocidad (el original resta un rebote que se pisa abajo); con speed -1, con la velocidad que
       ya llevaba; si no, al azar en planta o hacia delante del objeto. */
    if (flags & ATTL_DROP) {
        velY = 0;
        vz = 0;
        vx = 0;
        att->maxBounces--;
    } else if (speed == -1) {
        vx = att->pos.x - att->prevPos.x;
        velY = att->pos.y - att->prevPos.y;
        vz = att->pos.z - att->prevPos.z;
    } else {
        if (flags & ATTL_SCATTER) {
            s32 r = speed >> 16;

            vx = RAND_SIGNED(r) << 16;
            vz = RAND_SIGNED(r) << 16;
        } else {
            vx = ((obj->m.m[0][2] * (speed >> 16)) >> 12) << 16;
            vz = ((obj->m.m[2][2] * (speed >> 16)) >> 12) << 16;
        }
    }
    setVec3(&att->vel, vx, velY, vz);
    if (!(flags & ATTL_DROP)) {
        setVec3(&att->spin, inl_RandSigned(spinRange), inl_RandSigned(spinRange), inl_RandSigned(spinRange));
    }
    att->life = life;
    att->friction = friction;
    att->gravity = gravity;
    att->maxBounces = maxBounces;
    att->bounces = 0;
}

/* Ángulos de giro del accesorio a partir de su matriz (att->mtx, traspuesta). */
void Matrix_ToAngles(Attachment *att, Vec3 *ang) {
    MATRIX m;
    s32 len;

    TransposeMatrix(&att->mtx, &m);
    len = SquareRoot12((m.m[1][1] * m.m[1][1] >> 12) + (m.m[0][1] * m.m[0][1] >> 12));
    if (len != 0) {
        ang->x = ratan2(-m.m[2][1], len) << 16;
        ang->y = ratan2(m.m[2][0], m.m[2][2]) << 16;
        ang->z = ratan2(m.m[0][1], m.m[1][1]) << 16;
    } else {
        setVec3(ang, ratan2(-m.m[2][1], 0) << 16, ratan2(-m.m[0][2], m.m[0][0]) << 16, 0);
    }
}
#endif

/* Retrasa la bala tres cuartos de su distancia al enemigo que la dispara, a lo largo de su rumbo, y la marca con
 * PROJ_FROM_START. */
void Bullet_PullBack(Obj *bullet, Obj *shooter) {
    SVECTOR dir;
    SVECTOR toShooter;
    s32 dist;
    ProjectileCtl *ctl;

    ctl = bullet->ctl;
    setVector(&dir, bullet->m.m[0][2], bullet->m.m[1][2], bullet->m.m[2][2]);
    setVector(&toShooter, (bullet->pos.x >> 16) - (shooter->pos.x >> 16), 0,
              (bullet->pos.z >> 16) - (shooter->pos.z >> 16));
    dist = inl_Dist(&toShooter);
    dist -= dist >> 2;
    bullet->pos.x += ((-dir.vx * dist) >> 12) << 16;
    bullet->pos.y += ((-dir.vy * dist) >> 12) << 16;
    bullet->pos.z += ((-dir.vz * dist) >> 12) << 16;
    ctl->flags |= PROJ_FROM_START;
}

/* x + [-s, s) en 16.16. */
static inline s32 inl_Jitter(s32 x, s16 s) {
    return x + (RAND_SIGNED(s) << 16);
}

/* x + [-s/2, s/2) en 16.16 (con s == 0 suma s >> 1, que es 0). */
static inline s32 inl_JitterHalf(s32 x, s16 s) {
    return x + ((s == 0 ? s >> 1 : (-s >> 1) + inl_Rand(s)) << 16);
}

/* Arma de enemigo número w. */
static inline EnemyWeapon *inl_EnemyWeapon(u8 w) {
    EnemyWeapon *weapon = g_EnemyWeapons;

    return weapon + w;
}

/* Disparo de un enemigo contra tgt con el arma weaponIdx, según EnemyCtl.fireState: ráfaga con pausas o un tiro
   apuntado. */
void Enemy_Fire(Obj *obj, Obj *tgt, u8 weaponIdx, Attachment *part) {
    EntityDefEnemy *edef;
    u16 spread;
    Obj *o;
    s32 bank;
    s32 snd;
    SVECTOR pos;
    EnemyCtl *ctl = obj->ctl;

    edef = (EntityDefEnemy *) obj->entity->def;
    spread = obj->ai->aimSpread;
    switch (ctl->fireState) {
    case EFIRE_NONE:
        /* Sin disparar: corren las esperas. */
        ctl->shotWait = ctl->shotWait != 0 ? ctl->shotWait - 1 : 0;
        if (ctl->burstLeft == 0 && ctl->pauseLeft != 0) {
            ctl->pauseLeft--;
        }
        break;
    case EFIRE_ONCE:
        /* Un tiro al centro del blanco (cohete o bala) con la dispersión de la IA; menos en vertical si el jugador
           está agachado. */
        pos.vx = tgt->pos.x >> 16;
        pos.vy = (tgt->pos.y - (tgt->height >> 1)) >> 16;
        pos.vz = tgt->pos.z >> 16;
        if (inl_EnemyWeapon(weaponIdx)->kind == SHOT_ROCKET) {
            o = Rocket_Create(obj, inl_EnemyWeapon(weaponIdx)->barrelRear, inl_EnemyWeapon(weaponIdx)->barrelTip, &pos,
                              0, 0, 0, TYPE_ROCKET, OBJ_ENEMY_SHOT, 0x10000,
                              OBJ_PLAYER | OBJ_ENEMY | OBJ_DOG | OBJ_PROP | OBJ_SCENE);
            if (o != NULL) {
                EnemyWeapon *weapon;

                o->rot.x = inl_Jitter(o->rot.x, spread);
                o->rot.y = inl_Jitter(o->rot.y, spread);
                o->speed = 0x820000;
                ((ProjectileCtl *) o->ctl)->life *= 2;
                weapon = inl_EnemyWeapon(weaponIdx);
                if ((snd = weapon->snd) >= 0) {
                    s32 bank;

                    if (weapon->sndBank < 0) {
                        bank = obj->render->def->soundBank;
                    } else {
                        bank = weapon->sndBank;
                    }
                    Sound_Play(bank, snd, obj, 0x10000, 0, 0x10000, 0x1800, 0, 0, 3, 0);
                }
            }
        } else {
            o = Bullet_Create(obj, inl_EnemyWeapon(weaponIdx)->barrelRear, inl_EnemyWeapon(weaponIdx)->barrelTip, &pos,
                              part, 0, 0, edef->damage << 16, 0, 0, TYPE_ENEMY_BULLET, OBJ_ENEMY_SHOT, 0,
                              OBJ_PLAYER | OBJ_PROP | OBJ_SCENE);
            if (o != NULL) {
                Bullet_PullBack(o, obj);
                if (((PlayerCtl *) g_pPlayerObj->ctl)->flags & PL_CROUCHED) {
                    o->rot.x = inl_JitterHalf(o->rot.x, spread);
                    o->rot.y = inl_Jitter(o->rot.y, spread);
                } else {
                    o->rot.x = inl_Jitter(o->rot.x, spread);
                    o->rot.y = inl_Jitter(o->rot.y, spread);
                }
            }
        }
        Flash_Trigger(&ctl->flash);
        ctl->fireState = EFIRE_NONE;
        break;
    case EFIRE_BURSTS:
    case EFIRE_AHEAD:
    case EFIRE_ANY_ANGLE:
        /* Ráfagas: cada pausa elige la siguiente ráfaga (balas y espera, con su parte al azar); en la ráfaga, un
           tiro cada shotWait fotogramas si el blanco está delante (±0x15E) o el modo no lo pide. Con el jugador
           agachado, las balas al blanco llevan una dispersión fija (±20 en cabeceo, ±90 en rumbo), no la de la IA. */
        if (ctl->pauseLeft == 0) {
            EnemyWeapon *base = g_EnemyWeapons;
            EnemyWeapon *weapon = &base[weaponIdx];

            ctl->pauseLeft = weapon->pause + RAND_OR0(weapon->pauseRnd);
            ctl->burstLeft = weapon->burst + RAND_OR0(weapon->burstRnd);
            ctl->shotWait = 0;
        } else if (ctl->shotWait == 0) {
            if (ctl->burstLeft != 0) {
                {
                    EnemyWeapon *weapon = inl_EnemyWeapon(weaponIdx);

                    ctl->shotWait = weapon->shotWait + RAND_OR0(weapon->shotWaitRnd);
                }
                if (ABS(Obj_AngleTo(obj, tgt)) < 0x15E || ctl->fireState == EFIRE_ANY_ANGLE ||
                    ctl->fireState == EFIRE_AHEAD) {
                    /* EFIRE_AHEAD tira hacia donde mira el arma; los demás, al blanco. */
                    if (ctl->fireState == EFIRE_AHEAD) {
                        if (inl_EnemyWeapon(weaponIdx)->kind == SHOT_ROCKET) {
                            o = Rocket_Create(obj, inl_EnemyWeapon(weaponIdx)->barrelRear,
                                              inl_EnemyWeapon(weaponIdx)->barrelTip, 0, 0, 0, 0, TYPE_ROCKET,
                                              OBJ_ENEMY_SHOT, 0x10000,
                                              OBJ_PLAYER | OBJ_ENEMY | OBJ_DOG | OBJ_PROP | OBJ_SCENE);
                            if (o != NULL) {
                                o->speed = 0x960000;
                                ((ProjectileCtl *) o->ctl)->life *= 2;
                            }
                        } else {
                            o = Bullet_Create(obj, inl_EnemyWeapon(weaponIdx)->barrelRear,
                                              inl_EnemyWeapon(weaponIdx)->barrelTip, 0, part, 0, 0, edef->damage << 16,
                                              0, 0, TYPE_ENEMY_BULLET, OBJ_ENEMY_SHOT, 0,
                                              OBJ_PLAYER | OBJ_PROP | OBJ_SCENE);
                            if (o != NULL) {
                                Bullet_PullBack(o, obj);
                            }
                        }
                    } else {
                        pos.vx = tgt->pos.x >> 16;
                        pos.vy = (tgt->pos.y - (tgt->height >> 1)) >> 16;
                        pos.vz = tgt->pos.z >> 16;
                        if (inl_EnemyWeapon(weaponIdx)->kind == SHOT_ROCKET) {
                            o = Rocket_Create(obj, inl_EnemyWeapon(weaponIdx)->barrelRear,
                                              inl_EnemyWeapon(weaponIdx)->barrelTip, &pos, 0, 0, 0, TYPE_ROCKET,
                                              OBJ_ENEMY_SHOT, 0x10000,
                                              OBJ_PLAYER | OBJ_ENEMY | OBJ_DOG | OBJ_PROP | OBJ_SCENE);
                            o->rot.x = inl_Jitter(o->rot.x, spread);
                            o->rot.y = inl_Jitter(o->rot.y, spread);
                            o->speed = 0x960000;
                            ((ProjectileCtl *) o->ctl)->life *= 2;
                        } else {
                            o = Bullet_Create(obj, inl_EnemyWeapon(weaponIdx)->barrelRear,
                                              inl_EnemyWeapon(weaponIdx)->barrelTip, &pos, part, 0, 0,
                                              edef->damage << 16, 0, 0, TYPE_ENEMY_BULLET, OBJ_ENEMY_SHOT, 0,
                                              OBJ_PLAYER | OBJ_PROP | OBJ_SCENE);
                            if (o != NULL) {
                                Bullet_PullBack(o, obj);
                                if (((PlayerCtl *) g_pPlayerObj->ctl)->flags & PL_CROUCHED) {
                                    o->rot.x += (RAND_OR0(40) - 20) << 16;
                                    o->rot.y += (RAND_OR0(180) - 90) << 16;
                                } else {
                                    o->rot.x = inl_Jitter(o->rot.x, spread);
                                    o->rot.y = inl_Jitter(o->rot.y, spread);
                                }
                            }
                        }
                    }
                    /* Fogonazo y sonido del arma; al acabar la ráfaga, REQ_BURST_END para el guion. */
                    Flash_Trigger(&ctl->flash);
                    {
                        EnemyWeapon *base = g_EnemyWeapons;
                        EnemyWeapon *weapon = &base[weaponIdx];

                        snd = weapon->snd;
                        if (snd >= 0) {
                            s32 range;

                            bank = weapon->sndBank;
                            if (bank < 0) {
                                bank = obj->render->def->soundBank;
                            }
                            range = 0;
                            if (weapon->kind == SHOT_ROCKET) {
                                range = 3;
                            }
                            Sound_Play(bank, snd, obj, 0x10000, 0, 0x10000, 0x1800, 0, 0, range, 0);
                        }
                    }
                    if (--ctl->burstLeft == 0) {
                        obj->request |= REQ_BURST_END;
                        ctl->burstLeft = 0;
                    }
                }
            } else {
                ctl->pauseLeft--;
            }
        } else {
            ctl->shotWait--;
        }
        break;
    }
    ctl->fireStatePrev = ctl->fireState;
}

RODATA_PAD(1);

#ifndef LEVEL2P
/* Efectos de un impacto en una pieza de un enemigo según la opción de violencia. */
void Enemy_SpawnHitFx(Obj *obj, s32 *type, s32 idx, DustPuff *dust, BloodDrop *blood) {
    VECTOR v;
    s32 gravity;
    s32 rx;
    s32 ry;
    s32 size;
    s32 life;
    s32 kind;
    s32 count;

    setVector(&v, obj->parts[idx].pos.vx << 16, obj->parts[idx].pos.vy << 16, obj->parts[idx].pos.vz << 16);
    /* La opción de violencia rebaja el efecto: sin sangre, todo es polvo; con poca, los chorros son gotas. */
    switch (g_LevelParams.goreLevel) {
    case 0:
        if (*type == 1 || *type == 4 || *type == 8) {
            *type = 2;
        }
        break;
    case 1:
        if (*type == 4 || *type == 8) {
            *type = 1;
        }
        break;
    case 2:
        break;
    }
    /* 1: gotas (menos con violencia 1); 2: polvo; 4: chorro, casi siempre corto; 8: gotas en racimo o, una de cada
       cinco, un chorro largo. Solo 1 y 2 ponen la variable a 0: con violencia 2 (las demás pasan 4 y 8 a 1 o 2), 4 y
       8 se repiten cada fotograma mientras el programa de animación no la cambie. La función no devuelve nada. */
    kind = *type;
    switch (kind) {
    case 1:
        if (g_LevelParams.goreLevel == kind) {
            Blood_Add(blood, &v, 0xB, 0x19, 8, 10, ((rand() * 10) >> 15) + 0xF, 0x10000, 4);
        } else {
            Blood_Add(blood, &v, 0xF, 0x23, 0xA, 0xC, ((rand() * 15) >> 15) + 0x14, 0x10000, 4);
        }
        *type = 0;
        break;
    case 2:
        DustPuff_Add(dust, (Vec3 *) &v);
        *type = 0;
        break;
    case 4:
        life = (rand() * 100) >> 15;
        rx = inl_Rand(8) + 6;
        gravity = 0x60000;
        ry = ((rand() * 18) >> 15) + 6;
        size = ((rand() * 15) >> 15) + 15;
        if (life < 70) {
            life = 20;
        } else {
            life = 500;
        }
        Blood_Add(blood, &v, 1, life, rx, ry, size, gravity, kind);
        break;
    case 8:
        life = (rand() * 100) >> 15;
        size = ((rand() * 10) >> 15) + 5;
        if (life < 80) {
            life = 15;
            rx = 6;
            ry = 8;
            gravity = 0x10000;
            count = 5;
        } else {
            life = 500;
            rx = inl_Rand(8) + 6;
            ry = ((rand() * 18) >> 15) + 6;
            gravity = 0x60000;
            count = 1;
        }
        Blood_Add(blood, &v, count, life, rx, ry, size, gravity, 4);
        break;
    }
}

/* Pieza `i` de un objeto (el índice delante de la base, como el original). */
static __inline__ ObjPart *inl_ObjPart(Obj *obj, s32 i) {
    return ELEM(obj->parts, i);
}

/* Aplica una orden a los accesorios del enemigo elegidos por máscara (soltar, lanzar granada, ocultar, mostrar,
 * cambiar de articulación). */
void Enemy_SetAttachments(Obj *obj, s32 cmd, AttachmentDef *adefs, s32 joint) {
    AttachList *list = &((EnemyCtl *) obj->ctl)->parts;
    s32 i = 0;

    WHILE(i < list->n) {
        Attachment *att;

        att = &list->part[i];
        /* Los bits bajos de `cmd` eligen los accesorios; los que ya caen no cuentan. */
        if (((cmd >> i) & 1) && !(att->flags & (ATT_FALLING | ATT_LANDED))) {
            if (cmd & ATTC_JOINT) {
                att->joint = joint;
            } else if (cmd & ATTC_HIDE) {
                att->flags = (att->flags & ~ATT_SHOWN) | ATT_USED;
            } else if (cmd & ATTC_SHOW) {
                att->flags = (att->flags | ATT_SHOWN) & ~ATT_USED;
            } else if ((cmd & ATTC_DROP_GRENADE) && (1 << i) == 4) {
                if (att->flags & ATT_SHOWN) {
                    Obj *grenade = Grenade_Create(obj, MODEL_GERMAN_GRENADE, att->joint, att->joint, 90, 0, 0, 0, 0);

                    if (grenade != NULL) {
                        grenade->vel.y = 0xFFFF0000;
                        grenade->collideMask = OBJ_PLAYER | OBJ_ENEMY | OBJ_DOG | OBJ_PROP | OBJ_SCENE;
                    }
                    att->flags = (att->flags | ATT_USED) & ~ATT_SHOWN;
                }
            } else if (cmd & ATTC_THROW) {
                if ((att->flags & ATT_SHOWN) && att->render.def->id == MODEL_GERMAN_GRENADE) {
                    SVECTOR v;
                    s32 d;
                    s32 speed;
                    Obj *grenade;

                    v.vx = g_pPlayerObj->pos.x >> 16;
                    v.vy = (g_pPlayerObj->pos.y - (g_pPlayerObj->height >> 1)) >> 16;
                    v.vz = g_pPlayerObj->pos.z >> 16;
                    /* Fuerza según la distancia al jugador pasados 700 (de 30 a 100, +5 más allá de 1300; el
                       original suma lo mismo en los dos tramos) y, lejos, más alta. */
                    d = Obj_DistXZ(obj, g_pPlayerObj) - 700;
                    d = d < 0 ? 0 : d;
                    speed = (d >> 4) + 30;
                    speed = MIN(speed, 100);
                    if (d > 2000) {
                        speed += 5;
                    } else if (d > 1300) {
                        speed += 5;
                    }
                    grenade = Grenade_Create(obj, MODEL_GERMAN_GRENADE, att->joint, att->joint, 90, speed, &v, 0, 0);
                    if (grenade != NULL) {
                        grenade->vel.y = 0xFFE20000;
                        grenade->collideMask = OBJ_PLAYER | OBJ_ENEMY | OBJ_DOG | OBJ_PROP | OBJ_SCENE;
                        if (d > 2000) {
                            grenade->vel.y = 0xFFDD0000;
                        }
                    }
                    att->flags = (att->flags | ATT_USED) & ~ATT_SHOWN;
                }
            } else if (cmd & ATTC_THROW_FWD) {
                if ((att->flags & ATT_SHOWN) && att->render.def->id == MODEL_GERMAN_GRENADE) {
                    SVECTOR v;
                    s32 ang;
                    s32 d;
                    s32 speed;
                    Obj *grenade;

                    v.vx = (g_pPlayerObj->pos.x >> 16) - (obj->pos.x >> 16);
                    v.vy = 0;
                    v.vz = (g_pPlayerObj->pos.z >> 16) - (obj->pos.z >> 16);
                    VectorNormalSS(&v, &v);
                    ang = ratan2(v.vx, v.vz);
                    /* Hacia el jugador por el suelo, con fuerza de 50 a 150. */
                    d = Obj_DistXZ(obj, g_pPlayerObj) - 700;
                    d = d < 0 ? 0 : d;
                    speed = (d >> 4) + 50;
                    speed = MIN(speed, 150);
                    grenade = Grenade_Create(obj, MODEL_GERMAN_GRENADE, att->joint, att->joint, 90, speed, 0, 0, 0);
                    if (grenade != NULL) {
                        grenade->rot.y = ang << 16;
                        grenade->collideMask = OBJ_PLAYER | OBJ_ENEMY | OBJ_DOG | OBJ_PROP | OBJ_SCENE;
                    }
                    att->flags = (att->flags | ATT_USED) & ~ATT_SHOWN;
                }
            } else if (!(att->flags & ATT_USED)) {
                /* Si no, lo suelta: lo pasa al mundo (desde la articulación o con su giro), cambia el modelo si la
                   definición lo pide y lo lanza con sus parámetros. */
                if (att->joint == 0) {
                    att->pos.x = inl_ObjPart(obj, joint)->pos.vx << 16;
                    att->pos.y = inl_ObjPart(obj, joint)->pos.vy << 16;
                    att->pos.z = inl_ObjPart(obj, joint)->pos.vz << 16;
                } else {
                    Matrix_ToAngles(att, &att->rot);
                    att->joint = 0;
                }
                if (adefs[i].model != 0 && att->render.def->id != adefs[i].model) {
                    FreeRenderObject(&att->render, NULL, 0);
                    RenderObj_InitByType(&att->render, adefs[i].model, 0x156, NULL);
                }
                Attachment_Launch(att, g_pPlayerObj, adefs[i].speed, adefs[i].velY, adefs[i].life, adefs[i].friction,
                                  adefs[i].launchArg6, adefs[i].gravity, adefs[i].maxBounces, adefs[i].spin, cmd);
                Handle_Set(&att->render.hOwner, 0);
                att->render.owner = 0;
                att->flags |= ATT_SHOWN | ATT_FALLING;
            }
        }
        i++;
    }
}

/* Manejador onTouch del enemigo: con el choque con otro objeto se detiene y, con el modo 4, gira para rodear el obstáculo. */
s32 Enemy_OnTouch(Obj *obj, Obj *other) {
    SVECTOR n;
    s32 ret = 0;
    s32 f = Obj_Collide(obj, other, &n, ret);

    if (f != 0) {
        ret = 1;
        /* Bit 0 del choque: se para y queda tocado; bit 1: ha dado contra una pared. */
        if (f & ret) {
            obj->speed = 0;
            obj->state |= ST_BUMPED;
        } else if (f & 2) {
            obj->request |= REQ_HIT_WALL;
        }
        /* Esquiva el objeto: se pone paralelo a la superficie del choque, hacia el lado del otro (o al contrario si
           hay pared en ese lado). */
        if (obj->ai->modes & AI_WALLS) {
            SVECTOR a;
            SVECTOR b;
            SVECTOR c;
            s32 ang;
            s32 v;

            setVector(&a, obj->m.m[0][2], 0, obj->m.m[2][2]);
            b.vx = (other->pos.x >> 16) - (obj->pos.x >> 16);
            b.vy = 0;
            b.vz = (other->pos.z >> 16) - (obj->pos.z >> 16);
            gte_ldopv1SV(&a);
            gte_ldopv2SV(&b);
            gte_op12();
            gte_stsv(&c);
            ang = ratan2(n.vx, n.vz);
            if (c.vy < 0) {
                if (obj->ai->status & AIS_WALL_SIDE2) {
                    v = ang + 0x400;
                } else {
                    v = ang - 0x400;
                }
            } else {
                if (obj->ai->status & AIS_WALL_SIDE1) {
                    v = ang - 0x400;
                } else {
                    v = ang + 0x400;
                }
            }
            obj->rot.y = v << 16;
            Obj_UpdateMatrix(obj);
            obj->ai->status |= AIS_TURNED_OBJ;
        }
    }
    return ret;
}

/* Mientras está recibiendo un golpe (ST_HIT_FRONT|BACK, cada fotograma), el enemigo da la voz: rehace la cola con su
   posición y hasta 5 compañeros que pueden oírla (bit 9 de sus variables). */
void Enemy_AlertOthers(Obj *obj) {
    s32 n = -1;

    if (obj->state & (ST_HIT_FRONT | ST_HIT_BACK)) {
        Obj *o;

        Handle_Set(&g_AlertQueue.caller, obj);
        g_AlertQueue.count = 0;
        o = g_pObjectList;
        WHILE(o != NULL) {
            if ((o->type == TYPE_SOLDIER || o->type == TYPE_DOG) && o != obj && n < 4 &&
                Obj_GetVar(VAR_BITS + 9, o) != 0) {
                n++;
                Handle_Set(&g_AlertQueue.others[n], o);
                g_AlertQueue.count = n + 1;
            }
            o = o->next;
        }
        g_AlertQueue.pos.vx = obj->pos.x >> 16;
        g_AlertQueue.pos.vy = obj->pos.y >> 16;
        g_AlertQueue.pos.vz = obj->pos.z >> 16;
    }
}

/* Sin alarma ni punto de alarma. */
void Alarm_Reset(void) {
    g_AlarmPoint = -1;
    g_pAlarmObj = 0;
    g_AlertQueue.count = 0;
}

/* Atiende la voz de alerta: saca de la cola el último compañero apuntado y, si ve al que la da (Ai_CanSee con el
   alcance de vista del que la da), le pone REQ_ALERTED, que atiende su programa de animación. */
void Enemy_AlertStep(void) {
    s32 r = 0;
    s32 k = g_AlertQueue.count;
    s32 j = k - 1;

    if (k > 0) {
        Obj *a;
        Obj *b;
        s32 ok;

        { Obj *t = ObjFromHandle(g_AlertQueue.caller); a = t; }
        { s32 o = j << 2; b = ObjFromHandle(*(s32 *) OFF_PTR(g_AlertQueue.others, o)); }
        ok = 0;
#ifdef PORT
        /* El que da la voz o el compañero ya no está (su hueco de g_ObjectTable es NULL): el original lee igualmente su
           handle en la memoria baja de la PS1, que no es de ese objeto, y lo da por caducado. */
        if (a != NULL && b != NULL)
#endif
        if (Handle_IsStale(&a->handle) == 0) {
            ok = Handle_IsStale(&b->handle) == 0;
        }
        if (ok) {
            r = Ai_CanSee(b, a, 0, a->ai->sightRange, 1, 0);
        }
        if (r != 0) {
            b->request |= REQ_ALERTED;
        }
        g_AlertQueue.count--;
    }
}

ASM_PAD(1);
#endif
