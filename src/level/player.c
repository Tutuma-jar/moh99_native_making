/* Jugador: movimiento, disparo, apuntado, daño y HUD. */
#include "game.h"

s32 libc_labs();
void PlayerDead_Stub(Obj *obj, void *ctl);
extern s32 g_LowViewOn;
extern s32 g_TspSubdiv;

/* Longitud aproximada de un vector de enteros: la mayor componente más un cuarto de las otras dos. */
static inline s32 inl_DistVec(VECTOR *d) {
    s32 x;
    s32 y;
    s32 z;
    s32 t;
    s32 t2;

    x = abs(d->vx);
    y = abs(d->vy);
    z = abs(d->vz);
    t = x;
    if (x < y) {
        x = y;
        y = t;
    }
    if (x < z) {
        t2 = x;
        x = z;
        z = t2;
    }
    y += z;
    x += y >> 2;
    return x;
}

/* Vector en 16.16 a enteros. */
static inline void inl_ToSV(SVECTOR *s, VECTOR *v) {
    s32 x = v->vx >> 16;
    s32 y = v->vy >> 16;
    s32 z = v->vz >> 16;

    setVector(s, x, y, z);
}

/* El jugador se pone de pie: altura de colisión de pie y, con mando (`pad` >= 0), ejes de movimiento a su escala base,
 * altura del ojo a la que va la cámara (`eyeHeightGoal`, -240) y la subdivisión de los triángulos cercanos del TSP a la
 * de pie (g_TspNearZ, g_LowViewOn, g_TspSubdiv). */
void Player_Stand(Obj *obj, s32 pad) {
    PlayerCtl *ctl = obj->ctl;

    ctl->flags &= ~PL_CROUCHED;
    ctl->flags &= ~PL_PITCH_LOCK;
    obj->height = ctl->standHeight;
    obj->boundLocal.vy = -100;
    /* Ejes de andar y de lado a su escala normal. Lo que sigue es el tramo común de altura del ojo (el mismo de
       Player_Crouch y de agacharse en Player_Update): agachado, ojo a -80 (-150 en la misión 5, nivel 4), el plano
       de subdivisión del TSP a 300 como mínimo y la subdivisión a 2; de pie, ojo a -240 y vuelta a 250 y 1. Aquí
       PL_CROUCHED se acaba de borrar: siempre va por la rama de pie. */
    if (pad >= 0) {
        CtlAxisSetScale(pad, AXIS_WALK, 0, SET_RESET);
        CtlAxisSetScale(pad, AXIS_STRAFE, 0, SET_RESET);
        CtlDigitalSetValue(pad, AXIS_WALK, 0, SET_RESET);
        CtlDigitalSetValue(pad, AXIS_STRAFE, 0, SET_RESET);
        if (ctl->flags & PL_CROUCHED) {
            if (g_LevelParams.mission == 5 && g_LevelParams.level == 4) {
                ctl->eyeHeightGoal = -150;
            } else {
                ctl->eyeHeightGoal = -80;
                if (g_TspNearZ < 300) {
                    g_TspNearZ = 300;
                }
                if (g_LowViewOn == 0) {
                    if (g_TspSubdiv < 2) {
                        g_TspSubdiv = 2;
                    }
                    g_LowViewOn = 1;
                }
            }
        } else {
            if (g_TspNearZ > 250) {
                g_TspNearZ = 250;
            }
            if (g_LowViewOn != 0) {
                if (g_TspSubdiv >= 2) {
                    g_TspSubdiv = 1;
                }
                g_LowViewOn = 0;
            }
            ctl->eyeHeightGoal = -240;
        }
    }
}

/* El jugador se agacha (PL_CROUCHED, sin PL_PITCH_LOCK): altura de colisión 0x500000 si no cuelga de otro objeto
   (hParent) y, con mando, ejes de movimiento a la cuarta parte, ojo más bajo (-80) y más subdivisión de los triángulos
   cercanos del TSP; en la misión 5, nivel 4, solo el ojo, a -150. */
void Player_Crouch(Obj *obj, s32 pad) {
    PlayerCtl *ctl = obj->ctl;

    ctl->flags |= PL_CROUCHED;
    ctl->flags &= ~PL_PITCH_LOCK;
    if (Handle_IsStale(&obj->hParent) != 0) {
        obj->height = 0x500000;
        obj->boundLocal.vy = 0;
    }
    /* Ejes de andar y de lado a la cuarta parte y el tramo común de altura del ojo (ver Player_Stand): con
       PL_CROUCHED recién puesto, siempre por la rama de agachado. */
    if (pad >= 0) {
        CtlAxisSetScale(pad, AXIS_WALK, 2, SET_SHR);
        CtlAxisSetScale(pad, AXIS_STRAFE, 2, SET_SHR);
        CtlDigitalSetValue(pad, AXIS_WALK, 2, SET_SHR);
        CtlDigitalSetValue(pad, AXIS_STRAFE, 2, SET_SHR);
        if (ctl->flags & PL_CROUCHED) {
            if (g_LevelParams.mission == 5 && g_LevelParams.level == 4) {
                ctl->eyeHeightGoal = -150;
            } else {
                ctl->eyeHeightGoal = -80;
                if (g_TspNearZ < 300) {
                    g_TspNearZ = 300;
                }
                if (g_LowViewOn == 0) {
                    if (g_TspSubdiv < 2) {
                        g_TspSubdiv = 2;
                    }
                    g_LowViewOn = 1;
                }
            }
        } else {
            if (g_TspNearZ > 250) {
                g_TspNearZ = 250;
            }
            if (g_LowViewOn != 0) {
                if (g_TspSubdiv >= 2) {
                    g_TspSubdiv = 1;
                }
                g_LowViewOn = 0;
            }
            ctl->eyeHeightGoal = -240;
        }
    }
}

/* onUpdate del jugador muerto: sigue a la cámara animada y lanza el fundido final. */
void Player_UpdateDead(Obj *obj) {
    RenderObj *mdl;
    PlayerCtl *ctl;
    Obj *cameraObj;
    CameraCtl *cam;

    ctl = obj->ctl;
    cameraObj = g_pCameraObj;
    mdl = cameraObj->render;
    cam = cameraObj->ctl;
    /* Con la cámara animada de la muerte: el cuerpo copia su posición; al acabar la animación de la cámara (vars[2]
       == -1) arranca un fundido a negro (resta blanco) y, cuando ese fundido desaparece, pide reaparecer. Sin fundido libre,
       reaparece ya. */
    if ((mdl != NULL) && (mdl->skel != 0) && (cam->mode & CAM_ANIM)) {
        obj->onGround = cameraObj->onGround;
        obj->pos = cameraObj->pos;
        obj->rot = cameraObj->rot;
        obj->prevPos = cameraObj->prevPos;
        obj->prevRot = cameraObj->prevRot;
        if (obj->chan[0].toFrame == -1) {
            ctl->flags |= PL_DEATH_FADE_OUT;
        }
        if (ctl->flags & PL_DEATH_FADED) {
            if (Obj_FindByType(TYPE_FADE, ctl->pad) == NULL) {
                g_LevelFlags |= LVL_RESPAWN;
                PadSetVibration(ctl->pad, 0, 0, 0, 0);
                obj->state |= ST_DIED;
            }
        } else if (cameraObj->vars[0x02] == -1) {
            Obj *other = ScreenFade_Create(FADE_ON, 0x32, 0xF, 0, 0, 0, 0, 0xFF, 0xFF, 0xFF, NULL);

            if (other != NULL) {
                ctl->flags |= PL_DEATH_FADED;
                other->instance = ctl->pad;
            } else {
                g_LevelFlags |= LVL_RESPAWN;
                PadSetVibration(ctl->pad, 0, 0, 0, 0);
                obj->state |= ST_DIED;
            }
        }
    /* Sin cámara animada (o ya no en CAM_ANIM) y con OBJ_BROKEN: reaparición inmediata con dos fundidos (a negro y
       vuelta). En C nada pone OBJ_BROKEN al jugador; en los datos, el programa 6 de animación de su arma (orden 16), al
       que salta (orden 29) un disparador con ST_DIED que pone el programa 2, el de sacar el arma (PANIM_DRAW) y primera
       animación del modelo, así que queda en la tabla de disparadores del modelo. Las 105 ObjDef de arma del disco lo
       tienen y ninguna otra orden de sus programas nombra ese bit (research CL3, animbroken.py). Con la cámara con
       esqueleto no salta al morir (Player_Update llama a Player_Die antes de mirar los disparadores, y esta quita
       ST_DIED y arranca PANIM_DEATH); salta luego, cuando esta función vuelve a poner ST_DIED al pedir la
       reaparición, pero sin efecto: con la cámara en CAM_ANIM no se llega a esta rama. */
    } else if (obj->flags & OBJ_BROKEN) {
        g_pDynLightObj = NULL;
        g_LevelFlags |= LVL_RESPAWN | LVL_RESPAWN_P1;
        ScreenFade_Create(FADE_ON, 0, 5, 0, 0, 0, 0, 0xFF, 0xFF, 0xFF, &g_DrawCtx.drawEnv[0][0].clip);
        ScreenFade_Create(FADE_ON, 5, 0x19, 0, 0xFF, 0xFF, 0xFF, 0, 0, 0, &g_DrawCtx.drawEnv[0][0].clip);
        PadSetVibration(ctl->pad, 0, 0, 0, 0);
    }
    /* Animación del modelo en primera persona; un lado negativo se corrige a 1 girando media vuelta. */
    Obj_CheckAnimTriggers(obj);
    if (obj->side < 0) {
        obj->side = 1;
        obj->sidePrev = 1;
        obj->rot.y += 0x08000000;
    }
    Obj_UpdateAnim(obj);
    PlayerDead_Stub(obj, obj->ctl);
}

/* Arranca la muerte del jugador: él pasa a Player_UpdateDead y, si la cámara tiene esqueleto, ella al modo animado. */
s32 Player_Die(Obj *obj, s32 pad, s32 cause) {
    PlayerCtl *ctl = obj->ctl;

    if (obj->state & ST_DIED) {
        RenderObj *mdl;
        Obj *cameraObj = g_pCameraObj;
        CameraCtl *cam = cameraObj->ctl;

        /* El jugador deja de recibir daño y choques; si la cámara tiene esqueleto, pasa a CAM_ANIM y hereda la
           posición, la caja y el suelo del jugador. */
        obj->onUpdate = Player_UpdateDead;
        obj->onDamage = NULL;
        obj->onCollide = NULL;
        obj->onTouch = NULL;
        mdl = cameraObj->render;
        if ((mdl != NULL) && (mdl->skel != 0)) {
            obj->state &= ~ST_DIED;
            Obj_SetAnim(obj, PANIM_DEATH, 0, 0);
            cam->mode = CAM_ANIM;
            cam->offShift = 3;
            obj->rot.x = 0;
            obj->rot.z = 0;
            cameraObj->flags = OBJ_CAMERA | OBJ_COLLIDES | OBJ_GRAVITY | OBJ_ANIM_MOTION;
            cameraObj->flags2 = OBJ2_NO_AIM;
            cameraObj->onTouch = Obj_Touches;
            cameraObj->collideMask = OBJ_PROP | OBJ_SCENE;
            cameraObj->onCollide = Obj_StopOnHit;
            cameraObj->onGround = obj->onGround;
            cameraObj->pos = obj->pos;
            cameraObj->rot = obj->rot;
            cameraObj->prevPos = obj->prevPos;
            cameraObj->prevRot = obj->prevRot;
            cameraObj->scale = obj->scale;
            cameraObj->boundLocal = obj->boundLocal;
            cameraObj->bound = obj->bound;
            cameraObj->boundRadius = obj->boundRadius;
            cameraObj->radius = obj->radius;
            cameraObj->height = obj->height;
            cameraObj->wallRadius = obj->wallRadius;
            cameraObj->floorY = obj->floorY;
            /* Animación de muerte de la cámara (vars[2]): 30 agachado, 20 con la causa 0x31 y, si no, una de 0-2 o
               de 10-12 al azar. El cuerpo se congela (OBJ_FROZEN) sin colisión; la gravedad vuelve al final. */
            if (ctl->flags & PL_CROUCHED) {
                cameraObj->vars[0x02] = 30;
            } else if (cause == 0x31) {
                cam->offShift = 3;
                cameraObj->vars[0x02] = 20;
            } else {
                s32 n = RAND(100);

                if ((u32) n < 50) {
                    n = RAND(3) + 10;
                } else {
                    n = RAND(3);
                }
                cameraObj->vars[0x02] = n;
            }
            obj->flags = (obj->flags & ~(OBJ_COLLIDES | OBJ_GRAVITY)) | OBJ_FROZEN;
            obj->flags2 |= OBJ2_NO_WALLS | OBJ2_NO_TOUCH | OBJ2_NO_FLOOR;
        } else {
            /* Sin cámara animada, solo un fundido a negro. */
            ScreenFade_Create(FADE_ON, 0x32, 0xF, 0x78, 0, 0, 0, 0xFF, 0xFF, 0xFF, 0);
        }
        /* En los dos casos se sale de apuntar, de la mira y del arma fija, y vuelven la gravedad y el suelo. */
        ctl->flags &= ~PL_AIMING;
        ctl->flags &= ~PL_SCOPE;
        ctl->flags &= ~PL_SCOPE_MASK;
        ctl->flags &= ~PL_SMOOTH_ZOOM;
        ctl->flags &= ~PL_MOUNTED;
        obj->flags |= OBJ_GRAVITY;
        obj->flags2 &= ~OBJ2_NO_FLOOR;
        return 1;
    }
    return 0;
}

extern char s_SwitchedToDigitalMode[];
extern char s_SwitchedToAnalogMode[];

/* Al empezar (Player_Init) y mientras el tipo de mando no sea el de las opciones aplicadas (padType): aplica las
 * opciones del jugador (esquema de control 0-4, o el 5 si el mando es digital, inversión, ZOOM AIM y FAST
 * AIM) y deja una espera de 30 fotogramas, que Player_Init borra y que solo corre en el cambio de mando
 * siguiente: entonces, durante esos 30, pone a cero velocidad y avance al empezar el fotograma (Player_Control los
 * vuelve a escribir) antes de volver a aplicarlas. Quita PL_PITCH_LOCK y vuelve a poner la postura (de pie y, si lo
 * estaba, agachado) para que los ejes nuevos tomen su escala. Las combinaciones 0x101F y 0x404F son los trucos de
 * salto y de daño. */
