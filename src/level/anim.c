/* Animación de los objetos (avance, giros, disparadores) y movimiento de la IA por ella. */
#include "game.h"

VECTOR *ApplyRotMatrix(SVECTOR *, VECTOR *);

/* Mueve el objeto lo que avanza el fotograma actual de su animación. Solo con OBJ_ANIM_MOTION. */
void Obj_ApplyAnimMotion(Obj *obj) {
    SVECTOR sv;
    VECTOR v;
    s32 z;
    s32 y;
    s32 x;
    s32 scale;
    RenderObj *mdl = obj->render;
    PoseSel *sel = &mdl->sel[0];

    if (!(obj->flags & OBJ_ANIM_MOTION)) {
        return;
    }
    if (sel->frame < 0) {
        return;
    }
    /* Avance del fotograma: del cuadro de vértices o del de la pose (que da además la raíz del esqueleto). Si sube,
       el objeto deja el suelo. */
    if (mdl->skel == 0) {
        VertFrame *f = &mdl->def->vertAnims[sel->anim].frames[sel->frame];

        x = f->motion.x;
        y = f->motion.y;
        z = f->motion.z;
    } else {
        PoseFrame *f = &mdl->poseAnims[sel->anim]->frames[sel->frame];

        mdl->rootPos.vx = f->root.x;
        obj->render->rootPos.vy = obj->render->poseAnims[sel->anim]->frames[sel->frame].root.y;
        obj->render->rootPos.vz = obj->render->poseAnims[sel->anim]->frames[sel->frame].root.z;
        x = f->motion.x;
        y = f->motion.y;
        z = f->motion.z;
    }
    if (y < 0) {
        Obj_LeaveGround(obj);
    }
    /* Escalado por velScale, guardado en animStepX/Y/Z y girado a los ejes del mundo. */
    gte_SetRotMatrix(&obj->m);
    scale = obj->velScale;
    if (scale != 0x10000) {
        x = (x * scale) >> 16;
        y = (y * scale) >> 16;
        z = (z * scale) >> 16;
    }
    sv.vx = x;
    obj->animStepX = x;
    sv.vy = y;
    obj->animStepY = y;
    sv.vz = z;
    obj->animStepZ = z;
    ApplyRotMatrix(&sv, &v);
    obj->move.x += v.vx << 16;
    obj->move.y += v.vy << 16;
    obj->move.z += v.vz << 16;
}

/* Arranca una animación en un canal si las máscaras del canal la dejan o si se fuerza. */
s32 Obj_SetAnim(Obj *obj, s32 anim, s32 force, s32 slot) {
    AnimChan *chan;
    u32 i;
    s32 r = 0;
    s32 ok = 0;
    AnimDef *anims = &obj->render->def->anims[(s16) anim];

    if ((s16) anim < 0) {
        return r;
    }
#ifdef PORT
    /* Hay modelos sin animaciones con firstAnim 0 (un recogible de la misión 1): en la PS1, `anims` apunta a la
       memoria baja y lo que se lee de ahí no llega a usarse. */
    if (obj->render->def->anims == NULL) {
        return r;
    }
#endif
    chan = &obj->chan[slot];
    /* Una clase que el canal deja mezclar: arranca guardando la pose (o los vértices) actual para fundirse con ella
       en 4 fotogramas. */
    if (force == 0 && (anims->classes & chan->blendMask)) {
        chan->anim = anims;
        chan->animIdx = anim;
        chan->pos = (AnimOp *) anims->cmds;
        ok = 1;
        if (obj->render->skel != 0) {
            obj->render->prevRootPos = obj->render->rootPos;
            if (obj->render->pose != NULL) {
                memcpy(obj->render->prevPose, obj->render->pose, obj->render->numJoints * sizeof(Quat));
            }
        } else {
            memcpy(obj->render->prevVerts, obj->render->verts, obj->render->numVerts * 8);
        }
        obj->render->blend = 4;
        obj->render->blendFrameFix = -1;
    /* Forzada, una clase que corta la actual o un canal libre sin bloqueo: arranca sin mezcla. */
    } else if (force != 0 || (anims->classes & chan->cutMask)
               || (!(anims->classes & chan->lockMask) && !(anims->classes & chan->lockMask2) && chan->anim == 0)) {
        chan->anim = anims;
        chan->animIdx = anim;
        chan->pos = (AnimOp *) anims->cmds;
        ok = 1;
        obj->render->blend = 0;
    }
    /* Arrancada: las máscaras vuelven a las de por defecto y, en el canal 0, las piezas a su tipo y los disparadores
       de animación a los del modelo (tantos como quepan en el objeto; el resto, apagados). */
    if (ok != 0) {
        obj->accel = 0;
        chan->cutMask = 0;
        chan->blendMask = -1;
        chan->lockMask = 0;
        chan->lockMask2 = 0;
        obj->sidePrev = obj->side;
        if (slot == 0) {
            ObjDef *def;

            Obj_SetPartKinds(obj, -1, -1, -1, -1);
            def = obj->render->def;
            ok = def->numTriggers; /* `ok` pasa a ser el número de disparadores del modelo */
            if (ok != 0) {
                if (obj->numTriggers < ok) {
                    memcpy(chan->trig, def->triggers, obj->numTriggers * 0x3C);
                } else {
                    memcpy(chan->trig, def->triggers, ok * 0x3C);
                    for (i = ok; i < obj->numTriggers; i++) {
                        chan->trig[i].flags = 0;
                    }
                }
            } else {
                for (i = 0; i < obj->numTriggers; i++) {
                    chan->trig[i].flags = 0;
                }
            }
        } else {
            for (i = 0; i < obj->numTriggers; i++) {
                chan->trig[i].flags = 0;
            }
        }
        r = 1;
        chan->toFrame = -1;
        chan->wait = 0;
        chan->depth = 0;
    }
    return r;
}

