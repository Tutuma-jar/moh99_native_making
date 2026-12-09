/* Objetos del escenario: decorados, armas fijas, sólidos, cajas y alarma. */
#include "game.h"

void Alarm_Update(Obj *obj);
void Alarm_OnDelete(Obj *obj);
extern u8 g_PropInstances;
extern u8 g_FixedGunInstances;
extern u8 g_AnimPropInstances;
extern u8 g_SolidPropInstances;
extern u8 g_BoxPropInstances;
#ifdef PORT
/* La vista con el ratón (src/level/port_mouse.h, port/crates/moh/src/mouse.rs): también mueve el arma fija. */
s32 port_mouse_look(s32 pad, s32 *dx, s32 *dy);
void port_mouse_seen(s32 div, s32 pitch);
#endif

/* Esfera aproximada de una caja a partir de sus dos esquinas: centro en el medio y radio, la mitad del lado mayor más
   15 (en una caja casi cúbica no cubre las esquinas). */
void Obj_SetBoundsFromBox(Obj *obj, SVECTOR *lo, SVECTOR *hi) {
    SVECTOR d;
    s32 m, x, y, z;
    s16 *va = (s16 *)lo;
    s16 *vb = (s16 *)hi;

    x = d.vx = abs(vb[0] - va[0]);
    y = d.vy = abs(vb[1] - va[1]);
    z = d.vz = abs(vb[2] - va[2]);
    m = x < y ? y : x;
    m = m < z ? z : m;
    obj->boundRadius = (m + 0x1E) >> 1;
    setVector(&obj->boundLocal, va[0] + (d.vx >> 1), va[1] + (d.vy >> 1), va[2] + (d.vz >> 1));
}

/* Lo toca otro objeto: un proyectil, el jugador (solo cuenta su golpe cuerpo a cuerpo) o una explosión. Daño, aviso a
   su guion, recogible al romperse y sonido del golpe. */
s32 Prop_OnTouch(Obj *obj, Obj *other) {
    s32 dot;
    s32 flags = other->flags;
    s32 ret = 0;

    if ((!(flags & (OBJ_PLAYER | OBJ_PROJECTILE))) && (other->type != TYPE_EXPLOSION)) {
        goto end;
    }
    /* Daño, salvo de los disparos de un enemigo: del jugador, solo el golpe cuerpo a cuerpo (pieza PART_HIT5) con el
       objeto delante y a su alcance. */
    if (!((flags & OBJ_ACTOR) && (other->type != TYPE_EXPLOSION))) {
        u32 f;

        if (flags & OBJ_PLAYER) {
            SVECTOR d;
            SVECTOR dir;
            ObjPart *part;
            s32 x;
            s32 y;
            s32 z;
            s32 r;
            SVECTOR *pdir;

            if (other->parts->kind != PART_HIT5) {
                return 0;
            }
            d.vx = (other->pos.x >> 16) - (obj->pos.x >> 16);
            d.vy = 0;
            d.vz = (other->pos.z >> 16) - (obj->pos.z >> 16);
            setVector(&dir, other->m.m[0][2], 0, other->m.m[2][2]);
            pdir = &dir;
            gte_ldsvrtrow0(&d);
            gte_ldsv(pdir);
            gte_rtir_sf0();
            gte_mfc2_nop(dot, 25);
            if (dot >= 0) {
                return 0;
            }
            part = other->parts;
            x = obj->bound.vx - part->pos.vx;
            y = obj->bound.vy - part->pos.vy;
            z = obj->bound.vz - part->pos.vz;
            gte_sqr_r(x, y, z);
            r = part->radius + obj->boundRadius;
            r *= r;
            gte_stmac(x, y, z);
            if ((r - ((x + y) + z)) > 0) {
                Obj_Hurt(obj, part->damage, other, -1);
            } else {
                return 0;
            }
        } else {
            Obj_Hurt(obj, other->damage, other, -1);
        }
        /* Avisa a su guion; si lo ha roto, lo marca, lo cuenta y suelta su recogible. */
        Msg_SendMessageDirectly(obj, 0, MSG_HURT);
        f = obj->flags;
        if (f & OBJ_DEAD)
            if (!(f & OBJ_BROKEN)) {
            s32 drop;

            obj->flags = f | OBJ_BROKEN;
            drop = ((EntityDefProp *) obj->entity->def)->dropKind;
            g_LevelPropsBroken++;
            if (drop != 0) {
                Pickup_DropFromProp(obj, -1);
            }
        }
        ret = 1;
        if (other->type == TYPE_EXPLOSION) {
            goto end;
        }
    }
    /* Sonido del golpe según el modelo (cajas de munición y otros dos, 0x23; cinco más, 0x25; uno, 0x27), en `ret`
       hasta que vuelve a ser el resultado; las explosiones no suenan. */
    ret = -1;

    if (obj->render != NULL) {
        switch ((u32) obj->render->def->id) {
        case MODEL_AMMO_BOX:
        case 0x4D682091:
        case 0x5C8D7E20:
            ret = 0x23;
            break;
        case 0x4A4B9B8A:
        case 0xD2E7F597:
        case 0xA1EBF698:
        case 0xE68BC914:
        case 0xEBF2A379:
            ret = 0x25;
            break;
        case 0x5151A6DA:
            ret = 0x27;
            break;
        }
    }
    if (ret != (-1)) {
        Sound_Play(0, ret, obj, 0x20000, 0, 0x10000, 0x4000, 0, 0, 1, 0);
    }
    ret = 1;
    end:
    return ret;
}