void PlayerApplyOptions(Obj *obj, PlayerCtl *ctl, s32 pad) {
    u32 scheme;
    s32 invert;
    s32 zoomAim;
    s32 slowAim;
    s32 crouched;

    /* Trucos: L1+L2+R1+R2 con triángulo y arriba (caída lenta) o con equis y abajo (daño por cuatro), mantenidos al aplicar las opciones. */
    if (((g_PadButtons[pad] & (PAD_L2 | PAD_R2 | PAD_L1 | PAD_R1 | PAD_TRIANGLE | PAD_UP)) ^ (PAD_L2 | PAD_R2 | PAD_L1 | PAD_R1 | PAD_TRIANGLE | PAD_UP)) == 0) {
        ctl->flags |= PL_CHEAT_JUMP;
    }
    if (((g_PadButtons[pad] & (PAD_L2 | PAD_R2 | PAD_L1 | PAD_R1 | PAD_CROSS | PAD_DOWN)) ^ (PAD_L2 | PAD_R2 | PAD_L1 | PAD_R1 | PAD_CROSS | PAD_DOWN)) == 0) {
        ctl->flags |= PL_CHEAT_DAMAGE;
    }
    /* Con la espera pendiente, durante 30 fotogramas pone a cero velocidad y avance (Player_Control los vuelve a
       escribir) sin volver a aplicar las opciones. */
    if (ctl->optionsWait != 0) {
        setVec3(&obj->vel, 0, 0, 0);
        obj->speed = 0;
        ctl->optionsWait--;
        return;
    }
    /* Opciones del jugador 1 o 2: esquema, inversión del eje Y, ZOOM AIM (zum al apuntar y recorrido del punto de mira) y
       FAST AIM. */
    ctl->padType = g_PadAnalog[pad];
    if (pad != 0) {
        scheme = g_GameOpts.p2Config;
        invert = g_GameOpts.p2InvertY;
        zoomAim = g_GameOpts.p2ZoomAim;
        slowAim = g_GameOpts.p2FastAim == 0;
    } else {
        scheme = g_GameOpts.p1Config;
        invert = g_GameOpts.p1InvertY;
        zoomAim = g_GameOpts.p1ZoomAim;
        slowAim = g_GameOpts.p1FastAim == 0;
    }
    if (zoomAim != 0) {
        ctl->crossRangeX = 0xD0;
        ctl->crossRangeY = 0x56;
        ctl->flags |= PL_ZOOM_AIM;
    } else {
        ctl->crossRangeX = 0x40;
        ctl->crossRangeY = 0x1E;
        ctl->flags &= ~PL_ZOOM_AIM;
    }
    if (slowAim != 0) {
        ctl->flags |= PL_SLOW_AIM;
    } else {
        ctl->flags &= ~PL_SLOW_AIM;
    }
    switch (scheme) {
    case 1:
        scheme = 1;
        break;
    case 2:
        scheme = 2;
        break;
    case 3:
        scheme = 3;
        break;
    case 4:
        scheme = 4;
        break;
    default:
        scheme = 0;
        break;
    }
    /* El mando digital usa siempre el esquema 5. Después se vuelve a aplicar la postura para que los ejes nuevos
       tomen su escala. */
    if (ctl->padType == 0) {
        CtlLoadScheme(pad, 5, invert, slowAim);
        CtlAxisDefaultCalibrationAll(pad);
        printf(s_SwitchedToDigitalMode);
        ctl->optionsWait = 0x1E;
        ctl->flags &= ~PL_PITCH_LOCK;
    } else {
        CtlLoadScheme(pad, scheme, invert, slowAim);
        CtlAxisDefaultCalibrationAll(pad);
        printf(s_SwitchedToAnalogMode);
        ctl->optionsWait = 0x1E;
        ctl->flags &= ~PL_PITCH_LOCK;
    }
    crouched = ((u32) ctl->flags >> 1) & 1;
    Player_Stand(obj, pad);
    if (crouched != 0) {
        Player_Crouch(obj, pad);
    }
}

/* Siguiente ranura ocupada después de la actual (`ctl->slot`), dando la vuelta; -1 si no hay. */
s32 Player_NextSlot(Obj *obj) {
    PlayerCtl *ctl = obj->ctl;
    u8 cur = ctl->slot;
    s8 i = cur + 1;

    if (i >= g_SlotCount) {
        i = 0;
    }
    while (i != (s8)cur) {
        if (ctl->ammo[i] != -1) {
            return i;
        }
        i++;
        if (i >= g_SlotCount) {
            i = 0;
        }
    }
    return -1;
}

extern char s_PlayerHasFallenTooFarSuicide[];

/* onUpdate del jugador subido a un arma fija (el objeto de `ctl->hMount`): con
 * la acción (CTL_ACTION) se suelta y vuelve a su posición guardada; si no, se coloca detrás del arma, en su eje Z. */
void Player_UpdateMounted(Obj *obj) {
    PlayerCtl *ctl = obj->ctl;
    u8 pad = ctl->pad;
    CameraCtl *cam = g_pCameraObj->ctl;
    s16 dir[3];

    if (ctl->padType != g_PadAnalog[pad]) {
        PlayerApplyOptions(obj, ctl, pad);
    }
    /* Caída por debajo de 5000: muerte. */
    if (obj->pos.y > 0x13880000) {
        Obj_Hurt(obj, 0x27100000, 0, -1);
        printf(s_PlayerHasFallenTooFarSuicide);
    }
    if (obj->state & ST_DIED) {
        Player_Die(obj, pad, ctl->lastHitBy);
    /* El arma ya no existe (o se soltó el fotograma anterior): vuelve a Player_Update en la posición de antes de
       subirse. */
    } else if (Handle_IsStale(&ctl->hMount)) {
        ctl->flags &= ~PL_MOUNTED;
        obj->onUpdate = Player_Update;
        Camera_ResetOffsets(cam);
        ctl->dismountStamp = obj->updateStamp;
        obj->flags = (obj->flags & ~OBJ_FROZEN) | OBJ_GRAVITY;
        obj->flags2 &= ~(OBJ2_NO_WALLS | OBJ2_NO_FLOOR);
        obj->pos = ctl->mountSavedPos;
    /* Acción: avisa al arma de que se suelta y baja. PL_MOUNTED y onUpdate se quedan hasta el fotograma siguiente,
       que entra por la rama anterior. */
    } else if (CtlActionPressed(pad, CTL_ACTION)) {
        if (Handle_IsStale(&ctl->hMount) == 0) {
            Obj *mount = NULL;

            if (ctl->hMount != 0) {
                mount = g_ObjectTable[ctl->hMount & 0xFFFF];
            }
            mount->request |= REQ_GUN_RELEASED;
        }
        Handle_Set(&ctl->hMount, 0);
        ctl->dismountStamp = obj->updateStamp;
        obj->flags = (obj->flags & ~OBJ_FROZEN) | OBJ_GRAVITY;
        obj->flags2 &= ~(OBJ2_NO_WALLS | OBJ2_NO_FLOOR);
        obj->pos = ctl->mountSavedPos;
    } else {
        Obj *o;

        /* Subido: el jugador, congelado, se coloca 150 detrás del arma en su eje Z (en altura, su propio suelo
           más 155 hacia atrás por ese eje: con el arma horizontal, el suelo) mirando hacia donde ella mira. */
        o = inl_ObjFromHandle(ctl->hMount);
        o->request |= REQ_GUN_TAKEN;
        obj->flags = (obj->flags | OBJ_FROZEN) & ~OBJ_GRAVITY;
        obj->flags2 |= OBJ2_NO_WALLS | OBJ2_NO_FLOOR;
        dir[0] = o->m.m[0][2];
        dir[1] = o->m.m[1][2];
        dir[2] = o->m.m[2][2];
        obj->rot.y = o->rot.y;
        ctl->yaw = o->rot.y;
        obj->pos.x = o->pos.x + (((-dir[0] * 75) >> 11) << 16);
        obj->pos.y = obj->floorY + (((-dir[1] * 155) >> 12) << 16);
        obj->pos.z = o->pos.z + (((-dir[2] * 75) >> 11) << 16);
    }
    /* Lo mismo que el final de Player_Update: animación, escalera, suelo y banderas de un fotograma. */
    Obj_CheckAnimTriggers(obj);
    if (obj->side < 0) {
        obj->side = 1;
        obj->sidePrev = 1;
        obj->rot.y += 0x08000000;
    }
    Obj_UpdateAnim(obj);
    ctl->flagsPrev = ctl->flags;
    if (ctl->ladderTop != 0) {
        ctl->ladderTopPrev = ctl->ladderTop;
        ctl->ladderTop = 0;
    } else if (ctl->ladderTopPrev != 0) {
        obj->vel.y = 0;
        ctl->ladderTopPrev = 0;
    }
    ctl->wasOnGround = obj->onGround;
    ctl->flags &= ~(PL_HOLSTERING | PL_HURT | PL_HURT_HARD);
}

/* onUpdate del jugador: opciones si cambió el mando, muerte por caída o por salud (Player_Die); vivo, apuntar y zum,
   modo de control, guardar y cambiar de arma, acción y recarga, retroceso, disparo, salto, agacharse y altura del ojo,
   mando (Player_Control), recarga sola, piezas en PART_SPENT 4 fotogramas (spentTimer), empujón y zum; al final,
   animación y escalera. */
void Player_Update(Obj *obj) {
    PlayerCtl *ctl = obj->ctl;
    s32 pad = ctl->pad;

    if (ctl->padType != g_PadAnalog[pad]) {
        PlayerApplyOptions(obj, ctl, pad);
    }
    if (obj->pos.y > 0x13880000) {
        Obj_Hurt(obj, 0x27100000, 0, -1);
        printf(&s_PlayerHasFallenTooFarSuicide);
    }
    if (obj->state & ST_DIED) {
        Player_Die(obj, pad, ctl->lastHitBy);
    } else {
        CameraCtl *cam;

        if (obj->onGround != 0) {
            if (Obj_GetVar(3, obj) & 2) {
                obj->state |= ST_BUMPED;
            }
        }
        if (obj->onGround != 0 && CtlActionHeld(pad, CTL_AIM) != 0) {
            ctl->flags |= PL_AIMING;
            if (ctl->weapon == WPN_SNIPER) {
                ctl->flags = (ctl->flags & ~PL_SMOOTH_ZOOM) | (PL_SCOPE | PL_SCOPE_MASK);
                ctl->zoomGoal = 0x98F;
            } else if ((ctl->flags & PL_ZOOM_AIM) && g_Weapons[ctl->weapon].aimZoom != 0) {
                ctl->flags = (ctl->flags & ~PL_SCOPE) | PL_SMOOTH_ZOOM;
                ctl->zoomGoal = 0x1DB;
            }
        } else {
            ctl->flags &= ~PL_AIMING;
            ctl->flags &= ~PL_SCOPE;
            ctl->flags &= ~PL_SMOOTH_ZOOM;
        }
        ctl->ctlMode = Player_GetCtlMode(obj, ctl);
        {
            s16 animIdx = obj->chan[0].animIdx;

            /* Mientras saca, recarga o guarda el arma (y en las animaciones 8 al disparar, 0xD y 0x10) la mira no
               mueve el arma. */
            if (animIdx == PANIM_DRAW || (ctl->fireWait > 0 && animIdx == 8) || animIdx == PANIM_RELOAD ||
                animIdx == PANIM_HOLSTER || animIdx == 0xD || animIdx == 0x10) {
                ctl->flags |= PL_ANIM_NO_AIM;
            } else {
                ctl->flags &= ~PL_ANIM_NO_AIM;
            }
        }
        if (ctl->switching == 0 && ctl->throwTimer == 0 && CtlActionPressed(pad, CTL_HOLSTER) != 0) {
            Player_HolsterWeapon(obj, ctl);
        }
        /* Cambio de arma pedido (PVAR_NEXT_WEAPON); si la nueva, o la actual sin cambio, es una granada sin ninguna,
           pasa a la siguiente. */
        if (Obj_GetVar(PVAR_NEXT_WEAPON, obj) != 0) {
            s32 n = Player_NextSlot(obj);
            s8 w;
            u8 k;
            u8 *slotWeapons;

            Obj_SetVar(obj, PVAR_NEXT_WEAPON, 0);
            slotWeapons = g_SlotWeapons;
            w = n;
            slotWeapons += w;
            ctl->slot = n;
            k = *slotWeapons;
            if ((k == WPN_GRENADE || k == WPN_GERMAN_GRENADE) && ctl->clip[w] == 0 && ctl->ammo[w] == 0) {
                ctl->slot = Player_NextSlot(obj);
            }
            Player_SelectWeapon(obj);
        } else {
            s8 w = ctl->slot;
            u8 k = g_SlotWeapons[w];

            if ((k == WPN_GRENADE || k == WPN_GERMAN_GRENADE) && ctl->clip[w] == 0 && ctl->ammo[w] == 0) {
                ctl->slot = Player_NextSlot(obj);
                Player_SelectWeapon(obj);
            }
        }
        if (CtlActionPressed(pad, CTL_ACTION) != 0) {
            Obj_NotifyTriggers(obj);
            if (ctl->switching == 0 && !(g_Weapons[g_SlotWeapons[ctl->slot]].flags & WEAPON_NO_CLIP) &&
                Player_Reload(obj) == 0) {
                Obj_SetVar(obj, PVAR_EMPTY, 1);
            }
        }
        ctl->recoil += ctl->recoilAdd;
        if (ctl->recoil > 0xF0000) {
            ctl->recoil = 0xF0000;
        }
        if (ctl->recoil > 0) {
            ctl->recoil -= 0x7FFF;
        } else if (ctl->recoil < -0x2000) {
            ctl->recoil += 0x1FFF;
        } else {
            ctl->recoil = 0;
        }
        if (ctl->recoilAdd > 0x2000) {
            ctl->recoilAdd -= 0x2000;
        } else {
            ctl->recoilAdd = 0;
        }
        ctl->flags &= ~PL_FIRED;
        /* Disparo. Granadas: mantener el botón carga el lanzamiento (throwCharge, hasta 30) y soltarlo lo pide. Las
           demás: con autoFire positivo, mientras se mantiene; si no, una vez por pulsación. */
        if (ctl->weapon == WPN_GRENADE || ctl->weapon == WPN_GERMAN_GRENADE) {
            if (ctl->fireWait > 0) {
                ctl->fireWait--;
                ctl->fireHeld = 0;
            } else if (ctl->throwTimer == 0) {
                s32 held = CtlActionHeld(pad, CTL_FIRE);

                if (held != 0) {
                    if (ctl->fireHeld != 0) {
                        if (ctl->throwCharge < 0x1E) {
                            ctl->throwCharge++;
                        }
                    } else {
                        ctl->throwCharge = 0;
                    }
                }
                if (held == 0 && ctl->fireHeld != 0) {
                    obj->request |= REQ_FIRE;
                }
                ctl->fireHeld = held;
            }
        } else {
            if (ctl->fireWait > 0) {
                ctl->fireWait--;
            } else {
                s32 v;

                if (ctl->autoFire > 0) {
                    v = CtlActionHeld(pad, CTL_FIRE);
                } else {
                    v = CtlActionPressed(pad, CTL_FIRE);
                }
                if (v != 0) {
                    obj->request |= REQ_FIRE;
                }
            }
        }
        /* Salto. */
        if (!(ctl->flags & PL_AIMING) && obj->onGround != 0 && CtlActionPressed(pad, CTL_JUMP) != 0 &&
            !(ctl->flags & PL_CROUCHED)) {
            Obj_LeaveGround(obj);
            obj->vel.y = -0x1A0000;
            if (ctl->flags & PL_CHEAT_JUMP) {
                obj->vel.y = -0x68000;
            }
        }
        cam = g_pCameraObj->ctl;
        /* Agacharse (CTL_CROUCH alterna): al agacharse, baja el ojo (-80; -150 en la misión 5, nivel 4) y ajusta
           g_TspNearZ y g_LowViewOn: el tramo común de Player_Stand, cuya rama de pie el original conserva aunque es
           inalcanzable tras poner el bit; si ya lo estaba, se levanta salvo con OBJ2_CROUCHED. */
        if (CtlActionPressed(pad, CTL_CROUCH) != 0) {
            if (!(ctl->flags & PL_CROUCHED)) {
                ctl->flags |= PL_CROUCHED;
                if (ctl->flags & PL_CROUCHED) {
                    if (g_LevelParams.mission == 5 && g_LevelParams.level == 4) {
                        ctl->eyeHeightGoal = -0x96;
                    } else {
                        ctl->eyeHeightGoal = -0x50;
                        if (g_TspNearZ < 0x12C) {
                            g_TspNearZ = 0x12C;
                        }
                        if (g_LowViewOn == 0) {
                            if (g_TspSubdiv < 2) {
                                g_TspSubdiv = 2;
                            }
                            g_LowViewOn = 1;
                        }
                    }
                } else {
                    if (g_TspNearZ > 0xFA) {
                        g_TspNearZ = 0xFA;
                    }
                    if (g_LowViewOn != 0) {
                        if (g_TspSubdiv > 1) {
                            g_TspSubdiv = 1;
                        }
                        g_LowViewOn = 0;
                    }
                    ctl->eyeHeightGoal = -0xF0;
                }
            } else if (!(obj->flags2 & OBJ2_CROUCHED)) {
                Player_Stand(obj, pad);
            }
        }
        /* Acerca la altura de los ojos a su objetivo en pasos de 0x14; a 0x12 o menos llega de golpe, salvo agachado y
           moviéndose o girando, que la aleja al doble de distancia por el mismo lado (y el paso de 0x14 la vuelve a
           acercar): un vaivén que solo acaba si cae justo en el objetivo. */
        if (cam->eyeHeight != ctl->eyeHeightGoal) {
            s32 d;

            if (cam->eyeHeight > ctl->eyeHeightGoal + 0x12) {
                d = -0x14;
            } else if (cam->eyeHeight < ctl->eyeHeightGoal - 0x12) {
                d = 0x14;
            } else if ((ctl->flags & PL_CROUCHED) && (obj->speed != 0 || obj->vel.x != 0 || obj->spin.y != 0)) {
                d = cam->eyeHeight - ctl->eyeHeightGoal;
            } else {
                d = ctl->eyeHeightGoal - cam->eyeHeight;
            }
            cam->eyeHeight += d;
            cam->eyeGoal.y = cam->eyeOff.y = cam->eyeHeight << 16;
            cam->lookHeight += d;
            cam->lookGoal.y += d << 16;
            cam->lookOff.y += d << 16;
            if (cam->eyeHeight == ctl->eyeHeightGoal && (ctl->flags & PL_CROUCHED)) {
                Player_Crouch(obj, pad);
            }
        } else if ((ctl->flags & PL_CROUCHED) && Handle_IsStale(&obj->hParent) != 0) {
            obj->height = 0x500000;
            obj->boundLocal.vy = 0;
        }
        if (ctl->ladderTop != 0 && (ctl->flags & PL_CROUCHED)) {
            Player_Stand(obj, pad);
        }
        Player_Control(obj, pad);
        if (ctl->ladderTop == 0) {
            obj->flags |= OBJ_GRAVITY;
        }
        if ((ctl->flags & PL_AIMING) || (obj->speed == 0 && obj->vel.x == 0)) {
            Obj_SetVar(obj, PVAR_MOVING, 0);
            obj->request |= REQ_IDLE;
        } else {
            Obj_SetVar(obj, PVAR_MOVING, 1);
            obj->request |= REQ_MOVING;
        }
        {
            s8 w = ctl->slot;

            if (!(g_Weapons[g_SlotWeapons[w]].flags & WEAPON_NO_CLIP) && ctl->clip[w] == 0 && ctl->fireWait <= 0 &&
                ctl->ammo[w] != 0) {
                Player_Reload(obj, w);
            }
        }
        if (ctl->spentTimer != 0) {
            if (--ctl->spentTimer == 0) {
                Obj_SetPartKinds(obj, 0xFFFF, -1, -1, -1);
            } else {
                Obj_SetPartKinds(obj, 0xFFFF, PART_SPENT, 0, 0);
            }
        } else if ((obj->chan[0].anim->classes & 8) && obj->render->sel[0].frame == 0) {
            ctl->spentTimer = 4;
            Obj_SetPartKinds(obj, 0xFFFF, PART_SPENT, 0, 0);
        }
        if (ctl->knockFrames != 0) {
            if (ctl->flags & PL_CROUCHED) {
                ctl->knockFrames = 0;
            } else {
                obj->move.x -= obj->vel.x >> 2;
                obj->move.y -= obj->vel.y >> 2;
                obj->move.z -= obj->vel.z >> 2;
                obj->move.x += ctl->knock.x;
                obj->move.y += ctl->knock.y;
                obj->move.z += ctl->knock.z;
                if (!(ctl->knockFrames & 1)) {
                    obj->knock.x >>= 1;
                    obj->knock.y >>= 1;
                    obj->knock.z >>= 1;
                }
                ctl->knockFrames--;
            }
        }
        if (ctl->flags & (PL_SCOPE | PL_SMOOTH_ZOOM)) {
            if (ctl->zoom < ctl->zoomGoal) {
                if (ctl->zoomStep < 0x40) {
                    ctl->zoomStep += 2;
                }
                ctl->zoom += ctl->zoomStep;
                g_TspNearZ += ctl->zoomStep;
            }
        } else {
            ctl->zoom = 0x190;
            if (((PlayerCtl *) obj->ctl)->flags & PL_CROUCHED) {
                g_TspNearZ = 0x12C;
            } else {
                g_TspNearZ = 0xFA;
            }
            ctl->flags &= ~PL_SCOPE_MASK;
        }
        if (ctl->zoom == 0x190) {
            ctl->zoomStep = 1;
        }
    }
    Obj_CheckAnimTriggers(obj);
    if (obj->side < 0) {
        obj->side = 1;
        obj->sidePrev = 1;
        obj->rot.y += 0x08000000;
    }
    Obj_UpdateAnim(obj);
    ctl->flagsPrev = ctl->flags;
    if (ctl->ladderTop != 0) {
        ctl->ladderTopPrev = ctl->ladderTop;
        ctl->ladderTop = 0;
    } else if (ctl->ladderTopPrev != 0) {
        obj->vel.y = 0;
        ctl->ladderTopPrev = 0;
    }
    ctl->wasOnGround = obj->onGround;
    ctl->flags &= ~(PL_HOLSTERING | PL_HURT | PL_HURT_HARD);
}

