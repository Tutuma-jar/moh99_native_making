/* Entrada del shell, opciones y lanzamiento de la partida. */
#include "game.h"

s32 DsClose();
s32 DsInit();
s32 PadInitDirect();
s32 PadStartCom();
s32 PadStopCom();
s32 srand();
void Shell_Init(void);
void Opts_SetDefaults(void);
void Shell_Exit(void);
void Shell_ShowStill(s32 stillStep);
void Still_DrawFrame(StillState *still);
extern s32 g_MultExitReason;
extern u8 g_ScreenColorR;
extern u8 g_ScreenColorG;
extern u8 g_ScreenColorB;
extern u8 g_LoadBarR;
extern u8 g_LoadBarG;
extern u8 g_LoadBarB;
extern RECT k_ShellInit_Rect;
extern s32 g_StillLoad;
extern u8 g_StillColorR;
extern u8 g_StillColorG;
extern u8 g_StillColorB;
extern u8 g_LoadColorR;
extern u8 g_LoadColorG;
extern u8 g_LoadColorB;
extern s32 g_ShellFrame;
extern u8 g_StillShown;
extern u8 g_ShellUnused2;
extern u8 g_ShellUnused3;
extern u8 g_ShellUnused4;
extern s32 g_ShellUnused6;
extern u8 g_ShellUnused5;
extern s32 g_StillStep;

/* Empieza un fotograma: cambia de búfer y borra sus tablas de ordenación. */
static inline void Gfx_BeginFrame(void) {
    g_Gfx.bufIdx = g_Gfx.bufIdx == 0;
    if (g_Gfx.bufIdx != 0) {
        g_Gfx.cur = &g_Gfx.buf[1];
    } else {
        g_Gfx.cur = &g_Gfx.buf[0];
    }
    ClearOTagR(g_Gfx.cur->ot, 0x600);
    if (g_Gfx.hasOtBack != 0 && g_Gfx.cur->otBack != NULL) {
        ClearOTagR(g_Gfx.cur->otBack, 0x600);
    }
}

/* Acaba un fotograma: espera a la GPU, sube las cargas pendientes a VRAM y dibuja el búfer. */
static inline void Gfx_EndFrame(void) {
    DrawBuf *buf;
    GfxUpload *uploads;
    s32 i;

    buf = g_Gfx.cur;
    g_Gfx.drawSync = DrawSync(0);
    if (g_Gfx.uploadOn != 0) {
        uploads = g_Gfx.uploads;
        i = 0;
        while (i < g_Gfx.uploadCount) {
            LoadImage(uploads, uploads->data);
            i++;
            uploads++;
        }
        g_Gfx.uploadCount = 0;
    }
    g_Gfx.vsync = VSync(2);
    PutDispEnv(&buf->disp);
    PutDrawEnv(buf);
    DrawOTag(buf->ot + 0x5FF);
}

/* Punto de entrada del overlay: inicia la shell y da vueltas al bucle de menús (dibujo, entrada y órdenes de la
 * pantalla actual) hasta que una pantalla lanza el juego (g_ShellDone); entonces Shell_Exit libera la shell y traza
 * por printf las opciones, que ya están en g_GameOpts (memoria del SLUS). */
s32 shell_entry(void) {
    if (g_ShowLegal != 0) {
        g_StillLoad = 0;
    }
    Shell_Init();
    g_ShellUnused2 = 0;
    g_ShellUnused3 = 0;
    g_ShellUnused4 = 0;
    g_ShellDone = 0;
    g_ShellUnused5 = 1;
    g_ShellUnused6 = 0;
    while (1) {
        Gfx_BeginFrame();
        Pad_Update();
        g_ModelFacesCulled = 0;
        g_ModelFacesTotal = 0;
        g_ShellFrame++;
        if (g_ShellDone != 0) {
            break;
        }
        if (Menu_RunFrame() == 1) {
            break;
        }
        Gfx_EndFrame();
    }
    Shell_Exit();
    return 0;
}

INCLUDE_RODATA("asm/shell/nonmatchings/shell_main", k_ShellInit_Rect);
INCLUDE_RODATA("asm/shell/nonmatchings/shell_main", s_ShellInit_Rsc1);
INCLUDE_RODATA("asm/shell/nonmatchings/shell_main", s_ShellInit_Rsc2);
INCLUDE_RODATA("asm/shell/nonmatchings/shell_main", s_ShellInit_Vab);
INCLUDE_RODATA("asm/shell/nonmatchings/shell_main", s_ShellInit_Item1);
INCLUDE_RODATA("asm/shell/nonmatchings/shell_main", s_ShellInit_Fmt);
INCLUDE_RODATA("asm/shell/nonmatchings/shell_main", s_ShellInit_Item2);
INCLUDE_RODATA("asm/shell/nonmatchings/shell_main", s_ShellInit_PmEvalId);
INCLUDE_RODATA("asm/shell/nonmatchings/shell_main", s_ShellInit_PlayId);
INCLUDE_RODATA("asm/shell/nonmatchings/shell_main", s_ShellInit_TitleId);

extern char s_ShellInit_Rsc1[];
extern char s_ShellInit_Rsc2[];
extern char s_ShellInit_Vab[];
extern char s_ShellInit_Item1[];
extern char s_ShellInit_Fmt[];
extern char s_ShellInit_Item2[];
extern char s_ShellInit_PmEvalId[];
extern char s_ShellInit_PlayId[];
extern char s_ShellInit_TitleId[];

/* Avanza la barra de la pantalla de carga (en el arranque, con el aviso legal, no hay barra). */
static inline void Shell_StepBar(void) {
    if (g_ShowLegal == 0) {
        Shell_ShowStill(4);
    }
}

/* Arranque de la shell. Memoria, gráficos, tarjeta, mandos, CD, sonido, recursos globales y todas las pantallas (tabla
   de creadoras); elige la pantalla de entrada, deja el búfer de archivos en 0x83400 y quita la imagen fija de carga. */