/* Crea un objeto del escenario (TYPE_PROP o TYPE_BREAKABLE) con la vida de su entidad: el TYPE_PROP choca con su caja
   de seis planos (Prop_OnTouch); el TYPE_BREAKABLE, con nada. */
Obj *Prop_Create(Entity *ent, ObjDef *def) {
    EntityDefProp *edef;
    Obj *obj;
    char buf[8];

    edef = (EntityDefProp *) ent->def;
    obj = Obj_Create(CREATE_RENDER | CREATE_PARTS, 0, def->id, RENDER_SHARED | RENDER_NO_OT, 0, 0, 6, def);
    if (obj != NULL) {
        s16 y;
        s32 dd;
        ObjDef *t;
        s32 offscreenFrames;
        s32 x;
        u8 k;

        /* Número de instancia, vida y tiempo fuera de pantalla de la entidad. */
        { u8 *kp = &g_PropInstances; u8 kk = *kp; k = kk; }
        obj->type = def->type;
        offscreenFrames = edef->offscreenFrames;
        obj->offscreenFrames = offscreenFrames;
        obj->offscreenLeft = offscreenFrames;
        x = edef->health;
        g_PropInstances = k + 1;
        obj->instance = k;
        x <<= 16;
        obj->maxHealth = x;
        obj->health = x;
        setVec3(&obj->pos, edef->hdr.pos.vx << 16, edef->hdr.pos.vy << 16, edef->hdr.pos.vz << 16);
        /* A menos de 55 del suelo, la definición de la entidad se baja (o sube) a él: obj->pos, ya puesta, no
           cambia; prevPos sí. */
        y = Obj_FloorHeight(obj, buf);
        dd = edef->hdr.pos.vy - y;
        if (dd >= 0 ? dd < 0x37 : y - edef->hdr.pos.vy < 0x37) {
            edef->hdr.pos.vy = y;
        }
        setVec3(&obj->prevRot, edef->hdr.rot.vx << 16, edef->hdr.rot.vy << 16, edef->hdr.rot.vz << 16);
        setVec3(&obj->prevPos, edef->hdr.pos.vx << 16, edef->hdr.pos.vy << 16, edef->hdr.pos.vz << 16);
        obj->onDraw = Obj_DefaultDraw;
        obj->onDelete = ObjectDeleteHandler;
        obj->radius = 0;
        obj->numParts = 0;
        obj->onUpdate = 0;
        obj->onDamage = 0;
        obj->onCollide = 0;
        /* El que se rompe no choca con nada (solo caja envolvente); el resto choca con su caja de seis planos. */
        if (obj->type == TYPE_BREAKABLE) {
            {
                /* Pin: sin él la constante va a v0 y no a a0 (solo cambia el reparto). */
                MATCH_REG(s32, c1, "$4") =
                    OBJ_HIT_COUNTED | OBJ_CULL_POSE | OBJ_CULL_DRAW | OBJ_FROZEN | OBJ_DELETE_OFFSCREEN;
                obj->collideMask = 0;
                obj->flags = c1;
                obj->flags2 = OBJ2_NO_WALLS | OBJ2_NO_TOUCH | OBJ2_NO_FLOOR | OBJ2_NO_AIM | OBJ2_YIELDS_SLOT;
            }
            t = obj->render->def;
            Obj_SetBoundsFromBox(obj, t->corners, &t->corners[7]);
            obj->onTouch = 0;
            obj->numPlanes = 0;
        } else {
            obj->collideMask = OBJ_PLAYER | OBJ_ENEMY | OBJ_DOG | OBJ_EXPLOSION | OBJ_SCENE | OBJ_GRENADE | OBJ_FIXED_GUN | OBJ_TARGET;
            obj->flags = OBJ_PROP | OBJ_DELETE_OFFSCREEN | OBJ_FROZEN | OBJ_CULL_DRAW | OBJ_CULL_POSE | OBJ_HIT_COUNTED;
            obj->flags2 = OBJ2_NO_WALLS | OBJ2_NO_FLOOR | OBJ2_BLOCKS_SIGHT | OBJ2_YIELDS_SLOT;
            obj->onTouch = Prop_OnTouch;
            t = obj->render->def;
            Obj_SetBoxFromPoints(obj, t->corners, &t->corners[7], -1);
        }
    }
    return obj;
}

/* OnDraw del arma fija. Modelo y fogonazo. */
void FixedGun_Draw(Obj *obj, DrawCtx *ctx) {
    MATRIX save;
    SVECTOR sv = {0, 0, 0, 0};
    VECTOR a;
    VECTOR b;
    s32 flag;
    MATRIX *m;

    sv.vz = obj->vars[GVAR_KICK_Z];
    m = &obj->m;
    gte_SetRotMatrix(m);
    gte_SetTransMatrix(m);
    gte_ldv0(&sv);
    gte_rt();
    gte_stsv_mac(&sv);
    gte_stflg(&flag);
    setVector(&a, sv.vx << 16, sv.vy << 16, sv.vz << 16);
    setVector(&b, obj->rot.x + (obj->vars[GVAR_KICK_X] << 16), obj->rot.y + (obj->vars[GVAR_KICK_Y] << 16), 0);
    memcpy(&save, m, sizeof(MATRIX));
    Matrix_FromPosRotScale((Vec3 *) &a, (Vec3 *) &b, &obj->scale, m);
    Obj_DefaultDraw(obj, ctx);
    memcpy(m, &save, sizeof(MATRIX));
    Flash_Draw(obj->ctl, ctx);
}