/* Acción del arma actual del jugador según su tipo (`ctl->weapon`, índice en g_Weapons). */
void Player_UseWeapon(Obj *obj) {
    PlayerCtl *ctl = obj->ctl;

    if (!(obj->state & ST_DIED)) {
        if (ctl->weapon == WPN_GRENADE || ctl->weapon == WPN_GERMAN_GRENADE) {
            Player_ThrowGrenade(obj, g_Weapons[ctl->weapon].rearJoint, g_Weapons[ctl->weapon].tipJoint,
                          Obj_GetVar(PVAR_FIRE, obj) & 0xFF, ctl->throwCharge);
        } else if (ctl->weapon == WPN_SALUTE) {
            if (Obj_GetVar(PVAR_FIRE, obj) != 0) {
                ctl->autoFire = ctl->fireDelay;
                ctl->fireWait = abs(ctl->fireDelay);
            }
        } else if (!(g_Weapons[g_SlotWeapons[ctl->slot]].flags & WEAPON_NO_CLIP)) {
            Player_Fire(obj, g_Weapons[ctl->weapon].rearJoint, g_Weapons[ctl->weapon].tipJoint,
                          Obj_GetVar(PVAR_FIRE, obj) & 0xFF);
        }
    }
    Obj_SetVar(obj, PVAR_FIRE, 0);
}

/* onCollide del jugador: al aterrizar (COLL_FLOOR) se para del todo, marcando ST_BUMPED si la variable 3 tiene el
   bit 2. Obj_Move no da los otros bits que mira (4, 0x10, 0x20): la rama de 4 no se usa. */
s32 Player_OnCollide(Obj *obj, s32 hit) {
    if (hit & 0x35) {
        if (hit & 1) {
            if (Obj_GetVar(3, obj) & 2) {
                obj->state |= ST_BUMPED;
            }
            setVec3(&obj->vel, 0, 0, 0);
        } else if (hit & 4) {
            obj->vel.y = 0;
        }
    }
    return 0;
}

/* Dibuja la máscara de la mira telescópica (`scopeDef`) con triángulos de color por vértice. */
void Player_DrawScope(Obj *obj) {
    MATRIX m;
    POLY_G3 *prim;
    u32 w;
    ObjDef *mdl = ((PlayerCtl *) obj->ctl)->scopeDef;
    DrawCtx *ctx = (DrawCtx *) mdl->trisColored; /* primero, la lista de triángulos; al final, &g_DrawCtx */
    u32 *pw = (u32 *) ctx;
    SVECTOR *vtx = mdl->verts;
    u32 *col = mdl->colors;
    s32 n = *(pw++);
    u32 *ot = g_DrawCtx.ot;
#ifdef PORT
    s32 minX = 0x7FFF;
    s32 maxX = -0x8000;
    u32 minC = 0;
    u32 maxC = 0;
#endif

    if (g_DrawCtx.bufIdx != 0) {
        prim = (POLY_G3 *) (g_SectorBuf + 0x400);
    } else {
        prim = (POLY_G3 *) g_SectorBuf;
    }
    /* Matriz fija: escala 1 en X, 0x780/0x1000 en Y y la máscara a 0xC9 de la cámara, con distancia de proyección
       400. Las primitivas van en g_SectorBuf, una mitad por búfer. */
    MTX_W(&m, 0) = 0x1000;
    MTX_W(&m, 1) = 0;
    MTX_W(&m, 2) = 0x780;
    MTX_W(&m, 3) = 0;
    MTX_W(&m, 4) = 0x1000;
    m.t[0] = 0;
    m.t[1] = 0;
    m.t[2] = 0xC9;
    gte_SetRotMatrix(&m);
    gte_SetTransMatrix(&m);
    gte_SetGeomScreen(400);
    w = *pw;
    gte_ldv3(&vtx[w & 0x3FF], &vtx[(w >> 10) & 0x3FF], &vtx[(w >> 20) & 0x3FF]);
    /* Un triángulo por palabra (tres índices de 10 bits); el siguiente se carga en la GTE mientras se escribe el
       actual, que va a la segunda entrada de la tabla de orden (casi delante de todo). */
    while (n > 0) {
        u32 c0;
        u32 c1;
        u32 c2;

        gte_rtpt();
        {
            u32 *q = pw;
            pw++;
            n--;
            w = *q;
        }
        c0 = col[w & 0x3FF];
        c1 = col[(w >> 10) & 0x3FF];
        c2 = col[(w >> 20) & 0x3FF];
        gte_stsxy3(&prim->x0, &prim->x1, &prim->x2);
#ifdef PORT
        {
            s32 xs[3];
            u32 cs[3];
            s32 k;

            xs[0] = prim->x0, xs[1] = prim->x1, xs[2] = prim->x2;
            cs[0] = c0, cs[1] = c1, cs[2] = c2;
            for (k = 0; k < 3; k++) {
                if (xs[k] < minX) {
                    minX = xs[k], minC = cs[k];
                }
                if (xs[k] > maxX) {
                    maxX = xs[k], maxC = cs[k];
                }
            }
        }
#endif
        ((P_TAG *) prim)->len = 6;
        PRIM_RGB(prim, 0) = c0;
        PRIM_RGB(prim, 1) = c1;
        PRIM_RGB(prim, 2) = c2;
        prim->code = 0x30;
        ((P_TAG *) prim)->addr = ((P_TAG *) (ot + 1))->addr, ((P_TAG *) (ot + 1))->addr = (u32) prim;
        prim++;
        if (n > 0) {
            w = *pw;
            gte_ldv3(&vtx[w & 0x3FF], &vtx[(w >> 10) & 0x3FF], &vtx[(w >> 20) & 0x3FF]);
        }
    }

#ifdef PORT
    /* Panorámico (port/crates/moh/src/gfx.rs): el GTE estrecha la X a 3/4 y la máscara solo tapaba el centro de la
       pantalla; a los lados se veía la escena. Los lados, del color de su borde. */
    if (port_widescreen() && minX < maxX) {
        static POLY_F4 sides[2][2];
        POLY_F4 *sp = sides[g_DrawCtx.bufIdx != 0];
        s32 i;

        for (i = 0; i < 2; i++) {
            s32 x0 = i == 0 ? -64 : maxX - 1;
            s32 x1 = i == 0 ? minX + 1 : 576;
            u32 c = i == 0 ? minC : maxC;

            setPolyF4(&sp[i]);
            setRGB0(&sp[i], c & 0xFF, (c >> 8) & 0xFF, (c >> 16) & 0xFF);
            setXY4(&sp[i], x0, -16, x1, -16, x0, 256, x1, 256);
            addPrim(ot + 1, &sp[i]);
        }
    }
#endif
    ctx = &g_DrawCtx;
    /* Deja la proyección del juego. */
    gte_SetGeomScreen(ctx->projDist);
}

extern char s_UsingAnalog2ForPlayer1[], s_UsingAnalog3ForPlayer1[], s_UsingAnalog4ForPlayer1[],
    s_UsingAnalog5ForPlayer1[], s_UsingAnalog1ForPlayer1[];
extern char s_YAxisInverted[], s_YAxisNormal[];
extern char s_UsingAnalog2ForPlayer2[], s_UsingAnalog3ForPlayer2[], s_UsingAnalog4ForPlayer2[],
    s_UsingAnalog5ForPlayer2[], s_UsingAnalog1ForPlayer2[];

/* Imprime la configuración de control de los dos jugadores ("Using ANALOGn for Player 1",
 * "Y Axis inverted/normal"). */
void PrintControlConfig(void) {
    s32 a = g_GameOpts.p1Config;
    s32 b = g_GameOpts.p2Config;

    switch (a) {
    case 1:
        printf(s_UsingAnalog2ForPlayer1);
        break;
    case 2:
        printf(s_UsingAnalog3ForPlayer1);
        break;
    case 3:
        printf(s_UsingAnalog4ForPlayer1);
        break;
    case 4:
        printf(s_UsingAnalog5ForPlayer1);
        break;
    default:
        printf(s_UsingAnalog1ForPlayer1);
        break;
    }
    a = g_GameOpts.p1InvertY;
    if (a != 0) {
        printf(s_YAxisInverted);
    } else {
        printf(s_YAxisNormal);
    }
    switch (b) {
    case 1:
        printf(s_UsingAnalog2ForPlayer2);
        break;
    case 2:
        printf(s_UsingAnalog3ForPlayer2);
        break;
    case 3:
        printf(s_UsingAnalog4ForPlayer2);
        break;
    case 4:
        printf(s_UsingAnalog5ForPlayer2);
        break;
    default:
        printf(s_UsingAnalog1ForPlayer2);
        break;
    }
    b = g_GameOpts.p2InvertY;
    if (b != 0) {
        printf(s_YAxisInverted);
    } else {
        printf(s_YAxisNormal);
    }
}

/* onDraw del jugador: el arma en primera persona y su fogonazo (con el zum normal, sin arma fija ni fundido de la
   muerte; semitransparente, alfa hasta 0x40, con OBJ2_SEMITRANS) y encima la máscara de la mira telescópica o el punto de mira. */