/* Relocaliza el fichero de animaciones de un ObjDef. Tabla de programas y disparadores iniciales. */
s32 ObjDef_RelocAnims(ObjDef *def) {
    s32 pad[4];
    s32 r = 0;
    AnimFile *animFile = def->animFile;

    if (animFile != NULL) {
        s32 i;
        u8 *d = (u8 *) animFile;
        AnimFile *h = (AnimFile *) d;

        if ((def->numTriggers) != 0) {
            for (i = r; i < def->numTriggers; i++) {
                def->triggers[i].flags = 0;
            }
        }
        def->numAnims = h->numAnims;
        def->firstAnim = h->firstAnim;
        def->anims = h->anims;
        for (i = 0; i < def->numAnims; i++) {
            def->anims[i].cmds = OFF_PTR(d, def->anims[i].cmds);
        }
    } else {
        r = -1;
        def->animFile = 0;
    }
    return r;
}

/* Ángulo en el plano hacia otro objeto relativo a hacia dónde mira. */
s16 Obj_AngleTo(Obj *obj, Obj *target) {
    SVECTOR d;
    s16 r;
    s32 base = obj->rot.y >> 16;

    d.vx = (target->pos.x - obj->pos.x) >> 16;
    d.vz = (target->pos.z - obj->pos.z) >> 16;
    r = ratan2(d.vx, d.vz) - base;
    while (r < -0x800) {
        r += 0x1000;
    }
    while (r > 0x800) {
        r -= 0x1000;
    }
    return r;
}

/* Avanza los dos canales de animación (Obj.chan); al acabar el clip del canal 0
 * elige otro al azar de la tabla del modelo. */
