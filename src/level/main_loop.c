/* Bucle del nivel: inicio, pausa, vidas, salida y pantalla final. */
#include "game.h"

void MoveImage();
s32 ResetCallback();
s32 SpuGetVoicePitch(s32, u16 *);
s32 StartRCnt(s32);
s32 _96_remove();
void PauseSprites_Reset(void);
extern s32 g_LevelExitReason;
extern u8 g_ScreenColorR;
extern u8 g_ScreenColorG;
extern u8 g_ScreenColorB;
extern s32 g_DebugCounterEvent;
extern s32 g_pPausePanel;
extern s32 g_ScreenW;
extern s32 g_ScreenH;
extern s32 g_PauseConfirm;
extern s32 g_PauseKeyHeld;
extern s32 g_PauseNoSel;
extern s32 g_PausePad;
extern s32 g_PauseResumeSel;
extern s32 g_PauseConfirmShown;
extern s32 g_PauseKeySound;
extern s32 g_PausePadMsg;
extern s32 g_PauseStrafePrev;
extern s32 g_PauseYawPrev;
extern s32 g_PauseTextsSaved;
extern PauseSprite g_PauseSprites[];
extern s32 g_PauseVoicesMuted;
extern s32 g_PauseStreams;
extern s32 g_PauseStartArmed;
extern s32 g_PauseStartDelay;
extern SpuVol g_PauseVoiceVol[];
extern u16 g_PauseVoicePitch[];
extern TextEntry g_PauseSavedTexts[];
extern s32 g_PauseSavedCount;
extern u8 g_PauseKillsText[];

/* ResetGraph con 3 y SetGraphDebug con 0. */
void Level_ResetGraph(void) {
    ResetGraph(3);
    SetGraphDebug(0);
}

/* Vacía. Level_InitSystems la llama tras PadInit, antes de Level_ResetGraph. */
void LevelInit_Stub(void) {
}

/* Arranque del overlay: liberación diferida, reservas de enemigos, mando, gráficos, CD, sonido, textos, anillo de
   salud e indicadores de impacto (HealthRing_Init) y la configuración de control impresa (PrintControlConfig). */
void Level_InitSystems(void) {
    FreeLater_Reset();
    EnemyPools_Reset();
    PadInit();
    LevelInit_Stub();
    Level_ResetGraph();
    CdStream_Init();
    Sound_Init();
    Text_Clear();
    HealthRing_Init(0);
    PrintControlConfig();
}

extern char s_StoppingRootCounter[];
extern char s_DisablingDebugCounterEvent[];
extern char s_ResettingGpu[];
extern char s_StoppingCallbacks[];
extern char s_StoppingCdCallbacks[];
extern char s_DoneShuttingDown[];

/* Al salir del nivel: para el contador raíz 2, desactiva el evento del contador de depuración (g_DebugCounterEvent,
   que nada abre: 0), reinicia la GPU, quita los callbacks (también los del CD), cierra el CD, los mandos y el sonido
   (SsQuit) y espera dos VSync. */
void ShutdownSystem(void) {
    printf(s_StoppingRootCounter);
    StopRCnt(RCntCNT2);
    printf(s_DisablingDebugCounterEvent);
    DisableEvent(g_DebugCounterEvent);
    printf(s_ResettingGpu);
    ResetGraph(3);
    printf(s_StoppingCallbacks);
    StopCallback();
    printf(s_StoppingCdCallbacks);
    DsDataCallback(0);
    DsReadCallback(0);
    DsReadyCallback(0);
    DsSyncCallback(0);
    DsClose();
    PadStop();
    SsQuit();
    VSync(0);
    VSync(0);
    printf(s_DoneShuttingDown);
}

/* Un fotograma del nivel: flujos del CD, mandos, objetos, dibujo y pausa. */
void MainLoop(void) {
    s32 drawn;

    g_FrameCount += 1;
    /* Flujos del CD: acaba la carga de un compartimento cuando su lectura termina y, si la SPU pidió música, sube el
       medio búfer siguiente. En el segundo (half 0 tras Music_OnIrq) el último bloque ADPCM se marca fin y bucle (3)
       para que la voz vuelva al primero: el de 0x4FF0 o, si a la pista le queda menos de 0x5000, el último que
       queda. */
    if (g_PauseStreams == 0) {
        if ((g_CdStreams[0].active == 0) && (g_LoadingCompartment != -1)) {
            FinishCompartmentLoad(g_LoadingCompartment);
        }
        if (g_MusicIrq != 0) {
            if (g_MusicStream.half == 0) {
                if (g_MusicLeft < 0x5000) {
                    g_MusicStream.cur[g_MusicLeft - 0xF] = 3;
                } else {
                    g_MusicStream.cur[0x4FF1] = 3;
                }
            }
            SpuWrite(g_MusicStream.cur, 0x5000);
            g_MusicIrq = 0;
        }
    }
    FreeLater_Update();
    EnemyPools_Update();
    PadUpdate();
    /* En pausa no se mueve nada: solo se leen los mandos, una vez por cada fotograma de retraso (hasta 3). */
    if (g_Paused != 0) {
        s32 steps;
        s32 behind = g_FramesBehind;

        g_VSyncTicks = 0;
        drawn = 0;
        {
            s32 k3 = 3;

            if (behind > k3) {
                behind = k3;
            }
        }
        steps = behind;
        g_FramesBehind = steps;
        g_FrameSteps = steps;
        do {
            if (steps > 0) {
                PadUpdate();
            }
            steps -= 1;
        } while (steps >= 0);
    } else {
        drawn = 1;
    }
    /* Si no, un paso de objetos y choques y uno más por cada fotograma de retraso (hasta 3, para no ir lento a
       30 Hz); cada 20 VSyncs, MSG_TICK (el reloj de los guiones). */
    if (drawn != 0) {
        s32 left;
        s32 behind2 = g_FramesBehind;

        {
            s32 k3 = 3;

            if (behind2 > k3) {
                behind2 = k3;
            }
        }
        g_FramesBehind = behind2;
        g_FrameSteps = behind2;
        do {
            g_TickCount += 1;
            Obj_UpdateAll(g_pObjectList);
            Obj_CollideAll(g_pObjectList);
            Text_Update();
            if (g_FramesBehind > 0) {
                PadUpdate();
            }
            if (g_VSyncTicks >= 0xA) {
                g_VSyncTicks -= 0x14;
                Msg_Send(MSG_TICK, NULL, 0, 0);
            }
            left = g_FramesBehind - 1;
            g_FramesBehind = left;
        } while (left >= 0);
        g_FramesBehind = 0;
    }
    /* Dibujo y sonido, una vez por fotograma. */
    DrawFrame();
    Sound_Update();
    FrameEnd_Stub();
}