void Player_Draw(Obj *obj, DrawCtx *ctx) {
    PlayerCtl *ctl = obj->ctl;

    if (ctl->zoom == 400 && !(ctl->flags & (PL_MOUNTED | PL_DEATH_FADE_OUT))) {
        RenderObj *mdl = obj->render;

        if (obj->flags2 & OBJ2_SEMITRANS) {
            if (mdl->alpha > 0x40) {
                mdl->alpha -= 2;
            }
        } else if (mdl->alpha < 0x80) {
            mdl->alpha += 2;
        } else {
            mdl->alpha = 0x80;
        }
        Flash_Draw(&ctl->flash, ctx);
        Obj_DefaultDraw(obj, ctx);
    }
    if (ctl->flags & PL_SCOPE_MASK) {
        Player_DrawScope(obj);
        return;
    }
    Player_DrawCrosshair(obj, g_Weapons[ctl->weapon].rearJoint, g_Weapons[ctl->weapon].tipJoint);
}

/* onDelete del jugador. */
void Player_OnDelete(Obj *obj) {
    ObjectDeleteHandler(obj);
}

INCLUDE_RODATA("asm/level/nonmatchings/player", s_PistolRounds);
INCLUDE_RODATA("asm/level/nonmatchings/player", s_SwitchedToDigitalMode);
INCLUDE_RODATA("asm/level/nonmatchings/player", s_SwitchedToAnalogMode);
INCLUDE_RODATA("asm/level/nonmatchings/player", s_PlayerHasFallenTooFarSuicide);
INCLUDE_RODATA("asm/level/nonmatchings/player", s_UsingAnalog2ForPlayer1);
INCLUDE_RODATA("asm/level/nonmatchings/player", s_UsingAnalog3ForPlayer1);
INCLUDE_RODATA("asm/level/nonmatchings/player", s_UsingAnalog4ForPlayer1);
INCLUDE_RODATA("asm/level/nonmatchings/player", s_UsingAnalog5ForPlayer1);
INCLUDE_RODATA("asm/level/nonmatchings/player", s_UsingAnalog1ForPlayer1);
INCLUDE_RODATA("asm/level/nonmatchings/player", s_YAxisInverted);
INCLUDE_RODATA("asm/level/nonmatchings/player", s_YAxisNormal);
INCLUDE_RODATA("asm/level/nonmatchings/player", s_UsingAnalog2ForPlayer2);
INCLUDE_RODATA("asm/level/nonmatchings/player", s_UsingAnalog3ForPlayer2);
INCLUDE_RODATA("asm/level/nonmatchings/player", s_UsingAnalog4ForPlayer2);
INCLUDE_RODATA("asm/level/nonmatchings/player", s_UsingAnalog5ForPlayer2);
INCLUDE_RODATA("asm/level/nonmatchings/player", s_UsingAnalog1ForPlayer2);

/* Modo de control que toca según el estado del jugador y las opciones. */
u32 Player_GetCtlMode(Obj *obj, PlayerCtl *ctl) {
    if (ctl->flags & PL_AIMING) {
        switch (ctl->weapon) {
        case WPN_PISTOL:
        case WPN_SHOTGUN:
        case WPN_COLT45:
        case WPN_SILENCER:
        case WPN_GARAND:
            return CMODE_AIM_SINGLE;
        case WPN_SMG:
        case WPN_THOMPSON:
        case WPN_BAR:
            return CMODE_AIM_AUTO;
        case WPN_SNIPER:
            return CMODE_AIM_SNIPER;
        case WPN_BAZOOKA:
            return CMODE_AIM_ROCKET;
        case WPN_GRENADE:
        case WPN_SALUTE:
        case WPN_GERMAN_GRENADE:
            return CMODE_AIM_THROW;
        }
    } else {
        switch (ctl->weapon) {
        case WPN_PISTOL:
        case WPN_SHOTGUN:
        case WPN_SNIPER:
        case WPN_COLT45:
        case WPN_SILENCER:
        case WPN_GARAND:
            return CMODE_SINGLE;
        case WPN_SMG:
        case WPN_THOMPSON:
        case WPN_BAR:
            return CMODE_AUTO;
        case WPN_BAZOOKA:
        case WPN_GRENADE:
        case WPN_SALUTE:
        case WPN_GERMAN_GRENADE:
            return CMODE_HEAVY;
        }
    }
    return CMODE_SINGLE;
}

/* Altura del punto al que mira la cámara según el cabeceo del jugador. Sin la vista baja de agachado (g_LowViewOn),
 * mirando más abajo de -300 sube la subdivisión de los triángulos cercanos (g_TspSubdiv) a 2 y, si no, la baja a 1. */
void Player_AimCamera(Obj *obj, PlayerCtl *ctl, CameraCtl *cam) {
    s32 a = cam->lookGoal.x >> 16;
    s32 b = cam->lookGoal.z >> 16;
    s32 ang = ctl->pitch >> 16;
    s32 m;
    s32 d;

    if (a < 0) {
        a = -a;
    }
    if (b < 0) {
        b = -b;
    }
    m = b;
    if (a < m) {
        m = a;
    }
    /* La distancia en planta (aproximada) por la tangente del cabeceo da la altura a la que mira la cámara. */
    d = a + b - (m >> 1);
    cam->lookGoal.y = (-(d * rsin(ang)) / rcos(ang) + cam->lookHeight) << 16;
    /* Mirando muy abajo, más subdivisión del suelo (los triángulos cercanos se ven grandes). */
    if (g_LowViewOn == 0) {
        if ((obj->rot.x >> 16) < -300) {
            if (g_TspSubdiv < 2) {
                g_TspSubdiv = 2;
            }
        } else if (g_TspSubdiv >= 2) {
            g_TspSubdiv = 1;
        }
    }
}

/* Cabeceo del jugador a 0 (con el desvío de la mira y su desfase) y la cámara a esa altura. */
static __inline__ void inl_ResetPlayer(Obj *obj, PlayerCtl *ctl, CameraCtl *cam) {
    obj->rot.x = 0;
    ctl->pitch = 0;
    ctl->aimPitch = 0;
    ctl->pitchOff = 0;
    Player_AimCamera(obj, ctl, cam);
}

/* Vuelve el jugador a su estado inicial: banderas (conserva las de opciones y trucos), primera ranura, espera del arma 0, de
   pie (con `usePad`, también los ejes del mando y la altura del ojo), retroceso y radios de colisión, y cabeceo a 0 con la cámara a su altura. */
void Player_Reset(Obj *obj, s32 usePad) {
    PlayerCtl *ctl = obj->ctl;
    s32 f;

    obj->flags = OBJ_PLAYER | OBJ_COLLIDES | OBJ_GRAVITY;
    obj->flags2 = 0x20000;
    if (ctl->pad == 0) {
        obj->flags2 = OBJ2_PLAYER1 | OBJ2_DISARMS;
    } else {
        obj->flags2 = OBJ2_PLAYER2 | OBJ2_DISARMS;
    }
    ctl->wasOnGround = 1;
    ctl->slot = 0;
    f = ctl->flags & (PL_SLOW_AIM | PL_ZOOM_AIM | PL_CHEAT_JUMP | PL_CHEAT_DAMAGE);
    ctl->flags = f;
    ctl->flagsPrev = f;
    ctl->fireDelay = g_Weapons[0].fireDelay;
    if (usePad) {
        Player_Stand(obj, ctl->pad);
    } else {
        Player_Stand(obj, -1);
    }
    ctl->lastHitBy = -1;
    ctl->switching = 0;
    ctl->unused12C = 0;
    ctl->recoilAdd = 0;
    ctl->recoil = 0;
    ctl->dismountStamp = 0;
    obj->boundLocal.vy = -100;
    obj->boundRadius = 200;
    obj->radius = 100;
    obj->wallRadius = 0x80;
    if (g_pCameraObj != NULL) {
        inl_ResetPlayer(obj, ctl, g_pCameraObj->ctl);
    }
}

/* Pone los manejadores del objeto del jugador. */
void Player_SetHandlers(Obj *obj) {
    obj->onUpdate = Player_Update;
    obj->onDraw = Player_Draw;
    obj->onDamage = Player_OnDamage;
    obj->onCollide = Player_OnCollide;
    obj->onTouch = Player_OnTouch;
    obj->onDelete = Player_OnDelete;
}

/* Crea el objeto del jugador. */
Obj *Player_Create(void) {
    s32 k = g_SlotWeapons[0];
    Obj *obj = Obj_Create(CREATE_RENDER | CREATE_PARTS, sizeof(PlayerCtl), g_Weapons[k].defId, RENDER_SHARED, 0, 0x14,
                          0, 0);

    if (obj != NULL) {
        obj->type = TYPE_PLAYER;
        obj->flags = OBJ_PLAYER;
        obj->collideMask = OBJ_ENEMY | OBJ_DOG | OBJ_PICKUP | OBJ_PROP | OBJ_EXPLOSION | OBJ_SCENE | OBJ_GRENADE | OBJ_TARGET;
        obj->instance = 0;
        obj->maxSpeed = 0x240000;
        Player_SetHandlers(obj);
    }
    return obj;
}

/* Vidas del nivel, ZOOM AIM por defecto y opciones del mando `opt` (PlayerApplyOptions). El orden de las asignaciones fija dónde deja gcc el `move a1` de la llamada. */
static __inline__ void inl_SetupPlayer(Obj *obj, PlayerCtl *ctl, s32 opt) {
    ctl->lives = g_LevelParams.lives;
    ctl->padType = -1;
    ctl->flags = PL_ZOOM_AIM;
    ctl->crossRangeX = 0xD0;
    ctl->crossRangeY = 0x56;
    PlayerApplyOptions(obj, ctl, opt);
}

/* Inicializa el jugador: vidas, mira, armas y opciones del mando. */
void Player_Init(Obj *obj) {
    PlayerCtl *ctl = obj->ctl;
    s32 h;
    u32 mode;

    ctl->pad = 0;
    /* Vida 128, de pie y con 240 de alto; inl_SetupPlayer pone vidas, mira y opciones del mando. */
    obj->maxHealth = 0x800000;
    obj->health = 0x800000;
    ctl->unused118 = -1;
    Player_Reset(obj, 0);
    obj->height = 0xF00000;
    ctl->standHeight = 0xF00000;
    inl_SetupPlayer(obj, ctl, ctl->pad);
    ctl->throwCharge = 0;
    ctl->throwTimer = 0;
    ctl->unused12C = 0;
    ctl->recoil = 0;
    ctl->recoilAdd = 0;
    ctl->fireHeld = 0;
    ctl->optionsWait = 0;
    ctl->unused138 = 0;
    Obj_SetVar(obj, 0xE, 0);
    Obj_SetVar(obj, PVAR_MOVING, 0);
    setVec3(&obj->modelRot, 0, 0, 0);
    obj->onGround = 1;
    ctl->restarts = 0;
    Weapons_SetAmmoText();
    Player_PlaceAtStart(obj);
    /* Desfase entre la orientación del objeto y la de la mirada, para que la cámara no salte. */
    if (ctl->ctlMode < CMODE_AIM_SNIPER) {
        ctl->pitchOff = (obj->rot.x + obj->spin.x) - (ctl->pitch - ctl->aimPitch * 4);
        ctl->yawOff = (obj->rot.y + obj->spin.y) - (ctl->yaw + ctl->aimYaw * 8);
    } else {
        ctl->pitchOff = (obj->rot.x + obj->spin.x) - ctl->pitch;
        ctl->yawOff = (obj->rot.y + obj->spin.y) - ctl->yaw;
    }
    Obj_UpdateMatrix(obj);
    /* Modelo de la mira telescópica, zum y posición inicial del punto de mira según el modo de control (el 5 lo pone
       más a la derecha y más alto). */
    h = ObjDef_Find(0x3C8662);
    if (h <= 0) {
        ctl->scopeDef = 0;
    } else {
        ctl->scopeDef = ObjDef_Get(h);
    }
    ctl->savedOnDraw = obj->onDraw;
    ctl->zoom = 400;
    ctl->zoomStep = 1;
    ctl->ctlMode = Player_GetCtlMode(obj, ctl);
    mode = ctl->ctlMode;
    if (mode == CMODE_AIM_ROCKET) {
        ctl->crossX = 0x10E;
        ctl->crossY = 0x73;
    } else {
        ctl->crossX = 0x100;
        ctl->crossY = 0x83;
    }
    ctl->crossDX = 0;
    ctl->crossDY = 0;
    ctl->ctlModePrev = mode;
    ctl->unused1D0 = 0;
    ctl->unused1D2 = 0;
}

/* onTouch del jugador: lo separa del objeto con el que choca. */
s32 Player_OnTouch(Obj *obj, Obj *other) {
    SVECTOR tmp;
    s32 r = 0;

    /* Contra un soldado o perro opaco, se aparta hacia fuera lo que se meten (65 como mucho) y se para; contra lo
       demás, el choque general. */
    if ((other->type == TYPE_SOLDIER || other->type == TYPE_DOG) &&
        (other->render->alpha) == 0x80) {
        SVECTOR d;
        s32 pen;

        setVector(&d, (other->pos.x >> 16) - (obj->pos.x >> 16), 0, (other->pos.z >> 16) - (obj->pos.z >> 16));
        pen = other->radius + obj->radius - inl_Dist(&d);
        if (pen > 0) {
            VectorNormalSS(&d, &d);
            if (pen > 0x41) {
                pen = 0x41;
            }
            obj->move.x += ((-d.vx * pen) >> 12) << 16;
            obj->move.z += ((-d.vz * pen) >> 12) << 16;
            r = 1;
            obj->speed = 0;
            obj->vel.x = 0;
            obj->vel.z = 0;
        }
    } else if (Obj_Collide(obj, other, &tmp, 0) != 0) {
        Obj_UpdateMatrix(obj);
        r = 1;
    }
    return r;
}

/* onDamage del jugador: con una ametralladora fija (TYPE_FIXED_GUN) se sube a ella si pulsa la acción desde detrás de ella; si
   no, salvo sus propios proyectiles, aplica el daño y, si pierde salud, recibe un empujón, sacude su cámara, suena y
   vibra el mando. */
