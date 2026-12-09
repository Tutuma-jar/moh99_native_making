/* Cámara: seguimiento, sacudida (Camera_Shake), animaciones y matriz de vista. */
#include "game.h"

void OuterProduct12();
void RotMatrixY(s32, MATRIX *);
void RotTransSV(SVECTOR *, SVECTOR *, s32 *);
void *__builtin_new(s32);

void Camera_UpdateLookAt(Obj *obj, Obj *tgt);
void Camera_Follow(Obj *obj, Obj *tgt);

/* Offset extra del ojo en el modo de persecución. */
void Camera_SetEyeExtra(Obj *obj, s16 eyeExtraX, s16 eyeExtraY, s16 eyeExtraZ) {
    CameraCtl *cam;

    cam = obj->ctl;
    cam->eyeExtraX = eyeExtraX;
    cam->eyeExtraY = eyeExtraY;
    cam->eyeExtraZ = eyeExtraZ;
}

/* Sacudida vertical de la cámara: amplitud y fotogramas (se amortigua a la mitad en cada uno). */
void Camera_Shake(Obj *obj, s16 shakeAmp, s16 shakeFrames) {
    CameraCtl *cam;

    cam = obj->ctl;
    cam->shakeAmp = shakeAmp;
    cam->shakeFrames = shakeFrames;
}

#define STEP_OFFSET(off, goal) \
    x = pc->off; \
    d = pc->goal; \
    if (x != d) { \
        d -= x; \
        pc->off = x + (d >> pc->offShift); \
    }

/* Acerca los offsets de ojo, mirada y punto lateral a sus metas (>> offShift). */
void Camera_StepOffsets(CameraCtl *pc) {
    s32 x;
    s32 d;

    STEP_OFFSET(eyeOff.x, eyeGoal.x)
    STEP_OFFSET(eyeOff.y, eyeGoal.y)
    STEP_OFFSET(eyeOff.z, eyeGoal.z)
    STEP_OFFSET(lookOff.x, lookGoal.x)
    STEP_OFFSET(lookOff.y, lookGoal.y)
    STEP_OFFSET(lookOff.z, lookGoal.z)
    STEP_OFFSET(sideOff.x, sideGoal.x)
    STEP_OFFSET(sideOff.y, sideGoal.y)
    STEP_OFFSET(sideOff.z, sideGoal.z)
}

/* OnDraw de la cámara con modelo. No dibuja, en modo animado solo calcula la pose y los vértices. */
void Camera_PoseModel(Obj *obj) {
    RenderObj *mdl = obj->render;

    if ((((CameraCtl *) obj->ctl)->mode & CAM_ANIM) && mdl != NULL && mdl->def != NULL) {
        u8 *limit;
        SVECTOR **prims;
        SkinVertSet *skin;
        Bone *bones;
        PoseFrame *frame;

        if (mdl->skel == NULL) {
            DrawNoModel_Stub();
        } else {
            Obj_UpdatePose(obj);
        }
        bones = mdl->bones;
        frame = mdl->skel->anims[0]->frames;
        skin = mdl->skinVerts;
        prims = Prim_Begin(g_DrawCtx.bufIdx, &limit);
        if (limit >= (u8 *) prims + skin->numGroups * 0x10) {
            RenderObj_SkinVerts(mdl, bones, frame, prims);
        }
    }
}

#ifdef LEVEL2P
/* Como Camera_FromAnim, con la animación que lleva el bloque del objetivo (solo LEVEL2P). */
void Camera_FromTargetAnim(Obj *obj, Obj *other) {
    MATRIX m;
    SVECTOR r0;
    SVECTOR r1;
    SVECTOR pos;
    SVECTOR v0;
    SVECTOR v1;
    PlayerCtl *c1;
    RenderObj *mdl;
    CameraCtl *ctl;
    s32 idx;

    c1 = other->ctl;
    ctl = obj->ctl;
    mdl = &c1->body;
    idx = c1->cam.joint;
    /* El ojo en la articulación del cuerpo que diga el bloque; los puntos de mirada y lateral, girados con ella. */
    pos = mdl->jointPos[idx];
    v0 = c1->cam.look;
    v1 = c1->cam.side;
    setVec3(&ctl->eyeGoal, pos.vx << 16, pos.vy << 16, pos.vz << 16);
    if (mdl->pose != NULL) {
        inl_QuatToMatrix(&mdl->pose[idx], &m);
    } else if (mdl->prevPose != NULL) {
        inl_QuatToMatrix(&mdl->prevPose[idx], &m);
    } else {
        inl_QuatToMatrix(&mdl->poseBuf[idx], &m);
    }
    m.t[0] = (&mdl->jointPos[idx])->vx;
    m.t[1] = (&mdl->jointPos[idx])->vy;
    m.t[2] = (&mdl->jointPos[idx])->vz;
    gte_SetRotMatrix(&m);
    gte_SetTransMatrix(&m);
    gte_ldv0(&v0);
    gte_rt();
    gte_stsv_mac(&r0);
    gte_ldv0(&v1);
    gte_rt();
    gte_stsv_mac(&r1);
    setVec3(&ctl->lookGoal, r0.vx << 16, r0.vy << 16, r0.vz << 16);
    setVec3(&ctl->sideGoal, r1.vx << 16, r1.vy << 16, r1.vz << 16);
}
#endif

