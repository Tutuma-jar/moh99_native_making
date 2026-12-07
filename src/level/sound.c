/* Sonido: bancos, voces de la SPU y volumen según la distancia. */
#include "game.h"

s32 SpuGetAllKeysStatus(s32 *);
s32 SpuSetCommonCDMix(s32);
s32 SpuSetCommonCDVolume(s32, s32);
s32 SpuSetCommonMasterVolume(s32, s32);
s32 SsInit();
s32 Sound_PlayOnVoice(s16 bank, s32 snd, Obj *src, s32 vol, s32 volRand, s32 pitch, s32 pitchRand, u8 fadeN, u8 loop,
        s32 voice, s32 range, s32 unused);
void Sound_KillVoice(s32 voice, s32 *mask);
void Sound_CalcVolume(s32 idx, s16 *outL, s16 *outR, s32 range);
extern u16 k_VabPitch[];
extern SoundBanks g_SoundBanks;
extern u8 g_SoundTonePitch[];
extern u8 g_SoundVagSizes[];

extern s32 g_SoundTick;
#ifdef LEVEL2P
u16 SoundBank_TonePitch(s32 vag, s32 programs, void *base);
extern s32 g_SoundQueueHead;
extern s32 g_SoundQueueTail;
extern s32 g_SoundQueueVoice;
extern s32 g_SoundQueueWaiting;
extern u32 g_SoundQueueTime;
extern SoundQueueEntry g_SoundQueue[];
#endif

/* Arranca la SPU. Volumen general y mezcla del CD. */
void Sound_Init(void) {
    s32 i;

    SsInit();
    SpuSetCommonMasterVolume(0x3FFF, 0x3FFF);
    SpuSetCommonCDMix(1);
    SpuSetCommonCDVolume(0x7FFF, 0x7FFF);
    Sound_ResetBanks();
    for (i = 7; i >= 0; i--) {
        g_SoundBanks.loaded[i] = 0;
    }
    g_SpuAllocNext = 0x1010;
    g_KeyOnMask = 0;
    Music_AllocSpu();
}

/* Para las 23 voces. */
void Sound_StopAll(void) {
    s32 voice = 1;

    for (; voice < 0x18; voice += 1) {
        Sound_StopVoice(voice);
    }
    g_KeyOnMask = 0;
}

/* Para las voces 1 a 23, borra g_KeyOnMask, suelta los 8 bancos de sonidos y vuelve a empezar la reserva de la RAM de
   sonido en 0xB010 (g_SpuAllocNext), que devuelve. */
s32 Sound_FreeBanks(void) {
    s32 bank;
    s32 voice = 1;

    for (; voice < 0x18; voice += 1) {
        Sound_StopVoice(voice);
    }
    g_KeyOnMask = 0;
    for (bank = 0; bank < 8; bank += 1) {
        Sound_FreeBank(bank);
    }
    g_SpuAllocNext = 0xB010;
    return 0xB010;
}

/* Objeto de un handle (NULL con 0), sin mirar si ha caducado. */
static __inline__ Obj *inl_ObjOfPtr(s32 *h) {
    if (*h == 0) {
        return NULL;
    }
    return g_ObjectTable[*h & 0xFFFF];
}