typedef void *(*Spawn13)(void *, s32, s32, void *, s32, s32, s32, s32, s32, s32, s32, s32, s32, s32);

/* OnUpdate del arma fija. La maneja el jugador que está subido. */
void FixedGun_Update(Obj *obj) {
    Obj *bullet;
    s32 base;
    s32 unusedY;
    Obj *rider = NULL;

    if (!(obj->rideFlags & RIDE_ON) && (obj->vars[GVAR_WAS_RIDDEN] != 0)) {
        obj->state |= ST_GOT_OFF;
    }
    Obj_CheckAnimTriggers(obj);
    Obj_SetVar(obj, GVAR_YAW, obj->rot.y);
    Obj_UpdateAnim(obj);
    obj->rot.y = Obj_GetVar(GVAR_YAW, obj);
    if (obj->vars[GVAR_MANNED] != 0) {
        CameraCtl *ctl;
        s32 pad;
        s32 angle;
        s32 home;
        s32 input;
        s32 diff;
        s32 lookDy;
        s32 lookX;
        s32 lookZ;
        /* Busca al jugador montado en ella; si no hay, la suelta. */
        PlayerCtl *mounted = NULL;
        Obj *v = g_pObjectList;

        WHILE(v != NULL) {
            if (v->type == TYPE_PLAYER) {
                mounted = v->ctl;
                if ((mounted->flags & PL_MOUNTED) && inl_ObjFromHandle(mounted->hMount) == obj) {
                    rider = v;
                    break;
                }
            }
            v = v->next;
        }
        if (rider == NULL) {
            obj->request |= REQ_GUN_RELEASED;
            inl_ObjFromHandle(obj->hParent)->flags2 |= OBJ2_BLOCKS_SIGHT;
            goto end;
        }
        /* Al montar, la cámara se pone a la altura del arma. */
        pad = mounted->pad;
        {
            s32 floor = (rider->floorY >> 16) + 0x5F;

            base = (obj->pos.y >> 16) - floor;
        }
        ctl = g_pCameraObj->ctl;
        if (obj->rideFlags & RIDE_ON) {
            inl_ObjFromHandle(obj->hParent)->flags2 &= ~OBJ2_BLOCKS_SIGHT;
        }
        if (CtlActionHeld(pad, CTL_FIRE) != 0) {
            obj->vars[GVAR_FIRING] = 1;
        } else {
            obj->vars[GVAR_FIRING] = 0;
        }
        if (obj->vars[GVAR_WAS_MANNED] != obj->vars[GVAR_MANNED]) {
            ctl->eyeHeight = base;
            ctl->eyeOff.y = base << 16;
            ctl->eyeGoal.y = base << 16;
            ctl->lookHeight = base - 2;
            ctl->lookGoal.y = base << 16;
            ctl->lookOff.y = base << 16;
        }
        /* Giro con el mando, limitado a ±0x294 (unos 58°) del de la entidad. */
        input = CtlDigitalUpdate(pad, AXIS_YAW, 1);
        if (input == 0 && g_PadAnalog[0] != 0) {
            input = CtlAxisValue(pad, AXIS_YAW, 1);
        }
        if ((u32) (input + 0x10000) > 0x20000) {
            obj->rot.y += (obj->spin.y * 3 + input) >> 1;
        } else {
            obj->rot.y += obj->spin.y >> 4;
        }
#ifdef PORT
        /* Con el modo ratón, el ratón gira el arma como gira la vista a pie (el rumbo, antes del límite) y sube o baja
           la mirada de la cámara lo que corresponde a ese ángulo a su distancia. */
        {
            s32 mdx, mdy;

            if (port_mouse_look(pad, &mdx, &mdy)) {
                s32 lx = ctl->lookGoal.x >> 16;
                s32 lz = ctl->lookGoal.z >> 16;
                s32 dist = SquareRoot0(lx * lx + lz * lz);
                s32 lo = (base - 0x3C) << 16;
                s32 hi = (base + 0x6E) << 16;

                obj->rot.y += mdx;
                /* 2π/4096 por unidad de ángulo: 1608 / 2^20. */
                ctl->lookGoal.y += (s32) (((long long) mdy * dist * 1608) >> 20);
                if (hi < ctl->lookGoal.y) {
                    ctl->lookGoal.y = hi;
                }
                if (ctl->lookGoal.y < lo) {
                    ctl->lookGoal.y = lo;
                }
                port_mouse_seen(1, obj->rot.x);
            }
        }
#endif
        angle = obj->entity->def->rot.vy << 16;
        WRAP_ANGLE(angle);
        home = angle;
        diff = obj->rot.y;
        WRAP_ANGLE(diff);
        obj->rot.y = diff;
        diff = diff - home;
        WRAP_ANGLE(diff);
        if (abs(diff) > 0x02940000) {
            if (diff < 0) {
                obj->rot.y = home - 0x02940000;
            } else if (diff > 0) {
                obj->rot.y = home + 0x02940000;
            }
        }
        /* El cabeceo mueve la altura de la mirada de la cámara, y el arma cabecea hacia ella. */
        input = CtlDigitalUpdate(pad, AXIS_PITCH, 0);
        if (input == 0 && g_PadAnalog[pad] != 0) {
            input = CtlAxisValue(pad, AXIS_PITCH, 0);
            if (input == 0) {
                input = CtlAxisValueWith(pad, 0, 2, 0);
            }
        }
        input >>= 3;
        if (input != 0) {
            s32 lo;
            s32 hi;

            if (input > 0x30000) {
                input = 0x30000;
            }
            if (input < -0x30000) {
                input = -0x30000;
            }
            lo = (base - 0x3C) << 16;
            hi = (base + 0x6E) << 16;
            ctl->lookGoal.y += input;
            if (hi < ctl->lookGoal.y) {
                ctl->lookGoal.y = hi;
            }
            if (ctl->lookGoal.y < lo) {
                ctl->lookGoal.y = lo;
            }
        }
        lookZ = ctl->lookGoal.z >> 16;
        lookX = ctl->lookGoal.x >> 16;
#ifdef PORT
        gte_ldir(lookX, lookX, lookZ);
#else
        __asm__ volatile(GTE_INSNS("mtc2 %0, $9\n\tmtc2 %0, $10\n\tmtc2 %1, $11") : : "r"(lookX), "r"(lookZ));
#endif
        gte_sqr0();
        lookDy = (ctl->lookGoal.y >> 16) - base;
        gte_stmac(lookX, unusedY, lookZ); /* desde aquí, sus cuadrados */
        obj->rot.x = -ratan2(lookDy, SquareRoot0(lookX + lookZ)) << 16;
    } else if (obj->rideFlags & RIDE_ON) {
        inl_ObjFromHandle(obj->hParent)->flags2 |= OBJ2_BLOCKS_SIGHT;
    }
    /* Disparo cada tres fotogramas: manejada, balas del jugador con vibración y temblor; sola, al jugador. Fogonazo,
       retroceso al azar y sonido. */
end:
    if (obj->vars[GVAR_FIRING] != 0) {
        if (obj->vars[GVAR_WAIT] > 0) {
            obj->vars[GVAR_WAIT]--;
            goto zero;
        }
        if (obj->vars[GVAR_MANNED] != 0) {
            PlayerCtl *riderCtl;

            bullet = (Bullet_Create)(obj, 0x94, 0x38, NULL, 0, 0, 0, 0x50000, 0, 0, TYPE_ENEMY_BULLET, 0, 0, 0);
            if (bullet != NULL) {
                bullet->collideMask = OBJ_ENEMY | OBJ_DOG | OBJ_PROP | OBJ_SCENE;
                bullet->flags |= OBJ_PLAYER_SHOT;
                bullet->flags2 |= OBJ2_LEAVES_DECAL;
                if (((rand() * 100) >> 15) >= 0x33) {
                    DelayedSound_Create(obj, &obj->pos, 0xCCCC);
                }
            }
            riderCtl = rider->ctl;
            PadSetVibration(riderCtl->pad, 0, 0xFF, 3, 1);
            Camera_Shake(inl_ObjFromHandle(riderCtl->hCamera), 5, 3);
            g_LevelShots++;
        } else {
            SVECTOR target;

            target.vx = (g_pPlayerObj->pos.x >> 16);
            target.vy = (g_pPlayerObj->pos.y - (g_pPlayerObj->height >> 1)) >> 16;
            target.vz = (g_pPlayerObj->pos.z >> 16);
            bullet = (Bullet_Create)(obj, 0x94, 0x38, &target, 0, 0, 0, 0x50000, 0, 0, TYPE_ENEMY_BULLET, 0, 0, 0);
            if (bullet != NULL) {
                bullet->collideMask = OBJ_PLAYER | OBJ_PROP | OBJ_SCENE;
                bullet->flags |= OBJ_ENEMY_SHOT;
            }
        }
        Flash_Trigger(obj->ctl);
        obj->vars[GVAR_KICK_Z] = ((rand() * 20) >> 15) - 10;
        obj->vars[GVAR_KICK_X] = ((rand() * 66) >> 15) - 33;
        obj->vars[GVAR_KICK_Y] = ((rand() * 40) >> 15) - 20;
        bullet->rot.x += obj->vars[GVAR_KICK_X] << 16;
        bullet->rot.y += obj->vars[GVAR_KICK_Y] << 16;
        Sound_Play(1, 0xB, obj, 0x20000, 0, 0x10000, 0x1800, 0, 0, 2, 0);
        obj->vars[GVAR_WAIT] = 2;
    } else {
        obj->vars[GVAR_WAIT] = 0;
    zero:
        obj->vars[GVAR_KICK_Z] = 0;
        obj->vars[GVAR_KICK_X] = 0;
        obj->vars[GVAR_KICK_Y] = 0;
    }
    obj->vars[GVAR_WAS_RIDDEN] = obj->rideFlags & RIDE_ON;
    obj->vars[GVAR_WAS_MANNED] = obj->vars[GVAR_MANNED];
}

