/* Jugador: movimiento, disparo, apuntado, daño y HUD. */
#include "game.h"

s32 libc_labs();
void TransposeMatrix(MATRIX *, MATRIX *);
void PlayerBody_StartDeath(Obj *obj, PlayerCtl *ctl);
void PlayerBody_UpdateDead(Obj *obj, PlayerCtl *ctl);
u32 Player_GetCtlMode(Obj *obj, PlayerCtl *ctl);
void Player_DrawCrosshair(Obj *obj, s32 a, s32 b);
void Player_ShowScore(Obj *obj, PlayerCtl *ctl);
void Player_Taunt(void *unused, PlayerCtl *ctl);
extern BodyWeapon g_BodyWeapons[];
extern BodyAnimDef g_BodyAnims[];
extern s32 g_BodyInitCount;
extern s32 g_TspSubdiv;

/* Copia una matriz (8 palabras), de cuatro en cuatro. */
static inline void inl_CopyMatrix(s32 *src, s32 *dst) {
    s32 a, b, c, d;

    a = src[0];
    b = src[1];
    c = src[2];
    d = src[3];
    dst[0] = a;
    dst[1] = b;
    dst[2] = c;
    dst[3] = d;
    a = src[4];
    b = src[5];
    c = src[6];
    d = src[7];
    dst[4] = a;
    dst[5] = b;
    dst[6] = c;
    dst[7] = d;
}

/* La misma con un VECTOR. */
static __inline__ s32 inl_DistV(VECTOR *v) {
    s32 x;
    s32 y;
    s32 z;
    s32 t;

    x = inl_Abs(v->vx);
    y = abs(v->vy);
    z = abs(v->vz);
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
    return x;
}

/* Distancia aproximada en el plano: |x| + |z| menos la mitad del menor. */
static __inline__ s32 inl_ApproxLen2(s32 x, s32 z) {
    s32 m;

    x = x < 0 ? -x : x;
    z = z < 0 ? -z : z;
    m = z;
    if (x < m) {
        m = x;
    }
    return x + z - (m >> 1);
}

/* El menor de dos. */
static __inline__ s32 inl_MinOf(s32 a, s32 b) {
    if (a > b) {
        a = b;
    }
    return a;
}

/* Vector en 16.16 a enteros. */
static inline void inl_ToSV(SVECTOR *s, VECTOR *v) {
    s32 x = v->vx >> 16;
    s32 y = v->vy >> 16;
    s32 z = v->vz >> 16;

    setVector(s, x, y, z);
}

/* Postura de pie, altura y escalas del mando y paso de los giros por pulsación. */
void Player_SetStanding(Obj *obj, s32 port) {
    s32 yawScale;
    s32 strafeScale;
    s32 walkScale;
    PlayerCtl *ctl;

    ctl = obj->ctl;
    ctl->flags &= ~PL_CROUCHED;
    ctl->flags &= ~PL_PITCH_LOCK;
    obj->height = ctl->standHeight;
    obj->boundLocal.vy = -0x64;
    if (port < 0) {
        return;
    }
    /* Los ejes y controles de andar y de lado (AXIS_WALK, AXIS_STRAFE) a su escala de pie, y los factores de velocidad
       de las animaciones del cuerpo (lateral, avance y giro) a partir de los máximos del mando. */
    CtlAxisSetScale(port, AXIS_WALK, 0, SET_RESET);
    CtlAxisSetScale(port, AXIS_STRAFE, 0, SET_RESET);
    CtlDigitalSetValue(port, AXIS_WALK, 0, SET_RESET);
    CtlDigitalSetValue(port, AXIS_STRAFE, 0, SET_RESET);
    strafeScale = 0x10000000 / (CtlDigitalGetMax(ctl->pad, 1) + 1);
    ctl->bodySpeedFactors[2] = 0;
    ctl->bodySpeedFactors[5] = 0;
    ctl->bodySpeedFactors[1] = strafeScale;
    ctl->bodySpeedFactors[4] = -strafeScale;
    walkScale = 0x10000000 / (CtlDigitalGetMax(ctl->pad, 0) + 1);
    ctl->bodySpeedFactors[7] = 0;
    ctl->bodySpeedFactors[10] = 0;
    ctl->bodySpeedFactors[3] = walkScale;
    ctl->bodySpeedFactors[6] = -walkScale;
    yawScale = 0x10000000 / (CtlDigitalGetMax(ctl->pad, 3) + 1);
    ctl->bodySpeedFactors[9] = 0;
    ctl->bodySpeedFactors[12] = 0;
    ctl->bodySpeedFactors[8] = yawScale;
    ctl->bodySpeedFactors[11] = -yawScale;
    /* La marca se acaba de quitar: siempre la altura de ojos de pie (lo mismo en Player_SetCrouching, al revés). */
    if (ctl->flags & PL_CROUCHED) {
        ctl->eyeHeightGoal = -0x96;
    } else {
        ctl->eyeHeightGoal = -0xF0;
    }
}

/* Postura agachada, altura y escalas del mando y paso de los giros por pulsación. */
void Player_SetCrouching(Obj *obj, s32 port) {
    s32 yawScale;
    s32 strafeScale;
    s32 walkScale;
    PlayerCtl *ctl;

    ctl = obj->ctl;
    ctl->flags = ((ctl->flags | PL_CROUCHED) & ~PL_PITCH_LOCK);
    /* La altura de agachado, salvo montado en algo. */
    if (Handle_IsStale(&obj->hParent) != 0) {
        obj->height = 0x960000;
        obj->boundLocal.vy = 0;
    }
    if (port < 0) {
        return;
    }
    CtlAxisSetScale(port, AXIS_WALK, 2, SET_SHR);
    CtlAxisSetScale(port, AXIS_STRAFE, 2, SET_SHR);
    CtlDigitalSetValue(port, AXIS_WALK, 2, SET_SHR);
    CtlDigitalSetValue(port, AXIS_STRAFE, 2, SET_SHR);
    strafeScale = 0x10000000 / (CtlDigitalGetMax(ctl->pad, 1) + 1);
    ctl->bodySpeedFactors[2] = 0;
    ctl->bodySpeedFactors[5] = 0;
    ctl->bodySpeedFactors[1] = strafeScale;
    ctl->bodySpeedFactors[4] = -strafeScale;
    walkScale = 0x10000000 / (CtlDigitalGetMax(ctl->pad, 0) + 1);
    ctl->bodySpeedFactors[7] = 0;
    ctl->bodySpeedFactors[10] = 0;
    ctl->bodySpeedFactors[3] = walkScale;
    ctl->bodySpeedFactors[6] = -walkScale;
    yawScale = 0x10000000 / (CtlDigitalGetMax(ctl->pad, 3) + 1);
    ctl->bodySpeedFactors[9] = 0;
    ctl->bodySpeedFactors[12] = 0;
    ctl->bodySpeedFactors[8] = yawScale;
    ctl->bodySpeedFactors[11] = -yawScale;
    if (ctl->flags & PL_CROUCHED) {
        ctl->eyeHeightGoal = -0x96;
    } else {
        ctl->eyeHeightGoal = -0xF0;
    }
}

/* onUpdate del jugador muerto: con la cámara animada (CAM_ANIM, nunca en LEVEL2P) el cuerpo la sigue y se funde a
   negro; tirado en el suelo, a los 300 tics (o con un botón, acabada la animación) pide su reaparición con dos
   fundidos en su mitad de pantalla. Anima el cuerpo y, con límite de tiempo, refresca el marcador cada 32 tics. */
void Player_UpdateDead(Obj *obj) {
    PlayerCtl *ctl = obj->ctl;
    s32 hCamera = ctl->hCamera;
    Obj *cameraObj = NULL;
    RenderObj *mdl;
    CameraCtl *cam;

    if (hCamera != 0) {
        cameraObj = g_ObjectTable[hCamera & 0xFFFF];
    }
    mdl = cameraObj->render;
    cam = cameraObj->ctl;
    /* Igual que en LEVEL: con la cámara animada, el cuerpo la sigue y al acabar se funde a negro y se pide
       reaparecer. En LEVEL2P la cámara es la de este jugador y se usa CAM_BODY, así que esta rama no se toma. */
    if (mdl != NULL && mdl->skel != 0 && (cam->mode & CAM_ANIM)) {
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
            Obj *screenFade = ScreenFade_Create(FADE_PLAYER(ctl->pad) | FADE_ON, 0x32, 0xF, 0, 0, 0, 0, 0xFF, 0xFF,
                                                0xFF, NULL);

            if (screenFade != NULL) {
                ctl->flags |= PL_DEATH_FADED;
                screenFade->instance = ctl->pad;
            } else {
                g_LevelFlags |= LVL_RESPAWN;
                PadSetVibration(ctl->pad, 0, 0, 0, 0);
                obj->state |= ST_DIED;
            }
        }
    /* Muerto en el suelo y con OBJ_BROKEN (en C solo lo pone una orden de animación): a los 300 tics, o antes con
       cualquier botón si la animación ya acabó, reaparece con dos fundidos en su mitad de pantalla; el otro deja de
       poder burlarse. */
    } else if ((obj->flags & OBJ_BROKEN) &&
               ((g_TickCount) >= ctl->respawnTime ||
                ((ctl->bodyAnimFlags & BODY_ENDED) && (g_PadButtons[ctl->pad] & 0xF0FF)))) {
        Obj *o = obj == g_pPlayerObj ? g_pPlayerObj2 : g_pPlayerObj;

        g_pDynLightObj = NULL;
        g_LevelFlags |= LVL_RESPAWN;
        ((PlayerCtl *) o->ctl)->flags &= ~PL_CAN_TAUNT;
        if (ctl->pad == 0) {
            g_LevelFlags |= LVL_RESPAWN_P1;
        } else {
            g_LevelFlags |= LVL_RESPAWN_P2;
        }
        ScreenFade_Create(FADE_PLAYER(ctl->pad) | FADE_ON, 0, 5, 0, 0, 0, 0, 0xFF, 0xFF, 0xFF,
                          &g_DrawCtx.drawEnv[0][0].clip);
        ScreenFade_Create(FADE_PLAYER(ctl->pad) | FADE_ON, 5, 0x19, 0, 0xFF, 0xFF, 0xFF, 0, 0, 0,
                          &g_DrawCtx.drawEnv[0][0].clip);
        PadSetVibration(ctl->pad, 0, 0, 0, 0);
    }
    /* Animación de las manos y del cuerpo; con límite de tiempo, el marcador cada 32 tics. */
    Obj_CheckAnimTriggers(obj);
    if (obj->side < 0) {
        obj->side = 1;
        obj->sidePrev = 1;
        obj->rot.y += 0x08000000;
    }
    Obj_UpdateAnim(obj);
    PlayerBody_UpdateDead(obj, obj->ctl);
    if (g_MatchTimeLimit != -1 && !((g_TickCount) & 0x1F)) {
        Player_ShowScore(obj, ctl);
    }
}

/* Si el jugador ha muerto (ST_DIED; si no, devuelve 0): su cámara pasa a mirar el cuerpo, lo deja quieto con el
   manejador de muerto, arranca la animación de muerte, suelta un recogible, apaga sus piezas de choque, muestra el
   marcador, pausa los potenciadores del rival y grita. */
s32 Player_StartDeath(Obj *obj, s32 unused, s32 unused2) {
    Obj *camera;
    CameraCtl *cam;
    PlayerCtl *ctl;
    Obj *other;
    PlayerCtl *oc;

    if (!(obj->state & ST_DIED)) {
        return 0;
    }
    /* La cámara del jugador pasa a mirar el cuerpo (CAM_BODY) desde donde estaba. */
    camera = inl_ObjFromHandle(((PlayerCtl *) obj->ctl)->hCamera);
    cam = camera->ctl;
    cam->mode = CAM_BODY;
    cam->offShift = 0;
    copyVec3(&camera->pos, &obj->pos);
    ctl = obj->ctl;
    /* Sin daño ni choques; fuera la mira, el arma fija y el sonido de caída, quieto y con gravedad. */
    obj->onUpdate = Player_UpdateDead;
    obj->onDamage = NULL;
    obj->onCollide = NULL;
    obj->onTouch = NULL;
    ctl->flags |= PL_DEAD_BODY;
    ctl->flags &= ~PL_AIMING;
    ctl->flags &= ~PL_SCOPE;
    ctl->flags &= ~PL_SCOPE_MASK;
    ctl->flags &= ~PL_SMOOTH_ZOOM;
    ctl->flags &= ~PL_MOUNTED;
    ctl->flags &= ~PL_FALL_SOUND;
    obj->flags |= OBJ_GRAVITY;
    obj->vel.x = 0;
    obj->vel.y = 0;
    obj->speed = 0;
    setVec3(&obj->spin, 0, 0, 0);
    obj->flags2 &= ~OBJ2_NO_FLOOR;
    ctl->ladderTop = 0;
    obj->flags |= OBJ_GRAVITY;
    /* Reaparece en 300 tics como mucho; animación de muerte del cuerpo, suelta su recogible y sus piezas de choque
       dejan de chocar (PART_OFF). */
    ctl->respawnTime = g_TickCount + 300;
    PlayerBody_StartDeath(obj, ctl);
    Player_DropPowerup(obj);
    Obj_SetPartKinds(obj, -1, PART_OFF, 0, 0);
    /* Marcador de los dos; los potenciadores del otro se paran mientras tanto. Grito de muerte (una de dos muestras)
       en la voz del jugador. */
    Player_ShowScore(obj, ctl);
    other = obj == g_pPlayerObj ? g_pPlayerObj2 : g_pPlayerObj;
    oc = other->ctl;
    if (oc->scoreShown != 0) {
        Player_ShowScore(other, oc);
    }
    Powerups_Pause(other);
    Sound_Play(ctl->pad + 4, inl_Rand(2) + 3, obj, 0x20000, 0, 0x8000, 0x1999, 0, 0, 0, 0);
    return 1;
}