s32 Player_OnDamage(Obj *self, s32 hit, Obj *src, s32 part) {
    PlayerCtl *ctl;
    SVECTOR a;
    s32 ret;
    s32 i;
    s32 health;
    u8 pad;

    ctl = self->ctl;
    ret = 1;
    switch (src->type) {
    /* Ametralladora fija: con la acción, desde detrás de ella y sin otra cosa en marcha, el jugador se pone a ella. */
    case TYPE_FIXED_GUN:
        pad = ctl->pad;
        if (!(ctl->flags & (PL_AIMING | PL_MOUNTED)) && ctl->switching == 0 && ctl->throwTimer == 0
            && ctl->dismountStamp != self->updateStamp && CtlActionPressed(pad, CTL_ACTION) != 0) {
            SVECTOR b;

            setVector(&a, src->pos.x >> 16, src->pos.y >> 16, src->pos.z >> 16);
            setVector(&b, self->pos.x >> 16, self->pos.y >> 16, self->pos.z >> 16);
            if (Obj_FacesAlong(src, &b, &a) != 0) {
                Obj_NotifyTriggers(self);
                ctl->flags |= PL_MOUNTED;
                self->onUpdate = Player_UpdateMounted;
                Handle_Set(&ctl->hMount, src);
                ctl->mountSavedPos = self->pos;
                /* El original deja `nop` en el hueco del `j` que sigue a la copia (research S31). */
            }
        }
        break;
    /* Perro o soldado: el golpe lo da su pieza de cuerpo a cuerpo que esté tocando. */
    case TYPE_DOG:
    case TYPE_SOLDIER:
        for (i = 0; i < src->numParts; i++) {
            ObjPart *piece = &src->parts[i];

            if (piece->kind == PART_HIT5 && piece->touched != 0) {
                part = i;
                break;
            }
        }
    default:
        /* Sus propios proyectiles no le hacen nada. */
        if (IS_PROJECTILE(src)
            && Handle_IsObject(&((ProjectileCtl *) src->ctl)->hShooter, &self) != 0) {
            ret = 0;
            break;
        }
        health = self->health;
        /* Explosión: a menos de 300 y con fuego vivo, daño de 1000 (muerte); un `hit` 0 cuenta como 1. Con el
           truco de invencible, nada. */
        if (src->type == TYPE_EXPLOSION) {
            SprGroup *grp = &((ExplosionCtl *) src->ctl)->fire;
            s32 dist = Obj_DistXZ(self, src);
            s32 save = src->parts[part].damage;

            if (dist < 300 && grp->live > 0) {
                src->parts[part].damage = 0x3E80000;
            }
            if (hit == 0) {
                hit = 1;
            }
            if (!(g_GameOpts.cheatsOn & CHEAT_INVINCIBLE)) {
                Obj_DefaultOnDamage(self, hit, src, part);
            }
            src->parts[part].damage = save;
        } else if (!(g_GameOpts.cheatsOn & CHEAT_INVINCIBLE)) {
            Obj_DefaultOnDamage(self, hit, src, part);
        }
        /* Si ha perdido salud: empujón en la dirección del golpe, temblor de cámara y del mando, un quejido de vez
           en cuando y el sonido del golpe (el del soldado desarma su pieza). */
        if (health != self->health) {
            self->boundRadius = 0xC8;
            ctl->lastHitBy = src->type;
            setVector(&a, src->m.m[0][2], src->m.m[1][2], src->m.m[2][2]);
            ctl->knock.x = ((a.vx << 16) >> 11) * 3;
            ctl->knock.y = ((a.vy << 16) >> 11) * 3;
            ctl->knock.z = ((a.vz << 16) >> 11) * 3;
            ctl->knockFrames = 8;
            Camera_Shake(inl_ObjFromHandle(ctl->hCamera), 0x14, 0xA);
            if ((rand() * 100) >> 15 < 30) {
                if ((rand() * 100) >> 15 >= 51) {
                    Sound_Play(0, SND0_PAIN_A, self, 0x20000, 0, 0x8000, 0x1000, 0, 0, 0, 0);
                } else {
                    Sound_Play(0, SND0_PAIN_B, self, 0x20000, 0, 0x8000, 0x1000, 0, 0, 0, 0);
                }
            }
            if (src->type == TYPE_SOLDIER) {
                src->parts[part].kind = PART_NORMAL;
                Sound_Play(0, SND0_MELEE, self, 0x20000, 0, 0x10000, 0x3333, 0, 0, 0, 0);
            } else {
                if ((rand() * 100) >> 15 < 50) {
                    Sound_Play(0, SND0_HIT_A, self, 0x20000, 0, 0x10000, 0x7FFF, 0, 0, 0, 0);
                } else {
                    Sound_Play(0, SND0_HIT_B, self, 0x20000, 0, 0x10000, 0x7FFF, 0, 0, 0, 0);
                }
            }
            PadSetVibration(ctl->pad, 1, 0xFF, 2, 0);
        }
        return ret;
    }
    ctl->lastHitBy = src->type;
    self->parts[1].kind = PART_OFF;
    return ret;
}

#define CROSS_LINE(ot, l, ax, ay, bx, by)                                                              \
    SetLineF2(l);                                                                                  \
    (l)->r0 = 0x80;                                                                                \
    (l)->g0 = 0x20;                                                                                \
    (l)->b0 = 0x20;                                                                                \
    (l)->x0 = ax;                                                                                \
    (l)->y0 = ay;                                                                                \
    (l)->x1 = bx;                                                                                \
    (l)->y1 = by;                                                                                \
    addPrim(ot, l);

/* Cruz de la mira proyectada sobre el punto del mundo al que apunta (`aim`); guarda su desplazamiento en `crossDX/DY`. */
void Player_DrawAimCross(Obj *obj, s32 a, s32 b) {
    SVECTOR v;
    s16 sxy[2];
    s32 lim;
    PlayerCtl *ctl;
    u32 *ot = g_DrawCtx.ot;
    LINE_F2 *prim = Prim_Begin(g_DrawCtx.bufIdx, &lim);

    lim -= 0x10;
    if (lim < (u32) (prim + 4)) {
        return;
    }
    ctl = obj->ctl;
    inl_PushMatrix();
    gte_SetRotMatrix(&g_DrawCtx.cam.m);
    gte_SetTransMatrix(&g_DrawCtx.cam.m);
    setVector(&v, ctl->aim.x >> 16, ctl->aim.y >> 16, ctl->aim.z >> 16);
    gte_ldv0(&v);
    gte_rtps();
    gte_stsxy(sxy);
    ctl->crossDX = sxy[0] - ctl->crossX;
    ctl->crossDY = sxy[1] - ctl->crossY;
    inl_PopMatrix();
    CROSS_LINE(ot, prim, sxy[0], sxy[1] - 0xC, sxy[0], sxy[1] - 5);
    prim++;
    CROSS_LINE(ot, prim, sxy[0], sxy[1] + 0xC, sxy[0], sxy[1] + 5);
    prim++;
    CROSS_LINE(ot, prim, sxy[0] - 0x12, sxy[1], sxy[0] - 8, sxy[1]);
    prim++;
    CROSS_LINE(ot, prim, sxy[0] + 0x12, sxy[1], sxy[0] + 8, sxy[1]);
    prim++;
    Prim_End(prim);
}

/* Dibuja la mira mientras se apunta: cuatro trazos en (`crossX`, `crossY`), o la del lanzacohetes con
   CMODE_AIM_ROCKET. Sin mira con CMODE_AIM_THROW. `a` y `b` (rearJoint/tipJoint) solo pasan a Player_DrawAimCross,
   que no los usa. */
void Player_DrawCrosshair(Obj *obj, s32 a, s32 b) {
    s32 lim;
    PlayerCtl *ctl;
    s16 x;
    s16 y;
    u32 *ot = g_DrawCtx.ot;
    LINE_F2 *l = Prim_Begin(g_DrawCtx.bufIdx, &lim);

    lim -= 0x10;
    if (lim < (u32) (l + 4)) {
        return;
    }
    ctl = obj->ctl;
    if (ctl->ctlMode == CMODE_AIM_THROW || !(ctl->flags & PL_AIMING)) {
        return;
    }
    /* Con CMODE_AIM_SINGLE la mira se mueve con el arma (crossDX/crossDY) y, sin animación que la suelte, la dibuja
       Player_DrawAimCross; el resto la tiene fija. */
    if (ctl->ctlMode == CMODE_AIM_SINGLE) {
        if (!(ctl->flags & (PL_ANIM_NO_AIM | 0x1000000))) {
            Player_DrawAimCross(obj, a, b);
            return;
        }
        x = ctl->crossX + ctl->crossDX;
        y = ctl->crossY + ctl->crossDY;
    } else {
        x = ctl->crossX;
        y = ctl->crossY;
    }
    /* Lanzacohetes: una línea vertical, una horizontal encima y dos diagonales a los lados; si no, cuatro trazos
       alrededor del centro. */
    if (ctl->ctlMode == CMODE_AIM_ROCKET) {
        LINE_F2 *q;

        CROSS_LINE(ot + 1, l, x, y - 8, x, y + 6);
        q = &l[1];
        CROSS_LINE(ot + 1, q, x - 0x18, y - 0x12, x + 0x18, y - 0x12);
        q = &l[2];
        CROSS_LINE(ot + 1, q, x - 0x20, y - 0xC, x - 8, y + 0x10);
        q = &l[3];
        CROSS_LINE(ot + 1, q, x + 0x20, y - 0xC, x + 8, y + 0x10);
        l += 4;
    } else {
        CROSS_LINE(ot + 1, l, x, y - 0xC, x, y - 5);
        l++;
        CROSS_LINE(ot + 1, l, x, y + 0xC, x, y + 5);
        l++;
        CROSS_LINE(ot + 1, l, x - 0x12, y, x - 8, y);
        l++;
        CROSS_LINE(ot + 1, l, x + 0x12, y, x + 8, y);
        l++;
    }
    Prim_End(l);
}

#undef CROSS_LINE

/* Granadas (armas 3 y 10): arranca la animación, espera `throwDelay` fotogramas y crea la granada con la fuerza de `throwCharge`. */
void Player_ThrowGrenade(Obj *obj, s32 joint, s32 joint2, s32 released, s32 throwCharge) {
    SVECTOR dir;
    SVECTOR rel;
    SVECTOR nrm;
    Vec3 pos;
    u8 col[0x28];
    PlayerCtl *ctl;
    Obj *grenade;
    Obj *q;
    s32 model;
    s32 a, b, c;
    s32 t;
    SVECTOR *throwPoint = NULL;
    SVECTOR *m1 = throwPoint;

    ctl = obj->ctl;
    /* Al pedirlo la animación (PVAR_FIRE, tras soltar el botón), si no hay un lanzamiento en marcha, arranca la
       animación de lanzar (corta o larga según la carga) y su espera. */
    if ((u8)released != 0 && ctl->clip[ctl->slot] != 0) {
        if (ctl->throwTimer == 0) {
            Obj_SetVar(obj, PVAR_EMPTY, 1);
            if (throwCharge < 0xC) {
                Obj_SetAnim(obj, PANIM_THROW_SHORT, 1, 0);
                if (ctl->weapon == WPN_GERMAN_GRENADE) {
                    ctl->throwDelay = 0x12;
                } else {
                    ctl->throwDelay = 8;
                }
            } else {
                Obj_SetAnim(obj, PANIM_THROW_LONG, 1, 0);
                if (ctl->weapon == WPN_GERMAN_GRENADE) {
                    ctl->throwDelay = 0xF;
                } else {
                    ctl->throwDelay = 8;
                }
            }
            ctl->throwTimer = 1;
            ctl->autoFire = ctl->fireDelay;
            ctl->fireWait = abs(ctl->fireDelay);
            Player_UpdateAmmoText(obj);
        }
    }
    if (ctl->throwTimer == 0) {
        return;
    }
    if (ctl->throwTimer++ < ctl->throwDelay) {
        return;
    }
    /* Cuando acaba la espera, la granada sale de la mano con la fuerza de la carga. */
    model = MODEL_GRENADE;
    if (ctl->weapon == WPN_GERMAN_GRENADE) {
        model = MODEL_GERMAN_GRENADE;
    }
    if (obj->render->bones != 0) {
        ObjDef *def;

        def = obj->render->def;
        throwPoint = &def->throwPoint[0];
        m1 = &def->throwPoint[1];
        joint = def->throwJoint;
        joint2 = def->throwJoint2;
    }
    g_LevelShots++;
    grenade = Grenade_Create(obj, model, joint, joint2, 0x5A, throwCharge * 2 + 0x37, 0, throwPoint, m1);
    if (grenade != NULL) {
        SVECTOR v;
        s32 dist;
        Obj *best;
        s32 x;
        s32 y;
        s32 z;
        s32 bestd;

        grenade->shotWeapon = ctl->weapon;
        grenade->type = TYPE_GRENADE;
        grenade->collideMask = OBJ_PLAYER | OBJ_ENEMY | OBJ_DOG | OBJ_PROP | OBJ_SCENE;
        grenade->flags |= OBJ_GRENADE;
        /* Que no nazca bajo el suelo ni detrás de una pared: se traza desde detrás de la mano (a la distancia de la
           mano al cuerpo) y, si choca, se pone delante del choque. */
        if (obj->floorY < grenade->pos.y) {
            grenade->pos.y = obj->floorY - 0x200000;
            if (grenade->vel.y > 0x370000) {
                grenade->vel.y = 0x370000;
            }
        }
        setVector(&dir, grenade->m.m[0][2], grenade->m.m[1][2], grenade->m.m[2][2]);
        rel.vx = (grenade->pos.x >> 16) - (obj->pos.x >> 16);
        rel.vy = 0;
        x = inl_Abs(rel.vx);
        rel.vz = (grenade->pos.z >> 16) - (obj->pos.z >> 16);
        z = abs(rel.vz);
        y = 0;
        if (x < y) {
            t = x;
            x = y;
            y = t;
        }
        if (x < z) {
            t = x;
            x = z;
            z = t;
        }
        y += z;
        x += y >> 2;
        dist = x;
        pos.x = grenade->pos.x + (((-dir.vx * x) >> 12) << 16);
        pos.y = grenade->pos.y + (((-dir.vy * x) >> 12) << 16);
        pos.z = grenade->pos.z + (((-dir.vz * x) >> 12) << 16);
        /* `rel` recibe aquí el punto de choque */
        if (World_TraceLine(&grenade->pos, (VECTOR *) &pos, &nrm, &rel, &dist, (TraceHit *) col, 0) >= 0) {
            grenade->pos.x = (rel.vx + ((-dir.vx * 5) >> 10)) << 16;
            grenade->pos.y = (rel.vy + ((-dir.vy * 5) >> 10)) << 16;
            grenade->pos.z = (rel.vz + ((-dir.vz * 5) >> 10)) << 16;
            if (obj->floorY < grenade->pos.y) {
                grenade->pos.y = obj->floorY - 0x200000;
            }
        }
        /* Si en ese tramo hay un objeto, la granada empieza en el punto de atrás para que choque con él. */
        bestd = 0x3B9AC9FF;
        grenade->prevPos = pos;
        v.vx = (grenade->pos.x - grenade->prevPos.x) >> 16;
        best = NULL;
        v.vy = (grenade->pos.y - grenade->prevPos.y) >> 16;
        v.vz = (grenade->pos.z - grenade->prevPos.z) >> 16;
        gte_ldsv(&v);
        gte_sqr0();
        gte_stmac(a, b, c);
        VectorNormalSS(&v, &v);
        for (q = g_pObjectList; q != NULL; q = q->next) {
            s32 flags = q->flags;

            if (!(flags & (OBJ_DELETED | OBJ_DEAD)) && !(q->flags2 & (OBJ2_NO_TOUCH | OBJ2_BULLET)) &&
                (grenade->collideMask & flags) && q != grenade && q != obj && !(flags & OBJ_SCENE)) {
                if (Obj_TraceFromPrev(grenade, q, &v, &dist) != 0 && dist < bestd) {
                    bestd = dist;
                    best = q;
                }
            }
        }
        if (best != NULL) {
            copyVec3(&grenade->pos, &pos);
            Obj_UpdateMatrix(grenade);
            Obj_UpdateBounds(grenade);
        }
    }
    /* Una granada menos (salvo con munición infinita) y el sonido. */
    if (!(g_GameOpts.cheatsOn & CHEAT_AMMO)) {
        ctl->clip[ctl->slot]--;
    }
    if (g_Weapons[ctl->weapon].fireSnd >= 0) {
        s32 s = g_Weapons[ctl->weapon].fireBank;

        if (s < 0) {
            s = obj->render->def->soundBank;
        }
        Sound_Play(s, g_Weapons[ctl->weapon].fireSnd, obj, 0x20000, 0, 0x10000, 0x1800, 0, 0, 0, 0);
    }
    ctl->throwTimer = 0;
}

