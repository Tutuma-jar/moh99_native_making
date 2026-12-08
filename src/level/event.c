/* Acciones de los guiones: estado del nivel, efectos, sonidos, objetivos y consultas. */
#include "game.h"

extern char *g_ScriptTexts[];
extern s32 g_ScriptTextLast;
extern s32 g_ObjectiveDone[];
extern char *g_ObjectiveTexts[];
extern s32 g_ObjectiveIds[];
extern Vec3 g_EffectPos;

/* Crea la entidad si no estaba ya creada (bit 0 de sus banderas). */
void Entity_SpawnOnce(Entity *ent, s32 unused) {
    if (!(ent->flags & ENT_SPAWNED)) {
        ent->flags |= ENT_SPAWNED;
        Entity_Spawn(ent);
    }
}

/* Orden del guion: borra el objeto. */
void Script_DeleteObj(Obj *obj) {
    Obj_Delete(obj);
}

#ifdef LEVEL2P
/* Estado del nivel desde el guion: 0 niebla, 2 objetivos principales cumplidos, 3 fin de nivel; 1 (música) y 4 (alarma),
   nada. */
void Level_SetState(s32 what, s32 val) {
    if (what == 0) {
        g_pScene->fogDist = val;
        SetFogNear(val, 0x190);
        return;
    }
    /* La música (1) no hace nada. */
    if (what == 1) {
        return;
    }
    if (what == 2) {
        g_bPrimaryObjectivesComplete = val;
        return;
    }
    if (what != 3) {
        return;
    }
    g_LevelFlags |= LVL_WON | LVL_QUIT;
    return;
}
#endif

INCLUDE_RODATA("asm/level/nonmatchings/event", s_InShadow);

#ifndef LEVEL2P
INCLUDE_RODATA("asm/level/nonmatchings/event", s_AmbienceVbPath);
INCLUDE_RODATA("asm/level/nonmatchings/event", s_MusicVbPath);
INCLUDE_RODATA("asm/level/nonmatchings/event", s_MusicTwice);
#endif

extern char s_AmbienceVbPath[];
extern char s_MusicVbPath[];
extern char s_MusicTwice[];

#ifndef LEVEL2P
/* Estado del nivel desde el guion: 0 niebla, 1 empieza la música (durante el arranque de una vida solo la pide), 2
   objetivos principales cumplidos, 3 fin de nivel, 4 Alarm_Start con el id de punto `val` (enciende la alarma o, si ya
   suena, la acaba). */
void Level_SetState(s32 what, s32 val) {
    char buf[32];

    if (what == 0) {
        g_pScene->fogDist = val;
        SetFogNear(val, 0x190);
    } else if (what == 1) {
        if (g_InitingLife != 0) {
            g_MusicWanted = what;
            return;
        }
        g_MusicOn = what;
        if (g_MusicActivated == 0) {
            g_MusicActivated = what;
            SpuSetIRQCallback(Music_OnIrq);
            if (g_GameOpts.ambienceOnly != 0) {
                sprintf(buf, s_AmbienceVbPath, g_LevelParams.mission, g_LevelParams.level, g_LevelParams.mission,
                        g_LevelParams.level);
            } else {
                sprintf(buf, s_MusicVbPath, g_LevelParams.mission, g_LevelParams.level, g_LevelParams.mission,
                        g_LevelParams.level);
            }
            Music_Start(buf);
        } else {
            printf(s_MusicTwice);
        }
    } else if (what == 2) {
        g_bPrimaryObjectivesComplete = val;
    } else if (what == 3) {
        g_LevelFlags |= LVL_WON | LVL_QUIT;
    } else if (what == 4) {
        Alarm_Start(val);
    }
}
#endif

/* Cuando el guion lo lanza un mensaje directo de un objeto (un disparo que toca un prop), no hay disparador y `ent`
   es NULL: el original lee igualmente `ent->def` (en la PS1, la palabra de la dirección 4 de la memoria baja: no
   falla). Explosion_Create solo usa ese def cuando no hay objeto, y con objeto no lo mira. */
