/* Órdenes de los guiones de animación (AnimCmd_*) y su intérprete. */
#include "game.h"

void Obj_XorVar(Obj *obj, s32 idx, s32 val);
void Obj_OrVar(Obj *obj, s32 idx, s32 val);
void Obj_AndVar(Obj *obj, s32 idx, s32 val);
s32 *Obj_VarPtr(s32 idx, Obj *obj);
extern s32 k_AnimOpWords[];
extern s32 g_ScriptVar9;
extern u8 g_ScriptVar14[];
extern s32 g_AnimExecDry;
extern PoseSel *g_AnimExecArg;
extern s32 g_AnimChanIdx;
extern AnimDef *g_AnimDef;
extern s32 g_AnimYield;
extern AnimChan *g_AnimChan;

/* Orden 0 de animación: pone un fotograma de una animación (de pose o de vértices), lo que avanza hasta él y el modo
   de mezcla, y mueve el objeto; acaba las órdenes de este fotograma. */
AnimOp *AnimCmd_Frame(Obj *obj, AnimOp *cmd) {
    PoseSel *animExecArg;
    AnimChan *chan;
    s32 none = -1;
    s16 frame;
    s32 last;
    s16 to;
    s16 anim = cmd->h.w;
    RenderObj *render = obj->render;
    s16 mode = anim >> 12;

    anim &= 0xFFF;
    if (render->poseAnims[anim] == 0) {
        Fatal_ShowCode(1, 0x100);
    }
    /* La animación (12 bits bajos), el fotograma de inicio y hasta cuál avanza (-1, hasta el final; el mismo, solo
       ese). */
    animExecArg = g_AnimExecArg;
    animExecArg->anim = anim;
    animExecArg->frame = cmd->arg[0];
    frame = animExecArg->frame;
    if (frame < 3) {
        frame = 3;
    }
    animExecArg->blendFrame = frame;
    chan = g_AnimChan;
    last = cmd->arg[0] >> 16;
    chan->toFrame = last;
    to = last;
    if (to == none) {
        if (render->skel != 0) {
            chan->toFrame = render->poseAnims[anim]->numFrames - 1;
        } else {
            chan->toFrame = render->def->vertAnims[anim].numFrames - 1;
        }
    } else if (to == animExecArg->frame) {
        chan->toFrame = none;
    }
    /* El modo (4 bits altos): 1 mezcla 4 fotogramas desde la pose actual, 2 corta sin mezcla; si no, sigue bajando
       la mezcla en curso. */
    if (g_AnimExecDry == 0) {
        if (mode == 1) {
            if (render->skel != 0) {
                RenderObj *q2 = obj->render;

                q2->prevRootPos = q2->rootPos;
                q2 = obj->render;
                if (q2->pose != NULL) {
                    memcpy(q2->prevPose, q2->pose, q2->numJoints * sizeof(Quat));
                }
            } else {
                memcpy(render->prevVerts, render->verts, render->numVerts * 8);
            }
            render->blend = 4;
            render->blendFrameFix = -1;
        } else if (mode == 2) {
            render->blend = 0;
        } else if (render->blend > 0) {
            render->blend--;
        }
    }
    /* Una animación de pose puede pedir otra malla de piel (altModels del modelo); una de vértices sin fotogramas,
       error fatal. */
    if (render->skel != 0) {
        s32 k = render->poseAnims[anim]->altModel;

        if (k > 0) {
            ObjDef *def;
            s32 id = ObjDef_Find(render->def->altModels[k - 1]);

            if (id < 0) {
                Fatal_ShowCode(2, 0x18);
            }
            def = ObjDef_Get(id);
            render->skinMesh = def->skinMesh;
            render->skinVerts = def->skinVerts;
        } else {
            render->skinMesh = render->def->skinMesh;
            render->skinVerts = render->def->skinVerts;
        }
    } else if (render->def->vertAnims[anim].numFrames == 0) {
        Fatal_ShowCode(1, 0x100);
    }
    /* Movimiento del fotograma y fin de las órdenes de este fotograma. */
    Obj_ApplyAnimMotion(obj);
    g_AnimChan->wait = 0;
    obj->modelRot.z = 0;
    obj->modelRot.y = 0;
    obj->modelRot.x = 0;
    g_AnimYield = 1;
    cmd = ANIM_NEXT(cmd, 1);
    return cmd;
}

/* Orden 1 de animación: enciende o apaga bits de las máscaras del canal. */
AnimOp *AnimCmd_SetMasks(Obj *obj, AnimOp *op, s32 mask) {
    /* Las clases dadas pasan a una sola máscara (cortar, mezclar o bloquear) y salen de las otras; MASK_NONE las
       quita de todas. */
    switch (op->h.b.a) {
    case MASK_NONE:
        g_AnimChan->cutMask &= ~Anim_EvalArg(1, mask, op->arg[0], obj);
        g_AnimChan->blendMask &= ~Anim_EvalArg(1, mask, op->arg[0], obj);
        g_AnimChan->lockMask &= ~Anim_EvalArg(1, mask, op->arg[0], obj);
        g_AnimChan->lockMask2 &= ~Anim_EvalArg(1, mask, op->arg[0], obj);
        break;
    case MASK_CUT:
        g_AnimChan->cutMask |= Anim_EvalArg(1, mask, op->arg[0], obj);
        g_AnimChan->blendMask &= ~Anim_EvalArg(1, mask, op->arg[0], obj);
        g_AnimChan->lockMask &= ~Anim_EvalArg(1, mask, op->arg[0], obj);
        g_AnimChan->lockMask2 &= ~Anim_EvalArg(1, mask, op->arg[0], obj);
        break;
    case MASK_BLEND:
        g_AnimChan->blendMask |= Anim_EvalArg(1, mask, op->arg[0], obj);
        g_AnimChan->cutMask &= ~Anim_EvalArg(1, mask, op->arg[0], obj);
        g_AnimChan->lockMask &= ~Anim_EvalArg(1, mask, op->arg[0], obj);
        g_AnimChan->lockMask2 &= ~Anim_EvalArg(1, mask, op->arg[0], obj);
        break;
    case MASK_LOCK:
        g_AnimChan->lockMask |= Anim_EvalArg(1, mask, op->arg[0], obj);
        g_AnimChan->cutMask &= ~Anim_EvalArg(1, mask, op->arg[0], obj);
        g_AnimChan->blendMask &= ~Anim_EvalArg(1, mask, op->arg[0], obj);
        g_AnimChan->lockMask2 &= ~Anim_EvalArg(1, mask, op->arg[0], obj);
        break;
    case MASK_LOCK2:
        g_AnimChan->lockMask2 |= Anim_EvalArg(1, mask, op->arg[0], obj);
        g_AnimChan->cutMask &= ~Anim_EvalArg(1, mask, op->arg[0], obj);
        g_AnimChan->blendMask &= ~Anim_EvalArg(1, mask, op->arg[0], obj);
        g_AnimChan->lockMask &= ~Anim_EvalArg(1, mask, op->arg[0], obj);
        break;
    }
    op = ANIM_NEXT(op, 1);
    return op;
}

/* Orden 2 de animación: sonido en la posición del objeto. */
AnimOp *AnimCmd_PlaySound(Obj *obj, AnimOp *cmd, s32 ctx) {
    s32 snd = Anim_EvalArg(1, ctx, cmd->h.b.a, obj);
    s32 pitch = Anim_EvalArg(2, ctx, cmd->arg[0], obj);
    s32 pitchRand = Anim_EvalArg(3, ctx, cmd->arg[1], obj);
    s32 vol = Anim_EvalArg(4, ctx, cmd->arg[2], obj);
    s32 volRand = Anim_EvalArg(5, ctx, cmd->arg[3], obj);
    s32 bank = Anim_EvalArg(6, ctx, cmd->arg[4], obj);

    if (g_AnimExecDry == 0 && snd >= 0) {
        s32 loop = 0;

        if (cmd->h.b.b & 0x20) loop = 1;
        /* Con el bit 1 o el 2 de `b` (`b & 3`): sonido plano del banco 0 a volumen fijo de vol/4 en cada lado (al
           azar hasta vol/4 con el bit 2), escalado por el volumen de efectos (el `switch` espera 0-3, una escala anterior: con la de ahora, sfxVolume · 42, solo el 0, que lo calla, coincide). Si no, sonido 3D del banco
           dado o del del modelo. El bit 0x20 lo pone en bucle. */
        if (cmd->h.b.b & 3) {
            s16 l;
            s16 r;
            s32 voice = Sound_Play(0, snd, obj, vol, volRand, pitch, pitchRand, 0, loop, 0, 0);

            if (voice < 0) {
                return ANIM_NEXT(cmd, 5);
            }
            if (cmd->h.b.b & 2) {
                s32 q = vol >> 2;

                l = 0;
                if (q != 0) {
                    l = inl_Rand(q);
                }
                r = 0;
                if (q != 0) {
                    r = inl_Rand(q);
                }
            } else {
                r = (l = vol >> 2);
            }
            switch (g_LevelParams.sound) {
            case 0:
                l = 0;
                r = l;
                break;
            case 1:
                l >>= 1;
                r >>= 1;
                break;
            case 3:
                l <<= 1;
                r <<= 1;
                break;
            case 2:
                break;
            }
            if (l >= 0x4000) {
                l = 0x3FFF;
            }
            if (r >= 0x4000) {
                r = 0x3FFF;
            }
            SpuSetVoiceVolume(voice, l, r);
        } else {
            if (bank == -1) {
                ObjDef *def = obj->render->def;

                bank = 0;
                if (def != NULL) {
                    bank = def->soundBank;
                }
            }
            obj->soundVoice = Sound_Play(bank, snd, obj, vol, volRand, pitch, pitchRand, 0, loop, 0, 0);
        }
    }
    cmd = ANIM_NEXT(cmd, 5);
    return cmd;
}

/* Orden 3 de animación: pone la aceleración (Obj.accel). */
AnimOp *AnimCmd_SetAccel(Obj *obj, AnimOp *op, s32 mask) {
    obj->accel = Anim_EvalArg(1, mask, op->arg[0], obj);
    op = ANIM_NEXT(op, 1);
    return op;
}

/* Orden 4 de animación: speed (salvo SPEED_KEEP), vel.y (salvo SPEED_KEEP_Y) y vel.x (salvo SPEED_NO_X o SPEED_KEEP_X:
   con SPEED_NO_X la orden no trae el tercer argumento). */
AnimOp *AnimCmd_SetSpeed(Obj *obj, AnimOp *op, s32 mask) {
    s32 flags;
    AnimOp *cur = op;
    s32 msk = mask;

    if (!(cur->h.flags & SPEED_KEEP)) {
        obj->speed = Anim_EvalArg(1, msk, cur->arg[0], obj);
    }
    if (!(cur->h.flags & SPEED_KEEP_Y)) {
        obj->vel.y = Anim_EvalArg(2, msk, cur->arg[1], obj);
    }
    flags = cur->h.flags;
    if (flags & SPEED_NO_X) {
        cur = ANIM_NEXT(cur, 2);
    } else {
        if (!(flags & SPEED_KEEP_X)) {
            obj->vel.x = Anim_EvalArg(3, msk, cur->arg[2], obj);
        }
        cur = ANIM_NEXT(cur, 3);
    }
    return cur;
}

/* Orden 5 de animación: con SPEED_NO_X, suma a la velocidad (con el tope de maxSpeed, si no es 0) y a vel.y
   (sin tope). */
