/* Sonido de los menús. */
#include "game.h"

s32 SpuGetAllKeysStatus(u8 *);
void SpuGetVoiceAttr(SpuVoiceAttr *);
s32 SpuInit();
s32 SpuSetKey(s32, s32);
void SpuSetKeyOnWithAttr(SpuVoiceAttr *);
s32 SpuSetTransferStartAddr(s32);
s32 SpuWrite0(s32);
s32 SsEnd();
s32 SsInit();
s32 SsQuit();
s32 SsSetSerialAttr(s32, s32, s32);
s32 SsSetTickMode(s32);
s32 SsStart2();
s32 SsUtGetVBaddrInSB(s16);
s32 SsUtReverbOff();
s32 SsUtReverbOn();
s32 SsUtSetReverbDepth(s32, s32);
s32 SsUtSetReverbType(s32);
s32 SsVabClose(s16);
s16 SsVabOpenHead(VabHdr *, s16);
s16 SsVabTransBody(u8 *, s16);
s32 SsVabTransCompleted(s32);
SfxBank *Sfx_OpenBank(VabHdr *vab);
u16 Vab_TonePitch(s32 vag, s32 ps, u8 *hdr);
void Snd_ClearSlots(void);
s32 Snd_SetCdVolume(s32 vol);
s16 Vab_Load(VabHdr *vab, s16 slot);
extern u16 g_ToneRateTbl[];
extern VabSlots g_VabSlots;
extern u16 g_VabPitch[][16];

/* Envoltorio de Sfx_OpenBank. */
SfxBank *Sfx_LoadBank(VabHdr *vab) {
    return Sfx_OpenBank(vab);
}

/* Crea el objeto de un banco de sonidos, le busca una de las 16 ranuras y abre su VAB. Nadie marca la ranura ocupada
 * (`g_BankSlotFree` solo se pone a 1, en Sfx_CloseBank y en Shell_Init): todo banco toma la 0, que no importa
 * porque la shell abre uno solo. */
SfxBank *Sfx_OpenBank(VabHdr *vab) {
    s32 i;
    u8 found;
    u16 n = vab->vs;
    SfxBank *bank = Mem_AllocZero(vab->vs * 4 + 0x14);

    if (bank == NULL) {
        g_SndError = -4;
        return 0;
    }
    found = 0;
    bank->count = n;
    bank->voices = (s32 *) (bank + 1);
    for (i = 0; i < 16; i++) {
        if (g_BankSlotFree[i] != 0) {
            bank->slot = i;
            found = 1;
            break;
        }
    }
    if (!found) {
        g_SndError = -5;
    } else {
        bank->volL = 0x6E;
        bank->volR = 0x6E;
        bank->pitchScale = 0x10000;
        bank->pitchRandom = 0;
        if (((s32 (*)(s32, s16)) Vab_Load)((s32) vab, bank->slot) >= 0) {
            return bank;
        }
        g_SndError = -6;
    }
    Mem_Free(bank);
    return 0;
}

/* Cierra el VAB de un banco y libera su objeto. */
s32 Sfx_CloseBank(s16 *bank) {
    if (bank == NULL) {
        return -2;
    }
    *(*bank + g_BankSlotFree) = 1;
    SsVabClose(*bank);
    Mem_Free(bank);
    return 0;
    return -2;
}

/* Libera las cabeceras de VAB de las 16 ranuras. */
void Snd_FreeBuffers(void) {
    s32 i = 0;

    for (; i < 0x10; i += 1) {
        VabHdr *hdr = (VabHdr *) g_VabSlots.hdr[i];

        if (hdr != NULL) {
            Mem_Free(hdr);
        }
    }
}

/* Apaga la reverberación, limpia la RAM de sonido y cierra libsnd. */
void Snd_Shutdown(void) {
    SsUtReverbOff();
    SsUtSetReverbType(0);
    SsUtSetReverbDepth(0, 0);
    SpuSetTransferStartAddr(0x66FFF);
    SpuWrite0(0x19000);
    VSync(0xA);
    SsEnd();
    SsQuit();
}

/* Fija la mezcla de los canales del CD (en mono los dos a los dos, si no cada uno al suyo). */
void Snd_SetCdMix(s32 vol, s32 mono) {
    s8 c[4];

    mono &= 0xFF;
    if (mono != 0) {
        c[3] = vol;
        c[2] = vol;
        c[1] = vol;
    } else {
        c[3] = 0;
        c[1] = 0;
        c[2] = vol;
    }
    c[0] = vol;
    DsMix(c, mono);
}