void Obj_UpdateAnim(Obj *obj) {
    s32 start;
    u16 len;
    s32 i;
    s32 j = 0;
    RenderObj *mdl = obj->render;

    WHILE(j < 2) {
        if (obj->chan[j].anim != NULL) {
            AnimChan *chan = &obj->chan[j];
            AnimOp *t = chan->pos;
            PoseSel *sel = &mdl->sel[0];

            /* Espera pendiente, o un fotograma más hasta toFrame (con su movimiento); si no, se ejecutan órdenes de
               la animación hasta que una pide esperar. */
            if (chan->wait > 0) {
                chan->wait--;
            } else if (chan->toFrame > sel->frame) {
                sel->frame++;
                if (obj->render->blend > 0) {
                    obj->render->blend--;
                }
                chan->wait = 0;
                Obj_ApplyAnimMotion(obj);
            } else {
                s32 done;

                chan->toFrame = -1;
                done = 0;
                WHILE(!done) {
                    u16 old;

                    if (chan->depth != 0) {
                        s32 k = chan->depth - 1;
                        start = (s32) chan->calls[k].cmds;
                    } else {
                        start = (s32) chan->anim->cmds;
                    }
                    if (chan->depth != 0) {
                        s32 k = chan->depth - 1;
                        len = chan->calls[k].numCmds;
                    } else {
                        len = chan->anim->numCmds;
                    }
                    /* Fin de las órdenes (de la subrutina o de la animación): el canal 1 se queda libre; el 0 elige
                       otra del modelo al azar según su probabilidad acumulada (`chance`), o la 0. */
                    if ((((s32) t - start) >> 2) >= len) {
                        ObjDef *def;
                        s32 r;
                        s32 found;

                        obj->chan[j].anim = NULL;
                        obj->chan[j].animIdx = -1;
                        obj->render->sel[0].anim = -1;
                        obj->render->sel[0].frame = 0;
                        if (j != 0) {
                            break;
                        }
                        found = 0;
                        r = (rand() * 100) / 32767;
                        def = mdl->def;
                        for (i = 0; i < def->numAnims; i++) {
                            if (r < def->anims[i].chance) {
                                Obj_SetAnim(obj, (s16) i, 0, 0);
                                found = 1;
                                break;
                            }
                        }
                        if (!found) {
                            Obj_SetAnim(obj, 0, 0, 0);
                        }
                        chan = &obj->chan[j];
                        sel = &mdl->sel[0];
                        t = chan->pos;
                    }
                    /* Una orden puede cambiar de animación: entonces se toman de nuevo el canal y la pose. */
                    old = obj->chan[j].animIdx;
                    done = Anim_Exec(&t, obj, chan, sel, 0, j);
                    if (obj->chan[j].animIdx != (s16) old) {
                        chan = &obj->chan[j];
                        sel = &mdl->sel[0];
                    }
                    chan->pos = t;
                }
            }
        /* El canal 0 nunca se queda sin animación. La función no devuelve nada. */
        } else if (j == 0) {
            Obj_SetAnim(obj, 0, 0, 0);
        }
        j++;
    }
}

/* Recorre los disparadores de los dos canales de animación y aplica, en cada canal, el primero que se cumple; si ya
   aplicó uno en el canal 0, el canal 1 se deja de mirar en su primer hueco (`found` no se reinicia). */