/* Pone a cero las estadísticas del nivel y las bajas por arma. */
void ResetLevelStats(void) {
    WeaponDef *weapons = g_Weapons;
    s32 i = 12;
    WeaponDef *s = &weapons[12];

    g_LevelShots = 0;
    g_LevelHits = 0;
    g_LevelHitsTaken = 0;
    g_LevelMelee = 0;
    g_LevelKills = 0;
    g_LevelReloads = 0;
    g_LevelHitsHead = 0;
    g_LevelHitsTorso = 0;
    g_LevelHitsArms = 0;
    g_LevelHitsLegs = 0;
    g_LevelHitsPart3 = 0;
    g_LevelHitsPart4 = 0;
    g_LevelHitsPart5 = 0;
    g_LevelHitsPart6 = 0;
    g_LevelHitsPart1 = 0;
    g_LevelHitsPart2 = 0;
    g_LevelHitsPart7 = 0;
    g_LevelHitsPart8 = 0;
    g_LevelHitsPart9 = 0;
    g_LevelHitsPart10 = 0;
    g_LevelHitsPart11 = 0;
    g_LevelHitsPart12 = 0;
    g_LevelHitsPart13 = 0;
    g_LevelHitsPart14 = 0;
    g_LevelHitsPart15 = 0;
    g_LevelHitsPart16 = 0;
    g_LevelPropsBroken = 0;
    for (; i >= 0; i--) {
        s->kills = 0;
        s--;
    }
}

/* Deja al jugador como al empezar: salud, munición de g_Weapons, primera arma y manejadores. */
void Player_Restart(Obj *obj, PlayerCtl *ctl, s32 unused) {
    s32 i;
    s16 first = -1;
    s16 alt = -1;

    ResetLevelStats();
    obj->state = 0;
    obj->request = 0;
    obj->scriptFlags = 0;
    obj->onGround = 0;
    obj->health = obj->maxHealth;
    Player_Reset(obj, 1);
    /* Munición de cada ranura (llena con el truco); las armas sin cargador empiezan sin nada. Se anotan la primera
       disponible (munición distinta de -1) y el arma de último recurso. */
    for (i = 0; i < g_SlotCount; i++) {
        if (g_Weapons[g_SlotWeapons[i]].flags & WEAPON_NO_CLIP) {
            g_Weapons[g_SlotWeapons[i]].ammo = 0;
            g_Weapons[g_SlotWeapons[i]].ammoMax = 0;
        }
        if (g_GameOpts.cheatsOn & CHEAT_AMMO) {
            ctl->ammo[i] = ctl->ammoMax[i] = g_Weapons[g_SlotWeapons[i]].ammoMax;
        } else {
            ctl->ammoMax[i] = g_Weapons[g_SlotWeapons[i]].ammoMax;
            ctl->ammo[i] = g_Weapons[g_SlotWeapons[i]].ammo;
        }
        ctl->clip[i] = 0;
        if (ctl->ammo[i] != -1) {
            if (first == -1) {
                first = i;
            }
            if (alt == -1 && (g_Weapons[g_SlotWeapons[i]].flags & WEAPON_LAST_RESORT)) {
                alt = i;
            }
        }
    }
    /* Sin arma de último recurso disponible, se le da la primera de último recurso de la lista con 0 balas; sin ninguna
       disponible, la ranura 0 con 0 balas. */
    if (alt == -1) {
        s32 j;

        for (j = 0; j < g_SlotCount; j++) {
            if (g_Weapons[g_SlotWeapons[j]].flags & WEAPON_LAST_RESORT) {
                ctl->ammo[j] = 0;
                break;
            }
        }
    }
    if (first == -1) {
        ctl->ammo[0] = 0;
        ctl->slot = 0;
    } else {
        ctl->slot = first;
    }
    /* Manejadores, animación y el arma elegida en la mano. */
    Player_SetHandlers(obj);
    obj->state |= ST_RESTARTED;
    Obj_CheckAnimTriggers(obj);
    Obj_UpdateAnim(obj);
    obj->side = 1;
    obj->sidePrev = 1;
    obj->vel.y = 0;
    Player_SelectWeapon(obj);
    Player_AddKills(obj, 0);
}

/* Vida nueva del jugador, Player_Restart, contadores a cero, salud y punto de salida. */
void Player_NewLife(Obj *obj, s32 unused) {
    PlayerCtl *ctl;
    GameOpts *opts;
    u16 restarts;

    ctl = obj->ctl;
    Player_Restart(obj, ctl, unused);
    g_HitBlinkLeft = 0;
    g_HitBlinkRight = 0;
    restarts = ctl->restarts;
    ctl->kills = 0;
    ctl->hitsTaken = 0;
    ctl->hits = 0;
    ctl->meleeCount = 0;
    g_HitBlinkFront = 0;
    ctl->restarts = restarts + 1;
    g_HitBlinkBack = 0;
    /* Con código de medallas (contraseña), la salud guardada para el nivel; si no, 128. */
    opts = &g_GameOpts;
    if (opts->medalCode != 0) {
        obj->health = opts->mis[opts->mission].lv[opts->level].health;
    } else {
        obj->health = 0x800000;
    }
    Player_PlaceAtStart(obj);
    Obj_UpdateMatrix(obj);
}