/* Modo animado: las metas de ojo, mirada y lateral salen de la articulación de cámara de su propio modelo. */
void Camera_FromAnim(Obj *obj, Obj *unused) {
    MATRIX m;
    SVECTOR r0;
    SVECTOR r1;
    SVECTOR pos;
    CameraCtl *ctl;
    RenderObj *mdl = obj->render;
    s32 idx = mdl->def->throwJoint;

    ctl = obj->ctl;
    pos = mdl->jointPos[idx];
    setVec3(&ctl->eyeGoal, pos.vx << 16, pos.vy << 16, pos.vz << 16);
    if (mdl->pose != NULL) {
        inl_QuatToMatrix(&mdl->pose[idx], &m);
    } else if (mdl->prevPose != NULL) {
        inl_QuatToMatrix(&mdl->prevPose[idx], &m);
    } else {
        inl_QuatToMatrix(&mdl->poseBuf[idx], &m);
    }
    m.t[0] = pos.vx;
    m.t[1] = pos.vy;
    m.t[2] = pos.vz;
    gte_SetRotMatrix(&m);
    gte_SetTransMatrix(&m);
    gte_ldv0(&mdl->def->throwPoint[0]);
    gte_rt();
    gte_stsv_mac(&r0);
    setVec3(&ctl->lookGoal, r0.vx << 16, r0.vy << 16, r0.vz << 16);
    gte_ldv0(&mdl->def->throwPoint[1]);
    gte_rt();
    gte_stsv_mac(&r1);
    setVec3(&ctl->sideGoal, r1.vx << 16, r1.vy << 16, r1.vz << 16);
}

/* onUpdate de la cámara: animación, metas, mirada (Camera_UpdateLookAt), ojo (Camera_Follow) y sacudida. */
void Camera_Update(Obj *obj) {
    CameraCtl *cam = obj->ctl;

    cam = obj->ctl;
    if (inl_ObjFromHandle(cam->hTarget) != NULL) {
        s32 mode = cam->mode;

        if (cam->mode & CAM_ANIM) {
            RenderObj *mdl = obj->render;

            if ((mdl != NULL) && (mdl->def != NULL)) {
                if (g_Paused == 0) {
                    Obj_CheckAnimTriggers(obj);
                    Obj_UpdateAnim(obj);
                }
                Camera_FromAnim(obj, inl_ObjFromHandle(cam->hTarget));
            } else {
#ifndef LEVEL2P
                cam->mode = (cam->mode & ~CAM_ANIM) | CAM_FIRST_PERSON;
#else
                cam->mode = (cam->mode & ~CAM_ANIM) | CAM_TWO_PLAYER;
#endif
            }
#ifdef LEVEL2P
        } else if (mode & CAM_BODY) {
            s32 hTarget3 = cam->hTarget;

            Camera_FromTargetAnim(obj, inl_ObjFromHandle(hTarget3));
#endif
        }
        Camera_StepOffsets(cam);
        Camera_UpdateLookAt(obj, inl_ObjFromHandle(cam->hTarget));
        Camera_Follow(obj, inl_ObjFromHandle(cam->hTarget));
    }
    /* Sacudida: sube y baja el ojo y los dos puntos, con la amplitud a la mitad y de signo contrario cada fotograma. */
    if (cam->shakeFrames > 0) {
        obj->pos.y += cam->shakeAmp << 0x10;
        cam->look.y += cam->shakeAmp << 0x10;
        cam->side.y += cam->shakeAmp << 0x10;
        cam->shakeAmp = -(((u16) cam->shakeAmp << 0x10) >> 0x11);
        cam->shakeFrames = (cam->shakeFrames - 1);
    }
}

/* onDelete de la cámara: suelta su vista. */
void Camera_OnDelete(Obj *obj) {
    View *view = ((CameraCtl *) obj->ctl)->view;

    if (view != NULL) {
        View_Delete(view, 3);
    }
    ObjectDeleteHandler(obj);
}

/* Offsets por defecto: ojo a eyeHeight, mirada 200 por delante y punto lateral 200 a un lado. */
void Camera_ResetOffsets(CameraCtl *cam) {
    cam->eyeHeight = -0xF0;
    cam->lookHeight = -0xEE;
    setVec3(&cam->lookOff, 0, cam->lookHeight << 16, 0xC80000);
    setVec3(&cam->lookGoal, 0, cam->lookHeight << 16, 0xC80000);
    setVec3(&cam->lookBase, 0, cam->lookHeight << 16, 0xC80000);
    setVec3(&cam->eyeOff, 0, cam->eyeHeight << 16, 0);
    setVec3(&cam->eyeGoal, 0, cam->eyeHeight << 16, 0);
    setVec3(&cam->eyeBase, 0, cam->eyeHeight << 16, 0);
    setVec3(&cam->sideOff, 0xC80000, cam->eyeHeight << 16, 0);
    setVec3(&cam->sideGoal, 0xC80000, cam->eyeHeight << 16, 0);
}