s32 Obj_CheckAnimTriggers(Obj *obj) {
    PoseSel *sel;
    s32 j;
    s32 v;
    s32 *cmds;
    s32 found = 0;
    s32 pad = 0;

    if (obj->flags & OBJ_PLAYER) {
        pad = ((PlayerCtl *) obj->ctl)->pad;
    }
    /* Mientras duran sus contadores, los toques y los golpes recientes no cuentan para los disparadores. */
    if (obj->touchMuteFrames > 0) {
        obj->state &= ~(ST_TOUCHED_BACK | ST_TOUCHED_FRONT);
        obj->touchMuteFrames--;
    }
    if (obj->invulnFrames > 0) {
        obj->state &= ~(ST_HIT_BACK | ST_HIT_FRONT | ST_HIT_ABOVE | ST_HIT_BELOW | ST_HIT_PART9 | ST_HIT_PART6);
        obj->invulnFrames--;
    }
    j = 0;
    WHILE(j < 2) {
        if (obj->chan[j].anim != NULL) {
            u32 n = 0;
            AnimChan *chan = &obj->chan[j];

            sel = &obj->render->sel[0];
            /* El primer disparador del canal que cumple todas sus condiciones (botones, flancos, bits de estado,
               peticiones y guion, todos o ninguno) se aplica y se acaba. */
            for (;; n++) {
                s32 flags;

                if (n >= obj->numTriggers) {
                    break;
                }
                flags = chan->trig[n].flags;
                if (flags != 0) {
                    AnimTrigger *trig;
                    AnimOp *arg;
                    s32 edge = (chan->trig[n].mode & 0xC0) != 0;

                    if ((flags & TRIG_BUTTONS) && PadButtonsPressed(pad, chan->trig[n].buttons, edge, 0) == 0) {
                        continue;
                    }
                    if ((flags & TRIG_EDGE) && edge) {
                        s32 m = chan->trig[n].edge;
                        s32 h = g_PadButtons[pad] & m;
                        s32 ok = !h && (g_PadPrevButtons[pad] & m);

                        if (!ok || h) {
                            continue;
                        }
                    }
                    if (flags & TRIG_STATE_ALL) {
                        v = chan->trig[n].stateAll;
                        if ((v & obj->state) != v) {
                            continue;
                        }
                    }
                    if ((flags & TRIG_STATE_NONE) && (chan->trig[n].stateNone & obj->state)) {
                        continue;
                    }
                    if (flags & TRIG_REQUEST_ALL) {
                        v = chan->trig[n].requestAll;
                        if ((v & obj->request) != v) {
                            continue;
                        }
                    }
                    if ((flags & TRIG_REQUEST_NONE) && (chan->trig[n].requestNone & obj->request)) {
                        continue;
                    }
                    if (flags & TRIG_SCRIPT_ALL) {
                        v = chan->trig[n].scriptAll;
                        if ((v & obj->scriptFlags) != v) {
                            continue;
                        }
                    }
                    if ((flags & TRIG_SCRIPT_NONE) && (chan->trig[n].scriptNone & obj->scriptFlags)) {
                        continue;
                    }
                    trig = &chan->trig[n];
                    arg = (AnimOp *) &trig->opArg;
                    switch (trig->type) {
                    case 0x38: /* orden 56 (llamada): desde un disparador no hace nada */
                        break;
                    case 0x26: /* orden 38 (salto): el canal sigue en esa orden del programa */
                        cmds = chan->anim->cmds;
                        chan->pos = (AnimOp *) (cmds + trig->opArg);
                        chan->toFrame = -1;
                        chan->wait = 0;
                        chan->depth = 0;
                        break;
                    default: /* cualquier otra orden se ejecuta ahí mismo */
                        Anim_Exec(&arg, obj, chan, sel, 0, j);
                        break;
                    }
                    found = 1;
                }
                if (found) {
                    break;
                }
            }
        }
        j++;
    }
    return found;
}

/* Gira al objeto para bordear la pared que tiene delante o a un lado (`status` 4, 8, 0x10); devuelve 1 si no hay ninguna. */
s32 Ai_AvoidWalls(Obj *obj, s32 unused, s32 unused2) {
    s32 ret = 1;
    AiBlock *ai = obj->ai;
    s32 status = ai->status;
    AiWalls *walls = &ai->walls;

    /* Paredes a los dos lados: cuenta solo la más cercana. */
    if ((status & (AIS_WALL_SIDE1 | AIS_WALL_SIDE2)) == (AIS_WALL_SIDE1 | AIS_WALL_SIDE2)) {
        status &= walls->hit[1].dist <= walls->hit[2].dist ? ~AIS_WALL_SIDE2 : ~AIS_WALL_SIDE1;
    }
    /* Pared delante: se pone paralelo a ella (un cuarto de vuelta desde su normal), hacia el lado contrario a la
       pared lateral o, sin ella, según de qué lado la cortó el rayo. No gira si ya giraba al otro lado. Solo una pared
       lateral: paralelo a ella. */
    if (status & AIS_WALL_AHEAD) {
        obj->spin.y = 0;
        if (status & AIS_WALL_SIDE2) {
            if (!(status & AIS_TURN_MINUS)) {
                obj->rot.y = (ratan2(walls->hit[0].plane.vx, walls->hit[0].plane.vz) + 0x400) << 16;
            }
            ai->status &= ~AIS_TURN_PLUS;
        /* Delante y al lado 1: paralelo a la de delante, hacia el otro lado. */
        } else if (status & AIS_WALL_SIDE1) {
            if (!(status & AIS_TURN_PLUS)) {
                obj->rot.y = (ratan2(walls->hit[0].plane.vx, walls->hit[0].plane.vz) - 0x400) << 16;
            }
            ai->status &= ~AIS_TURN_MINUS;
        } else {
            s32 a;
            s32 angle = ratan2(walls->hit[0].plane.vx, walls->hit[0].plane.vz);
            s32 x = walls->hit[0].cross;

            if (x < 0) {
                a = angle + 0x400;
                ai->status &= ~AIS_TURN_PLUS;
            } else if (x > 0) {
                a = angle - 0x400;
                ai->status &= ~AIS_TURN_MINUS;
            } else {
                a = angle + 0x400;
                ai->status &= ~AIS_TURN_PLUS;
            }
            obj->rot.y = a << 16;
        }
        ret = 0;
    } else if (status & AIS_WALL_SIDE1) {
        if (!(status & AIS_TURN_PLUS)) {
            obj->rot.y = (ratan2(walls->hit[1].plane.vx, walls->hit[1].plane.vz) - 0x400) << 16;
        }
        ai->status &= ~AIS_TURN_MINUS;
        ret = 0;
    } else if (status & AIS_WALL_SIDE2) {
        if (!(status & AIS_TURN_MINUS)) {
            obj->rot.y = (ratan2(walls->hit[2].plane.vx, walls->hit[2].plane.vz) + 0x400) << 16;
        }
        ai->status &= ~AIS_TURN_PLUS;
        ret = 0;
    }
    return ret;
}