/* Cada fotograma. Arranca las voces pendientes y actualiza el volumen de cada una según dónde está su objeto. */
void Sound_Update(void) {
    s16 l;
    s16 r;
    s32 i;
    s32 keyoff = 0;

    SpuGetAllKeysStatus((s32 *)g_VoiceState);
    i = 1;
    /* Las voces pedidas este fotograma suenan todas a la vez. */
    if (g_KeyOnMask != 0) {
        SpuSetKey(1, g_KeyOnMask);
        for (i = 0; g_KeyOnMask != 0; g_KeyOnMask = (u32)g_KeyOnMask >> 1) {
            if (g_KeyOnMask & 1) {
                g_VoiceState[i] = 1;
            }
            i++;
        }
        g_KeyOnMask = 0;
    }
    for (i = 1;; i++) {
        if (i < 24) {
            /* Voz sonando: se corta a los 351 fotogramas (salvo en bucle); sigue a su objeto; al acabar la muestra
               (estado 3) se apaga; si se está apagando, baja; si no, cada cuatro fotogramas, volumen según la distancia
               (los primeros, dividido mientras entra). */
            if (g_VoiceState[i] & 1) {
                if (++g_Voices[i].age >= 351 && g_Voices[i].loop == 0) {
                    Sound_StopVoice(i);
                    continue;
                }
                if (Handle_IsStale(&g_Voices[i].obj) == 0) {
                    if (!(inl_ObjOfPtr(&g_Voices[i].obj)->flags & OBJ_DELETED)) {
                        g_Voices[i].x = inl_ObjOfPtr(&g_Voices[i].obj)->pos.x >> 16;
                        g_Voices[i].y = inl_ObjOfPtr(&g_Voices[i].obj)->pos.y >> 16;
                        g_Voices[i].z = inl_ObjOfPtr(&g_Voices[i].obj)->pos.z >> 16;
                    } else {
                        Handle_Set(&g_Voices[i].obj, 0);
                    }
                }
                if (g_VoiceState[i] == 3 && g_Voices[i].fadeOut == 0) {
                    keyoff |= 1 << i;
                } else if (g_Voices[i].fadeOut != 0) {
                    s32 sh;

                    SpuGetVoiceVolume(i, &l, &r);
                    sh = (g_Voices[i].fadeOut / 7) + 3;
                    l -= l >> sh;
                    r -= r >> sh;
                    if (l < 0) {
                        l = 0;
                    }
                    if (r < 0) {
                        r = 0;
                    }
                    SpuSetVoiceVolume(i, l, r);
                    if (--g_Voices[i].fadeOut == 0) {
                        Sound_KillVoice(i, &keyoff);
                    }
                } else if (!(g_Voices[i].flags & VOICE_NOT_3D) && g_SoundTick == 3) {
                    Sound_CalcVolume(i, &l, &r, g_Voices[i].range);
                    if (g_Voices[i].fadeI < g_Voices[i].fadeN) {
                        s16 d;

                        g_Voices[i].fadeI++;
                        d = g_Voices[i].fadeN * g_Voices[i].fadeI;
                        if (d == 0) {
                            d = 1;
                        }
                        l /= d;
                        r /= d;
                    }
                    SpuSetVoiceVolume(i, l, r);
                }
            } else {
#ifdef LEVEL2P
                if (i == g_SoundQueueVoice) {
                    g_SoundQueueVoice = -1;
                }
#endif
                if (g_Voices[i].loop != 0) {
                    /* Voz en bucle que acaba de callar: vuelve a sonar la misma muestra; si no, la voz
                       se libera. */
                    g_Voices[i].loop = 0;
                    Sound_PlayOnVoice(g_Voices[i].bank, g_Voices[i].snd, inl_ObjOfPtr(&g_Voices[i].obj),
                                      g_Voices[i].baseVolume, g_Voices[i].volRand, g_Voices[i].pitch,
                                      g_Voices[i].pitchRand, 0, 1, i, 0, 0);
                } else {
                    Handle_Set(&g_Voices[i].obj, 0);
                    g_Voices[i].fadeOut = 0;
                    g_Voices[i].age = 0;
                }
            }
        } else {
            break;
        }
    }
    if (g_SoundTick++ >= 3) {
        g_SoundTick = 0;
    }
    if (keyoff != 0) {
        SpuSetKey(0, keyoff);
    }
}

/* Suelta un banco de sonidos. */
s32 Sound_FreeBank(s32 bank) {
    s32 ret = g_SoundBanks.loaded[bank];

    if (ret != 0) {
        g_SoundBanks.loaded[bank] = 0;
    }
    return ret;
}

/* Carga en la SPU el banco de sonidos k (un VAB) y calcula el tono de cada muestra (VAG); devuelve -1 si falla y, si no,
   id[k], que nadie pone salvo Sound_ResetBanks (-1): en los bancos 1–7 también -1 (SceneDef_LoadSoundBanks no lo mira). */