#ifndef LEVEL2P
/* 1 si Obj_Collide entre los dos objetos da choque. */
s32 Obj_Touches(Obj *obj, Obj *other) {
    SVECTOR normal;

    return Obj_Collide(obj, other, &normal, 0) != 0;
}

/* OnCollide de la cámara: al aterrizar (COLL_FLOOR) se para y se marca con ST_BUMPED. */
s32 Obj_StopOnHit(Obj *obj, s32 hitFlags) {
    if (hitFlags & COLL_FLOOR) {
        obj->speed = 0;
        obj->state = (obj->state | ST_BUMPED);
    }
    return 0;
}
#endif

/* Valores iniciales del objeto cámara y de su bloque: primera persona, sin objeto oculto (hHidden),
   distancia de visión de la escena. */
void Camera_Init(Obj *obj) {
    CameraCtl *cam;
    Vec3 a;
    Vec3 b;
    s32 t;
    SceneDef *scene;

    obj->flags = OBJ_CAMERA | OBJ_FROZEN;
    obj->type = TYPE_CAMERA;
    obj->onUpdate = Camera_Update;
    obj->onDelete = Camera_OnDelete;
    cam = obj->ctl;
    obj->collideMask = 0;
    obj->onDamage = 0;
    obj->onCollide = 0;
    obj->onTouch = 0;
    obj->onGround = 0;
    obj->flags2 |= OBJ2_NO_WALLS | OBJ2_NO_TOUCH | OBJ2_NO_FLOOR | OBJ2_NO_AIM;
    obj->safePos = obj->pos;
#ifndef LEVEL2P
    cam->mode = CAM_FIRST_PERSON;
#else
    cam->mode = CAM_TWO_PLAYER;
#endif
    cam->yawShift = 0;
    cam->smoothEye = 3;
    cam->smoothLook = 3;
    cam->snapShift = 2;
    Camera_SetEyeExtra(obj, 0, 0, 0);
    Camera_ResetOffsets(cam);
    cam->offShift = 0;
    Handle_Set(&cam->hHidden, 0);
    /* Distancia de visión de la escena (4500 si no la da) y el volumen de vista: arriba -Y, la ventana de proyección
       (View.ext) de 512 × 384 (en LEVEL2P, de 512 × 192: la mitad de alto, como cada vista, de 512 × 120 en una
       pantalla de 512 × 240), la distancia de la ventana (la de proyección) y la de visión (plano lejano). */
    scene = g_pScene;
    cam->shakeFrames = 0;
    t = scene->viewDist;
    if (t <= 0) {
        t = 0x1194;
    }
    cam->viewDist = t;
    cam->twist = 0;
    setVec3(&a, 0, 0xFFFF0000, 0);
#ifndef LEVEL2P
    setVec3(&b, 0x2000000, 0x1800000, 0);
#else
    setVec3(&b, 0x2000000, 0xC00000, 0);
#ifdef PORT
    /* Pantalla propia (src/level2p/display.c): cada vista de pantalla completa, como en LEVEL. */
    if (port_fullview()) {
        b.y = 0x1800000;
    }
#endif
#endif
#ifdef PORT
    /* Panorámico (port/crates/moh/src/gfx.rs): el GTE estrecha la X de lo que proyecta a 3/4, así que la ventana de
       proyección es 4/3 más ancha para que el recorte deje pasar lo que ahora cabe a los lados. */
    if (port_widescreen()) {
        b.x = b.x / 3 * 4;
    }
    /* Margen de vista (extras.rs): la ventana, más ancha en proporción a los píxeles de margen a cada lado de los 256
       de media pantalla, para que lo que queda junto a los lados se vea. */
    if (port_view_margin(0) != 0) {
        b.x = b.x / 256 * (256 + port_view_margin(0));
    }
#endif
    cam->view->up = a;
    cam->view->ext = b;
    cam->view->dist = g_DrawCtx.projDist << 16;
    cam->view->farDist = cam->viewDist << 16;
}

/* Crea el objeto cámara (bloque CameraCtl), con su modelo si el nivel trae MODEL_CAMERA (ObjDef_Find > 0: el índice 0
   no cuenta), y su vista. */