/* Dispara el arma actual g_Weapons: con `fire` crea los proyectiles entre las articulaciones `rear` y `tip` (las del
   esqueleto del modelo, si lo tiene), vibra
   el mando, lanza el sonido y el fogonazo, gasta una bala del cargador, suma retroceso (subfusiles y BAR) y fija la
   espera al siguiente. */
void Player_Fire(Obj *obj, s32 rear, s32 tip, s32 fire) {
    void *throwPoint = NULL;
    void *m1 = NULL;
    PlayerCtl *ctl = obj->ctl;
    s32 alt = 0;

    if (fire & 0xFF) {
        RenderObj *mdl = obj->render;
        Obj *shot;
        s32 damage;
        s32 fireSnd;
        u8 k;

        if (mdl->bones != 0) {
            ObjDef *def = mdl->def;

            throwPoint = &def->throwPoint[0];
            m1 = &def->throwPoint[1];
            rear = def->throwJoint;
            tip = def->throwJoint2;
        }
        shot = NULL;
        if (ctl->clip[ctl->slot] > 0) {
            s32 vol = 0x17FFF;

            /* En los modos de mira libre (0, 1, 7 y 8) el disparo va a la mira (alt). */
            switch (ctl->ctlMode) {
            case CMODE_AIM_SNIPER:
            case CMODE_3:
            case CMODE_4:
            case CMODE_AIM_ROCKET:
            case CMODE_AIM_THROW:
            case CMODE_HEAVY:
                alt = 0;
                break;
            case CMODE_AIM_SINGLE:
            case CMODE_AIM_AUTO:
            case CMODE_SINGLE:
            case CMODE_AUTO:
                alt = 1;
                break;
            }
            g_LevelShots++;
            k = ctl->weapon;
            damage = g_Weapons[k].damage;
            /* Proyectil según el arma (la escopeta, seis perdigones), con vibración. */
            switch (k) {
            case WPN_PISTOL:
            case WPN_COLT45:
            case WPN_SILENCER:
                shot = Bullet_Create(obj, rear, tip, 0, 0, throwPoint, m1, damage, 0, alt, TYPE_BULLET, OBJ_PLAYER_SHOT,
                                     OBJ2_LEAVES_DECAL, OBJ_ENEMY | OBJ_DOG | OBJ_PROP | OBJ_SCENE);
                PadSetVibration(ctl->pad, 0, 0x64, 3, 0);
                break;
            case WPN_GARAND:
                shot = Bullet_Create(obj, rear, tip, 0, 0, throwPoint, m1, 0x28000, 0, alt, TYPE_BULLET, OBJ_PLAYER_SHOT,
                                     OBJ2_LEAVES_DECAL, OBJ_ENEMY | OBJ_DOG | OBJ_PROP | OBJ_SCENE);
                PadSetVibration(ctl->pad, 0, 0x64, 3, 0);
                break;
            case WPN_SNIPER:
                shot = Bullet_Create(obj, rear, tip, 0, 0, throwPoint, m1, damage, 0, alt, TYPE_BULLET, OBJ_PLAYER_SHOT,
                                     OBJ2_LEAVES_DECAL, OBJ_ENEMY | OBJ_DOG | OBJ_PROP | OBJ_SCENE);
                PadSetVibration(ctl->pad, 0, 0x64, 3, 0);
                break;
            case WPN_SMG:
            case WPN_THOMPSON:
            case WPN_BAR:
                shot = Bullet_Create(obj, rear, tip, 0, 0, throwPoint, m1, damage, 0xB, alt, TYPE_PELLET, OBJ_PLAYER_SHOT,
                                     OBJ2_LEAVES_DECAL, OBJ_ENEMY | OBJ_DOG | OBJ_PROP | OBJ_SCENE);
                ctl->recoilAdd += 0x10000;
                if (ctl->recoilAdd > 0x10000) {
                    ctl->recoilAdd = 0x10000;
                }
                PadSetVibration(ctl->pad, 0, 0x64, 3, 0);
                break;
            case WPN_BAZOOKA:
                shot = Rocket_Create(obj, rear, tip, 0, throwPoint, m1, alt, TYPE_ROCKET, OBJ_PLAYER_SHOT, 0,
                                     OBJ_ENEMY | OBJ_DOG | OBJ_PROP | OBJ_SCENE);
                PadSetVibration(ctl->pad, 0, 0x64, 7, 0);
                break;
            case WPN_SHOTGUN:
                /* Seis perdigones; el último se marca tras el switch. */
                (Pellet_Create(obj, rear, tip, 0, 0, throwPoint, m1, alt, TYPE_PELLET, OBJ_PLAYER_SHOT, 0,
                               OBJ_ENEMY | OBJ_DOG | OBJ_PROP | OBJ_SCENE))->shotWeapon = ctl->weapon;
                (Pellet_Create(obj, rear, tip, 0, 0, throwPoint, m1, alt, TYPE_PELLET, OBJ_PLAYER_SHOT, 0,
                               OBJ_ENEMY | OBJ_DOG | OBJ_PROP | OBJ_SCENE))->shotWeapon = ctl->weapon;
                (Pellet_Create(obj, rear, tip, 0, 0, throwPoint, m1, alt, TYPE_PELLET, OBJ_PLAYER_SHOT, 0,
                               OBJ_ENEMY | OBJ_DOG | OBJ_PROP | OBJ_SCENE))->shotWeapon = ctl->weapon;
                (Pellet_Create(obj, rear, tip, 0, 0, throwPoint, m1, alt, TYPE_PELLET, OBJ_PLAYER_SHOT, 0,
                               OBJ_ENEMY | OBJ_DOG | OBJ_PROP | OBJ_SCENE))->shotWeapon = ctl->weapon;
                (Pellet_Create(obj, rear, tip, 0, 0, throwPoint, m1, alt, TYPE_PELLET, OBJ_PLAYER_SHOT, 0,
                               OBJ_ENEMY | OBJ_DOG | OBJ_PROP | OBJ_SCENE))->shotWeapon = ctl->weapon;
                shot = Pellet_Create(obj, rear, tip, 0, 0, throwPoint, m1, alt, TYPE_PELLET, OBJ_PLAYER_SHOT, 0,
                                     OBJ_ENEMY | OBJ_DOG | OBJ_PROP | OBJ_SCENE);
                vol = 0x20000;
                PadSetVibration(ctl->pad, 0, 0x64, 7, 0);
                break;
            }
            if (shot != NULL) {
                shot->shotWeapon = ctl->weapon;
            }
            /* Fogonazo (no con la mira telescópica), sonido del arma (más fuerte el de las armas grandes) y, la mitad
               de las veces, el ruido de los casquillos al caer. */
            if (!(ctl->flags & (PL_SCOPE | PL_SMOOTH_ZOOM))) {
                Flash_Trigger(&ctl->flash);
            }
            fireSnd = g_Weapons[ctl->weapon].fireSnd;
            if (fireSnd >= 0) {
                s32 fl = (g_Weapons[ctl->weapon].flags >> 3) & 2;
                s32 bank = g_Weapons[ctl->weapon].fireBank;

                if (bank < 0) {
                    bank = obj->render->def->soundBank;
                }
                if (ctl->weapon == WPN_SNIPER || ctl->weapon == WPN_BAR) {
                    vol = 0x20000;
                }
                Sound_Play(bank, fireSnd, obj, vol, 0, 0x10000, 0x1800, 0, 0, 0, fl);
            }
            if (ctl->weapon != WPN_SALUTE && !(g_Weapons[ctl->weapon].flags & WEAPON_QUIET) &&
                ((rand() * 100) >> 15) > 0x32) {
                DelayedSound_Create(obj, &obj->pos, 0x14000);
            }
            /* Una bala menos y la espera al siguiente disparo. Con el truco de fuego rápido depende de la memoria libre
               (g_HeapFree / 64, en KB): menos de 20, cuatro veces más larga; de 20 a 29, igual; de 30 a 34, la mitad; 35 o
               más, la cuarta parte (como mínimo 1). */
            if (--ctl->clip[ctl->slot] == 0) {
                Obj_SetVar(obj, PVAR_EMPTY, 1);
            }
            if (g_GameOpts.cheatsOn & CHEAT_RAPID_FIRE) {
                s32 t = g_HeapFree >> 6;

                if (t < 20) {
                    ctl->autoFire = ctl->fireDelay * 4;
                } else {
                    s32 sh = 0;
                    s32 fireDelay;

                    if (t >= 30) {
                        sh = 2;
                        if (t < 35) {
                            sh = 1;
                        }
                    }
                    fireDelay = ctl->fireDelay;
                    if (abs(fireDelay) > (1 << sh)) {
                        ctl->autoFire = fireDelay >> sh;
                    } else if (fireDelay > 0) {
                        ctl->autoFire = 1;
                    } else {
                        ctl->autoFire = -1;
                    }
                }
                ctl->fireWait = abs(ctl->autoFire);
            } else {
                ctl->autoFire = ctl->fireDelay;
                ctl->fireWait = abs(ctl->fireDelay);
            }
            Player_UpdateAmmoText(obj);
        }
    }
}

/* Aplica el arma seleccionada (`ctl->slot` → tipo en `ctl->weapon`): modelo, sonidos y datos de la
 * tabla g_Weapons. */
void Player_SelectWeapon(Obj *obj) {
    WeaponDef *weapon;
    PlayerCtl *ctl = obj->ctl;
    WeaponDef *wdef;
    s32 fl;

    /* Sale de la mira telescópica: zum a la cuarta parte (400 como mínimo) y la distancia de subdivisión del TSP
       (g_TspNearZ) a la normal (aquí sin tocar sus niveles, que en LEVEL2P sí vuelven a 1). */
    if (ctl->flags & (PL_SCOPE | PL_SMOOTH_ZOOM)) {
        ctl->zoom = ctl->zoom >> 2;
        if (ctl->zoom < 400) {
            ctl->zoom = 400;
        }
        if (g_TspNearZ != 250) {
            g_TspNearZ = 250;
        }
        ctl->flags &= ~PL_SCOPE;
        ctl->flags &= ~PL_SMOOTH_ZOOM;
    }
    ctl->flags &= ~PL_AIMING;
    /* Modelo del arma nueva con la animación de sacarla, icono y la variable de cargador vacío. */
    ctl->weapon = g_SlotWeapons[ctl->slot];
    FreeRenderObject(obj->render, obj, 0);
    ctl->aimZoom = g_Weapons[ctl->weapon].aimZoom;
    ctl->fireDelay = g_Weapons[ctl->weapon].fireDelay;
    RenderObj_InitByType(obj->render, g_Weapons[ctl->weapon].defId, RENDER_SHARED, obj);
    Obj_SetAnim(obj, PANIM_DRAW, 1, 0);
    Obj_UpdateAnim(obj);
    Player_SetHudIcon(obj);
    if (ctl->clip[ctl->slot] != 0 || (g_Weapons[g_SlotWeapons[ctl->slot]].flags & WEAPON_NO_CLIP)) {
        Obj_SetVar(obj, PVAR_EMPTY, 0);
    } else {
        Obj_SetVar(obj, PVAR_EMPTY, 1);
    }
    /* Apaga en 10 fotogramas todas las voces del jugador (las del arma anterior y las demás) y suena la de sacar la
       nueva (de su banco, o del del modelo). */
    Sound_FadeOutObj(obj, 0xA);
    wdef = g_Weapons;
    wdef += ctl->weapon;
    weapon = wdef;
    fl = (wdef->flags >> 3) & 2;
    if (wdef->drawSnd >= 0) {
        s32 bank = weapon->drawBank;

        if (weapon->drawBank < 0) {
            bank = obj->render->def->soundBank;
        }
        Sound_Play(bank, weapon->drawSnd, obj, 0x10000, 0, 0x8000, 0x3334, 0, 0, 0, fl);
    }
    Obj_SetVar(obj, PVAR_NEXT_WEAPON, 0);
    ctl->switching = 0;
    if (ctl->flags & PL_CROUCHED) {
        obj->height = 0x500000;
    }
    /* Fogonazo del arma y daño de la pieza del jugador. */
    Flash_Init(&ctl->flash, obj, 0, g_Weapons[ctl->weapon].flashJoint, g_Weapons[ctl->weapon].flashPos);
    obj->parts->damage = 0x50000;
    obj->parts->baseDamage = 0x50000;
}

/* Longitud de un vector en el plano XZ. */
static inline s32 inl_LenXZ(VECTOR *v) {
    s32 x;
    s32 y;
    s32 z;

    gte_ldir(v->vx, v->vy, v->vz);
    gte_sqr0();
    gte_stmac(x, y, z);
    x += z;
    return SquareRoot0(x);
}

/* Distancia aproximada en un plano: la suma menos la mitad de la menor. */
static inline s32 inl_DistXZ(s32 dx, s32 dz) {
    s32 m;

    if (dx < 0) {
        dx = -dx;
    }
    if (dz < 0) {
        dz = -dz;
    }
    m = dz;
    if (dx < m) {
        m = dx;
    }
    return dx + dz - (m >> 1);
}

#define SCALE_BY_DIST(a) \
    if (dist <= 0x257FFFF) { \
        a >>= 2; \
    } else if (dist <= 0x63FFFFF) { \
        a >>= 1; \
    } else if (dist <= 0xC7FFFFF) { \
        a -= a >> 2; \
    }

/* Calcula el punto al que apunta la mira (`aim`) y de dónde sale el disparo (`aimFrom`: el ojo con el blanco cerca,
   PL_AIM_NEAR, o con zum suave; si no, la boca del arma), gira el arma hacia él y marca un enemigo o perro bajo la mira
   (PL_ON_ENEMY a 0x4B0 o más, PL_ENEMY_FAR a 0xABE o más). Con la mira telescópica o con PL_ANIM_NO_AIM sale enseguida
   sin calcular nada: con la mira el cuerpo no gira y con PL_ANIM_NO_AIM el arma sigue a la vista. */