s32 Sound_LoadBank(void *vabv, s16 k) {
    VabHdr *vab = vabv;
    s32 off = vab->ps * 512 + 0xA20;
    s32 size = vab->fsize - off;

    /* Ya cargado, su id (el original mira la tabla antes de comprobar que k < 8). */
    if (g_SoundBanks.loaded[k] != 0) {
        return g_SoundBanks.id[k];
    }
    if ((u16) k >= 8) {
        return -1;
    }
    /* Un VAB ("pBAV"): las muestras a la SPU tras las ya cargadas (sin pasar de 512 KB), la tabla de tamaños y el
       tono de cada una de las 256 muestras (el del tono del VAB que la usa). */
    if (vab->form == 0x56414270) {
        s32 i;

        if (g_SpuAllocNext + size > 0x7FFFF) {
            Fatal_ShowCode(5, 0x10);
            return -1;
        }
        SpuSetTransferStartAddr(g_SpuAllocNext);
        SpuWrite(OFF_PTR(vab, off), size);
        SpuIsTransferCompleted(1);
        memcpy(g_SoundBanks.vagSizes[k] = (u16 *) (g_SoundVagSizes + k * 512), (u8 *) vab + off - 0x200, 0x200);
        g_SoundBanks.addr[k] = g_SpuAllocNext;
        for (i = 0; i < 256; i++) {
            ((s16 (*)[8]) g_SoundTonePitch)[i][k] = SoundBank_TonePitch(i, vab->ps, vab);
        }
        g_SoundBanks.loaded[k] = 1;
        g_SpuAllocNext += size;
    } else { return -1; }
    return g_SoundBanks.id[k];
}

/* Primera voz libre o -1. */
s32 Sound_FindFreeVoice(void) {
    s32 i;

    for (i = 1; i < 0x18; i++) {
        if (g_Voices[i].loop == 0) {
            u8 voiceState = g_VoiceState[i];

            if (voiceState == 0 || voiceState == 3) {
                return i;
            }
        }
    }
    return -1;
}

/* Programa una voz de la SPU con la muestra `snd` del banco `bank`: volumen, tono con variación al azar y dirección
   de la muestra. */
void Sound_StartVoice(s32 bank, s32 snd, s32 voice, s16 l, s32 r, s32 pitch, s32 var) {
    u8 *base;
    SoundBanks *e;
    s32 addr;

    base = (u8 *) &g_SoundBanks;
    e = (SoundBanks *) (base + bank * 4);
    addr = 0;
    /* Solo muestras de al menos 13 bloques; tono con variación al azar, dirección sumando los tamaños anteriores y
       arranque en el siguiente Sound_Update (g_KeyOnMask). */
    if (e->vagSizes[0][snd + 1] >= 13) {
        s32 p;
        s32 k;
        s32 i;

        SpuSetVoiceVolume(voice, l, r);
        p = (*(s16 *) (g_SoundTonePitch + bank * 2 + snd * 0x10) * pitch) >> 16;
        k = (p * var) >> 15;
        if (k != 0) {
            p += ((p * var) >> 16) - rand() % k;
        }
        SpuSetVoicePitch(voice, p & 0xFFFF);
        for (i = 0; i <= snd; i++) {
            addr += e->vagSizes[0][i] * 8;
        }
        SpuSetVoiceStartAddr(voice, g_SoundBanks.addr[bank] + addr);
        SpuSetVoiceADSRAttr(voice, 0, 0, 0, 3, 0xF, 1, 1, 3);
        g_KeyOnMask |= 1 << voice;
        g_VoiceState[voice] = 1;
    }
}