Obj *Camera_Create(void) {
    Obj *obj;
    s32 defIdx = ObjDef_Find(MODEL_CAMERA);

    if (defIdx > 0) {
        obj = Obj_Create(CREATE_RENDER, sizeof(CameraCtl), MODEL_CAMERA, RENDER_SHARED | RENDER_NO_OT, 0, 5, 0,
                         ObjDef_Get(defIdx));
        if (obj != NULL) {
            RenderObj *mdl = obj->render;

            obj->flags2 |= OBJ2_NO_AIM;
            if ((mdl != NULL) && (mdl->def != NULL)) {
                s16 anim;

                Obj_UpdateMatrix(obj);
                anim = obj->render->def->firstAnim;
                if (anim >= 0) {
                    Obj_SetAnim(obj, anim, 1, 0);
                    Obj_UpdateAnim(obj);
                }
                obj->onDraw = (void *) Camera_PoseModel;
            } else {
                obj->onDraw = NULL;
            }
            goto init;
        }
        goto fail;
    }
    obj = Obj_Create(0, sizeof(CameraCtl), -1, 0, 0, 0, 0, 0);
    if (obj != NULL) {
        CameraCtl *cam;

        obj->onDraw = NULL;
        obj->flags2 |= OBJ2_NO_AIM;
init:
        cam = obj->ctl;
        cam->view = View_Init(__builtin_new(0xF0));
        Camera_Init(obj);
#ifdef LEVEL2P
        Obj_UpdateBounds(obj);
#endif
    } else {
fail:
        obj = NULL;
    }
    return obj;
}

/* Giro que le falta al ángulo para mirar al objetivo (su espalda, si side no es 1). */
static __inline__ s32 inl_YawDiff(Obj *tgt, s32 yaw) {
    if (tgt->side == 1) {
        return tgt->rot.y - yaw;
    } else {
        s32 back = yaw + 0x8000000;

        return tgt->rot.y - back;
    }
}