void Shell_Init(void) {
    RECT rc;
    char buf[16];
    char name[0x40];
    s32 n;
    s32 i;
    s32 j;
    VabHdr *snd;

    g_StillColorR = g_ScreenColorR;
    g_StillColorG = g_ScreenColorG;
    g_StillColorB = g_ScreenColorB;
    /* En el primer arranque (g_ShowLegal) la pantalla se borra y se ve la imagen legal mientras carga; al volver de
       un nivel, la última imagen se copia a los dos búferes. */
    if (g_ShowLegal != 0) {
        setWH(&rc, 0x400, 0x200);
        rc.x = 0;
        rc.y = 0;
        ClearImage(&rc, 0, 0, 0);
        DrawSync(0);
    }
    Mem_InitPool(0x57800);
    File_AllocBuffer(0x96000);
    Gfx_Init(0, 0);
    Gfx_SetMode(2, 1, 0, 0, 0);
    if (g_ShowLegal != 0) {
        setWH(&rc, 0x400, 0x200);
        rc.x = 0;
        rc.y = 0;
        ClearImage(&rc, 0, 0, 0);
        DrawSync(0);
        Card_Init();
        PadInitDirect(g_PadBuf0, g_PadBuf1);
        PadStartCom();
        memset(g_PadBtn1, 0, 0x88);
        memset(g_PadBtn2, 0, 0x88);
        DsInit();
        Shell_ShowStill(0);
    } else {
        Card_Init();
        PadInitDirect(g_PadBuf0, g_PadBuf1);
        PadStartCom();
        memset(g_PadBtn1, 0, 0x88);
        memset(g_PadBtn2, 0, 0x88);
        DsInit();
        if (g_ShowLegal == 0) {
            rc = k_ShellInit_Rect;
            MoveImage(&rc, 0x200, 0);
            MoveImage(&rc, 0, 0xF0);
            DrawSync(0);
        }
    }
    /* Sonido con los valores de partida, recursos globales (GLOBAL) y banco de efectos. */
    g_pMovieFrame = 0;
    Movie_ResetAudio();
    g_Snd.cdMode = 0x6E;
    g_Snd.sfxMode = 0x6E;
    g_Snd.stereoInit = 1;
    g_Snd.unused4 = 0x20;
    g_Snd.sfxVol = 0x20;
    g_Snd.stereo = 1;
    g_Snd.mute = 0;
    g_Snd.masterVol = 0x6E;
    for (i = 0; i < 16; i++) {
        g_BankSlotFree[i] = 1;
    }
    for (j = 0; j < 24; j++) {
        g_VoiceMuted[j] = 0;
    }
    Snd_Init();
    srand(g_TitleCount);
    memset(buf, 0, sizeof(buf));
    memset(&rc, 0, sizeof(rc));
    View_Set((VECTOR *) buf, (SVECTOR *) &rc);
    g_pGlobalRsc = Rsc_Load(s_ShellInit_Rsc1, 0, 1);
    Shell_StepBar();
    g_pGlobalRsc2 = Rsc_Load(s_ShellInit_Rsc2, 0, 0);
    Shell_StepBar();
    if (g_ShowLegal != 0) {
        Opts_SetDefaults();
    } else {
        g_MovieAfterMission = 0;
        g_MovieFromTitle = 0;
        g_ShellUnused1 = 0;
        g_MovieFromGallery = 0;
        g_MovieReturn = 0;
    }
    snd = Rsc_Find(g_pGlobalRsc, s_ShellInit_Vab, &n);
    Shell_StepBar();
    g_pSfxBank = Sfx_LoadBank(snd);
    Snd_ApplyOptions();
    Shell_StepBar();
    Snd_ApplyOptions();
    /* Todas las pantallas de menú, con el reservador de la shell encendido. */
    g_MemPoolOn = 1;
    MovieMenu_Create();
    TitleMenu_Create();
    DevMenu_Create();
    GalleryMenu_Create();
    WarMenu_Create();
    PlayMenu_Create();
    UniformMenu_Create();
    OptionMenu_Create();
    BriefMenu_Create();
    EnigmaMenu_Create();
    CtrlMenu_Create();
    ConfigMenu_Create();
    MissionMenu_Create();
    CalibMenu_Create();
    AudioMenu_Create();
    Shell_StepBar();
    VideoMenu_Create();
    SecretMenu_Create();
    MultOptMenu_Create();
    PNameMenu_Create();
    SaveMenu_Create();
    MedalsMenu_Create();
    EvalMenu_Create();
    CommendMenu_Create();
    LoadMenu_Create();
    PmEvalMenu_Create();
    PostMisMenu_Create();
    SlideMenu_Create();
    DwiEmpMenu_Create();
    g_MemPoolOn = 0;
    Shell_StepBar();
    Menu_ResolveLinks();
    Shell_StepBar();
    /* Pantalla de entrada: tras el arranque, la película de EA (`m_movie_ea`); al volver de una misión ganada o
       acabada, la película de la misión (`m_movie_gN`) si se superó su último nivel, `m_movie_g7` tras superar el
       segundo de la misión de índice 7, y si no la evaluación (`m_pmeval`, también al volver del menú de pruebas,
       LAUNCH_3); de dos jugadores, la de jugar (`m_play`); si no, el título. */
    if (g_ShowLegal != 0) {
        SetCurMenu(FindMenuByName(s_ShellInit_Item1));
    } else if (g_LaunchMode == LAUNCH_MISSION && (g_LevelExitReason == REASON_WON ||
                                                  g_LevelExitReason == REASON_ENDED)) {
        if (g_LevelResult.complete != 0 && g_LaunchLevel + 1 >= g_Missions[g_LaunchMission].levelCount) {
            memset(name, 0, sizeof(name));
            sprintf(name, s_ShellInit_Fmt, g_LaunchMission + 1);
            SetCurMenu(FindMenuByName(name));
            g_MovieAfterMission = 1;
        } else if (g_LevelResult.complete != 0 && g_LaunchLevel == 1 && g_LaunchMission == 7) {
            SetCurMenu(FindMenuByName(s_ShellInit_Item2));
            g_MovieAfterMission = 1;
        } else {
            SetCurMenu(FindMenuByName(s_ShellInit_PmEvalId));
        }
    } else if (g_LaunchMode == LAUNCH_3 && (g_LevelExitReason == REASON_WON || g_LevelExitReason == REASON_ENDED)) {
        SetCurMenu(FindMenuByName(s_ShellInit_PmEvalId));
    } else if (g_LaunchMode == LAUNCH_MULTI) {
        g_LevelExitReason = g_MultExitReason;
        SetCurMenu(FindMenuByName(s_ShellInit_PlayId));
    } else {
        SetCurMenu(FindMenuByName(s_ShellInit_TitleId));
    }
    /* Búfer de archivos más pequeño y, tras el arranque, partida nueva y fuera la imagen legal. */
    g_pGlobalRsc = 0;
    File_FreeBuffer();
    File_AllocBuffer(0x83400);
    if (g_ShowLegal != 0) {
        Opts_NewGame();
    }
    Shell_StepBar();
    if (g_ShowLegal != 0) {
        g_ShowLegal = 0;
        TexList_Free(g_Still.texLeft);
        TexList_Free(g_Still.texRight);
        g_Still.texRight = 0;
        g_Still.texLeft = 0;
    } else {
        if (g_StillLoad != 0) {
            TexList_Free(g_Still.texLeft);
            TexList_Free(g_Still.texRight);
            g_Still.texRight = 0;
            g_Still.texLeft = 0;
        }
        Shell_StepBar();
    }
    g_Still.first = 0;
    Shell_ShowStill(1);
}