/* Vacía las marcas de impacto (DECAL_COUNT). */
void Decals_Reset(void) {
    s32 i;

    g_DecalIdx = -1;
    for (i = DECAL_COUNT - 1; i >= 0; i--) {
        DECALS[i].flags = 0;
    }
}

INCLUDE_RODATA("asm/level/nonmatchings/main_loop", s_StoppingRootCounter);
INCLUDE_RODATA("asm/level/nonmatchings/main_loop", s_DisablingDebugCounterEvent);
INCLUDE_RODATA("asm/level/nonmatchings/main_loop", s_ResettingGpu);
INCLUDE_RODATA("asm/level/nonmatchings/main_loop", s_StoppingCallbacks);
INCLUDE_RODATA("asm/level/nonmatchings/main_loop", s_StoppingCdCallbacks);
INCLUDE_RODATA("asm/level/nonmatchings/main_loop", s_DoneShuttingDown);

extern char s_InitNewLife[];
extern char s_TurningOffAllSounds[];
extern char s_AmbienceVbPath2[];
extern char s_MusicVbPath2[];
extern char s_MusicTwice2[];

INCLUDE_RODATA("asm/level/nonmatchings/main_loop", s_InitNewLife);
INCLUDE_RODATA("asm/level/nonmatchings/main_loop", s_TurningOffAllSounds);
INCLUDE_RODATA("asm/level/nonmatchings/main_loop", s_AmbienceVbPath2);
INCLUDE_RODATA("asm/level/nonmatchings/main_loop", s_MusicVbPath2);
INCLUDE_RODATA("asm/level/nonmatchings/main_loop", s_MusicTwice2);

/* Vida nueva: borra los objetos, reinicia jugador, cámara, mensajes, guiones y efectos, y arranca la música si un
   guion la pidió durante el arranque (g_MusicWanted). */
void InitNewLife(void) {
    char buf[0x20];
    s32 i;
    Obj *obj;
    Obj *next;

    printf(s_InitNewLife);
    /* Silencio, sin música y la distancia de subdivisión del TSP (g_TspNearZ) a la normal. */
    printf(s_TurningOffAllSounds);
    for (i = 1; i < 0x18; i++) {
        Sound_StopVoice(i);
    }
    g_KeyOnMask = 0;
    g_TspNearZ = 0xFA;
    g_PauseStreams = 0;
    g_PauseVoicesMuted = 0;
    g_MusicOn = 0;
    g_InitingLife = 1;
    g_MusicWanted = 0;
    g_MusicActivated = 0;
    g_ObjectiveCount = 0;
    DrawSync(0);
    /* Fuera todos los objetos menos el jugador, la cámara, la escena y los del tipo 8. */
    for (obj = g_pObjectList; obj != NULL; obj = next) {
        u32 type = obj->type;

        next = obj->next;
        if (type == 0 || (type >= 4 && type != 8)) {
            Obj_Delete(obj);
        }
    }
    /* Todo vuelve al estado del principio del nivel: mensajes, enemigos, jugador, cámara, guiones, texturas animadas
       y efectos. En la misión 9, nivel 4, el sonido 0x51 de entrada. */
    Music_Stop();
    DsReadCallback(CdStream_OnRead);
    MsgSys_Shutdown();
    FreeLater_Flush();
    EnemyPools_Reset();
    Player_NewLife((g_pPlayerObj), 0);
    Camera_Init(g_pCameraObj);
    SpawnQueue_Reset();
    CompStream_Reset();
    MsgSys_Init();
    TexAnim_ResetAll();
    Msg_Initialize((g_pPlayerObj), 0);
    Scene_ClearSpawned();
    Scene_InitEntityScripts();
    g_LevelFlags &= ~LVL_RESPAWN;
    NewLife_Stub();
    if (g_LevelParams.mission == 9 && g_LevelParams.level == 4) {
        PlaySfx0(0, SND0_M9L4_START, g_pPlayerObj, 0x10000, 0, 0x10000, 0, 0, 0, 0, 0);
    }
    Alarm_Reset();
    InitMoon();
    Sky_InitGradient();
    Decals_Reset();
    Compartments_LoadInitial();
    /* Si los guiones pidieron música, se arranca la pista del nivel (la de solo ambiente con esa opción); dos
       veces solo avisa. */
    if (g_MusicWanted != 0) {
        g_MusicOn = 1;
        if (g_MusicActivated == 0) {
            g_MusicActivated = 1;
            SpuSetIRQCallback(Music_OnIrq);
            if (g_GameOpts.ambienceOnly != 0) {
                sprintf(buf, s_AmbienceVbPath2, g_LevelParams.mission, g_LevelParams.level, g_LevelParams.mission,
                        g_LevelParams.level);
            } else {
                sprintf(buf, s_MusicVbPath2, g_LevelParams.mission, g_LevelParams.level, g_LevelParams.mission,
                        g_LevelParams.level);
            }
            Music_Start(buf);
        } else {
            printf(s_MusicTwice2);
        }
    }
    g_InitingLife = 0;
    ScreenFade_Create(FADE_ON, 0, 0xF, 0, 0xFF, 0xFF, 0xFF, 0, 0, 0, 0);
}

extern char s_PrimaryObjectivesUnset[];

/* Pasa a las estadísticas del nivel (g_LevelResult) la munición (la de cada ranura, reserva más cargador, a su arma de
   g_Weapons) y las bajas de las 13 armas, los objetivos cumplidos y totales y la salud del jugador; con todos los
   objetivos cumplidos pone g_bPrimaryObjectivesComplete a 1, que se copia en `complete`. */