/* Gira al objeto hacia `to` (su frente es `dir`), como mucho `turn` por fotograma, y frena y encoge sus radios al
   acercarse (`slowDist`); deja en `status` el lado y, con AI_WALLS, bordea antes las paredes (Ai_AvoidWalls). */
void Ai_TurnToward(Obj *obj, SVECTOR *dir, SVECTOR *to, s16 turn, s32 dist) {
    VECTOR cross;
    s32 n;
    s32 dot;
    AiBlock *ai = obj->ai;

    gte_ldopv1SV(dir);
    gte_ldopv2SV(to);
    gte_op12();
    gte_stlvnl(&cross);
    /* Dentro de slowDist, velocidad y radios bajan en proporción a la distancia; fuera, vuelven a los de crucero (el
       original restaura boundRadius y no wallRadius, que se queda reducido). */
    n = ai->slowDist;
    if (n != 0) {
        if (dist <= n) {
            s32 m = (dist << 16) / n;

            ai->speed = obj->velScale = m;
            obj->radius = (ai->radius * obj->velScale) >> 16;
            obj->wallRadius = (ai->wallRadius * obj->velScale) >> 16;
            ai->wallProbe[ai->wallSide] = (ai->wallProbeBase[ai->wallSide] * obj->velScale) >> 16;
        } else {
            obj->velScale = 0x10000;
            ai->speed = ai->cruiseSpeed;
            obj->radius = ai->radius;
            obj->boundRadius = ai->boundRadius;
            ai->wallProbe[ai->wallSide] = ai->wallProbeBase[ai->wallSide];
        }
    }
    /* El producto vectorial (en Y, el seno del ángulo que falta) se reduce más de lejos, para girar más suave. */
    if (dist > 2000) {
        cross.vx >>= 2;
        cross.vy >>= 2;
        cross.vz >>= 2;
    } else {
        cross.vx >>= 1;
        cross.vy >>= 1;
        cross.vz >>= 1;
    }
    /* Giro hacia el lado del producto, como mucho `turn`; casi alineado, solo gira (entero) si el destino queda
       detrás. */
    if (cross.vy < -32) {
        ai->status |= AIS_TURN_MINUS;
        if (cross.vy + turn < 0) {
            turn = -turn;
        } else {
            turn = cross.vy;
        }
    } else if (cross.vy > 32) {
        ai->status |= AIS_TURN_PLUS;
        if (cross.vy - turn <= 0) {
            turn = cross.vy;
        }
    } else {
        gte_ldsvrtrow0(to);
        gte_ldsv(dir);
        gte_rtir_sf0();
        gte_mfc2_nop(dot, 25);
        if (dot < 0) {
            if (cross.vy < 0) {
                turn = -turn;
                ai->status |= AIS_TURN_MINUS;
            } else {
                ai->status |= AIS_TURN_PLUS;
            }
        } else {
            turn = 0;
        }
    }
    /* Las paredes pueden cambiar la orientación y borrar el lado; si queda alguno, se aplica el giro con el ángulo
       en ±media vuelta. */
    if (ai->modes & AI_WALLS) {
        Ai_AvoidWalls(obj, ai->speed, ai->wallSide);
    }
    if (ai->status & (AIS_TURN_PLUS | AIS_TURN_MINUS)) {
        s32 r;

        obj->rot.y += turn << 16;
        r = obj->rot.y;
        while (r < -0x8000000) {
            r += 0x10000000;
        }
        while (r > 0x8000000) {
            r -= 0x10000000;
        }
        obj->rot.y = r;
    }
}