extern char s_OptsSetDefaults_Fmt1[];
extern char s_OptsSetDefaults_Fmt2[];
extern char s_OptsSetDefaults_Fmt3[];

/* Pone las opciones del juego a sus valores por defecto. */
void Opts_SetDefaults(void) {
    s32 n;

    /* Volumen de música y de efectos a 4 (los efectos van de 0 a 6), 5 vidas, mando analógico con vibración y
       apuntado automático para los dos jugadores, y la calibración de los cuatro sticks reiniciada. */
    memset(&g_GameOpts, 0, 0x780);
    n = 4;
    g_GameOpts.musicVolume = n;
    g_GameOpts.lives = 5;
    g_GameOpts.sfxStatus = 0;
    g_GameOpts.sfxVolume = n;
    g_GameOpts.level = 0;
    g_GameOpts.mission = 0;
    g_GameOpts.level = 0;
    g_GameOpts.p1DualShock = 1;
    g_GameOpts.p2DualShock = 1;
    g_GameOpts.p1Vibration = 1;
    g_GameOpts.p1AutoAim = 1;
    g_GameOpts.p1InvertY = 0;
    g_GameOpts.p1FastAim = 0;
    g_GameOpts.p1ZoomAim = 0;
    g_GameOpts.p2Vibration = 1;
    g_GameOpts.p2AutoAim = 1;
    g_GameOpts.p2InvertY = 0;
    g_GameOpts.p2FastAim = 0;
    g_GameOpts.p2ZoomAim = 0;
    g_GameOpts.p1Config = 1;
    g_GameOpts.p2Config = 1;
    g_CurPlayer = 0;
    g_CalibStick = 0;
    Calib_ResetRange();
    g_CalibStick = 1;
    Calib_ResetRange();
    g_CurPlayer = 1;
    g_CalibStick = 0;
    Calib_ResetRange();
    g_CalibStick = 1;
    Calib_ResetRange();
    g_CurPlayer = 0;
    g_CalibStick = 0;
    /* El nombre por defecto, las dos firmas y el estado de la shell desde cero. */
    sprintf(g_GameOpts.name, s_OptsSetDefaults_Fmt1);
    sprintf(g_GameOpts.magic, s_OptsSetDefaults_Fmt2, s_OptsSetDefaults_Fmt3);
    sprintf(g_GameOpts.magicEnd, s_OptsSetDefaults_Fmt2, s_OptsSetDefaults_Fmt3);
    g_MovieAfterMission = 0;
    g_MovieFromTitle = 0;
    g_LevelExitReason = n; /* REASON_TITLE: el mismo 4 de los volúmenes */
    g_LaunchMode = LAUNCH_NONE;
    g_ShellUnused1 = 0;
    g_MovieFromGallery = 0;
    g_MovieReturn = 0;
    g_PlayerNamed = 0;
}

/* Rellena la tabla de misiones (g_Missions), con el índice de su registro de progreso (`slot`: 0 a 4 y 6 a 8, el 5 no
   se usa) y su número de niveles, y vuelve a la misión 0 (GameOpts.curMission). */
void MisTbl_Init(void) {
    g_GameOpts.curMission = 0;
    memset(g_Missions, 0, sizeof(g_Missions));
    g_Missions[0].slot = 0;
    g_Missions[0].levelCount = 3;
    g_Missions[1].slot = 1;
    g_Missions[1].levelCount = 4;
    g_Missions[2].slot = 2;
    g_Missions[2].levelCount = 4;
    g_Missions[3].slot = 3;
    g_Missions[3].levelCount = 3;
    g_Missions[4].slot = 4;
    g_Missions[4].levelCount = 4;
    g_Missions[5].slot = 6;
    g_Missions[5].levelCount = 3;
    g_Missions[6].slot = 7;
    g_Missions[6].levelCount = 3;
    g_Missions[7].slot = 8;
    g_Missions[7].levelCount = 3;
}

