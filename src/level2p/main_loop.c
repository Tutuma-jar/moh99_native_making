/* Bucle del nivel: inicio, pausa, vidas, salida y pantalla final. */
#include "game.h"

void MoveImage();
s32 ResetCallback();
s32 SpuGetVoicePitch();
s32 StartRCnt(s32);
s32 _96_remove();
void PauseSprites_Reset(void);
void Match_End(void);
extern s32 g_LevelExitReason;
extern s32 g_MultLimit;
extern s32 g_LevelShots;
extern s32 g_LevelHits;
extern s32 g_LevelHitsTaken;
extern s32 g_LevelMelee;
extern s32 g_LevelKills;
extern s32 g_LevelReloads;
extern s32 g_LevelHitsHead;
extern s32 g_LevelHitsTorso;
extern s32 g_LevelHitsArms;
extern s32 g_LevelHitsLegs;
extern s32 g_LevelHitsPart3;
extern s32 g_LevelHitsPart4;
extern s32 g_LevelHitsPart5;
extern s32 g_LevelHitsPart6;
extern s32 g_LevelHitsPart1;
extern s32 g_LevelHitsPart2;
extern s32 g_LevelHitsPart7;
extern s32 g_LevelHitsPart8;
extern s32 g_LevelHitsPart9;
extern s32 g_LevelHitsPart10;
extern s32 g_LevelHitsPart11;
extern s32 g_LevelHitsPart12;
extern s32 g_LevelHitsPart13;
extern s32 g_LevelHitsPart14;
extern s32 g_LevelHitsPart15;
extern s32 g_LevelHitsPart16;
extern s32 g_LevelPropsBroken;
extern u8 g_ScreenColorR;
extern u8 g_ScreenColorG;
extern u8 g_ScreenColorB;
extern s32 g_DebugCounterEvent;
extern s32 g_pPausePanel;
extern s32 g_pPausePanel2;
extern s32 g_MapMission[];
extern s32 g_MapLevel[];
extern s32 g_ScreenW;
extern s32 g_ScreenH;
extern s32 g_PauseConfirm;
extern s32 g_PauseKeyHeld;
extern s32 g_PauseNoSel;
extern s32 g_PausePad;
extern s32 g_PauseResumeSel;
extern s32 g_PauseConfirmShown;
extern s32 g_PauseKeySound;
extern s32 g_PausePadMsg2;
extern s32 g_PausePadMsg;
extern s32 g_MusicWanted;
extern s32 g_InitingLife;
extern s32 g_PauseStrafePrev;
extern s32 g_PauseYawPrev;
extern s32 g_KillLimits[];
extern s32 g_TimeLimits[];
extern PauseSprite g_PauseSprites[];
extern char g_ResultText1[];
extern char g_ResultText2[];
extern char g_ResultExit1[];
extern char g_ResultExit2[];
extern s32 g_PauseVoicesMuted;
extern s32 g_PauseStreams;
extern s32 g_MusicOn;
extern s32 g_MusicActivated;
extern s32 g_PauseStartArmed;
extern s32 g_PauseStartDelay;
extern SpuVol g_PauseVoiceVol[];
extern u16 g_PauseVoicePitch[];
extern char s_EnteringMain[];

/* ResetGraph con 3 y SetGraphDebug con 0. */
void Level_ResetGraph(void) {
    ResetGraph(3);
    SetGraphDebug(0);
}

/* Pone el alto de pantalla (0x78 por jugador). */
void Display_SetHeight(void) {
    g_ScreenH = 0x78;
#ifdef PORT
    /* Pantalla propia: cada vista, de pantalla completa (display.c). */
    if (port_fullview()) {
        g_ScreenH = 0xF0;
    }
#endif
}

/* Arranque del overlay: liberación diferida, mando, altura de pantalla, gráficos, CD, sonido, textos, los dos radares
   y la configuración de control impresa (PrintControlConfig). */