/* Comportamientos 1 y 0x4000: gira hacia el objeto perseguido (`targetObj`) o, con `back`, le da la espalda. */
void Ai_Chase(Obj *obj, Obj *target, s32 var, s32 back) {
    SVECTOR dir;
    SVECTOR to;
    u16 turn = obj->ai->turnRate;

    if (target == 0 || (target->flags & (OBJ_DELETED | OBJ_BROKEN))) {
        obj->state |= ST_TARGET_GONE;
        return;
    }
    if (back) {
        setVector(&dir, -obj->m.m[0][2], 0, -obj->m.m[2][2]);
    } else {
        setVector(&dir, obj->m.m[0][2], 0, obj->m.m[2][2]);
    }
    setVector(&to, (target->pos.x >> 16) - (obj->pos.x >> 16), 0, (target->pos.z >> 16) - (obj->pos.z >> 16));
    Ai_TurnToward(obj, &dir, &to, turn, inl_Dist(&to));
}

/* AI_SCENE_POINT: va al punto de la escena `pointIdx`, pasando antes por su punto de aproximación; escribe la distancia que falta en la variable `distVar` del objeto y pone Obj.state 0x400000 al llegar. */
void Ai_GoToScenePoint(Obj *obj, s32 pointIdx, s32 distVar, s16 arriveDist) {
    SVECTOR a;
    SVECTOR d;
    SVECTOR dir;
    SVECTOR pd;
    AiBlock *ai = obj->ai;
    ScenePoint *points = ((SceneCtl *) g_pSceneObj->ctl)->points;
    s16 turn = 0x100;
    s32 dist;

    /* El destino: el punto de aproximación mientras dure, si no el del sitio; la distancia en planta va a la
       variable. */
    if (ai->approach != 0) {
        setVector(&a, ai->approachX, points[pointIdx].pos.vy, ai->approachZ);
    } else {
        copyVector(&a, &ai->target);
    }
    setVector(&d, a.vx - (obj->pos.x >> 16), 0, a.vz - (obj->pos.z >> 16));
    setVector(&dir, obj->m.m[0][2], 0, obj->m.m[2][2]);
    dist = inl_Dist(&d);
    Obj_SetVar(obj, distVar, dist);
    /* La aproximación se da por hecha al llegar o al pasar ya por delante del punto (producto con su dirección); en
       el sitio, la distancia a 0 y ST_POINT_REACHED. */
    pd = points[pointIdx].dir;
    pd.vy = 0;
    if (ai->approach != 0) {
        SVECTOR n;

        setVector(&n, -d.vx, -d.vy, -d.vz);
        if (dist < arriveDist || inl_DotSV(&pd, &n) < 0) {
            ai->approach = 0;
        }
    } else if (dist < arriveDist) {
        Obj_SetVar(obj, distVar, 0);
        obj->state |= ST_POINT_REACHED;
    }
    Ai_TurnToward(obj, &dir, &d, turn, dist);
}

/* Comportamiento 0x1000: va hacia un punto y marca la llegada (`state` 0x400000) a menos de `arriveDist`. */
void Ai_GoToPoint(Obj *obj, SVECTOR *tgt, s32 var, s16 arriveDist) {
    SVECTOR d;
    SVECTOR dir;
    s32 k;

    setVector(&d, tgt->vx - (obj->pos.x >> 16), 0, tgt->vz - (obj->pos.z >> 16));
    setVector(&dir, obj->m.m[0][2], 0, obj->m.m[2][2]);
    k = inl_Dist(&d);
    Obj_SetVar(obj, var, k);
    if (k < arriveDist) {
        Obj_SetVar(obj, var, 0);
        obj->state |= ST_POINT_REACHED;
    }
    Ai_TurnToward(obj, &dir, &d, 0x100, k);
}