INCLUDE_RODATA("asm/shell/nonmatchings/shell_main", s_OptsSetDefaults_Fmt1);
INCLUDE_RODATA("asm/shell/nonmatchings/shell_main", s_OptsSetDefaults_Fmt2);
INCLUDE_RODATA("asm/shell/nonmatchings/shell_main", s_OptsSetDefaults_Fmt3);
INCLUDE_RODATA("asm/shell/nonmatchings/shell_main", s_ShellExit_Msg1);
INCLUDE_RODATA("asm/shell/nonmatchings/shell_main", s_ShellExit_Msg2);
INCLUDE_RODATA("asm/shell/nonmatchings/shell_main", s_ShellExit_Msg3);
INCLUDE_RODATA("asm/shell/nonmatchings/shell_main", s_ShellExit_Msg4);
INCLUDE_RODATA("asm/shell/nonmatchings/shell_main", s_ShellExit_Msg5);
INCLUDE_RODATA("asm/shell/nonmatchings/shell_main", s_ShellExit_Msg6);
INCLUDE_RODATA("asm/shell/nonmatchings/shell_main", s_ShellExit_Msg7);
INCLUDE_RODATA("asm/shell/nonmatchings/shell_main", s_ShellExit_Msg8);
INCLUDE_RODATA("asm/shell/nonmatchings/shell_main", s_ShellExit_Msg9);
INCLUDE_RODATA("asm/shell/nonmatchings/shell_main", s_ShellExit_Msg10);
INCLUDE_RODATA("asm/shell/nonmatchings/shell_main", s_ShellExit_Msg11);
INCLUDE_RODATA("asm/shell/nonmatchings/shell_main", s_ShellExit_Msg12);
INCLUDE_RODATA("asm/shell/nonmatchings/shell_main", s_ShellExit_Msg13);
INCLUDE_RODATA("asm/shell/nonmatchings/shell_main", s_ShellExit_Msg14);
INCLUDE_RODATA("asm/shell/nonmatchings/shell_main", s_ShellExit_Msg15);
INCLUDE_RODATA("asm/shell/nonmatchings/shell_main", s_ShellExit_Msg16);
INCLUDE_RODATA("asm/shell/nonmatchings/shell_main", s_ShellExit_Msg17);
INCLUDE_RODATA("asm/shell/nonmatchings/shell_main", s_ShellExit_Msg18);
INCLUDE_RODATA("asm/shell/nonmatchings/shell_main", s_ShellExit_Msg19);
INCLUDE_RODATA("asm/shell/nonmatchings/shell_main", s_ShellExit_Msg20);
INCLUDE_RODATA("asm/shell/nonmatchings/shell_main", s_ShellExit_Msg21);
INCLUDE_RODATA("asm/shell/nonmatchings/shell_main", s_ShellExit_Msg22);
INCLUDE_RODATA("asm/shell/nonmatchings/shell_main", s_ShellExit_Msg23);
INCLUDE_RODATA("asm/shell/nonmatchings/shell_main", s_ShellExit_Msg24);
INCLUDE_RODATA("asm/shell/nonmatchings/shell_main", s_ShellExit_Msg25);
INCLUDE_RODATA("asm/shell/nonmatchings/shell_main", s_ShellExit_Msg26);
INCLUDE_RODATA("asm/shell/nonmatchings/shell_main", s_ShellExit_Msg27);
INCLUDE_RODATA("asm/shell/nonmatchings/shell_main", s_ShellExit_Msg28);
INCLUDE_RODATA("asm/shell/nonmatchings/shell_main", s_ShellExit_Msg29);
INCLUDE_RODATA("asm/shell/nonmatchings/shell_main", s_ShellExit_Msg30);
INCLUDE_RODATA("asm/shell/nonmatchings/shell_main", s_ShellExit_Msg31);
INCLUDE_RODATA("asm/shell/nonmatchings/shell_main", s_ShellExit_Msg32);
INCLUDE_RODATA("asm/shell/nonmatchings/shell_main", s_ShellExit_Msg33);
INCLUDE_RODATA("asm/shell/nonmatchings/shell_main", s_ShellExit_Msg34);
INCLUDE_RODATA("asm/shell/nonmatchings/shell_main", s_ShellExit_Msg35);
INCLUDE_RODATA("asm/shell/nonmatchings/shell_main", s_ShellExit_Msg36);
INCLUDE_RODATA("asm/shell/nonmatchings/shell_main", s_ShellExit_Msg37);
INCLUDE_RODATA("asm/shell/nonmatchings/shell_main", s_ShellExit_Msg38);
INCLUDE_RODATA("asm/shell/nonmatchings/shell_main", s_ShellExit_Msg39);
INCLUDE_RODATA("asm/shell/nonmatchings/shell_main", s_ShellExit_Msg40);
INCLUDE_RODATA("asm/shell/nonmatchings/shell_main", s_ShellExit_Msg41);
INCLUDE_RODATA("asm/shell/nonmatchings/shell_main", s_ShellExit_Msg42);
INCLUDE_RODATA("asm/shell/nonmatchings/shell_main", s_ShellExit_Msg43);
INCLUDE_RODATA("asm/shell/nonmatchings/shell_main", s_ShellExit_Msg44);
INCLUDE_RODATA("asm/shell/nonmatchings/shell_main", s_ShellExit_Msg45);

