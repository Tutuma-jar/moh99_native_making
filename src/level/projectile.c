/* Proyectiles y armas: balas, granadas, cohetes, munición del HUD. */
#include "game.h"

MATRIX *RotMatrixX(long, MATRIX *);
void SetLineG2(void *);
extern char *g_AmmoText0;
extern char *g_AmmoText1;
extern char *g_AmmoText2;
extern char *g_AmmoText3;
extern char *g_AmmoText4;
extern char *g_AmmoText5;
extern char *g_AmmoText6;
extern char *g_AmmoText8;
extern char *g_AmmoText9;
extern char *g_AmmoText10;
extern char *g_AmmoText11;
extern char *g_AmmoText12;
extern char *g_AmmoText7;

/* Sonido de una explosión (una de las dos muestras al azar), más fuerte en la granada y el cohete. */
void Explosion_PlaySound(Obj *obj) {
    s16 n;

    /* Suena una de las dos muestras de explosión dos veces en la granada y el cohete y una en lo demás, más la de
       después del `switch`: tres y dos. */
    switch (obj->type) {
    case TYPE_GRENADE:
        Sound_Play(0, (s16) (inl_Rand(2) + SND0_EXPLOSION_A), obj, 0x40000, 0, 0x10000, 0x40AC, 0, 0, 3, 0);
        n = (inl_Rand(2) + SND0_EXPLOSION_A);
        Sound_Play(0, n, obj, 0x40000, 0, 0x10000, 0x40AC, 0, 0, 3, 0);
        break;
    case TYPE_ROCKET:
        Sound_Play(0, (s16) (inl_Rand(2) + SND0_EXPLOSION_A), obj, 0x40000, 0, 0x10000, 0x40AC, 0, 0, 3, 0);
        n = (inl_Rand(2) + SND0_EXPLOSION_A);
        Sound_Play(0, n, obj, 0x40000, 0, 0x7FFF, 0x40AC, 0, 0, 3, 0);
        break;
    default:
        n = (inl_Rand(2) + SND0_EXPLOSION_A);
        Sound_Play(0, n, obj, 0x40000, 0, 0x10000, 0x40AC, 0, 0, 3, 0);
        break;
    }
    Sound_Play(0, n, obj, 0x40000, 0, 0x10000, 0x40AC, 0, 0, 3, 0);
}

/* Suma munición de reserva a una ranura, hasta su máximo, y suena. */
void Player_AddAmmo(Obj *obj, s32 slot, s32 count) {
    WeaponDef *w;
    WeaponDef *weapons;
    s32 i;
    PlayerCtl *ctl = obj->ctl;

    /* Sin el arma (-1), la cantidad tal cual; con ella, sumada hasta el máximo. */
    if (ctl->ammo[slot] < 0) {
        ctl->ammo[slot] = count;
    } else {
        s32 m = ctl->ammo[slot] + count;

        ctl->ammo[slot] = m < ctl->ammoMax[slot] ? m : ctl->ammoMax[slot];
    }
    Player_UpdateAmmoText(obj);
    i = (s8) SLOTS(ctl)[slot];
    weapons = g_Weapons;
    w = &weapons[i];
    /* El sonido de recarga del arma de esa ranura, de su banco o del de su modelo. */
    if (w->reloadSnd >= 0) {
        s32 flags = (weapons[ctl->weapon].flags >> 3) & 2;
        s32 bank = w->reloadBank;

        if (bank < 0) {
            bank = w->def->soundBank;
        }
        Sound_Play(bank, w->reloadSnd, obj, 0x10000, 0, 0x7FFF, 0, 0, 0, 0, flags);
    }
}

typedef struct { u8 r, g, b, pad; } L2Col;

/* Impacto de bala contra algo duro: una muestra de rebote al azar y un chispazo naranja en la posición del proyectil. */
void Projectile_Sparks(Obj *obj) {
    L2Col a, b;

    a.r = 0xF0;
    a.g = 0x48;
    a.b = 0;
    b.r = 0x40;
    b.g = 0x10;
    b.b = 0;
    Sound_Play(0, SND0_RICOCHET + ((rand() * 7) >> 15), obj, 0x30000, 0, 0x10000, 0x7FFF, 0, 0, 3, 0);
    Sparks_Spawn(&obj->pos.x, &obj->hitNormal, 0xC00, (s8 *) &a, (s8 *) &b);
}

/* Cabeceo y rumbo de un vector de dirección. */
void Vec_DirToAngles(SVECTOR *dir, s32 *pitch, s32 *yaw) {
    s32 x;
    s32 y;
    s32 z;
    s32 angle = ratan2(dir->vx, dir->vz);

    *yaw = angle << 16;
#ifdef PORT
    gte_sqr_r(dir->vx, angle, dir->vz);
    gte_stmac(x, y, z);
#else
    __asm__ volatile(GTE_INSNS("mtc2 %3, $9\n\tmtc2 %4, $10\n\tmtc2 %5, $11\n\tnop\n\tnop\n\tcop2 0x0A00428\n\t"
                               "mfc2 %0, $25\n\tmfc2 %1, $26\n\tmfc2 %2, $27")
                     : "=r"(x), "=r"(y), "=r"(z) : "r"(dir->vx), "r"(angle), "r"(dir->vz));
#endif
    x += z;
    *pitch = -((ratan2(dir->vy, SquareRoot0(x))) << 16);
}