void Player_UpdateAim(Obj *obj, PlayerCtl *ctl) {
    VECTOR eye;
    VECTOR aim;
    SVECTOR nrm;
    SVECTOR tgt;
    TraceHit info;
    VECTOR far;
    MATRIX viewInv;
    union {
        struct {
            VECTOR mid1;
            VECTOR mid2;
        } trace;
        struct {
            SVECTOR dir;
            VECTOR d;
            SVECTOR pad;
            VECTOR d2;
        } ray;
        struct {
            SVECTOR rear;
            SVECTOR tip;
            VECTOR a;
            VECTOR b;
        } gun;
    } u;
    union {
        VECTOR barrel;
        struct {
            SVECTOR from;
            SVECTOR out;
            SVECTOR nrm;
        } line;
    } w;
    struct {
        s16 vx;
        s16 vy;
    } sxy;
    VECTOR toAim;
    s32 traceDist;
    s32 lineDist;
    s32 lineFlags;
    s32 part;
    MATRIX *view;
    Obj *cam;
    Obj *target;
    s32 isFar;
    s32 r;
    s32 a;
    s32 b;
    s32 targetDist;
    s32 dlen;
    s32 len2;
    s32 best;
    s32 dist;
    s32 camDist;
    s32 gunDist;
    s32 sqX;
    s32 sqY;
    s32 sqZ;
    s32 centerY;
    s32 x;
    s32 y;
    s32 z;
    s32 flags;
    s32 ex;
    s32 ey;
    s32 ez;

    /* Con mucho zum (mira telescópica) el cuerpo no gira; si la animación manda, el arma sigue la vista con el
       desvío de la mira. */
    if (ctl->zoom >= 0x191 && !(ctl->flags & PL_SMOOTH_ZOOM)) {
        obj->spin.x = 0;
        obj->spin.y = 0;
        return;
    }
    if (ctl->flags & PL_ANIM_NO_AIM) {
        if (ctl->ctlMode < CMODE_AIM_SNIPER) {
            obj->spin.x = (ctl->pitch - ctl->aimPitch * 4) + ctl->pitchOff - obj->rot.x;
            obj->spin.y = (ctl->yaw + ctl->aimYaw * 8) + ctl->yawOff - obj->rot.y;
        } else {
            obj->spin.x = ctl->pitch + ctl->pitchOff - obj->rot.x;
            obj->spin.y = ctl->yaw + ctl->yawOff - obj->rot.y;
        }
        return;
    }
    /* La mira (crossX/Y a la profundidad del zum) se pasa al mundo con la vista invertida: el punto lejano. */
    cam = g_pCameraObj;
    view = &((CameraCtl *) cam->ctl)->xform.m;
    TransposeMatrix(view, &viewInv);
    viewInv.m[0][1] = (viewInv.m[0][1] << 6) / 25;
    viewInv.m[1][1] = (viewInv.m[1][1] << 6) / 25;
    viewInv.m[2][1] = (viewInv.m[2][1] << 6) / 25;
    viewInv.t[0] = 0;
    viewInv.t[1] = 0;
    viewInv.t[2] = 0;
    centerY = (ctl->recoil >> 16) + 0x78;
    x = (ctl->crossX - 0x100) << 6;
    y = (ctl->crossY - centerY) << 6;
    z = ctl->zoom << 6;
    x -= view->t[0];
    y -= view->t[1];
    z -= view->t[2];
    setVector(&tgt, x >> 2, y >> 2, z >> 2);
    inl_PushMatrix();
    gte_SetRotMatrix(&viewInv);
    gte_SetTransMatrix(&viewInv);
    gte_ldv0(&tgt);
    gte_rtv0();
    gte_stlvnl(&far);
    inl_PopMatrix();
    setVector(&eye, cam->pos.x, cam->pos.y, cam->pos.z);
    isFar = 0;
    if (libc_labs(far.vx) > 0x4000 || libc_labs(far.vy) > 0x4000 || libc_labs(far.vz) > 0x4000) {
        isFar = 1;
    }
    if (isFar) {
        aim.vx = eye.vx + ((((far.vx >> 2) << 16) - (eye.vx >> 2)) << 1);
        aim.vy = eye.vy + ((((far.vy >> 2) << 16) - (eye.vy >> 2)) << 1);
        aim.vz = eye.vz + ((((far.vz >> 2) << 16) - (eye.vz >> 2)) << 1);
    } else {
        aim.vx = eye.vx + (((far.vx << 16) - eye.vx) >> 1);
        aim.vy = eye.vy + (((far.vy << 16) - eye.vy) >> 1);
        aim.vz = eye.vz + (((far.vz << 16) - eye.vz) >> 1);
    }
    /* Rayo del ojo al punto lejano en tres tramos contra el escenario; si no choca, el blanco es el punto lejano. */
    u.trace.mid1.vx = eye.vx + ((aim.vx - eye.vx) >> 3);
    u.trace.mid1.vy = eye.vy + ((aim.vy - eye.vy) >> 3);
    u.trace.mid1.vz = eye.vz + ((aim.vz - eye.vz) >> 3);
    u.trace.mid2.vx = eye.vx + ((aim.vx - eye.vx) >> 1);
    u.trace.mid2.vy = eye.vy + ((aim.vy - eye.vy) >> 1);
    u.trace.mid2.vz = eye.vz + ((aim.vz - eye.vz) >> 1);
    if (World_TraceLine(&u.trace.mid1, &eye, &nrm, &tgt, &traceDist, &info, 0) < 0
        && World_TraceLine(&u.trace.mid2, &u.trace.mid1, &nrm, &tgt, &traceDist, &info, 0) < 0
        && World_TraceLine(&aim, &u.trace.mid2, &nrm, &tgt, &traceDist, &info, 0) < 0) {
        inl_ToSV(&tgt, &aim);
    }
    flags = ctl->flags & ~PL_ON_ENEMY;
    ctl->flags = flags & ~PL_ENEMY_FAR;
    u.ray.dir.vx = u.ray.d.vx = tgt.vx - (eye.vx >> 16);
    u.ray.dir.vy = u.ray.d.vy = tgt.vy - (eye.vy >> 16);
    u.ray.dir.vz = u.ray.d.vz = tgt.vz - (eye.vz >> 16);
    dlen = inl_DistVec(&u.ray.d);
    gte_ldsv(&u.ray.dir);
    gte_sqr0();
    gte_stmac(sqX, sqY, sqZ);
    len2 = sqX + sqY + sqZ;
    VectorNormalSS(&u.ray.dir, &u.ray.dir);
    /* El objeto más cercano cuya esfera corta la recta del ojo hacia el blanco (Obj_TraceSphere: también detrás del
       ojo; con planos, el tramo hasta el blanco) acorta el blanco; un enemigo o perro debajo de la mira marca
       PL_ON_ENEMY si está a 0x4B0 o más, y PL_ENEMY_FAR a 0xABE o más. */
    best = dlen;
    target = g_pObjectList;
    WHILE(target != NULL) {
        Obj *next;

        next = target->next;
        if (target != obj && !(target->flags & OBJ_DEAD) &&
            !(target->flags2 & (OBJ2_NO_TOUCH | OBJ2_BULLET | OBJ2_NO_AIM)) &&
            Obj_TraceSphere(&eye, target, &u.ray.dir, 0)) {
            if (target->flags & (OBJ_PROP | OBJ_FIXED_GUN)) {
                if (target->numPlanes != 0) {
                    s32 x = eye.vx >> 16;
                    s32 y = eye.vy >> 16;
                    s32 z = eye.vz >> 16;

                    setVector(&w.line.from, x, y, z);
                    r = Obj_TraceLine(&w.line.from, &tgt, target, &lineDist, &w.line.out, &w.line.nrm, &lineFlags);
                } else {
                    r = Obj_RayParts(&eye, &u.ray.dir, len2, target, &part);
                }
            } else {
                r = 1;
            }
            if (r) {
                setVector(&u.ray.d2, (eye.vx - target->pos.x) >> 16, (eye.vy - target->pos.y) >> 16,
                          (eye.vz - target->pos.z) >> 16);
                targetDist = inl_DistVec(&u.ray.d2);
                if (targetDist < best) {
                    best = targetDist;
                    if (targetDist >= 0x4B0) {
                        if (target->flags & (OBJ_ENEMY | OBJ_DOG)) {
                            ctl->flags |= PL_ON_ENEMY;
                            if (targetDist >= 0xABE) {
                                ctl->flags |= PL_ENEMY_FAR;
                            }
                        }
                    }
                }
            }
        }
        target = next;
    }
    if (best != dlen) {
        s32 t;

        u.ray.d2.vx = tgt.vx - (ex = eye.vx >> 16);
        u.ray.d2.vy = tgt.vy - (ey = eye.vy >> 16);
        u.ray.d2.vz = tgt.vz - (ez = eye.vz >> 16);
        targetDist = inl_DistVec(&u.ray.d2) + 1;
        t = targetDist;
        setVector(&tgt, ex + u.ray.d2.vx * best / t, ey + u.ray.d2.vy * best / t, ez + u.ray.d2.vz * best / t);
    }
    /* Blanco final y boca del arma; si el blanco está más cerca de la cámara que el arma, se apunta en pantalla. */
    setVec3(&ctl->aim, tgt.vx << 16, tgt.vy << 16, tgt.vz << 16);
    Weapon_GetBarrelPoints(obj, (Vec3 *) &w.barrel, obj->render->def->throwJoint, obj->render->def->throwJoint2, 0,
                           &obj->render->def->throwPoint[0], &obj->render->def->throwPoint[1], &u.gun.rear, &u.gun.tip);
    camDist = inl_DistXZ((cam->pos.x - ctl->aim.x) >> 2, (cam->pos.z - ctl->aim.z) >> 2);
    gunDist = inl_DistXZ((cam->pos.x - w.barrel.vx) >> 2, (cam->pos.z - w.barrel.vz) >> 2);
    setVector(&toAim, cam->pos.x - ctl->aim.x, cam->pos.y - ctl->aim.y, cam->pos.z - ctl->aim.z);
    dist = inl_DistVec(&toAim);
    setVector(&toAim, cam->pos.x - w.barrel.vx, cam->pos.y - w.barrel.vy, cam->pos.z - w.barrel.vz);
    inl_DistVec(&toAim);
    /* Blanco cerca: el disparo sale del ojo y el arma gira hasta que su punta caiga en la mira, en pantalla. */
    if (camDist < gunDist + 0x140000) {
        s32 sx;

        ctl->aimFrom = *(Vec3 *) &eye;
        ctl->flags |= PL_AIM_NEAR;
        gte_SetRotMatrix(view);
        gte_SetTransMatrix(view);
        gte_ldv0(&u.gun.tip);
        gte_rtps();
        gte_stsxy(&sxy);
        sx = sxy.vx;
        a = ctl->crossX - sx;
        if (libc_labs(a) >= 9) {
            obj->spin.y = a << 16;
        } else {
            obj->spin.y = (a << 16) >> 1;
        }
        a = sxy.vy - ctl->crossY;
        if (libc_labs(a) >= 9) {
            obj->spin.x = (a + (a >> 2)) << 16;
        } else if (libc_labs(a) >= 5) {
            obj->spin.x = a << 16;
        } else {
            obj->spin.x = (a << 16) >> 1;
        }
    } else {
        /* Blanco lejos: el disparo sale de la boca y el arma gira el ángulo entre su eje y la línea al blanco (cabeceo
           limitado). */
        if (ctl->flags & PL_SMOOTH_ZOOM) {
            ctl->aimFrom = *(Vec3 *) &eye;
        } else {
            ctl->aimFrom = *(Vec3 *) &w.barrel;
        }
        ctl->flags &= ~PL_AIM_NEAR;
        u.gun.a.vx = u.gun.tip.vx - u.gun.rear.vx;
        u.gun.a.vy = u.gun.tip.vy - u.gun.rear.vy;
        u.gun.a.vz = u.gun.tip.vz - u.gun.rear.vz;
        setVector(&u.gun.b, tgt.vx - u.gun.rear.vx, tgt.vy - u.gun.rear.vy, tgt.vz - u.gun.rear.vz);
        VectorNormal(&u.gun.b, &u.gun.b);
        VectorNormal(&u.gun.a, &u.gun.a);
        a = ratan2(u.gun.a.vz, u.gun.a.vx);
        a = (a - ratan2(u.gun.b.vz, u.gun.b.vx)) & 0xFFF;
        if (a > 0x800) {
            a -= 0x1000;
        }
        SCALE_BY_DIST(a);
        if (libc_labs(a) < 8) {
            a >>= 2;
        }
        obj->spin.y = a << 16;
        a = ratan2(u.gun.a.vy, inl_LenXZ(&u.gun.a));
        a = (a - ratan2(u.gun.b.vy, inl_LenXZ(&u.gun.b))) & 0xFFF;
        if (a > 0x800) {
            a -= 0x1000;
        }
        SCALE_BY_DIST(a);
        if (libc_labs(a) < 8) {
            a >>= 2;
        }
        b = obj->rot.x + (a << 16);
        if (b > 0x2AA0000) {
            b = 0x2AA0000;
        }
        b = inl_Max(-0x2AA0000, b);
        obj->spin.x = ((obj->rot.x + b * 7) >> 3) - obj->rot.x;
    }
    /* Lo girado queda como desvío respecto de la vista del jugador (pitchOff/yawOff). */
    if (ctl->ctlMode < CMODE_AIM_SNIPER) {
        ctl->pitchOff = (obj->rot.x + obj->spin.x) - (ctl->pitch - ctl->aimPitch * 4);
        ctl->yawOff = (obj->rot.y + obj->spin.y) - (ctl->yaw + ctl->aimYaw * 8);
    } else {
        ctl->pitchOff = obj->rot.x + obj->spin.x - ctl->pitch;
        ctl->yawOff = obj->rot.y + obj->spin.y - ctl->yaw;
    }
}

/* Amortigua el desvío de la mira (aimYaw/aimPitch, x 3/4) y lo pasa a la posición de la mira, sin salir de su margen. La mira está en
 * (256, 131) más ese desvío. */
void Player_CenterCrosshair(Obj *obj, PlayerCtl *ctl, s32 pad) {
    s16 u;
    s16 t = (((ctl->aimYaw * 3) >> 2) << 8) / CtlDigitalGetMax(pad, AXIS_YAW);

    ctl->aimYaw = (ctl->aimYaw * 3) >> 2;
    if (libc_abs(t) <= ctl->crossRangeX) {
        ctl->crossX = t + 0x100;
    } else if (ctl->aimYaw > 0) {
        ctl->crossX = ctl->crossRangeX + 0x100;
    } else {
        ctl->crossX = 0x100 - ctl->crossRangeX;
    }
    u = (((ctl->aimPitch * 3) >> 2) * 0x78) / CtlDigitalGetMax(pad, AXIS_PITCH);
    ctl->aimPitch = (ctl->aimPitch * 3) >> 2;
    if (libc_abs(u) <= ctl->crossRangeY) {
        ctl->crossY = u + 0x83;
    } else if (ctl->aimPitch > 0) {
        ctl->crossY = ctl->crossRangeY + 0x83;
    } else {
        ctl->crossY = 0x83 - ctl->crossRangeY;
    }
}

/* Subir o bajar por la escalera con el control de avanzar (o su eje): avanzar sube (PL_CLIMB_UP) y retroceder baja
 * hasta el suelo (PL_CLIMB_DOWN), sin gravedad. Devuelve si se mueve. */
s32 Player_ClimbLadder(Obj *obj, PlayerCtl *ctl, s32 pad) {
    s32 ret = 0;
    s32 v;

    obj->vel.y = 0;
    obj->speed = 0;
    obj->flags &= ~OBJ_GRAVITY;
    v = CtlDigitalUpdate(pad, AXIS_WALK, 1) >> 1;
    if (v == 0 && g_PadAnalog[pad] != 0) {
        v = CtlAxisValue(pad, AXIS_WALK, 1) >> 1;
    }
    if (v < 0) {
        Obj_LeaveGround(obj);
        obj->vel.y = v;
        ret = 1;
        ctl->flags |= PL_CLIMB_UP;
    } else if (v > 0 && obj->pos.y < obj->floorY) {
        s32 m = obj->floorY - obj->pos.y;

        if (v < m) {
            m = v;
        }
        obj->vel.y = m;
        ret = 1;
        ctl->flags |= PL_CLIMB_DOWN;
    } else {
        obj->vel.y = 0;
    }
    return ret;
}

/* La entrada del jugador: movimiento, giro y vista según el modo y el tipo de apuntado del mando. El valor del eje vive en
 * la pila porque pasa por dirección a funciones en línea. */
static inline void PlayerAxis(s32 pad, s32 axis, s32 *v) {
    *v = CtlDigitalUpdate(pad, axis, 1);
    if (*v == 0 && g_PadAnalog[pad] != 0) {
        *v = CtlAxisValue(pad, axis, 1);
    }
}