extern char s_ShellExit_Msg1[];
extern char s_ShellExit_Msg2[];
extern char s_ShellExit_Msg3[];
extern char s_ShellExit_Msg4[];
extern char s_ShellExit_Msg5[];
extern char s_ShellExit_Msg6[];
extern char s_ShellExit_Msg7[];
extern char s_ShellExit_Msg8[];
extern char s_ShellExit_Msg9[];
extern char s_ShellExit_Msg10[];
extern char s_ShellExit_Msg11[];
extern char s_ShellExit_Msg12[];
extern char s_ShellExit_Msg13[];
extern char s_ShellExit_Msg14[];
extern char s_ShellExit_Msg15[];
extern char s_ShellExit_Msg16[];
extern char s_ShellExit_Msg17[];
extern char s_ShellExit_Msg18[];
extern char s_ShellExit_Msg19[];
extern char s_ShellExit_Msg20[];
extern char s_ShellExit_Msg21[];
extern char s_ShellExit_Msg22[];
extern char s_ShellExit_Msg23[];
extern char s_ShellExit_Msg24[];
extern char s_ShellExit_Msg25[];
extern char s_ShellExit_Msg26[];
extern char s_ShellExit_Msg27[];
extern char s_ShellExit_Msg28[];
extern char s_ShellExit_Msg29[];
extern char s_ShellExit_Msg30[];
extern char s_ShellExit_Msg31[];
extern char s_ShellExit_Msg32[];
extern char s_ShellExit_Msg33[];
extern char s_ShellExit_Msg34[];
extern char s_ShellExit_Msg35[];
extern char s_ShellExit_Msg36[];
extern char s_ShellExit_Msg37[];
extern char s_ShellExit_Msg38[];
extern char s_ShellExit_Msg39[];
extern char s_ShellExit_Msg40[];
extern char s_ShellExit_Msg41[];
extern char s_ShellExit_Msg42[];
extern char s_ShellExit_Msg43[];
extern char s_ShellExit_Msg44[];
extern char s_ShellExit_Msg45[];

/* Salida de la shell hacia el juego. Libera pantallas, recursos, sonido y mandos y vuelca las opciones elegidas por printf. */
void Shell_Exit(void) {
    RECT r;
    GameOpts *opts;

    /* El color de la barra de carga (la de la shell y la de LEVEL): más oscuro para el primer nivel de una misión y para multijugador. */
    if (g_GameOpts.level == 0 || g_LaunchMode == LAUNCH_MULTI) {
        g_LoadBarR = g_LoadColorR = 0x98;
        g_LoadBarG = g_LoadColorG = 0x50;
        g_LoadBarB = g_LoadColorB = 0x20;
    } else {
        g_LoadBarR = g_LoadColorR = 0xE5;
        g_LoadBarG = g_LoadColorG = 0x8A;
        g_LoadBarB = g_LoadColorB = 0x41;
    }
    /* VRAM en negro y todo lo de la shell liberado (pantallas, sonido, mandos, tarjeta, vídeo, memoria), con la
       imagen fija de carga entre medias. */
    setWH(&r, 0x400, 0x200);
    r.x = 0;
    r.y = 0;
    ClearImage(&r, 0, 0, 0);
    DrawSync(0);
    g_Still.first = 0;
    g_Still.barW = 0x18;
    TexList_Free(g_Still.texLeft);
    TexList_Free(g_Still.texRight);
    g_Still.texRight = 0;
    g_Still.texLeft = 0;
    Shell_ShowStill(0);
    Sfx_CloseBank((s16 *) g_pSfxBank);
    Snd_FreeBuffers();
    Rsc_Free(g_pGlobalRsc2);
    Shell_ShowStill(3);
    Menu_FreeAll();
    Snd_Shutdown();
    PadStopCom();
    Card_Shutdown();
    DsClose();
    Shell_ShowStill(3);
    TexList_Free(g_Still.texLeft);
    g_Still.texLeft = 0;
    TexList_Free(g_Still.texRight);
    g_Still.texRight = 0;
    Gfx_Shutdown(0);
    File_FreeBuffer();
    opts = &g_GameOpts;
    Mem_FreePool();
    /* Traza de las opciones con que se arranca el nivel. */
    printf(s_ShellExit_Msg1);
    printf(s_ShellExit_Msg2);
    printf(s_ShellExit_Msg3, opts->playerMode);
    printf(s_ShellExit_Msg4, opts->difficulty);
    printf(s_ShellExit_Msg5, opts->musicVolume);
    printf(s_ShellExit_Msg6, opts->sfxStatus);
    printf(s_ShellExit_Msg7, opts->sfxVolume);
    printf(s_ShellExit_Msg8, opts->mission);
    printf(s_ShellExit_Msg9, opts->level);
    printf(s_ShellExit_Msg10, opts->lives);
    printf(s_ShellExit_Msg11, opts->p1InvertY);
    printf(s_ShellExit_Msg12, opts->p1AutoAim);
    printf(s_ShellExit_Msg13, opts->p1Vibration);
    printf(s_ShellExit_Msg14, opts->p2InvertY);
    printf(s_ShellExit_Msg15, opts->p2AutoAim);
    printf(s_ShellExit_Msg16, opts->p2Vibration);
    printf(s_ShellExit_Msg17, opts->curPlayer);
    printf(s_ShellExit_Msg18, opts->p1Config);
    printf(s_ShellExit_Msg19, opts->p2Config);
    printf(s_ShellExit_Msg20, opts->p1DualShock);
    printf(s_ShellExit_Msg21, opts->p1Pad1CenterX);
    printf(s_ShellExit_Msg22, opts->p1Pad1CenterY);
    printf(s_ShellExit_Msg23, opts->p1Pad1MinX);
    printf(s_ShellExit_Msg24, opts->p1Pad1MinY);
    printf(s_ShellExit_Msg25, opts->p1Pad1MaxX);
    printf(s_ShellExit_Msg26, opts->p1Pad1MaxY);
    printf(s_ShellExit_Msg27, opts->p1Pad2CenterX);
    printf(s_ShellExit_Msg28, opts->p1Pad2CenterY);
    printf(s_ShellExit_Msg29, opts->p1Pad2MinX);
    printf(s_ShellExit_Msg30, opts->p1Pad2MinY);
    printf(s_ShellExit_Msg31, opts->p1Pad2MaxX);
    printf(s_ShellExit_Msg32, opts->p1Pad2MaxY);
    printf(s_ShellExit_Msg33, opts->p2DualShock);
    printf(s_ShellExit_Msg34, opts->p2Pad1CenterX);
    printf(s_ShellExit_Msg35, opts->p2Pad1CenterY);
    printf(s_ShellExit_Msg36, opts->p2Pad1MinX);
    printf(s_ShellExit_Msg37, opts->p2Pad1MinY);
    printf(s_ShellExit_Msg38, opts->p2Pad1MaxX);
    printf(s_ShellExit_Msg39, opts->p2Pad1MaxY);
    printf(s_ShellExit_Msg40, opts->p2Pad2CenterX);
    printf(s_ShellExit_Msg41, opts->p2Pad2CenterY);
    printf(s_ShellExit_Msg42, opts->p2Pad2MinX);
    printf(s_ShellExit_Msg43, opts->p2Pad2MinY);
    printf(s_ShellExit_Msg44, opts->p2Pad2MaxX);
    printf(s_ShellExit_Msg45, opts->p2Pad2MaxY);
}