/* El proyectil choca con el escenario. Rebota o estalla y hace daño a lo que hay cerca. */
s32 Projectile_OnCollide(Obj *obj, s32 hitFlags) {
    ProjectileCtl *ctl;
    s32 t;
    u32 dist;
    s32 flags = obj->flags2;

    ctl = obj->ctl;
    /* Una bala aplaza el choque con el escenario hasta Obj_CollideAll del mismo fotograma, que la traza contra los
       objetos y, si sigue pendiente, la vuelve a llamar; entonces deja marca y esquirlas. */
    if (flags & OBJ2_BULLET) {
        if (!(flags & OBJ2_HIT_PENDING)) {
            obj->flags2 = flags | OBJ2_HIT_PENDING;
            ctl->hitFlags = hitFlags;
            return 1;
        }
        obj->flags2 = flags & ~OBJ2_HIT_PENDING;
        hitFlags = ctl->hitFlags;
        if (flags & OBJ2_LEAVES_DECAL) {
            if (Decal_Add(&obj->trace.point) != 0) {
                obj->pos.x = obj->trace.point.vx << 16;
                obj->pos.y = obj->trace.point.vy << 16;
                obj->pos.z = obj->trace.point.vz << 16;
            }
            if (!(ctl->flags & PROJ_RICOCHETS)) {
                s32 n = ((rand() * 3) >> 15) + 2;

                Debris_Create(&obj->pos, 1, n, 0x1E, 0x19, 0xF, 0x64, 0x3F4, 0xE0, 0x3E0, 0xFE, 0xF, 0x10000, 1,
                              inl_Rand(4) + 6);
            }
        }
    }
    /* Rebote: pierde un tercio de la velocidad; si toca el suelo bajando poco, rueda (Obj_Move lo ha dejado en floorY con
       move.y a 0 y, si rebotaba, vel.y invertida: rueda si vel.y + accelY > 0, que el paso siguiente volvería a pasar
       del suelo; tras un aterrizaje lento vel.y es 0 y rueda siempre). Sonido de rebote (de granada o genérico). */
    if ((hitFlags & (COLL_FLOOR | COLL_WALL)) || (ctl->flags & PROJ_RICOCHETS)) {
        ctl->flags |= PROJ_HIT_NOW;
        if ((ctl->flags & PROJ_STOPS) && (hitFlags & COLL_FLOOR)) {
            obj->flags &= ~OBJ_BOUNCES;
        } else if ((ctl->flags & PROJ_BOUNCES) || (ctl->flags & PROJ_RICOCHETS)) {
            if (!(ctl->flags & PROJ_ROLLING)) {
                if (!(ctl->flags & PROJ_KEEPS_SPEED)) {
                    obj->speed -= obj->speed / 3;
                    if (obj->speed < 0) {
                        obj->speed = 0;
                    }
                    if ((hitFlags & COLL_FLOOR) && (obj->floorY < obj->pos.y + obj->vel.y + ctl->accelY + obj->move.y)) {
                        ctl->flags = (ctl->flags & ~(PROJ_ACCEL_Y | PROJ_BOUNCES)) | PROJ_ROLLING;
                        obj->onGround = 1;
                        obj->vel.y = 0;
                        obj->rot.x = 0;
                        obj->flags = (obj->flags & ~OBJ_BOUNCES) | (OBJ_COLLIDES | OBJ_GRAVITY);
                        ctl->spinVel.x = 0;
                        if (obj->speed < 0x1E0000) {
                            obj->speed = ctl->prevSpeed = 0x1E0000;
                        }
                    }
                }
                if (obj->type != TYPE_GRENADE) {
                    Sound_Play(0, SND0_RICOCHET + ((rand() * 7) >> 15), obj, 0x30000, 0, 0x10000, 0x7FFF, 0, 0, 3, 0);
                } else {
                    Sound_Play(1, inl_Rand(2) + 7, obj, 0x40000, 0, 0x10000, 0x40AC, 0, 0, 0, 0);
                }
                if (!(ctl->flags & PROJ_KEEPS_SPEED)) {
                    ctl->accelY = 0xA0000;
                    obj->vel.y >>= 2;
                }
            }
        }
        if ((ctl->flags & PROJ_SMOKE) && (hitFlags & COLL_FLOOR)) {
            setVec3(&(ctl->smoke)->vel, 0, -100, 0);
        }
        /* Lo que rebota sale reflejado en la normal; una granada que rueda avisa a los enemigos y perros a menos de
           1200 (REQ_GRENADE_NEAR) y al más cercano le pide: si es un perro, cogerla; si es un soldado, tirarse al suelo
           con tres o más cerca y, si no, cogerla a menos de 1000. Con una de esas peticiones, las piezas de la granada dejan
           de chocar. */
        if (ctl->flags & PROJ_RICOCHETS) {
            SVECTOR sa;
            SVECTOR sr;

            if (!(obj->flags & OBJ_BOUNCES)) {
                obj->speed = ctl->prevSpeed;
            }
            if (!(ctl->flags & PROJ_KEEPS_SPEED)) {
                if (ctl->flags & PROJ_ROLLING) {
                    obj->speed -= obj->speed >> 1;
                    if (obj->speed < 0) {
                        obj->speed = 0;
                    }
                    if (ctl->flags & PROJ_ALERTS) {
                        Obj *o = g_pObjectList;
                        Obj *best = NULL;
                        u32 bestd = 0x7FFFFFFF;
                        u8 count = 0;

                        for (; o != NULL; o = o->next) {
                            switch (o->type) {
                            case TYPE_SOLDIER:
                            case TYPE_DOG:
                                if (o->flags & (OBJ_DELETED | OBJ_DEAD)) {
                                    break;
                                }
                                dist = Obj_DistXZ(obj, o);
                                if (dist < 1200) {
                                    count++;
                                    o->request |= REQ_GRENADE_NEAR;
                                    if (best == NULL || dist < bestd) {
                                        best = o;
                                        bestd = dist;
                                    }
                                }
                                break;
                            }
                        }
                        if (best != NULL) {
                            if (best->type == TYPE_DOG) {
                                best->request |= REQ_GRENADE_GRAB;
                                Obj_SetPartKinds(obj, 0xFFFF, PART_OFF, -1, -1);
                            } else if (count >= 3) {
                                best->request |= REQ_GRENADE_DIVE;
                                Obj_SetPartKinds(obj, 0xFFFF, PART_OFF, -1, -1);
                            } else if (bestd < 1000) {
                                best->request |= REQ_GRENADE_GRAB;
                                Obj_SetPartKinds(obj, 0xFFFF, PART_OFF, -1, -1);
                            }
                        }
                        ctl->flags &= ~PROJ_ALERTS;
                    }
                } else if (hitFlags & COLL_WALL) {
                    obj->speed -= obj->speed / 3;
                    if (obj->speed < 0) {
                        obj->speed = 0;
                    }
                }
                ctl->spinVel.x >>= 1;
                ctl->spinVel.y >>= 1;
            }
            setVector(&sa, obj->m.m[0][2], 0, obj->m.m[2][2]);
            inl_Scale(-(inl_DotRow(&sa, &obj->hitNormal) >> 17), &obj->hitNormal, &sr);
            sa.vx += sr.vx;
            sa.vz += sr.vz;
            Vec_DirToAngles(&sa, &obj->rot.x, &obj->rot.y);
            obj->rot.z = 0;
            if ((obj->rot.x ^ ctl->spin.x) >= 0) {
                ctl->spinVel.x = -ctl->spinVel.x;
            }
            if ((obj->rot.y ^ ctl->spin.y) >= 0) {
                ctl->spinVel.y = -ctl->spinVel.y;
            }
            if (ctl->spinVel.x == 0 && ctl->spinVel.y == 0) {
                ctl->spin = obj->rot;
            }
            if (obj->rot.x > 0) {
                t = obj->vel.y;
                if (t < 0) {
                    t = -t;
                }
                obj->vel.y = t;
            }
        }
    }
    /* Sin espoleta, estalla o se deshace al chocar. */
    if (!(ctl->flags & PROJ_FUSE)) {
        if (ctl->flags & PROJ_EXPLODES) {
            Explosion_Create(obj, 0xA, 0xC, 0x82, 0x10000, 0x1000, 0x40000, 5, 0);
            Debris_Create(&obj->pos, 5, ((rand() * 5) >> 15) + 0xF, 0x28, 0x19, 0x50, 0x1E, 0x3FF, 0x3F, 0x3E0, 0xFF,
                          1, 0x17FFF, 0, 0);
            Explosion_PlaySound(obj);
        } else {
            Projectile_Sparks(obj);
        }
        t = (((rand() & 0x3FF) - 0x200) << 16) + 0x08000000;
        obj->rot.y += t;
        if (obj->rot.y > 0x10000000) {
            obj->rot.y -= 0x10000000;
        }
        Obj_Delete(obj);
    }
    return 1;
}

/* El proyectil toca un objeto. Mira si de verdad le da le hace daño y deja el efecto del impacto. */
s32 Projectile_OnTouch(Obj *obj, Obj *other) {
    ProjectileCtl *ctl;
    s32 hit = 0;

    ctl = obj->ctl;
    /* Nunca al que disparó ni a otro proyectil. */
    if (Handle_IsObject(&ctl->hShooter, &other) != 0) {
        return hit;
    }
    if (!IS_PROJECTILE(other)) {
        SVECTOR pos;
        SVECTOR n;
        s32 r;

        {
            /* Una bala traza su recorrido del fotograma contra el objeto (punto y normal del impacto); el resto,
               choque de volúmenes. */
            s32 flags2 = obj->flags2;
            s32 d50 = 0x7FFF;

            if (flags2 & OBJ2_BULLET) {
                s32 planeFlags;

                r = Obj_TraceMove(obj, other, &d50, &pos, &n, &planeFlags);
            } else {
                r = Obj_Collide(obj, other, &n, 0);
            }
        }
        if (r == 0) {
            return hit;
        }
        hit = 0;
        /* Contra una caja no cuenta ni se borra. Si no, el proyectil se queda en el punto del impacto. */
        if (other->type != TYPE_BOX) {
            hit = 1;
            if (obj->flags2 & OBJ2_BULLET) {
                setVec3(&obj->pos, pos.vx << 16, pos.vy << 16, pos.vz << 16);
                setVector(&obj->hitNormal, -n.vx, -n.vy, -n.vz);
            } else {
                obj->hitNormal = n;
            }
            /* Uno que explota lo hace aquí (la explosión hereda que el blanco cuenta aciertos) y desaparece. */
            if (ctl->flags & PROJ_EXPLODES) {
                Obj *explosion;

                obj->hitNormal.vz = 0;
                obj->hitNormal.vy = 0;
                obj->hitNormal.vx = 0;
                explosion = Explosion_Create(obj, 6, 6, 0x4B, 0x10000, 0x1000, 0x40000, 5, 0);
                if (explosion != NULL && (other->flags & OBJ_HIT_COUNTED)) {
                    explosion->flags2 |= OBJ2_HIT_COUNTED;
                }
                Explosion_PlaySound(obj);
                Obj_Delete(obj);
                return hit;
            }
            /* Contra algo que tapa la vista: chispazo y de 2 a 4 esquirlas. Contra un soldado, sonido de carne. */
            if (other->flags2 & OBJ2_BLOCKS_SIGHT) {
                s32 k;

                Projectile_Sparks(obj);
                k = ((rand() * 3) >> 15) + 2;
                Debris_Create(&obj->pos, 1, k, 0x1E, 0x19, 0xF, 100, 0x3F4, 0xE0, 0x3E0, 0xFE, 0xF, 0x10000, 1,
                              inl_Rand(4) + 6);
            }
            if (other->type == TYPE_SOLDIER) {
                Sound_Play(0, (rand() >> 15) + SND0_HIT_A, obj, 0x20000, 0, 0x10000, 0x4CCD, 0, 0, 0, 0);
            }
            Obj_Delete(obj);
        }
        /* La bala avisa también al objeto tocado. */
        if (obj->flags2 & OBJ2_BULLET) {
            if (other->onTouch != NULL) {
                other->onTouch(other, obj);
            }
        }
    }
    return hit;
}

/* Daño a un proyectil. Si no viene de su tirador, de otro proyectil ni del tipo 0x25: el daño por defecto y, si estalla
   (PROJ_EXPLODES), su explosión con sonido; si no, un quejido si dio a un soldado; en los dos casos se borra.
   Devuelve 1 si lo dañó. */
s32 Projectile_OnDamage(Obj *obj, s32 hit, Obj *other, s32 part) {
    ProjectileCtl *ctl;
    s32 r = 0;

    ctl = obj->ctl;
    if (Handle_IsObject(&ctl->hShooter, &other) != 0) {
        return r;
    }
    /* Un golpe que no sea de otro proyectil (ni del tipo 0x25): el que estalla explota; el resto se borra, con un
       quejido si dio a un soldado. El punto medio con la pieza del causante se calcula y no se usa. */
    if (!IS_PROJECTILE(other) && other->type != 0x25) {
        VECTOR mid;
        s32 *partPos;

        Obj_DefaultOnDamage(obj, hit, other, part);
        r = 1;
        if (ctl->flags & PROJ_EXPLODES) {
            obj->hitNormal.vz = 0;
            obj->hitNormal.vy = 0;
            obj->hitNormal.vx = 0;
            Explosion_Create(obj, 6, 6, 0x4B, 0x10000, 0x1000, 0x40000, 5, 0);
            Explosion_PlaySound(obj);
            Obj_Delete(obj);
            return r;
        }
        if (other->type == TYPE_SOLDIER) {
            Sound_Play(0, (rand() >> 15) + SND0_HIT_A, obj, 0x20000, 0, 0x10000, 0x4CCD, 0, 0, 0, 0);
        }
        Obj_Delete(obj);
        partPos = (s32 *) &other->parts[part].pos; /* con part = -1 (Obj_Move) lee antes de la tabla; no se usa */
        mid.vx = ((partPos[0] << 16) + obj->pos.x) >> 1;
        mid.vy = ((partPos[1] << 16) + obj->pos.y) >> 1;
        mid.vz = ((partPos[2] << 16) + obj->pos.z) >> 1;
    }
    return r;
}