/* Calcula el punto de mirada y el punto lateral según el modo. */
void Camera_UpdateLookAt(Obj *obj, Obj *tgt) {
    SVECTOR a;
    SVECTOR b;
    VECTOR tr;
    union { /* las de cada modo comparten la pila (en C++ se declaran dentro de su bloque) */
        MATRIX m;
        struct { VECTOR sc; VECTOR res; } s;
    } u;
    CameraCtl *c;

    c = obj->ctl;
    if (c->mode & CAM_ANIM) {
        /* Animada (y en LEVEL2P la del cuerpo, con su matriz): lookOff y sideOff girados con la cámara. */
        gte_SetRotMatrix(&obj->m);
        gte_SetTransMatrix(&obj->m);
#ifdef LEVEL2P
        setVector(&a, c->lookOff.x >> 16, c->lookOff.y >> 16, c->lookOff.z >> 16);
        gte_ldv0(&a);
        gte_rt();
        gte_stsv_mac(&a);
        setVec3(&c->look, a.vx << 16, a.vy << 16, a.vz << 16);
        c->lookHeight = a.vy;
        setVector(&a, c->sideOff.x >> 16, c->sideOff.y >> 16, c->sideOff.z >> 16);
        gte_ldv0(&a);
        gte_rt();
        gte_stsv_mac(&a);
        setVec3(&c->side, a.vx << 16, a.vy << 16, a.vz << 16);
    } else if (c->mode & CAM_BODY) {
        gte_SetRotMatrix(&((PlayerCtl *) tgt->ctl)->bodyMtx);
        gte_SetTransMatrix(&((PlayerCtl *) tgt->ctl)->bodyMtx);
#endif
        setVector(&a, c->lookOff.x >> 16, c->lookOff.y >> 16, c->lookOff.z >> 16);
        gte_ldv0(&a);
        gte_rt();
        gte_stsv_mac(&a);
        setVec3(&c->look, a.vx << 16, a.vy << 16, a.vz << 16);
        c->lookHeight = a.vy;
        setVector(&a, c->sideOff.x >> 16, c->sideOff.y >> 16, c->sideOff.z >> 16);
        gte_ldv0(&a);
        gte_rt();
        gte_stsv_mac(&a);
        setVec3(&c->side, a.vx << 16, a.vy << 16, a.vz << 16);
    } else if (c->mode & (CAM_FIRST_PERSON | CAM_TWO_PLAYER)) {
        /* Primera persona: delante del objetivo según la guiñada del jugador, a su altura. */
        s32 flag;

        memset(&tr, 0, sizeof(tr));
        setVector(&a, c->lookOff.x >> 16, 0, c->lookOff.z >> 16);
        setVector(&b, c->sideOff.x >> 16, 0, c->sideOff.z >> 16);
        c->lookYaw = ((PlayerCtl *) tgt->ctl)->yaw;
        u.m.m[0][0] = u.m.m[1][1] = u.m.m[2][2] = 0x1000;
        u.m.m[0][1] = u.m.m[0][2] = u.m.m[1][0] = u.m.m[1][2] = u.m.m[2][0] = u.m.m[2][1] = 0;
        RotMatrixY((c->lookYaw >> 16), &u.m);
        TransMatrix(&u.m, &tr);
        inl_PushMatrix();
        gte_SetRotMatrix(&u.m);
        gte_SetTransMatrix(&u.m);
        RotTransSV(&a, &a, &flag);
        RotTransSV(&b, &b, &flag);
        inl_PopMatrix();
        c->look.x = tgt->pos.x + (a.vx << 16);
        c->look.z = tgt->pos.z + (a.vz << 16);
        c->look.y = tgt->pos.y + c->lookOff.y;
        c->side.x = tgt->pos.x + (b.vx << 16);
        c->side.z = tgt->pos.z + (b.vz << 16);
        c->side.y = tgt->pos.y + (c->eyeHeight << 16);
    } else if (c->mode & CAM_FOLLOW_LOOK) {
        /* Sigue al objetivo más lookOff, suavizado (el punto lateral resta `look`, no `side`: así en el original). */
        c->look.x += ((tgt->pos.x + c->lookOff.x) - c->look.x) >> c->smoothLook;
        c->look.y += ((tgt->pos.y + c->lookOff.y) - c->look.y) >> c->smoothLook;
        c->look.z += ((tgt->pos.z + c->lookOff.z) - c->look.z) >> c->smoothLook;
        c->side.x += ((tgt->pos.x + c->sideOff.x) - c->look.x) >> c->smoothLook;
        c->side.y += ((tgt->pos.y + c->sideOff.y) - c->look.y) >> c->smoothLook;
        c->side.z += ((tgt->pos.z + c->sideOff.z) - c->look.z) >> c->smoothLook;
    } else if (c->mode & CAM_SMOOTH_LOOK) {
        /* Avanza (lookGoal - lookOff) >> smoothLook cada fotograma: así en el original, se desplaza a ritmo fijo en
           vez de acercarse a lookGoal. */
        c->look.x += (c->lookGoal.x - c->lookOff.x) >> c->smoothLook;
        c->look.y += (c->lookGoal.y - c->lookOff.y) >> c->smoothLook;
        c->look.z += (c->lookGoal.z - c->lookOff.z) >> c->smoothLook;
        c->side.x += (c->sideGoal.x - c->lookOff.x) >> c->smoothLook;
        c->side.y += (c->sideGoal.y - c->lookOff.y) >> c->smoothLook;
        c->side.z += (c->sideGoal.z - c->lookOff.z) >> c->smoothLook;
    } else if (c->mode & (CAM_TURN_LOOK | CAM_SIDE_LOOK)) {
        /* Gira con la guiñada del objetivo (con el retardo de yawShift, siempre 0: de golpe) y mira a lookOff
           girado. */
        static const VECTOR sc = { 0x1000, 0x1000, 0x1000 };
        MATRIX m2;
        s32 flag2;
        s32 d;
        s32 t;

        memset(&a, 0, sizeof(a));
        memset(&tr, 0, sizeof(tr));
        u.s.sc = sc;
        setVector(&b, c->lookOff.x >> 16, c->lookOff.y >> 16, c->lookOff.z >> 16);
        if (c->mode & CAM_SIDE_LOOK) {
            setVec3(&c->lookGoal, c->lookBase.x * tgt->side, c->lookBase.y, c->lookBase.z);
            t = inl_YawDiff(tgt, c->lookYaw);
        } else {
            t = inl_YawDiff(tgt, c->lookYaw);
        }
        d = t;
        while (d > 0x8000000) {
            d -= 0x10000000;
        }
        while (d < -0x8000000) {
            d += 0x10000000;
        }
        c->lookYaw += d >> c->yawShift;
        setVector(&a, 0, c->lookYaw >> 16, 0);
        RotMatrix(&a, &m2);
        TransMatrix(&m2, &tr);
        ScaleMatrix(&m2, &u.s.sc);
        inl_PushMatrix();
        gte_SetRotMatrix(&m2);
        gte_SetTransMatrix(&m2);
        RotTrans(&b, &u.s.res, &flag2);
        inl_PopMatrix();
        c->look.x += ((tgt->pos.x + (u.s.res.vx << 16)) - c->look.x) >> c->smoothLook;
        c->look.z += ((tgt->pos.z + (u.s.res.vz << 16)) - c->look.z) >> c->smoothLook;
        c->look.y += ((tgt->pos.y + (u.s.res.vy << 16)) - c->look.y) >> 1;
    }
}