#ifdef PORT
#define SPAWN_ENT_DEF(e) ((e) != NULL ? (e)->def : NULL)
#else
#define SPAWN_ENT_DEF(e) ((e)->def)
#endif

/* Efecto de guion por clase: explosiones, restos, humo y destello en el objeto o en un punto. */
void SpawnEffect(Obj *obj, Entity *ent, s32 kind) {
    Vec3 *vec;
    s32 count;
    s32 count2;
    Obj *other;
    Obj *obj2;

    /* En el objeto o, sin él, en la posición de la entidad. */
    if (obj != NULL) {
        vec = &obj->pos;
    } else {
        g_EffectPos.x = ent->def->pos.vx << 0x10;
        g_EffectPos.y = ent->def->pos.vy << 0x10;
        vec = &g_EffectPos;
        g_EffectPos.z = ent->def->pos.vz << 0x10;
    }
    /* 0 y 5: explosión pequeña con restos (con sonido la 0); 1 y 6: 2 a 4 restos con humo, la 1 la mitad de las veces
       con sonido de rebote; 2: fuente de humo; 3: solo restos; 4: explosión grande que no daña al jugador, con
       destello; 7 y 8: explosión mínima con 2 a 4 restos con humo (sonido la 7). Ninguna crea chispas. */
    switch (kind) {
    case 0:
    case 5:
        Explosion_Create(obj, 4, 4, 0x3C, 0x10000, 0x1000, 0x40000, 7, SPAWN_ENT_DEF(ent));
        Debris_Create(vec, 5, ((rand() * 5) >> 0xF) + 0xF, 0x28, 0x19, 0x50, 0x1E, 0x3FF, 0x3F, 0x3E0, 0xFF, 1,
                      0x17FFF, 0, 0);
        if (kind == 0) {
            Explosion_PlaySound(obj);
        }
        break;
    case 1:
    case 6:
        count = ((rand() * 3) >> 0xF) + 2;
        Debris_Create(vec, 1, count, 0x1E, 0x19, 0xF, 0x64, 0x3F4, 0xE0, 0x3E0, 0xFE, 0xF, 0x10000, 1,
                      (inl_Rand(4)) + 6);
        if ((kind == 1) && (((rand() * 0x64) >> 0xF) < 0x32)) {
            s32 rnd = rand();
            s32 biased = rnd;

            if (rnd < 0) {
                biased = rnd + 3;
            }
            Sound_Play(0, SND0_RICOCHET + rnd - ((biased >> 2) * 4), obj, 0xCCCC, 0, 0x8000, 0x2000, 0, 0, 0, 0);
            return;
        }
        break;
    case 2:
        other = SmokeSource_Create();
        other->pos = *vec;
        ObjList_InsertAfterCamera(other);
        return;
    case 3:
        Debris_Create(vec, 5, ((rand() * 5) >> 0xF) + 0xF, 0x28, 0x19, 0xF, 0x64, 0x3F4, 0xE0, 0x3E0, 0xFE, 0xF,
                      0x17FFF, 0, 0);
        return;
    case 4:
        obj2 = Explosion_Create(obj, 0x12, 0x1E, 0x320, 0x40000, 0x5000, 0x140000, 3, SPAWN_ENT_DEF(ent));
        if (obj2 != NULL) {
            obj2->collideMask = OBJ_ENEMY | OBJ_DOG | OBJ_PROP | OBJ_SCENE | OBJ_GRENADE | OBJ_TARGET;
        }
        Explosion_PlaySound(obj);
        ScreenFlash_Create(1, 1, 2, 2, 0xC0, 0xC0, 0xC0, 0x80, 0x80, 0x80);
        return;
    case 7:
    case 8:
        Explosion_Create(obj, 6, 0xA, 0xF, 0x3000, 0x200, 0x20000, 5, SPAWN_ENT_DEF(ent));
        count2 = ((rand() * 3) >> 0xF) + 2;
        Debris_Create(vec, 1, count2, 0x1E, 0x19, 0xF, 0x64, 0x3F4, 0xE0, 0x3E0, 0xFE, 0xF, 0x10000, 1,
                      (inl_Rand(4)) + 6);
        if (kind == 7) {
            Explosion_PlaySound(obj);
        }
        break;
    }
}