void UpdateLevelStats(void) {
    s32 i;
    PlayerCtl *ctl = g_pPlayerObj->ctl;

    for (i = 0; i < g_SlotCount; i++) {
        g_Weapons[g_SlotWeapons[i]].ammo = ctl->ammo[i] + ctl->clip[i];
    }
    for (i = 0; i < 13; i++) {
        g_LevelResult.weapons[i].ammo = g_Weapons[i].ammo;
        g_LevelResult.weapons[i].kills = g_Weapons[i].kills;
    }
    g_LevelResult.numDone = 0;
    for (i = 0; i < g_ObjectiveCount; i++) {
        if (g_ObjectiveDone[i] != 0) {
            g_LevelResult.numDone++;
        }
    }
    g_LevelResult.numObjectives = g_ObjectiveCount;
    if (g_LevelResult.numDone == g_ObjectiveCount && g_bPrimaryObjectivesComplete == 0) {
        printf(s_PrimaryObjectivesUnset);
        g_bPrimaryObjectivesComplete = 1;
    }
    g_LevelResult.complete = g_bPrimaryObjectivesComplete;
    g_LevelResult.health = g_pPlayerObj->health;
}

/* Sale del nivel: guarda el modo en LevelParams.mode y el motivo para la shell (g_LevelExitReason; al acabar o ganar,
   también las estadísticas, UpdateLevelStats), para la música, libera y apaga. */
void Level_Exit(s8 mode) {
    g_LevelParams.mode = mode;
    switch ((u8)mode) {
    case EXIT_ENDED:
        g_LevelExitReason = REASON_ENDED;
        UpdateLevelStats();
        break;
    case EXIT_WON:
        g_LevelExitReason = REASON_WON;
        UpdateLevelStats();
        break;
    case EXIT_MENU:
        g_LevelExitReason = REASON_MENU;
        break;
    case EXIT_RESTART:
        g_LevelExitReason = REASON_RESTART;
        break;
    }
    Music_Stop();
    FreeLevelData((u8)mode);
    ShutdownSystem();
}

/* Copia el color de fondo de la escena a un DRAWENV. */
#define SET_BACK(e, s) \
    { \
        DRAWENV *env_ = e; \
        env_->r0 = s->backR; \
        env_->g0 = s->backG; \
        env_->b0 = s->backB; \
    }

/* Pone el color de fondo de la escena (SceneDef.backR/G/B) en los cuatro DRAWENV, salvo que la escena lo desactive (noBackColor). */
void SetBackColor(void) {
    if (g_pScene->noBackColor == 0) {
        DRAWENV *env;

        env = g_DrawCtx.drawEnv[0];
        SET_BACK(env, g_pScene)
        SET_BACK(env + 2, g_pScene)
        SET_BACK(env + 1, g_pScene)
        SET_BACK(env + 3, g_pScene)
    }
}

INCLUDE_RODATA("asm/level/nonmatchings/main_loop", s_PrimaryObjectivesUnset);
INCLUDE_RODATA("asm/level/nonmatchings/main_loop", s_InitLevel);

extern char s_InitLevel[];

/* Contadores de fotograma a cero, carga la escena del nivel, prepara los entornos de dibujo (fondo borrado,
   tramado y color de fondo) y quita LVL_WON y LVL_LOADED. */
void InitLevel(void) {
    DrawCtx *ctx;

    printf(s_InitLevel);
    g_FrameCount = 0;
    g_TickCount = 0;
    LoadScene(g_LevelParams.mission, g_LevelParams.level);
    ctx = &g_DrawCtx;
    ctx->drawEnv[0][0].isbg = 1;
    ctx->drawEnv[1][0].isbg = 1;
    ctx->drawEnv[0][0].dtd = 1;
    ctx->drawEnv[1][0].dtd = 1;
    ctx->drawEnv[0][1].isbg = 1;
    ctx->drawEnv[1][1].isbg = 1;
    ctx->drawEnv[0][1].dtd = 1;
    ctx->drawEnv[1][1].dtd = 1;
    g_LevelFlags &= ~LVL_WON;
    SetBackColor();
    g_LevelFlags &= ~LVL_LOADED;
}

/* Vida nueva sin recargar el nivel (InitNewLife). */
s32 Level_Respawn(void) {
    InitNewLife();
    return 0;
}

/* 1 cuando el eje lateral (AXIS_STRAFE: izquierda/derecha según el esquema de control) pasa de reposo, o del otro
   lado, a un lado (menú de pausa). */
s32 Pause_StrafeEdge(s32 port) {
    s32 stick = CtlAxisValue(port, AXIS_STRAFE, 1);

    if (((stick > 0) && (g_PauseStrafePrev <= 0)) || ((stick < 0) && (g_PauseStrafePrev >= 0))) {
        g_PauseStrafePrev = stick;
        return 1;
    }
    if (stick == 0) {
        g_PauseStrafePrev = 0;
    }
    return 0;
}

/* Como Pause_StrafeEdge con el eje de giro (AXIS_YAW), también horizontal. */
s32 Pause_YawEdge(s32 port) {
    s32 stick = CtlAxisValue(port, AXIS_YAW, 1);

    if (((stick > 0) && (g_PauseYawPrev <= 0)) || ((stick < 0) && (g_PauseYawPrev >= 0))) {
        g_PauseYawPrev = stick;
        return 1;
    }
    if (stick == 0) {
        g_PauseYawPrev = 0;
    }
    return 0;
}

INCLUDE_RODATA("asm/level/nonmatchings/main_loop", s_Paused);
INCLUDE_RODATA("asm/level/nonmatchings/main_loop", s_MissionObjectives);
INCLUDE_RODATA("asm/level/nonmatchings/main_loop", s_TotalEnemiesNeutralized);
INCLUDE_RODATA("asm/level/nonmatchings/main_loop", s_FmtLu);
INCLUDE_RODATA("asm/level/nonmatchings/main_loop", s_XToAcceptStartToContinue);
INCLUDE_RODATA("asm/level/nonmatchings/main_loop", s_InsertController1);
INCLUDE_RODATA("asm/level/nonmatchings/main_loop", s_Dollar);
INCLUDE_RODATA("asm/level/nonmatchings/main_loop", s_Hash);
INCLUDE_RODATA("asm/level/nonmatchings/main_loop", s_Continue);
INCLUDE_RODATA("asm/level/nonmatchings/main_loop", s_Quit);
INCLUDE_RODATA("asm/level/nonmatchings/main_loop", s_AreYouSure);
INCLUDE_RODATA("asm/level/nonmatchings/main_loop", s_Yes);
INCLUDE_RODATA("asm/level/nonmatchings/main_loop", s_No);