void Level_InitSystems(void) {
    FreeLater_Reset();
    PadInit();
    Display_SetHeight();
    Level_ResetGraph();
    CdStream_Init();
    Sound_Init();
    Text_Clear();
    Radar_InitRing(0);
    Radar_InitRing(1);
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
#ifdef PORT
void DrawFrame_Head(void);
void DrawFrame_Tail(void);

/* En el PC, MainLoop se parte como DrawFrame (display.c): MainLoop_Head hasta los VSync del fotograma y MainLoop_Tail
   desde ahí. */
void MainLoop_Head(void) {
#else
void MainLoop(void) {
#endif
    s32 drawn;

    g_FrameCount += 1;
    /* Flujos del CD: acaba la carga de un compartimento y sube a la SPU la mitad de la música que toca (la segunda,
       con la marca de fin y bucle en su último bloque: como en LEVEL). */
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
    PadUpdate();
    /* En pausa solo corren la cola de sonidos y los mandos; si no, un paso de juego por fotograma de retraso (hasta
       3 más): objetos, choques, textos y, cada 20 VSync, MSG_TICK a los guiones. En los dos casos, después, DrawFrame y
       Sound_Update. */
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
            SoundQueue_Update();
            if (steps > 0) {
                PadUpdate();
            }
            steps -= 1;
        } while (steps >= 0);
    } else {
        drawn = 1;
    }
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
            SoundQueue_Update();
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
        /* Acabada la partida, SELECT en un mando sale; si se agota el tiempo, resultados. */
        if (g_MatchOver != 0) {
            s32 k = 0;

            /* SELECT en uno de los dos mandos; el del segundo se lee por byte (con `& 0x100` sale un lw). */
            if ((g_PadButtons[0] & PAD_SELECT) || (((u8 *) &g_PadButtons[1])[1] & 1)) {
                k = 1;
            }
            if (k) {
                Match_End();
            }
        } else if (g_MatchTimeLimit != -1 && g_TickCount >= (u32) g_MatchTimeLimit) {
            Match_ShowResults();
        }
    }
#ifdef PORT
    DrawFrame_Head();
}

void MainLoop_Tail(void) {
    DrawFrame_Tail();
    Sound_Update();
    FrameEnd_Stub();
}