/* Arranca libsnd y deja volumen, reverberación y ranuras de VAB en su estado inicial. */
void Snd_Init(void) {
    s32 i;

    memset(&g_VabSlots, 0, sizeof(VabSlots));
    VSync(g_ShowLegal != 0 ? 0x10 : 1);
    /* La SPU y libsnd; se borra la memoria de sonido desde 0x66FFF, y queda la reverberación de tipo 3 con
       profundidad 40. */
    SpuInit();
    SpuSetTransferStartAddr(0x66FFF);
    SpuWrite0(0x19000);
    SsInit();
    SsSetTickMode(1);
    SsSetMVol(0x7F, 0x7F);
    SsStart2();
    SsUtReverbOff();
    SsUtSetReverbType(0);
    SsUtSetReverbDepth(0, 0);
    SsSetSerialAttr(0, 0, 1);
    SsSetSerialVol(0, 0x7F, 0x7F);
    SsUtSetReverbType(3);
    SsUtReverbOn();
    SsUtSetReverbDepth(0x28, 0x28);
    Snd_SetCdVolume(0x40);
    Snd_ClearSlots();
    if (g_Snd.stereoInit == 0) {
        SsSetMono();
    } else {
        SsSetStereo();
    }
    for (i = 15; i >= 0; i--) {
        g_VabSlots.loaded[i] = 0;
    }
}

/* Copia la cabecera de un VAB a su ranura, lo abre y transfiere las ondas a la SPU. */
s32 Vab_Open(VabHdr *vab2, s16 slot) {
    s32 vab = -1;
    s32 size = (vab2->ps << 9) + 0xA20;

    /* La cabecera (VH: 0xA20 más 512 por programa) se copia a la ranura; si es un VAB («pBAV»), se abre, se pasan
       las ondas a la SPU y se calcula el tono de cada una. Si la ranura estaba ocupada o no es un VAB, se libera el
       original. */
    if (g_VabSlots.loaded[slot] == 0) {
        VabHdr *hdr;

        memcpy(g_VabSlots.hdr[slot], vab2, size);
        hdr = (VabHdr *) g_VabSlots.hdr[slot];
        if (hdr->form == 0x56414270) {
            s32 i;

            vab = g_VabSlots.vab[slot] = SsVabOpenHead(hdr, vab);
            if (vab < 0) {
                return vab;
            }
            if (SsVabTransBody((u8 *) vab2 + size, vab) != g_VabSlots.vab[slot]) {
                return -1;
            }
            SsVabTransCompleted(1);
            g_VabSlots.vagSizes[slot] = (u16 *) (g_VabSlots.hdr[slot] + size - 0x200);
            g_VabSlots.vbaddr[slot] = SsUtGetVBaddrInSB(g_VabSlots.vab[slot]);
            for (i = 0; i < 256; i++) {
                g_VabPitch[i][slot] = Vab_TonePitch(i, hdr->ps, g_VabSlots.hdr[slot]);
            }
            g_VabSlots.loaded[slot] = 1;
            return vab;
        }
    }
    Mem_Free(vab2);
    return vab;
}

/* Busca una voz libre (estado distinto de 1, SPU_ON) entre la 12 y la 23 y la apaga; -1 si no hay. */
s32 Sfx_AllocVoice() {
    s32 i;

    SpuGetAllKeysStatus(g_VoiceStatus);
    for (i = 12; i < 24; i++) {
        if (g_VoiceStatus[i] != 1) {
            SpuSetKey(0, 1 << i);
            return i;
        }
    }
    return -1;
}

/* Enciende una voz con el sonido pedido de un banco, con el volumen según el nivel de efectos (`g_Snd.sfxMode`) y el
 * tono con su variación al azar. */