extern char s_Paused[];
extern char s_MissionObjectives[];
extern char s_TotalEnemiesNeutralized[];
extern char s_FmtLu[];
extern char s_XToAcceptStartToContinue[];
extern char s_InsertController1[];
extern char s_Dollar[];
extern char s_Hash[];
extern char s_Continue[];
extern char s_Quit[];
extern char s_AreYouSure[];
extern char s_Yes[];
extern char s_No[];

/* Copia una entrada de texto, de cuatro en cuatro palabras. */
static inline void inl_CopyText(TextEntry *dst, TextEntry *src) {
    s32 *d = (s32 *) dst;
    s32 *p = (s32 *) src;
    s32 a, b, c, e;

    a = p[0];
    b = p[1];
    c = p[2];
    e = p[3];
    d[0] = a;
    d[1] = b;
    d[2] = c;
    d[3] = e;
    a = p[4];
    b = p[5];
    c = p[6];
    e = p[7];
    d[4] = a;
    d[5] = b;
    d[6] = c;
    d[7] = e;
}

/* Aparta las entradas de g_Texts por encima de las dos fijas (se restauran al continuar). */
static inline void SaveLayers(void) {
    if (g_PauseTextsSaved == 0) {
        s32 i;

        g_PauseSavedCount = g_TextCount;
        i = 0;
        WHILE(g_TextCount >= 3) {
            g_TextCount--;
            inl_CopyText(&g_PauseSavedTexts[i], &g_Texts[g_TextCount]);
            i++;
        }
        g_PauseTextsSaved = 1;
    }
}

/* Guarda volumen y tono de las 24 voces y las silencia. */
static inline void MuteVoices(void) {
    s32 i;

    if (g_PauseVoicesMuted == 0) {
        for (i = 0; i < 0x18; i++) {
            SpuGetVoiceVolume(i, &g_PauseVoiceVol[i].l, &g_PauseVoiceVol[i].r);
            SpuGetVoicePitch(i, &g_PauseVoicePitch[i]);
            SpuSetVoiceVolume(i, 0, 0);
            SpuSetVoicePitch(i, 0);
        }
        g_PauseVoicesMuted = 1;
    }
    if (g_PauseStreams == 0) {
        g_PauseStreams = 1;
    }
}

/* Menú de pausa: título, objetivos, enemigos abatidos, aviso de mando y opciones (continuar / salir). */
static inline void ShowMain(void) {
    s32 x = 0x30;
    s32 y = 0x58;
    s32 i;

    SaveLayers();
    MuteVoices();
    g_pPausePanel = Panel_Create(0, 0, 0x200, 0xF0, 1, 0x6D, 0x77, 0x52, 2, 0, 1);
    Text_Add(s_Paused, 0xDC, 0x1C, 0x80, 0x80, 0, 0, -1, TEXT_ID_PAUSE, 1, 0);
    Text_Add(s_MissionObjectives, 0x94, 0x30, 0x80, 0x80, 0x80, 0, -1, TEXT_ID_PAUSE, 1, 0);
    Text_Add(s_TotalEnemiesNeutralized, 0x64, 0x44, 0x64, 0x64, 0x64, 0, -1, TEXT_ID_PAUSE, 1, 0);
    sprintf(g_PauseKillsText, s_FmtLu, g_LevelKills);
    Text_Add(g_PauseKillsText, 0x1A0, 0x44, 0x80, 0x60, 0x14, 0, -1, TEXT_ID_PAUSE, 1, 0);
    Text_Add(s_XToAcceptStartToContinue, 0x30, 0xBC, 0x5E, 0x5E, 0x5E, 0, -1, TEXT_ID_PAUSE, 1, 0);
    /* Si se desconectó el mando, el aviso de conectarlo. */
    if (g_PadModeReset[0] != 0) {
        Text_Add(s_InsertController1, 0x1C, 0x3A, 0x64, 0x64, 0x64, 0, -1, TEXT_ID_PAUSE, 1, 0);
        g_PausePadMsg = 1;
    }
    /* Los objetivos, cada uno con su casilla (y la marca si está cumplido), y la opción elegida resaltada. */
    for (i = 0; i < g_ObjectiveCount; i++) {
        if (g_ObjectiveDone[i] != 0) {
            Text_Add(s_Dollar, x, y, 0x80, 0x60, 0x14, 0, -1, TEXT_ID_PAUSE, 1, 0);
            Text_Add(s_Hash, x, y, 0x80, 0, 0, 0, -1, TEXT_ID_PAUSE, 1, 0);
        } else {
            Text_Add(s_Dollar, x, y, 0x80, 0x60, 0x14, 0, -1, TEXT_ID_PAUSE, 1, 0);
        }
        Text_Add(g_ObjectiveTexts[i], x + 0x18, y, 0x80, 0x60, 0x14, 0, -1, TEXT_ID_PAUSE, 1, 0);
        y += 0x10;
    }
    if (g_PauseResumeSel != 0) {
        Text_Add(s_Continue, 0x64, 0xD0, 0x80, 0x40, 0x40, 0, -1, TEXT_ID_PAUSE, 1, 0);
        Text_Add(s_Quit, 0x184, 0xD0, 0x3F, 0x3F, 0x3F, 0, -1, TEXT_ID_PAUSE, 1, 0);
    } else {
        Text_Add(s_Continue, 0x64, 0xD0, 0x3F, 0x3F, 0x3F, 0, -1, TEXT_ID_PAUSE, 1, 0);
        Text_Add(s_Quit, 0x184, 0xD0, 0x80, 0x40, 0x40, 0, -1, TEXT_ID_PAUSE, 1, 0);
    }
}