AnimOp *AnimCmd_AddSpeed(Obj *obj, AnimOp *op, s32 mask) {
    /* Solo con SPEED_NO_X hace algo; sin ella, la orden se salta entera. */
    if (op->h.flags & SPEED_NO_X) {
        s32 v, max;
        obj->vel.y += Anim_EvalArg(2, mask, op->arg[1], obj);
        v = obj->speed + Anim_EvalArg(1, mask, op->arg[0], obj);
        max = obj->maxSpeed;
        if (max != 0) {
            if (v < max) {
                max = v;
            }
            v = max;
        }
        obj->speed = v;
        op = ANIM_NEXT(op, 2);
    } else {
        op = ANIM_NEXT(op, 3);
    }
    return op;
}

/* Orden 6 de animación: desplaza la posición según el lado. */
AnimOp *AnimCmd_Move(Obj *obj, AnimOp *op, s32 mask) {
    s32 flags = op->h.flags;

    /* Solo con la marca 2 hace algo; con la 1, la X va al revés si el objeto está del lado negativo. */
    if (flags & 2) {
        if ((flags & 1) && obj->side < 0) {
            obj->pos.x -= Anim_EvalArg(1, mask, op->arg[0], obj);
            obj->pos.y += Anim_EvalArg(2, mask, op->arg[1], obj);
        } else {
            obj->pos.x += Anim_EvalArg(1, mask, op->arg[0], obj);
            obj->pos.y += Anim_EvalArg(2, mask, op->arg[1], obj);
        }
        op = ANIM_NEXT(op, 2);
    } else {
        op = ANIM_NEXT(op, 3);
    }
    return op;
}

/* Orden 7 de animación: salta a otra orden del programa. */
AnimOp *AnimCmd_Goto(s32 unused, AnimOp *op) {
    s16 n = g_AnimChan->depth;
    s32 * base;

    if (n != 0) {
        base = g_AnimChan->calls[n - 1].cmds;
    } else {
        base = g_AnimChan->anim->cmds;
    }
    op = (AnimOp *) &base[op->h.w];
    g_AnimChan->pos = op;
    return op;
}

/* Orden 8 de animación: arranca otra animación en el canal si las máscaras la dejan. */
AnimOp *AnimCmd_SetAnim(Obj *obj, AnimOp *cmd, s32 ctx) {
    s32 r = Obj_SetAnim(obj, (s16) Anim_EvalArg(1, ctx, cmd->h.w, obj), 0, g_AnimChanIdx);

    if (r != 0) {
        cmd = obj->chan[g_AnimChanIdx].pos;
    } else {
        cmd = ANIM_NEXT(cmd, 0);
    }
    return cmd;
}

/* Orden 9 de animación, no hace nada; tampoco avanza: en el programa se quedaría en ella (desde un disparador se
   ejecuta una vez). */
AnimOp *AnimCmd_Nop9(s32 unused, AnimOp *op) {
    return op;
}

/* Orden 10 de animación: media vuelta (rot.y + 180 grados); copia el lado actual en `sidePrev`. */
AnimOp *AnimCmd_TurnBack(Obj *obj, AnimOp *op) {
    obj->rot.y = (obj->rot.y + 0x08000000);
    obj->sidePrev = obj->side;
    return ANIM_NEXT(op, 0);
}

/* Orden 11 de animación, como la 9: ni hace nada ni avanza. */
AnimOp *AnimCmd_Nop11(s32 unused, AnimOp *op) {
    return op;
}

/* Orden 12 de animación: clase y daño de las piezas del objeto. */
AnimOp *AnimCmd_SetPartKinds(Obj *obj, AnimOp *op, s32 mask) {
    s32 kind = 0;
    s32 radius = 0;
    s32 damage = 0;

    /* Cada valor: el del argumento, -1 (el inicial de la pieza) o 0 (sin cambio), según las marcas de la orden. */
    if (op->h.flags & PARTS_KIND_BASE) {
        kind = -1;
    } else if (op->h.flags & PARTS_KIND_ARG) {
        kind = Anim_EvalArg(2, mask, op->arg[1], obj);
    }
    if (op->h.flags & PARTS_RADIUS_BASE) {
        radius = -1;
    } else if (op->h.flags & PARTS_RADIUS_ARG) {
        radius = Anim_EvalArg(3, mask, op->arg[2], obj);
    }
    if (op->h.flags & PARTS_DAMAGE_BASE) {
        damage = -1;
    } else if (op->h.flags & PARTS_DAMAGE_ARG) {
        damage = Anim_EvalArg(4, mask, op->arg[3], obj);
    }
    Obj_SetPartKinds(obj, Anim_EvalArg(1, mask, op->arg[0], obj), kind, radius, damage << 16);
    /* En el jugador, las clases de cuerpo a cuerpo (5, 6, 9) cuentan un golpe; las demás rearman la cuenta. */
    if (obj->type == TYPE_PLAYER) {
        if (kind == 9 || kind == 5 || kind == 6) {
            Player_CountMelee(obj);
        } else {
            obj->flags &= ~OBJ_HIT_COUNTED;
        }
    }
    op = ANIM_NEXT(op, 4);
    return op;
}

/* Orden 13 de animación: rellena un disparador del canal; devuelve la orden siguiente (la que da Anim_SetTrigger). */
AnimOp *AnimCmd_SetTrigger(Obj *obj, AnimOp *cmd) {
    return Anim_SetTrigger(obj, (s32 *) cmd);
}

/* Orden 66 de animación: igual que la 13. */
AnimOp *AnimCmd_SetTriggerAlt(Obj *obj, AnimOp *cmd) {
    return Anim_SetTrigger(obj, (s32 *) cmd);
}

/* Rellena un disparador del canal con las condiciones de la orden; devuelve la orden siguiente (tras sus argumentos). */
AnimOp *Anim_SetTrigger(Obj *obj, s32 *cmd) {
    s32 buttons;
    s32 edge;
    s32 stateAll;
    s32 stateNone;
    s32 requestAll;
    s32 requestNone;
    s32 scriptAll;
    s32 scriptNone;
    s32 n;
    s32 slot;
    u32 flags;
    u32 count;
    s32 conds;
    ObjDef *def;
    AnimTrigger *tab;
    u32 i;
    s32 numArgs;

    requestAll = scriptAll = scriptNone = requestNone = stateNone = stateAll = edge = buttons = 0;
    n = 1;
    slot = -1;
    flags = cmd[0];
    count = obj->numTriggers;
    conds = flags & 0xFF;
    /* Las condiciones que trae la orden, una palabra por cada bit de flags, en este orden. */
    if (flags & TRIG_BUTTONS) {
        buttons = cmd[1];
        n = 2;
    }
    if (flags & TRIG_EDGE) {
        edge = cmd[n++];
    }
    if (flags & TRIG_STATE_ALL) {
        stateAll = cmd[n++];
    }
    if (flags & TRIG_STATE_NONE) {
        stateNone = cmd[n++];
    }
    if (flags & TRIG_REQUEST_ALL) {
        requestAll = cmd[n++];
    }
    if (flags & TRIG_REQUEST_NONE) {
        requestNone = cmd[n++];
    }
    if (flags & TRIG_SCRIPT_ALL) {
        scriptAll = cmd[n++];
    }
    if (flags & TRIG_SCRIPT_NONE) {
        scriptNone = cmd[n++];
    }
    /* La tabla: la del modelo si se está en su primera animación (la que la rellena), la del canal 0 con la orden
       0xE o la del canal actual. */
    def = obj->render->def;
    if (def != NULL && g_AnimChan->animIdx == def->firstAnim) {
        tab = def->triggers;
        count = def->numTriggers;
    } else if (((AnimOp *) cmd)->h.b.op == 0xE) {
        tab = obj->chan[0].trig;
    } else {
        tab = g_AnimChan->trig;
    }
    /* Un disparador con las mismas condiciones se reescribe; si no, el primero libre. */
    for (i = 0; i < count; i++) {
        if (tab[i].flags == 0 && slot == -1) {
            slot = i;
        } else if (tab[i].flags == conds && tab[i].buttons == buttons && tab[i].edge == edge &&
                   tab[i].stateAll == stateAll && tab[i].requestAll == requestAll && tab[i].stateNone == stateNone &&
                   tab[i].requestNone == requestNone && tab[i].scriptNone == scriptNone &&
                   tab[i].scriptAll == scriptAll) {
            slot = i;
            break;
        }
    }
    /* Qué hace (el cuarto byte de la primera palabra tras las condiciones, 0xF borra) y sus argumentos, que se
       copian tal cual. Devuelve la orden siguiente. */
    numArgs = k_AnimOpWords[((AnimOp *) (cmd + n))->h.b.op];
    if (slot >= 0) {
        if (((AnimOp *) (cmd + n))->h.b.op == 0xF) {
            tab[slot].flags = 0;
        } else {
            tab[slot].flags = conds;
        }
        tab[slot].buttons = buttons;
        tab[slot].edge = edge;
        tab[slot].stateAll = stateAll;
        tab[slot].stateNone = stateNone;
        tab[slot].requestNone = requestNone;
        tab[slot].scriptNone = scriptNone;
        tab[slot].requestAll = requestAll;
        tab[slot].mode = ((AnimOp *) cmd)->h.b.b;
        tab[slot].scriptAll = scriptAll;
        memcpy(&tab[slot].opArg, cmd + n, numArgs * 4);
    }
    return (AnimOp *) (cmd + (n + numArgs));
}

/* Orden 15 de animación: no hace nada (sin argumentos, pasa a la orden siguiente). */
AnimOp *AnimCmd_Nop15(s32 unused, AnimOp *op) {
    return ANIM_NEXT(op, 0);
}

/* Orden 16 de animación: enciende bits de flags o de flags2. */
AnimOp *AnimCmd_SetFlags(Obj *obj, AnimOp *op, s32 mask) {
    AnimOp *op2 = op;

    if (op2->h.b.a != 0) {
        obj->flags2 = (obj->flags2 | Anim_EvalArg(1, mask, op2->arg[0], obj));
    } else {
        obj->flags = (obj->flags | Anim_EvalArg(1, mask, op2->arg[0], obj));
    }
    return ANIM_NEXT(op2, 1);
}

/* Orden 17 de animación: apaga bits de flags o de flags2. */
AnimOp *AnimCmd_ClearFlags(Obj *obj, AnimOp *op, s32 mask) {
    AnimOp *op2 = op;

    if (op2->h.b.a != 0) {
        obj->flags2 = (obj->flags2 & ~Anim_EvalArg(1, mask, op2->arg[0], obj));
    } else {
        obj->flags = (obj->flags & ~Anim_EvalArg(1, mask, op2->arg[0], obj));
    }
    return ANIM_NEXT(op2, 1);
}

/* Orden 18 de animación: el objeto deja el suelo. */
AnimOp *AnimCmd_LeaveGround(Obj *obj, AnimOp *op) {
    Obj_LeaveGround(obj);
    return ANIM_NEXT(op, 0);
}

/* Orden 19 de animación: variable = valor. */
AnimOp *AnimCmd_SetVar(Obj *obj, AnimOp *op, s32 mask) {
    s32 var = Anim_EvalArg(1, mask, op->h.w, obj);

    Obj_SetVar(obj, var, Anim_EvalArg(2, mask, op->arg[0], obj));
    op = ANIM_NEXT(op, 1);
    return op;
}