INCLUDE_RODATA("asm/shell/nonmatchings/shell_main", s_StillLegal_Rsc);
INCLUDE_RODATA("asm/shell/nonmatchings/shell_main", s_StillLegal_L);
INCLUDE_RODATA("asm/shell/nonmatchings/shell_main", s_StillLegal_R);
INCLUDE_RODATA("asm/shell/nonmatchings/shell_main", s_StillNewMission_Rsc);
INCLUDE_RODATA("asm/shell/nonmatchings/shell_main", s_StillNewMission_L);
INCLUDE_RODATA("asm/shell/nonmatchings/shell_main", s_StillNewMission_R);
INCLUDE_RODATA("asm/shell/nonmatchings/shell_main", s_StillNextLevel_Rsc);
INCLUDE_RODATA("asm/shell/nonmatchings/shell_main", s_StillNextLevel_L);
INCLUDE_RODATA("asm/shell/nonmatchings/shell_main", s_StillNextLevel_R);
INCLUDE_RODATA("asm/shell/nonmatchings/shell_main", s_StillLoad_Rsc);
INCLUDE_RODATA("asm/shell/nonmatchings/shell_main", s_StillLoad_L);
INCLUDE_RODATA("asm/shell/nonmatchings/shell_main", s_StillLoad_R);
extern char s_StillLegal_Rsc[];
extern char s_StillLegal_L[];
extern char s_StillLegal_R[];
extern char s_StillNewMission_Rsc[];
extern char s_StillNewMission_L[];
extern char s_StillNewMission_R[];
extern char s_StillNextLevel_Rsc[];
extern char s_StillNextLevel_L[];
extern char s_StillNextLevel_R[];
extern char s_StillLoad_Rsc[];
extern char s_StillLoad_L[];
extern char s_StillLoad_R[];

#ifdef PORT
/* Puerto nativo: Rsc_Find antes de leer idx (el orden de los argumentos no está definido; ver Menu_ParseRsc). */
#define LOAD_STILL(name, a, b) \
    f = Rsc_Load(name, 0, 1); \
    { \
        void *data_ = Rsc_Find(f, a, &idx); \
        g_Still.texLeft = TexList_Load(data_, f->entries[idx].size, 8); \
        data_ = Rsc_Find(f, b, &idx); \
        g_Still.texRight = TexList_Load(data_, f->entries[idx].size, 8); \
    }
#else
#define LOAD_STILL(name, a, b) \
    f = Rsc_Load(name, 0, 1); \
    g_Still.texLeft = TexList_Load(Rsc_Find(f, a, &idx), \
        f->entries[idx].size, 8); \
    g_Still.texRight = TexList_Load(Rsc_Find(f, b, &idx), \
        f->entries[idx].size, 8)
#endif

/* Imagen fija de carga en pasos: 0 la carga (aviso legal, misión nueva, fase siguiente o carga de partida) y entra con
 * fundido, 1 sale con fundido y la libera, 3 y 4 alargan la barra de carga. */