/* Toca una muestra de un banco desde un objeto en la primera voz libre. Devuelve la voz o -1. */
s32 Sound_Play(s16 bank, s32 snd, Obj *src, s32 vol, s32 volRand, s32 pitch, s32 pitchRand, u8 fadeN, u8 loop, s32 range,
        s32 flags) {
    if ((u16) bank >= 8) {
        return -1;
    }
    if (snd < 0) {
        return -1;
    }
    if (g_SoundBanks.loaded[bank] != 0) {
        s32 voice = Sound_FindFreeVoice();

        if (voice != -1) {
            s16 l;
            s16 r;

            /* Los datos de la voz: volumen en 8.16 (hasta 255), variación al azar, tono, bucle y alcance. */
            g_Voices[voice].bank = bank;
            g_Voices[voice].snd = snd;
            g_Voices[voice].volume = vol << 7;
            if (g_Voices[voice].volume > 0xFF0000) {
                g_Voices[voice].volume = 0xFF0000;
            }
            g_Voices[voice].baseVolume = vol;
            g_Voices[voice].volRand = volRand;
            g_Voices[voice].pitch = pitch;
            g_Voices[voice].pitchRand = pitchRand;
            g_Voices[voice].loop = loop;
            g_Voices[voice].age = 0;
            g_Voices[voice].range = range;
            if (volRand != 0) {
                g_Voices[voice].volume += g_Voices[voice].volume * volRand - rand() % (g_Voices[voice].volume * volRand * 2);
            }
            g_Voices[voice].fadeN = fadeN;
            g_Voices[voice].fadeOut = 0;
            g_Voices[voice].fadeI = 0;
            Handle_Set(&g_Voices[voice].obj, src);
            g_Voices[voice].flags = flags;
            /* Con un objeto que no suena en el centro, volumen por cada lado según dónde está (nunca 0, para que
               arranque); si no, plano con el volumen de efectos. */
            if (src != NULL && !(src->flags & OBJ_CENTER_SOUND)) {
                setVec3(&g_Voices[voice], src->pos.x >> 16, src->pos.y >> 16, src->pos.z >> 16);
                Sound_CalcVolume(voice, &l, &r, range);
                if ((l | r) == 0) {
                    l = r = 1;
                }
            } else {
                setVec3(&g_Voices[voice], 0, 0, 0);
                l = r = ((g_Voices[voice].volume >> 10) * g_LevelParams.sound) >> 8;
                g_Voices[voice].flags |= VOICE_NOT_3D;
            }
            Sound_StartVoice(bank, snd, voice, l, r, pitch, pitchRand);
        }
        return voice;
    }
    return -1;
}

#ifndef LEVEL2P
INCLUDE_RODATA("asm/level/nonmatchings/sound", s_PlaySfx0Fmt);

extern char s_PlaySfx0Fmt[];

/* Como Sound_Play, siempre en la voz 0 y con una traza. */
s32 PlaySfx0(s16 bank, s32 snd, Obj *src, s32 vol, s32 volRand, s32 pitch, s32 pitchRand, u8 fadeN, u8 loop, s32 range,
        s32 flags) {
    printf(s_PlaySfx0Fmt, bank, snd);
    if ((u16) bank < 8) {
        s16 l;
        s16 r;
        s32 voice;

        if (snd < 0) {
            return -1;
        }
        if (g_SoundBanks.loaded[bank] == 0) {
            return -1;
        }
        /* Lo mismo que Sound_Play, en la voz 0 aunque esté sonando. */
        voice = 0;
        g_Voices[voice].bank = bank;
        g_Voices[voice].snd = snd;
        g_Voices[voice].volume = vol << 7;
        if (g_Voices[voice].volume > 0xFF0000) {
            g_Voices[voice].volume = 0xFF0000;
        }
        g_Voices[voice].baseVolume = vol;
        g_Voices[voice].volRand = volRand;
        g_Voices[voice].pitch = pitch;
        g_Voices[voice].pitchRand = pitchRand;
        g_Voices[voice].loop = loop;
        g_Voices[voice].age = 0;
        g_Voices[voice].range = range;
        if (volRand != 0) {
            g_Voices[voice].volume += g_Voices[voice].volume * volRand - rand() % (g_Voices[voice].volume * volRand * 2);
        }
        g_Voices[voice].fadeN = fadeN;
        g_Voices[voice].fadeOut = 0;
        g_Voices[voice].fadeI = 0;
        Handle_Set(&g_Voices[voice].obj, src);
        g_Voices[voice].flags = flags;
        if (src != NULL && !(src->flags & OBJ_CENTER_SOUND)) {
            setVec3(&g_Voices[voice], src->pos.x >> 16, src->pos.y >> 16, src->pos.z >> 16);
            Sound_CalcVolume(voice, &l, &r, range);
            if ((l | r) == 0) {
                l = r = 1;
            }
        } else {
            setVec3(&g_Voices[voice], 0, 0, 0);
            l = r = ((g_Voices[voice].volume >> 10) * g_LevelParams.sound) >> 8;
            g_Voices[voice].flags |= VOICE_NOT_3D;
        }
        Sound_StartVoice(bank, snd, voice, l, r, pitch, pitchRand);
        return voice;
    }
    return -1;
}
#endif