/* Orden 20 de animación: cambia AnimDef.chance de una animación del modelo. */
AnimOp *AnimCmd_SetAnimChance(Obj *obj, AnimOp *op, s32 mask) {
    if (obj->render->def != NULL) {
        s32 anim = Anim_EvalArg(1, mask, op->arg[0], obj);

        obj->render->def->anims[anim].chance = Anim_EvalArg(2, mask, op->h.w, obj);
    }
    op = ANIM_NEXT(op, 1);
    return op;
}

/* Orden 21 de animación: crea un objeto por tipo (SpawnEntityByType) y, si sale, lo enlaza tras la cámara en la lista
   de objetos. */
AnimOp *AnimCmd_Spawn(Obj *obj, AnimOp *op, s32 mask) {
    Obj *other = SpawnEntityByType(Anim_EvalArg(1, mask, op->h.b.a, obj), 0);

    if (other != NULL) {
        ObjList_InsertAfterCamera(other);
    }
    return ANIM_NEXT(op, 1);
}

/* Orden 22 de animación: espera n fotogramas. */
AnimOp *AnimCmd_Wait(Obj *obj, AnimOp *op, s32 mask) {
    void *arg;

    mask = g_AnimChan->wait = Anim_EvalArg(1, mask, op->h.w, obj) - 1; /* `mask` se reutiliza para la espera */
    arg = op->arg;
    g_AnimYield = 1;
    return arg;
}

/* Orden 23 de animación: borra el objeto y corta las órdenes de este fotograma (g_AnimYield). */
AnimOp *AnimCmd_Delete(Obj *obj, AnimOp *op) {
    Obj_Delete(obj);
    g_AnimYield = 1;
    return ANIM_NEXT(op, 0);
}

/* Orden 24 de animación: color de una de las tres luces del objeto (la función que las usaba está vacía). */
AnimOp *AnimCmd_SetLightColor(Obj *obj, AnimOp *op, s32 mask) {
    s32 i = Anim_EvalArg(1, mask, op->h.w, obj);
    s32 a = Anim_EvalArg(2, mask, op->arg[0], obj);
    s16 *p = (s16 *) &((Obj *) (i * sizeof(ObjLight) + (s32) obj))->lights[0].color; /* &obj->lights[i].color: con el campo baja */

    p[0] = a;
    p[1] = Anim_EvalArg(3, mask, op->arg[1], obj);
    p[2] = Anim_EvalArg(4, mask, op->arg[2], obj);
    op = ANIM_NEXT(op, 3);
    return op;
}

/* Orden 25 de animación: dirección de una de las tres luces del objeto. */
AnimOp *AnimCmd_SetLightDir(Obj *obj, AnimOp *op, s32 mask) {
    s32 i = Anim_EvalArg(1, mask, op->h.w, obj);
    s32 a = Anim_EvalArg(2, mask, op->arg[0], obj);
    s16 *p = (s16 *) &((Obj *) (i * sizeof(ObjLight) + (s32) obj))->lights[0].dir; /* &obj->lights[i].dir */

    p[0] = a;
    p[1] = Anim_EvalArg(3, mask, op->arg[1], obj);
    p[2] = Anim_EvalArg(4, mask, op->arg[2], obj);
    op = ANIM_NEXT(op, 3);
    return op;
}

/* Orden 26 de animación: color ambiente del objeto. */
AnimOp *AnimCmd_SetAmbient(Obj *obj, AnimOp *op, s32 mask) {
    obj->ambient[0] = Anim_EvalArg(1, mask, op->arg[0], obj);
    obj->ambient[1] = Anim_EvalArg(2, mask, op->arg[1], obj);
    obj->ambient[2] = Anim_EvalArg(3, mask, op->arg[2], obj);
    op = ANIM_NEXT(op, 3);
    return op;
}

/* Orden 27 de animación: Obj_ApplyLights, que no hace nada. */
AnimOp *AnimCmd_ApplyLights(Obj *obj, AnimOp *op) {
    Obj_ApplyLights(obj);
    return ANIM_NEXT(op, 0);
}

/* Orden 28 de animación: pone o quita la semitransparencia del modelo. */
AnimOp *AnimCmd_SetSemiTrans(Obj *obj, AnimOp *op, s32 mask) {
    if (obj != NULL) {
        RenderObj_SetSemiTrans(obj->render, Anim_EvalArg(1, mask, op->h.b.a, obj));
    }
    op = ANIM_NEXT(op, 0);
    return op;
}

/* Orden 29 de animación: arranca otra animación en el canal sin mirar las máscaras. */
AnimOp *AnimCmd_ForceAnim(Obj *obj, AnimOp *cmd, s32 ctx) {
    s32 r = Obj_SetAnim(obj, (s16) Anim_EvalArg(1, ctx, cmd->h.w, obj), 1, g_AnimChanIdx);

    if (r != 0) {
        cmd = obj->chan[g_AnimChanIdx].pos;
    } else {
        cmd = ANIM_NEXT(cmd, 0);
    }
    return cmd;
}

/* Escribe en una variable un valor al azar entre los argumentos 2 y 3, o -1. El -1 sale cuando el argumento 4 (p)
 * es menor que un número al azar de 0 a 99, y nunca con p = 0: con probabilidad (99 - p) %, no p %. */
AnimOp *AnimCmd_RandomVar(Obj *obj, AnimOp *cmd, s32 ctx) {
    s32 hit;
    AnimOp *next;
    s32 r = rand();

    r %= 100;
    hit = 0;
    if (Anim_EvalArg(4, ctx, cmd->h.b.b, obj) < r) {
        hit = Anim_EvalArg(4, ctx, cmd->h.b.b, obj) != 0;
    }
    next = cmd;
    if (hit) {
        Obj_SetVar(obj, Anim_EvalArg(1, ctx, cmd->h.b.a, obj), -1);
    } else {
        s32 lo = Anim_EvalArg(2, ctx, *(s16 *) &cmd->arg[0], obj);
        s32 hi = Anim_EvalArg(3, ctx, *((s16 *) &cmd->arg[0] + 1), obj);
        s32 k = Anim_EvalArg(1, ctx, cmd->h.b.a, obj);

        Obj_SetVar(obj, k, lo + rand() % (hi - lo + 1));
    }
    return ANIM_NEXT(next, 1);
}

/* Orden 31 de animación: escribe un campo (elegido por la orden) de otro objeto o del propio. */
AnimOp *AnimCmd_SetOnObj(Obj *obj, AnimOp *op, s32 mask) {
    s32 val = Anim_EvalArg(1, mask, op->arg[0], obj);
    s32 type = Anim_EvalArg(2, mask, op->arg[1], obj);
    s8 idx = Anim_EvalArg(3, mask, op->h.b.b, obj);
    Obj *o = (Obj *) Anim_EvalArg(4, mask, op->arg[2], obj);

    /* Sin objeto, el primero de ese tipo e instancia o, si no se dan, el propio. */
    if (o == NULL) {
        if (type != -1 && idx != -1) {
            o = Obj_FindByType(type, idx);
        } else {
            o = obj;
        }
    }
    switch (op->h.b.a) {
    case QRY_HEALTH:
        o->health = val;
        break;
    case QRY_SCALE:
        o->scale.z = o->scale.y = o->scale.x = val;
        break;
    case QRY_HEIGHT:
        o->height = val;
        break;
    case QRY_OFFSCREEN:
        o->offscreenFrames = val >> 16;
        o->offscreenLeft = val >> 16;
        break;
    case QRY_TOUCH_MUTE:
        o->touchMuteFrames = val >> 16;
        break;
    case QRY_INVULN:
        o->invulnFrames = val >> 16;
        break;
    case QRY_BOUND_RADIUS:
        o->boundRadius = val >> 16;
        break;
    case QRY_RADIUS:
        o->radius = val >> 16;
        break;
    }
    op = ANIM_NEXT(op, 3);
    return op;
}

/* Orden 32 de animación (g_AnimCmds, una palabra): borra los botones del fotograma anterior de los dos mandos
   (g_PadPrevButtons) y pasa a la orden siguiente. */
s32 *PadClearPrevious(s32 a, s32 *p) {
    g_PadPrevButtons[0] = 0;
    g_PadPrevButtons[1] = 0;
    return p + 1;
}

/* Orden 33 de animación: de tarde en tarde (una de cada 30 veces por la cantidad) pone un valor al azar en la
 * variable y si no -1. */
AnimOp *AnimCmd_RandomVarRare(Obj *obj, AnimOp *op, s32 mask) {
    u32 n = Anim_EvalArg(4, mask, op->h.b.b, obj) * 0x1E0;

    if ((rand() % n) < 0x10U) {
        s32 lo = Anim_EvalArg(2, mask, op->arg[0], obj);
        s32 hi = Anim_EvalArg(3, mask, op->arg[1], obj);
        s32 id = Anim_EvalArg(1, mask, op->h.b.a, obj);

        Obj_SetVar(obj, id, lo + rand() % (hi - lo + 1));
    } else {
        Obj_SetVar(obj, Anim_EvalArg(1, mask, op->h.b.a, obj), -1);
    }
    op = ANIM_NEXT(op, 2);
    return op;
}

/* Orden 34 de animación: pone el giro extra por fotograma (Obj.spin, sus tres ejes). */
AnimOp *AnimCmd_SetSpin(Obj *obj, AnimOp *op, s32 mask) {
    obj->spin.x = Anim_EvalArg(1, mask, op->arg[0], obj);
    obj->spin.y = Anim_EvalArg(2, mask, op->arg[1], obj);
    obj->spin.z = Anim_EvalArg(3, mask, op->arg[2], obj);
    op = ANIM_NEXT(op, 3);
    return op;
}

/* Orden 35 de animación: suma al giro extra por fotograma. */
AnimOp *AnimCmd_AddSpin(Obj *obj, AnimOp *op, s32 mask) {
    obj->spin.x = (obj->spin.x + Anim_EvalArg(1, mask, op->arg[0], obj));
    obj->spin.y = (obj->spin.y + Anim_EvalArg(2, mask, op->arg[1], obj));
    obj->spin.z = (obj->spin.z + Anim_EvalArg(3, mask, op->arg[2], obj));
    op = ANIM_NEXT(op, 3);
    return op;
}

/* Orden 36 de animación: pone los ángulos del objeto. */
AnimOp *AnimCmd_SetRot(Obj *obj, AnimOp *op, s32 mask) {
    obj->rot.x = Anim_EvalArg(1, mask, op->arg[0], obj);
    obj->rot.y = Anim_EvalArg(2, mask, op->arg[1], obj);
    obj->rot.z = Anim_EvalArg(3, mask, op->arg[2], obj);
    op = ANIM_NEXT(op, 3);
    return op;
}

/* Orden 37 de animación: suma a los ángulos del objeto. */
AnimOp *AnimCmd_AddRot(Obj *obj, AnimOp *op, s32 mask) {
    obj->rot.x = (obj->rot.x + Anim_EvalArg(1, mask, op->arg[0], obj));
    obj->rot.y = (obj->rot.y + Anim_EvalArg(2, mask, op->arg[1], obj));
    obj->rot.z = (obj->rot.z + Anim_EvalArg(3, mask, op->arg[2], obj));
    op = ANIM_NEXT(op, 3);
    return op;
}

/* Orden 38 de animación: igual que la orden 7. */
AnimOp *AnimCmd_GotoB(s32 unused, AnimOp *op) {
    s16 n = g_AnimChan->depth;
    s32 * base;

    if (n != 0) {
        base = g_AnimChan->calls[n - 1].cmds;
    } else {
        base = g_AnimChan->anim->cmds;
    }
    op = (AnimOp *) &base[op->h.w];
    g_AnimChan->pos = op;
    return op;
}