/* OnTouch del arma fija. */
s32 FixedGun_OnTouch(Obj *obj, Obj *other) {
    SVECTOR normal;

    return Obj_Collide(obj, other, &normal, 0) != 0;
}

/* Crea un arma fija (TYPE_FIXED_GUN), con fogonazo y bloque de IA, que usan las órdenes de comportamiento de su
   programa de animación (AnimCmd_SetBehaviour). La vista que se le pone solo la leerían las consultas de vista
   (Ai_CanSee) y de oído (QRY_HEARS, que toma detectRange), y los programas del arma en los 8 .BSD que la traen no hacen
   ninguna (research CK3). */
Obj *FixedGun_Create(Entity *ent, ObjDef *def) {
    EntityDefProp *edef;
    Obj *obj;

    edef = (EntityDefProp *) ent->def;
    obj = Obj_Create(CREATE_RENDER | CREATE_PARTS, sizeof(Flash), def->id, RENDER_SHARED | RENDER_NO_OT, 0, 0xA, 0,
                     def);
    if (obj != NULL) {
        s32 type;
        s32 offscreenFrames;
        s32 x;
        u8 k;
        AiBlock *ai = AiBlock_Alloc();

        obj->ai = ai;
        /* Pins: las dos constantes en a2 y a1, como el original (sin ellos cambian el reparto y el orden). */
        {
            MATCH_REG(s32, c1, "$6") = OBJ_CULL_POSE | OBJ_CULL_DRAW | OBJ_FROZEN | OBJ_FIXED_GUN | OBJ_DELETE_OFFSCREEN;
            MATCH_REG(s32, c2, "$5") = OBJ2_YIELDS_SLOT | OBJ2_NO_AIM | OBJ2_NO_FLOOR | OBJ2_NO_WALLS;
            type = def->type;
            obj->flags2 = c2;
            obj->flags = c1;
        }
        /* Instancia, vida y posición de la entidad; nadie la maneja y su giro de base es el de la entidad. */
        k = g_FixedGunInstances;
        obj->collideMask = OBJ_PLAYER | OBJ_ENEMY | OBJ_PROP;
        obj->type = type;
        offscreenFrames = edef->offscreenFrames;
        obj->offscreenFrames = offscreenFrames;
        obj->offscreenLeft = offscreenFrames;
        x = edef->health;
        g_FixedGunInstances = k + 1;
        obj->instance = k;
        obj->vars[GVAR_WAS_RIDDEN] = 0;
        x <<= 16;
        obj->maxHealth = x;
        obj->health = x;
        setVec3(&obj->pos, edef->hdr.pos.vx << 16, edef->hdr.pos.vy << 16, edef->hdr.pos.vz << 16);
        setVec3(&obj->prevRot, edef->hdr.rot.vx << 16, edef->hdr.rot.vy << 16, edef->hdr.rot.vz << 16);
        setVec3(&obj->prevPos, edef->hdr.pos.vx << 16, edef->hdr.pos.vy << 16, edef->hdr.pos.vz << 16);
        obj->onUpdate = FixedGun_Update;
        obj->onDraw = FixedGun_Draw;
        obj->onDelete = ObjectDeleteHandler;
        obj->onTouch = FixedGun_OnTouch;
        obj->radius = 0;
        obj->vars[GVAR_WAS_MANNED] = 0;
        obj->vars[GVAR_MANNED] = 0;
        obj->onDamage = 0;
        obj->onCollide = 0;
        obj->vars[GVAR_BASE_YAW] = obj->prevRot.y;
        /* Vista de su AiBlock: 3000 de alcance y fovHalf 0x200, unos 45 grados a cada lado (90 en total). Nadie la lee:
           solo lo harían las consultas de vista y de oído de la orden 46, y los programas del arma no las hacen. */
        ai->eyeJoint = 0xD;
        ai->detectRange = 0xBB8;
        ai->sightRange = 0xBB8;
        ai->fovHalf = 0x200;
        ai->heldPoint = -1;
        ai->wallSide = 0;
        ai->slowDist = 0;
        ai->cruiseSpeed = 0x10000;
        obj->boundRadius = 100;
        obj->wallRadius = 100;
        obj->boundLocal.vy = -(obj->boundRadius >> 1);
        ai->radius = obj->radius;
        ai->boundRadius = obj->boundRadius;
        ai->wallProbeBase[1] = 0;
        ai->wallProbeBase[0] = 0;
        ai->wallProbe[1] = 0;
        ai->wallProbe[0] = 0;
        Flash_Init(obj->ctl, obj, 0, 0x38, NULL);
    }
    return obj;
}