/* Como Sound_Play en una voz concreta, sin tocar sus datos de banco, muestra ni tono (Sound_Update la usa para repetir
   las voces en bucle, con alcance 0). */
s32 Sound_PlayOnVoice(s16 bank, s32 snd, Obj *src, s32 vol, s32 volRand, s32 pitch, s32 pitchRand, u8 fadeN, u8 loop,
        s32 voice, s32 range, s32 unused) {
    if ((u16) bank < 8) {
        s16 l;
        s16 r;

        if (snd < 0) {
            return -1;
        }
        if (g_SoundBanks.loaded[bank] == 0) {
            return -1;
        }
        g_Voices[voice].volume = vol << 7;
        if (g_Voices[voice].volume > 0xFF0000) {
            g_Voices[voice].volume = 0xFF0000;
        }
        g_Voices[voice].loop = loop;
        g_Voices[voice].age = 0;
        g_Voices[voice].range = range;
        /* Con volRand, el volumen varía al azar hasta ± volRand veces sí mismo. Con fuente, volumen por posición
           (nunca 0 del todo); sin ella o centrada, el mismo en los dos canales. */
        if (volRand != 0) {
            g_Voices[voice].volume += g_Voices[voice].volume * volRand - rand() % (g_Voices[voice].volume * volRand * 2);
        }
        g_Voices[voice].fadeOut = 0;
        g_Voices[voice].fadeI = 0;
        if (src != NULL && !(src->flags & OBJ_CENTER_SOUND)) {
            setVec3(&g_Voices[voice], src->pos.x >> 16, src->pos.y >> 16, src->pos.z >> 16);
            Sound_CalcVolume(voice, &l, &r, range);
            if ((l | r) == 0) {
                l = r = 1;
            }
        } else {
            setVec3(&g_Voices[voice], 0, 0, 0);
            l = r = ((g_Voices[voice].volume >> 10) * g_LevelParams.sound) >> 8;
            g_Voices[voice].flags |= VOICE_NOT_3D;
        }
        Sound_StartVoice(bank, snd, voice, l, r, pitch, pitchRand);
        return voice;
    }
    return -1;
}

/* Apaga poco a poco, en los fotogramas que se le dan, las voces que suenan para un objeto. */
void Sound_FadeOutObj(Obj *obj, s32 frames) {
    s32 i = 1;

    WHILE(i < 0x18) {
        if (Handle_IsObject(&g_Voices[i].obj, &obj) != 0) {
            g_Voices[i].fadeN = 0;
            g_Voices[i].fadeOutLen = frames;
            g_Voices[i].fadeOut = frames;
        }
        i++;
    }
}

/* Al borrar un objeto sus voces se quedan con su última posición. */
void Sound_DetachObj(Obj *obj) {
    s32 i = 1;

    WHILE(i < 0x18) {
        if (Handle_IsObject(&g_Voices[i].obj, &obj) != 0) {
            setVec3(&g_Voices[i], obj->pos.x >> 16, obj->pos.y >> 16, obj->pos.z >> 16);
            Handle_Set(&g_Voices[i].obj, 0);
        }
        i++;
    }
}

/* Para una voz y la deja libre. */
void Sound_StopVoice(s32 voice) {
    if (voice > 0) {
        SpuSetVoiceVolume(voice, 0, 0);
        SpuSetVoicePitch(voice, 0);
        SpuSetKey(0, 1 << voice);
        g_VoiceState[voice] = 0;
        g_Voices[voice].fadeOut = 0;
        g_Voices[voice].loop = 0;
        Handle_Set(&g_Voices[voice].obj, 0);
        g_Voices[voice].age = 0;
    }
}