/* Orden 39 de animación: compara dos valores (igual, mayor, menor o distinto) y salta a una de dos órdenes. */
AnimOp *AnimCmd_If(Obj *obj, AnimOp *op, s32 mask) {
    s32 *base;
    s32 lhs = Anim_EvalArg(1, mask, op->arg[0], obj);
    s16 cmp = op->h.w;
    s32 rhs = Anim_EvalArg(3, mask, op->arg[1], obj);
    s16 yes = op->arg[2];
    s16 arg = op->arg[2] >> 16;

    if (g_AnimChan->depth != 0) {
        base = g_AnimChan->calls[g_AnimChan->depth - 1].cmds;
    } else {
        base = g_AnimChan->anim->cmds;
    }
    switch (cmp) {
    case CMP_EQ:
        if (lhs == rhs) {
            op = (AnimOp *) &base[yes];
        } else {
            op = (AnimOp *) &base[arg];
        }
        break;
    case CMP_GT:
        if (lhs > rhs) {
            op = (AnimOp *) &base[yes];
        } else {
            op = (AnimOp *) &base[arg];
        }
        break;
    case CMP_LT:
        if (lhs < rhs) {
            op = (AnimOp *) &base[yes];
        } else {
            op = (AnimOp *) &base[arg];
        }
        break;
    case CMP_NE:
        if (lhs != rhs) {
            op = (AnimOp *) &base[yes];
        } else {
            op = (AnimOp *) &base[arg];
        }
        break;
    }
    return op;
}

/* Orden 40 de animación: variable ^= valor. */
AnimOp *AnimCmd_XorVar(Obj *obj, AnimOp *op, s32 mask) {
    s32 var = Anim_EvalArg(1, mask, op->arg[0], obj);

    Obj_XorVar(obj, var, Anim_EvalArg(2, mask, op->arg[1], obj));
    op = ANIM_NEXT(op, 2);
    return op;
}

/* Orden 41 de animación: variable |= valor. */
AnimOp *AnimCmd_OrVar(Obj *obj, AnimOp *op, s32 mask) {
    s32 var = Anim_EvalArg(1, mask, op->arg[0], obj);

    Obj_OrVar(obj, var, Anim_EvalArg(2, mask, op->arg[1], obj));
    return op = ANIM_NEXT(op, 2);
}

/* Orden 42 de animación: variable &= valor. */
AnimOp *AnimCmd_AndVar(Obj *obj, AnimOp *op, s32 mask) {
    s32 var = Anim_EvalArg(1, mask, op->arg[0], obj);

    Obj_AndVar(obj, var, Anim_EvalArg(2, mask, op->arg[1], obj));
    op = ANIM_NEXT(op, 2);
    return op;
}

/* Orden 43 de animación: no hace nada; salta sus dos argumentos (tres palabras con la cabecera, k_AnimOpWords[43]). */
AnimOp *AnimCmd_Nop43(s32 unused, AnimOp *op) {
    return ANIM_NEXT(op, 2);
}

/* Orden 44 de animación: variable += valor. */
AnimOp *AnimCmd_AddVar(Obj *obj, AnimOp *op, s32 mask) {
    s32 *varPtr;
    varPtr = Obj_VarPtr(Anim_EvalArg(1, mask, op->arg[0], obj), obj);
    *varPtr += Anim_EvalArg(2, mask, op->arg[1], obj);
    op = ANIM_NEXT(op, 2);
    return op;
}

/* Orden 45 de animación: variable -= valor. */
AnimOp *AnimCmd_SubVar(Obj *obj, AnimOp *op, s32 mask) {
    s32 *varPtr = Obj_VarPtr(Anim_EvalArg(1, mask, op->arg[0], obj), obj);

    *varPtr -= Anim_EvalArg(2, mask, op->arg[1], obj);
    op = ANIM_NEXT(op, 2);
    return op;
}

/* Orden 48 de animación: variable *= valor. */
AnimOp *AnimCmd_MulVar(Obj *obj, AnimOp *op, s32 mask) {
    s32 *varPtr = Obj_VarPtr(Anim_EvalArg(1, mask, op->arg[0], obj), obj);

    *varPtr *= Anim_EvalArg(2, mask, op->arg[1], obj);
    op = ANIM_NEXT(op, 2);
    return op;
}

/* Mira si el objeto ve a otro (ángulo, alcance, y línea de visión contra el escenario y, si se pide, contra los
 * objetos con OBJ2_BLOCKS_SIGHT). Con set deja el resultado en una variable. */
s32 Ai_CanSee(Obj *obj, Obj *target, s32 var, s16 range, s32 others, s32 set) {
    s32 seen = 0;
    AiBlock *ai = obj->ai;
    s32 height = target->height;

    if (target->flags2 & OBJ2_CROUCHED) {
        height >>= 1;
    }
    if (ai != NULL) {
        SVECTOR dir;
        SVECTOR eye;
        SVECTOR ahead;
        SVECTOR off = {-100, 0, 15, 0};
        VECTOR eyeFx;
        VECTOR targetFx;
        SVECTOR toOther;
        s32 dist;
        s32 facing;
        s16 dAngle;

        /* El ojo es la articulación eyeJoint y mira hacia un punto 100 por delante de ella; el blanco, a la altura
           de la cabeza (pos.y − height; la mitad si está agachado). */
        RenderObj_JointToWorld(obj, obj->render, ai->eyeJoint, &eye, NULL, 0);
        RenderObj_JointToWorld(obj, obj->render, ai->eyeJoint, &ahead, &off, 0);
        setVector(&off, ahead.vx - eye.vx, ahead.vy - eye.vy, ahead.vz - eye.vz);
        facing = ratan2(off.vx, off.vz);
        dir.vx = (target->pos.x >> 16) - eye.vx;
        dir.vy = ((target->pos.y - height) >> 16) - eye.vy;
        dir.vz = (target->pos.z >> 16) - eye.vz;
        dAngle = ratan2(dir.vx, dir.vz) - facing;
        dAngle = Angle_Wrap(dAngle) >= 0 ? Angle_Wrap(dAngle) : -Angle_Wrap(dAngle);
        dist = Vec_ApproxLen(&dir);
        if (dist < range && dAngle < ai->fovHalf) {
            s32 blocked = 0;

            /* Un objeto que tapa la vista (OBJ2_BLOCKS_SIGHT) entre los dos, a menos de su radio de la línea, la
               corta. */
            if (others) {
                Obj *other;

                VectorNormalSS(&dir, &dir);
                other = g_pObjectList;
                WHILE(other != NULL) {
                    if ((other->flags2 & OBJ2_BLOCKS_SIGHT) && !(other->flags & (OBJ_DELETED | OBJ_DEAD))) {
                        s32 otherDist;

                        setVector(&toOther, other->bound.vx - eye.vx, other->bound.vy - eye.vy,
                                  other->bound.vz - eye.vz);
                        otherDist = Vec_ApproxLen(&toOther);
                        if (range >= otherDist && otherDist < dist && inl_DotRow(&toOther, &dir) > 0) {
                            s32 x, y, z;
                            s32 rad;

                            gte_ldopv1SV(&toOther);
                            gte_ldopv2SV(&dir);
                            gte_op12();
                            gte_stsv(&toOther);
                            gte_ldsv(&toOther);
                            gte_sqr0();
                            rad = other->boundRadius;
                            rad *= rad;
                            gte_stmac(x, y, z);
                            if (rad >= x + y + z) {
                                blocked = 1;
                                if (set) {
                                    Obj_SetVar(obj, var, 0);
                                }
                                seen = 0;
                                break;
                            }
                        }
                    }
                    other = other->next;
                }
            }
            if (blocked) {
                return seen;
            }
            /* Y el escenario, con un rayo entre el ojo y el blanco (trazado desde el blanco; `off` y
               `ahead` reciben la normal y el punto de choque, que no se leen). */
            setVector(&eyeFx, eye.vx << 16, eye.vy << 16, eye.vz << 16);
            setVector(&targetFx, target->pos.x, target->pos.y - height, target->pos.z);
            if (World_TraceLine(&eyeFx, &targetFx, &off, &ahead, &dist, &obj->trace, 0) < 0) {
                if (set) {
                    Obj_SetVar(obj, var, 1);
                }
                seen = 1;
                goto end;
            }
        }
        if (set) {
            Obj_SetVar(obj, var, 0);
        }
        seen = 0;
    } else {
        seen = Ai_HasLineOfSight(obj, target, 0xBB8);
        if (set) {
            Obj_SetVar(obj, var, seen);
        }
    }
end:
    return seen;
}