/* OnDamage de la granada: salvo de su lanzador, de otros proyectiles (0x13F0–0x13F9) o de una caja (TYPE_BOX), el daño
   por defecto y, si explota (PROJ_EXPLODES), su explosión con sonido y se borra; devuelve 1 si la dañó. */
s32 Grenade_OnDamage(Obj *obj, s32 hit, Obj *other, s32 part) {
    s32 r = 0;
    ProjectileCtl *proj;

    proj = obj->ctl;
    if (Handle_IsObject(&proj->hShooter, &other) == 0) {
        s32 type = other->type;

        /* No la dañan su lanzador, otros proyectiles (tipos 0x13F0–0x13F9) ni las cajas. */
        if ((type - 0x13F0) >= 0xAU) {
            if (type != TYPE_BOX) {
                Obj_DefaultOnDamage(obj, hit, other, part);
                if (proj->flags & PROJ_EXPLODES) {
                    obj->hitNormal.vz = 0;
                    obj->hitNormal.vy = 0;
                    obj->hitNormal.vx = 0;
                    Explosion_Create(obj, 6, 6, 0x4B, 0x10000, 0x1000, 0x40000, 5, 0);
                    Explosion_PlaySound(obj);
                    Obj_Delete(obj);
                }
                r = 1;
            }
        }
    }
    return r;
}

/* Peticiones de animación a una granada. Que la coja el enemigo o perro más cercano, que la despida o la
 * devuelva, o que la suelte. */
void Grenade_HandleRequests(Obj *obj) {
    s32 *hAttach2;
    s32 speed;
    s32 want;
    s32 dist;
    ProjectileCtl *proj;
    Obj *other;
    s32 request = obj->request;

    proj = obj->ctl;
    /* Despedirla sin cogerla (REQ_GRENADE_TOSS): sale hacia donde mira el enemigo o perro más cercano, girando, con
       algo más de espoleta (sin nadie, solo cae). */
    if (request & REQ_GRENADE_TOSS) {
        other = Obj_FindNearest(obj, OBJ_ENEMY | OBJ_DOG, -1);
        if (other == NULL) {
            obj->flags |= OBJ_GRAVITY | OBJ_BOUNCES | 0x4000000;
            proj->flags = PROJ_FUSE | PROJ_EXPLODES | PROJ_RICOCHETS | PROJ_BOUNCES;
            return;
        }
        obj->rot = other->rot;
        obj->speed = 0x190000;
        obj->vel.y = 0xFFDF0000;
        obj->onGround = 0;
        obj->flags |= OBJ_GRAVITY | OBJ_BOUNCES | 0x4000000;
        setVec3(&proj->spin, (((rand() << 0xC) >> 0xF) << 0x10), 0, 0);
        proj->spinVel.x = ((((rand() * 0x28A) >> 0xF) + 0xC8) << 0x10);
        proj->spinVel.y = (((rand() * 0x1E) >> 0xF) + 0xA) << 0x10;
        proj->flags = PROJ_FUSE | PROJ_EXPLODES | PROJ_RICOCHETS | PROJ_BOUNCES;
        proj->spinVel.z = 0;
        proj->life = (proj->life + 8);
        proj->fuse = (proj->fuse + 8);
        return;
    }
    /* Soltarla: se despega y cae. */
    if (request & REQ_GRENADE_DROP) {
        Handle_Set(&obj->hAttach, 0);
        obj->onGround = 0;
        obj->flags |= OBJ_GRAVITY | OBJ_BOUNCES | 0x4000000;
        proj->flags = PROJ_FUSE | PROJ_EXPLODES | PROJ_RICOCHETS | PROJ_BOUNCES;
        return;
    }
    /* Cogerla: se pega a la mano (articulación 0x11) del enemigo o perro más cercano, quieta, con 90 fotogramas de
       espoleta. */
    if (request & REQ_GRENADE_HELD) {
        other = Obj_FindNearest(obj, OBJ_ENEMY | OBJ_DOG, -1);
        if (other == NULL) {
            obj->flags |= OBJ_GRAVITY | OBJ_BOUNCES | 0x4000000;
            proj->flags = PROJ_FUSE | PROJ_EXPLODES | PROJ_RICOCHETS | PROJ_BOUNCES;
            return;
        }
        Handle_Set(&obj->hAttach, other);
        obj->attachJoint = 0x11;
        proj->life = 0x78U;
        proj->fuse = 0x5AU;
        setVec3(&proj->spin, 0, 0, 0);
        setVec3(&proj->spinVel, 0, 0, 0);
        proj->flags &= ~(PROJ_ACCEL_Y | PROJ_BOUNCES | PROJ_RICOCHETS);
        return;
    }
    if (!(request & REQ_GRENADE_THROW)) {
        return;
    }
    /* Tirarla desde la mano: hacia donde mira el enemigo o perro más cercano (normalmente el que la tiene), con más
       fuerza cuanto más lejos está el jugador. */
    other = Obj_FindNearest(obj, OBJ_ENEMY | OBJ_DOG, -1);
    hAttach2 = &obj->hAttach;
    if (other == NULL) {
        obj->flags |= OBJ_GRAVITY | OBJ_BOUNCES | 0x4000000;
        proj->flags = PROJ_FUSE | PROJ_EXPLODES | PROJ_RICOCHETS | PROJ_BOUNCES;
        Handle_Set(hAttach2, 0);
        return;
    }
    Handle_Set(hAttach2, 0);
    obj->rot = other->rot;
    dist = Obj_DistXZ(obj, g_pPlayerObj) - 0x2BC;
    dist = dist < 0 ? 0 : dist;
    speed = dist >> 6;
    obj->vel.y = 0xFFE70000;
    want = speed + 0x1E;
    if (dist > 2000) {
        want = speed + 0x23;
        obj->vel.y = 0xFFE20000;
    } else if (dist > 1300) {
        want = speed + 0x23;
    }
    speed = 0x41;
    if (want < 0x42) {
        speed = want;
    }
    obj->speed = (speed << 0x10);
    obj->onGround = 0;
    obj->flags |= OBJ_GRAVITY | OBJ_BOUNCES | 0x4000000;
    proj->spinVel.x = ((((rand() * 0x28A) >> 0xF) + 0xC8) << 0x10);
    proj->spinVel.y = (((rand() * 0x1E) >> 0xF) + 0xA) << 0x10;
    proj->life = 0x78U;
    proj->fuse = 0x5AU;
    proj->flags = PROJ_FUSE | PROJ_EXPLODES | PROJ_RICOCHETS | PROJ_BOUNCES;
    return;
}