/* Apaga una voz (volumen 0 y key off en la máscara) y la deja libre. */
void Sound_KillVoice(s32 voice, s32 *mask) {
    if (voice != 0) {
        SpuSetVoiceVolume(voice, 0, 0);
        *mask |= 1 << voice;
        g_VoiceState[voice] = 0;
        g_Voices[voice].fadeOut = 0;
        g_Voices[voice].loop = 0;
        Handle_Set(&g_Voices[voice].obj, 0);
        g_Voices[voice].fadeOutLen = 0xFF;
    }
}

#ifdef LEVEL2P
/* Encola un sonido (hasta 8) que sonará tras el anterior con el retardo dado. */
s32 SoundQueue_Push(s32 delay, s32 bank, s32 snd, s32 obj, s32 volume, s32 volRand, s32 pitch, s32 pitchRand, s32 fadeN,
                    s32 loop, s32 range, s32 flags) {
    s32 nextTail;
    SoundQueueEntry *entry;
    SoundQueueEntry *entry2;
    s32 soundQueueTail;
    s32 *pitchPtr;
    /* Cola circular de 8; no comprueba si está llena. */
    entry = entry2 = &g_SoundQueue[g_SoundQueueTail];
    entry2->bank = bank;
    entry2->snd = snd;
    pitchPtr = &entry2->pitch;
    entry2->fadeN = fadeN;
    entry->loop = loop;
    Handle_Set(&entry2->hOwner, (Obj *) obj);
    soundQueueTail = g_SoundQueueTail;
    entry2->volume = volume;
    entry2->volRand = volRand;
    *pitchPtr = pitch;
    entry2->pitchRand = pitchRand;
    entry2->range = range;
    entry2->flags = flags;
    entry2->used = 1;
    entry2->delay = delay;
    nextTail = (soundQueueTail + 1) & 7;
    g_SoundQueueTail = nextTail;
    return nextTail;
}

/* Lanza el sonido siguiente de la cola cuando acaba el anterior y pasa su retardo. */
void SoundQueue_Update(void) {
    if (g_SoundQueueHead != g_SoundQueueTail && g_SoundQueueVoice < 0) {
        SoundQueueEntry *soundQueue;

        /* Cuando la voz anterior acaba, espera el retardo del siguiente y lo toca; uno con retardo negativo suena
           sin esperar a que acabe el anterior. */
        if (g_SoundQueueWaiting != 0) {
            if ((g_TickCount) >= g_SoundQueueTime) {
                s32 i;

                soundQueue = &g_SoundQueue[g_SoundQueueHead];
                g_SoundQueueVoice = Sound_Play(soundQueue->bank, soundQueue->snd,
                                               inl_ObjFromHandle(soundQueue->hOwner), soundQueue->volume,
                                               soundQueue->volRand, soundQueue->pitch, soundQueue->pitchRand,
                                               soundQueue->fadeN, soundQueue->loop, soundQueue->range,
                                               soundQueue->flags);
                soundQueue->used = 0;
                i = (g_SoundQueueHead + 1) & 7;
                soundQueue = &g_SoundQueue[i];
                g_SoundQueueWaiting = 0;
                g_SoundQueueHead = i;
                if (soundQueue->used != 0 && soundQueue->delay < 0) {
                    g_SoundQueueVoice = -1;
                    soundQueue->delay = -soundQueue->delay;
                }
            }
        } else {
            soundQueue = &g_SoundQueue[g_SoundQueueHead];
            g_SoundQueueWaiting = 1;
            g_SoundQueueTime = g_TickCount + soundQueue->delay;
        }
    }
}
#endif