/* Orden 46 de animación: consulta sobre otro objeto (por tipo e instancia, o el más cercano) y guarda el resultado en una variable. */
AnimOp *AnimCmd_Query(Obj *obj, AnimOp *op, s32 ctx) {
    Obj *typeOrObj; /* segundo argumento: un tipo de objeto, o un objeto en QRY_DIST_ARG */
    s32 sub;
    Obj *subject;
    s32 angle;
    s32 voiceIdx;
    u16 hearRange;
    SVECTOR dir;
    SVECTOR dir2;
    s16 me[3];
    s32 dst = Anim_EvalArg(1, ctx, op->arg[0], obj);

    typeOrObj = (Obj *) Anim_EvalArg(2, ctx, op->arg[1], obj);
    sub = Anim_EvalArg(3, ctx, op->h.b.b, obj);
    subject = (Obj *) Anim_EvalArg(4, ctx, op->arg[2], obj);
    /* Sin objeto dado, el de tipo `typeOrObj` e instancia `sub`, el más cercano de ese tipo (sub = -1) o él mismo (los dos
       -1). */
    if (subject == 0) {
        if ((s32) typeOrObj != -1) {
            if ((s8) sub != -1) {
                subject = Obj_FindByType((s32) typeOrObj, sub);
            } else {
                subject = Obj_FindNearestOfType(obj, (s32) typeOrObj);
            }
        } else if ((s8) sub == (s32) typeOrObj) {
            subject = obj;
        }
    }
    switch (op->h.b.a) {
    case QRY_HEALTH:
        Obj_SetVar(obj, dst, subject->health);
        ((volatile Obj *) subject)->health; /* el original relee el campo tras la llamada */
        break;
    case QRY_HEIGHT:
        Obj_SetVar(obj, dst, subject->height);
        break;
    case QRY_OFFSCREEN:
        Obj_SetVar(obj, dst, subject->offscreenLeft);
        break;
    case QRY_TOUCH_MUTE:
        Obj_SetVar(obj, dst, subject->touchMuteFrames);
        break;
    case QRY_INVULN:
        Obj_SetVar(obj, dst, subject->invulnFrames);
        break;
    case QRY_OBJ:
        Obj_SetVar(obj, dst, (s32) subject);
        break;
    case QRY_DIST:
        dir.vx = (obj->pos.x - subject->pos.x) >> 16;
        dir.vy = (obj->pos.y - subject->pos.y) >> 16;
        dir.vz = (obj->pos.z - subject->pos.z) >> 16;
        Obj_SetVar(obj, dst, Vec_ApproxLen(&dir));
        break;
    case QRY_DIST_ARG:
        if (typeOrObj != 0) {
            dir2.vx = (obj->pos.x - typeOrObj->pos.x) >> 16;
            dir2.vy = (obj->pos.y - typeOrObj->pos.y) >> 16;
            dir2.vz = (obj->pos.z - typeOrObj->pos.z) >> 16;
            Obj_SetVar(obj, dst, Vec_ApproxLen(&dir2));
        }
        break;
    case QRY_SEES_NEAR:
        /* Con el jugador agachado, a tres cuartos del alcance. */
        if (((PlayerCtl *) g_pPlayerObj->ctl)->flags & PL_CROUCHED) {
            Ai_CanSee(obj, subject, dst, ((obj->ai->detectRange) - (obj->ai->detectRange >> 2)), 1, 1);
        } else {
            Ai_CanSee(obj, subject, dst, obj->ai->detectRange, 1, 1);
        }
        break;
    case QRY_ANGLE:
        if (Obj_AngleTo(obj, subject) >= 0) {
            angle = Obj_AngleTo(obj, subject);
        } else {
            angle = -Obj_AngleTo(obj, subject);
        }
        Obj_SetVar(obj, dst, angle);
        break;
    case QRY_SELF:
        Obj_SetVar(obj, dst, (s32) obj);
        break;
    case QRY_ANIM:
        Obj_SetVar(obj, dst, g_AnimExecArg->anim);
        break;
    case QRY_IN_SIGHTS:
        Obj_SetVar(obj, dst, Ai_InPlayerSights(obj));
        break;
    case QRY_SEES:
        if (((PlayerCtl *) g_pPlayerObj->ctl)->flags & PL_CROUCHED) {
            Ai_CanSee(obj, subject, dst, ((obj->ai->sightRange) - (obj->ai->sightRange >> 2)), 1, 1);
        } else {
            Ai_CanSee(obj, subject, dst, obj->ai->sightRange, 1, 1);
        }
        break;
    case QRY_HEARS:
        /* Oye un sonido con posición de menos de 60 fotogramas (2 s a 30 Hz) que no sea suyo dentro de su alcance de
           detección (3000 sin IA). */
        hearRange = 0xBB8;
        if (obj->ai != NULL) {
            hearRange = obj->ai->detectRange;
        }
        Obj_SetVar(obj, dst, 0);
        me[0] = (obj->pos.x >> 16);
        me[1] = (obj->pos.y >> 16);
        me[2] = (obj->pos.z >> 16);
        voiceIdx = 1;
        WHILE(voiceIdx < 0x18) {
            Voice *voice;

            voice = &(g_Voices)[voiceIdx];
            if (voice->loop == 0 && (g_VoiceState[voiceIdx] & 1) && voice->age < 0x3C &&
                !(voice->flags & (VOICE_NOT_3D | VOICE_SILENT)) &&
                (Handle_IsStale(&(g_Voices)[voiceIdx].obj) != 0 ||
                 Handle_IsObject(&(g_Voices)[voiceIdx].obj, &obj) == 0)) {
                dir2.vx = me[0] - (voice->x);
                dir2.vy = me[1] - (voice->y);
                dir2.vz = me[2] - (voice->z);
                if ((Vec_ApproxLen(&dir2) & 0xFFFF) < (s16) hearRange) {
                    Obj_SetVar(obj, dst, 1);
                }
            }
            voiceIdx++;
        }
        break;
    case QRY_SEES_IGNORE_OBJS:
        Ai_CanSee(obj, subject, dst, obj->ai->sightRange, 0, 1);
        break;
    }
    op = ANIM_NEXT(op, 3);
    return op;
}

/* Suelta el punto de la escena que ocupaba el objeto (AiBlock.heldPoint). */
void Ai_ReleaseScenePoint(Obj *obj) {
    s32 k = obj->ai->heldPoint;

    /* `h` es &points[k].hUser (0x30) escrito a mano: con el campo, gcc no da el mismo código. */
    if (k >= 0) {
        s32 points = (s32) ((SceneCtl *) g_pSceneObj->ctl)->points;
        u8 *h = (u8 *) (k * sizeof(ScenePoint) + points);

        h += 0x30;
        if (Handle_IsObject((s32 *) h, &obj) != 0) {
            h = (u8 *) (k * sizeof(ScenePoint) + points);
            h += 0x30;
            Handle_Set((s32 *) h, 0);
            h = (u8 *) obj;
            ((Obj *) h)->flags2 &= ~OBJ2_AT_POINT;
        }
    }
}

/* Devuelve al objeto los tres radios guardados en su AiBlock y la escala de velocidad a 1, quita la distancia de frenado y
   reinicia el bordeo de paredes (lado, sentido y la sonda del lado 0). */
void Ai_ResetSize(Obj *obj) {
    AiBlock *ai = obj->ai;

    obj->radius = ai->radius;
    obj->boundRadius = ai->boundRadius;
    obj->wallRadius = ai->wallRadius;
    ai->wallSide = 0;
    ai->slowDist = 0;
    obj->velScale = 0x10000;
    ai->wallReverse = 0;
    ai->wallProbe[0] = ai->wallProbeBase[0];
}

/* Quita los modos que mueven al objeto (AI_MOVES, 0x5C03). */
void Ai_ClearMoveFlags(AiBlock *ai) {
    ai->modes = (ai->modes & ~AI_MOVES);
}

/* Orden 47 de animación: arranca o para un comportamiento de la IA. */
AnimOp *AnimCmd_SetBehaviour(Obj *obj, AnimOp *op, s32 mask) {
    s32 backStep = -1;
    AiBlock *ai = obj->ai;
    s16 arg = op->arg[2];
    s16 p4 = ((s16 *) &op->arg[2])[1];
    s32 r = Anim_EvalArg(1, mask, op->arg[0], obj);

    /* Un modo (AI_*) lo arranca con sus argumentos (los de moverse se excluyen entre sí: se sueltan el punto de la
       escena y el tamaño); su negativo lo para. 0x2000 y -0x2000 pausan y reanudan la ruta; 0x8000 para todo. */
    switch (r) {
    case AI_CHASE:
        Ai_ClearMoveFlags(ai);
        Ai_ReleaseScenePoint(obj);
        Ai_ResetSize(obj);
        ai->modes |= AI_CHASE;
        ai->targetObj = (Obj *) Anim_EvalArg(2, mask, op->arg[1], obj);
        ai->slowDist = Anim_EvalArg(3, mask, arg, obj);
        ai->turnRate = Anim_EvalArg(4, mask, p4, obj);
        if (ai->turnRate <= 0) {
            ai->turnRate = 0x100;
        }
        break;
    case AI_CHASE2:
        Ai_ClearMoveFlags(ai);
        Ai_ReleaseScenePoint(obj);
        Ai_ResetSize(obj);
        ai->modes |= AI_CHASE2;
        ai->targetObj = (Obj *) Anim_EvalArg(2, mask, op->arg[1], obj);
        ai->chaseVar = Anim_EvalArg(3, mask, arg, obj);
        break;
    case AI_WALLS:
        if ((ai->modes |= AI_WALLS) == r) {
            Ai_ResetSize(obj);
        }
        ai->cruiseSpeed = ai->speed = Anim_EvalArg(2, mask, op->arg[1], obj);
        ai->unused0 = -10;
        ai->wallSide = Anim_EvalArg(3, mask, arg, obj);
        ai->wallReverse = (s16)Anim_EvalArg(4, mask, p4, obj);
        break;
    case AI_PATH:
        Ai_ClearMoveFlags(ai);
        Ai_ReleaseScenePoint(obj);
        Ai_ResetSize(obj);
        ai->modes |= AI_PATH;
        ai->path = Path_FindByKey(Anim_EvalArg(2, mask, op->arg[1], obj));
        ai->pathMode = Anim_EvalArg(3, mask, arg, obj);
        ai->waypoint = Path_NearestPoint(obj, ai->path);
        switch (ai->pathMode) {
        case PATH_FORWARD:
            ai->pathStep = 1;
            break;
        case PATH_BACKWARD:
            ai->pathStep = backStep;
            break;
        case PATH_PINGPONG:
            ai->pathStep = 1;
            break;
        case -1:
            ai->pathMode = PATH_PINGPONG;
            break;
        }
        break;
    case AI_SCENE_POINT:
        Ai_ClearMoveFlags(ai);
        Ai_ReleaseScenePoint(obj);
        Ai_ResetSize(obj);
        ai->modes |= AI_SCENE_POINT;
        ai->pointIdx = Anim_EvalArg(2, mask, op->arg[1], obj);
        ai->pointDistVar = Anim_EvalArg(3, mask, arg, obj);
        ai->arriveDist = Anim_EvalArg(4, mask, p4, obj);
        Ai_SetScenePoint(obj, obj->ai, obj->ai->pointIdx);
        ai->slowDist = Anim_EvalArg(5, mask, op->h.w, obj);
        break;
    case AI_POINT:
        Ai_ClearMoveFlags(ai);
        Ai_ReleaseScenePoint(obj);
        Ai_ResetSize(obj);
        ai->modes |= AI_POINT;
        ai->goalPoint = Anim_EvalArg(2, mask, op->arg[1], obj);
        ai->goalDistVar = Anim_EvalArg(3, mask, arg, obj);
        ai->arriveDist = Anim_EvalArg(4, mask, p4, obj);
        ai->slowDist = Anim_EvalArg(5, mask, op->h.w, obj);
        break;
    case 0x2000:
        ai->modes &= ~AI_PATH;
        break;
    case -0x2000:
        ai->modes |= AI_PATH;
        break;
    case 0x8000:
        ai->modes = 0;
        Ai_ReleaseScenePoint(obj);
        Ai_ResetSize(obj);
        break;
    case -AI_POINT:
        Ai_ResetSize(obj);
        ai->modes &= ~AI_POINT;
        break;
    case -AI_CHASE:
        Ai_ResetSize(obj);
        ai->modes &= ~AI_CHASE;
        break;
    case -AI_CHASE2:
        Ai_ResetSize(obj);
        ai->modes &= ~AI_CHASE2;
        break;
    case -AI_PATH:
        Ai_ResetSize(obj);
        ai->modes &= ~AI_PATH;
        break;
    case -AI_WALLS:
        ai->modes &= ~AI_WALLS;
        break;
    case -AI_UNUSED400:
        ai->modes &= ~AI_UNUSED400;
        break;
    case -AI_SCENE_POINT:
        Ai_ResetSize(obj);
        Ai_ReleaseScenePoint(obj);
        ai->modes &= ~AI_SCENE_POINT;
        break;
    }
    op = ANIM_NEXT(op, 3);
    return op;
}

/* Orden 50 de animación: guarda en una variable el objeto más cercano de un tipo. */
AnimOp *AnimCmd_FindNearest(Obj *obj, AnimOp *op, s32 mask) {
    s32 var = Anim_EvalArg(1, mask, op->arg[0], obj);

    Obj_SetVar(obj, var, (s32) Obj_FindNearestOfType(obj, Anim_EvalArg(2, mask, op->arg[1], obj)));
    op = ANIM_NEXT(op, 2);
    return op;
}

/* Orden 51 de animación: deja en una variable el punto de la escena que encuentra Ai_FindScenePoint. */
AnimOp *AnimCmd_FindScenePoint(Obj *obj, AnimOp *op, s32 mask) {
    s32 maxd = Anim_EvalArg(2, mask, op->arg[1], obj);
    s32 skip = Anim_EvalArg(3, mask, op->arg[2], obj);
    s32 scenePoint = Ai_FindScenePoint(obj, maxd, skip, (Anim_EvalArg(4, mask, op->arg[3], obj)),
                                       Anim_EvalArg(5, mask, op->arg[4], obj));

    Obj_SetVar(obj, Anim_EvalArg(1, mask, op->arg[0], obj), scenePoint);
    op = ANIM_NEXT(op, 5);
    return op;
}