/* Coloca el ojo (el propio objeto cámara) respecto a su objetivo según el modo. */
void Camera_Follow(Obj *obj, Obj *tgt) {
    CameraCtl *cam;
    s32 d;
    s32 t;
    s32 mode;

    cam = obj->ctl;
    mode = cam->mode;
    if (mode & CAM_ANIM) {
        /* Animada: el ojo es eyeOff girado con el propio objeto cámara, sin bajar de 0x55 sobre el suelo. */
        { /* con un bloque más, gcc deja libre su pila para las otras ramas (en cc1plus, sin él) */
            SVECTOR v;

            setVector(&v, cam->eyeOff.x >> 16, cam->eyeOff.y >> 16, cam->eyeOff.z >> 16);
            cam->eyeHeight = v.vy;
            gte_SetRotMatrix(&obj->m);
            gte_SetTransMatrix(&obj->m);
            gte_ldv0(&v);
            gte_rt();
            gte_stsv_mac(&v);
            cam->animEye.x = v.vx << 16;
            cam->animEye.z = v.vz << 16;
            if ((obj->floorY >> 16) - v.vy < 0x55) {
                cam->animEye.y = obj->floorY - 0x550000;
            } else {
                cam->animEye.y = v.vy << 16;
            }
        }
    } else if (mode & CAM_FIRST_PERSON) {
        /* Primera persona: a la altura de los ojos del objetivo. */
#ifdef LEVEL2P
        setVec3(&obj->pos, tgt->pos.x, tgt->pos.y + (cam->eyeHeight << 16), tgt->pos.z);
    } else if (mode & CAM_BODY) {
        /* LEVEL2P, cuerpo: eyeOff girado con la matriz del cuerpo del jugador (animEye). */
        {
            SVECTOR v;
            PlayerCtl *ctl = tgt->ctl;

            setVector(&v, cam->eyeOff.x >> 16, cam->eyeOff.y >> 16, cam->eyeOff.z >> 16);
            cam->eyeHeight = v.vy;
            gte_SetRotMatrix(&ctl->bodyMtx);
            gte_SetTransMatrix(&ctl->bodyMtx);
            gte_ldv0(&v);
            gte_rt();
            gte_stsv_mac(&v);
            setVec3(&cam->animEye, v.vx << 16, v.vy << 16, v.vz << 16);
            copyVec3(&obj->pos, &tgt->pos);
        }
    } else if (mode & CAM_TWO_PLAYER) {
#endif
        setVec3(&obj->pos, tgt->pos.x, tgt->pos.y + (cam->eyeHeight << 16), tgt->pos.z);
    } else if (mode & CAM_OFFSET) {
        /* Desplazada: va suavizada hacia el objetivo más eyeOff. */
        obj->move.x = ((tgt->pos.x + cam->eyeOff.x) - obj->pos.x) >> cam->smoothEye;
        obj->move.y = ((tgt->pos.y + cam->eyeOff.y) - obj->pos.y) >> cam->smoothEye;
        obj->move.z = ((tgt->pos.z + cam->eyeOff.z) - obj->pos.z) >> cam->smoothEye;
    } else if (mode & CAM_FIXED) {
        /* Fija: va suavizada a eyeGoal. */
        obj->move.x = (cam->eyeGoal.x - obj->pos.x) >> cam->smoothEye;
        obj->move.y = (cam->eyeGoal.y - obj->pos.y) >> cam->smoothEye;
        obj->move.z = (cam->eyeGoal.z - obj->pos.z) >> cam->smoothEye;
    } else if (mode & (CAM_SIDE_EYE | CAM_ORBIT)) {
        /* Lateral: toma la guiñada del objetivo (con el retardo de yawShift, que siempre es 0: de golpe) y pone el ojo
           en eyeOff girado; `side` es el punto lateral que fija el alabeo (Camera_BuildMatrix). */
        {
            SVECTOR v;
            VECTOR tr = {0, 0, 0, 0};
            SVECTOR side;
            SVECTOR up = {0, 0x1000, 0, 0};
            VECTOR r1;
            VECTOR r2;
            MATRIX m;
            s32 flag;

            v.vx = (cam->lookOff.x >> 16) - (cam->eyeOff.x >> 16);
            v.vy = (cam->lookOff.y >> 16) - (cam->eyeOff.y >> 16);
            v.vz = (cam->lookOff.z >> 16) - (cam->eyeOff.z >> 16);
            gte_ldopv1SV(&up);
            gte_ldopv2SV(&v);
            gte_op12();
            gte_stsv(&side);
            side.vy = (cam->eyeOff.y >> 16);
            setVector(&v, cam->eyeOff.x >> 16, cam->eyeOff.y >> 16, cam->eyeOff.z >> 16);
            if (cam->mode & CAM_SIDE_EYE) {
                setVec3(&cam->eyeGoal, cam->eyeBase.x * tgt->side, cam->eyeBase.y, cam->eyeBase.z);
                t = inl_YawDiff(tgt, cam->eyeYaw);
            } else {
                t = inl_YawDiff(tgt, cam->eyeYaw);
            }
            d = t;
            while (d > 0x8000000) {
                d -= 0x10000000;
            }
            while (d < -0x8000000) {
                d += 0x10000000;
            }
            cam->eyeYaw += d >> cam->yawShift;
            m.m[0][0] = m.m[1][1] = m.m[2][2] = 0x1000;
            m.m[0][1] = m.m[0][2] = m.m[1][0] = m.m[1][2] = m.m[2][0] = m.m[2][1] = 0;
            RotMatrixY((cam->eyeYaw >> 16), &m);
            TransMatrix(&m, &tr);
            inl_PushMatrix();
            gte_SetRotMatrix(&m);
            gte_SetTransMatrix(&m);
            RotTrans(&v, &r1, &flag);
            RotTrans(&side, &r2, &flag);
            inl_PopMatrix();
            Obj_SetPos(obj, tgt->pos.x + (r1.vx << 16), tgt->pos.y + cam->eyeOff.y, tgt->pos.z + (r1.vz << 16));
            setVec3(&cam->side, tgt->pos.x + (r2.vx << 16), obj->pos.y, tgt->pos.z + (r2.vz << 16));
        }
    } else if (mode & CAM_CHASE) {
        /* Persecución: igual que la lateral, pero sobre el suelo bajo el ojo (floorY, sin saltos bruscos) y
           suavizada. */
        VECTOR tr = {0, 0, 0, 0};
        SVECTOR pt;
        VECTOR r;
        MATRIX m;
        VECTOR pos;
        s32 flag;
        s32 dy;
        s32 x = abs((tgt->pos.x - tgt->prevPos.x) >> 16);
        s32 z = abs((tgt->pos.z - tgt->prevPos.z) >> 16);

        if (x + z >= 0x15) {
            if (cam->eyeGoal.x != cam->eyeBase.x) {
                cam->eyeGoal.x = cam->eyeBase.x;
            }
            if (cam->eyeGoal.z != cam->eyeBase.z) {
                cam->eyeGoal.z = cam->eyeBase.z;
            }
            if (cam->eyeGoal.y != cam->eyeBase.y) {
                cam->eyeGoal.y = cam->eyeBase.y;
            }
        }
        dy = abs((tgt->prevPos.y - tgt->pos.y) >> 16);
        pt.vx = cam->eyeExtraX + (cam->eyeOff.x >> 16);
        pt.vy = cam->eyeExtraY + (cam->eyeOff.y >> 16);
        pt.vz = cam->eyeExtraZ + (cam->eyeOff.z >> 16);
        if (cam->mode & CAM_SIDE_EYE) {
            setVec3(&cam->eyeGoal, cam->eyeBase.x * tgt->side, cam->eyeBase.y, cam->eyeBase.z);
            t = inl_YawDiff(tgt, cam->eyeYaw);
        } else {
            t = inl_YawDiff(tgt, cam->eyeYaw);
        }
        d = t;
        while (d > 0x8000000) {
            d -= 0x10000000;
        }
        while (d < -0x8000000) {
            d += 0x10000000;
        }
        cam->eyeYaw += d >> cam->yawShift;
        m.m[0][0] = m.m[1][1] = m.m[2][2] = 0x1000;
        m.m[0][1] = m.m[0][2] = m.m[1][0] = m.m[1][2] = m.m[2][0] = m.m[2][1] = 0;
        RotMatrixY((cam->eyeYaw >> 16), &m);
        TransMatrix(&m, &tr);
        inl_PushMatrix();
        gte_SetRotMatrix(&m);
        gte_SetTransMatrix(&m);
        RotTrans(&pt, &r, &flag);
        inl_PopMatrix();
        setVector(&pos, tgt->pos.x + (r.vx << 16), tgt->pos.y + cam->eyeGoal.y, tgt->pos.z + (r.vz << 16));
        cam->floorY = Coll_WorldFloorAt(&pos, 0, 1, 0, 0, 0) - 0x100;
        if (cam->floorY < (s16)((obj->pos.y >> 16) - 0x100)) {
            cam->floorY = cam->floorYPrev;
        }
        if ((obj->pos.y >> 16) - cam->floorY < 0x40) {
            cam->floorY -= 0x40;
        }
        if ((s16)((tgt->pos.y >> 16) + 0x200) < cam->floorY) {
            cam->floorY = (tgt->pos.y >> 16);
        }
        cam->floorYPrev = cam->floorY;
        if (!(obj->state & ST_SNAP_FLOOR)) {
            obj->move.x = ((tgt->pos.x + (r.vx << 16)) - obj->pos.x) >> cam->smoothEye;
            obj->move.y = ((((r.vy << 16) + (cam->floorY << 16) - obj->pos.y) + cam->eyeGoal.y) >> cam->smoothEye) + (cam->eyeExtraY << 16) - (dy << 16);
            obj->move.z = ((tgt->pos.z + (r.vz << 16)) - obj->pos.z) >> cam->smoothEye;
        } else {
            obj->move.x = ((tgt->pos.x + (r.vx << 16)) - obj->pos.x) >> cam->smoothEye;
            obj->move.y = 0;
            obj->move.z = ((tgt->pos.z + (r.vz << 16)) - obj->pos.z) >> cam->smoothEye;
            obj->pos.x += obj->move.x >> cam->snapShift;
            obj->pos.z += obj->move.z >> cam->snapShift;
            obj->state &= ~ST_SNAP_FLOOR;
        }
    }
}