RODATA_PAD(1);

/* Sound_Play con los argumentos de la instrucción de guion. */
s32 ScriptSound_Play(Obj *obj, Entity *unused, s32 mode, s32 bank, s32 snd, s32 pitch, s32 pitchRand, s32 vol,
                     s32 volRand) {
    if (bank != 0) {
        bank--;
    }
    return Sound_Play(bank, snd, obj, vol, volRand, pitch, pitchRand, 0, mode == 3, 0, 0);
}

/* Sound_StopVoice para la instrucción de guion. */
void ScriptSound_Stop(s32 voice) {
    Sound_StopVoice(voice);
}

/* Texto de guion en pantalla, bajando una línea cada vez que cambia. */
void ShowScriptText(Entity *unused, Obj *obj, s32 textIdx) {
    if (g_TextCount < 50) {
        if (textIdx != g_ScriptTextLast) {
            g_ScriptTextLast = textIdx;
            g_ScriptTextY += 12;
            if (g_ScriptTextY >= 0x9D) {
                g_ScriptTextY = 0x78;
            }
        }
        Text_Add(g_ScriptTexts[textIdx], 0x14, g_ScriptTextY, 0x80, 0x80, 0x80, 1, 100, TEXT_ID_NONE, 3, 0);
    }
}

/* Si la lista de etiquetas (EntityDef.tags) de la entidad del objeto `obj`, o de la entidad `ent`, tiene una entrada cuyo
   byte bajo es `filterArg`. */
s32 Entity_HasTag(Obj *obj, Entity *ent, s32 filterArg) {
    s32 found = 0;
    s32 *list;

    if (obj != 0) {
        ent = obj->entity;
    }
    if (ent == 0) {
        return 0;
    }
    list = ent->def->tags;
    if (list != NULL) {
        s32 *p = list + 1;
        s32 *end = p + list[0];

        for (; p < end; p++) {
            if ((u8) *p == filterArg) {
                found = 1;
                break;
            }
        }
    }
    return found;
}

/* Si las listas de etiquetas de dos entidades (cada una por objeto o por entidad) comparten una entrada del grupo `filterArg` (los 16 bits altos de cada entrada). */
s32 Entity_ShareTag(Obj *obj, Entity *ent, Obj *other, Entity *ent2, s32 filterArg) {
    u32 *tags;
    s32 found = 0;
    EntityDef *otherDef = NULL;
    EntityDef *def = NULL;

    /* Las entidades salen de los objetos si se dan. */
    if (obj != 0) {
        ent = obj->entity;
    }
    if (ent != 0) {
        def = ent->def;
    }
    if (other != 0) {
        ent2 = other->entity;
    }
    if (ent2 != 0) {
        otherDef = ent2->def;
    }
    tags = def->tags;
    if (tags != NULL) {
        u32 *otherTags = otherDef->tags;

        if (otherTags != NULL) {
            s32 numTags = tags[0];
            s32 numOtherTags = otherTags[0];

            if (numTags != 0 && numOtherTags != 0) {
                u32 *tag = tags + 1;
                u32 *otherTag = otherTags + 1;
                u32 *end = tag + numTags;
                u32 *otherEnd = otherTag + numOtherTags;

                /* Las listas van ordenadas (grupo en los 16 bits altos): se salta hasta el grupo y se cruzan las dos
                   como en una mezcla ordenada hasta una entrada igual o salir del grupo. */
                while (tag < end && *tag >> 16 < (u32) filterArg) {
                    tag++;
                }
                while (otherTag < otherEnd && ((u16 *) otherTag)[1] < (u32) filterArg) {
                    otherTag++;
                }
                while (tag < end && otherTag < otherEnd) {
                    u32 y;
                    u32 x = *tag;

                    if (x >> 16 != filterArg) {
                        break;
                    }
                    y = *otherTag;
                    if (y >> 16 != filterArg) {
                        break;
                    }
                    if (x < y) {
                        tag++;
                    } else if (y < x) {
                        otherTag++;
                    } else {
                        found = 1;
                        break;
                    }
                }
            }
        }
    }
    return found;
}