/* Orden 52 de animación: lee un dato de un punto de la escena a una variable. */
AnimOp *AnimCmd_GetScenePoint(Obj *obj, AnimOp *op, s32 mask) {
    SVECTOR d;
    SceneCtl *scene;
    ScenePoint *point;
    s32 idx;
    s32 dst;

    scene = g_pSceneObj->ctl;
    point = scene->points;
    idx = Anim_EvalArg(1, mask, op->arg[0], obj);
    dst = Anim_EvalArg(2, mask, op->arg[1], obj);
    if (idx < scene->numPoints) {
        s32 dist;
        s32 d2;
        s32 d3;
        s32 a;
        s32 r;
        s32 lim;
        SVECTOR pos;

        switch (op->h.b.a) {
        case POINT_VAR:
            Obj_SetVar(obj, dst, point[idx].scriptVar);
            break;
        case POINT_ID:
            Obj_SetVar(obj, dst, point[idx].id);
            break;
        case POINT_PARAM:
            Obj_SetVar(obj, dst, point[idx].scriptParam);
            break;
        case POINT_KIND:
            Obj_SetVar(obj, dst, point[idx].kind);
            break;
        case POINT_SIDE:
            Obj_SetVar(obj, dst, point[idx].side);
            break;
        case POINT_USER:
            Obj_SetVar(obj, dst, (s32) inl_ObjFromHandle(point[idx].hUser));
            break;
        /* Si el punto sirve de cobertura contra el jugador: 0x7FFF si su entidad ha muerto; 0x7FFE si es un punto
           de id >= 500 y el objeto no está en él (más de 200 por encima o por debajo, o más de 100 por delante de su
           dirección), o si el jugador está a menos de 600; si no, el ángulo entre la dirección del punto y el
           jugador, cuando este está a menos de 3500 (7000 en los de clase 0x10), más lejos que el objeto y a menos de
           90°; 0x7FFD en otro caso. */
        case POINT_COVER:
            point += idx;
            if (point->id != 0) {
                s32 ent = point->entity;

                if (ent >= 0 && (((SceneCtl *) g_pSceneObj->ctl)->entityList[ent].flags & ENT_DEAD)) {
                    Obj_SetVar(obj, dst, 0x7FFF);
                    break;
                }
            }
            if (obj->ai->heldPoint == (s16)idx) {
                pos = obj->ai->target;
            } else {
                pos = point->pos;
            }
            d.vx = (obj->pos.x >> 16) - pos.vx;
            d.vy = (obj->pos.y >> 16) - pos.vy;
            d.vz = (obj->pos.z >> 16) - pos.vz;
            if (point->id >= 0x1F4 && (abs(d.vy) >= 0xC9 || inl_DotSV(&d, &point->dir) >= 0x65)) {
                Obj_SetVar(obj, dst, 0x7FFE);
                break;
            }
            dist = Vec_ApproxLen(&d);
            d.vx = (g_pPlayerObj->pos.x >> 16) - pos.vx;
            d.vy = (g_pPlayerObj->pos.y >> 16) - pos.vy;
            d.vz = (g_pPlayerObj->pos.z >> 16) - pos.vz;
            d2 = Vec_ApproxLen(&d);
            if (d2 < 0x258) {
                Obj_SetVar(obj, dst, 0x7FFE);
                break;
            }
    /* En LEVEL2P, la distancia del jugador más cercano; el ángulo, en cambio, sale siempre del 2 (`d` se queda con
       su vector) y la de 600 solo mira al 1. */
#ifdef LEVEL2P
            d.vx = (g_pPlayerObj2->pos.x >> 16) - pos.vx;
            d.vy = (g_pPlayerObj2->pos.y >> 16) - pos.vy;
            d.vz = (g_pPlayerObj2->pos.z >> 16) - pos.vz;
            d3 = Vec_ApproxLen(&d);
            if (d2 < d3) {
                d3 = d2;
            }
            d2 = d3;
#endif
            a = ratan2(point->dir.vx, point->dir.vz);
            a = (s16)(ratan2(d.vx, d.vz) - a);
            if (Angle_Wrap(a) >= 0) {
                r = ((s32 (*)(s32)) Angle_Wrap)(a);
            } else {
                r = -((s32 (*)(s32)) Angle_Wrap)(a);
            }
            lim = 0xDAC;
            if (point->kind == 0x10) {
                lim = 0x1B58;
            }
            if (d2 < lim && dist < d2 && (s16)r < 0x400) {
                Obj_SetVar(obj, dst, (s16)r);
            } else {
                Obj_SetVar(obj, dst, 0x7FFD);
            }
            break;
        default:
#ifndef LEVEL2P
            return ANIM_NEXT(op, 2);
#else
            op = ANIM_NEXT(op, 2);
            return op;
#endif
        }
    } else {
        Obj_SetVar(obj, dst, -1);
    }
    return ANIM_NEXT(op, 2);
}

/* Orden 53 de animación: escribe un dato de un punto de la escena. */
AnimOp *AnimCmd_SetScenePoint(Obj *obj, AnimOp *cmd, s32 ctx) {
    SceneCtl *scene;
    ScenePoint *base;
    u32 i;
    s32 v;

    scene = g_pSceneObj->ctl;
    base = scene->points;
    i = Anim_EvalArg(1, ctx, cmd->arg[0], obj);
    v = Anim_EvalArg(2, ctx, cmd->arg[1], obj);
    if (i < scene->numPoints) {
        switch (cmd->h.b.a) {
        case POINT_VAR:
            base[i].scriptVar = v;
            break;
        case POINT_USER:
            Handle_Set(&ELEM(base, i)->hUser, (Obj *) v);
            break;
        }
    }
    return ANIM_NEXT(cmd, 2);
}

/* Orden 54 de animación, según `mode` (0, todo): con el bit 1 coloca el objeto (en planta) en el destino de su IA;
 * con el 2 le da el rumbo del punto `idx` de la escena y, si no, con el 4 el de su dirección, guardado también en la
 * variable `var`. Si el punto tiene identificador, sus radios pasan a la mitad de los del AiBlock. Marca
 * OBJ2_AT_POINT; con un `idx` fuera de los puntos no hace nada. */
AnimOp *AnimCmd_SnapToScenePoint(Obj *obj, AnimOp *op, s32 mask) {
    s32 mode;
    s32 var;
    s32 idx;
    ScenePoint *point;
    SceneCtl *scene;

    scene = g_pSceneObj->ctl;
    point = scene->points;
    idx = Anim_EvalArg(1, mask, op->arg[0], obj);
    var = Anim_EvalArg(2, mask, op->arg[1], obj);
    mode = Anim_EvalArg(3, mask, op->arg[2], obj);
    if (idx < scene->numPoints) {
        s32 yaw;

        /* En un punto con identificador, radios a la mitad (para caber en el sitio); posición en planta del destino
           de la IA y rumbo del punto o de su dirección, según `mode` (0, todo). */
        if (point[idx].id != 0) {
            obj->boundRadius = ((((u16) obj->ai->boundRadius) << 0x10) >> 0x11);
            obj->wallRadius = ((((u16) obj->ai->wallRadius) << 0x10) >> 0x11);
        }
        if ((mode == 0) || (mode & 1)) {
            obj->pos.x = obj->ai->target.vx << 0x10;
            obj->pos.z = obj->ai->target.vz << 0x10;
        }
        if ((mode == 0) || (mode & 2)) {
            yaw = point[idx].rot.vy << 0x10;
            obj->rot.y = yaw;
            Obj_SetVar(obj, var, yaw);
        } else if (mode & 4) {
            ScenePoint *point2;

            point2 = ELEM(point, idx);
            yaw = ratan2(point2->dir.vx, point2->dir.vz) << 0x10;
            obj->rot.y = yaw;
            Obj_SetVar(obj, var, yaw);
        }
        obj->flags2 |= OBJ2_AT_POINT;
    }
    op = ANIM_NEXT(op, 3);
    return op;
}

/* Orden 55 de animación: Obj_QuadrantOf hacia otro objeto; el cuadrante y el ángulo, a dos variables. */
AnimOp *AnimCmd_GetQuadrant(Obj *obj, AnimOp *cmd, s32 ctx) {
    Obj *o;
    s32 a = Anim_EvalArg(1, ctx, cmd->arg[0], obj);
    s32 b = Anim_EvalArg(2, ctx, cmd->arg[1], obj);
    s32 c = Anim_EvalArg(4, ctx, cmd->arg[3], obj);
    s32 d = Anim_EvalArg(5, ctx, cmd->arg[4], obj);

    /* El otro objeto: el de ese tipo y esa instancia (la 0 si la instancia es -1) o, con tipo -1, el del argumento 3;
       sin él, 0 en las dos. */
    if (a != -1) {
        if ((s8) b != -1) {
            o = Obj_FindByType(a, b);
        } else {
            o = Obj_FindByType(a, 0);
        }
    } else {
        o = (Obj *) Anim_EvalArg(3, ctx, cmd->arg[2], obj);
    }
    if (o != NULL) {
        SVECTOR at;
        s32 yaw;

        at = (SVECTOR) {o->pos.x >> 16, o->pos.y >> 16, o->pos.z >> 16};
        Obj_SetVar(obj, c, Obj_QuadrantOf(obj, &at, &yaw));
        Obj_SetVar(obj, d, yaw);
    } else {
        Obj_SetVar(obj, c, 0);
        Obj_SetVar(obj, d, 0);
    }
    cmd = ANIM_NEXT(cmd, 5);
    return cmd;
}

/* Orden 56 de animación: llama a otro programa de animación como subrutina. Cinco niveles como mucho. */
AnimOp *AnimCmd_Call(Obj *obj, AnimOp *pos, s32 mask) {
    if (++g_AnimChan->depth < 6) {
        s32 i = Anim_EvalArg(1, mask, pos->h.w, obj);
        AnimCall *calls = &g_AnimChan->calls[g_AnimChan->depth - 1];
        AnimDef *a = obj->render->def->anims + i;
        calls->ret = ANIM_NEXT(pos, 0);
        calls->root = g_AnimDef->cmds;
        calls->cmds = a->cmds;
        calls->numCmds = a->numCmds;
        g_AnimChan->pos = (AnimOp *) a->cmds;
        pos = g_AnimChan->pos;
    } else {
        Fatal_ShowCode(5, 0x140);
        pos = ANIM_NEXT(pos, 0);
        g_AnimChan->depth = 5;
    }
    return pos;
}

/* Orden 57 de animación: vuelve de la subrutina. */
AnimOp *AnimCmd_Return(s32 unused, AnimOp *op) {
    s16 i = --g_AnimChan->depth;

    if (i >= 0) {
        AnimOp *ret = g_AnimChan->calls[i].ret;

        g_AnimChan->pos = ret;
        op = ret;
    } else {
        g_AnimChan->depth = 0;
        op = ANIM_NEXT(op, 0);
    }
    return op;
}

/* Orden 58 de animación: con Ai_SetScenePoint calcula la aproximación a un punto y deja en dos variables el
 * cuadrante y el giro hacia ella. */