/* Confirmación de salida (sí / no). */
static inline void ShowConfirm(void) {
    g_pPausePanel = Panel_Create(0, 0, 0x200, 0xF0, 1, 0x6D, 0x77, 0x52, 2, 0, 1);
    Text_Add(s_Quit, 0xE8, 0x44, 0x80, 0x60, 0x14, 0, -1, TEXT_ID_PAUSE, 1, 0);
    Text_Add(s_AreYouSure, 0xB2, 0x66, 0x80, 0x60, 0x14, 0, -1, TEXT_ID_PAUSE, 1, 0);
    Text_Add(s_XToAcceptStartToContinue, 0x30, 0xBC, 0x5E, 0x5E, 0x5E, 0, -1, TEXT_ID_PAUSE, 1, 0);
    if (g_PauseNoSel != 0) {
        Text_Add(s_Yes, 0x136, 0x88, 0x3F, 0x3F, 0x3F, 0, -1, TEXT_ID_PAUSE, 1, 0);
        Text_Add(s_No, 0xB2, 0x88, 0x80, 0x40, 0x40, 0, -1, TEXT_ID_PAUSE, 1, 0);
    } else {
        Text_Add(s_Yes, 0x136, 0x88, 0x80, 0x40, 0x40, 0, -1, TEXT_ID_PAUSE, 1, 0);
        Text_Add(s_No, 0xB2, 0x88, 0x3F, 0x3F, 0x3F, 0, -1, TEXT_ID_PAUSE, 1, 0);
    }
}

#define PAD_PRESSED(pad, m) PadHistoryPressed(g_FrameSteps + 1, (pad), (m), 1, 0)

/* Izquierda/derecha (las opciones están en fila), en digital o, con mando analógico, con el eje lateral o el de giro. */
#define PAUSE_MOVED()                                                                    \
    (PAD_PRESSED(g_PausePad, PAD_LEFT) != 0 || PAD_PRESSED(g_PausePad, PAD_RIGHT) != 0 || \
     (g_PadAnalog[g_PausePad] != 0 && (Pause_StrafeEdge(g_PausePad) != 0 || Pause_YawEdge(g_PausePad) != 0)))

/* Pausa de 1 jugador. Devuelve 1 al salir de la partida. */
s32 Pause_Update(void) {
    s32 moved;

    /* Entra en pausa con START o al desconectarse el mando 1. Con START, START tarda 10 fotogramas en valer para
       salir (la misma pulsación no la cierra); por la desconexión, vale ya. */
    if (ScreenFade_Find() == NULL && g_Paused == 0) {
        s32 dc = 0;
        s32 start = 0;

        if (g_PadModeReset[0] != 0) {
            dc = 1;
            g_PausePad = 0;
        }
        if (PAD_PRESSED(0, PAD_START) != 0) {
            start = 1;
            g_PausePad = 0;
        }
        if (dc != 0 || start != 0) {
            if (start != 0) {
                g_PauseStartArmed = 0;
                g_PauseStartDelay = 0;
            } else {
                g_PauseStartArmed = 1;
                g_PauseStartDelay = 0xA;
            }
            g_Paused = 1;
            g_PauseResumeSel = 1;
            g_PauseNoSel = 1;
            ShowMain();
        }
    }
    if (g_Paused == 0) {
        return 0;
    }
    if (g_PauseConfirm != 0) {
        /* Confirmación de salida. */
        /* Primer fotograma: cambia el panel por el de «¿salir?». */
        if (g_PauseConfirmShown == 0) {
            g_PauseConfirmShown = 1;
            Panel_Free(g_pPausePanel);
            Text_RemoveById(TEXT_ID_PAUSE);
            ShowConfirm();
        } else {
            s32 moved_2;

            /* X suena al pulsar y actúa al soltar: «sí» sale de la partida, «no» vuelve al juego. */
            if (PAD_PRESSED(g_PausePad, PAD_CROSS) != 0 || g_PauseKeyHeld != 0) {
                g_PauseKeyHeld = 1;
                if (g_PauseKeySound == 0) {
                    Sound_Play(0, SND0_CLICK, g_pPlayerObj, 0x20000, 0, 0x8000, 0, 0, 0, 0, 0);
                    g_PauseKeySound = 1;
                }
                if (g_PadButtons[g_PausePad] & PAD_CROSS) {
                    return 0;
                }
                g_PauseKeySound = 0;
                if (g_PauseNoSel == 0) {
                    g_PauseConfirmShown = 0;
                    Panel_Free(g_pPausePanel);
                    Text_RemoveById(TEXT_ID_PAUSE);
                    PauseSprites_Reset();
                    g_LevelFlags |= LVL_QUIT | LVL_EXIT_MENU;
                    return 1;
                }
                g_PauseKeyHeld = 0;
                goto resume;
            }
            moved_2 = 0;
            if (PAUSE_MOVED()) {
                moved_2 = 1;
            }
            if (moved_2 != 0) {
                Sound_Play(0, SND0_PAUSE_MOVE, g_pPlayerObj, 0x10000, 0, 0x10000, 0, 0, 0, 0, 0);
                g_PauseNoSel ^= 1;
                Panel_Free(g_pPausePanel);
                Text_RemoveById(TEXT_ID_PAUSE);
                ShowConfirm();
            } else if (g_PauseStartArmed != 0) {
                if (PAD_PRESSED(g_PausePad, PAD_START) != 0) {
                    goto resume;
                }
            } else if (g_PauseStartDelay++ >= 0xA) {
                g_PauseStartArmed = 1;
            }
        }
        return 0;
    }
    /* Menú principal: izquierda, derecha o el stick cambian entre continuar y salir; X al soltar continúa o
       pide confirmación; START continúa. */
    moved = 0;
    if (PAUSE_MOVED()) {
        moved = 1;
    }
    if (moved != 0) {
        Sound_Play(0, SND0_PAUSE_MOVE, g_pPlayerObj, 0x10000, 0, 0x10000, 0, 0, 0, 0, 0);
        g_PauseResumeSel ^= 1;
        Panel_Free(g_pPausePanel);
        Text_RemoveById(TEXT_ID_PAUSE);
        ShowMain();
    } else if (PAD_PRESSED(g_PausePad, PAD_CROSS) != 0 || g_PauseKeyHeld != 0) {
        g_PauseKeyHeld = 1;
        if (g_PauseKeySound == 0) {
            Sound_Play(0, SND0_CLICK, g_pPlayerObj, 0x20000, 0, 0x8000, 0, 0, 0, 0, 0);
            g_PauseKeySound = 1;
        }
        if (!(g_PadButtons[g_PausePad] & PAD_CROSS)) {
            g_PauseKeySound = 0;
            g_PauseKeyHeld = 0;
            if (g_PauseResumeSel != 0) {
                goto resume;
            }
            g_PauseConfirm = 1;
            g_PauseStrafePrev = 0;
            g_PauseYawPrev = 0;
        }
    } else if (g_PauseStartArmed != 0) {
        if (PAD_PRESSED(g_PausePad, PAD_START) != 0) {
            goto resume;
        }
    } else if (g_PauseStartDelay++ >= 0xA) {
        g_PauseStartArmed = 1;
    }
    /* El mando 1 se ha conectado o desconectado: redibuja. */
    if (g_PadModeReset[0] != g_PausePadMsg) {
        Panel_Free(g_pPausePanel);
        Text_RemoveById(TEXT_ID_PAUSE);
        ShowMain();
    }
    if (g_PadModeReset[0] == 0) {
        g_PausePadMsg = 0;
    }
    return 0;

resume:
    /* Continuar: cierra el menú y restaura voces y entradas apartadas. */
    {
        s32 n = g_PauseSavedCount - 3;
        s32 i;

        g_PauseConfirmShown = 0;
        Panel_Free(g_pPausePanel);
        Text_RemoveById(TEXT_ID_PAUSE);
        g_PauseConfirm = 0;
        g_Paused = 0;
        g_PauseKeyHeld = 0;
        g_PauseStrafePrev = 0;
        g_PauseYawPrev = 0;
        if (g_PauseVoicesMuted != 0) {
            for (i = 0; i < 0x18; i++) {
                SpuSetVoiceVolume(i, g_PauseVoiceVol[i].l, g_PauseVoiceVol[i].r);
                SpuSetVoicePitch(i, g_PauseVoicePitch[i]);
            }
            g_PauseVoicesMuted = 0;
        }
        if (g_PauseStreams != 0) {
            g_PauseStreams = 0;
        }
        g_TextCount = 2;
        WHILE(g_TextCount < g_PauseSavedCount) {
            inl_CopyText(&g_Texts[g_TextCount], &g_PauseSavedTexts[n]);
            n--;
            g_TextCount++;
        }
        g_PauseTextsSaved = 0;
    }
    return 0;
}