/* Comportamiento 2: sigue los puntos de su ruta (`g_Paths[path]`), en bucle o ida y vuelta según `pathMode`. */
void Ai_FollowPath(Obj *obj) {
    AiBlock *ai = obj->ai;
    s32 moved;
    s32 dist;
    SVECTOR d;
    SVECTOR dir;
    SVECTOR mv;
    Path *path = ELEM(g_Paths, ai->path);
    PathPoint *pts = path->points;
    s16 n = path->numPoints;

    setVector(&mv, (obj->pos.x >> 16) - (obj->prevPos.x >> 16), 0, (obj->pos.z >> 16) - (obj->prevPos.z >> 16));
    moved = inl_Dist(&mv);
    /* Avanza de punto mientras el actual quede a menos de lo recorrido en este fotograma, a menos de 76 o ya pasado
       (detrás según el tramo desde el anterior). */
    while (1) {
        s32 prev = ai->waypoint;
        PathPoint *pt = &pts[prev];
        PathPoint *from;
        s32 dot;
        SVECTOR seg;

        setVector(&d, pt->x - (obj->pos.x >> 16), 0, pt->z - (obj->pos.z >> 16));
        dist = inl_Dist(&d);
        prev -= ai->pathStep; /* hasta aquí `prev` era el punto actual */
        if (prev < 0) {
            prev = 1;
        } else if (prev >= n) {
            prev = n - 2;
        }
        from = &pts[prev];
        setVector(&seg, pt->x - from->x, 0, pt->z - from->z);
        dot = inl_DotRow(&d, &seg);
        if (moved < dist && dist >= 0x4C && dot > 0) {
            break;
        }
        /* Siguiente punto según el modo, con ST_POINT_REACHED o, en los extremos, ST_PATH_END/ST_PATH_START. */
        switch (ai->pathMode) {
        case PATH_FORWARD:
            if (ai->waypoint >= n - 1) {
                obj->state |= ST_PATH_END;
                ai->waypoint = 0;
            } else {
                obj->state |= ST_POINT_REACHED;
                ai->waypoint++;
            }
            break;
        case PATH_BACKWARD:
            if (ai->waypoint <= 0) {
                obj->state |= ST_PATH_START;
                ai->waypoint = n - 1;
            } else {
                obj->state |= ST_POINT_REACHED;
                ai->waypoint--;
            }
            break;
        case PATH_PINGPONG:
            if (ai->waypoint <= 0) {
                obj->state |= ST_PATH_START;
                ai->waypoint = 1;
                ai->pathStep = 1;
            } else if (ai->waypoint >= n - 1) {
                obj->state |= ST_PATH_END;
                ai->waypoint = n - 2;
                ai->pathStep = -1;
            } else {
                obj->state |= ST_POINT_REACHED;
                ai->waypoint += ai->pathStep;
            }
            break;
        }
    }
    /* Gira hacia el punto, como mucho 0xC0 por fotograma. La función no devuelve nada. */
    setVector(&dir, obj->m.m[0][2], 0, obj->m.m[2][2]);
    Ai_TurnToward(obj, &dir, &d, 0xC0, dist);
}