void Shell_ShowStill(s32 stillStep) {
    s16 r[4];
    s32 idx;
    Rsc *f;
    Tex *first;
    s32 i;
    s32 j;

    /* La primera vez, dos mitades de 256 × 240 por búfer. */
    if (g_StillShown == 0) {
        memset(&g_Still, 0, sizeof(g_Still));
        g_Still.first = 1;
        if (g_ShowLegal == 0) {
            g_Still.barW = 0x1E;
        }
        /* `f = NULL` no hace nada (el bucle lo pisa y el valor no se lee): es una instrucción más en el bucle para que gcc
           no saque el `li 255` del bucle exterior, como el original (research BJ7). */
        for (i = 0; i < 2; i++) {
            for (j = 0; j < 2; j++) {
                f = NULL;
                setPolyFT4(&g_Still.poly[i][j]);
                setUV4(&g_Still.poly[i][j], 0, 0, 0xFF, 0, 0, 0xEF, 0xFF, 0xEF);
                setRGB0(&g_Still.poly[i][j], 0x80, 0x80, 0x80);
            }
        }
        setXY4(&g_Still.poly[0][0], 0, 0, 0x100, 0, 0, 0xEF, 0x100, 0xEF);
        setXY4(&g_Still.poly[0][1], 0, 0, 0x100, 0, 0, 0xEF, 0x100, 0xEF);
        setXY4(&g_Still.poly[1][0], 0x100, 0, 0x1FF, 0, 0x100, 0xEF, 0x1FF, 0xEF);
        setXY4(&g_Still.poly[1][1], 0x100, 0, 0x1FF, 0, 0x100, 0xEF, 0x1FF, 0xEF);
        g_StillShown = 1;
    }
    g_StillStep = stillStep;
    switch (stillStep) {
    case 0:
        /* 0: carga la imagen (aviso legal, misión nueva, fase siguiente o carga de partida) y entra con fundido. */
        idx = 0;
        Gfx_BeginFrame();
        if (g_ShowLegal != 0) {
            LOAD_STILL(s_StillLegal_Rsc, s_StillLegal_L, s_StillLegal_R);
        } else if (g_Still.first == 0) {
            if (g_GameOpts.level == 0 || g_GameOpts.mission == 0xB) {
                LOAD_STILL(s_StillNewMission_Rsc, s_StillNewMission_L, s_StillNewMission_R);
            } else {
                LOAD_STILL(s_StillNextLevel_Rsc, s_StillNextLevel_L, s_StillNextLevel_R);
            }
        } else if (g_StillLoad != 0) {
            LOAD_STILL(s_StillLoad_Rsc, s_StillLoad_L, s_StillLoad_R);
        }
        if (g_Still.texLeft != NULL) {
            first = g_Still.texLeft->first;
            g_Still.poly[0][0].tpage = first->tpage;
            g_Still.poly[0][0].clut = first->clut;
            g_Still.poly[0][1].tpage = first->tpage;
            g_Still.poly[0][1].clut = first->clut;
        }
        if (g_Still.texRight != NULL) {
            first = g_Still.texRight->first;
            g_Still.poly[1][0].tpage = first->tpage;
            g_Still.poly[1][0].clut = first->clut;
            g_Still.poly[1][1].tpage = first->tpage;
            g_Still.poly[1][1].clut = first->clut;
        }
        g_Still.tpage = (u16) GetTPage(0, 2, 0, 0);
        for (i = 0x80; i >= -0x10; i -= 0x15) {
            g_Still.fadeB = i;
            g_Still.fadeG = i;
            g_Still.fadeR = i;
            if (i <= 0) {
                g_Still.fadeB = 0;
                g_Still.fadeG = 0;
                g_Still.fadeR = 0;
            }
            Still_DrawFrame(&g_Still);
        }
        Still_DrawFrame(&g_Still);
        g_Still.step = 1;
        break;
    case 1:
        /* 1: sale con fundido, libera las texturas y borra la VRAM. */
        g_Still.tpage = (u16) GetTPage(0, 2, 0, 0);
        if (g_ShowLegal == 0) {
            r[0] = 0x28E;
            r[1] = 0xCF;
            r[3] = 6;
            if (g_Still.barW >= 0xF2) {
                g_Still.barW = 0xF1;
            }
            r[2] = g_Still.barW;
            ClearImage(r, g_StillColorR, g_StillColorG, g_StillColorB);
            DrawSync(0);
        }
        for (i = 0; i < 0x81; i += 0x15) {
            g_Still.fadeB = i;
            g_Still.fadeG = i;
            g_Still.fadeR = i;
            if (i >= 0x80) {
                g_Still.fadeB = 0x80;
                g_Still.fadeG = 0x80;
                g_Still.fadeR = 0x80;
            }
            Still_DrawFrame(&g_Still);
        }
        g_Still.step = 2;
        TexList_Free(g_Still.texLeft);
        TexList_Free(g_Still.texRight);
        g_Still.texRight = 0;
        g_Still.texLeft = 0;
        r[2] = 0x200;
        r[3] = 0x200;
        r[0] = 0;
        r[1] = 0;
        ClearImage(r, 0, 0, 0);
        DrawSync(0);
        g_Still.step = 2;
        g_Gfx.buf[0].draw.isbg = 1;
        g_Gfx.buf[1].draw.isbg = 1;
        break;
    case 3:
        /* 3 y 4: la barra de carga crece, pintada con ClearImage en los dos búferes (3 en el color de la carga; 4 en
           el de la imagen). */
        if (g_ShowLegal == 0) {
            r[0] = 0x8E;
            r[1] = 0xCF;
            r[3] = 6;
            if (g_Still.barW >= 0xF2) {
                g_Still.barW = 0xF1;
            }
            r[2] = g_Still.barW;
            ClearImage(r, g_LoadColorR, g_LoadColorG, g_LoadColorB);
            r[1] = 0x1BF;
            ClearImage(r, g_LoadColorR, g_LoadColorG, g_LoadColorB);
            g_Still.barW += 0x18;
            DrawSync(0);
        }
        break;
    case 4:
        if (g_ShowLegal == 0) {
            r[0] = 0x8E;
            r[1] = 0xCF;
            r[3] = 6;
            if (g_Still.barW >= 0xF2) {
                g_Still.barW = 0xF1;
            }
            r[2] = g_Still.barW;
            ClearImage(r, g_StillColorR, g_StillColorG, g_StillColorB);
            r[1] = 0x1BF;
            ClearImage(r, g_StillColorR, g_StillColorG, g_StillColorB);
            g_Still.barW += 0x1E;
            DrawSync(0);
        }
        break;
    case 2:
        break;
    }
    DrawSync(0);
}

RODATA_PAD(1);

/* Dibuja un fotograma de la imagen fija (dos mitades) y cambia de búfer. */
void Still_DrawFrame(StillState *still) {
    Gfx_BeginFrame();
    if (g_ShowLegal != 0 || g_Still.first == 0 || g_StillLoad != 0) {
        addPrim(g_Gfx.cur->ot + 3, &still->poly[0][g_Gfx.bufIdx]);
        addPrim(g_Gfx.cur->ot + 3, &still->poly[1][g_Gfx.bufIdx]);
    }
    setDrawTPage(&still->mode[g_Gfx.bufIdx], g_Gfx.cur->draw.dfe, g_Gfx.cur->draw.dtd, still->tpage);
    addPrim(g_Gfx.cur->ot + 1, &still->mode[g_Gfx.bufIdx]);
    setPolyF4(&still->fade[g_Gfx.bufIdx]);
    setSemiTrans(&still->fade[g_Gfx.bufIdx], 1);
    setRGB0(&still->fade[g_Gfx.bufIdx], still->fadeR, still->fadeG, still->fadeB);
    setXY4(&still->fade[g_Gfx.bufIdx], 0, 0, 0x200, 0, 0, 0xF0, 0x200, 0xF0);
    addPrim(g_Gfx.cur->ot, &still->fade[g_Gfx.bufIdx]);
    Gfx_EndFrame();
}