/* Bucle del nivel, carga, vida nueva, MainLoop o pausa cada fotograma, hasta salir. */
void Level_Run(void) {
    RECT r;

    if (LevelRun_Check(0x1E) != 0) {
        /* Tres bucles: el nivel (hasta salir), la carga (hasta recargar) y las vidas (hasta ganar). Los ClearImage
           de 6 de alto en (142, 207) son la barra de carga de la pantalla de espera, que crece a 60, 180 y 241. */
        WHILE(!(g_LevelFlags & LVL_EXITS)) {
            WHILE(!(g_LevelFlags & (LVL_EXITS | LVL_RELOAD))) {
                {
                    InitLevel();
                    setRECT(&r, 0x8E, 0xCF, 0x3C, 6);
                    ClearImage(&r.x, g_LoadBarR, g_LoadBarG, g_LoadBarB);
                    DrawSync(0);
                    FrameEnd_Stub();
                    setRECT(&r, 0x8E, 0xCF, 0xB4, 6);
                    ClearImage(&r.x, g_LoadBarR, g_LoadBarG, g_LoadBarB);
                    DrawSync(0);
                }
                /* Cada vida: reaparición (con la pantalla a negro) o vida nueva, y fotogramas hasta morir, ganar o
                   salir. En pausa MainLoop sigue, sin mover objetos ni choques; el fotograma en que se abandona la
                   partida desde la pausa (Pause_Update da 1) solo se actualiza el sonido. */
                WHILE(!(g_LevelFlags & (LVL_EXITS | LVL_WON))) {
                    if (g_LevelFlags & LVL_RESPAWN) {
                        Level_Respawn();
                        r = (RECT) { 0, 0, 512, 480 };
                        ClearImage(&r.x, 0, 0, 0);
                    } else {
                        InitNewLife();
                        setRECT(&r, 0x8E, 0xCF, 0xF1, 6);
                        ClearImage(&r.x, g_LoadBarR, g_LoadBarG, g_LoadBarB);
#ifdef PORT
                        /* La pantalla de carga, con la barra llena, hasta los 3 s (en el PC carga en un momento). Los
                           retrazados de la espera no cuentan para el reloj de los guiones. */
                        {
                            s32 ticks = g_VSyncTicks;
                            s32 n;

                            DrawSync(0);
                            for (n = port_load_hold(); n > 0; n--) {
                                VSync(0);
                            }
                            g_VSyncTicks = ticks;
                        }
#endif
                    }
                    DrawSync(0);
                    for (;;) {
                        if (g_LevelFlags & (LVL_EXITS | LVL_RESPAWN | LVL_WON)) {
                            break;
                        }
                        if (Pause_Update() == 0) {
                            MainLoop();
                            if (g_LevelFlags & (LVL_EXITS | LVL_WON)) {
                                MsgSys_ProcessPendingMessages();
                            }
                        } else {
                            Sound_Update();
                        }
                    }
                }
            }
            /* Fin de la carga: recargar cuenta como nivel acabado, ganar como ganado. */
            if (g_LevelFlags & LVL_RELOAD) {
                Level_Exit(EXIT_ENDED);
                g_LevelFlags |= LVL_QUIT;
            } else if (g_LevelFlags & LVL_WON) {
                Level_Exit(EXIT_WON);
                g_LevelFlags |= LVL_QUIT;
            }
        }
        /* Salida del nivel según lo pedido. La función no devuelve nada. */
        if (g_LevelFlags & LVL_EXIT_RESTART) {
            LevelExit3_Stub();
            Level_Exit(EXIT_RESTART);
            g_LevelFlags |= LVL_QUIT | LVL_EXIT_MENU;
        } else if (g_LevelFlags & LVL_EXIT_WON) {
            LevelExit4_Stub();
            Level_Exit(EXIT_WON);
            g_LevelFlags |= LVL_QUIT | LVL_EXIT_MENU;
        } else if (g_LevelFlags & (LVL_EXIT_MENU | LVL_EXIT_MENU2)) {
            Level_Exit(EXIT_MENU);
            g_LevelFlags |= LVL_QUIT | LVL_EXIT_MENU;
        }
    } else {
        LevelNoRun_Stub();
    }
}