void Sfx_KeyOn(s32 slot, s32 idx, s32 voice, s32 volL, s32 volR, s32 pitchScale, s32 pitchRandom) {
    SpuVoiceAttr at;
    s32 i;
    s32 off = 0;

    at.mask = SPU_VOICE_VOLL | SPU_VOICE_VOLR | SPU_VOICE_PITCH | SPU_VOICE_WDSA | SPU_VOICE_ADSR_AMODE |
              SPU_VOICE_ADSR_SMODE | SPU_VOICE_ADSR_RMODE | SPU_VOICE_ADSR_AR | SPU_VOICE_ADSR_DR | SPU_VOICE_ADSR_SR |
              SPU_VOICE_ADSR_RR | SPU_VOICE_ADSR_SL;
    at.voice = 1 << voice;
    at.vl = volL << 7;
    at.vr = volR << 7;
    /* El volumen de cada lado según el nivel de efectos (nada, mitad, tal cual o doble), con tope. */
    switch (g_Snd.sfxMode) {
    case VOL_OFF:
        at.vl = 0;
        at.vr = 0;
        break;
    case VOL_LOW:
        at.vl = (s16) (volL << 7) >> 1;
        at.vr = (s16) (volR << 7) >> 1;
        break;
    case VOL_MID:
        break;
    case VOL_HIGH:
        at.vl = volL << 8;
        at.vr = volR << 8;
        break;
    }
    if (at.vl >= 0x3F80) {
        at.vl = 0x3F7F;
    }
    if (at.vr >= 0x3F80) {
        at.vr = 0x3F7F;
    }
    /* El tono de la muestra por la escala (16.16), con una variación al azar de hasta ± tono · pitchRandom / 65536. */
    at.pitch = ((s16) g_VabPitch[idx][slot] * pitchScale) >> 16;
    if ((at.pitch * pitchRandom) >> 15) {
        at.pitch += ((at.pitch * pitchRandom) >> 16) - rand() % ((at.pitch * pitchRandom) >> 15);
    }
    /* La dirección de la muestra en la SPU, sumando los tamaños de las anteriores del banco (la tabla empieza en 1),
       y una envolvente fija. */
    for (i = 0; i <= idx; i++) {
        off += g_VabSlots.vagSizes[slot][i] << 3;
    }
    at.addr = g_VabSlots.vbaddr[slot] + off;
    at.a_mode = SPU_VOICE_EXPIncN;
    at.s_mode = SPU_VOICE_LINEARIncN;
    at.r_mode = SPU_VOICE_LINEARDecN;
    at.ar = 0;
    at.dr = 0xF;
    at.sr = 0x7F;
    at.rr = 0;
    at.sl = 0xF;
    SpuSetKeyOnWithAttr(&at);
    SpuGetVoiceAttr(&at);
    g_VoiceStatus[voice] = 1;
}

/* Frecuencia de la SPU del tono del VAB que usa esa muestra, por su nota central (0x800 si no está). Como
 * SoundBank_TonePitch en los niveles. */
u16 Vab_TonePitch(s32 vag, s32 ps, u8 *hdr) {
    ps *= 16;
    if (ps > 0) {
        s32 i = 0;
        VabTone *tone = (VabTone *) (hdr + 0x824);

        do {
            if (vag == ((tone[i].vagHi << 8) | tone[i].vagLo) - 1) {
                const u32 max = 0x1000;

                return g_ToneRateTbl[tone[i].center + 4] < max ? g_ToneRateTbl[tone[i].center + 4] : (u16) max;
            }
            i++;
        } while (i < ps);
    }
    return 0x800;
}

/* Vacía las 16 ranuras de VAB. */
void Snd_ClearSlots(void) {
    s32 i;

    for (i = 0; i < 0x10; i++) {
        g_VabSlots.loaded[i] = 0;
        g_VabSlots.vab[i] = -1;
    }
}

/* Fija el volumen del CD según el nivel de música `g_Snd.cdMode`: nada, 16 menos, tal cual o 16 más. Pone las cuatro
 * atenuaciones de DsMix (izquierda y derecha a cada lado, también los cruces) al mismo valor: el CD queda en mono,
 * a diferencia de Snd_SetCdMix en estéreo. */
s32 Snd_SetCdVolume(s32 vol) {
    s8 b[4];

    switch (g_Snd.cdMode) {
    case VOL_OFF:
        vol = 0;
    case VOL_MID:
        break;
    case VOL_LOW:
        vol -= 0x10;
        break;
    case VOL_HIGH:
        vol += 0x10;
        break;
    }
    memset(b, 0, sizeof(b));
    b[0] = vol;
    b[1] = vol;
    b[2] = vol;
    b[3] = vol;
    return DsMix(b);
}

/* Reserva la cabecera de la ranura y abre el VAB. Fallo del original: reserva 0xA20 bytes y Vab_Open copia
 * 0xA20 + 512 por programa, así que la copia se sale del bloque en cuanto el VAB tiene algún programa. */
s16 Vab_Load(VabHdr *vab, s16 slot) {
    if (vab != 0) {
#ifdef PORT
        /* En el PC el desbordamiento pisaría el montón: se reserva lo que Vab_Open copia. */
        g_VabSlots.hdr[slot] = malloc((vab->ps << 9) + 0xA20);
#else
        g_VabSlots.hdr[slot] = malloc(0xA20);
#endif
        return Vab_Open(vab, slot);
    }
    return -2;
}