extern s32 (*g_ScriptQueries[])(s32, s32);

/* Llama a la consulta n de g_ScriptQueries con dos argumentos. Las dos de la tabla (Query_IsPlayer, Query_IsDead)
   solo leen el primero. */
s32 RunQuery(s32 obj, s32 arg, s32 query) {
    return g_ScriptQueries[query](obj, arg);
}

/* Añade un objetivo a la misión (o lo reinicia si ya estaba). */
void Objective_Add(s32 id, s32 k) {
    s32 i = 0;

    if (g_ObjectiveCount > 0) {
        do {
            if (g_ObjectiveIds[i] == id) {
                g_ObjectiveDone[i] = 0;
                g_ObjectiveTexts[i] = (char *) g_ScriptTexts[k];
                g_ObjectiveIds[i] = id;
                return;
            }
            i++;
        } while (i < g_ObjectiveCount);
    }
    g_ObjectiveDone[g_ObjectiveCount] = 0;
    i = g_ObjectiveCount++;
    g_ObjectiveTexts[i] = (char *) g_ScriptTexts[k];
    g_ObjectiveIds[i] = id;
}

/* Quita un objetivo de la lista (pasa el último a su hueco). Si no está, se pierde igualmente el último: el original no
   lo comprueba. */
void Objective_Remove(s32 id) {
    s32 i;
    s32 n;

    for (i = 0; i < g_ObjectiveCount; i++) {
        if (g_ObjectiveIds[i] == id) {
            break;
        }
    }
    n = --g_ObjectiveCount;
    g_ObjectiveDone[i] = g_ObjectiveDone[n];
    g_ObjectiveTexts[i] = g_ObjectiveTexts[n];
    g_ObjectiveIds[i] = g_ObjectiveIds[n];
}

/* Marca un objetivo como cumplido. */
void Objective_Complete(s32 id) {
    s32 i;

    for (i = 0; i < g_ObjectiveCount; i++) {
        if (g_ObjectiveIds[i] == id) {
            g_ObjectiveDone[i] = 1;
            return;
        }
    }
}

/* Avanza una animación de textura desde el guion. */
void ScriptTexAnim_Step(s32 id) {
    TexAnim_Step(id);
}

/* TexAnim_SetFrame desde el guion. */
void ScriptTexAnim_SetFrame(s32 id, s32 frame) {
    TexAnim_SetFrame(id, frame);
}

/* El objetivo está cumplido (1 también si no existe). */
s32 Objective_IsDone(s32 id) {
    s32 i;

    for (i = 0; i < g_ObjectiveCount; i++) {
        if (g_ObjectiveIds[i] == id) {
            return g_ObjectiveDone[i];
        }
    }
    return 1;
}

/* Consulta 0 del guion: si el objeto es el jugador. */
s32 Query_IsPlayer(Obj *obj) {
    return obj->flags & OBJ_PLAYER;
}

/* Consulta 1 del guion: si el objeto ha muerto (OBJ_DEAD). */
s32 Query_IsDead(Obj *obj) {
    s32 flags = obj->flags;

    flags &= OBJ_DEAD;
    flags = flags != 0;
    return flags;
}

#ifndef LEVEL2P
/* Copia al objeto su destino (goal, goalRot): la posición y el giro de la entidad `ent` y avisa por tipo (Obj_OnGoalSet);
   o, con `other`, la mitad de su posición y luego de su giro en goal (el giro pisa a la posición: error del original),
   sin aviso. */
void Obj_SetGoal(Obj *obj, Entity *ent, Obj *other) {
    if (other != NULL) {
        setVector(&obj->goal, (u32) (other->pos.x + 1) >> 1, (u32) (other->pos.y + 1) >> 1,
                  (u32) (other->pos.z + 1) >> 1);
        setVector(&obj->goal, (u32) (other->rot.x + 1) >> 1, (u32) (other->rot.y + 1) >> 1,
                  (u32) (other->rot.z + 1) >> 1);
    } else if (ent != NULL) {
        obj->goal = ent->def->pos;
        obj->goalRot = ent->def->rot;
        Obj_OnGoalSet(obj, ent);
    }
}
#endif