AnimOp *AnimCmd_AimScenePoint(Obj *obj, AnimOp *cmd, s32 ctx) {
    AiBlock ai;
    s32 yaw;
    s32 r;
    ScenePoint *base = ((SceneCtl *) g_pSceneObj->ctl)->points;
    s32 a = Anim_EvalArg(1, ctx, cmd->arg[0], obj);
    s32 b = Anim_EvalArg(2, ctx, cmd->arg[1], obj);
    s32 c = Anim_EvalArg(3, ctx, cmd->arg[2], obj);

    if (Ai_SetScenePoint(obj, &ai, a) != 0) {
        SVECTOR approach;

        approach = (SVECTOR) {ai.approachX, base[a].pos.vy, ai.approachZ};
        r = Obj_QuadrantOf(obj, &approach, &yaw);
    } else {
        r = Obj_QuadrantOf(obj, &ai.target, &yaw);
    }
    Obj_SetVar(obj, b, r);
    Obj_SetVar(obj, c, yaw);
    return ANIM_NEXT(cmd, 3);
}

/* Orden 59 de animación: arranca una animación en el canal 1 si no es la que ya corre (compara el argumento sin
   evaluar: con una variable, su número). */
AnimOp *AnimCmd_SetAnim1(Obj *obj, AnimOp *op, s32 mask) {
    s16 v = op->h.w;

    if (obj->chan[1].animIdx != v) {
        Obj_SetAnim(obj, (s16)Anim_EvalArg(1, mask, v, obj), 0, 1);
    }
    op = ANIM_NEXT(op, 0);
    return op;
}

/* Orden 60 de animación: para el canal 1. */
AnimOp *AnimCmd_StopAnim1(Obj *obj, AnimOp *op) {
    obj->chan[1].animIdx = -1;
    obj->chan[1].toFrame = -1;
    obj->chan[1].anim = 0;
    return ANIM_NEXT(op, 0);
}

/* Orden 61 de animación: deja en una variable la animación del canal 1. */
AnimOp *AnimCmd_GetAnim1(Obj *obj, AnimOp *op, s32 mask) {
    Obj_SetVar(obj, Anim_EvalArg(1, mask, op->h.w, obj), obj->chan[1].animIdx);
    op = (AnimOp *) op->arg;
    return op;
}

/* Orden 62 de animación: Obj_ProbeMove a una variable. */
AnimOp *AnimCmd_ProbeMove(Obj *obj, AnimOp *op, s32 mask) {
    s32 a = Anim_EvalArg(1, mask, op->h.b.a, obj);
    s32 b = (s16) Anim_EvalArg(2, mask, op->h.b.b, obj);
    s32 c = Anim_EvalArg(3, mask, op->arg[0], obj);

    Obj_SetVar(obj, a, Obj_ProbeMove(obj, b, c));
    op = ANIM_NEXT(op, 1);
    return op;
}

/* Orden 63 de animación: enciende bits de request en otro objeto. */
AnimOp *AnimCmd_RequestTo(Obj *obj, AnimOp *op, s32 mask) {
    Obj *other;

    other = (Obj *) Anim_EvalArg(1, mask, op->arg[0], obj);
#ifdef PORT
    /* Puerto nativo: a veces la variable no tiene un objeto sino un número pequeño (4, en la misión 4); la consola
       escribía en la memoria baja sin que se notara, aquí el juego se caía. */
    if ((u32) other < 0x10000) {
        other = NULL;
    }
#endif
    if (other != 0) {
        other->request = (other->request | Anim_EvalArg(2, mask, op->arg[1], obj));
    }
    return ANIM_NEXT(op, 2);
}

/* Orden 64 de animación: enciende bits de state en otro objeto. */
AnimOp *AnimCmd_StateTo(Obj *obj, AnimOp *op, s32 mask) {
    Obj *other;

    other = (Obj *) Anim_EvalArg(1, mask, op->arg[0], obj);
#ifdef PORT
    /* Puerto nativo: a veces la variable no tiene un objeto sino un número pequeño (4, en la misión 4); la consola
       escribía en la memoria baja sin que se notara, aquí el juego se caía. */
    if ((u32) other < 0x10000) {
        other = NULL;
    }
#endif
    if (other != 0) {
        other->state = (other->state | Anim_EvalArg(2, mask, op->arg[1], obj));
    }
    return ANIM_NEXT(op, 2);
}

/* Orden 65 de animación: pone RenderObj.alpha. */
AnimOp *AnimCmd_SetAlpha(Obj *obj, AnimOp *op, s32 mask) {
    if (obj->render != NULL) {
        obj->render->alpha = Anim_EvalArg(1, mask, op->h.b.a, obj);
    }
    op = ANIM_NEXT(op, 0);
    return op;
}

/* Orden 67 de animación: manda un mensaje (Msg_Send) con el propio objeto como emisor. */
AnimOp *AnimCmd_SendMsgSelf(Obj *obj, AnimOp *op, s32 mask) {
    Msg_Send(Anim_EvalArg(1, mask, op->h.w, obj), obj, 0, 0);
    op = (AnimOp *) op->arg;
    return op;
}

/* Orden 68 de animación: lleva el objeto a su destino según el modo (h.b.b): 0, x, z y rumbo; 1, solo x y z (la y no
   cambia); 2, solo rumbo; otro, nada. Con rumbo, también guarda rot.y (16.16) en la variable que da h.b.a
   (Anim_EvalArg). */
AnimOp *AnimCmd_SnapToGoal(Obj *obj, AnimOp *op, s32 mask) {
    u8 mode = op->h.b.b;

    if (mode == 0 || mode == 1) {
        obj->pos.x = obj->goal.vx << 16;
        obj->pos.z = obj->goal.vz << 16;
    }
    if (mode == 0 || mode == 2) {
        obj->rot.y = obj->goalRot.vy << 16;
        Obj_SetVar(obj, Anim_EvalArg(1, mask, op->h.b.a, obj), obj->rot.y);
    }
    return ANIM_NEXT(op, 0);
}

/* Orden 69 de animación: deja en una variable si el modelo tiene esa animación de pose. */
AnimOp *AnimCmd_HasAnim(Obj *obj, AnimOp *cmd, s32 ctx) {
    RenderObj *mdl = obj->render;

    *(Obj_VarPtr(Anim_EvalArg(1, ctx, cmd->arg[0], obj), obj)) = mdl->poseAnims[Anim_EvalArg(2, ctx, cmd->arg[1], obj)] != 0;
    return ANIM_NEXT(cmd, 2);
}

/* Orden 70 de animación: orienta el objeto hacia otro (o copia su rumbo), guarda el ángulo y lo coloca a una distancia de él. */
AnimOp *AnimCmd_FaceObj(Obj *obj, AnimOp *op, s32 mask) {
    SVECTOR v;
    u32 dist = Anim_EvalArg(2, mask, op->h.w, obj);
    Obj *t = (Obj *) Anim_EvalArg(1, mask, op->arg[0], obj);
    u32 x = op->arg[1];
    s32 side = Anim_EvalArg(3, mask, x & 0xFFFF, obj);
    s32 var = Anim_EvalArg(4, mask, (x >> 16) & 0xFFF, obj);
    s32 mode = Anim_EvalArg(5, mask, x >> 28, obj);
    SVECTOR w = {0, 0, 0, 0};

    /* Modo 0: mira hacia el otro; bit 0: toma su rumbo; otro, no hace nada. El ángulo se guarda además en la
       variable `var`. */
    if (mode == 0) {
        s32 r;

        setVector(&v, (t->pos.x >> 16) - (obj->pos.x >> 16), 0, (t->pos.z >> 16) - (obj->pos.z >> 16));
        VectorNormalSS(&v, &v);
        r = ratan2(v.vx, v.vz) << 16;
        Obj_SetVar(obj, var, r);
        obj->rot.y = r;
    } else if (mode & 1) {
        setVector(&v, t->m.m[0][2], 0, t->m.m[2][2]);
        Obj_SetVar(obj, var, t->rot.y);
        obj->rot.y = t->rot.y;
    } else {
        op = ANIM_NEXT(op, 2);
        return op;
    }
    /* Se coloca a `dist` por detrás en esa dirección, desde el otro o desde un punto desplazado `side` en su eje X
       (solo X y Z). */
    if ((s16) side != 0) {
        s32 flag;

        w.vx = side;
        gte_SetRotMatrix(&t->m);
        gte_SetTransMatrix(&t->m);
        gte_ldv0(&w);
        gte_rt();
        gte_stsv_mac(&w);
        gte_stflg(&flag);
        obj->pos.x = (((-v.vx * dist) >> 12) + w.vx) << 16;
        obj->pos.z = (((-v.vz * dist) >> 12) + w.vz) << 16;
    } else {
        obj->pos.x = t->pos.x + (((-v.vx * dist) >> 12) << 16);
        obj->pos.z = t->pos.z + (((-v.vz * dist) >> 12) << 16);
    }
    op = ANIM_NEXT(op, 2);
    return op;
}

/* Orden 71 de animación: apaga todos los disparadores del canal. */
AnimOp *AnimCmd_ClearTriggers(Obj *obj, AnimOp *op) {
    u32 i;
    AnimChan *chan = g_AnimChan;

    for (i = 0; i < obj->numTriggers; i++) {
        chan->trig[i].flags = 0;
    }
    return ANIM_NEXT(op, 0);
}

/* Orden 72 de animación: manda un mensaje a un objeto. */
AnimOp *AnimCmd_SendMsg(Obj *obj, AnimOp *op, s32 mask) {
    Msg_SendMessageDirectly((Obj *) Anim_EvalArg(2, mask, op->arg[0], obj), 0, Anim_EvalArg(1, mask, op->h.w, obj));
    return ANIM_NEXT(op, 1);
}

#ifndef LEVEL2P
/* Orden 73 de animación: arranca la alarma de un punto de la escena y la pide a los demás enemigos. */
AnimOp *AnimCmd_Alarm(Obj *obj, AnimOp *op, s32 mask) {
    s32 pointIdx = Anim_EvalArg(1, mask, op->arg[0], obj);
    s32 snd = Anim_EvalArg(2, mask, op->arg[1], obj);
    s32 pitch = Anim_EvalArg(3, mask, op->arg[2], obj);
    s32 pitchRand = Anim_EvalArg(4, mask, op->arg[3], obj);
    s32 vol = Anim_EvalArg(5, mask, op->arg[4], obj);
    s32 volRand = Anim_EvalArg(6, mask, op->arg[5], obj);
    s32 bank = Anim_EvalArg(7, mask, op->arg[6], obj);

    /* Solo si no suena ya ninguna alarma; el banco, el dado o el del modelo. */
    if (g_AlarmPoint < 0) {
        Obj *alarm;

        if (bank == -1) {
            ObjDef *def = obj->render->def;

            bank = 0;
            if (def != NULL) {
                bank = def->soundBank;
            }
        }
        alarm = Alarm_Create(snd, bank, 0xA, 0, vol, volRand, pitch, pitchRand, pointIdx);
        if (alarm != NULL) {
            Obj *o;
            Obj *q;
            SceneCtl *scene;
            ScenePoint *pt;
            Entity *ent;

            /* Los demás soldados vivos reciben REQ_ALARM y los objetos de la entidad del punto emiten MSG_ALARM. */
            g_AlarmPoint = pointIdx;
            ObjList_InsertAfterCamera(alarm);
            g_pAlarmObj = alarm;
            for (o = g_pObjectList; o != NULL; o = o->next) {
                if (o->type == TYPE_SOLDIER && !(o->flags & (OBJ_DELETED | OBJ_DEAD)) && o != obj) {
                    o->request |= REQ_ALARM;
                }
            }
            scene = g_pSceneObj->ctl;
            pt = &scene->points[pointIdx];
            ent = &scene->entityList[pt->entity];
            for (q = g_pObjectList; q != NULL; q = q->next) {
                if (ent == q->entity) {
                    Msg_Send(MSG_ALARM, q, 0, 0);
                }
            }
        }
    }
    op = ANIM_NEXT(op, 7);
    return op;
}
#endif