/* Carga una matriz (rotación y traslación) en el GTE. El do/while pesa en el reparto de registros (research BC). */
#define GTE_SET_MATRIX(m) do { gte_SetRotMatrix(m); gte_SetTransMatrix(m); } while (0)

/* Desplazamiento del fotograma en los ejes del jugador (lateral, vertical y avance). */
void PlayerBody_LocalMotion(Obj *obj, PlayerCtl *ctl, s32 *x, s32 *y, s32 *z) {
    SVECTOR in;
    VECTOR out;
    VECTOR tr = {0, 0, 0, 0};
    MATRIX m;

    inl_PushMatrix();
    setVector(&in, (obj->pos.x - obj->prevPos.x) >> 16, 0, (obj->pos.z - obj->prevPos.z) >> 16);
    m.m[0][0] = m.m[1][1] = m.m[2][2] = 0x1000;
    m.m[0][1] = m.m[0][2] = m.m[1][0] = m.m[1][2] = m.m[2][0] = m.m[2][1] = 0;
    RotMatrixY(-obj->rot.y >> 16, &m);
    TransMatrix(&m, &tr);
    GTE_SET_MATRIX(&m);
    gte_ldv0(&in);
    gte_rtv0();
    gte_stlvnl(&out);
    *x = out.vx << 16;
    *z = out.vz << 16;
    *y = obj->pos.y - obj->prevPos.y;
    inl_PopMatrix();
}

INCLUDE_RODATA("asm/level2p/nonmatchings/player", s_PistolRounds);

/* Velocidad de la animación según su tipo: fija o proporcional al desplazamiento del fotograma en un eje del jugador
   (lateral, vertical o avance, de PlayerBody_LocalMotion) o a un giro extra del objeto. */
s32 PlayerBody_AnimSpeed(Obj *obj, PlayerCtl *ctl, BodyAnimDef *anim, s32 speed, s32 vert, s32 fwd) {
    s32 r;

    if (anim->fixedSpeed >= 0) {
        return anim->fixedSpeed;
    }
    /* La velocidad que la mueve: el lateral (`speed`), el vertical, el avance o uno de los tres giros extra del
       objeto; escalada, con 1/4 como mínimo y sin máximo (negativa, 1; parada, 0). */
    switch (anim->speedKind) {
    case 1:
        break;
    case 2:
        speed = vert;
        break;
    case 3:
        speed = fwd;
        break;
    case 4:
        speed = obj->spin.x;
        break;
    case 5:
        speed = obj->spin.y;
        break;
    case 6:
        speed = obj->spin.z;
        break;
    default:
        speed = 0;
        break;
    }
    if (speed == 0) {
        r = 0;
    } else {
        r = (((speed * ctl->bodySpeedFactors[anim->factorIdx]) >> 18) * anim->speedScale) >> 10;
        if (r < 0) {
            r = 0x10000;
        } else if (r < 0x4000) {
            r = 0x4000;
        }
    }
    return r;
}

/* Si la animación pedida (ctl->bodyAnim) no es la anterior (`prev`), toma sus datos de la tabla y devuelve 1. Fija la
   velocidad con el desplazamiento del fotograma en los ejes del jugador (avance, lateral y vertical). */
s32 PlayerBody_SetAnim(Obj *obj, PlayerCtl *ctl, s32 prev, PoseSel *out, s32 fwd, s32 side, s32 vert) {
    if (prev != ctl->bodyAnim) {
        ctl->bodyAnimFlags = g_BodyAnims[ctl->bodyAnim].flags;
        out->anim = g_BodyAnims[ctl->bodyAnim].anim;
        ctl->bodyAnimSpeed = PlayerBody_AnimSpeed(obj, ctl, &g_BodyAnims[ctl->bodyAnim], side, vert, fwd);
        return 1;
    }
    if (ctl->bodyAnimFlags & BODY_ENDED) {
        ctl->bodyAnimSpeed = 0;
    } else {
        ctl->bodyAnimSpeed = PlayerBody_AnimSpeed(obj, ctl, &g_BodyAnims[prev], side, vert, fwd);
    }
    return 0;
}

/* Animación de andar herido (PL_HURT) según la dirección dominante del avance y si va agachado; quieto, la de herido
   sin andar. */
void PlayerBody_PickHurtAnim(Obj *unused, PlayerCtl *ctl, s32 fwd, s32 side) {
    s32 s = 0;

    if (libc_labs(fwd) > 0x20000 || libc_labs(side) > 0x20000) {
        s = 1;
    }
    /* Por encima de 2 en un eje, la animación de esa dirección (adelante/atrás o derecha/izquierda, la del eje
       mayor). Las dos ramas de PL_HURT del final son iguales en el original. */
    if (s) {
        if (libc_labs(fwd) > libc_labs(side)) {
            if (ctl->flags & PL_CROUCHED) {
                if (fwd > 0x20000) {
                    ctl->bodyAnim = BANIM_HURT_CROUCH_FWD;
                } else {
                    ctl->bodyAnim = BANIM_HURT_CROUCH_BACK;
                }
            } else {
                if (fwd > 0x20000) {
                    ctl->bodyAnim = BANIM_HURT_FWD;
                } else {
                    ctl->bodyAnim = BANIM_HURT_BACK;
                }
            }
        } else {
            if (ctl->flags & PL_CROUCHED) {
                if (side > 0x20000) {
                    ctl->bodyAnim = BANIM_HURT_CROUCH_RIGHT;
                } else {
                    ctl->bodyAnim = BANIM_HURT_CROUCH_LEFT;
                }
            } else {
                if (side > 0x20000) {
                    ctl->bodyAnim = BANIM_HURT_RIGHT;
                } else {
                    ctl->bodyAnim = BANIM_HURT_LEFT;
                }
            }
        }
    } else if (ctl->flags & PL_CROUCHED) {
        if (ctl->flags & PL_HURT) {
            ctl->bodyAnim = BANIM_HURT_CROUCH;
        } else {
            ctl->bodyAnim = BANIM_HURT_CROUCH;
        }
    } else {
        ctl->bodyAnim = BANIM_HURT;
    }
}

/* Avanza el fotograma de la animación del cuerpo y la reinicia al cambiar o al acabar. */
void PlayerBody_Advance(Obj *unused, PlayerCtl *ctl, s32 reset, RenderObj *mdl, PoseSel *sel) {
    s16 f;

    ctl->bodyFrame += ctl->bodyAnimSpeed;
    f = ctl->bodyFrame >> 16;
    /* Dentro de la animación: avanza el fotograma y reduce la mezcla con la pose anterior. */
    if (f < ctl->bodyLastFrame && reset == 0) {
        if (sel->frame < f) {
            sel->frame = f;
            if (mdl->blend > 0) {
                mdl->blend--;
            }
        }
    /* Animación nueva: desde el fotograma 0 (salvo BODY_NO_RESTART), guarda la pose actual para mezclar 4
       fotogramas. */
    } else if (reset != 0) {
        if (!(ctl->bodyAnimFlags & BODY_NO_RESTART)) {
            ctl->bodyFrame = 0;
            sel->frame = 0;
            sel->blendFrame = 3;
        }
        ctl->bodyLastFrame = mdl->poseAnims[sel->anim]->numFrames - 1;
        if (mdl->skel != 0) {
            mdl->prevRootPos = mdl->rootPos;
            if (mdl->pose != NULL) {
                memcpy(mdl->prevPose, mdl->pose, mdl->numJoints * sizeof(Quat));
            }
        }
        mdl->blend = 4;
        mdl->blendFrameFix = -1;
    /* Pasado el final: se queda en el último fotograma (BODY_STAYS, marca BODY_ENDED) o vuelve a empezar conservando
       lo que sobró. */
    } else {
        ctl->bodyAnimFlags &= ~BODY_LOCKED;
        if (ctl->bodyAnimFlags & BODY_STAYS) {
            ctl->bodyFrame = ctl->bodyLastFrame << 16;
            sel->frame = ctl->bodyLastFrame;
            ctl->bodyAnimSpeed = 0;
            ctl->bodyAnimFlags |= BODY_ENDED;
        } else {
            ctl->bodyFrame -= sel->frame << 16;
            f = ctl->bodyFrame >> 16;
            if (ctl->bodyLastFrame < f) {
                f = ctl->bodyLastFrame;
            }
            sel->frame = f;
            sel->blendFrame = 3;
        }
    }
    /* Raíz del esqueleto en el fotograma actual. */
    mdl->rootPos.vx = mdl->poseAnims[sel->anim]->frames[sel->frame].root.x;
    mdl->rootPos.vy = mdl->poseAnims[sel->anim]->frames[sel->frame].root.y;
    mdl->rootPos.vz = mdl->poseAnims[sel->anim]->frames[sel->frame].root.z;
}

/* Arranca la animación de muerte del cuerpo visible. Tras un golpe fuerte (PL_HURT_HARD, de cualquier fuente), la
 * dirección del golpe elige la caída: derribado hacia delante o atrás, o lanzado con empujón; si no, una de las
 * muertes de pie. */
void PlayerBody_StartDeath(Obj *obj, PlayerCtl *ctl) {
    s32 x;
    s32 y;
    s32 z;
    s32 prev;
    RenderObj *mdl = &ctl->body;
    PoseSel *sel = &ctl->body.sel[0];

    ctl->flags |= PL_DEATH_FADE_OUT;
    PlayerBody_LocalMotion(obj, ctl, &x, &y, &z);
    prev = ctl->bodyAnim;
    /* Golpe fuerte: el origen del golpe (hitFrom) pasado a los ejes del jugador decide la caída. Si está más de 150 por
       encima de la cabeza, derribado hacia delante o hacia atrás; si no, lanzado lejos de él (y hacia arriba) con un
       impulso que crece cuanto más cerca (1000 - distancia), un cuarto de alto con el potenciador de aire. El original
       solo saca la matriz guardada de la pila de la GTE en el caso del lanzado: el derribado deja una entrada de más en
       g_GteSaveStack. */
    if (ctl->flags & PL_HURT_HARD) {
        s32 front;
        VECTOR out;
        VECTOR tr;
        MATRIX m;
        SVECTOR in;

        memset(&tr, 0, sizeof(tr));
        inl_PushMatrix();
        in.vx = (obj->pos.x - ctl->hitFrom.x) >> 16;
        in.vy = (obj->pos.y - ctl->hitFrom.y - obj->height - 0x960000) >> 16;
        in.vz = (obj->pos.z - ctl->hitFrom.z) >> 16;
        m.m[0][0] = m.m[1][1] = m.m[2][2] = 0x1000;
        m.m[0][1] = m.m[0][2] = m.m[1][0] = m.m[1][2] = m.m[2][0] = m.m[2][1] = 0;
        RotMatrixY(-obj->rot.y >> 16, &m);
        TransMatrix(&m, &tr);
        gte_SetRotMatrix(&m);
        gte_SetTransMatrix(&m);
        gte_ldv0(&in);
        gte_rtv0();
        gte_stlvnl(&out);
        front = out.vz > 0;
        if (out.vy > 0) {
            if (front) {
                ctl->bodyAnim = BANIM_DOWN_FWD;
            } else {
                ctl->bodyAnim = BANIM_DOWN_BACK;
            }
        } else {
            s32 d;

            if (front) {
                ctl->bodyAnim = BANIM_BLOWN_FWD;
            } else {
                ctl->bodyAnim = BANIM_BLOWN_BACK;
            }
            Obj_LeaveGround(obj);
            d = 1000 - inl_Min(inl_DistV(&out), 1000);
            obj->vel.x = (d * out.vx) << 3;
            obj->speed = (d * out.vz) << 3;
            obj->vel.y = (d * out.vy) << 3;
            if (ctl->powerFlags & POWER_BIT(POWER_AIR)) {
                Sound_Play(0, SND0_AIR, obj, 0x20000, 0, 0x8000, 0x1999, 0, 0, 0, 0);
                obj->vel.y >>= 2;
            }
            inl_PopMatrix();
        }
    } else {
        /* Muerte normal: una de las tres de pie, casi por igual. */
        switch (rand() & 0x1F) {
        case 0 ... 9:
        case 30:
            ctl->bodyAnim = BANIM_DIE_1;
            break;
        case 10 ... 19:
        case 31:
            ctl->bodyAnim = BANIM_DIE_2;
            break;
        case 20 ... 29:
            ctl->bodyAnim = BANIM_DIE_3;
            break;
        }
    }
    PlayerBody_Advance(obj, ctl, PlayerBody_SetAnim(obj, ctl, prev, sel, z, x, y), mdl, sel);
}