/* La cámara pasa a seguir a ese objeto: handle del objetivo en la cámara y handle de la cámara en el objetivo. */
void Camera_SetTarget(Obj *obj, Obj *target, s32 *look) {
    CameraCtl *cam;
    PlayerCtl *ctl;
    Obj *old;

    cam = obj->ctl;
    old = inl_ObjFromHandle(cam->hTarget);
    if (inl_ObjFromHandle(cam->hTarget) != NULL && (old->flags & OBJ_PLAYER)) {
        ctl = old->ctl;
        Handle_Set(&ctl->hCamera, NULL);
    }
    Handle_Set(&cam->hTarget, target);
    if (look != NULL) {
        setVec3(&cam->lookOff, look[0], look[1], look[2]);
    }
    if (target->flags & OBJ_PLAYER) {
        ctl = target->ctl;
        Handle_Set(&ctl->hCamera, obj);
    }
}

/* Matriz de vista a partir de ojo, mirada y punto lateral. */
void Camera_BuildMatrix(CamXform *xform, Obj *obj) {
    CameraCtl *cam;

    cam = obj->ctl;
    {
        VECTOR d;
        VECTOR dn;
        VECTOR r;
        VECTOR up = { 0, 0x1000, 0 };
        VECTOR neg;
        VECTOR out;
        VECTOR e;
        VECTOR en;
        MATRIX *m;

        setVector(&d, xform->look[0] - xform->eye[0], xform->look[1] - xform->eye[1], xform->look[2] - xform->eye[2]);
        setVector(&e, (cam->side.x >> 16) - xform->eye[0], (cam->side.y >> 16) - xform->eye[1],
                  (cam->side.z >> 16) - xform->eye[2]);
        m = &xform->m;
        /* Ejes de la vista: adelante hacia la mirada, arriba perpendicular a ella y al punto lateral, y derecha. Las
           filas van al doble y la de arriba a 5/8 de eso: los píxeles de 512 x 240 son más altos que anchos. */
        VectorNormal(&e, &en);
        VectorNormal(&d, &dn);
        OuterProduct12(&dn, &en, &up);
        OuterProduct12(&up, &dn, &r);
        m->m[0][0] = r.vx * 2;
        m->m[0][1] = r.vy * 2;
        m->m[0][2] = r.vz * 2;
        m->m[1][0] = (up.vx * 5 / 8) << 1;
        m->m[1][1] = (up.vy * 5 / 8) << 1;
        m->m[1][2] = (up.vz * 5 / 8) << 1;
        m->m[2][0] = dn.vx * 2;
        m->m[2][1] = dn.vy * 2;
        m->m[2][2] = dn.vz * 2;
        m->t[0] = 0;
        m->t[1] = 0;
        m->t[2] = 0;
        /* Traslación: el ojo, girado y con el signo cambiado. */
        setVector(&neg, -xform->eye[0], -xform->eye[1], -xform->eye[2]);
        ApplyMatrixLV(m, &neg, &out);
        m->t[0] = out.vx;
        m->t[1] = out.vy;
        m->t[2] = out.vz;
    }
}