/* OnUpdate de TYPE_ANIM_PROP: disparadores y programa de animación. */
void AnimProp_Update(Obj *obj) {
    Obj_CheckAnimTriggers(obj);
    Obj_UpdateAnim(obj);
}

/* Crea un objeto TYPE_ANIM_PROP: modelo sin colisión que solo corre su programa de animación. */
Obj *AnimProp_Create(Entity *ent, ObjDef *def) {
    Obj *obj;
    EntityDefProp *edef;

    edef = (EntityDefProp *) ent->def;
    obj = Obj_Create(CREATE_RENDER | CREATE_PARTS, 0, def->id, RENDER_SHARED | RENDER_NO_OT, 0, 5, 6, def);
    if (obj != NULL) {
        ObjDef *m;
        s32 offscreenFrames;
        s32 x;
        u8 k;
        u8 *kp;
        s32 type = def->type;

        /* Pins: la constante de flags y luego la dirección del contador en a0, y el contador en v1, como el original
           (sin ellos, v0/v1 y la carga se adelanta). Con `obj->instance = g_AnimPropInstances++` quedan 10 líneas. */
        { MATCH_REG(s32, c1, "$4") = OBJ_CULL_POSE | OBJ_CULL_DRAW | OBJ_DELETE_OFFSCREEN; obj->flags = c1; }
        obj->collideMask = 0;
        obj->flags2 = OBJ2_NO_WALLS | OBJ2_NO_TOUCH | OBJ2_NO_FLOOR | OBJ2_NO_AIM | OBJ2_YIELDS_SLOT;
        obj->type = type;
        offscreenFrames = edef->offscreenFrames;
        kp = &g_AnimPropInstances;
        { MATCH_REG(u8, kk, "$3") = *kp; k = kk; }
        obj->offscreenFrames = offscreenFrames;
        obj->offscreenLeft = offscreenFrames;
        x = edef->health;
        *kp = k + 1;
        obj->onUpdate = AnimProp_Update;
        obj->onDraw = Obj_DefaultDraw;
        obj->onDelete = ObjectDeleteHandler;
        obj->radius = 0;
        obj->instance = k;
        obj->onDamage = NULL;
        obj->onCollide = NULL;
        x <<= 16;
        obj->maxHealth = x;
        obj->health = x;
        m = obj->render->def;
        Obj_SetBoundsFromBox(obj, m->corners, &m->corners[7]);
        obj->numParts = 0;
    }
    return obj;
}