/* OnUpdate de los proyectiles: vida, espoleta, rodar, gravedad propia y estela de humo. */
void Projectile_Update(Obj *obj) {
    SVECTOR jointPos;
    ProjectileCtl *proj;
    s32 speed;
    s32 spinY2;
    s32 newSpeed;
    s32 rotX;
    s32 shift;
    u16 flags;
    u16 lifeLeft;

    proj = obj->ctl;
    /* Se borra al acabar su vida. El disparo del jugador, mientras va de la cámara a la mira (noCollide,
       Projectile_AimFromCamera), no choca con recogibles ni escenario (en LEVEL2P
       tampoco con OBJ_PROP); al acabar recupera su collideMask. */
    lifeLeft = proj->life - 1;
    proj->life = lifeLeft;
    if (!(lifeLeft & 0xFFFF) && (obj->type != TYPE_NONE)) {
        Obj_Delete(obj);
        return;
    }
    if (proj->noCollide != 0 && --proj->noCollide == 0) {
        obj->collideMask = proj->savedMask;
    }
    Obj_CalcPartsBox(obj);
    if (obj->type == TYPE_GRENADE) {
        Grenade_HandleRequests(obj);
    }
    /* Espoleta: al llegar a 0, su onFuse o estalla. */
    if (proj->flags & PROJ_FUSE) {
        if (proj->fuse != 0) {
            if (--proj->fuse == 0) {
                if (proj->onFuse != NULL) {
                    proj->onFuse(obj);
                    if (obj->flags & OBJ_DELETED) {
                        return;
                    }
                } else {
                    if (proj->flags & PROJ_EXPLODES) {
                        obj->hitNormal.vz = 0;
                        obj->hitNormal.vy = 0;
                        obj->hitNormal.vx = 0;
                        Explosion_Create(obj, 8, 0xA, 0x55, 0x10000, 0x1000, 0x40000, 5, 0);
                        Debris_Create(&obj->pos, 5, ((rand() * 5) >> 0xF) + 0xF, 0x28, 0x19, 0x50, 0x1E, 0x3FF, 0x3F,
                                      0x3E0, 0xFF, 1, 0x10000, 0, 0);
                        Explosion_PlaySound(obj);
                    }
                    Obj_Delete(obj);
                    return;
                }
            }
        }
    }
    /* Pegado a una articulación (granada en la mano o cogida por un perro): quieto. */
    if ((inl_ObjFromHandle(obj->hAttach) != NULL) && (obj->attachJoint >= 0)) {
        Obj_JointPos(inl_ObjFromHandle(obj->hAttach), obj->attachJoint, &jointPos, 0, 0);
        obj->spin.z = 0;
        obj->spin.y = 0;
        obj->spin.x = 0;
        obj->vel.z = 0;
        obj->vel.y = 0;
        obj->vel.x = 0;
        obj->speed = 0;
        proj->flags &= ~(PROJ_ACCEL_Y | PROJ_BOUNCES | PROJ_RICOCHETS);
        return;
    }
    proj->spin.x += proj->spinVel.x;
    proj->spin.y += proj->spinVel.y;
    flags = proj->flags;
    proj->spin.z += proj->spinVel.z;
    /* Rodando por el suelo: se endereza y frena hasta pararse, y entonces calla su sonido de rodar. */
    if (flags & PROJ_ROLLING) {
        if (obj->onGround != 0) {
            if (flags & PROJ_HIT_NOW) {
                Sound_Play(1, (inl_Rand(2)) + 7, obj, 0x40000, 0, 0x10000, 0x40AC, 0, 0, 0, 0);
            }
            rotX = obj->rot.x;
            if (rotX != 0) {
                obj->rot.x = rotX >> 1;
            }
            spinY2 = proj->spinVel.y;
            if (spinY2 != 0) {
                proj->spinVel.y = (spinY2 >> 1);
            }
            {
                s32 k = 0x18FFFF;
                proj->spin.z = 0x04000000;
                speed = obj->speed;
                shift = 3;
                if (speed <= k) {
                    shift = 1;
                }
            }
            { s32 t = shift << 0x10; newSpeed = speed - t; }
            obj->speed = newSpeed;
            if (newSpeed < 0) {
                proj->spin.z = 0x04000000;
                obj->vel.z = 0;
                obj->vel.x = 0;
                obj->spin.z = 0;
                obj->spin.y = 0;
                obj->spin.x = 0;
                obj->speed = 0;
                proj->spinVel.z = 0;
                proj->spinVel.y = 0;
                proj->spinVel.x = 0;
                proj->spin.x = 0;
                proj->flags &= ~PROJ_ROLLING;
                if (proj->voice > 0) {
                    Sound_StopVoice(proj->voice);
                    proj->voice = 0;
                }
            }
        } else {
            if (proj->voice > 0) {
                Sound_StopVoice(proj->voice);
                proj->voice = 0;
            }
        }
    }
    /* Gravedad propia (no en el fotograma del choque) y estela de humo, que lo borra cuando se acaba. */
    if ((proj->flags & PROJ_ACCEL_Y) && !(proj->flags & PROJ_HIT_NOW)) {
        obj->vel.y += proj->accelY;
    }
    if (proj->flags & PROJ_HIT_NOW) {
        proj->flags &= ~PROJ_HIT_NOW;
    }
    if (proj->flags & PROJ_SMOKE) {
        Smoke_SetPos(proj->smoke, obj->pos.x, obj->pos.y, obj->pos.z);
        if (Smoke_Update(proj->smoke) == 0) {
            Obj_Delete(obj);
        }
    }
    proj->prevSpeed = obj->speed;
}

/* Dibuja el trazador: una línea con degradado (la LINE_G2 del búfer de este fotograma) desde la posición anterior
   hasta la actual. */
void Projectile_DrawTracer(Obj *obj, DrawCtx *ctx) {
    Scratch190 *scr = (Scratch190 *) SCRATCHPAD(0x190);
    ProjectileCtl *ctl;
    u32 *ot;
    LINE_G2 *line;
    SVECTOR v;
    u32 flags;

    ctl = obj->ctl;
    ot = ctx->ot;
    /* Extremo delantero: la posición actual; si cae detrás de la cámara o fuera de la tabla de orden, no se dibuja. */
    gte_SetRotMatrix(&ctx->cam.m);
    gte_SetTransMatrix(&ctx->cam.m);
    line = &ctl->tracer[ctx->bufIdx];
    setVector(&v, obj->pos.x >> 16, obj->pos.y >> 16, obj->pos.z >> 16);
    gte_ldv0(&v);
    gte_rtps();
    gte_stflg(scr);
    if (scr->flag < 0) {
        return;
    }
    gte_stsxy(&line->x0);
#ifdef PORT
    gte_stsz(SCRATCHPAD(0x198));
#else
    __asm__ volatile(GTE_INSNS("li $10, 0x1F800198\n\tswc2 $19, 0($10)") : : : "$10", "memory");
#endif
    if (scr->z < 0 || (scr->z >> 4) >= 0x200) {
        return;
    }
    flags = ctl->flags;
    /* Extremo trasero: el punto de salida el primer fotograma, luego la posición anterior. */
    if (flags & PROJ_FROM_START) {
        ctl->flags = flags & (0xFFFF & ~PROJ_FROM_START);
        setVector(&v, ctl->startPos.x >> 16, ctl->startPos.y >> 16, ctl->startPos.z >> 16);
    } else {
        setVector(&v, obj->prevPos.x >> 16, obj->prevPos.y >> 16, obj->prevPos.z >> 16);
    }
    gte_ldv0(&v);
    gte_rtps();
    gte_stflg(scr);
    if (scr->flag < 0) {
        return;
    }
    gte_stsxy(&line->x1);
    addPrim(ot + (scr->z >> 4), line);
}

/* OnDraw de los proyectiles: el cohete, además, su humo; los de trazador, solo la línea (en LEVEL2P, un fotograma sí
   y otro no); la granada, con su propio giro; el resto, su modelo. */
void Projectile_Draw(Obj *obj, DrawCtx *cmd) {
    char buf[32];
    ProjectileCtl *ctl;

    ctl = obj->ctl;
    if (obj->type == TYPE_ROCKET) {
        Projectile_DrawSmoke(obj, cmd);
    }
    if (ctl->flags & PROJ_TRACER) {
#ifndef LEVEL2P
        Projectile_DrawTracer(obj, cmd);
#else
        if (ctl->life & 1) {
            Projectile_DrawTracer(obj, cmd);
        }
#endif
        return;
    }
    /* La granada se dibuja con su propio giro (`spin`), sin tocar la matriz del objeto. */
    if (obj->type == TYPE_GRENADE) {
        memcpy(buf, &obj->m, sizeof(buf));
        Matrix_FromPosRotScale(&obj->pos, &ctl->spin, &obj->scale, &obj->m);
        Obj_DefaultDraw(obj, cmd);
        memcpy(&obj->m, buf, sizeof(obj->m));
        return;
    }
    Obj_DefaultDraw(obj, cmd);
}

/* OnDelete de los proyectiles (una vez, `deleted`): suelta el objeto al que iba pegado, corta su sonido, borra el
   objeto (sin modelo el trazador) y deja de ser la luz dinámica (g_pDynLightObj). */
void Projectile_OnDelete(Obj *obj) {
    ProjectileCtl *proj = obj->ctl;

    if (proj->deleted == 0) {
        Obj *attach = inl_ObjFromHandle(obj->hAttach);
        Obj *other = inl_ObjFromHandle(obj->hAttach);
        s32 *hAttach = &attach->hAttach;

        /* Suelta el objeto al que iba pegado (si este aún lo apunta), corta su sonido y deja de ser la luz dinámica. */
        if (other != NULL && Handle_IsObject(hAttach, &obj) != 0) {
            Handle_Set(hAttach, 0);
        }
        proj->deleted = 1;
        if (proj->voice > 0) {
            Sound_StopVoice(proj->voice);
            proj->voice = 0;
        }
        if (proj->flags & PROJ_TRACER) {
            SimpleObjectDeleteHandler(obj);
        } else {
            ObjectDeleteHandler(obj);
        }
        if (g_pDynLightObj == obj) {
            g_pDynLightObj = NULL;
        }
    }
}

/* Ángulos de un punto a otro: rumbo con ratan2(dx, dz) y elevación (x) con -ratan2(dy, sqrt(dx² + dz²)), positiva
 * con el destino más arriba (+Y abajo), los cuadrados con el GTE (SQR). `height` sube el punto de destino la mitad de
 * esa altura (al centro de un objeto así de alto); todos los llamadores pasan 0.
 * Trucos para el reparto de registros de gcc 2.8.1 (research BK1): los tres `MATCH_FAKE` (`if (…) { v = 0; }`) no dejan código (`v`
 * está muerta: flow borra la asignación y jump2 el salto), pero parten el bloque básico. Con ellos `angle`, `dist`
 * e `y` van por global-alloc y no se unen con sus copias: `if (angle)` alarga la vida de `angle` hasta el `sll`
 * y la saca de v0 (`move v1,v0` tras ratan2); `if (out)` entre `dist = …` y la llamada impide que combine funda la
 * suma con el argumento, y `dist` prefiere a0 también para la salida de MAC2, que no se usa. */
void Vec_AnglesTo(VECTOR *from, VECTOR *to, Vec3 *out, s32 height) {
    s32 x;
    s32 y;
    s32 z;
    s32 angle;
    s32 dist;

    z = (to->vz - from->vz) >> 16;
    angle = ratan2((to->vx - from->vx) >> 16, z);
    out->y = angle << 16;
    MATCH_FAKE(to, y);
    MATCH_FAKE(angle, angle);
    x = (to->vx - from->vx) >> 16;
    gte_sqr_r2(x, z);
    y = to->vy;
    y -= from->vy;
    y -= height >> 1;
    y >>= 16;
    gte_stmac(x, dist, z);
    dist = x + z;
    MATCH_FAKE(out, x);
    out->x = -(ratan2(y, SquareRoot0(dist)) << 16);
}