/* Animación del cuerpo visible mientras el jugador está muerto. */
void PlayerBody_UpdateDead(Obj *obj, PlayerCtl *ctl) {
    s16 frame;
    s32 r;
    s32 imp = 0;
    RenderObj *mdl = &ctl->body;
    s32 k = ctl->bodyAnim;
    PoseSel *sel = &mdl->sel[0];

    /* Al tocar el suelo: el lanzado (o el que chocó con una pared) pasa a derribado con golpe fuerte; las muertes de
       pie suenan al llegar al fotograma en que el cuerpo cae. */
    if (obj->onGround != 0) {
        switch (k) {
        case BANIM_BLOWN_FWD:
        case BANIM_BLOWN_BACK_WALL:
        case BANIM_BLOWN_BACK_WALL_END:
            imp = 0x20000;
            ctl->bodyAnim = BANIM_DOWN_FWD;
            obj->vel.x = 0;
            obj->speed = 0;
            break;
        case BANIM_BLOWN_BACK:
        case BANIM_BLOWN_FWD_WALL:
        case BANIM_BLOWN_FWD_WALL_END:
            imp = 0x20000;
            ctl->bodyAnim = BANIM_DOWN_BACK;
            obj->vel.x = 0;
            obj->speed = 0;
            break;
        case BANIM_DIE_1:
            if (!(ctl->flags & PL_FALL_SOUND) && sel->frame >= 0x31) {
                imp = 0x10000;
            }
            break;
        case BANIM_DIE_2:
            if (!(ctl->flags & PL_FALL_SOUND) && sel->frame >= 0x3C) {
                imp = 0x10000;
            }
            break;
        case BANIM_DIE_3:
            if (!(ctl->flags & PL_FALL_SOUND) && sel->frame >= 0x17) {
                imp = 0x10000;
            }
            break;
        }
    /* En el aire, lanzado contra una pared (ST_HIT_WALL: Obj_Move o el plano de pared de una caja, Obj_Collide) o con
       ST_SNAP_FLOOR (en C solo lo enciende una orden de animación, AnimCmd_StateTo): la animación de pared, con
       golpe. Al acabarla, su final (sel->anim 0x27/0x28 son las de pared). */
    } else if ((obj->state & (ST_HIT_WALL | ST_SNAP_FLOOR)) && (u32) (k - BANIM_BLOWN_BACK) < 2) {
        if (k == BANIM_BLOWN_FWD) {
            imp = 0x20000;
            ctl->bodyAnim = BANIM_BLOWN_FWD_WALL;
        } else {
            imp = 0x20000;
            ctl->bodyAnim = BANIM_BLOWN_BACK_WALL;
        }
        obj->vel.x = 0;
        obj->speed = 0;
    } else if (ctl->bodyAnimFlags & BODY_ENDED) {
        if (sel->anim == 0x28) {
            ctl->bodyAnim = BANIM_BLOWN_FWD_WALL_END;
        } else if (sel->anim == 0x27) {
            ctl->bodyAnim = BANIM_BLOWN_BACK_WALL_END;
        }
    }
    /* Sonido de la caída: en las muertes de pie, una sola vez (PL_FALL_SOUND); el lanzado contra una pared suena al
       chocar y otra vez al caer. */
    if (imp > 0) {
        Sound_Play(0, inl_Rand(2) + SND0_FALL_A, obj, imp, 0, 0x8000, 0x3333, 0, 0, 0, 0);
        ctl->flags |= PL_FALL_SOUND;
    }
    /* Avanza la animación y suma al movimiento del objeto el de la raíz en cada fotograma pasado (dando la vuelta al
       acabar). */
    r = PlayerBody_SetAnim(obj, ctl, k, sel, 0, 0, 0);
    frame = sel->frame;
    PlayerBody_Advance(obj, ctl, r, mdl, sel);
    if (r == 0) {
        for (; sel->frame < frame; obj->move.z += mdl->poseAnims[sel->anim]->frames[frame].root.z << 11) {
            frame++;
            if (frame > ctl->bodyLastFrame) {
                frame = 0;
            }
            obj->move.x += mdl->poseAnims[sel->anim]->frames[frame].root.x << 11;
            obj->move.y += mdl->poseAnims[sel->anim]->frames[frame].root.y << 11;
        }
        while (frame < sel->frame) {
            frame++;
            obj->move.x += mdl->poseAnims[sel->anim]->frames[frame].root.x << 11;
            obj->move.y += mdl->poseAnims[sel->anim]->frames[frame].root.y << 11;
            obj->move.z += mdl->poseAnims[sel->anim]->frames[frame].root.z << 11;
        }
    }
    ctl->bodyMarkFrame = sel->frame;
    ctl->bodyMarkPos = obj->pos;
}

/* Elige la animación del cuerpo visible del jugador según su estado (escalera, salto, caída, giro, agachado, andar) y la avanza. */
void PlayerBody_Update(Obj *obj, PlayerCtl *ctl) {
    s32 x;
    s32 y;
    s32 z;
    s32 prev;
    s32 r = 0;
    RenderObj *mdl = &ctl->body;
    PoseSel *sel = &ctl->body.sel[0];

    if (!(ctl->bodyAnimFlags & BODY_LOCKED)) {
        PlayerBody_LocalMotion(obj, ctl, &x, &y, &z);
        prev = ctl->bodyAnim;
        if (ctl->flags & PL_TAUNT_MASK) {
            ctl->bodyAnim = ((u32) (ctl->flags & PL_TAUNT_MASK) >> PL_TAUNT_SHIFT) + BANIM_TAUNT_BASE;
            ctl->flags = ctl->flags & ~PL_TAUNT_MASK;
        } else if (ctl->ladderTop != 0) {
            if (y > 0) {
                ctl->bodyAnim = BANIM_LADDER_DOWN;
            } else {
                ctl->bodyAnim = BANIM_LADDER_UP;
            }
        } else if (obj->onGround == 0) {
            if (ctl->wasOnGround != 0 && obj->vel.y < 0) {
                ctl->bodyAnim = BANIM_JUMP;
            } else {
                ctl->bodyAnim = BANIM_FALL;
            }
        } else if (ctl->wasOnGround == 0) {
            ctl->bodyAnim = BANIM_LAND;
        } else if (ctl->flags & (PL_HURT | PL_HURT_HARD)) {
            PlayerBody_PickHurtAnim(obj, ctl, z, x);
        } else if (ctl->flags & PL_HOLSTERING) {
            if (ctl->flags & PL_CROUCHED) {
                ctl->bodyAnim = BANIM_CROUCH_HOLSTER;
            } else {
                ctl->bodyAnim = BANIM_HOLSTER;
            }
        } else {
            s32 t = 0;

            /* Si se mueve más de 2 por fotograma, andar en la dirección dominante; si no, girar o quieto. */
            if (libc_labs(z) > 0x20000 || libc_labs(x) > 0x20000) {
                t = 1;
            }
            if (t) {
                t = libc_labs(z);
                if (libc_labs(x) < t) {
                    if (ctl->flags & PL_CROUCHED) {
                        if (z > 0x20000) {
                            ctl->bodyAnim = BANIM_CROUCH_FWD;
                        } else {
                            ctl->bodyAnim = BANIM_CROUCH_BACK;
                        }
                    } else if (z > 0x20000) {
                        ctl->bodyAnim = BANIM_FWD;
                    } else {
                        ctl->bodyAnim = BANIM_BACK;
                    }
                } else if (ctl->flags & PL_CROUCHED) {
                    if (x > 0x20000) {
                        ctl->bodyAnim = BANIM_CROUCH_RIGHT;
                    } else {
                        ctl->bodyAnim = BANIM_CROUCH_LEFT;
                    }
                } else if (x > 0x20000) {
                    ctl->bodyAnim = BANIM_RIGHT;
                } else {
                    ctl->bodyAnim = BANIM_LEFT;
                }
            } else if (obj->spin.y > 0x10000) {
                if (ctl->flags & PL_CROUCHED) {
                    ctl->bodyAnim = BANIM_CROUCH_TURN_POS;
                } else {
                    ctl->bodyAnim = BANIM_TURN_POS;
                }
            } else if (obj->spin.y < -0x10000) {
                if (ctl->flags & PL_CROUCHED) {
                    ctl->bodyAnim = BANIM_CROUCH_TURN_NEG;
                } else {
                    ctl->bodyAnim = BANIM_TURN_NEG;
                }
            } else if (ctl->flags & PL_CROUCHED) {
                ctl->bodyAnim = BANIM_CROUCH;
            } else {
                ctl->bodyAnim = BANIM_IDLE;
            }
        }
        r = PlayerBody_SetAnim(obj, ctl, prev, sel, z, x, y);
    } else if (ctl->bodyAnimFlags & BODY_NO_RESTART) {
        /* Animación bloqueada que admite cambiar a andar (BODY_NO_RESTART): la de andar con daño. */
        PlayerBody_LocalMotion(obj, ctl, &x, &y, &z);
        prev = ctl->bodyAnim;
        PlayerBody_PickHurtAnim(obj, ctl, z, x);
        r = PlayerBody_SetAnim(obj, ctl, prev, sel, z, x, y);
    }
    PlayerBody_Advance(obj, ctl, r, mdl, sel);
    /* Recuerda el fotograma y la posición en cada cambio. */
    if (r != 0 || ctl->bodyMarkFrame != sel->frame) {
        ctl->bodyMarkFrame = sel->frame;
        ctl->bodyMarkPos = obj->pos;
    }
}

INCLUDE_RODATA("asm/level2p/nonmatchings/player", s_SwitchedToDigitalMode);
INCLUDE_RODATA("asm/level2p/nonmatchings/player", s_SwitchedToAnalogMode);

extern char s_SwitchedToDigitalMode[];
extern char s_SwitchedToAnalogMode[];

/* Combinación que suelta el recogible: L1, L2, R1, R2, triángulo y arriba a la vez. */
#define DROP_COMBO (PAD_L2 | PAD_R2 | PAD_L1 | PAD_R1 | PAD_TRIANGLE | PAD_UP)

/* Al empezar (Player_Init) y mientras el tipo de mando no sea el de las opciones aplicadas (padType): aplica sus
 * opciones (esquema de control 0-4, o el 5 si el mando es digital, inversión, ZOOM AIM y FAST AIM) y deja una espera de
 * 30 fotogramas, que Player_Init borra y que solo corre en el cambio de mando siguiente (durante esos 30 pone a cero
 * velocidad y avance al empezar el fotograma, antes de volver a aplicarlas). Quita PL_PITCH_LOCK y vuelve a poner la
 * postura (de pie y, si lo estaba, agachado). La combinación DROP_COMBO suelta un recogible (Player_DropPowerup), para
 * el propio jugador. */