#ifdef LEVEL2P
/* Orden 73 de animación, que en LEVEL2P es como la 9: ni hace nada ni avanza. */
AnimOp *AnimCmd_Nop73(s32 unused, AnimOp *op) {
    return op;
}
#endif

/* Orden 49 de animación: devuelve 0, que el bucle de Obj_UpdateAnim toma como fin de las órdenes. */
AnimOp *AnimCmd_Null49(void) {
    return 0;
}

/* Enciende el bit `n` de `f` y, si `val` es 0, lo apaga. */
#define SET_BIT(f, n) \
    m = 1 << (n); \
    t = f |= m; \
    if (val == 0) { \
        t ^= m; \
    } \
    f = t;

/* Escribe una variable del objeto: de sistema (VAR_SYSTEM; solo SYS_SAVED_POS hace algo), un bit de flags, flags2 o
   varBits (VAR_FLAGS, VAR_FLAGS2, VAR_BITS), o la tabla `vars`. */
void Obj_SetVar(Obj *obj, s32 idx, s32 val) {
    s32 m;
    s32 t;

    /* De las de sistema solo SYS_SAVED_POS hace algo: guarda la posición (0) o vuelve a ella; las de bits, uno de
       flags, flags2 o varBits; el resto, `vars`. */
    if ((u32) (idx - VAR_SYSTEM) < 0x20) {
        if (idx == VAR_SYSTEM + SYS_SAVED_POS) {
            AiBlock *ai = obj->ai;

            if (ai != NULL) {
                if (val == 0) {
                    ai->savedPos = obj->pos;
                } else {
                    obj->pos = ai->savedPos;
                }
            }
        }
    } else if (idx & (VAR_FLAGS | VAR_FLAGS2 | VAR_BITS)) {
        if (idx & VAR_BITS) {
            Obj *w;

            idx &= ~VAR_BITS;
            w = (Obj *) (((u32) idx >> 5) + (s32 *) obj);
            SET_BIT(w->varBits[0], idx & 0x1F)
        } else if (idx & VAR_FLAGS) {
            idx -= VAR_FLAGS;
            SET_BIT(obj->flags, idx)
        } else if (idx & VAR_FLAGS2) {
            idx -= VAR_FLAGS2;
            SET_BIT(obj->flags2, idx)
        }
    } else {
        obj->vars[idx] = val;
    }
}

/* Variable ^= valor. */
void Obj_XorVar(Obj *obj, s32 idx, s32 val) {
    Obj_SetVar(obj, idx, val ^ Obj_GetVar(idx, obj));
}

/* Variable |= valor. */
void Obj_OrVar(Obj *obj, s32 idx, s32 val) {
    Obj_SetVar(obj, idx, val | Obj_GetVar(idx, obj));
}

/* Variable &= valor. */
void Obj_AndVar(Obj *obj, s32 idx, s32 val) {
    Obj_SetVar(obj, idx, val & Obj_GetVar(idx, obj));
}

/* Lee una variable del objeto. De 0x60 a 0x7F (VAR_SYSTEM + SYS_*) son consultas sobre el jugador, el nivel o el
   propio objeto; con VAR_FLAGS, VAR_FLAGS2 o VAR_BITS, un bit de flags, flags2 o varBits; si no, `vars`. */
s32 Obj_GetVar(s32 idx, Obj *obj) {
    Voice *v;

    if ((u32)(idx - VAR_SYSTEM) < 0x20) {
        Obj *o;
        s32 n;
        s32 voice;
        Voice *voices;

        switch (idx - VAR_SYSTEM) {
        case SYS_PLAYER_BANK:
            return g_pPlayerObj->render->def->soundBank;
        case SYS_PLAYER_FADED:
            return g_pPlayerObj->flags2 & OBJ2_SEMITRANS;
        case SYS_GOAL:
            return (s32)&obj->goal.vx;
        case SYS_PLAYER_BEHIND:
            {
                SVECTOR d;
                SVECTOR v;

                d.vx = (g_pPlayerObj->pos.x >> 16) - (obj->pos.x >> 16);
                d.vy = 0;
                d.vz = (g_pPlayerObj->pos.z >> 16) - (obj->pos.z >> 16);
                setVector(&v, obj->m.m[0][2], 0, obj->m.m[2][2]);
                return (u32) inl_DotSV(&d, &v) >> 31;
            }
        case SYS_DRAWN:
            return obj->drawn;
        case SYS_PLAYER_WEAPON:
            return ((PlayerCtl *) g_pPlayerObj->ctl)->weapon;
        case SYS_PLAYER_ANIM:
            return g_pPlayerObj->chan[0].animIdx;
        case SYS_FIRE_HELD:
            return CtlActionHeld(0, CTL_FIRE);
        case SYS_TALKING:
            voice = obj->soundVoice;
            if (voice <= 0 || voice >= 24) {
                return 0;
            }
            voices = g_Voices;
            v = &voices[voice];
            if (v->loop == 0 && (g_VoiceState[voice] & 1) && v->age < 0x78 && !(v->flags & VOICE_NOT_3D)) {
                return 1;
            }
            return 0;
        case SYS_ALARM_POINT:
#ifndef LEVEL2P
            return g_AlarmPoint;
        case SYS_PLAYER_LOW:
            return g_pPlayerObj->flags2 & OBJ2_CROUCHED;
        case SYS_PLAYER_CROUCHED:
            return (((PlayerCtl *) g_pPlayerObj->ctl)->flags & PL_CROUCHED) != 0;
#else
            return g_ScriptVar9;
        case SYS_PLAYER_LOW:
            return g_pPlayerObj->flags2 & OBJ2_CROUCHED;
        case SYS_PLAYER_CROUCHED:
            return (((PlayerCtl *) g_pPlayerObj->ctl)->flags & PL_CROUCHED) != 0;
#endif
        case SYS_SOLDIERS_NEAR:
            n = 0;
            for (o = g_pObjectList; o != NULL; o = o->next) {
                SVECTOR d;

                if (o->type != TYPE_SOLDIER || o == obj || (o->flags & (OBJ_DELETED | OBJ_DEAD))) {
                    continue;
                }
                d.vx = (obj->pos.x - o->pos.x) >> 16;
                d.vy = (obj->pos.y - o->pos.y) >> 16;
                d.vz = (obj->pos.z - o->pos.z) >> 16;
                if ((u16)Vec_ApproxLen(&d) < 0xBB8) {
                    if (abs(d.vy) < 0x3E8) {
                        n++;
                    }
                }
            }
            return n;
        case SYS_ALERT_POS:
#ifndef LEVEL2P
            return (s32) &g_AlertQueue.pos;
        case SYS_DY_PLAYER:
            return (obj->pos.y >> 16) - (g_pPlayerObj->pos.y >> 16);
#else
            return (s32)g_ScriptVar14;
        case SYS_DY_PLAYER:
            return (obj->pos.y >> 16) - (g_pPlayerObj->pos.y >> 16);
#endif
        case SYS_MODEL_ID:
            return obj->render->def->id;
        case SYS_PLAYER_SEES:
            if (ABS(Obj_AngleTo(g_pPlayerObj, obj)) >= 0x258) {
                return 0;
            }
            {
                VECTOR p1;
                VECTOR p2;
                SVECTOR hit;
                s32 hn;

                p1.vx = g_pPlayerObj->pos.x;
                p1.vy = g_pPlayerObj->pos.y - g_pPlayerObj->height;
                p1.vz = g_pPlayerObj->pos.z;
                setVector(&p2, obj->pos.x, obj->pos.y - obj->height, obj->pos.z);
                return (u32)World_TraceLine(&p1, &p2, &hit, &hit, &hn, &obj->trace, 0) >> 31;
            }
        case SYS_MISSION:
            return g_LevelParams.mission;
        case SYS_LEVEL:
            return g_LevelParams.level;
        case SYS_GOAL_DIST:
            {
                SVECTOR d;

                d.vx = (g_pPlayerObj->pos.x >> 16) - obj->goal.vx;
                d.vy = (g_pPlayerObj->pos.y >> 16) - obj->goal.vy;
                d.vz = (g_pPlayerObj->pos.z >> 16) - obj->goal.vz;
                return Vec_ApproxLen(&d);
            }
        }
    } else if (idx & (VAR_FLAGS | VAR_FLAGS2 | VAR_BITS)) {
        s32 bit;
        s32 r;

        if (idx & VAR_BITS) {
            idx ^= VAR_BITS;
            bit = 1;
            r = obj->varBits[idx >> 5];
            idx &= 0x1F;
            bit <<= idx;
            r &= bit;
        } else if (idx & VAR_FLAGS) {
            bit = 1;
            r = obj->flags;
            idx -= VAR_FLAGS;
            bit <<= idx;
            r &= bit;
        } else if (idx & VAR_FLAGS2) {
            idx -= VAR_FLAGS2;
            bit = 1;
            r = obj->flags2;
            bit <<= idx;
            r &= bit;
        } else {
            return 0;
        }
        return r != 0;
    } else {
        return obj->vars[idx];
    }
    return 0;
}

RODATA_PAD(1);

/* Pone a 0 las 40 variables y los bits sueltos (varBits). */
void Obj_ClearVars(Obj *obj) {
    s32 i;

    for (i = 0; i < 40; i++) {
        obj->vars[i] = 0;
    }
    for (i = 0; i < 1; i++) {
        obj->varBits[i] = 0;
    }
}

/* Dirección de la variable n de la tabla `vars`. */
s32 *Obj_VarPtr(s32 idx, Obj *obj) {
    return idx + obj->vars;
}

/* Valor de un argumento de una orden. Si su bit está en la máscara es el número de una variable. */
s32 Anim_EvalArg(s32 bit, s32 mask, s32 v, Obj *obj) {
    s32 r;

    mask &= 1 << (bit - 1);
    if (mask) {
        r = Obj_GetVar(v, obj);
    } else {
        r = v;
    }
    return r;
}

/* Entrada de g_AnimCmds: la función de la orden y su número. */
typedef struct { AnimOp *(*fn)(Obj *, AnimOp *, s32); s32 num; s32 b; } AnimCmdEntry;

extern AnimCmdEntry g_AnimCmds[];

/* Ejecuta una orden del programa de animación por la tabla g_AnimCmds y avanza el puntero. */
s32 Anim_Exec(AnimOp **pc, Obj *obj, AnimChan *chan, PoseSel *sel, s32 dry, s32 chanIdx) {
    u32 op;
    g_AnimExecArg = sel;
    g_AnimYield = 0;
    g_AnimChan = chan;
    g_AnimExecDry = dry;
    g_AnimChanIdx = chanIdx;
    g_AnimDef = chan->anim;
    op = (*pc)->h.flags;
    /* `(&tabla[i])->fn`: con `tabla[i].fn` la dirección de la tabla va a otro registro. */
    *pc = (&g_AnimCmds[op >> 24])->fn(obj, *pc, (op >> 16) & 0xFF);
    return g_AnimYield;
}

#ifdef LEVEL2P
ASM_PAD(1);
#endif