/* Monta la matriz de vista y pasa a la vista ojo, mirada, punto lateral, distancia de visión y la de proyección (el zoom
   del jugador al que sigue) para recalcular sus planos. */
void Camera_UpdateView(Obj *obj) {
    CameraCtl *cam;
    CamXform *xform;
    Vec3 pos;
    Vec3 at;
    Vec3 t;
    Vec3 side;

    cam = obj->ctl;
    xform = &cam->xform;
    /* En los modos animados el ojo es animEye; si no, la posición del objeto. */
    if (cam->mode & (CAM_ANIM | CAM_BODY)) {
        xform->eye[0] = cam->animEye.x >> 16;
        xform->eye[1] = cam->animEye.y >> 16;
        xform->eye[2] = cam->animEye.z >> 16;
    } else {
        xform->eye[0] = obj->pos.x >> 16;
        xform->eye[1] = obj->pos.y >> 16;
        xform->eye[2] = obj->pos.z >> 16;
    }
    xform->look[0] = cam->look.x >> 16;
    xform->look[1] = cam->look.y >> 16;
    xform->look[2] = cam->look.z >> 16;
    xform->twist = cam->twist >> 16;
    Camera_BuildMatrix(xform, obj);
    /* La vista de recorte: el ojo es el de la animación (CAM_ANIM, CAM_BODY) o la posición de la cámara; abajo, la
       distancia de proyección con el zum del jugador. */
    if (cam->mode & (CAM_ANIM | CAM_BODY)) {
        copyVec3(&pos, &cam->animEye);
    } else {
        copyVec3(&pos, &obj->pos);
    }
    memset(&t, 0, sizeof(t));
    copyVec3(&t, &cam->look);
    at = t;
    memset(&side, 0, sizeof(side));
    copyVec3(&side, &cam->side);
    t = side;
    cam->view->look = at;
    cam->view->eye = pos;
    cam->view->side = t;
    cam->view->farDist = cam->viewDist << 16;
    cam->view->dist = ((PlayerCtl *) inl_ObjFromHandle(cam->hTarget)->ctl)->zoom << 16;
    View_BuildFrustum(cam->view);
}

#ifdef LEVEL2P
ASM_PAD(1);
#endif