INCLUDE_RODATA("asm/level/nonmatchings/main_loop", s_EnteringMain);

extern char s_EnteringMain[];

INCLUDE_RODATA("asm/level/nonmatchings/main_loop", s_LoadingTim); /* la cadena no se usa */

/* ¿Está activo el truco `bit` (GameOpts.cheatsOn)? */
static __inline__ s32 inl_Cheat(s32 bit) {
    return g_GameOpts.cheatsOn & bit;
}

/* Entrada del overlay: arranca el sistema y repite niveles hasta que se pide salir (g_LevelFlags 0x20). */
s32 level_entry(void) {
    s16 rc[4];

    if (inl_Cheat(CHEAT_WIREFRAME)) {
        g_TspDebugDraw = 1;
    }
    printf(s_EnteringMain, 0x14);
    _96_remove();
    ResetCallback();
    StartRCnt(RCntCNT0);
    StartRCnt(RCntCNT1);
    StartRCnt(RCntCNT2);
    StartRCnt(RCntCNT3);
    Level_ReadOptions();
    Level_InitSystems();
    LevelEntry_Stub();
    /* Un recuadro con el color de la pantalla de carga y, cada vuelta, la pantalla y un nivel; el truco TAF cambia
       de variante. */
    rc[0] = 0x8E;
    rc[1] = 0xCF;
    rc[2] = 0x3C;
    rc[3] = 6;
    ClearImage(rc, g_LoadBarR, g_LoadBarG, g_LoadBarB);
    VSyncCallback(Frame_VSyncCallback);
    while (!(g_LevelFlags & LVL_QUIT)) {
        InitDisplay(&g_DrawCtx, g_ScreenW, g_ScreenH, 0x190);
        if (inl_Cheat(CHEAT_TAF)) {
            g_TafVariant = 1;
        } else {
            g_TafVariant = 0;
        }
        Level_Run();
    }
    VSyncCallback(NULL);
    return 0;
}

/* Apaga las 12 imágenes del menú de pausa (al abandonar la partida desde la pausa). En el C nada las enciende: todas
   siguen a 0 del .data. */
void PauseSprites_Reset(void) {
    u8 i;

    for (i = 0; i < 12; i++) {
        g_PauseSprites[i].active = 0;
    }
}

/* Engancha en la tabla de ordenación las imágenes activas del menú de pausa; como nada las enciende, ninguna. */
void PauseSprites_Link(void) {
    s32 i;

    for (i = 0; i < 12; i++) {
        if (g_PauseSprites[i].active != 0 && !(g_PauseSprites[i].flags & 8)) {
            addPrim(&g_DrawCtx.ot[g_PauseSprites[i].layer], &g_PauseSprites[i].prim[g_DrawCtx.bufIdx]);
        }
    }
}

extern char s_VictoryTim[];
extern char s_SuccessTim[];
extern char s_FailureTim[];
extern char s_ReturnTim[];

/* Pantalla de salida del nivel, carga la imagen que toca según el motivo. */
void Level_ShowEndScreen(s32 mode) {
    RECT r = {0, 0, 512, 240};
    s32 n = 0;

    DrawSync(0);
    Screen_FadeOut(0x200, 0xF0, 5, 1, 0, 0);
    /* Ganado: «victoria» al final de la misión 9, si no «éxito», o «fracaso» sin los objetivos principales; al menú,
       «volver». Cada imagen con el color de su barra de carga. */
    switch (mode & 0xFF) {
    case EXIT_RESTART:
        return;
    case EXIT_WON:
        if (g_bPrimaryObjectivesComplete != 0) {
            if (g_LevelParams.mission == 9 && g_LevelParams.level == 4) {
                n = LoadTexture(s_VictoryTim);
                g_ScreenColorR = 0x9B;
                g_ScreenColorG = 0x60;
                g_ScreenColorB = 0x27;
            } else {
                n = LoadTexture(s_SuccessTim);
                g_ScreenColorR = 0xC5;
                g_ScreenColorG = 0x58;
                g_ScreenColorB = 0xA;
            }
        } else {
            n = LoadTexture(s_FailureTim);
            g_ScreenColorR = 0xA3;
            g_ScreenColorG = 0x3F;
            g_ScreenColorB = 0x30;
        }
        break;
    case EXIT_MENU:
        n = LoadTexture(s_ReturnTim);
        g_ScreenColorR = 0x4F;
        g_ScreenColorG = 0x4C;
        g_ScreenColorB = 0x5E;
        break;
    }
    /* Rellena la barra de carga con el color y copia la imagen a los dos búferes de pantalla. */
    if (n > 0) {
        RECT r2;

        setRECT(&r2, 0x8E, 0xCF, 0x1E, 6);
        ClearImage(&r2.x, g_ScreenColorR, g_ScreenColorG, g_ScreenColorB);
        MoveImage(&r, 0, 0xF0);
        MoveImage(&r, 0x200, 0);
        DrawSync(0);
    }
}

ASM_PAD(1);

INCLUDE_RODATA("asm/level/nonmatchings/main_loop", s_VictoryTim);
INCLUDE_RODATA("asm/level/nonmatchings/main_loop", s_SuccessTim);
INCLUDE_RODATA("asm/level/nonmatchings/main_loop", s_FailureTim);
INCLUDE_RODATA("asm/level/nonmatchings/main_loop", s_ReturnTim);