/* Frecuencia de la SPU del tono del VAB que usa esa muestra, por su nota central (0x800 si no está). */
u16 SoundBank_TonePitch(s32 vag, s32 programs, void *base) {
    VabTone *tone;
    s32 i = 0;

    programs *= 16; /* desde aquí, los tonos (16 por programa) */
    tone = (base + 0x824);
    WHILE(i < programs) {
        if (vag == ((tone[i].vagHi << 8) | tone[i].vagLo) - 1) {
            s32 note = tone[i].center + 4;
            s32 pitch = 0x1000;

            vag = k_VabPitch[note]; /* `vag` pasa a ser la frecuencia de la nota */
            if (vag < pitch) {
                pitch = vag;
            }
            return pitch;
        }
        i++;
    }
    return 0x800;
}

/* Marca vacíos los bancos de sonidos 1 a 7 (el 0 no se toca). */
void Sound_ResetBanks(void) {
    s32 i;

    for (i = 1; i < 8; i++) {
        g_SoundBanks.loaded[i] = 0;
        g_SoundBanks.id[i] = -1;
    }
}

/* Para las voces y suelta los bancos al soltar el nivel. */
void Sound_Free(void) {
    Sound_FreeBanks();
    Sound_ResetBanks();
}

/* Posición de un sonido vista desde el jugador que escucha. */
void Sound_ToListener(Obj *obj, SVECTOR *vec, SVECTOR *vec2) {
    CameraCtl *cam = obj->ctl;
    VECTOR t = {0, 0, 0, 0};
    SVECTOR d;

    if (inl_ObjFromHandle(cam->hTarget) != NULL) {
        Obj *target = inl_ObjFromHandle(cam->hTarget);

        setVector(&d, vec->vx - (target->pos.x >> 16), vec->vy - (target->pos.y >> 16),
                  vec->vz - (target->pos.z >> 16));
    } else {
        setVector(&d, vec->vx - (obj->pos.x >> 16), vec->vy - (obj->pos.y >> 16), vec->vz - (obj->pos.z >> 16));
    }
    gte_SetRotMatrix(&cam->xform.m);
    gte_SetTransVector(&t);
    gte_ldv0(&d);
    gte_rtv0();
    gte_stsv(vec2);
}

/* Volumen según la distancia y la curva de atenuación (0 a 3), escalado por el volumen de efectos de las opciones. */
s32 Sound_DistVolume(s32 dist, s32 range) {
    s32 r;

    /* Entero hasta 256 de distancia y cae en línea recta hasta 0 a 256 + 6912 (curva 0), 7936, 8960 o 9984. */
    dist = inl_Max(dist, 0x100);
    switch (range) {
    case 1:
        r = ((dist - 0x100) << 0xC) / 7936;
        break;
    case 2:
        r = ((dist - 0x100) << 0xC) / 8960;
        break;
    case 3:
        r = ((dist - 0x100) << 0xC) / 9984;
        break;
    default:
        r = ((dist - 0x100) << 0xC) / 6912;
        break;
    }
    dist = 0x1000 - r; /* `dist` pasa a ser el volumen, antes de recortarlo a 0 */
    r = inl_Max(0, dist);
    return (r * g_LevelParams.sound) >> 7;
}

/* Volumen izquierdo y derecho de una voz según su posición respecto al que escucha (en LEVEL2P, cada canal según la
   distancia a uno de los dos jugadores, a mitad de volumen). */