void MainLoop(void) {
    MainLoop_Head();
    Frame_Sync();
    MainLoop_Tail();
}
#else
    DrawFrame();
    Sound_Update();
    FrameEnd_Stub();
}
#endif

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
       con munición y el arma de último recurso. */
    for (i = 0; i < NSLOTS(ctl); i++) {
        if (g_Weapons[SLOTS(ctl)[i]].flags & WEAPON_NO_CLIP) {
            g_Weapons[SLOTS(ctl)[i]].ammo = 0;
            g_Weapons[SLOTS(ctl)[i]].ammoMax = 0;
        }
        if (g_GameOpts.cheatsOn & CHEAT_AMMO) {
            ctl->ammo[i] = ctl->ammoMax[i] = g_Weapons[SLOTS(ctl)[i]].ammoMax;
        } else {
            ctl->ammoMax[i] = g_Weapons[SLOTS(ctl)[i]].ammoMax;
            ctl->ammo[i] = g_Weapons[SLOTS(ctl)[i]].ammo;
        }
        ctl->clip[i] = 0;
        if (ctl->ammo[i] != -1) {
            if (first == -1) {
                first = i;
            }
            if (alt == -1 && (g_Weapons[SLOTS(ctl)[i]].flags & WEAPON_LAST_RESORT)) {
                alt = i;
            }
        }
    }
    /* Sin arma de último recurso disponible, la primera ranura con un arma de último recurso pasa a tenerla con 0
       balas; sin ninguna arma, la ranura 0. */
    if (alt == -1) {
        s32 j;

        for (j = 0; j < NSLOTS(ctl); j++) {
            if (g_Weapons[SLOTS(ctl)[j]].flags & WEAPON_LAST_RESORT) {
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

/* Vida nueva de un jugador: Player_Restart y, si reaparece (`respawn`, Player_Respawn), en un punto de salida
   (Player_PickSpawnPoint); si no, en el de inicio y con su guion. */
void Player_NewLife(Obj *obj, s32 respawn) {
    PlayerCtl *ctl;

    ctl = obj->ctl;
    Player_Restart(obj, ctl, respawn);
    ctl->restarts++;
    if (respawn) {
        Player_PickSpawnPoint(obj);
    } else {
        Player_PlaceAtStart(obj);
        Msg_Initialize(obj, 0);
    }
    obj->boundsStamp = g_ObjUpdateStamp - 1;
    Obj_UpdateMatrix(obj);
    Player_UpdateBodyMatrix(obj);
    Obj_UpdateBounds(obj);
}

/* Vacía las marcas de impacto (DECAL_COUNT). */
void Decals_Reset(void) {
    s32 i;

    g_DecalIdx = -1;
    for (i = DECAL_COUNT - 1; i >= 0; i--) {
        DECALS[i].flags = 0;
    }
}

INCLUDE_RODATA("asm/level2p/nonmatchings/main_loop", s_StoppingRootCounter);
INCLUDE_RODATA("asm/level2p/nonmatchings/main_loop", s_DisablingDebugCounterEvent);
INCLUDE_RODATA("asm/level2p/nonmatchings/main_loop", s_ResettingGpu);
INCLUDE_RODATA("asm/level2p/nonmatchings/main_loop", s_StoppingCallbacks);
INCLUDE_RODATA("asm/level2p/nonmatchings/main_loop", s_StoppingCdCallbacks);
INCLUDE_RODATA("asm/level2p/nonmatchings/main_loop", s_DoneShuttingDown);
INCLUDE_RODATA("asm/level2p/nonmatchings/main_loop", s_InitNewLife);
INCLUDE_RODATA("asm/level2p/nonmatchings/main_loop", s_TurningOffAllSounds);
INCLUDE_RODATA("asm/level2p/nonmatchings/main_loop", s_AmbienceVbPath);
INCLUDE_RODATA("asm/level2p/nonmatchings/main_loop", s_MusicVbPath);
INCLUDE_RODATA("asm/level2p/nonmatchings/main_loop", s_MusicTwice);

extern char s_InitNewLife[];
extern char s_TurningOffAllSounds[];
extern char s_AmbienceVbPath[];
extern char s_MusicVbPath[];
extern char s_MusicTwice[];

/* Vida nueva: borra los objetos, reinicia jugador, cámara, mensajes, guiones y efectos, y arranca la música. */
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
    /* Todo vuelve al estado del principio del nivel: mensajes, guiones, texturas animadas, los dos jugadores con sus
       cámaras y efectos. */
    Music_Stop();
    DsReadCallback(CdStream_OnRead);
    MsgSys_Shutdown();
    FreeLater_Flush();
    MsgSys_Init();
    TexAnim_ResetAll();
    Scene_ClearSpawned();
    Scene_InitEntityScripts();
    Player_NewLife(g_pPlayerObj, 0);
    Camera_Init(g_pCameraObj);
    SpawnQueue_Reset();
    CompStream_Reset();
    Player_NewLife(g_pPlayerObj2, 0);
    Camera_Init(g_pCameraObj2);
    Msg_Initialize(g_pPlayerObj, 0);
    Msg_Initialize(g_pPlayerObj2, 0);
    g_LevelFlags &= ~LVL_RESPAWN;
    NewLife_Stub();
    InitMoon();
    Sky_InitGradient();
    Decals_Reset();
    Compartments_LoadInitial();
    /* La música (o solo el ambiente, con `ambienceOnly`) arranca en cada InitNewLife (g_MusicActivated se acaba de
       borrar arriba; el aviso de dos veces no sale): la pista de la misión y nivel de un jugador a los que corresponde
       este mapa. */
    g_MusicOn = 1;
    if (g_MusicActivated == 0) {
        s32 mapMission;
        s32 mapLevel;

        g_MusicActivated = 1;
        SpuSetIRQCallback(Music_OnIrq);
        {
            s32 i = g_LevelParams.level - 1;
            mapMission = g_MapMission[i];
            mapLevel = g_MapLevel[i];
        }
        if (g_GameOpts.ambienceOnly != 0) {
            sprintf(buf, s_AmbienceVbPath, mapMission, mapLevel, mapMission, mapLevel);
        } else {
            sprintf(buf, s_MusicVbPath, mapMission, mapLevel, mapMission, mapLevel);
        }
        Music_Start(buf);
    } else {
        printf(s_MusicTwice);
    }
}

/* Vida nueva de un jugador y de su cámara y quita las banderas de reaparición del nivel. */
s32 Player_Respawn(Obj *obj) {
    s32 levelFlags;

    Player_NewLife(obj, 1);
    Camera_Init(inl_ObjFromHandle(((PlayerCtl *) obj->ctl)->hCamera));
    levelFlags = g_LevelFlags & ~LVL_RESPAWN;
    levelFlags &= ~(LVL_RESPAWN_P1 | LVL_RESPAWN_P2);
    g_LevelFlags = levelFlags;
    return levelFlags;
}

/* Vacía en LEVEL2P: la partida a dos no deja resultado para la shell (en LEVEL pasa munición, bajas y objetivos a
   g_LevelResult y decide g_bPrimaryObjectivesComplete). */
void UpdateLevelStats(void) {
}

/* Sale del nivel: guarda el modo en LevelParams.mode y el motivo para la shell (g_LevelExitReason; al acabar o ganar,
   también UpdateLevelStats, que en LEVEL2P está vacía), para la música, libera y apaga. */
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

/* Toma de dos tablas los límites de la partida según la opción elegida en la shell. */
void Match_ReadLimits(void) {
    g_MatchKillLimit = g_KillLimits[g_MultLimit];
    g_MatchTimeLimit = g_TimeLimits[g_MultLimit];
}

INCLUDE_RODATA("asm/level2p/nonmatchings/main_loop", s_InitLevel);

extern char s_InitLevel[];

/* Contadores de fotograma a cero, carga la escena del nivel, prepara los entornos de dibujo (fondo borrado,
   tramado y color de fondo), quita LVL_WON y LVL_LOADED, apaga el empuje (SetPushDir) y lee los límites de la partida. */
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
    SetPushDir(0);
    Match_ReadLimits();
}

/* Vida nueva, sin recargar el nivel, de los jugadores que la piden (LVL_RESPAWN_P1/P2). */
s32 Level_Respawn(void) {
    if (g_LevelFlags & LVL_RESPAWN_P1) {
        Player_Respawn(g_pPlayerObj);
    }
    if (g_LevelFlags & LVL_RESPAWN_P2) {
        Player_Respawn(g_pPlayerObj2);
    }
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

INCLUDE_RODATA("asm/level2p/nonmatchings/main_loop", s_Paused);
INCLUDE_RODATA("asm/level2p/nonmatchings/main_loop", s_XToAcceptStartToContinue);
INCLUDE_RODATA("asm/level2p/nonmatchings/main_loop", s_InsertController1);
INCLUDE_RODATA("asm/level2p/nonmatchings/main_loop", s_InsertController2);
INCLUDE_RODATA("asm/level2p/nonmatchings/main_loop", s_Continue);
INCLUDE_RODATA("asm/level2p/nonmatchings/main_loop", s_Quit);
INCLUDE_RODATA("asm/level2p/nonmatchings/main_loop", s_AreYouSure);
INCLUDE_RODATA("asm/level2p/nonmatchings/main_loop", s_Yes);
INCLUDE_RODATA("asm/level2p/nonmatchings/main_loop", s_No);

extern char s_Paused[];
extern char s_XToAcceptStartToContinue[];
extern char s_InsertController1[];
extern char s_InsertController2[];
extern char s_Continue[];
extern char s_Quit[];
extern char s_AreYouSure[];
extern char s_Yes[];
extern char s_No[];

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

/* Las vistas en las que sale un texto de la pausa. Con la pantalla propia (display.c), cada jugador ve la pausa entera
   en la suya: lo de la mitad de arriba y lo de la de abajo (0x78 más abajo). */
#ifdef PORT
#define PAUSE_VIEWS(m) (port_fullview() ? 3 : (m))
#else
#define PAUSE_VIEWS(m) (m)
#endif

/* Abre los dos paneles de la pausa. */
static inline void OpenWindows(void) {
    g_pPausePanel = Panel_Create(0, 0, 0x200, VIEW_H2(0xF0, 0x78), 1, 0x6D, 0x77, 0x52, 2, 0, 1);
    g_pPausePanel2 = Panel_Create(0, 0, 0x200, VIEW_H2(0xF0, 0x78), 1, 0x6D, 0x77, 0x52, 2, 0, 2);
}

/* Menú de pausa: título, avisos de mando desconectado y opciones (continuar / salir). */
static inline void DrawMain(void) {
    Text_Add(s_Paused, 0xDC, 0x1C, 0x80, 0x80, 0, 0, -1, TEXT_ID_PAUSE, PAUSE_VIEWS(1), 0);
    Text_Add(s_XToAcceptStartToContinue, 0x30, VIEW_H2(0x44 + 0x78, 0x44), 0x5E, 0x5E, 0x5E, 0, -1, TEXT_ID_PAUSE, PAUSE_VIEWS(2), 0);
    if (g_PadModeReset[0] != 0) {
        Text_Add(s_InsertController1, 0x1C, 0x3A, 0x64, 0x64, 0x64, 0, -1, TEXT_ID_PAUSE, PAUSE_VIEWS(1), 0);
        g_PausePadMsg = 1;
    }
    if (g_PadModeReset2[0] != 0) {
        Text_Add(s_InsertController2, 0x1C, VIEW_H2(0x26 + 0x78, 0x26), 0x64, 0x64, 0x64, 0, -1, TEXT_ID_PAUSE, PAUSE_VIEWS(2), 0);
        g_PausePadMsg2 = 1;
    }
    if (g_PauseResumeSel != 0) {
        Text_Add(s_Continue, 0x64, VIEW_H2(0x58 + 0x78, 0x58), 0x80, 0x40, 0x40, 0, -1, TEXT_ID_PAUSE, PAUSE_VIEWS(2), 0);
        Text_Add(s_Quit, 0x184, VIEW_H2(0x58 + 0x78, 0x58), 0x3F, 0x3F, 0x3F, 0, -1, TEXT_ID_PAUSE, PAUSE_VIEWS(2), 0);
    } else {
        Text_Add(s_Continue, 0x64, VIEW_H2(0x58 + 0x78, 0x58), 0x3F, 0x3F, 0x3F, 0, -1, TEXT_ID_PAUSE, PAUSE_VIEWS(2), 0);
        Text_Add(s_Quit, 0x184, VIEW_H2(0x58 + 0x78, 0x58), 0x80, 0x40, 0x40, 0, -1, TEXT_ID_PAUSE, PAUSE_VIEWS(2), 0);
    }
}

/* Confirmación de salida (sí / no). */
static inline void DrawConfirm(void) {
    Text_Add(s_Quit, 0xE8, 0x44, 0x80, 0x60, 0x14, 0, -1, TEXT_ID_PAUSE, PAUSE_VIEWS(1), 0);
    Text_Add(s_AreYouSure, 0xB2, 0x66, 0x80, 0x60, 0x14, 0, -1, TEXT_ID_PAUSE, PAUSE_VIEWS(1), 0);
    Text_Add(s_XToAcceptStartToContinue, 0x30, VIEW_H2(0x44 + 0x78, 0x44), 0x5E, 0x5E, 0x5E, 0, -1, TEXT_ID_PAUSE, PAUSE_VIEWS(2), 0);
    if (g_PauseNoSel != 0) {
        Text_Add(s_Yes, 0x136, VIEW_H2(0x10 + 0x78, 0x10), 0x3F, 0x3F, 0x3F, 0, -1, TEXT_ID_PAUSE, PAUSE_VIEWS(2), 0);
        Text_Add(s_No, 0xB2, VIEW_H2(0x10 + 0x78, 0x10), 0x80, 0x40, 0x40, 0, -1, TEXT_ID_PAUSE, PAUSE_VIEWS(2), 0);
    } else {
        Text_Add(s_Yes, 0x136, VIEW_H2(0x10 + 0x78, 0x10), 0x80, 0x40, 0x40, 0, -1, TEXT_ID_PAUSE, PAUSE_VIEWS(2), 0);
        Text_Add(s_No, 0xB2, VIEW_H2(0x10 + 0x78, 0x10), 0x3F, 0x3F, 0x3F, 0, -1, TEXT_ID_PAUSE, PAUSE_VIEWS(2), 0);
    }
}

#define PAD_PRESSED(pad, m) PadHistoryPressed(g_FrameSteps + 1, (pad), (m), 1, 0)

/* Izquierda/derecha (las opciones están en fila), en digital o, con mando analógico, con el eje lateral o el de giro. */
#define PAUSE_MOVED()                                                                   \
    (PAD_PRESSED(g_PausePad, PAD_LEFT) != 0 || PAD_PRESSED(g_PausePad, PAD_RIGHT) != 0 || \
     (g_PadAnalog[g_PausePad] != 0 && (Pause_StrafeEdge(g_PausePad) != 0 || Pause_YawEdge(g_PausePad) != 0)))

/* Pausa de la partida a dos: START o la desconexión de cualquiera de los dos mandos (g_PausePad). Devuelve 1 al salir. */
s32 Pause_Update(void) {
    s32 moved;

    if (ScreenFade_Find() == NULL && g_Paused == 0) {
        s32 dc = 0;
        s32 start = 0;

        if (g_PadModeReset2[0] != 0) {
            dc = 1;
            g_PausePad = 1;
        }
        if (PAD_PRESSED(1, PAD_START) != 0) {
            start = 1;
            g_PausePad = 1;
        }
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
            MuteVoices();
            OpenWindows();
            DrawMain();
        }
    }
    if (g_Paused == 0) {
        return 0;
    }
    if (g_PauseConfirm != 0) {
        /* Confirmación de salida. */
        if (g_PauseConfirmShown == 0) {
            g_PauseConfirmShown = 1;
            Panel_Free(g_pPausePanel2);
            Panel_Free(g_pPausePanel);
            Text_RemoveById(TEXT_ID_PAUSE);
            OpenWindows();
            DrawConfirm();
        } else {
            s32 moved_2;

            if (PAD_PRESSED(g_PausePad, PAD_CROSS) != 0 || g_PauseKeyHeld != 0) {
                g_PauseKeyHeld = 1;
                if (g_PauseKeySound == 0) {
                    Sound_Play(0, SND0_CLICK, g_pPlayerObj, 0x20000, 0, 0x8000, 0, 0, 0, 0, 0);
                    g_PauseKeySound = 1;
                }
                if (!(g_PadButtons[g_PausePad] & PAD_CROSS)) {
                    g_PauseKeySound = 0;
                    if (g_PauseNoSel == 0) {
                        g_PauseConfirmShown = 0;
                        Panel_Free(g_pPausePanel2);
                        Panel_Free(g_pPausePanel);
                        Text_RemoveById(TEXT_ID_PAUSE);
                        PauseSprites_Reset();
                        g_LevelFlags |= LVL_QUIT | LVL_EXIT_MENU;
                        return 1;
                    }
                    g_PauseKeyHeld = 0;
                    goto resume;
                }
                return 0;
            }
            moved_2 = 0;
            if (PAUSE_MOVED()) {
                moved_2 = 1;
            }
            if (moved_2 != 0) {
                Sound_Play(0, SND0_PAUSE_MOVE, g_pPlayerObj, 0x10000, 0, 0x10000, 0, 0, 0, 0, 0);
                g_PauseNoSel ^= 1;
                Panel_Free(g_pPausePanel);
                Panel_Free(g_pPausePanel2);
                Text_RemoveById(TEXT_ID_PAUSE);
                OpenWindows();
                DrawConfirm();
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
    moved = 0;
    if (PAUSE_MOVED()) {
        moved = 1;
    }
    if (moved != 0) {
        Sound_Play(0, SND0_PAUSE_MOVE, g_pPlayerObj, 0x10000, 0, 0x10000, 0, 0, 0, 0, 0);
        g_PauseResumeSel ^= 1;
        Panel_Free(g_pPausePanel2);
        Panel_Free(g_pPausePanel);
        Text_RemoveById(TEXT_ID_PAUSE);
        MuteVoices();
        OpenWindows();
        DrawMain();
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
    /* Un mando se ha conectado o desconectado: redibuja. */
    if (g_PadModeReset[0] != g_PausePadMsg || g_PadModeReset2[0] != g_PausePadMsg2) {
        Panel_Free(g_pPausePanel2);
        Panel_Free(g_pPausePanel);
        Text_RemoveById(TEXT_ID_PAUSE);
        MuteVoices();
        OpenWindows();
        DrawMain();
    }
    if (g_PadModeReset[0] == 0) {
        g_PausePadMsg = 0;
    }
    if (g_PadModeReset2[0] == 0) {
        g_PausePadMsg2 = 0;
    }
    return 0;

resume:
    /* Continuar: cierra el menú y restaura las voces. */
    Panel_Free(g_pPausePanel2);
    g_PauseConfirmShown = 0;
    Panel_Free(g_pPausePanel);
    Text_RemoveById(TEXT_ID_PAUSE);
    g_PauseConfirm = 0;
    g_Paused = 0;
    g_PauseKeyHeld = 0;
    g_PauseStrafePrev = 0;
    g_PauseYawPrev = 0;
    if (g_PauseVoicesMuted != 0) {
        s32 i;

        for (i = 0; i < 0x18; i++) {
            SpuSetVoiceVolume(i, g_PauseVoiceVol[i].l, g_PauseVoiceVol[i].r);
            SpuSetVoicePitch(i, g_PauseVoicePitch[i]);
        }
        g_PauseVoicesMuted = 0;
    }
    if (g_PauseStreams != 0) {
        g_PauseStreams = 0;
    }
    return 0;
}

#ifdef PORT
#include "port_step.h"
#endif

/* Bucle del nivel, carga, vida nueva, MainLoop o pausa cada fotograma, hasta salir. */
void Level_Run(void) {
#ifdef PORT
    /* En el PC el bucle lo lleva el motor (port_step.h); con MOH_STEP=0, el de siempre (para comparar los dos). */
    if (port_step_enabled()) {
        if (LevelRun_Check(0x1E) != 0) {
            port_level_loop(Level2P_Step, __builtin_frame_address(0));
        } else {
            LevelNoRun_Stub();
        }
        return;
    }
#endif
    if (LevelRun_Check(0x1E) != 0) {
        /* Los mismos tres bucles que en LEVEL (nivel, carga y vidas), sin barra de carga y con el anuncio del
           comienzo de la partida tras cargar. */
        while (!(g_LevelFlags & LVL_EXITS)) {
            while (!(g_LevelFlags & (LVL_EXITS | LVL_RELOAD))) {
                InitLevel();
                FrameEnd_Stub();
                AnnounceMatchStart();
                while (!(g_LevelFlags & (LVL_EXITS | LVL_WON))) {
                    if (g_LevelFlags & LVL_RESPAWN) {
                        Level_Respawn();
                    } else {
                        InitNewLife();
                    }
                    while (!(g_LevelFlags & (LVL_EXITS | LVL_RESPAWN | LVL_WON))) {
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

INCLUDE_RODATA("asm/level2p/nonmatchings/main_loop", s_EnteringMain);

/* ¿Está activo el truco `bit` (GameOpts.cheatsOn)? */
static __inline__ s32 inl_Cheat(s32 bit) {
    return g_GameOpts.cheatsOn & bit;
}

/* Entrada del overlay: arranca el sistema y repite niveles hasta que se pide salir (g_LevelFlags 0x20). */
s32 level2p_entry(void) {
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
    rc[0] = 0x8E;
    rc[1] = 0xCF;
    rc[2] = 0x3C;
    rc[3] = 6;
    ClearImage(rc, g_LoadBarR, g_LoadBarG, g_LoadBarB);
    VSyncCallback(Frame_VSyncCallback);
    while (!(g_LevelFlags & LVL_QUIT)) {
        InitDisplay((&g_DrawCtx), g_ScreenW, g_ScreenH, 0x190);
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

/* Las imágenes de fin de nivel que carga Level_ShowEndScreen. */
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

INCLUDE_RODATA("asm/level2p/nonmatchings/main_loop", s_VictoryTim);
INCLUDE_RODATA("asm/level2p/nonmatchings/main_loop", s_SuccessTim);
INCLUDE_RODATA("asm/level2p/nonmatchings/main_loop", s_FailureTim);
INCLUDE_RODATA("asm/level2p/nonmatchings/main_loop", s_ReturnTim);
INCLUDE_RODATA("asm/level2p/nonmatchings/main_loop", s_NameScoreFmt);
INCLUDE_RODATA("asm/level2p/nonmatchings/main_loop", s_PressSelectToExit);

extern char s_NameScoreFmt[];
extern char s_PressSelectToExit[];

/* Fin de partida, pone el marcador de los dos jugadores en pantalla (una sola vez). */
void Match_ShowResults(void) {
    PlayerCtl *ctl;
    PlayerCtl *c2;

    if (g_MatchOver != 0) {
        return;
    }
    ctl = g_pPlayerObj->ctl;
    c2 = g_pPlayerObj2->ctl;
    Player_HideScore(g_pPlayerObj, ctl);
    Player_HideScore(g_pPlayerObj2, c2);
    sprintf(g_ResultText1, s_NameScoreFmt, Match_CharacterName(ctl->pad), ctl->kills);
    Text_Add(g_ResultText1, 0xAD, VIEW_H2(0x64, 0x28), 0x80, 0x80, 0x20, 0, -1, TEXT_ID_NONE, 1 << ctl->pad, 0);
    sprintf(g_ResultExit1, s_PressSelectToExit);
    Text_Add(g_ResultExit1, 0x87, VIEW_H2(0x8C, 0x50), 0x80, 0x80, 0x20, 0, -1, TEXT_ID_NONE, 1 << ctl->pad, 0);
    sprintf(g_ResultText2, s_NameScoreFmt, Match_CharacterName(c2->pad), c2->kills);
    Text_Add(g_ResultText2, 0xAD, VIEW_H2(0x64, 0x28), 0x80, 0x80, 0x20, 0, -1, TEXT_ID_NONE, 1 << c2->pad, 0);
    sprintf(g_ResultExit2, s_PressSelectToExit);
    Text_Add(g_ResultExit2, 0x87, VIEW_H2(0x8C, 0x50), 0x80, 0x80, 0x20, 0, -1, TEXT_ID_NONE, 1 << c2->pad, 0);
    AnnounceLeader();
    g_MatchOver = 1;
}

/* Pide salir del nivel (bit 0x40 de g_LevelFlags). */
void Match_End(void) {
    g_LevelFlags |= LVL_EXIT_MENU;
}

ASM_PAD(1);