/* OnUpdate de TYPE_SOLID_PROP: disparadores y programa de animación. */
void SolidProp_Update(Obj *obj) {
    Obj_CheckAnimTriggers(obj);
    Obj_UpdateAnim(obj);
}

/* Crea un objeto TYPE_SOLID_PROP: como AnimProp_Create, pero con colisión. */
Obj *SolidProp_Create(Entity *ent, ObjDef *def) {
    Obj *obj;
    MATCH_REG(u8, k, "$3"); /* pin: el contador en v1 y su dirección en a1, como el original */
    EntityDefProp *edef;

    edef = (EntityDefProp *) ent->def;
    obj = Obj_Create(CREATE_RENDER | CREATE_PARTS, 0, def->id, RENDER_SHARED | RENDER_NO_OT, 0, 0xA, 6, def);
    if (obj != NULL) {
        ObjDef *m;
        s32 offscreenFrames;
        s32 x;
        s32 type = def->type;

        obj->collideMask = OBJ_PLAYER | OBJ_ENEMY | OBJ_DOG | OBJ_EXPLOSION | OBJ_SCENE | OBJ_GRENADE | OBJ_FIXED_GUN | OBJ_TARGET;
        obj->flags = OBJ_PROP | OBJ_DELETE_OFFSCREEN | OBJ_CULL_DRAW | OBJ_CULL_POSE;
        /* OBJ2_LEAVES_DECAL solo lo mira una bala (Projectile_OnCollide): en un decorado no hace nada. */
        obj->flags2 = OBJ2_NO_FLOOR | OBJ2_BLOCKS_SIGHT | OBJ2_YIELDS_SLOT | OBJ2_LEAVES_DECAL;
        obj->type = type;
        offscreenFrames = edef->offscreenFrames;
        k = g_SolidPropInstances;
        obj->offscreenFrames = offscreenFrames;
        obj->offscreenLeft = offscreenFrames;
        x = edef->health;
        g_SolidPropInstances = k + 1;
        obj->onUpdate = SolidProp_Update;
        obj->onDraw = Obj_DefaultDraw;
        obj->onDelete = ObjectDeleteHandler;
        obj->radius = 0;
        obj->instance = k;
        obj->onDamage = NULL;
        obj->onCollide = NULL;
        x <<= 16;
        obj->maxHealth = x;
        obj->health = x;
        m = obj->render->def;
        Obj_SetBoxFromPoints(obj, m->corners, &m->corners[7], -1);
        obj->numParts = 0;
    }
    return obj;
}

/* OnDraw de la caja sin modelo. Cuenta los fotogramas fuera de vista. */
void BoxProp_Draw(Obj *obj) {
    obj->seen = 1;
    if (Obj_BoundsInView(obj) == 0) {
        Obj_TickOffscreen(obj);
        return;
    }
    obj->offscreenLeft = obj->offscreenFrames;
}