#ifndef LEVEL2P
void Sound_CalcVolume(s32 idx, s16 *outL, s16 *outR, s32 range) {
    SVECTOR v;
    s32 a;
    s32 vol;
    s32 l;
    s32 r;
    s32 s;

    inl_PushMatrix();
    Sound_ToListener(g_pCameraObj, (SVECTOR *) &g_Voices[idx].x, &v);
    inl_PopMatrix();
    /* La posición en los ejes del oyente: el volumen baja con la distancia según el alcance; el lado, con la X
       dividida por la profundidad pasados 400. */
    vol = Sound_DistVolume(libc_abs(inl_Dist(&v)), range);
    if (v.vz > 400) {
        v.vx = v.vx / (libc_abs(v.vz) - 400);
    }
    /* Muy a un lado, solo por ese canal; si no, reparto lineal entre los dos. Sin estéreo, la media en los dos. Al
       final, por el volumen de la voz. */
    a = libc_abs(v.vx);
    if (a > 0x400) {
        if (v.vx > 0) {
            r = vol;
            l = 0;
        } else {
            r = 0;
            l = vol;
        }
    } else if (v.vx >= 0) {
        r = ((a * 2 + 0x800) * vol) / 4096;
        l = ((0x800 - a * 2) * vol) / 4096;
    } else {
        r = ((0x800 - a * 2) * vol) / 4096;
        l = ((a * 2 + 0x800) * vol) / 4096;
    }
    if (g_LevelParams.stereo == 0) {
        r = (l + r) >> 1;
        l = r;
    }
    s = g_Voices[idx].volume >> 16;
    r = (r * s) / 4096;
    l = (l * s) / 4096;
    *outL = l << 6;
    *outR = r << 6;
}
#else
#ifdef PORT
/* Con la pantalla propia de cada PC (en red), cada uno oye solo desde su jugador, con el reparto entre los dos lados
   de un jugador (la versión de LEVEL, arriba). Solo cambia el volumen de las voces, que no entra en la partida: el
   estado de las voces que lee el juego no depende de él, y los dos PCs siguen iguales. */
static void Port_CalcVolume1(s32 idx, SVECTOR *pv, s16 *outL, s16 *outR, s32 range) {
    SVECTOR v = *pv;
    s32 a;
    s32 vol;
    s32 l;
    s32 r;
    s32 s;

    vol = Sound_DistVolume(libc_abs(inl_Dist(&v)), range);
    if (v.vz > 400) {
        v.vx = v.vx / (libc_abs(v.vz) - 400);
    }
    a = libc_abs(v.vx);
    if (a > 0x400) {
        if (v.vx > 0) {
            r = vol;
            l = 0;
        } else {
            r = 0;
            l = vol;
        }
    } else if (v.vx >= 0) {
        r = ((a * 2 + 0x800) * vol) / 4096;
        l = ((0x800 - a * 2) * vol) / 4096;
    } else {
        r = ((0x800 - a * 2) * vol) / 4096;
        l = ((a * 2 + 0x800) * vol) / 4096;
    }
    if (g_LevelParams.stereo == 0) {
        r = (l + r) >> 1;
        l = r;
    }
    s = g_Voices[idx].volume >> 16;
    r = (r * s) / 4096;
    l = (l * s) / 4096;
    *outL = l << 6;
    *outR = r << 6;
}
#endif

void Sound_CalcVolume(s32 idx, s16 *outL, s16 *outR, s32 range) {
    SVECTOR v;
    SVECTOR w;
    s32 l;
    s32 r;
    s32 s;

    inl_PushMatrix();
    Sound_ToListener(g_pCameraObj, (SVECTOR *) &g_Voices[idx].x, &v);
    Sound_ToListener(g_pCameraObj2, (SVECTOR *) &g_Voices[idx].x, &w);
    inl_PopMatrix();
#ifdef PORT
    /* Las dos cuentas de arriba se hacen siempre (la GTE queda igual en los dos PCs); se usa la del jugador local. */
    if (port_fullview_player() >= 0) {
        Port_CalcVolume1(idx, port_fullview_player() == 0 ? &v : &w, outL, outR, range);
        return;
    }
#endif
    /* Con dos jugadores, cada canal es de uno: el izquierdo suena según la distancia al jugador 1 (el blanco de su
       cámara) y el derecho al 2, a mitad de volumen. Sin estéreo, el mayor en los dos. */
    l = libc_abs(inl_Dist(&v));
    r = libc_abs(inl_Dist(&w));
    l = Sound_DistVolume(l, range) >> 1;
    r = Sound_DistVolume(r, range) >> 1;
    if (g_LevelParams.stereo == 0) {
        if (r < l) {
            r = l;
        } else {
            l = r;
        }
    }
    s = g_Voices[idx].volume >> 16;
    r = (r * s) / 4096;
    l = (l * s) / 4096;
    *outL = l << 6;
    *outR = r << 6;
}
#endif

ASM_PAD(1);