/* Paso de IA de un objeto con AiBlock: guarda su posición y corre los comportamientos que pide `modes`. */
void Ai_Step(Obj *obj) {
    s32 *e; /* variable del objeto de cada comportamiento, desde AiBlock.chaseVar - 1: e[bit + 1] (AI_CHASE2 usa
               también e[1], la de AI_CHASE) */
    AiBlock *ai = obj->ai;
    s32 modes = ai->modes;

    copyVec3(&ai->last, &obj->pos);
    ai->status &= ~(AIS_TURN_PLUS | AIS_TURN_MINUS);
    e = &ai->chaseVar - 1;
    if (!(ai->modes & AI_WALLS)) {
        ai->status &= ~(AIS_WALL_AHEAD | AIS_WALL_SIDE1 | AIS_WALL_SIDE2);
    }
    if (modes & AI_CHASE) {
        Ai_Chase(obj, ai->targetObj, e[1], 0);
    }
    if (modes & AI_CHASE2) {
        Ai_Chase(obj, ai->targetObj, e[1], 1);
    }
    if (modes & AI_POINT) {
        Ai_GoToPoint(obj, (SVECTOR *) obj->ai->goalPoint, e[13], obj->ai->arriveDist);
    }
    if (modes & AI_SCENE_POINT) {
        Ai_GoToScenePoint(obj, ai->pointIdx, e[12], ai->arriveDist);
    }
    if (modes & AI_WALLS) {
        if (!(modes & AI_MOVES)) {
            Ai_AvoidWalls(obj, ai->speed, ai->wallSide);
        }
    }
    if (modes & AI_PATH) {
        Ai_FollowPath(obj);
    }
    obj->ai->status &= ~AIS_TURNED_OBJ;
}

/* Busca el punto de la escena más cercano (a menos de `maxd`) de alguna de las clases de `mask` que quede más cerca del
   objeto que del jugador, a menos de 10000 de este y de cara a él; devuelve su índice o -1. Salta el punto `skip` y los
   ocupados (con `skip` -1, también vale uno ocupado). Con `mask` 8 no exige ni lo de más cerca ni la cara. El
   `MATCH_NOP()` es una macro vacía del original. */
s32 Ai_FindScenePoint(Obj *obj, s32 maxd, s32 skip, s32 mask, s32 unused) {
    SVECTOR d;
    SceneCtl *scene;
    ScenePoint *point;
    s32 i;
    s32 n;
    s32 best = -1;
    s32 max = abs(maxd);

    scene = g_pSceneObj->ctl;
    point = scene->points;
    n = scene->numPoints;
    i = 0;
    WHILE(i < n) {
        s32 dist;
        s32 playerDist;

        if (i != skip && (Handle_IsStale(&point->hUser) != 0 || skip == -1)) {
            d.vx = (obj->pos.x >> 16) - point->pos.vx;
            d.vy = (obj->pos.y >> 16) - point->pos.vy;
            d.vz = (obj->pos.z >> 16) - point->pos.vz;
            dist = inl_Dist(&d);
            MATCH_NOP();
            if (max >= dist && ((point->kind & mask) || mask == -1)) {
#ifndef LEVEL2P
                d.vx = (g_pPlayerObj->pos.x >> 16) - point->pos.vx;
                d.vy = (g_pPlayerObj->pos.y >> 16) - point->pos.vy;
                d.vz = (g_pPlayerObj->pos.z >> 16) - point->pos.vz;
                playerDist = inl_Dist(&d);
#else
                /* El original mide dos veces al jugador 1 (el segundo debía de ser el 2): el mínimo es el mismo. */
                d.vx = (g_pPlayerObj->pos.x >> 16) - point->pos.vx;
                d.vy = (g_pPlayerObj->pos.y >> 16) - point->pos.vy;
                d.vz = (g_pPlayerObj->pos.z >> 16) - point->pos.vz;
                playerDist = inl_Dist(&d);
                d.vx = (g_pPlayerObj->pos.x >> 16) - point->pos.vx;
                d.vy = (g_pPlayerObj->pos.y >> 16) - point->pos.vy;
                d.vz = (g_pPlayerObj->pos.z >> 16) - point->pos.vz;
                playerDist = inl_Min(playerDist, inl_Dist(&d));
#endif
                /* Más cerca del objeto que del jugador (salvo con mask 8) y de cara al jugador: el producto de su
                   dirección con el vector del punto al jugador (`d`), en el plano, mayor que 100. */
                if ((dist < playerDist || mask == 8) && playerDist < 10000) {
                    SVECTOR dir = point->dir;

                    d.vy = 0;
                    dir.vy = 0;
                    if (inl_DotSV(&d, &dir) > 100 || mask == 8) {
                        best = i;
                        max = dist;
                    }
                }
            }
        }
        i++;
        point++;
    }
    return best;
}

#ifndef LEVEL2P
ASM_PAD(1);
#endif