/* El cabeceo; con el mando analógico y su eje a 0, el stick de AXIS_WALK leído con la configuración del cabeceo
   (CtlAxisValueWith, si g_CtlAxesOn[pad]). */
static inline void PlayerAxisWith(s32 pad, s32 *v) {
    *v = CtlDigitalUpdate(pad, AXIS_PITCH, 1);
    if (*v == 0 && g_PadAnalog[pad] != 0) {
        *v = CtlAxisValue(pad, AXIS_PITCH, 1);
        if (*v == 0) {
            *v = CtlAxisValueWith(pad, 0, 2, 1);
        }
    }
}

/* Ídem, con el stick de AXIS_WALK solo al apuntar. */
static inline void PlayerAxisWithFlag(PlayerCtl *ctl, s32 pad, s32 *v) {
    *v = CtlDigitalUpdate(pad, AXIS_PITCH, 1);
    if (*v == 0 && g_PadAnalog[pad] != 0) {
        *v = CtlAxisValue(pad, AXIS_PITCH, 1);
        if (*v == 0 && (ctl->flags & PL_AIMING)) {
            *v = CtlAxisValueWith(pad, 0, 2, 1);
        }
    }
}

/* Rebaja el giro con la mira móvil (CMODE_AIM_SINGLE y CMODE_AIM_AUTO): a 3/8 con PL_SLOW_AIM, a 9/16 sin él, y a la mitad o un cuarto sobre un enemigo. */
static inline void PlayerScaleAim(PlayerCtl *ctl, s32 *v) {
    if (ctl->flags & PL_SLOW_AIM) {
        *v = (*v >> 1) - (*v >> 3);
    } else {
        *v = (*v >> 1) + (*v >> 4);
    }
    if (ctl->flags & PL_ON_ENEMY) {
        if (ctl->flags < 0) {
            *v >>= 2;
        } else {
            *v >>= 1;
        }
    }
}

/* Rebaja el giro según la mira, el modo de control y si apunta a un enemigo. */
static inline void PlayerScale(PlayerCtl *ctl, s32 *v) {
    if (ctl->flags & PL_SCOPE_MASK) {
        *v >>= 3;
    } else if (ctl->ctlMode < CMODE_AIM_SNIPER) {
        PlayerScaleAim(ctl, v);
    } else if (ctl->flags & PL_ON_ENEMY) {
        if (ctl->flags < 0) {
            *v >>= 2;
        } else {
            *v >>= 1;
        }
    }
}

/* Suma el giro al cabeceo y lo limita. */
static inline void PlayerPitch(PlayerCtl *ctl, s32 *v) {
    if (*v != 0) {
        s32 pitch = ctl->pitch;
        s32 t = *v >> 1;

        *(volatile s32 *)v = t;
        *v = pitch - t;
        if (*v > 0x02AA0000) {
            *v = 0x02AA0000;
        }
        if (*v < -0x02AA0000) {
            *v = -0x02AA0000;
        }
        ctl->pitch = *v;
    }
}

/* Devuelve el cabeceo poco a poco al centro. */
static inline void PlayerPitchCenter(PlayerCtl *ctl) {
    if (libc_labs(ctl->pitch >> 2) <= 0x27FFFF) {
        ctl->pitch = (ctl->pitch * 3 + 1) >> 2;
    } else {
        ctl->pitch = (ctl->pitch * 7 + 1) >> 3;
    }
}

#ifdef PORT
#include "port_mouse.h"
#endif

/* Lee el mando y mueve y gira al jugador según el modo de control. */
void Player_Control(Obj *obj, s32 pad) {
    s32 v;
    u32 mode;
    s32 moved = 0;
    PlayerCtl *ctl = obj->ctl;
    CameraCtl *cam = g_pCameraObj->ctl;

    ctl->flags &= ~(PL_CLIMB_UP | PL_CLIMB_DOWN);
    /* Andar y paso lateral (o la escalera); apuntando, el cuerpo queda clavado en aimAnchor y solo se asoma de lado. */
    if (!(ctl->flags & PL_AIMING)) {
        if (ctl->flagsPrev & PL_AIMING) {
            obj->pos = ctl->aimAnchor;
            ctl->aimStrafe = 0;
            obj->flags |= OBJ_GRAVITY;
            obj->flags2 &= ~OBJ2_NO_FLOOR;
        }
        if (ctl->ladderTop != 0) {
            moved = Player_ClimbLadder(obj, ctl, pad);
        }
        if (moved == 0) {
            PlayerAxis(pad, AXIS_WALK, &v);
            obj->speed = -v;
        }
        PlayerAxis(pad, AXIS_STRAFE, &v);
        obj->vel.x = v;
    } else {
        if (!(ctl->flagsPrev & PL_AIMING)) {
            ctl->aimAnchor = obj->pos;
            obj->flags &= ~OBJ_GRAVITY;
            obj->flags2 |= OBJ2_NO_FLOOR;
        }
        obj->speed = 0;
        PlayerAxis(pad, AXIS_STRAFE, &v);
        obj->move.x += ctl->aimAnchor.x - obj->pos.x;
        obj->pos.y = ctl->aimAnchor.y;
        obj->move.y = 0;
        obj->move.z += ctl->aimAnchor.z - obj->pos.z;
        {
            s32 k = ctl->aimStrafe;

            v *= 2;
            ctl->aimStrafe = obj->vel.x = (v + k * 3) >> 2;
        }
    }
    /* Modos 0 y 1: el stick mueve la mira por la pantalla y la vista solo gira cuando la mira llega al borde. */
#ifdef PORT
    {
        s32 mdx, mdy;

        if (port_mouse_look(pad, &mdx, &mdy)) {
            Player_MouseLook(obj, ctl, cam, mdx, mdy);
            return;
        }
    }
#endif
    mode = ctl->ctlMode;
    if (mode < CMODE_AIM_SNIPER) {
        if (mode != ctl->ctlModePrev) {
            ctl->aimYaw = 0;
            ctl->flags &= ~PL_ON_ENEMY;
            ctl->flags &= ~PL_ENEMY_FAR;
            obj->spin.y = 0;
            ctl->aimPitch = 0;
            obj->spin.x = 0;
        }
        if (CtlActionHeld(pad, CTL_FREE_AIM) != 0) {
            Player_CenterCrosshair(obj, ctl, pad);
        } else {
            s32 q;
            s32 max = CtlDigitalGetMax(pad, AXIS_YAW);

            PlayerAxis(pad, AXIS_YAW, &v);
            PlayerScaleAim(ctl, &v);
            ctl->aimYaw += v >> 3;
            q = (ctl->aimYaw << 8) / max;
            if (libc_abs((s16) q) <= ctl->crossRangeX) {
                ctl->crossX = q + 0x100;
            } else {
                if (ctl->aimYaw > 0) {
                    ctl->crossX = ctl->crossRangeX + 0x100;
                    ctl->aimYaw = ctl->crossRangeX * max / 256;
                } else {
                    ctl->crossX = 0x100 - ctl->crossRangeX;
                    ctl->aimYaw = -(ctl->crossRangeX * max) / 256;
                }
                ctl->yaw += v;
                obj->rot.y += v;
            }
            max = CtlDigitalGetMax(pad, AXIS_PITCH);
            PlayerAxisWith(pad, &v);
            PlayerScaleAim(ctl, &v);
            {
                s32 u;
                s32 aimPitch = ctl->aimPitch;

                aimPitch += v >> 3;
                ctl->aimPitch = aimPitch;
                /* La barrera y `u` opaca: el original no une `u` con `aimPitch` (BP3: 7 formas y 16 con tipos sin ellas,
                   lo mejor a 9 líneas). */
                MATCH_BARRIER();
                u = aimPitch;
                MATCH_OPAQUE(u);
                q = u * 120 / max;
            }
            v >>= 1;
            if (libc_abs((s16) q) <= ctl->crossRangeY) {
                ctl->crossY = q + 0x83;
            } else {
                s32 lim;

                if (ctl->aimPitch > 0) {
                    ctl->crossY = ctl->crossRangeY + 0x83;
                    ctl->aimPitch = ctl->crossRangeY * max / 120;
                } else {
                    ctl->crossY = 0x83 - ctl->crossRangeY;
                    ctl->aimPitch = -(ctl->crossRangeY * max) / 120;
                }
                ctl->pitch -= v;
                obj->rot.x -= v;
                lim = 0x02AA0000;
                if (ctl->pitch > lim) {
                    obj->rot.x = obj->rot.x + lim - ctl->pitch;
                    ctl->pitch = lim;
                }
                if (ctl->pitch < -lim) {
                    obj->rot.x = obj->rot.x - lim - ctl->pitch;
                    ctl->pitch = -lim;
                }
                Player_AimCamera(obj, ctl, cam);
            }
        }
        Player_UpdateAim(obj, ctl);
        ctl->ctlModePrev = mode;
        return;
    }
    /* Los demás modos: el stick gira la vista directamente; el cabeceo según el modo de apuntar. */
    if (mode != ctl->ctlModePrev) {
        ctl->aimYaw = 0;
        ctl->flags &= ~PL_ON_ENEMY;
        ctl->flags &= ~PL_ENEMY_FAR;
        obj->spin.y = 0;
        ctl->aimPitch = 0;
        obj->spin.x = 0;
        if (mode == CMODE_AIM_ROCKET) {
            ctl->crossX = 0x10E;
            ctl->crossY = 0x73;
        } else {
            ctl->crossX = 0x100;
            ctl->crossY = 0x83;
        }
    }
    PlayerAxis(pad, AXIS_YAW, &v);
    PlayerScale(ctl, &v);
    if ((u32) (v + 0x10000) > 0x20000) {
        ctl->aimYaw = (ctl->aimYaw * 3 + v) >> 2;
    } else {
        ctl->aimYaw = (ctl->aimYaw + 1) >> 4;
    }
    ctl->yaw += v;
    switch ((u32) CtlGetAimMode(pad)) {
    case 0:
        if (CtlActionPressed(pad, CTL_FREE_AIM) != 0) {
            ctl->flags ^= PL_PITCH_LOCK;
        }
        if (!(ctl->flags & PL_PITCH_LOCK)) {
            PlayerAxisWithFlag(ctl, pad, &v);
            ctl->pitch = (ctl->pitch * 3 - v) >> 2;
        }
        break;
    case 1:
        if (CtlActionHeld(pad, CTL_FREE_AIM) != 0) {
            PlayerPitchCenter(ctl);
        } else {
            PlayerAxisWithFlag(ctl, pad, &v);
            PlayerScale(ctl, &v);
            PlayerPitch(ctl, &v);
        }
        break;
    case 2:
        if (CtlActionPressed(pad, CTL_FREE_AIM) != 0) {
            ctl->flags ^= PL_PITCH_LOCK;
        }
        if (!(ctl->flags & PL_PITCH_LOCK)) {
            if (ctl->flags & PL_AIMING) {
                PlayerAxisWith(pad, &v);
                PlayerScale(ctl, &v);
                PlayerPitch(ctl, &v);
            } else {
                PlayerPitchCenter(ctl);
            }
        }
        break;
    }
    /* CMODE_SINGLE y CMODE_AUTO (sin apuntar, arma de tiro a tiro, de precisión o automática): el arma gira hacia el punto de mira
       (Player_UpdateAim); los demás, el cuerpo sigue a la vista. */
    if (mode - 7 < 2) {
        Player_UpdateAim(obj, ctl);
    } else {
        obj->rot.x = ctl->pitch;
        obj->rot.y = ctl->yaw;
    }
    Player_AimCamera(obj, ctl, cam);
    ctl->ctlModePrev = mode;
}

/* Dibuja los paneles activos (en LEVEL solo se crea el de la pausa) y el icono del arma del HUD del jugador. */
void Player_DrawHud(Obj *obj, DrawCtx *ctx) {
    PlayerCtl *ctl = obj->ctl;

    Panel_DrawAll(ctx, ctl->pad);
    addPrim(ctx->ot, ctx->bufIdx + ctl->hudIcon);
    return;
}

/* Suma bajas al jugador, a la estadística del nivel y al arma que las hizo: la del proyectil `obj` (shotWeapon) o, si
   `obj` es el jugador, la actual. */
void Player_AddKills(Obj *obj, s32 count) {
    PlayerCtl *ctl;
    s32 k;

    ctl = g_pPlayerObj->ctl;
    if (count == 0) {
        return;
    }
    g_LevelKills += count;
    ctl->kills += count;
    if (ctl->kills < 0) {
        g_LevelKills = 0;
        ctl->kills = 0;
    }
    k = obj->shotWeapon;
    if (k != -1) {
        if (k < 13) {
            g_Weapons[k].kills++;
        }
    } else if (obj->flags & OBJ_PLAYER) {
        g_Weapons[ctl->weapon].kills++;
    }
}

/* Cuenta un impacto recibido por el jugador. */
void Player_CountHitTaken(Obj *obj) {
    s32 levelHitsTaken;
    s32 hitsTaken;
    PlayerCtl *ctl;

    ctl = obj->ctl;
    levelHitsTaken = g_LevelHitsTaken;
    hitsTaken = ctl->hitsTaken;
    levelHitsTaken += 1;
    g_LevelHitsTaken = levelHitsTaken;
    hitsTaken += 1;
    ctl->hitsTaken = hitsTaken;
}

/* Cuenta un disparo del jugador que ha dado. */
void Player_CountHit(Obj *obj) {
    s32 levelHits;
    s32 hits;
    PlayerCtl *ctl;

    ctl = obj->ctl;
    levelHits = g_LevelHits;
    hits = ctl->hits;
    levelHits += 1;
    g_LevelHits = levelHits;
    hits += 1;
    ctl->hits = hits;
}

/* Cuenta un golpe del jugador (g_LevelMelee y PlayerCtl.meleeCount). Lo llama la orden 12 al poner piezas que golpean
 * (clases 5, 6 y 9). */
void Player_CountMelee(Obj *obj) {
    PlayerCtl *ctl;
    s32 levelMelee;
    s32 meleeCount;

    obj->flags |= OBJ_HIT_COUNTED;
    ctl = obj->ctl;
    levelMelee = g_LevelMelee;
    meleeCount = ctl->meleeCount;
    g_LevelMelee = levelMelee + 1;
    ctl->meleeCount = meleeCount + 1;
}

/* Empieza el cambio de arma: sonido y animación de guardar la actual (`switching`). Sin otra ranura con arma
   (Player_NextSlot -1), nada. */
void Player_HolsterWeapon(Obj *obj, PlayerCtl *ctl) {
    WeaponDef *wdef;
    WeaponDef *weapon;

    if ((s8) Player_NextSlot(obj) == -1) {
        return;
    }
    wdef = g_Weapons;
    ctl->flags |= PL_HOLSTERING;
    wdef += ctl->weapon;
    weapon = wdef;
    if (wdef->holsterSnd >= 0) {
        s32 fl = (wdef->flags >> 3) & 2;
        s32 bank = weapon->holsterBank;

        if (bank < 0) {
            bank = obj->render->def->soundBank;
        }
        Sound_Play(bank, weapon->holsterSnd, obj, 0x10000, 0, 0x8000, 0x3334, 0, 0, 0, fl);
    }
    Obj_SetAnim(obj, PANIM_HOLSTER, 0, 0);
    ctl->switching = 1;
}

/* Vacía. Player_UpdateDead le pasa el objeto y su bloque ctl. */
void PlayerDead_Stub(Obj *obj, void *ctl) {
}

RODATA_PAD(1);