/* Deja la partida en blanco. Tabla de misiones, nombre por defecto, armas y contadores iniciales. */
void Opts_NewGame(void) {
    s32 i;
    s32 k;

    MisTbl_Init();
    sprintf(g_GameOpts.name, s_OptsSetDefaults_Fmt1);
    sprintf(g_GameOpts.magic, s_OptsSetDefaults_Fmt2, s_OptsSetDefaults_Fmt3);
    sprintf(g_GameOpts.magicEnd, s_OptsSetDefaults_Fmt2, s_OptsSetDefaults_Fmt3);
    g_GameOpts.lives = 5;
    g_LevelExitReason = REASON_TITLE;
    g_GameOpts.unlocked = 0x7F;
    g_GameOpts.mission = 0;
    g_GameOpts.level = 0;
    g_GameOpts.shots = 0;
    g_GameOpts.hits = 0;
    g_GameOpts.hitsTaken = 0;
    g_GameOpts.propsBroken = 0;
    g_GameOpts.kills = 0;
    g_GameOpts.hitsHead = 0;
    g_GameOpts.hitsTorso = 0;
    g_GameOpts.hitsPart8 = 0;
    g_GameOpts.hitsLegA = 0;
    g_GameOpts.hitsArmA = 0;
    g_GameOpts.hitsLegB = 0;
    g_GameOpts.hitsArmB = 0;
    g_GameOpts.mpStages = 0x1F;
    g_GameOpts.medals = 0;
    g_GameOpts.cheats = 0;
    g_GameOpts.cheatsOn = 0;
    /* Las 10 misiones (la 10.ª no se usa) con sus niveles cerrados, sin nota ni munición; el primero de cada una con
       salud 128. Solo el primer nivel de la primera queda abierto. */
    i = 0;
    WHILE(i < 10) {
        s32 j;

        g_GameOpts.mis[i].done = 0;
        g_GameOpts.mis[i].played = 0;
        j = 0;
        WHILE(j < 4) {
            g_GameOpts.mis[i].lv[j].open = 0;
            g_GameOpts.mis[i].lv[j].rating = -1;
            for (k = 0; k < 13; k++) {
                g_GameOpts.mis[i].lv[j].ammo[k] = -1;
            }
            if (j == 0) {
                g_GameOpts.mis[i].lv[0].health = 0x800000;
            } else {
                g_GameOpts.mis[i].lv[j].health = 0;
            }
            j++;
        }
        i++;
    }
    g_GameOpts.mis[0].lv[0].open = 1;
    for (i = 0; i < 13; i++) {
        g_GameOpts.weaponKills[i] = 0;
    }
    g_GameOpts.evalPicNew = 0;
    g_GameOpts.evalPic = 0;
    g_UnsavedProgress = 0;
    g_MultChar1 = (void *) 1;
    g_GameOpts.curLevel = 0;
    g_GameOpts.medalCode = 0;
    g_MultChar2 = 0;
    g_MultStage = 0;
    g_PlayerNamed = 0;
    g_LaunchMission = 0;
    g_LaunchLevel = 0;
}

/* Fija cómo se arranca el juego al salir de la shell (modo, misión y nivel de partida) y pone a cero el resultado del
   nivel. */
void Game_SetLaunch(s32 launchMode) {
    s32 i;

    g_LaunchMode = launchMode;
    /* Una misión: el índice 6 de g_Missions pasa al 7 (slot 8, la misión 9 de LEVEL); con su nivel 2 (el tercero) se
       arranca el 3 (nivel 4 de LEVEL) y se le copia el progreso del 2; un nivel sin nota apaga los trucos salvo CHEAT_DROPS (potenciadores al azar en dos
       jugadores) y CHEAT_TAF. */
    if (launchMode != LAUNCH_3) {
        if (launchMode != LAUNCH_MULTI) {
            s32 curMission;
            s32 k;
            u8 *p;
            GameOpts *opts = &g_GameOpts;

            if (opts->curMission == 6) {
                opts->curMission = 7;
            }
            curMission = opts->curMission;
            g_LaunchMission = curMission;
            g_LaunchLevel = g_Missions[curMission].level;
            opts->level = g_Missions[curMission].level;
            if (curMission == 7 && g_LaunchLevel == 2) {
                opts->level++;
                opts->mis[8].lv[3] = opts->mis[8].lv[2];
            }
            opts = &g_GameOpts;
            k = g_Missions[opts->curMission].slot;
            p = (u8 *) opts + (opts->level * sizeof(LevelRec) + k * sizeof(MisRec));
            opts->mission = k;
            if (((LevelRec *) (p + 0x18C))->rating == -1) {
                opts->cheatsOn &= CHEAT_DROPS | CHEAT_TAF;
            }
        /* Multijugador: la «misión» 11 con el escenario elegido. */
        } else {
            g_GameOpts.mission = 0xB;
            g_GameOpts.level = g_MultStage;
            g_MultExitReason = g_LevelExitReason;
        }
    }
    /* El resultado del nivel, a cero (la munición de cada arma, a -1). */
    for (i = 0; i < 13; i++) {
        g_LevelResult.weapons[i].kills = 0;
        g_LevelResult.weapons[i].ammo = -1;
    }
    g_LevelResult.numObjectives = 0;
    g_LevelResult.numDone = 0;
    g_LevelResult.unused2[0] = 0;
    g_LevelResult.unused2[1] = 0;
    g_LevelResult.unused2[2] = 0;
    g_LevelResult.unused2[3] = 0;
    g_LevelResult.complete = 0;
    g_LevelResult.health = 0;
}