void PlayerApplyOptions(Obj *obj, PlayerCtl *ctl, s32 pad) {
    u32 scheme;
    s32 crouch;
    s32 invert;
    s32 zoomAim;
    s32 slowAim;

    if (((g_PadButtons[pad] & DROP_COMBO) ^ DROP_COMBO) == 0) {
        g_pDropOwner = (obj == g_pPlayerObj) ? g_pPlayerObj2 : g_pPlayerObj;
        Player_DropPowerup(obj);
    }
    if (ctl->optionsWait != 0) {
        setVec3(&obj->vel, 0, 0, 0);
        obj->speed = 0;
        ctl->optionsWait--;
        return;
    }
    ctl->padType = g_PadAnalog[pad];
    if (pad != 0) {
        scheme = g_GameOpts.p2Config;
        invert = g_GameOpts.p2InvertY;
        slowAim = g_GameOpts.p2FastAim == 0;
        zoomAim = g_GameOpts.p2ZoomAim;
    } else {
        scheme = g_GameOpts.p1Config;
        invert = g_GameOpts.p1InvertY;
        slowAim = g_GameOpts.p1FastAim == 0;
        zoomAim = g_GameOpts.p1ZoomAim;
    }
    if (zoomAim != 0) {
        ctl->crossRangeX = 0xD0;
        ctl->crossRangeY = VIEW_H2(0x56, 0x2B);
        ctl->flags |= PL_ZOOM_AIM;
    } else {
        ctl->crossRangeX = 0x40;
        ctl->crossRangeY = VIEW_H2(0x1E, 0xF);
        ctl->flags &= ~PL_ZOOM_AIM;
    }
    if (slowAim) {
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
    if (ctl->padType == 0) {
        CtlLoadScheme(pad, 5, invert);
        CtlAxisDefaultCalibrationAll(pad);
        ctl->ctlScheme = 5;
        ctl->ctlInvert = invert;
        printf(s_SwitchedToDigitalMode);
        ctl->optionsWait = 0x1E;
        ctl->flags &= ~PL_PITCH_LOCK;
    } else {
        CtlLoadScheme(pad, scheme, invert);
        CtlAxisDefaultCalibrationAll(pad);
        ctl->ctlScheme = scheme;
        ctl->ctlInvert = invert;
        printf(s_SwitchedToAnalogMode);
        ctl->optionsWait = 0x1E;
        ctl->flags &= ~PL_PITCH_LOCK;
    }
    crouch = (((u32) ctl->flags) >> 1) & 1;
    Player_SetStanding(obj, pad);
    if (crouch) {
        Player_SetCrouching(obj, pad);
    }
}

/* Siguiente ranura ocupada después de la actual (`slot`), dando la vuelta; -1 si no hay. */
s32 Player_NextSlot(Obj *obj) {
    PlayerCtl *ctl = obj->ctl;
    u8 cur = ctl->slot;
    s8 i = cur + 1;

    if (i >= NSLOTS(ctl)) {
        i = 0;
    }
    while (i != (s8)cur) {
        if (ctl->ammo[i] != -1) {
            return i;
        }
        i++;
        if (i >= NSLOTS(ctl)) {
            i = 0;
        }
    }
    return -1;
}

extern char s_PlayerHasFallenTooFarSuicide;

/* onUpdate del jugador subido a un arma fija (`hMount`): lo coloca detrás de ella y lo suelta con la acción 5. No se
   alcanza: en LEVEL2P no hay armas fijas (ver Player_OnDamage). */
void Player_UpdateMounted(Obj *obj) {
    Obj *cameraObj;
    Obj *mount;
    CameraCtl *cam;
    s32 hurtAccum;
    s32 ladderTop2;
    u8 port;
    PlayerCtl *ctl;

    ctl = obj->ctl;
    cameraObj = inl_ObjFromHandle(ctl->hCamera);
    port = ctl->pad;
    cam = cameraObj->ctl;
    if ((ctl->padType) != g_PadAnalog[port]) {
        PlayerApplyOptions(obj, ctl, port);
    }
    /* Como en LEVEL: caída por debajo de 5000, muerte; arma desaparecida, baja; acción, la suelta (y baja del todo
       el fotograma siguiente); si no, 150 detrás del arma mirando hacia donde ella. */
    if (obj->pos.y > 0x13880000) {
        Obj_Hurt(obj, 0x27100000, NULL, -1);
        printf(&s_PlayerHasFallenTooFarSuicide);
    }
    if (obj->state & ST_DIED) {
        Player_StartDeath(obj, port, ctl->lastHitBy);
    } else {
        s32 *hMount3 = &ctl->hMount;

        if (Handle_IsStale(hMount3) != 0) {
            ctl->flags = (ctl->flags & ~PL_MOUNTED);
            obj->onUpdate = Player_Update;
            Camera_ResetOffsets(cam);
            ctl->dismountStamp = obj->updateStamp;
            obj->flags = ((obj->flags & ~OBJ_FROZEN) | OBJ_GRAVITY);
            obj->flags2 = (obj->flags2 & ~(OBJ2_NO_WALLS | OBJ2_NO_FLOOR));
            obj->pos = ctl->mountSavedPos;
        } else if (CtlActionPressed(port, CTL_ACTION) != 0) {
            if (Handle_IsStale(hMount3) == 0) {
                s32 hMount = ctl->hMount;
                Obj *gun = NULL;

                if (hMount != 0) {
                    gun = g_ObjectTable[hMount & 0xFFFF];
                }
                gun->request |= REQ_GUN_RELEASED;
            }
            Handle_Set(&ctl->hMount, NULL);
            ctl->dismountStamp = obj->updateStamp;
            obj->flags = ((obj->flags & ~OBJ_FROZEN) | OBJ_GRAVITY);
            obj->flags2 = (obj->flags2 & ~(OBJ2_NO_WALLS | OBJ2_NO_FLOOR));
            obj->pos = ctl->mountSavedPos;
        } else {
            s32 hMount2 = ctl->hMount;
            SVECTOR n;

            mount = inl_ObjFromHandle(hMount2);
            mount->request |= REQ_GUN_TAKEN;
            obj->flags = ((obj->flags | OBJ_FROZEN) & ~OBJ_GRAVITY);
            obj->flags2 |= OBJ2_NO_WALLS | OBJ2_NO_FLOOR;
            setVector(&n, mount->m.m[0][2], mount->m.m[1][2], mount->m.m[2][2]);
            obj->rot.y = mount->rot.y;
            ctl->yaw = mount->rot.y;
            obj->pos.x = (mount->pos.x + (((-n.vx * 0x4B) >> 0xB) << 0x10));
            obj->pos.y = (obj->floorY + (((-n.vy * 0x9B) >> 0xC) << 0x10));
            obj->pos.z = (mount->pos.z + (((-n.vz * 0x4B) >> 0xB) << 0x10));
        }
    }
    /* El final de Player_Update: animación, escalera, suelo, banderas de un fotograma, el daño acumulado que se va a
       la mitad y los potenciadores. */
    Obj_CheckAnimTriggers(obj);
    if (obj->side < 0) {
        obj->side = 1;
        obj->sidePrev = 1;
        obj->rot.y = (obj->rot.y + 0x08000000);
    }
    Obj_UpdateAnim(obj);
    ladderTop2 = ctl->ladderTop;
    ctl->flagsPrev = ctl->flags;
    if (ladderTop2 != 0) {
        ctl->ladderTopPrev = ladderTop2;
        ctl->ladderTop = 0;
    } else if (ctl->ladderTopPrev != 0) {
        obj->vel.y = 0;
        ctl->ladderTopPrev = 0;
    }
    ctl->wasOnGround = obj->onGround;
    hurtAccum = ctl->hurtAccum;
    ctl->flags = (ctl->flags & ~(PL_HOLSTERING | PL_HURT | PL_HURT_HARD));
    if (hurtAccum > 0) {
        ctl->hurtAccum = (hurtAccum >> 1);
    }
    Powerups_Update(obj, 0);
}

/* El mando `pad` acaba de pulsar alguno de los botones de `mask`. */
static inline s32 inl_PadPressed(s32 pad, s32 mask) {
    return (g_PadButtons[pad] & mask) && !(g_PadPrevButtons[pad] & mask);
}

/* onUpdate del jugador: opciones si cambió el mando y caída mortal; muerto, Player_StartDeath; vivo, mira y zum, modo de
   control, marcador, cambio de arma, acción (disparadores, burla, transporte, recarga), retroceso, disparo, salto,
   agacharse y altura de los ojos, mando (Player_Control), recarga sola, piezas en PART_SPENT 4 fotogramas
   (spentTimer), empujón, zum y cuerpo visible; al final, vivo o muerto, animación, escalera, banderas y potenciadores. */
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
        Player_StartDeath(obj, pad, ctl->lastHitBy);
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
        if (inl_PadPressed(pad, 0x100)) {
            if (ctl->scoreShown != 0) {
                Player_HideScore(obj, ctl);
            } else {
                Player_ShowScore(obj, ctl);
            }
        } else if (ctl->scoreShown != 0 && g_MatchTimeLimit != -1 && ((u8) g_TickCount) == 0) {
            Player_ShowScore(obj, ctl);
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
            slotWeapons = SLOTS(ctl);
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
            u8 k = SLOTS(ctl)[w];

            if ((k == WPN_GRENADE || k == WPN_GERMAN_GRENADE) && ctl->clip[w] == 0 && ctl->ammo[w] == 0) {
                ctl->slot = Player_NextSlot(obj);
                Player_SelectWeapon(obj);
            }
        }
        if (CtlActionPressed(pad, CTL_ACTION) != 0) {
            s8 w = ctl->slot;

            if (ctl->clip[w] == g_Weapons[ctl->weapon].clipSize ||
                ctl->ammo[w] < g_Weapons[ctl->weapon].clipSize) {
                if (ctl->flags & PL_CAN_TAUNT) {
                    Player_Taunt(obj, ctl);
                } else if (g_MatchOver != 0) {
                    Obj *other = g_pPlayerObj;

                    if (obj == other) {
                        other = g_pPlayerObj2;
                    }
                    if (((PlayerCtl *) other->ctl)->kills < ctl->kills) {
                        Player_Taunt(obj, ctl);
                    }
                }
            }
            if (ctl->powerFlags & POWER_BIT(POWER_BLINK)) {
                Sound_Play(0, SND0_BLINK, obj, 0x10000, 0, 0x8000, 0x1999, 0, 0, 0, 0);
                Player_PickSpawnPoint(obj);
            }
            Obj_NotifyTriggers(obj);
            if (ctl->switching == 0 && !(g_Weapons[SLOTS(ctl)[ctl->slot]].flags & WEAPON_NO_CLIP) &&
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
                        ctl->armFrame = 0;
                        ctl->armFrameGoal = 0x18;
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
            if (ctl->powerFlags & POWER_BIT(POWER_AIR)) {
                Sound_Play(0, SND0_AIR, obj, 0x20000, 0, 0x8000, 0x1999, 0, 0, 0, 0);
                obj->vel.y >>= 2;
            }
        }
        cam = inl_ObjFromHandle(((PlayerCtl *) obj->ctl)->hCamera)->ctl;
        /* Agacharse (CTL_CROUCH alterna): al agacharse, la altura del ojo, con la rama de pie que el original
           conserva aunque es inalcanzable tras poner el bit; si ya lo estaba, se levanta salvo con OBJ2_CROUCHED. */
        if (CtlActionPressed(pad, CTL_CROUCH) != 0) {
            if (!(ctl->flags & PL_CROUCHED)) {
                ctl->flags |= PL_CROUCHED;
                if (ctl->flags & PL_CROUCHED) {
                    ctl->eyeHeightGoal = -0x96;
                } else {
                    ctl->eyeHeightGoal = -0xF0;
                }
            } else if (!(obj->flags2 & OBJ2_CROUCHED)) {
                Player_SetStanding(obj, pad);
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
                Player_SetCrouching(obj, pad);
            }
        } else if ((ctl->flags & PL_CROUCHED) && Handle_IsStale(&obj->hParent) != 0) {
            obj->height = 0x960000;
            obj->boundLocal.vy = 0;
        }
        if (ctl->ladderTop != 0 && (ctl->flags & PL_CROUCHED)) {
            Player_SetStanding(obj, pad);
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

            if (!(g_Weapons[SLOTS(ctl)[w]].flags & WEAPON_NO_CLIP) && ctl->clip[w] == 0 && ctl->fireWait <= 0 &&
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
        PlayerBody_Update(obj, ctl);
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
    if (ctl->hurtAccum > 0) {
        ctl->hurtAccum >>= 1;
    }
    Powerups_Update(obj, 0);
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
        } else if (!(g_Weapons[SLOTS(ctl)[ctl->slot]].flags & WEAPON_NO_CLIP)) {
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
    u8 *end;
    s32 x;
    POLY_F4 *f4;
    LINE_F2 *line;
    u32 w;
    s16 i;
    ObjDef *mdl = ((PlayerCtl *) obj->ctl)->scopeDef;
    u32 *tris = mdl->trisColored;
    SVECTOR *vtx = mdl->verts;
    u32 *col = mdl->colors;
    u32 *ot = g_DrawCtx.ot;
    s32 n = *tris;
    u32 *pw = tris + 1;
    POLY_G3 *prim = Prim_Begin(g_DrawCtx.bufIdx, &end);

    /* Sin sitio en el búfer de primitivas para todos los triángulos y 0x1C bytes más (un POLY_G3), no se dibuja; ese
       margen no cubre los 80 bytes de los dos rectángulos y las dos líneas que se añaden después. */
    end -= 0x1C;
    if (end < (u8 *) (prim + n)) {
        return;
    }
    /* Matriz fija: la primera palabra se escribe dos veces (vale 0x800); con media pantalla de alto, escala 1/2 en X
       y 1/4 en Y, la máscara a 0xC9 y distancia de proyección 400. */
    MTX_W(&m, 0) = 0x1000;
    MTX_W(&m, 2) = 0x400;
    MTX_W(&m, 0) = 0x800;
    MTX_W(&m, 1) = 0;
    MTX_W(&m, 3) = 0;
    MTX_W(&m, 4) = 0x1000;
    m.t[0] = 0;
    m.t[1] = 0;
    m.t[2] = 0xC9;
#ifdef PORT
    /* Pantalla propia: la vista es de pantalla completa y la máscara va como en LEVEL (escala 1 en X, 0x780 en Y). */
    if (port_fullview()) {
        MTX_W(&m, 0) = 0x1000;
        MTX_W(&m, 2) = 0x780;
    }
#endif
    gte_SetRotMatrix(&m);
    gte_SetTransMatrix(&m);
    gte_SetGeomScreen(400);
    w = *pw;
    gte_ldv3(&vtx[w & 0x3FF], &vtx[(w >> 10) & 0x3FF], &vtx[(w >> 20) & 0x3FF]);
    /* Los triángulos, como en LEVEL: el siguiente se carga en la GTE mientras se escribe el actual. */
    while (n > 0 && (u8 *) prim < end) {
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
    gte_SetGeomScreen(g_DrawCtx.projDist);
#ifdef PORT
    /* Pantalla propia: la máscara ya cubre la pantalla, como en LEVEL; sin rectángulos ni cruz. */
    if (port_fullview()) {
        Prim_End(prim);
        return;
    }
#endif
    /* Dos rectángulos oscuros tapan los lados que la máscara no cubre (0-0x80 y 0x180-0x200) y dos líneas grises
       forman la cruz en el centro de la mitad de pantalla. */
    x = 0;
    f4 = (POLY_F4 *) prim;
    for (i = 0; i < 2; i++) {
        setPolyF4(f4);
        setRGB0(f4, 0xC, 4, 0);
        setXY4(f4, x, 0, x + 0x80, 0, x, 0x78, x + 0x80, 0x78);
        addPrim(ot + 1, f4);
        f4++;
        x += 0x180;
    }
    line = (LINE_F2 *) f4;
    setLineF2(line);
    setRGB0(line, 0x80, 0x80, 0x80);
    setXY2(line, 0x100, 0, 0x100, 0x78);
    addPrim(ot + 1, line);
    line++;
    setLineF2(line);
    setRGB0(line, 0x80, 0x80, 0x80);
    setXY2(line, 0x80, 0x3C, 0x180, 0x3C);
    addPrim(ot + 1, line);
    line++;
    Prim_End(line);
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

/* onDraw del jugador: el cuerpo visible para el otro jugador; para el que mira, el arma en primera persona y la mira. */
void Player_Draw(Obj *obj, DrawCtx *ctx) {
    PlayerCtl *ctl = obj->ctl;

    /* El jugador que no mira: su cuerpo visible con la matriz del cuerpo, en dos pasadas con el arma entre medias. */
    if (obj != g_pViewPlayer) {
        MATRIX save;

        inl_CopyMatrix((s32 *) &obj->m, (s32 *) &save);
        inl_CopyMatrix((s32 *) &ctl->bodyMtx, (s32 *) &obj->m);
        ctl->body.zMax |= ZMAX_TWO_PASS;
        ctl->body.flags &= ~RENDER_OT_CLEARED;
        Obj_DefaultDraw(obj, ctx);
        Attachment_Place(obj, &ctl->body, &ctl->bodyWeapon, ctl->bodyWeapon.joint);
        Attachment_Draw(&ctl->bodyWeapon, ctx);
        RenderObj_DrawSkinnedTwoPass(&ctl->body, (s32) ctx->ot, ctx->bufIdx, 0);
        inl_CopyMatrix((s32 *) &save, (s32 *) &obj->m);
    /* El que mira: el arma en primera persona y su fogonazo (sin zum ni fundido de muerte), y la mira o el visor. */
    } else {
        if (ctl->zoom == 400 && !(ctl->flags & PL_DEATH_FADE_OUT)) {
            Obj_DefaultDraw(obj, ctx);
            Flash_Draw(&ctl->flash, ctx);
        }
        if (ctl->flags & PL_SCOPE_MASK) {
            Player_DrawScope(obj);
        } else {
            WeaponDef *defs = g_Weapons;
            WeaponDef *wdef = &defs[ctl->weapon];

            Player_DrawCrosshair(obj, wdef->rearJoint, wdef->tipJoint);
        }
    }
}

/* onDelete del jugador. */
void Player_OnDelete(Obj *obj) {
    ObjectDeleteHandler(obj);
}

INCLUDE_RODATA("asm/level2p/nonmatchings/player", s_PlayerHasFallenTooFarSuicide);
INCLUDE_RODATA("asm/level2p/nonmatchings/player", s_UsingAnalog2ForPlayer1);
INCLUDE_RODATA("asm/level2p/nonmatchings/player", s_UsingAnalog3ForPlayer1);
INCLUDE_RODATA("asm/level2p/nonmatchings/player", s_UsingAnalog4ForPlayer1);
INCLUDE_RODATA("asm/level2p/nonmatchings/player", s_UsingAnalog5ForPlayer1);
INCLUDE_RODATA("asm/level2p/nonmatchings/player", s_UsingAnalog1ForPlayer1);
INCLUDE_RODATA("asm/level2p/nonmatchings/player", s_YAxisInverted);
INCLUDE_RODATA("asm/level2p/nonmatchings/player", s_YAxisNormal);
INCLUDE_RODATA("asm/level2p/nonmatchings/player", s_UsingAnalog2ForPlayer2);
INCLUDE_RODATA("asm/level2p/nonmatchings/player", s_UsingAnalog3ForPlayer2);
INCLUDE_RODATA("asm/level2p/nonmatchings/player", s_UsingAnalog4ForPlayer2);
INCLUDE_RODATA("asm/level2p/nonmatchings/player", s_UsingAnalog5ForPlayer2);
INCLUDE_RODATA("asm/level2p/nonmatchings/player", s_UsingAnalog1ForPlayer2);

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

/* Altura del punto al que mira la cámara (lookGoal.y) según el cabeceo del jugador; además deja la distancia a la que
   se subdividen los triángulos del TSP en 0xFA (g_TspNearZ) y sus niveles en 1 (g_TspSubdiv). */
void Player_AimCamera(Obj *unused, PlayerCtl *ctl, CameraCtl *cam) {
    s32 m;
    s32 d;
    s32 v;
    s32 a = cam->lookGoal.x >> 16;
    s32 b = cam->lookGoal.z >> 16;
    s32 ang = ctl->pitch >> 16;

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
    d = a + b - (m >> 1);
    v = (-(d * rsin(ang)) / rcos(ang) + cam->lookHeight) << 16;
    g_TspNearZ = 0xFA;
    cam->lookGoal.y = v;
    g_TspSubdiv = 1;
}

/* Cabeceo del jugador a 0 (con el desvío de la mira y su desfase) y la cámara a esa altura. */
static __inline__ void inl_ResetPlayer(Obj *obj, PlayerCtl *ctl, CameraCtl *cam) {
    obj->rot.x = 0;
    ctl->pitch = 0;
    ctl->aimPitch = 0;
    ctl->pitchOff = 0;
    Player_AimCamera(obj, ctl, cam);
}

/* Vuelve el jugador a su estado inicial: banderas (conserva las de la mira), primera ranura, de pie (con `full`,
   también los ejes del mando), retroceso, radios de colisión, cámara y potenciadores; fuera el marcador. */
void Player_Reset(Obj *obj, s32 full) {
    Obj *cameraObj;
    s32 keptFlags;
    Obj *rival;
    PlayerCtl *ctl;

    ctl = obj->ctl;
    /* Banderas de jugador (flags2 se escribe dos veces: vale la del jugador 1 o 2), postura de pie y estado de
       disparo a cero; de las banderas del jugador solo se quedan las dos opciones de la mira. */
    obj->flags = OBJ_PLAYER | OBJ_COLLIDES | OBJ_GRAVITY;
    obj->flags2 = 0x20000;
    if (ctl->pad == 0) {
        obj->flags2 = OBJ2_PLAYER1 | OBJ2_DISARMS;
    } else {
        obj->flags2 = OBJ2_PLAYER2 | OBJ2_DISARMS;
    }
    ctl->wasOnGround = 1;
    ctl->slot = 0;
    keptFlags = ctl->flags & (PL_SLOW_AIM | PL_ZOOM_AIM);
    ctl->flags = keptFlags;
    ctl->flagsPrev = keptFlags;
    ctl->fireDelay = g_Weapons[0].fireDelay;
    if (full != 0) {
        Player_SetStanding(obj, ctl->pad);
    } else {
        Player_SetStanding(obj, -1);
    }
    ctl->switching = 0;
    ctl->unused700 = 0;
    ctl->recoilAdd = 0;
    ctl->recoil = 0;
    ctl->dismountStamp = 0;
    ctl->lastHitBy = -1;
    /* Caja de colisión, cámara (inl_ResetPlayer) y potenciadores: los suyos activos se acaban (Powerup_Expire) y los
       pausados de los dos se reanudan; fuera el marcador. */
    obj->boundLocal.vy = -0x64;
    obj->boundRadius = 0xC8;
    obj->radius = 0x64;
    obj->wallRadius = 0x80;
    cameraObj = inl_ObjFromHandle(((PlayerCtl *) obj->ctl)->hCamera);
    if (cameraObj != NULL) {
        inl_ResetPlayer(obj, ctl, cameraObj->ctl);
    }
    Powerups_Update(obj, 1);
    Powerups_Resume(obj);
    rival = g_pPlayerObj;
    if (obj == rival) {
        rival = g_pPlayerObj2;
    }
    if (rival != NULL) {
        Powerups_Resume(rival);
    }
    Player_HideScore(obj, ctl);
    ctl->hurtAccum = 0;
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

/* Pone al cuerpo el modelo del arma actual (g_BodyWeapons). */
s32 Player_InitBodyWeapon(Obj *obj, PlayerCtl *ctl, s32 flag) {
    Attachment *att = &ctl->bodyWeapon;

    if (flag) {
        FreeRenderObject(&ctl->bodyWeapon.render, 0, 2);
    }
    RenderObj_InitByType(&ctl->bodyWeapon.render, g_BodyWeapons[ctl->weapon].model, 0x57, 0);
    Handle_Set(&ctl->bodyWeapon.render.hOwner, obj);
    att->render.owner = &ctl->body;
    copyVec3(&att->scale, &obj->scale);
    ctl->bodyWeapon.flags = ATT_SHOWN;
    att->joint = g_BodyWeapons[ctl->weapon].joint;
    ctl->bodyWeapon.offset = g_BodyWeapons[ctl->weapon].offset;
    return 1;
}

/* Prepara la cabeza del cuerpo visible (PlayerCtl.bodyHead) en la articulación 0xD, con el objeto como dueño y su
 * escala. */
void PlayerBody_InitHead(Obj *obj2, PlayerCtl *ctl) {
    s32 off;
    s32 scaleZ;
    PlayerCtl *pc2 = ctl;
    Attachment *att = &pc2->bodyHead;
    s32 *hOwner2 = &pc2->bodyHead.render.hOwner;
    Obj *owner = obj2;

    Handle_Set(hOwner2, owner);
    att->render.owner = &pc2->body;
    att->scale.x = obj2->scale.x;
    att->scale.y = obj2->scale.y;
    scaleZ = obj2->scale.z;
    off = 0xD;
    off = 0;
    att->joint = 0xD;
    setVector(&att->offset, off, 0, off);
    att->scale.z = scaleZ;
}

/* Pone la cámara del cuerpo visible (PlayerCtl.cam) en la articulación 0xD, con su punto de mira y su lado. */
void PlayerBody_InitCam(Obj *unused, PlayerCtl *ctl) {
    CamMount *cam2;

    ctl->cam.joint = 0xD;
    cam2 = &ctl->cam;
    cam2->look.vx = -0xC8;
    cam2->look.vz = 0x37;
    cam2->side.vx = 0x1E;
    cam2->side.vy = 0xC8;
    cam2->look.vy = 0;
    cam2->side.vz = 0x19;
}

/* Crea el cuerpo visible del jugador (el que ve el otro), con una de las dos pieles y su arma. */
s32 Player_InitBody(Obj *obj) {
    PlayerCtl *ctl;
    RenderObj *mdl;
    PoseSel *sel;
    s32 h;

    ctl = obj->ctl;
    if (g_BodyInitCount & 1) {
        h = ObjDef_Find(0x96FE167F);
    } else {
        h = ObjDef_Find(0xB94537A4);
    }
    mdl = &ctl->body;
    g_BodyInitCount++;
    if (InitRenderObject(mdl, ObjDef_Get(h), RENDER_TWO_PASS | RENDER_SHARE_NORMALS | RENDER_SHARE_GEOM, 0) == 0) {
        return 0;
    }
    sel = &ctl->body.sel[0];
    ctl->body.sel[0].anim = 0;
    sel->frame = 0;
    sel->blendFrame = 3;
    ctl->bodyLastFrame = mdl->poseAnims[ctl->body.sel[0].anim]->numFrames - 1;
    ctl->body.prevRootPos = ctl->body.rootPos;
    if (mdl->pose != 0) {
        memcpy(mdl->prevPose, mdl->pose, mdl->numJoints * sizeof(Quat));
    }
    mdl->blend = 4;
    mdl->blendFrameFix = -1;
    if (Player_InitBodyWeapon(obj, ctl, 0) == 0) {
        return 0;
    }
    PlayerBody_InitHead(obj, ctl);
    PlayerBody_InitCam(obj, ctl);
    return 1;
}

/* Crea el objeto de un jugador, su cuerpo y su bloque de control. */
Obj *Player_Create(Entity *ent, s32 unused) {
    Obj *ret;
    u8 k = g_SlotWeapons[0];
    Obj *obj = Obj_Create(CREATE_RENDER | CREATE_PARTS, sizeof(PlayerCtl), g_Weapons[k].defId, RENDER_SHARED, 0, 0x14,
                          0, 0);

    if (obj != NULL) {
        obj->type = TYPE_PLAYER;
        obj->flags = OBJ_PLAYER;
        obj->collideMask = OBJ_PLAYER | OBJ_ENEMY | OBJ_DOG | OBJ_PICKUP | OBJ_PROP | OBJ_EXPLOSION | OBJ_SCENE | OBJ_GRENADE | OBJ_TARGET;
        obj->instance = 0;
        obj->maxSpeed = 0x240000;
        Player_SetHandlers(obj);
        ret = obj;
        if (Player_InitBody(obj) == 0) {
            free(obj);
            ret = NULL;
        }
    } else {
        ret = NULL;
    }
    return ret;
}

/* Vidas del nivel, ZOOM AIM por defecto y opciones del mando `opt` (PlayerApplyOptions). El orden de las asignaciones fija dónde deja gcc el `move a1` de la llamada. */
static __inline__ void inl_SetupPlayer(Obj *obj, PlayerCtl *ctl, s32 opt) {
    ctl->lives = g_LevelParams.lives;
    ctl->padType = -1;
    ctl->flags = PL_ZOOM_AIM;
    ctl->crossRangeX = 0xD0;
    ctl->crossRangeY = VIEW_H2(0x56, 0x2B);
    PlayerApplyOptions(obj, ctl, opt);
}

/* Inicializa el jugador: vidas, mira, armas y opciones del mando. */
void Player_Init(Obj *obj) {
    s32 h;
    u32 mode;
    PlayerCtl *ctl = obj->ctl;

    if (obj == g_pPlayerObj) {
        ctl->pad = 0;
    } else {
        ctl->pad = 1;
    }
    /* Vida 32, de pie y con 240 de alto; inl_SetupPlayer pone vidas, mira y opciones del mando. */
    obj->maxHealth = 0x200000;
    obj->health = 0x200000;
    ctl->unused6EC = -1;
    Player_Reset(obj, 0);
    ctl->powerFlags = 0;
    obj->height = 0xF00000;
    ctl->standHeight = 0xF00000;
    inl_SetupPlayer(obj, ctl, ctl->pad);
    ctl->throwCharge = 0;
    ctl->throwTimer = 0;
    ctl->unused700 = 0;
    ctl->recoil = 0;
    ctl->recoilAdd = 0;
    ctl->fireHeld = 0;
    ctl->optionsWait = 0;
    ctl->unused70C = 0;
    Obj_SetVar(obj, 0xE, 0);
    Obj_SetVar(obj, PVAR_MOVING, 0);
    setVec3(&obj->modelRot, 0, 0, 0);
    obj->onGround = 1;
    /* Cuerpo quieto y sin marcador; se coloca en su punto de salida. */
    ctl->bodyAnim = BANIM_IDLE;
    ctl->unused33C = -1;
    ctl->bodyMarkFrame = -1;
    ctl->restarts = 0;
    ctl->scoreShown = 0;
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
    Obj_UpdateBounds(obj);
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
        ctl->crossY = VIEW_H2(0x73, 0x37);
    } else {
        ctl->crossX = 0x100;
        ctl->crossY = VIEW_H2(0x83, 0x47);
    }
    ctl->crossDX = 0;
    ctl->crossDY = 0;
    ctl->ctlModePrev = mode;
    ctl->unused84C = 0;
    ctl->unused84E = 0;
}

/* onTouch del jugador: lo separa del objeto con el que choca. */
s32 Player_OnTouch(Obj *obj, Obj *other) {
    s32 nrm[2];
    s32 hit = 0;

    if (other->flags & OBJ_PLAYER) {
        /* Contra el otro jugador (lo resuelve solo el 1, para no hacerlo dos veces): a menos de 300 se separan los
           dos por igual, más cuanto más cerca, hasta 50 por eje. */
        if (obj != g_pPlayerObj2 && !(obj->flags & OBJ_DEAD) && !(other->flags & OBJ_DEAD)) {
            s32 k;
            s32 rx;
            s32 rz;
            s32 sx;
            s32 sz;
            s32 pushX;
            s32 pushZ;
            s32 dx = obj->pos.x - other->pos.x;
            s32 dz = obj->pos.z - other->pos.z;
            s32 d = inl_ApproxLen2(dx, dz);

            if (d > 0x012C0000) {
                return 0;
            }
            k = 0x9600 / (d >> 0x10);
            rx = libc_labs((dx >> 2) * k);
            sx = rx >> 6;
            rz = libc_labs((dz >> 2) * k);
            sz = rz >> 6;
            sx += rx >> 0xA;
            sz += rz >> 0xA;
            if (dx > 0) {
                pushX = sx - (dx >> 1);
                obj->move.x += inl_MinOf(pushX, 0x320000);
                other->move.x -= inl_MinOf(pushX, 0x320000);
            } else {
                pushX = sx + (dx >> 1);
                obj->move.x -= inl_MinOf(pushX, 0x320000);
                other->move.x += inl_MinOf(pushX, 0x320000);
            }
            if (dz > 0) {
                pushZ = sz - (dz >> 1);
                obj->move.z += inl_MinOf(pushZ, 0x320000);
                other->move.z -= inl_MinOf(pushZ, 0x320000);
            } else {
                pushZ = sz + (dz >> 1);
                obj->move.z -= inl_MinOf(pushZ, 0x320000);
                other->move.z += inl_MinOf(pushZ, 0x320000);
            }
            hit = 1;
        }
    /* Contra un soldado o un perro opaco (no fundiéndose): el jugador se aparta lo que se meten los radios, hasta
       65, y se para. */
    } else if ((other->type == TYPE_SOLDIER || other->type == TYPE_DOG) && other->render->alpha == 0x80) {
        s32 pen;
        SVECTOR v;

        setVector(&v, (other->pos.x >> 16) - (obj->pos.x >> 16), 0, (other->pos.z >> 16) - (obj->pos.z >> 16));
        pen = other->radius + obj->radius - inl_Dist(&v);
        if (pen > 0) {
            VectorNormalSS(&v, &v);
            if (pen > 0x41) {
                pen = 0x41;
            }
            obj->move.x += ((-v.vx * pen) >> 12) << 16;
            obj->move.z += ((-v.vz * pen) >> 12) << 16;
            obj->speed = 0;
            obj->vel.x = 0;
            obj->vel.z = 0;
            hit = 1;
        }
    /* Cualquier otro: el choque general. */
    } else if (Obj_Collide(obj, other, (SVECTOR *) nrm, 0)) {
        Obj_UpdateMatrix(obj);
        hit = 1;
    }
    return hit;
}

/* onDamage del jugador: con una ametralladora fija (TYPE_FIXED_GUN) se sube a ella si pulsa la acción desde detrás de ella; si
   no, salvo sus propios proyectiles, aplica el daño y, si pierde salud, recibe un empujón, sacude su cámara, suena y
   vibra el mando. En LEVEL2P nada crea
   armas fijas (SpawnByType solo crea TYPE_SOLID_PROP): esa rama y Player_UpdateMounted no se alcanzan. */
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
        /* Explosión: el daño se divide por 2 cada 128 de distancia; un `hit` 0 cuenta como 1. */
        if (src->type == TYPE_EXPLOSION) {
            s32 dist = Obj_DistXZ(self, src) >> 7;
            s32 save = src->parts[part].damage;

            src->parts[part].damage = save >> dist;
            if (hit == 0) {
                hit = 1;
            }
            Obj_DefaultOnDamage(self, hit, src, part);
            src->parts[part].damage = save;
        } else {
            Obj_DefaultOnDamage(self, hit, src, part);
        }
        /* Si ha perdido salud: empujón en la dirección del golpe, temblor de cámara y del mando y sonidos. */
        if (health != self->health) {
            self->boundRadius = 0xC8;
            ctl->lastHitBy = src->type;
            ctl->hitFrom = src->prevPos;
            setVector(&a, src->m.m[0][2], src->m.m[1][2], src->m.m[2][2]);
            ctl->knock.x = ((a.vx << 16) >> 11) * 3;
            ctl->knock.y = ((a.vy << 16) >> 11) * 3;
            ctl->knock.z = ((a.vz << 16) >> 11) * 3;
            ctl->knockFrames = 8;
            Camera_Shake(inl_ObjFromHandle(ctl->hCamera), 0x14, 0xA);
            if ((rand() * 100) >> 15 < 30) {
                Sound_Play(ctl->pad + 4, (rand() * 3) >> 15, self, 0x10000, 0, 0x8000, 0x1999, 0, 0, 0, 0);
            }
            if (src->flags & OBJ_PLAYER) {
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
            ctl->hurtAccum += health - self->health;
            if (ctl->hurtAccum > 0x5FFFF) {
                ctl->flags |= PL_HURT_HARD;
            } else {
                ctl->flags |= PL_HURT;
            }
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
                ctl->armFrame = 0x1E;
                ctl->armFrameGoal = 0x30;
            } else {
                Obj_SetAnim(obj, PANIM_THROW_LONG, 1, 0);
                if (ctl->weapon == WPN_GERMAN_GRENADE) {
                    ctl->throwDelay = 0xF;
                } else {
                    ctl->throwDelay = 8;
                }
                ctl->armFrame = ctl->armFrameGoal;
                ctl->armFrameGoal = 0x30;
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
    grenade = Grenade_Create(obj, model, joint, joint2, 0x5A, throwCharge * 2 + 0x37, 0, throwPoint, m1);
    if (grenade != NULL) {
        s32 dist;
        Obj *best;
        s32 x;
        s32 y;
        s32 z;
        s32 bestd;
        SVECTOR v;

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
   el mando, lanza el sonido y el fogonazo, gasta una bala del cargador, suma retroceso (subfusiles) y fija la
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
            ctl->flags |= PL_FIRED;
            k = ctl->weapon;
            damage = g_Weapons[k].damage;
            /* Proyectil según el arma (la escopeta, seis perdigones), con vibración. */
            switch (k) {
            case WPN_PISTOL:
            case WPN_COLT45:
            case WPN_SILENCER:
                shot = Bullet_Create(obj, rear, tip, 0, 0, throwPoint, m1, damage, 0, alt, TYPE_BULLET, OBJ_PLAYER_SHOT,
                                     OBJ2_LEAVES_DECAL, OBJ_PLAYER | OBJ_ENEMY | OBJ_DOG | OBJ_PROP | OBJ_SCENE);
                PadSetVibration(ctl->pad, 0, 0x64, 3, 0);
                break;
            case WPN_GARAND:
                shot = Bullet_Create(obj, rear, tip, 0, 0, throwPoint, m1, 0x28000, 0, alt, TYPE_BULLET, OBJ_PLAYER_SHOT,
                                     OBJ2_LEAVES_DECAL, OBJ_PLAYER | OBJ_ENEMY | OBJ_DOG | OBJ_PROP | OBJ_SCENE);
                PadSetVibration(ctl->pad, 0, 0x64, 3, 0);
                break;
            case WPN_SNIPER:
                shot = Bullet_Create(obj, rear, tip, 0, 0, throwPoint, m1, damage, 0, alt, TYPE_BULLET, OBJ_PLAYER_SHOT,
                                     OBJ2_LEAVES_DECAL, OBJ_PLAYER | OBJ_ENEMY | OBJ_DOG | OBJ_PROP | OBJ_SCENE);
                PadSetVibration(ctl->pad, 0, 0x64, 3, 0);
                break;
            case WPN_SMG:
            case WPN_THOMPSON:
            case WPN_BAR:
                shot = Bullet_Create(obj, rear, tip, 0, 0, throwPoint, m1, damage, 0xB, alt, TYPE_PELLET, OBJ_PLAYER_SHOT,
                                     OBJ2_LEAVES_DECAL, OBJ_PLAYER | OBJ_ENEMY | OBJ_DOG | OBJ_PROP | OBJ_SCENE);
                ctl->recoilAdd += 0x10000;
                if (ctl->recoilAdd > 0x10000) {
                    ctl->recoilAdd = 0x10000;
                }
                PadSetVibration(ctl->pad, 0, 0x64, 3, 0);
                break;
            case WPN_BAZOOKA:
                shot = Rocket_Create(obj, rear, tip, 0, throwPoint, m1, alt, TYPE_ROCKET, OBJ_PLAYER_SHOT, 0,
                                     OBJ_PLAYER | OBJ_ENEMY | OBJ_DOG | OBJ_PROP | OBJ_SCENE);
                PadSetVibration(ctl->pad, 0, 0x64, 7, 0);
                break;
            case WPN_SHOTGUN:
                /* Seis perdigones; el último se marca tras el switch. */
                (Pellet_Create(obj, rear, tip, 0, 0, throwPoint, m1, alt, TYPE_PELLET, OBJ_PLAYER_SHOT, 0,
                               OBJ_PLAYER | OBJ_ENEMY | OBJ_DOG | OBJ_PROP | OBJ_SCENE))->shotWeapon = ctl->weapon;
                (Pellet_Create(obj, rear, tip, 0, 0, throwPoint, m1, alt, TYPE_PELLET, OBJ_PLAYER_SHOT, 0,
                               OBJ_PLAYER | OBJ_ENEMY | OBJ_DOG | OBJ_PROP | OBJ_SCENE))->shotWeapon = ctl->weapon;
                (Pellet_Create(obj, rear, tip, 0, 0, throwPoint, m1, alt, TYPE_PELLET, OBJ_PLAYER_SHOT, 0,
                               OBJ_PLAYER | OBJ_ENEMY | OBJ_DOG | OBJ_PROP | OBJ_SCENE))->shotWeapon = ctl->weapon;
                (Pellet_Create(obj, rear, tip, 0, 0, throwPoint, m1, alt, TYPE_PELLET, OBJ_PLAYER_SHOT, 0,
                               OBJ_PLAYER | OBJ_ENEMY | OBJ_DOG | OBJ_PROP | OBJ_SCENE))->shotWeapon = ctl->weapon;
                (Pellet_Create(obj, rear, tip, 0, 0, throwPoint, m1, alt, TYPE_PELLET, OBJ_PLAYER_SHOT, 0,
                               OBJ_PLAYER | OBJ_ENEMY | OBJ_DOG | OBJ_PROP | OBJ_SCENE))->shotWeapon = ctl->weapon;
                shot = Pellet_Create(obj, rear, tip, 0, 0, throwPoint, m1, alt, TYPE_PELLET, OBJ_PLAYER_SHOT, 0,
                                     OBJ_PLAYER | OBJ_ENEMY | OBJ_DOG | OBJ_PROP | OBJ_SCENE);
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
            /* Una bala menos y la espera al siguiente disparo, acortada (>> fireShift) con el potenciador de cadencia. */
            if (--ctl->clip[ctl->slot] == 0) {
                Obj_SetVar(obj, PVAR_EMPTY, 1);
            }
            if (ctl->powerFlags & POWER_BIT(POWER_FIRE_RATE)) {
                s32 r = ctl->fireDelay;
                s16 fireShift = ctl->fireShift;

                if (abs(r = ctl->fireDelay) > (1 << fireShift)) {
                    ctl->autoFire = r >> fireShift;
                    ctl->fireWait = abs(ctl->fireDelay) >> ctl->fireShift;
                } else if (r > 0) {
                    ctl->autoFire = 1;
                    ctl->fireWait = 1;
                } else {
                    ctl->autoFire = -1;
                    ctl->fireWait = 1;
                }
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

    /* Sale de la mira telescópica: zum a la cuarta parte (400 como mínimo) y la subdivisión del TSP a la normal. */
    if (ctl->flags & (PL_SCOPE | PL_SMOOTH_ZOOM)) {
        ctl->zoom = ctl->zoom >> 2;
        if (ctl->zoom < 400) {
            ctl->zoom = 400;
        }
        g_TspNearZ = 250;
        g_TspSubdiv = 1;
        ctl->flags &= ~PL_SCOPE;
        ctl->flags &= ~PL_SMOOTH_ZOOM;
    }
    ctl->flags &= ~PL_AIMING;
    /* Modelo del arma nueva con la animación de sacarla, icono, arma del cuerpo visible y la variable de cargador
       vacío. */
    ctl->weapon = SLOTS(ctl)[ctl->slot];
    FreeRenderObject(obj->render, obj, 0);
    ctl->aimZoom = g_Weapons[ctl->weapon].aimZoom;
    ctl->fireDelay = g_Weapons[ctl->weapon].fireDelay;
    RenderObj_InitByType(obj->render, g_Weapons[ctl->weapon].defId, RENDER_SHARED, obj);
    Obj_SetAnim(obj, PANIM_DRAW, 1, 0);
    Obj_UpdateAnim(obj);
    Player_SetHudIcon(obj);
    Player_InitBodyWeapon(obj, ctl, 1);
    if (ctl->clip[ctl->slot] != 0 || (g_Weapons[SLOTS(ctl)[ctl->slot]].flags & WEAPON_NO_CLIP)) {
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
        obj->height = 0x960000;
    }
    /* Fogonazo del arma; las granadas empiezan con el brazo abajo. */
    Flash_Init(&ctl->flash, obj, 0, g_Weapons[ctl->weapon].flashJoint, g_Weapons[ctl->weapon].flashPos);
    if (ctl->weapon == WPN_GRENADE || ctl->weapon == WPN_GERMAN_GRENADE) {
        ctl->armFrame = 0;
        ctl->armFrameGoal = 0;
    }
    obj->parts->damage = 0x80000;
    obj->parts->baseDamage = 0x80000;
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

#define SCALE_BY_DIST(a) \
    if (dist <= 0x257FFFF) { \
        a >>= 2; \
    } else if (dist <= 0x63FFFFF) { \
        a >>= 1; \
    } else if (dist <= 0xC7FFFFF) { \
        a -= a >> 2; \
    }

/* Calcula el punto al que apunta la mira (`aim`) y de dónde sale el disparo (`aimFrom`: el ojo con el blanco cerca,
   PL_AIM_NEAR, o con zum suave; si no, la boca del arma), gira el arma hacia él y marca al otro jugador bajo la mira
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
    cam = inl_ObjFromHandle(((PlayerCtl *) obj->ctl)->hCamera);
    view = &((CameraCtl *) cam->ctl)->xform.m;
    /* La mira de su cámara (crossX/Y a la profundidad del zum) se pasa al mundo con la vista invertida: el punto
       lejano. */
    TransposeMatrix(view, &viewInv);
    viewInv.m[0][1] = (viewInv.m[0][1] << 6) / 25;
    viewInv.m[1][1] = (viewInv.m[1][1] << 6) / 25;
    viewInv.m[2][1] = (viewInv.m[2][1] << 6) / 25;
    viewInv.t[0] = 0;
    viewInv.t[1] = 0;
    viewInv.t[2] = 0;
    centerY = (ctl->recoil >> 16) + VIEW_H2(0x78, 0x3C);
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
    dlen = inl_DistV(&u.ray.d);
    gte_ldsv(&u.ray.dir);
    gte_sqr0();
    gte_stmac(sqX, sqY, sqZ);
    len2 = sqX + sqY + sqZ;
    VectorNormalSS(&u.ray.dir, &u.ray.dir);
    /* El objeto más cercano cuya esfera corta la recta del ojo hacia el blanco (Obj_TraceSphere: también detrás del
       ojo; con planos, el tramo hasta el blanco) acorta el blanco; el otro jugador (OBJ_PLAYER) debajo de la mira marca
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
                targetDist = inl_DistV(&u.ray.d2);
                if (targetDist < best) {
                    best = targetDist;
                    if (targetDist >= 0x4B0) {
                        if (target->flags & OBJ_PLAYER) {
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
        targetDist = inl_DistV(&u.ray.d2) + 1;
        t = targetDist;
        setVector(&tgt, ex + u.ray.d2.vx * best / t, ey + u.ray.d2.vy * best / t, ez + u.ray.d2.vz * best / t);
    }
    /* Blanco final y boca del arma; si el blanco está más cerca de la cámara que el arma, se apunta en pantalla. */
    setVec3(&ctl->aim, tgt.vx << 16, tgt.vy << 16, tgt.vz << 16);
    Weapon_GetBarrelPoints(obj, (Vec3 *) &w.barrel, obj->render->def->throwJoint, obj->render->def->throwJoint2, 0,
                           &obj->render->def->throwPoint[0], &obj->render->def->throwPoint[1], &u.gun.rear, &u.gun.tip);
    camDist = inl_ApproxLen2((cam->pos.x - ctl->aim.x) >> 2, (cam->pos.z - ctl->aim.z) >> 2);
    gunDist = inl_ApproxLen2((cam->pos.x - w.barrel.vx) >> 2, (cam->pos.z - w.barrel.vz) >> 2);
    setVector(&toAim, cam->pos.x - ctl->aim.x, cam->pos.y - ctl->aim.y, cam->pos.z - ctl->aim.z);
    dist = inl_DistV(&toAim);
    setVector(&toAim, cam->pos.x - w.barrel.vx, cam->pos.y - w.barrel.vy, cam->pos.z - w.barrel.vz);
    inl_DistV(&toAim);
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

/* Amortigua el desvío de la mira (aimYaw/aimPitch, x 3/4) y lo pasa a la posición de la mira, sin salir de su margen. */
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
    u = (((ctl->aimPitch * 3) >> 2) * VIEW_H2(0x78, 0x3C)) / CtlDigitalGetMax(pad, AXIS_PITCH);
    ctl->aimPitch = (ctl->aimPitch * 3) >> 2;
    if (libc_abs(u) <= ctl->crossRangeY) {
        ctl->crossY = u + VIEW_H2(0x83, 0x47);
    } else if (ctl->aimPitch > 0) {
        ctl->crossY = ctl->crossRangeY + VIEW_H2(0x83, 0x47);
    } else {
        ctl->crossY = VIEW_H2(0x83, 0x47) - ctl->crossRangeY;
    }
}

/* Subir o bajar por la escalera con el control de avanzar (o su eje): avanzar sube (PL_CLIMB_UP) y retroceder baja
 * hasta el suelo (PL_CLIMB_DOWN), sin gravedad; con el potenciador lento, más despacio. Devuelve si se mueve. */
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
    if (ctl->powerFlags & POWER_BIT(POWER_SLOW)) {
        v >>= ctl->slowShift;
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

/* Valor de un eje: el digital o, si no hay, el analógico. */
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
#include "../level/port_mouse.h"
#endif

/* Lee el mando y mueve y gira al jugador según el modo de control. */
void Player_Control(Obj *obj, s32 pad) {
    s32 v;
    CameraCtl *cam;
    Obj *camera;
    u32 mode;
    s32 moved = 0;
    PlayerCtl *ctl = obj->ctl;

    if (ctl->hCamera == 0) {
        camera = 0;
    } else {
        camera = g_ObjectTable[ctl->hCamera & 0xFFFF];
    }
    cam = camera->ctl;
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
            if (ctl->powerFlags & POWER_BIT(POWER_SLOW)) {
                v >>= ctl->slowShift;
            }
            obj->speed = -v;
        }
        PlayerAxis(pad, AXIS_STRAFE, &v);
        if (ctl->powerFlags & POWER_BIT(POWER_SLOW)) {
            v >>= ctl->slowShift;
        }
        if (v != 0 && ctl->ladderTop != 0) {
            obj->vel.y += 0x1000;
        }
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
    if (ctl->powerFlags & POWER_BIT(POWER_FREEZE)) {
        obj->vel.x = 0;
        obj->speed = 0;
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
                q = u * VIEW_H2(120, 60) / max;
            }
            v >>= 1;
            if (libc_abs((s16) q) <= ctl->crossRangeY) {
                ctl->crossY = q + VIEW_H2(0x83, 0x47);
            } else {
                s32 lim;

                if (ctl->aimPitch > 0) {
                    ctl->crossY = ctl->crossRangeY + VIEW_H2(0x83, 0x47);
                    ctl->aimPitch = ctl->crossRangeY * max / VIEW_H2(120, 60);
                } else {
                    ctl->crossY = VIEW_H2(0x83, 0x47) - ctl->crossRangeY;
                    ctl->aimPitch = -(ctl->crossRangeY * max) / VIEW_H2(120, 60);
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
            ctl->crossY = VIEW_H2(0x73, 0x37);
        } else {
            ctl->crossX = 0x100;
            ctl->crossY = VIEW_H2(0x83, 0x47);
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

/* Dibuja los paneles de la pausa de la vista del jugador y el icono del arma del HUD. */
void Player_DrawHud(Obj *obj, DrawCtx *ctx) {
    PlayerCtl *ctl = obj->ctl;

    Panel_DrawAll(ctx, ctl->pad);
    addPrim(ctx->ot, ctx->bufIdx + ctl->hudIcon);
    return;
}

/* Postura del cuerpo según el cabeceo de la mirada y la carga de la granada. */
void Player_PoseBody(Obj *obj, void *body) {
    PlayerCtl *ctl = obj->ctl;
    RenderObj *mdl = body;
    Quat *r;
    s32 n;
    s32 k;

    if (ctl->flags & PL_DEAD_BODY) {
        return;
    }
    if (mdl->pose != ctl->pose) {
        ctl->basePose = mdl->pose;
    }
    /* La animación 24 se usa como tabla de cabeceo: el cuadro según la mirada; del tronco para arriba
       (articulaciones 9 a 13) se mezcla con la pose andando. */
    n = mdl->poseAnims[24]->numFrames;
    k = (n * ((obj->rot.x + 0x2000000) >> 8)) >> 18;
    k++;
    if (k < 0) {
        k = 0;
    }
    if (k >= n) {
        k = n - 1;
    }
    r = RenderObj_UnpackPose(mdl, 0x18, k, ctl->pose);
    memcpy(ctl->pose, ctl->basePose, 9 * sizeof(Quat));
    /* Con granada, el brazo (14 en adelante) sale de la animación 23 de lanzar, que avanza hacia su cuadro objetivo. */
    if (ctl->weapon == WPN_GRENADE || ctl->weapon == WPN_GERMAN_GRENADE) {
        Quat *r2;

        if (ctl->armFrame < ctl->armFrameGoal) {
            ctl->armFrame += 2;
        }
        r2 = RenderObj_UnpackPose(mdl, 0x17, ctl->armFrame, ctl->armPose);
        Pose_Blend(&ctl->basePose[9], &r[9], &ctl->pose[9], 5);
        memcpy(&ctl->pose[14], &r2[14], 8 * sizeof(Quat));
    } else {
        Pose_Blend(&ctl->basePose[9], &r[9], &ctl->pose[9], 5);
    }
    mdl->pose = ctl->pose;
}

/* El jugador más cercano a un objeto. */
Obj *NearestPlayer(Obj *obj) {
    s32 dist1 = Obj_DistXZ(obj, g_pPlayerObj);

    if (dist1 <= Obj_DistXZ(obj, g_pPlayerObj2)) {
        return g_pPlayerObj;
    }
    return g_pPlayerObj2;
}

/* Quita los textos del marcador. */
void Player_HideScore(Obj *unused, PlayerCtl *ctl) {
    Text_RemoveById((ctl->pad + TEXT_ID_SCORE) & 0xFF);
    ctl->scoreShown = 0;
}

INCLUDE_RODATA("asm/level2p/nonmatchings/player", s_NameScoreFmt2);
INCLUDE_RODATA("asm/level2p/nonmatchings/player", s_TimeFmt);

extern char s_NameScoreFmt2[];
extern char s_TimeFmt[];

/* Pone los textos del marcador: bajas de los dos jugadores y tiempo que queda. */
void Player_ShowScore(Obj *obj, PlayerCtl *ctl) {
    if (g_MatchOver == 0) {
        PlayerCtl *pc2;
        PlayerCtl *pc3;
        void *text2;
        void *text1 = ctl->scoreText[0];

        Player_HideScore(obj, ctl);
        pc2 = g_pPlayerObj->ctl;
        sprintf(text1, s_NameScoreFmt2, Match_CharacterName(pc2->pad), pc2->kills);
        pc3 = g_pPlayerObj2->ctl;
        text2 = ctl->scoreText[1];
        sprintf(text2, s_NameScoreFmt2, Match_CharacterName(pc3->pad), pc3->kills);
        Text_Add(text1, 0xAA, VIEW_H2(0x6C, 0x30), 0x80, 0x80, 0x80, 0, -1, (ctl->pad + TEXT_ID_SCORE) & 0xFF, 1 << ctl->pad, 0);
        Text_Add(text2, 0xAA, VIEW_H2(0x78, 0x3C), 0x80, 0x80, 0x80, 0, -1, (ctl->pad + TEXT_ID_SCORE) & 0xFF, 1 << ctl->pad, 0);
        /* Con límite de tiempo, el que queda en minutos y segundos (30 tics por segundo). */
        if (g_MatchTimeLimit != -1U) {
            u32 minutes;
            u32 seconds;
            void *timeText;

            if ((g_TickCount) < (u32) g_MatchTimeLimit) {
                u32 d = g_MatchTimeLimit - g_TickCount;

                minutes = d / 1800;
                seconds = d % 1800 / 30;
            } else {
                seconds = minutes = 0;
            }
            timeText = ctl->scoreText[2];
            sprintf(timeText, s_TimeFmt, minutes, seconds);
            Text_Add(timeText, 0xAA, VIEW_H2(0x84, 0x48), 0x80, 0x80, 0x80, 0, -1, (ctl->pad + TEXT_ID_SCORE) & 0xFF, 1 << ctl->pad, 0);
        }
        ctl->scoreShown = 1;
    }
}

/* Suma bajas al jugador (nada con la partida acabada); una positiva le deja burlarse (PL_CAN_TAUNT). Al llegar al
   límite de bajas de la partida, muestra los resultados. */
void Player_AddKills(Obj *obj, s32 kills) {
    PlayerCtl *ctl;

    if (g_MatchOver != 0) {
        return;
    }
    ctl = obj->ctl;
    /* Tras quedar por debajo de 0 (una baja negativa), durante 150 tics la primera baja no cuenta: solo acaba la espera. */
    if (ctl->kills == 0 && g_TickCount - ctl->killsBlockUntil < 0 && kills > 0) {
        ctl->killsBlockUntil = g_TickCount;
    } else {
        s16 n = ctl->kills + kills;

        ctl->kills = n;
        if (kills > 0) {
            ctl->flags |= PL_CAN_TAUNT;
        } else if (n < 0) {
            ctl->kills = 0;
            ctl->killsBlockUntil = g_TickCount + 150;
        }
    }
    if (g_MatchKillLimit != -1 && ctl->kills >= (u32)g_MatchKillLimit) {
        Match_ShowResults(ctl);
    }
}

/* Cuenta un disparo del jugador que ha dado. */
void Player_CountHit(Obj *obj) {
    PlayerCtl *ctl;

    ctl = obj->ctl;
    ctl->hits = (ctl->hits + 1);
}

/* Cuenta un golpe del jugador (PlayerCtl.meleeCount; aquí no suma g_LevelMelee). Lo llama la orden 12 al poner piezas que golpean
 * (clases 5, 6 y 9). */
void Player_CountMelee(Obj *obj) {
    PlayerCtl *ctl;

    ctl = obj->ctl;
    obj->flags = (obj->flags | OBJ_HIT_COUNTED);
    ctl->meleeCount = (ctl->meleeCount + 1);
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

/* Encola las tres voces del comienzo de la partida (jugador 1, enlace 0x36, jugador 2). */
void AnnounceMatchStart(void) {
    SoundQueue_Push(0x19, 4, 5, 0, 0x10000, 0, 0x10000, 0, 0, 0, 0, 0);
    SoundQueue_Push(0, 0, 0x36, 0, 0x10000, 0, 0x10000, 0, 0, 0, 0, 0);
    SoundQueue_Push(0, 5, 5, 0, 0x10000, 0, 0x10000, 0, 0, 0, 0, 0);
}

/* Voz que dice qué jugador va por delante en bajas; con empate, nada. Solo la llama Match_ShowResults: al acabar la
   partida anuncia al ganador. */
void AnnounceLeader(void) {
    s32 val = ((PlayerCtl *) g_pPlayerObj->ctl)->kills;
    s16 kills2 = ((PlayerCtl *) g_pPlayerObj2->ctl)->kills;

    if (kills2 < val) {
        SoundQueue_Push(0x19, 4, 5, 0, 0x10000, 0, 0x10000, 0, 0, 0, 0, 0);
        SoundQueue_Push(0, 0, 0x37, 0, 0x10000, 0, 0x10000, 0, 0, 0, 0, 0);
        val = 5;
        SoundQueue_Push(0, val, 5, 0, 0x10000, 0, 0x10000, 0, 0, 0, 0, 0);
        return;
    }
    if (val >= kills2) {
        return;
    }

    SoundQueue_Push(0x19, 5, 5, 0, 0x10000, 0, 0x10000, 0, 0, 0, 0, 0);
    SoundQueue_Push(0, 0, 0x37, 0, 0x10000, 0, 0x10000, 0, 0, 0, 0, 0);
    val = 4;
    SoundQueue_Push(0, val, 5, 0, 0x10000, 0, 0x10000, 0, 0, 0, 0, 0);
    return;
}

/* Burla del jugador según la cruceta (si hay varias pulsadas, izquierda, derecha, arriba y abajo, por ese orden). */
void Player_Taunt(void *unused, PlayerCtl *ctl) {
    s32 padButtons = g_PadButtons[ctl->pad];
    s32 snd = -4;
    s32 k = 4;

    /* Cruceta: arriba 1, abajo 5, derecha 3, izquierda 4 y ninguna 2. Arriba y abajo ponen la burla 1, ninguna e
       izquierda la 2 y derecha la 3. Todas salvo ninguna encolan una voz del banco del otro jugador ((pad ^ 1) + 4; el
       suyo es pad + 4); ninguna, derecha e izquierda encolan sonidos del banco 0. */
    if (!(padButtons & PAD_LEFT)) {
        k = 3;
        if (!(padButtons & PAD_RIGHT)) {
            k = 1;
            if (!(padButtons & PAD_UP)) {
                k = 2;
                if (padButtons & PAD_DOWN) {
                    k = 5;
                }
            }
        }
    }
    switch (k) {
    case 1:
        ctl->flags += 1 << PL_TAUNT_SHIFT;
        SoundQueue_Push(0, (ctl->pad ^ 1) + 4, 5, 0, 0x20000, 0, 0x16666, 0, 0, 0, 0, 0);
        break;
    case 2:
        ctl->flags += 2 << PL_TAUNT_SHIFT;
        SoundQueue_Push(0, 0, 0x35, 0, 0x20000, 0, 0x7333, 0, 0, 0, 0, 0);
        SoundQueue_Push(-0x1D, 0, 0x35, 0, 0x20000, 0, 0x8CCC, 0x666, 0, 0, 0, 0);
        break;
    case 3:
        ctl->flags += 3 << PL_TAUNT_SHIFT;
        SoundQueue_Push(0, (ctl->pad ^ 1) + 4, 5, 0, 0x20000, 0, 0x11999, 0, 0, 0, 0, 0);
        SoundQueue_Push(3, 0, 0xC, 0, 0x20000, 0, 0x14CCC, 0, 0, 0, 0, 0);
        SoundQueue_Push(snd, 0, 0xD, 0, 0x20000, 0, 0x14CCC, 0, 0, 0, 0, 0);
        SoundQueue_Push(2, 0, 0xD, 0, 0x20000, 0, 0x18000, 0, 0, 0, 0, 0);
        break;
    case 4:
        ctl->flags += 2 << PL_TAUNT_SHIFT;
        SoundQueue_Push(0, (ctl->pad ^ 1) + 4, 5, 0, 0x20000, 0, 0x11999, 0, 0, 0, 0, 0);
        SoundQueue_Push(6, 0, 0x35, 0, 0x20000, 0, 0x7333, 0, 0, 0, 0, 0);
        SoundQueue_Push(-0x1E, 0, 0x35, 0, 0x20000, 0, 0x8CCC, 0x666, 0, 0, 0, 0);
        break;
    case 5:
        ctl->flags += 1 << PL_TAUNT_SHIFT;
        SoundQueue_Push(0, (ctl->pad ^ 1) + 4, 5, 0, 0x20000, 0, 0xB333, 0, 0, 0, 0, 0);
        break;
    }
    ctl->flags &= ~PL_CAN_TAUNT;
}

RODATA_PAD(1);