/* Posiciones de los dos puntos del cañón, por el objeto de dibujo si lo hay o por las articulaciones del objeto. */
void Weapon_GetBarrelPoints(Obj *obj, Vec3 *out, s32 rear, s32 tip, Attachment *part, SVECTOR *rearOff,
                            SVECTOR *tipOff, SVECTOR *pRear, SVECTOR *pTip) {
    if (part != 0) {
        Attachment_VertWorldPos(part, tip, pTip);
        Attachment_VertWorldPos(part, rear, pRear);
    } else {
        Obj_JointPos(obj, tip, pTip, tipOff, 0);
        Obj_JointPos(obj, rear, pRear, rearOff, 0);
    }
    setVec3(out, pTip->vx << 0x10, pTip->vy << 0x10, pTip->vz << 0x10);
}

/* Copia el giro del objeto. */
void Obj_GetRot(Obj *obj, Vec3 *out) {
    *out = obj->rot;
}

/* Ángulos de disparo desde `from` hacia el blanco o, sin blanco, en la dirección del cañón: del punto trasero (`rear`)
   a la boca (`tip`), los dos de Weapon_GetBarrelPoints. */
void Projectile_AimAngles(Obj *obj, void *from, Vec3 *out, SVECTOR *target, Attachment *unused, SVECTOR *rear,
                         SVECTOR *tip) {
    Vec3 v;
    Vec3 w;

    if (target != 0) {
        memset(&w, 0, sizeof(w));
        setVec3(&w, target->vx << 16, target->vy << 16, target->vz << 16);
        v = w;
        Vec_AnglesTo(from, (VECTOR *) &v, out, 0);
        out->z = 0;
    } else {
        Vec3 t;
        Vec3 u;

        memset(&t, 0, sizeof(t));
        setVec3(&t, tip->vx << 16, tip->vy << 16, tip->vz << 16);
        v = t;
        memset(&u, 0, sizeof(u));
        setVec3(&u, rear->vx << 16, rear->vy << 16, rear->vz << 16);
        w = u;
        Vec_AnglesTo((VECTOR *) &w, (VECTOR *) &v, out, 0);
    }
}

/* Disparo del jugador. Sale de PlayerCtl.aimFrom hacia el punto de la mira y, hasta llegar allí (`noCollide`
   fotogramas), no choca con recogibles ni con la escena (en LEVEL2P, tampoco con OBJ_PROP); la máscara de antes queda
   en `savedMask`. */
void Projectile_AimFromCamera(Obj *shooter, Obj *proj) {
    PlayerCtl *ctl = shooter->ctl;
    ProjectileCtl *c = proj->ctl;

    proj->pos = ctl->aimFrom;
    Vec_AnglesTo((VECTOR *) &proj->pos, (VECTOR *) &ctl->aim, &proj->rot, 0);
    c->noCollide = Vec_ApproxDistXZ(&proj->pos, &ctl->aim) / proj->speed + 1;
    c->savedMask = proj->collideMask;
#ifndef LEVEL2P
    proj->collideMask &= ~(OBJ_PICKUP | OBJ_SCENE);
#else
    proj->collideMask &= ~(OBJ_PICKUP | OBJ_PROP | OBJ_SCENE);
#endif
}

/* Copia la posición del objeto. */
void Obj_GetPos(Obj *obj, Vec3 *vec) {
    copyVec3(vec, &obj->pos);
}

/* Ángulos desde un punto hasta el blanco guardado al principio del control. */
void Projectile_AnglesToTarget(Obj *obj, Vec3 *from, Vec3 *out) {
    VECTOR *ctl = obj->ctl;
    Vec_AnglesTo((VECTOR *) from, ctl, out, 0);
}

/* Coloca y orienta el proyectil al dispararlo: con `alt`, desde el origen de la mira hacia su punto
   (Projectile_AimFromCamera); con el visor, en la cámara del tirador hacia el punto al que mira (CameraCtl.look); la
   granada (de quien sea) y el cohete del jugador, en la boca del arma (la mano, en la granada) con el giro del tirador;
   el resto, en la boca y hacia el blanco o, sin él, en la dirección del cañón. */
void Projectile_Aim(Obj *shooter, Obj *proj, s32 rear, s32 tip, SVECTOR *target, Attachment *part, SVECTOR *rearOff,
                    SVECTOR *tipOff, s32 alt) {
    SVECTOR rear2;
    SVECTOR tip2;

    /* Con la mira libre, desde la cámara hacia la mira; con el visor, desde la cámara del tirador; la granada (de
       quien sea) y el cohete del jugador, desde el cañón con el giro del tirador; el resto, del cañón hacia el blanco. */
    if (alt != 0) {
        Projectile_AimFromCamera(shooter, proj);
        return;
    }
    if ((shooter->flags & OBJ_PLAYER) && (((PlayerCtl *) shooter->ctl)->flags & PL_SCOPE_MASK)) {
#ifndef LEVEL2P
        Obj *obj = g_pCameraObj;
#else
        Obj *obj = inl_ObjFromHandle(((PlayerCtl *) shooter->ctl)->hCamera);
#endif
        Vec3 *v = &proj->pos;

        Obj_GetPos(obj, v);
        Projectile_AnglesToTarget(obj, v, &proj->rot);
        return;
    }
    if (proj->type == TYPE_GRENADE || (proj->type == TYPE_ROCKET && (shooter->flags & OBJ_PLAYER))) {
        Weapon_GetBarrelPoints(shooter, &proj->pos, rear, tip, part, rearOff, tipOff, &rear2, &tip2);
        Obj_GetRot(shooter, &proj->rot);
        return;
    }
    Weapon_GetBarrelPoints(shooter, &proj->pos, rear, tip, part, rearOff, tipOff, &rear2, &tip2);
    Projectile_AimAngles(shooter, &proj->pos, &proj->rot, target, part, &rear2, &tip2);
}