/* Crea un objeto sin modelo de tipo TYPE_BOX, TYPE_BOX_GHOST o TYPE_BOX2: una caja que recibe daño. */
Obj *BoxProp_Create(Entity *ent, ObjDef *def) {
    EntityDefProp *edef;
    Obj *obj;

    edef = (EntityDefProp *) ent->def;
    obj = Obj_Create(0, 0, -1, 0, 0, 0, 6, 0);
    if (obj != NULL) {
        SVECTOR lo;
        SVECTOR hi;
        s32 t;
        u8 k;
        s32 x;
        u8 *kp = &g_BoxPropInstances;

        { u8 kk = *kp; k = kk; }
        obj->type = def->type;
        obj->offscreenLeft = obj->offscreenFrames = edef->offscreenFrames;
        x = edef->health;
        *kp = k + 1;
        obj->instance = k;
        x <<= 16;
        obj->health = obj->maxHealth = x;
        setVec3(&obj->pos, edef->hdr.pos.vx << 16, edef->hdr.pos.vy << 16, edef->hdr.pos.vz << 16);
        setVec3(&obj->prevRot, edef->hdr.rot.vx << 16, edef->hdr.rot.vy << 16, edef->hdr.rot.vz << 16);
        setVec3(&obj->prevPos, edef->hdr.pos.vx << 16, edef->hdr.pos.vy << 16, edef->hdr.pos.vz << 16);
        /* Fuera de pantalla, 5 fotogramas siempre (el valor de la entidad se pisa). */
        obj->offscreenLeft = obj->offscreenFrames = 5;
        obj->radius = 0;
        obj->numParts = 0;
        obj->onUpdate = 0;
        obj->onDraw = (void *) BoxProp_Draw;
        obj->onDamage = 0;
        obj->onCollide = 0;
        obj->onDelete = ObjectDeleteHandler;
        /* Caja centrada en la entidad con el tamaño de su cabecera (en valor absoluto). */
        t = edef->hdr.sizeX;
        if (t < 0) {
            t = -t;
        }
        lo.vx = -(t >> 1);
        t = edef->hdr.sizeY;
        if (t < 0) {
            t = -t;
        }
        lo.vy = -(t >> 1);
        t = edef->hdr.sizeZ;
        if (t < 0) {
            t = -t;
        }
        lo.vz = -(t >> 1);
        t = edef->hdr.sizeX;
        if (t < 0) {
            t = -t;
        }
        hi.vx = (t >> 1);
        t = edef->hdr.sizeY;
        if (t < 0) {
            t = -t;
        }
        hi.vy = (t >> 1);
        t = edef->hdr.sizeZ;
        if (t < 0) {
            t = -t;
        }
        hi.vz = (t >> 1);
        /* La fantasma no choca (solo caja envolvente); las otras, caja de seis planos como un TYPE_PROP. */
        if (obj->type == TYPE_BOX_GHOST) {
            obj->collideMask = 0;
            obj->flags = OBJ_DELETE_OFFSCREEN | OBJ_FROZEN | OBJ_CULL_DRAW | OBJ_CULL_POSE | OBJ_HIT_COUNTED;
            obj->flags2 = OBJ2_NO_WALLS | OBJ2_NO_TOUCH | OBJ2_NO_FLOOR | OBJ2_NO_AIM | OBJ2_YIELDS_SLOT;
            Obj_SetBoundsFromBox(obj, &lo, &hi);
            obj->onTouch = 0;
            obj->numPlanes = 0;
        } else {
            obj->collideMask = OBJ_PLAYER | OBJ_ENEMY | OBJ_DOG | OBJ_EXPLOSION | OBJ_SCENE | OBJ_GRENADE | OBJ_FIXED_GUN | OBJ_TARGET;
            obj->flags = OBJ_PROP | OBJ_DELETE_OFFSCREEN | OBJ_FROZEN | OBJ_CULL_DRAW | OBJ_CULL_POSE | OBJ_HIT_COUNTED;
            obj->flags2 = OBJ2_NO_WALLS | OBJ2_NO_FLOOR | OBJ2_BLOCKS_SIGHT | OBJ2_YIELDS_SLOT;
            obj->onTouch = Prop_OnTouch;
            Obj_SetBoxFromPoints(obj, &lo, &hi, -1);
        }
    }
    return obj;
}

/* Crea la alarma de un punto de la escena: un sonido (banco, volumen y tono) que se repite a intervalos, 0x708
   fotogramas como mucho. */
Obj *Alarm_Create(s32 snd, s8 bank, s32 interval, s32 jitter, s32 vol, s32 volRand, s32 pitch, s32 pitchRand,
                  s32 point) {
    Obj *obj = Obj_Create(0, sizeof(AlarmCtl), -1, 0, 0, 0, 0, 0);

    if (obj != NULL) {
        AlarmCtl *ctl;

        obj->type = TYPE_ALARM;
        obj->onUpdate = Alarm_Update;
        obj->onDelete = Alarm_OnDelete;
        obj->collideMask = 0;
        obj->onDraw = NULL;
        obj->onDamage = NULL;
        obj->onCollide = NULL;
        obj->flags2 |= OBJ2_NO_AIM;
        ctl = obj->ctl;
        /* Truco de la alarma («Temperamental Tocsin»): un sonido cualquiera de 25 (20 del banco 0 y 5 del modelo 0xB8534EAA) y, la mitad de las
           veces, tono al azar (más grave para los del modelo y unos cuantos). */
        if (g_GameOpts.cheatsOn & CHEAT_ALARM) {
            s32 i;
            s32 r;

            u16 tbl[25] = {0xC, 0xD, 0xF, 0x10, 0x11, 0x12, 0x13, 0x19, 0x1A, 0x1B, 0x1C, 0x1D, 0x1E,
                0x1F, 0x20, 0x21, 0x22, 0x23, 0x2C, 0x32, 0, 1, 4, 5, 0x1F};

            i = rand() % 25;
            r = rand() % 2;
            snd = tbl[i];
            if (i < 20) {
                bank = 0;
            } else {
                bank = (ObjDef_Get(ObjDef_Find(0xB8534EAA)))->soundBank;
            }
            if (r != 0) {
                if (bank != 0 || snd == 0x1F || snd == 0x1A || snd == 0x19 ||
                    (snd == 0x2C && (g_LevelParams.mission == 2 || g_LevelParams.level == 1))) {
                    pitch = ((rand() * 0x2EE0) >> 15) + 0x2000;
                } else {
                    pitch = ((rand() * 0x4E20) >> 15) + 0x4000;
                }
            }
        } else {
            /* Sin truco, el tono de la sirena según la misión (normal en 4, 8 y 9 y en la 3 salvo el nivel 1; la
               mitad en 2, 5 y el nivel 1 de la 3). */
            switch (g_LevelParams.mission) {
            case 4:
            case 8:
            case 9:
                pitch = 0x10000;
                break;
            case 3:
                if (g_LevelParams.level == 1) {
                    pitch = 0x8000;
                } else {
                    pitch = 0x10000;
                }
                break;
            case 2:
            case 5:
                pitch = 0x8000;
                break;
            }
        }
        /* El toque arranca en cuanto pase el primer Alarm_Update; además suena el aviso 0x13 del banco 0. */
        ctl->tone.bank = bank;
        ctl->tone.snd = snd;
        ctl->tone.nextTime = 0;
        ctl->tone.interval = interval;
        ctl->tone.jitter = jitter;
        ctl->tone.vol = vol;
        ctl->tone.volRand = volRand;
        ctl->tone.pitch = pitch;
        ctl->tone.pitchRand = pitchRand;
        ctl->tone.armed = 0;
        ctl->tone.voice = -1;
        ctl->point = point;
        ctl->frames = 0;
        obj->flags |= OBJ_CENTER_SOUND;
        Sound_Play(0, SND0_CLICK, obj, 0x10000, 0, 0x10000, 0x3333, 0, 0, 0, 0);
    }
    return obj;
}