/* Crea un proyectil. Tirador tipo modelo velocidad daño y vida. Lo apunta con Projectile_Aim. */
#ifndef LEVEL2P
Obj *Projectile_Create(Obj *shooter, s32 type, s32 modelHash, s32 speed, s32 rear, s32 tip, SVECTOR *target,
                       s32 unused, s32 damage, s32 life, s32 ctlExtra, Attachment *part, SVECTOR *rearOff,
                       SVECTOR *tipOff, s32 alt, s32 flags, s32 flags2, s32 collideMask) {
    Obj *other;
    s32 hasModel;
    s32 ctlSize;
    s32 model;
    s32 renderFlags;
    ProjectileCtl *proj;
    s32 hash;
    s32 speedCopy;
    MATCH_REG(u16, lifeCopy, "$20"); /* pin: sin él, 12 líneas distintas (CA2) */
    Obj *obj2;
    s32 typeCopy = type;

    /* `proj` guarda el daño hasta que existe el bloque, y las copias de los argumentos, así, para que gcc reparta
       los registros como el original. */
    proj = (ProjectileCtl *) damage;
    obj2 = shooter;
    hash = modelHash;
    speedCopy = speed;
    lifeCopy = life;
    if (hash == -1) {
        hasModel = 0;
        ctlSize = ctlExtra + 0x90;
        model = -1;
        renderFlags = 0;
    } else {
        hasModel = 1;
        ctlSize = ctlExtra + 0x90;
        model = hash;
        renderFlags = 0x147;
    }
    /* Objeto con dos piezas de choque; con el truco de daño del jugador, cuatro veces el daño. Hereda OBJ_ACTOR del
       que dispara. */
    other = Obj_Create(hasModel, ctlSize, model, renderFlags, 2, 0, 0, 0);
    if (other != NULL) {
        other->onUpdate = Projectile_Update;
        other->onDraw = Projectile_Draw;
        other->onDamage = Projectile_OnDamage;
        other->onCollide = Projectile_OnCollide;
        other->onDelete = Projectile_OnDelete;
        other->type = typeCopy;
        other->flags = flags | (OBJ_COLLIDES | OBJ_PROJECTILE);
        other->collideMask = collideMask;
        other->flags2 |= flags2 | OBJ2_NO_AIM;
        if (obj2->flags & OBJ_PLAYER) {
            if (((PlayerCtl *) obj2->ctl)->flags & PL_CHEAT_DAMAGE) {
                proj = (ProjectileCtl *) ((s32) proj * 4);
            }
        }
        {
            s32 x = obj2->flags;
            other->damage = (s32) proj;
            x &= OBJ_ACTOR;
            other->flags |= x;
        }
        Handle_Set(&other->hAttach, 0);
        proj = other->ctl;
        other->attachJoint = -1;
        proj->flags = 0;
        Handle_Set(&proj->hShooter, obj2);
        proj->life = lifeCopy;
        proj->deleted = 0;
        proj->voice = 0;
        proj->unused42 = 0;
        proj->accelY = 0x10000;
        setVec3(&other->vel, 0, 0, 0);
        other->speed = speedCopy;
        Projectile_Aim(obj2, other, rear, tip, target, part, rearOff, tipOff, alt);
        other->onGround = 0;
        Handle_Set(&proj->unused58, 0);
        proj->onFuse = NULL;
        Obj_UpdateMatrix(other);
        other->prevPos = other->pos;
        /* Las armas del jugador con WEAPON_PULL_BACK retroceden el proyectil tres cuartos de la distancia de la boca
           al cuerpo, para que no empiece al otro lado de una pared cercana. */
        if (obj2->flags & OBJ_PLAYER) {
            if (g_Weapons[SLOTS((PlayerCtl *) obj2->ctl)[((PlayerCtl *) obj2->ctl)->slot]].flags & WEAPON_PULL_BACK) {
                SVECTOR n;
                SVECTOR d;
                s32 dist;

                setVector(&n, other->m.m[0][2], other->m.m[1][2], other->m.m[2][2]);
                d.vx = (other->pos.x >> 16) - (obj2->pos.x >> 16);
                d.vy = 0;
                d.vz = (other->pos.z >> 16) - (obj2->pos.z >> 16);
                dist = inl_Dist(&d);
                dist -= dist >> 2;
                other->pos.x += ((-n.vx * dist) >> 12) << 16;
                other->pos.y += ((-n.vy * dist) >> 12) << 16;
                other->pos.z += ((-n.vz * dist) >> 12) << 16;
            }
        }
        if (hash == 0 || (modelHash = hash) == -1) {
            other->parts->ownRender = 0;
            other->parts[1].ownRender = 0;
        }
        Obj_CalcPartsBox(other);
        ObjList_Append(other);
        proj->startPos = other->pos;
    }
    return other;
}
#else
Obj *Projectile_Create(Obj *shooter, s32 type, s32 modelHash, s32 speed, s32 rear, s32 tip, SVECTOR *target,
                       s32 unused, s32 damage, s32 life, s32 ctlExtra, Attachment *part, SVECTOR *rearOff,
                       SVECTOR *tipOff, s32 alt, s32 flags, s32 objFlags2, s32 collideMask) {
    s32 hasModel;
    s32 ctlSize;
    s32 model;
    s32 renderFlags;
    ProjectileCtl *proj;
    s32 hashCopy;
    s32 speedCopy;

    MATCH_REG(u16, lifeCopy, "$19"); /* pin: sin él, 18 líneas distintas (CA2) */
    Obj *other;
    Obj *obj2;

    /* `proj` guarda el tipo hasta que existe el bloque, y las copias de los argumentos, así, para que gcc reparta
       los registros como el original. */
    proj = (ProjectileCtl *) type;
    obj2 = shooter;
    hashCopy = modelHash;
    speedCopy = speed;
    lifeCopy = life;
    if (hashCopy == -1) {
        hasModel = 0;
        ctlSize = ctlExtra + 0x90;
        model = -1;
        renderFlags = 0;
    } else {
        hasModel = 1;
        ctlSize = ctlExtra + 0x90;
        model = hashCopy;
        renderFlags = 0x147;
    }
    other = Obj_Create(hasModel, ctlSize, model, renderFlags, 2, 0, 0, 0);
    if (other != NULL) {
        s32 flags2;

        other->onUpdate = Projectile_Update;
        other->onDraw = Projectile_Draw;
        other->onDamage = Projectile_OnDamage;
        other->onCollide = Projectile_OnCollide;
        other->onDelete = Projectile_OnDelete;
        other->type = (s32) proj;
        other->flags = (flags | (OBJ_COLLIDES | OBJ_PROJECTILE));
        other->collideMask = collideMask;
        {
            s32 y = other->flags2 | OBJ2_NO_AIM;
            other->flags2 = y | objFlags2;
        }
        {
            s32 x = obj2->flags;
            other->damage = damage;
            x &= OBJ_ACTOR;
            other->flags |= x;
        }
        Handle_Set(&other->hAttach, 0);
        proj = other->ctl;
        other->attachJoint = -1;
        proj->flags = 0;
        Handle_Set(&proj->hShooter, obj2);
        proj->life = lifeCopy;
        proj->deleted = 0;
        proj->voice = 0;
        proj->unused42 = 0;
        proj->accelY = 0x10000;
        /* Es del mismo jugador que el que dispara. */
        flags2 = obj2->flags2;
        if (flags2 & OBJ2_PLAYER1) {
            other->flags2 |= OBJ2_PLAYER1;
        } else if (flags2 & OBJ2_PLAYER2) {
            other->flags2 |= OBJ2_PLAYER2;
        }
        setVec3(&other->vel, 0, 0, 0);
        other->speed = speedCopy;
        Projectile_Aim(obj2, other, rear, tip, target, part, rearOff, tipOff, alt);
        other->onGround = 0;
        Handle_Set(&proj->unused58, 0);
        proj->onFuse = NULL;
        Obj_UpdateMatrix(other);
        other->prevPos = other->pos;
        Obj_UpdateBounds(other);
        /* Las armas con WEAPON_PULL_BACK retroceden el proyectil tres cuartos de la distancia de la boca al cuerpo. */
        if (obj2->flags & OBJ_PLAYER) {
            if (g_Weapons[SLOTS((PlayerCtl *) obj2->ctl)[((PlayerCtl *) obj2->ctl)->slot]].flags & WEAPON_PULL_BACK) {
                SVECTOR n;
                SVECTOR d;
                s32 dist;

                setVector(&n, other->m.m[0][2], other->m.m[1][2], other->m.m[2][2]);
                d.vx = (other->pos.x >> 16) - (obj2->pos.x >> 16);
                d.vy = 0;
                d.vz = (other->pos.z >> 16) - (obj2->pos.z >> 16);
                dist = inl_Dist(&d);
                dist -= dist >> 2;
                other->pos.x += ((-n.vx * dist) >> 12) << 16;
                other->pos.y += ((-n.vy * dist) >> 12) << 16;
                other->pos.z += ((-n.vz * dist) >> 12) << 16;
            }
        }
        if (hashCopy == 0 || (modelHash = hashCopy) == -1) {
            other->parts->ownRender = 0;
            other->parts[1].ownRender = 0;
        }
        Obj_CalcPartsBox(other);
        ObjList_Append(other);
        proj->startPos = other->pos;
    }
    return other;
}
#endif

/* La línea Gouraud (LINE_G2, una por búfer) de la estela con los colores dados; copia la posición de partida. */
void Projectile_SetTracer(Obj *obj, s32 r0, s32 g0, s32 b0, s32 r1, s32 g1, s32 b1) {
    ProjectileCtl *ctl;
    u8 R1 = r1, G1 = g1, B1 = b1;
    u8 R0 = r0, G0 = g0, B0 = b0;

    ctl = obj->ctl;
    ctl->flags |= PROJ_TRACER_READY | PROJ_TRACER;
    SetLineG2(ctl->tracer);
    SetLineG2(&ctl->tracer[1]);
    setRGB0(&ctl->tracer[0], R0, G0, B0);
    setRGB0(&ctl->tracer[1], R0, G0, B0);
    setRGB1(&ctl->tracer[0], R1, G1, B1);
    setRGB1(&ctl->tracer[1], R1, G1, B1);
    copyVec3(&obj->prevPos, &obj->pos);
}

/* Crea una granada (TYPE_GRENADE): proyectil con gravedad, rebote y espoleta que gira en el aire. */
Obj *Grenade_Create(Obj *obj, s32 modelHash, s32 rear, s32 tip, s32 fuse, s32 speed, SVECTOR *target, SVECTOR *rearOff,
                    SVECTOR *tipOff) {
#ifndef LEVEL2P
    Obj *projectile = Projectile_Create(obj, TYPE_GRENADE, modelHash, speed << 16, rear, tip, target, 0x20, 0xA0000,
                                        0x96, 0, 0, rearOff, tipOff, 0, 0, 0, 0);
#else
    Obj *projectile = Projectile_Create(obj, TYPE_GRENADE, modelHash, speed << 16, rear, tip, target, 0x20, 0x4000,
                                        0x96, 0, 0, rearOff, tipOff, 0, 0, 0, 0);
#endif

    if (projectile != NULL) {
        ProjectileCtl *ctl;
        SVECTOR sv;
        VECTOR v;
        MATRIX m;

        /* Rebota, explota al acabar la espoleta y alerta; gira al azar en X y algo en Y. */
        projectile->radius = 0x28;
        projectile->height = 0x280000;
        projectile->onTouch = Projectile_OnTouch;
        projectile->onDamage = Grenade_OnDamage;
        ctl = projectile->ctl;
        projectile->flags |= OBJ_GRAVITY | OBJ_BOUNCES | 0x4000000;
        projectile->flags2 |= OBJ2_TRACE_WALLS;
        ctl->flags = PROJ_ACCEL_Y | PROJ_BOUNCES | PROJ_FUSE | PROJ_EXPLODES | PROJ_RICOCHETS | PROJ_ALERTS;
        ctl->fuse = fuse;
        ctl->accelY = 0x30000;
        setVec3(&ctl->spin, inl_Rand(4096) << 16, 0, 0);
        ctl->spinVel.x = (((rand() * 650) >> 15) + 200) << 16;
        ctl->spinVel.y = (((rand() * 30) >> 15) + 10) << 16;
        ctl->spinVel.z = 0;
        ctl->unused42 = 0x78;
        /* La velocidad de salida, inclinada con el cabeceo: parte vertical y parte hacia delante; luego la granada
           queda sin cabeceo. */
        memset(&v, 0, sizeof(VECTOR));
        projectile->rot.z = 0;
        setVector(&sv, 0, 0, projectile->speed >> 16);
        m.m[0][0] = m.m[1][1] = m.m[2][2] = 0x1000;
        m.m[0][1] = m.m[0][2] = m.m[1][0] = m.m[1][2] = m.m[2][0] = m.m[2][1] = 0;
        RotMatrixX(projectile->rot.x >> 16, &m);
        TransMatrix(&m, &v);
        gte_SetRotMatrix(&m);
        gte_SetTransMatrix(&m);
        gte_ldv0(&sv);
        gte_rtv0();
        gte_stlvnl(&v);
        projectile->vel.y = v.vy << 16;
        projectile->speed = v.vz << 16;
        projectile->rot.x = 0;
        projectile->boundRadius = 0x4C;
    }
    return projectile;
}

/* Crea una bala sin modelo (velocidad al azar de 600 a 669, 15 fotogramas de vida) con su trazador; la del jugador
   rebota con el truco (o el potenciador) de rebote. */
Obj *Bullet_Create(Obj *obj, s32 rear, s32 tip, SVECTOR *target, Attachment *part, SVECTOR *rearOff, SVECTOR *tipOff,
                   s32 damage, s32 spreadBits, s32 alt, s32 type, s32 flags, s32 flags2, s32 collideMask) {
    Obj *other = Projectile_Create(obj, type, -1, ((rand() % 70) + 0x258) << 0x10, rear, tip, target, 0x20, damage,
                                   0xF, 0, part, rearOff, tipOff, alt, flags, flags2, collideMask);

    if (other != NULL) {
        ProjectileCtl *proj;

        proj = other->ctl;
        other->onTouch = Projectile_OnTouch;
        proj->flags = 0;
#ifndef LEVEL2P
        if ((obj->flags & OBJ_PLAYER) && (g_GameOpts.cheatsOn & CHEAT_RICOCHET)) {
#else
        if ((obj->flags & OBJ_PLAYER) && (((PlayerCtl *) obj->ctl)->powerFlags & POWER_BIT(POWER_RICOCHET))) {
#endif
            proj->flags = PROJ_FUSE | PROJ_RICOCHETS | PROJ_KEEPS_SPEED;
        }
        Projectile_SetTracer(other, 0xE6, 0xB4, 0x46, 0x28, 0x14, 0xA);
        other->flags2 |= OBJ2_BULLET | OBJ2_FIRST_HIT | OBJ2_LEAVES_FLOOR;
        /* Dispersión al azar en los tres giros, de ± 2^spreadBits. */
        if (spreadBits != 0) {
            s32 pitchOff = (rand() & ((2 << spreadBits) - 1)) - (1 << spreadBits);
            s32 yawOff = (rand() & ((2 << spreadBits) - 1)) - (1 << spreadBits);
            s32 rollOff = (rand() & ((2 << spreadBits) - 1)) - (1 << spreadBits);

            other->rot.x += pitchOff << 9;
            other->rot.y += yawOff << 9;
            other->rot.z += rollOff << 9;
        }
    }
    return other;
}

/* Crea un cohete: bala que explota, con estela de humo, animación y la luz dinámica del fogonazo. */
Obj *Rocket_Create(Obj *obj, s32 rear, s32 tip, SVECTOR *target, SVECTOR *rearOff, SVECTOR *tipOff, s32 alt, s32 type,
                   s32 flags, s32 flags2, s32 collideMask) {
#ifndef LEVEL2P
    Obj *rocket = Projectile_Create(obj, type, 0x9EED43D5, 0xC80000, rear, tip, target, 0x20, 0x1E0000, 0x1E, 0xB64, 0,
                                   rearOff, tipOff, alt, flags, flags2, collideMask);
#else
    Obj *rocket = Projectile_Create(obj, type, 0x9EED43D5, 0xC80000, rear, tip, target, 0x20, 0x40000, 0x1E, 0xB64, 0,
                                   rearOff, tipOff, alt, flags, flags2, collideMask);
#endif

    if (rocket != NULL) {
        ProjectileCtl *proj;

        proj = rocket->ctl;
        /* El emisor de humo va detrás del bloque del proyectil; los soplos salen hacia atrás y algo hacia arriba. */
        proj->smoke = (SmokeEmitter *) (proj + 1);
        rocket->onTouch = Projectile_OnTouch;
        rocket->flags = (rocket->flags | 0x04000000);
        rocket->flags2 = (rocket->flags2 | OBJ2_BULLET);
        proj->flags = PROJ_TRACER_READY | PROJ_EXPLODES | PROJ_SMOKE;
        Smoke_Init(proj->smoke, 2, 0x64, 1, 0, 3, 3, (rocket->vel.x >> 16), ((rocket->vel.y >> 16) - 0x19),
                   (rocket->vel.z >> 16), 0xC, 0x14, 0xC, 5, 5, 5, 0x50000, 0x190000, 6, 8, 0, -0x2000, 0, 0x50000,
                   0x230000, 0, 0, 1, 2, 0x28);
        Smoke_SetTexture(proj->smoke, 0x278, 0x1EC, 0x1F, 0x13, 0x190, 0x1F5, 2);
        /* El del jugador rebota con el truco (o el potenciador) de rebote. */
        if (obj->flags & OBJ_PLAYER) {
#ifndef LEVEL2P
            if (g_GameOpts.cheatsOn & CHEAT_RICOCHET) {
#else
            if (((PlayerCtl *) obj->ctl)->powerFlags & POWER_BIT(POWER_RICOCHET)) {
#endif
                proj->flags = (proj->flags | (PROJ_FUSE | PROJ_RICOCHETS | PROJ_KEEPS_SPEED));
            }
        }
        /* La luz dinámica, amarilla y de 500 de radio, sigue al cohete. */
        Obj_SetAnim(rocket, 0, 1, 0);
        g_DynLight.r = 0xB4;
        g_DynLight.g = 0xA0;
        g_DynLight.b = 0x10;
        g_DynLight.radius = 0x1F4;
        g_DynLight.radiusSq = 0x3D090;
        g_pDynLightObj = rocket;
    }
    return rocket;
}

/* Un perdigón de la escopeta, con dispersión y velocidad al azar (Player_Fire crea seis); el del jugador rebota con el
   truco (o el potenciador) de rebote, como la bala. */
Obj *Pellet_Create(Obj *obj, s32 rear, s32 tip, SVECTOR *target, Attachment *part, SVECTOR *rearOff, SVECTOR *tipOff,
                   s32 alt, s32 type, s32 flags, s32 flags2, s32 collideMask) {
    Obj *other = Projectile_Create(obj, type, -1, (((rand() * 0x190) >> 0xF) + 0x15E) << 0x10, rear, tip, target, 0x20,
                                   0x20000, 0xF, 0, part, rearOff, tipOff, alt, flags, flags2, collideMask);

    /* Velocidad de 350 a 749 (15 fotogramas de vida). Con el truco o el potenciador de rebote, rebota sin perder
       velocidad. Desvío al azar de hasta ±64 (unos 5,6°) en cabeceo y rumbo, y un giro. */
    if (other != NULL) {
        s32 pitchOff;
        s32 yawOff;
        s32 rollOff;
        ProjectileCtl *proj;

        proj = other->ctl;
        other->onTouch = Projectile_OnTouch;
        proj->flags = 0;
#ifndef LEVEL2P
        if ((obj->flags & OBJ_PLAYER) && (g_GameOpts.cheatsOn & CHEAT_RICOCHET)) {
#else
        if ((obj->flags & OBJ_PLAYER) && (((PlayerCtl *) obj->ctl)->powerFlags & POWER_BIT(POWER_RICOCHET))) {
#endif
            proj->flags = PROJ_FUSE | PROJ_RICOCHETS | PROJ_KEEPS_SPEED;
        }
        Projectile_SetTracer(other, 0xE6, 0xB4, 0x46, 0x28, 0x14, 0xA);
        other->flags2 |= OBJ2_BULLET | OBJ2_LEAVES_DECAL;
        pitchOff = (rand() & 0x3FFF) - 0x2000;
        yawOff = (rand() & 0x3FFF) - 0x2000;
        rollOff = rand() & 0x3FFF;
        other->rot.x = (other->rot.x + (pitchOff << 9));
        other->rot.y = (other->rot.y + (yawOff << 9));
        other->rot.z = (other->rot.z + ((rollOff - 0x2000) << 9));
    }
    return other;
}

/* Recarga el arma actual con la munición de reserva (o llena, con el truco de munición infinita): animación y
 * sonido de recarga y texto de munición; devuelve 0 si no queda nada. La forma del C (`inf` en dos pasos, la tabla
 * en un local, `bank` como `s32`) es la que da el código del original (L117). */
s32 Player_Reload(Obj *obj) {
    PlayerCtl *ctl;
    s16 clip;
    u16 max;
    s32 inf = g_GameOpts.cheatsOn;

    inf &= CHEAT_AMMO;
    ctl = obj->ctl;
    max = g_Weapons[ctl->weapon].clipSize;
    clip = max - ctl->clip[ctl->slot];
    inf = inf != 0;
    /* Lo que falta en el cargador: se llena si hay reserva de sobra, si no se pasa lo que quede; sin nada, no
       recarga. */
    if (clip > 0) {
        if (inf) {
            ctl->clip[ctl->slot] = max;
        } else if (clip < ctl->ammo[ctl->slot]) {
            ctl->clip[ctl->slot] = max;
            ctl->ammo[ctl->slot] -= clip;
        } else if (ctl->ammo[ctl->slot] > 0) {
            ctl->clip[ctl->slot] += ctl->ammo[ctl->slot];
            ctl->ammo[ctl->slot] = 0;
        } else {
            return ctl->clip[ctl->slot] > 0;
        }
#ifndef LEVEL2P
        g_LevelReloads++;
#endif
        /* Las granadas solo quitan la marca de vacío; el resto, animación y sonido de recarga, salvo si está
           cambiando de arma. */
        if (ctl->weapon == WPN_GRENADE || ctl->weapon == WPN_GERMAN_GRENADE) {
            if (ctl->clip[ctl->slot] != 0) {
                Obj_SetVar(obj, PVAR_EMPTY, 0);
            }
        } else if (ctl->switching == 0) {
            s16 reloadSnd;
            WeaponDef *s;

            Obj_SetAnim(obj, PANIM_RELOAD, 1, 0);
            {
                WeaponDef *weapons = g_Weapons;
                s = &weapons[ctl->weapon];
            }
            reloadSnd = s->reloadSnd;
            if (reloadSnd >= 0) {
                s32 sh = (s->flags >> 3) & 2;
                s32 bank = s->reloadBank;

                if (bank < 0) {
                    bank = obj->render->def->soundBank;
                }
                Sound_Play(bank, reloadSnd, obj, 0x20000, 0, 0x7FFF, 0, 0, 0, 0, sh);
            }
        }
        Player_UpdateAmmoText(obj);
    }
    return 1;
}

/* Dibuja la estela de humo del cohete (los 20 SmokePuff del emisor). */
void Projectile_DrawSmoke(Obj *obj, DrawCtx *ctx) {
    Scratch190 *scr = (Scratch190 *) SCRATCHPAD(0x190);
    SVECTOR v;
    s16 xy[2];
    s32 i;
    SmokeEmitter *emitter = ((ProjectileCtl *) obj->ctl)->smoke;
    u32 *ot = ctx->ot;

    gte_SetRotMatrix(&ctx->cam.m);
    gte_SetTransMatrix(&ctx->cam.m);
    for (i = 0; i < 20; i++) {
        SmokePuff *puff;
        POLY_FT4 *prim;
        int size;
        s32 r;

        puff = &emitter->puffs[i];
        if (!(puff->flags & PUFF_USED)) {
            continue;
        }
        prim = emitter->prim[i] + ctx->bufIdx;
        setVector(&v, puff->pos.x >> 16, puff->pos.y >> 16, puff->pos.z >> 16);
        gte_ldv0(&v);
        gte_rtps();
        gte_stflg(scr);
        if (scr->flag < 0) {
            continue;
        }
        gte_stsxy(xy);
        gte_stsz(&scr->z);
        if ((scr->z < 0) || ((scr->z >> 4) >= 0x200)) {
            continue;
        }
        /* Tamaño según la distancia, que crece al apagarse el soplo; el cuadro va de xy-r a xy en vertical (solo
           encima del punto) y su gris baja con la vida: con la mezcla aditiva del humo (abr 1), el soplo se desvanece. */
        size = ((0x40 - ((scr->z * 4) / ctx->projDist)) << 16) >> 5;
        r = size;
        r = ((10 - puff->life) * r) >> 16;
        setXY4(prim, xy[0] - r, xy[1] - r, xy[0] + r, xy[1] - r, xy[0] - r, xy[1], xy[0] + r, xy[1]);
        prim->b0 = (prim->g0 = (prim->r0 = (puff->life * 2) + 10));
        addPrim(ot + (scr->z >> 4), prim);
    }
}

#if defined(PORT) && defined(LEVEL2P)
void Port_WsetHud(PlayerCtl *ctl);
#endif

/* Coordenadas de textura del icono del arma del HUD, según la ranura. */
void Player_SetHudIcon(Obj *obj) {
    PlayerCtl *ctl = obj->ctl;

    switch (ctl->slot) {
    case 1:
        ctl->hudIcon[1].clut = getClut(0x3F0, 0xF7);
        ctl->hudIcon[0].clut = getClut(0x3F0, 0xF7);
        setUV4(&ctl->hudIcon[0], 0xA0, 0xA0, 0xC0, 0xA0, 0xA0, 0xB4, 0xC0, 0xB4);
        setUV4(&ctl->hudIcon[1], 0xA0, 0xA0, 0xC0, 0xA0, 0xA0, 0xB4, 0xC0, 0xB4);
        break;
    case 2:
        ctl->hudIcon[1].clut = getClut(0x3F0, 0xFF);
        ctl->hudIcon[0].clut = getClut(0x3F0, 0xFF);
        setUV4(&ctl->hudIcon[0], 0xC0, 0xA0, 0xE0, 0xA0, 0xC0, 0xB4, 0xE0, 0xB4);
        setUV4(&ctl->hudIcon[1], 0xC0, 0xA0, 0xE0, 0xA0, 0xC0, 0xB4, 0xE0, 0xB4);
        break;
    case 3:
        ctl->hudIcon[1].clut = getClut(0x3F0, 0xF9);
        ctl->hudIcon[0].clut = getClut(0x3F0, 0xF9);
        setUV4(&ctl->hudIcon[0], 0xA0, 0xC0, 0xC0, 0xC0, 0xA0, 0xD4, 0xC0, 0xD4);
        setUV4(&ctl->hudIcon[1], 0xA0, 0xC0, 0xC0, 0xC0, 0xA0, 0xD4, 0xC0, 0xD4);
        break;
    default:
        ctl->hudIcon[1].clut = getClut(0x3E0, 0xF7);
        ctl->hudIcon[0].clut = getClut(0x3E0, 0xF7);
        setUV4(&ctl->hudIcon[0], 0x80, 0xA0, 0xA0, 0xA0, 0x80, 0xB4, 0xA0, 0xB4);
        setUV4(&ctl->hudIcon[1], 0x80, 0xA0, 0xA0, 0xA0, 0x80, 0xB4, 0xA0, 0xB4);
        break;
    }
#if defined(PORT) && defined(LEVEL2P)
    if (g_PortTwoSets && ctl->pad != 0) {
        Port_WsetHud(ctl);
    }
#endif
    Player_UpdateAmmoText(obj);
}

/* Escribe un número de dos o tres cifras en un búfer de texto. */
void FormatNumber(char *buf, s32 value, s32 pos, s32 mode) {
    s32 d;

    /* Modo 3: tres cifras con espacio delante; con dos cifras, un 0 delante si la de antes no es espacio, salvo en
       el modo 2. */
    if (mode == 3) {
        if (value >= 100) {
            d = value / 100;
            buf[pos] = d + '0';
            value -= d * 100;
        } else {
            buf[pos] = ' ';
        }
        pos++;
    }
    if (value >= 10) {
        d = value / 10;
        buf[pos] = d + '0';
        value -= d * 10;
    } else if (buf[pos - 1] != ' ' && mode != 2) {
        buf[pos] = '0';
    } else {
        buf[pos] = ' ';
    }
    buf[pos + 1] = value + '0';
}

/* Escribe los textos del HUD: balas del cargador y munición de reserva. */
void Player_UpdateAmmoText(Obj *obj) {
    PlayerCtl *ctl = obj->ctl;
    s32 k = ctl->slot;
    s32 clip = ctl->clip[k];
    s32 ammo = ctl->ammo[k];

    if ((s8) SLOTS(ctl)[k] == WPN_SALUTE) {
        *(s32 *) ctl->clipText = 0;
        *(s32 *) ctl->ammoText = 0;
    } else {
        FormatNumber(ctl->clipText, clip, 0, 2);
        FormatNumber(ctl->ammoText, ammo, 0, 3);
    }
}

/* Prepara los dos polígonos del icono del arma y los textos de munición del HUD. */
void Player_InitHud(s32 pl) {
    PlayerCtl *ctl;

    ctl = ((Obj *)pl)->ctl;
    setPolyFT4(&ctl->hudIcon[0]);
    setPolyFT4(&ctl->hudIcon[1]);
    setRGB0(&ctl->hudIcon[0], 0x80, 0x80, 0x80);
    setRGB0(&ctl->hudIcon[1], 0x80, 0x80, 0x80);
    setXY4(&ctl->hudIcon[0], 415, 15, 447, 15, 415, 35, 447, 35);
    setXY4(&ctl->hudIcon[1], 415, 15, 447, 15, 415, 35, 447, 35);
    ctl->hudIcon[1].tpage = getTPage(0, 0, 0x3C0, 0);
    ctl->hudIcon[0].tpage = getTPage(0, 0, 0x3C0, 0);
    ctl->clipText[2] = 0;
    ctl->ammoText[3] = 0;
    Player_UpdateAmmoText((Obj *)pl);
    Text_Add(ctl->ammoText, 453, 18, 100, 100, 100, 0, -1, TEXT_ID_NONE, 1 << ctl->pad, 0);
    Text_Add(ctl->clipText, 380, 18, 100, 100, 100, 0, -1, TEXT_ID_NONE, 1 << ctl->pad, 0);
    Player_SetHudIcon((Obj *)pl);
}

/* Pone a cada arma el texto de su munición («PISTOL ROUNDS»…), el que se muestra al recogerla. */
void Weapons_SetAmmoText(void) {
    g_Weapons[0].ammoText = g_AmmoText0;
    g_Weapons[1].ammoText = g_AmmoText1;
    g_Weapons[2].ammoText = g_AmmoText2;
    g_Weapons[3].ammoText = g_AmmoText3;
    g_Weapons[4].ammoText = g_AmmoText4;
    g_Weapons[5].ammoText = g_AmmoText5;
    g_Weapons[6].ammoText = g_AmmoText6;
    g_Weapons[7].ammoText = g_AmmoText7;
    g_Weapons[8].ammoText = g_AmmoText8;
    g_Weapons[9].ammoText = g_AmmoText9;
    g_Weapons[10].ammoText = g_AmmoText10;
    g_Weapons[11].ammoText = g_AmmoText11;
    g_Weapons[12].ammoText = g_AmmoText12;
}