/* OnUpdate de la alarma. Se borra al acabar su tiempo o al destruirse la entidad del punto. */
void Alarm_Update(Obj *obj) {
    AlarmCtl *ctl = obj->ctl;
    s32 now = VSync(-1);
    ScenePoint *point;
    Entity *ent;
    AlarmTone *tone = &ctl->tone;

    /* Dura 60 s (0x708 fotogramas a 30 Hz), o hasta que muere la entidad del punto que la disparó (si es la entidad que nombra el punto: el var5 de su
       definición es el id del punto). */
    if (++ctl->frames > 0x708) {
        Obj_Delete(obj);
        return;
    }
    point = &((SceneCtl *) g_pSceneObj->ctl)->points[ctl->point];
    ent = ELEM(((SceneCtl *) g_pSceneObj->ctl)->entityList, point->entity);
    if (ent->def->var5 == (s16) point->id && (ent->flags & ENT_DEAD)) {
        Obj_Delete(obj);
        return;
    }
    /* Cuando acaba el toque anterior, se programa el siguiente tras `interval` (más algo al azar); al llegar la
       hora, suena. */
    if (!(tone->armed & 0x80)) {
        if (tone->voice == -1 || g_VoiceState[tone->voice] != 1) {
            tone->nextTime = now;
            tone->armed |= 0x80;
            if (tone->voice != -1) {
                tone->nextTime += tone->interval;
                if (tone->jitter > 0) {
                    tone->nextTime += rand() % tone->jitter;
                }
            }
        }
        if (!(tone->armed & 0x80)) {
            return;
        }
    }
    if (tone->nextTime <= now) {
        tone->voice = Sound_Play(tone->bank, tone->snd, obj, tone->vol, tone->volRand, tone->pitch,
                                 tone->pitchRand, 0, 0, 0, 0);
        tone->armed ^= 0x80;
    }
}

/* OnDelete de la alarma. Para su voz (salvo la 0: compara > 0) y deja el nivel sin alarma (g_AlarmPoint a -1,
   g_pAlarmObj a NULL). */
void Alarm_OnDelete(Obj *obj) {
    s8 voice2 = ((AlarmCtl *) obj->ctl)->tone.voice;

    if (voice2 > 0) {
        Sound_StopVoice(voice2);
    }
    g_AlarmPoint = -1;
    g_pAlarmObj = 0;
    obj->onUpdate = 0;
    SimpleObjectDeleteHandler(obj);
}

/* Arranca la alarma del punto de la escena con ese identificador y avisa a los objetos de su entidad. Si ya suena una
 * la acaba. */
void Alarm_Start(s32 pointId) {
    s32 numPoints;
    s32 entityList;
    Entity *ent;
    SceneCtl *scene;
    ScenePoint *point;
    ScenePoint *points;
    s32 found = -1;
    s32 i = 0;

    scene = g_pSceneObj->ctl;
    numPoints = scene->numPoints;
    points = scene->points;
    entityList = ((s32) scene->entityList);
    point = NULL;
    /* El último punto con ese identificador. */
    for (; i < numPoints; i++, points++) {
        if (points->id == pointId) {
            point = points;
            found = i;
        }
    }
    if ((point != NULL) &&
        ((ent = (Entity *) ((point->entity * 8) + entityList), (ent->def->var5 != ((s16) point->id))) ||
         !(ent->flags & ENT_DEAD))) {
        /* Con el punto vivo (o su entidad no es la que lo nombra): si ya suena una alarma, se acaba; si no, empieza
           la sirena 0x2C, los soldados reciben REQ_ALARM y los objetos de la entidad del punto emiten MSG_ALARM. */
        if (g_AlarmPoint != -1) {
            if ((g_pAlarmObj) != NULL) {
                ((AlarmCtl *) g_pAlarmObj->ctl)->frames = 0x709 /* acaba en el próximo fotograma */;
            }
        } else {
            Obj *obj = Alarm_Create(0x2C, 0, 0xA, 0, 0x20000, 0, 0x8000, 0, found);

            if (obj != NULL) {
                s32 entRef;
                Obj *other;
                Obj *obj2;

                g_AlarmPoint = found;
                ObjList_InsertAfterCamera(obj);
                obj2 = g_pObjectList;
                g_pAlarmObj = obj;
                for (; obj2 != NULL; obj2 = obj2->next) {
                    if (obj2->type == TYPE_SOLDIER && !(obj2->flags & (OBJ_DELETED | OBJ_DEAD))) {
                        obj2->request |= REQ_ALARM;
                    }
                }
                other = g_pObjectList;
                entRef = entityList + (point->entity * 8);
                for (; other != NULL; other = other->next) {
                    if (entRef == (s32) other->entity) {
                        Msg_Send(MSG_ALARM, other, 0, 0);
                    }
                }
            }
        }
    }
}

ASM_PAD(1);
