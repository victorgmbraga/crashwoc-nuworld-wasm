#include <stdio.h>
#include <string.h>

#include <SDL3/SDL.h>

#include "game/creature.h"
#include "game/game.h"
#include "game/gametypes.h"
#include "gameplay/gameplay.h"
#include "gameplay/menupaint.h"
#include "gameplay/menusave.h"
#include "gameplay/nativemenu.h"
#include "gfx/packet.h"
#include "gfx/rndr.h"
#include "menulayout.h"
#include "menus/link.h"
#include "menus/menu.h"
#include "menus/options.h"
#include "menus/progress.h"
#include "menus/question.h"
#include "menus/rowtext.h"
#include "nu3d/nucamera.h"
#include "nu3d/numtl.h"
#include "nu3d/nurndr.h"
#include "nu3d/nutex.h"
#include "nu3d/nuvport.h"
#include "numath/nutrig.h"
#include "nups2/ps2ctl.h"
#include "platform/paths.h"
#include "port/autosave.h"
#include "port/menu.h"
#include "port/names.h"
#include "port/rev.h"
#include "port/saves.h"
#include "port/text3d.h"
#include "port/wide.h"
#include "shim/shim.h"

extern struct game_s Game;
extern s32 LANGUAGEOPTION, TimeTrial, Level, Paused, fadeval, editor_active, ForceRestart;
extern s32 cutmovie, new_mode, new_level, stick_bits, stick_bits_db, pause_dir;
extern s32 GameMode, LivesLost, Bonus, Death, GemPath, qseed, sapphire_relics, gold_relics, platinum_relics;
extern int nw_hz, no_default_font, PS2_REZ_W, PS2_REZ_H, PS2_VCNTR_X, PS2_VCNTR_Y;
extern struct numtx_s numtx_identity;
extern struct numtl_s *pause_src_mtl;
extern struct cursor_s Cursor;
extern struct nupad_s *Pad[2];
extern struct ldata_s *LDATA, LData[44];
extern char *LevelName[44][6];
extern char *tRESUME[6], *tOPTIONS[6], *tWARPROOM[6], *tQUIT[6], *tRESTARTTRIAL[6], *tYES[6], *tNO[6];
extern char *tCRYSTALS[6], *tGEMS[6], *tRELICS[6];
extern char *tON[6], *tOFF[6], *tSURROUND[6], *tLANGUAGE[6], *LanguageName[6], *tSNEAKSHOES[6];
extern struct powerdata_s PData[6];
extern u8 temp_surround, temp_music_volume;
extern s32 game_music;
extern f32 musicvol_mul;
void GameAudioUpdate(void);
void GetMenuInfo(struct cursor_s *cursor);
void ProcMenu(struct cursor_s *cursor, struct nupad_s *pad);
void NewMenu(struct cursor_s *cursor, s32 menu, s32 y, s32 level);
void DoInput(void);
void GameTiming(void);
void OpenGame(void);
void CalculateGamePercentage(struct game_s *game);
s32 HubFromLevel(s32 level);
s32 NuPs2ReadPad(struct nupad_s *pad);
int scePadPortOpen(int port, int slot, void *addr);
void NuRndrEndScene(void);
void NuCameraSet(struct nucamera_s *cam);
void InitPauseRender(void);
void HandlePauseRender(void);

static int failures;
#define CHECK(cond) \
    do { \
        if (!(cond)) { \
            fprintf(stderr, "%s:%d: CHECK(%s) failed\n", __FILE__, __LINE__, #cond); \
            failures++; \
        } \
    } while (0)

static bool quit_event(void)
{
    /* Peep directly: no window or video event pump is needed. */
    SDL_Event event;
    return SDL_PeepEvents(&event, 1, SDL_GETEVENT, SDL_EVENT_QUIT, SDL_EVENT_QUIT) == 1;
}

static struct cursor_s open_menu(int menu)
{
    struct cursor_s cursor = { 0 };
    cursor.menu = menu;
    cursor.item_frame = 1;
    GetMenuInfo(&cursor);
    cursor.y = cursor.y_max;
    fadeval = editor_active = ForceRestart = stick_bits = stick_bits_db = 0;
    cutmovie = new_mode = new_level = -1;
    Paused = menu == 3 ? 25 : 0;
    Level = 1;
    Game.language = 3;
    SDL_FlushEvent(SDL_EVENT_QUIT);
    return cursor;
}

#define UP 0x1000
#define RIGHT 0x2000
#define DOWN 0x4000
#define LEFT 0x8000
#define R1 0x8
#define CROSS 0x40
#define TRIANGLE 0x10
#define SQUARE 0x80
#define CIRCLE 0x20
#define START 0x800
#define FULL (nw_hz == 60 ? 30 : 25)

static struct nupad_s game_pad;

static void tick(uint16_t buttons)
{
    nw_pad_set(&(NwPadInput){ .buttons = buttons, .lx = 128, .ly = 128, .rx = 128, .ry = 128 });
    DoInput();
    GameTiming();
    ProcMenu(&Cursor, Pad[0]);
}

static void tap(uint16_t buttons)
{
    tick(buttons);
    tick(0);
}

static void ticks(int n)
{
    while (n-- > 0) {
        tick(0);
    }
}

static void play(int level)
{
    static bool opened;
    if (!opened) {
        static u8 dma[0x140];
        opened = true;
        game_pad.actalign[1] = 1;
        CHECK(scePadPortOpen(0, 0, (void *)(((nuintptr)dma + 0x3F) & ~(nuintptr)0x3F)) == 1);
        CHECK(scePadPortOpen(1, 0, (void *)(((nuintptr)dma + 0x3F) & ~(nuintptr)0x3F)) == 1);
    }
    Pad[0] = &game_pad;
    game_pad.port = 0;
    memset(&Cursor, 0, sizeof(Cursor));
    Cursor.menu = Cursor.new_menu = -1;
    Level = level;
    LDATA = &LData[level];
    player = &Character[0];
    fadeval = editor_active = pause_dir = Paused = TimeTrial = GameMode = 0;
    cutmovie = new_mode = new_level = -1;
    Game.language = 0;
    nw_profile.native_menus = true;
    for (int i = 0; i < 40; i++) {
        NuPs2ReadPad(&game_pad);
    }
    ticks(2);
    SDL_FlushEvent(SDL_EVENT_QUIT);
    CHECK(Cursor.menu == -1 && Paused == 0 && game_pad.valid);
}

static void pause(void)
{
    tick(START);
    CHECK(Cursor.menu == NW_MENU_NATIVE && Paused == 1);
    ticks(FULL + 2);
    CHECK(Cursor.menu == NW_MENU_NATIVE && Paused == FULL && pause_dir == 0);
}

static void resumed(void)
{
    CHECK(pause_dir == 2);
    for (int i = 0; i < FULL - 1; i++) {
        CHECK(Cursor.menu == NW_MENU_NATIVE);
        tick(i & 1 ? CROSS : 0);
    }
    ticks(2);
    CHECK(Cursor.menu == -1 && Paused == 0 && pause_dir == 0 && new_level == -1 && new_mode == -1);
}

static void switched_off(void)
{
    play(14);
    nw_profile.native_menus = false;
    tick(START);
    CHECK(Cursor.menu == 3 && Paused == 1);
    nw_profile.native_menus = true;
    ticks(FULL + 2);
    CHECK(Cursor.menu == 3 && !nw_native_on() && !nw_native_open(NW_SCREEN_PAUSE, 0));
    tick(SQUARE);
    CHECK(game_pad.paddata_db == SQUARE);
    ticks(3);
    tap(DOWN);
    tick(CROSS);
    CHECK(Cursor.menu == 4 && Paused == FULL && !nw_link_open());
    ticks(3);
    tick(TRIANGLE);
    CHECK(Cursor.menu == 3 && Cursor.y == 1);
    ticks(3);
    tick(START);
    ticks(FULL + 1);
    CHECK(Cursor.menu == -1);

    play(14);
    Game.language = 'c';
    tick(START);
    CHECK(Cursor.menu == 3 && !nw_native_on());
    Game.language = 0;
}

static void native_pause(void)
{
    play(14);
    Cursor.remember[NW_MENU_NATIVE].y = 77;
    s32 seed = qseed;
    tick(START);
    CHECK(Cursor.menu == NW_MENU_NATIVE && Paused == 1);
    for (int i = 0; i < FULL - 2; i++) {
        tick(i & 1 ? CROSS : DOWN);
    }
    CHECK(Cursor.menu == NW_MENU_NATIVE && Paused == FULL - 1 && pause_dir == 1);
    ticks(3);
    nw_profile.native_menus = false;
    Game.language = 2;
    ticks(3);
    CHECK(Cursor.menu == NW_MENU_NATIVE && nw_native_on());
    Game.language = 0;
    tick(CROSS);
    resumed();
    CHECK(!nw_native_on());
    nw_profile.native_menus = true;

    pause();
    tick(START);
    resumed();
    pause();
    tick(TRIANGLE);
    resumed();
    CHECK(qseed == seed);

    pause();
    tick(SQUARE | CIRCLE);
    CHECK(!(game_pad.paddata_db & (SQUARE | CIRCLE)) && Cursor.menu == NW_MENU_NATIVE);
    tap(DOWN);
    tap(CROSS);
    CHECK(Cursor.menu == NW_MENU_NATIVE && Paused == FULL && nw_link_open());
    tap(TRIANGLE);
    tap(UP);
    tick(CROSS);
    resumed();
    CHECK(!nw_link_open());

    pause();
    tap(DOWN);
    tap(CROSS);
    tick(START);
    resumed();
    CHECK(qseed == seed);

    pause();
    tap(DOWN);
    tap(DOWN);
    tap(CROSS);
    CHECK(new_level == -1 && Cursor.menu == NW_MENU_NATIVE);
    tick(START);
    resumed();
    CHECK(Cursor.remember[NW_MENU_NATIVE].y == 77);
}

static void to_row(int row)
{
    const NwRow *rows = nw_row(0);
    pause();
    tap(DOWN);
    tap(CROSS);
    for (int tab = 0; tab < rows[row].tab; tab++) {
        tap(R1);
    }
    for (int i = 0; i < row; i++) {
        if (rows[i].tab == rows[row].tab && rows[i].kind != NW_KIND_SECTION) {
            tap(DOWN);
        }
    }
}

static void leave(void)
{
    tick(START);
    resumed();
    NwLinkChange c;
    CHECK(!nw_link_take(&c));
}

static bool asked(int row, int value)
{
    NwLinkChange c = { NW_OPTIONS_NONE, 0 };
    return nw_link_take(&c) && c.row == row && c.value == value;
}

static void publish(NwSettings *s)
{
    NwMenuFacts f = { .play = true };
    nw_link_publish(s, &f);
}

static void options_of_the_save(void)
{
    play(14);
    Game.music_volume = 50;
    to_row(NW_ROW_MUSIC);
    tap(RIGHT);
    CHECK(Game.music_volume == 55);
    tap(LEFT);
    tap(LEFT);
    CHECK(Game.music_volume == 45);
    leave();

    Game.sfx_volume = 95;
    to_row(NW_ROW_SFX);
    tap(RIGHT);
    tap(RIGHT);
    CHECK(Game.sfx_volume == 100 && Game.music_volume == 45);
    leave();

    Game.surround = 0;
    to_row(NW_ROW_SURROUND);
    tap(CROSS);
    CHECK(Game.surround == 1);
    tap(LEFT);
    CHECK(Game.surround == 0);
    leave();

    LANGUAGEOPTION = 0;
    to_row(NW_ROW_LANGUAGE);
    tap(RIGHT);
    CHECK(Game.language == 0);
    LANGUAGEOPTION = 1;
    tap(RIGHT);
    CHECK(Game.language == 1 && PData[0].name == tSNEAKSHOES[1]);
    tap(LEFT);
    tap(LEFT);
    CHECK(Game.language == 5 && PData[0].name == tSNEAKSHOES[5] && Cursor.menu == NW_MENU_NATIVE);
    leave();
}

static void rumble(void)
{
    static NwSettings s;
    play(14);
    s.controls.rumble = 70;
    publish(&s);
    Game.vibration = 0;
    to_row(NW_ROW_RUMBLE);
    tap(LEFT);
    NwLinkChange c;
    CHECK(Game.vibration == 0 && !nw_link_take(&c));
    tap(RIGHT);
    CHECK(Game.vibration == 1 && asked(NW_ROW_RUMBLE, 10));
    s.controls.rumble = 10;
    publish(&s);
    tap(LEFT);
    CHECK(Game.vibration == 0 && !nw_link_take(&c));
    s.controls.rumble = 70;
    publish(&s);
    Game.vibration = 1;
    tap(RIGHT);
    CHECK(Game.vibration == 1 && asked(NW_ROW_RUMBLE, 80));
    leave();

    publish(&s);
    Game.vibration = 0;
    to_row(NW_ROW_RUMBLE);
    for (int i = 0; i < NW_LINK_CHANGES; i++) {
        CHECK(nw_link_ask(NW_ROW_MASTER, 5));
    }
    tap(RIGHT);
    CHECK(Game.vibration == 0);
    while (nw_link_take(&c)) {
        CHECK(c.row == NW_ROW_MASTER);
    }
    publish(&s);
    leave();
}

static void music_while_chosen(void)
{
    play(14);
    game_music = -1;
    temp_music_volume = 7;
    temp_surround = 0;
    Game.music_volume = 50;
    to_row(NW_ROW_MUSIC);
    musicvol_mul = 0.0f;
    const struct cursor_s was = Cursor;
    for (int i = 0; i < 100; i++) {
        GameAudioUpdate();
    }
    CHECK(musicvol_mul == 1.0f && memcmp(&was, &Cursor, sizeof(was)) == 0);
    CHECK(temp_music_volume == 7 && temp_surround == 0);
    tap(DOWN);
    for (int i = 0; i < 100; i++) {
        GameAudioUpdate();
    }
    CHECK(musicvol_mul == 0.0f);
    leave();
    musicvol_mul = 0.5f;
    GameAudioUpdate();
    CHECK(musicvol_mul > 0.5f);
}

static void newer_autosave(void)
{
    play(14);
    nw_autosave_new(true);
    const NwSaveMeta old = *nw_autosave_meta();
    nw_autosave_finish();
    Game.level[1].flags ^= 8;
    nw_autosave_checkpoint(false);
    nw_autosave_finish();
    nw_autosave_loaded(&old, &Game, nw_names_game(), false);
    nw_autosave_finish();
    CHECK(nw_autosave_set(false) && nw_autosave_newer() && !nw_autosave_enabled());
    nw_autosave_finish();
}

static void autosave(const char *dir)
{
    play(14);
    nw_autosave_leave();
    to_row(NW_ROW_AUTOSAVE);
    tap(CROSS);
    CHECK(!nw_autosave_enabled());
    leave();

    CHECK(nw_paths_remove_tree(dir) && SDL_CreateDirectory(dir));
    nw_saves_init(dir);
    newer_autosave();
    CHECK(!nw_menusave_set(NW_ROW_AUTOSAVE, NW_AUTOSAVE_ON) && nw_autosave_newer() && !nw_autosave_enabled());
    to_row(NW_ROW_AUTOSAVE);
    tap(CROSS);
    CHECK(nw_autosave_newer() && !nw_autosave_enabled());
    tap(LEFT);
    CHECK(nw_autosave_newer() && !nw_autosave_enabled());
    tap(RIGHT);
    tap(DOWN);
    tap(UP);
    CHECK(nw_autosave_newer() && !nw_autosave_enabled());
    tap(CROSS);
    leave();
    CHECK(nw_autosave_newer() && !nw_autosave_enabled());

    to_row(NW_ROW_AUTOSAVE);
    tap(RIGHT);
    CHECK(nw_autosave_newer() && !nw_autosave_enabled());
    tap(CROSS);
    CHECK(!nw_autosave_newer() && nw_autosave_enabled());
    tap(CROSS);
    CHECK(!nw_autosave_enabled());
    tap(CROSS);
    CHECK(nw_autosave_enabled());
    leave();
    nw_autosave_finish();
    nw_autosave_leave();
    nw_saves_init(NULL);
}

static bool uv(float across, float down)
{
    return SDL_fabsf(nw_menupaint_uv(0, 0.0f) - across) < 1e-6f && SDL_fabsf(nw_menupaint_uv(1, 0.0f) - down) < 1e-6f &&
           SDL_fabsf(nw_menupaint_uv(0, 1.0f) - 1.0f + across) < 1e-6f &&
           SDL_fabsf(nw_menupaint_uv(1, 1.0f) - 1.0f + down) < 1e-6f;
}

static void picture_keeps_its_shape(void)
{
    play(14);
    pause();
    nw_wide_set(8.0f / 3.0f, 0.0f);
    nw_menupaint_keep();
    CHECK(uv(0.0f, 0.0f));
    nw_wide_set(4.0f / 3.0f, 0.0f);
    CHECK(uv(0.25f, 0.0f));
    nw_menupaint_keep();
    CHECK(uv(0.0f, 0.0f));
    nw_wide_set(8.0f / 3.0f, 0.0f);
    CHECK(uv(0.0f, 0.25f));
    tick(START);
    resumed();
    nw_profile.native_menus = false;
    CHECK(uv(0.0f, 0.0f));
    nw_profile.native_menus = true;
    nw_wide_set(4.0f / 3.0f, 0.0f);
}

static void options_every_row(void)
{
    static NwSettings s;
    const s32 seed = qseed;
    play(14);
    for (int row = 0; row < NW_ROW_COUNT; row++) {
        const NwRow *r = nw_row(row);
        if (r->tab == NW_TAB_NONE || r->kind == NW_KIND_SECTION) {
            continue;
        }
        nw_settings_defaults(&s);
        publish(&s);
        Game.vibration = 1;
        NwMenuView v;
        nw_link_view(&v);
        nw_menusave_options(&v.save);
        const int next = nw_row_step(r, &v, 1, false), back = nw_row_step(r, &v, -1, false), now = nw_row_get(r, &v);
        const bool mine = r->home == NW_HOME_SETTINGS && nw_row_open(r, &v, false);
        to_row(row);
        tick(RIGHT);
        CHECK(!mine || next == now || asked(row, next));
        publish(&s);
        tick(0);
        tick(LEFT);
        CHECK(!mine || back == now || asked(row, back));
        publish(&s);
        leave();
        Game.language = 0;
    }
    CHECK(qseed == seed);
}

static void native_actions(void)
{
    play(14);
    pause();
    tap(DOWN);
    tap(DOWN);
    tap(CROSS);
    tap(CROSS);
    CHECK(new_level == -1);
    tap(CROSS);
    tap(DOWN);
    tap(CROSS);
    CHECK(new_level == 0x25 && Cursor.menu == NW_MENU_NATIVE && Paused == FULL);
    new_level = 1;
    tap(CROSS);
    tap(DOWN);
    tap(CROSS);
    CHECK(new_level == 1 && Cursor.menu == NW_MENU_NATIVE);

    play(0x25);
    pause();
    tap(UP);
    if (nw_menu_desktop()) {
        tap(UP);
    }
    tap(CROSS);
    tap(UP);
    tap(CROSS);
    CHECK(new_level == 0x23 && new_mode == -1);

    play(14);
    pause();
    if (nw_menu_desktop()) {
        tap(UP);
        tap(CROSS);
        CHECK(!quit_event());
        tap(DOWN);
        tap(CROSS);
        CHECK(quit_event() && !quit_event() && new_level == -1);
        tap(CROSS);
        CHECK(!quit_event());
    }

    play(14);
    TimeTrial = 1;
    LivesLost = 4;
    Bonus = 2;
    Death = 1;
    GemPath = 1;
    pause();
    tick(CROSS);
    CHECK(new_mode == GameMode && new_level == -1 && LivesLost == 0 && Bonus == 0 && Death == 0 && GemPath == 0);
    new_mode = -1;
    tap(CROSS);
    CHECK(new_mode == -1);
}

static void native_from_outside(void)
{
    play(14);
    s32 *const blocks[] = { &fadeval, &editor_active, &new_level, &new_mode, &cutmovie };
    for (size_t i = 0; i < SDL_arraysize(blocks); i++) {
        s32 was = *blocks[i];
        *blocks[i] = 1;
        CHECK(!nw_native_open(NW_SCREEN_PAUSE, 0) && Cursor.menu == -1 && pause_dir == 0);
        *blocks[i] = was;
    }
    Cursor.wait = 3;
    CHECK(!nw_native_open(NW_SCREEN_PAUSE, 0));
    Cursor.wait = 0;
    CHECK(nw_native_open(NW_SCREEN_QUESTION, NW_ASK_WARP_ROOM));
    CHECK(Cursor.menu == NW_MENU_NATIVE && pause_dir == 1 && !nw_native_open(NW_SCREEN_PAUSE, 0));
    ticks(FULL + 2);
    CHECK(Paused == FULL && Cursor.menu == NW_MENU_NATIVE);
    tick(TRIANGLE);
    resumed();

    play(0x23);
    NewMenu(&Cursor, 0, -1, -1);
    Cursor.y = 1;
    CHECK(nw_native_open(NW_SCREEN_PAUSE, 0) && Cursor.menu == NW_MENU_NATIVE && Paused == 0);
    ticks(3);
    tick(START);
    CHECK(Cursor.menu == 0 && Cursor.y == 1 && Paused == 0 && pause_dir == 0);
    tick(CROSS);
    CHECK(Cursor.menu == 0);
    ticks(3);
    CHECK(Cursor.menu == 0);
}

static void native_disturbed(void)
{
    play(14);
    pause();
    game_pad.port = 1;
    ticks(5);
    CHECK(!game_pad.valid);
    CHECK(Cursor.menu == NW_MENU_NATIVE && Paused == FULL);
    Pad[0] = NULL;
    ProcMenu(&Cursor, NULL);
    CHECK(Cursor.menu == NW_MENU_NATIVE);
    Pad[0] = &game_pad;
    game_pad.port = 0;
    ticks(20);
    tick(CROSS);
    resumed();

    game_pad.port = 1;
    ticks(3);
    CHECK(Cursor.menu == NW_MENU_NATIVE && Paused == 3);
    game_pad.port = 0;
    ticks(FULL + 20);
    tap(DOWN);
    Cursor.menu = 5;
    ProcMenu(&Cursor, NULL);
    CHECK(Cursor.menu == 5);
    Cursor.menu = 3;
    Cursor.y = 0;
    Cursor.item_frame = 1;
    game_pad.paddata_db = CROSS;
    ProcMenu(&Cursor, &game_pad);
    CHECK(Cursor.menu == NW_MENU_NATIVE && pause_dir == 0);
    ticks(2);
    tick(CROSS);
    resumed();

    pause();
    Cursor.button_lock = 5;
    tick(CROSS);
    CHECK(pause_dir == 0);
    ticks(5);
    tick(CROSS);
    resumed();
}

static bool kept(void)
{
    nw_packet_reset(nw_rndr_packet());
    HandlePauseRender();
    bool keep = nw_rndr_packet()->keep;
    NuRndrSwapStreamBuffers();
    return keep;
}

static void kept_frames(void)
{
    for (int native = 0; native < 2; native++) {
        play(14);
        nw_profile.native_menus = native;
        CHECK(!kept());
        tick(START);
        CHECK(kept());
        for (int i = 0; i < FULL + 2; i++) {
            tick(0);
            CHECK(!kept());
        }
        tick(START);
        for (int i = 0; i < FULL + 2; i++) {
            CHECK(!kept());
            tick(0);
        }
        CHECK(Paused == 0);
    }
    nw_profile.native_menus = true;
}

static bool snapshot(bool native, NwCmd *rect)
{
    play(14);
    nw_profile.native_menus = native;
    HandlePauseRender();
    tick(START);
    HandlePauseRender();
    NwPacket *p = nw_rndr_packet();
    bool drawn = false;
    for (uint32_t i = 0; i < p->ncmds; i++) {
        if (p->cmds[i].op == NW_CMD_RECT && p->cmds[i].material == pause_src_mtl) {
            *rect = p->cmds[i];
            drawn = true;
        }
    }
    NuRndrSwapStreamBuffers();
    return drawn;
}

static void whole_picture(void)
{
    PS2_REZ_W = 896;
    PS2_REZ_H = 512;
    PS2_VCNTR_X = PS2_VCNTR_Y = 0x800;
    no_default_font = 1;
    NuTexInit();
    NuMtlInit();
    NuTrigInit();
    NuRndrInitEx(0x10000);
    memset(&numtx_identity, 0, sizeof(numtx_identity));
    numtx_identity._00 = numtx_identity._11 = numtx_identity._22 = numtx_identity._33 = 1.0f;
    NuVpInit();
    struct nucamera_s *cam = NuCameraCreate();
    cam->mtx = numtx_identity;
    NuCameraSet(cam);
    InitPauseRender();
    NwCmd c;
    CHECK(snapshot(false, &c));
    CHECK(c.rect.st[0] == 128.0f / 1024.0f && c.rect.st[2] == 767.0f / 1024.0f && c.rect.st[3] == 511.0f / 512.0f);
    CHECK(c.rect.xy[2] - c.rect.xy[0] == 0xFF0 && c.rect.xy[3] - c.rect.xy[1] == 0xFF0);
    CHECK(snapshot(true, &c));
    CHECK(c.rect.st[0] == 0.0f && c.rect.st[2] == 895.0f / 1024.0f && c.rect.st[3] == 511.0f / 512.0f);
    CHECK(c.rect.xy[2] - c.rect.xy[0] == 0x1000 && c.rect.xy[3] - c.rect.xy[1] == 0x1000);
    kept_frames();
}

static uint32_t made_up(void)
{
    static uint32_t state = 1;
    state = state * 1664525u + 1013904223u;
    return state >> 8;
}

static void check_progress(void)
{
    struct game_s was = Game;
    NwProgress p;
    nw_menusave_progress(&p, 14);
    CHECK(memcmp(&was, &Game, sizeof(Game)) == 0);
    CalculateGamePercentage(&Game);
    int crystals = 0;
    for (int i = 0; i < 6; i++) {
        crystals += Game.hub[i].crystals;
    }
    CHECK(p.percent.won == Game.percent && p.crystals.won == crystals && p.crystals.won == Game.crystals);
    CHECK(p.gems.won == Game.gems && p.crate_gems.won == Game.crate_gems && p.clear_gems.won == Game.bonus_gems);
    CHECK(p.relics.won == Game.relics && p.grades == 3);
    CHECK(p.grade[0].won == sapphire_relics && p.grade[1].won == gold_relics && p.grade[2].won == platinum_relics);
    for (int g = NW_LEVEL_GEM_RED; g < NW_LEVEL_GEM_COUNT; g++) {
        CHECK(p.gem[g] == ((Game.gembits >> (g - NW_LEVEL_GEM_RED) & 1) != 0));
    }
    CHECK(p.percent.all == 106 && p.crystals.all == 25 && p.gems.all == 46 && p.crate_gems.all == 30);
    CHECK(p.clear_gems.all == 11 && p.relics.all == 30);
}

static void progress(void)
{
    struct game_s was = Game;
    for (int save = 0; save < 4000; save++) {
        uint32_t most = save % 3 == 0 ? 0xFFFF : save % 3 == 1 ? made_up() : made_up() & made_up();
        for (size_t i = 0; i < SDL_arraysize(Game.level); i++) {
            Game.level[i].flags = (u16)(made_up() & most);
        }
        check_progress();
    }
    OpenGame();
    check_progress();
    NwProgress p;
    nw_menusave_progress(&p, 14);
    CHECK(p.percent.won == 106 && p.gems.won == 46 && p.crystals.won == 25 && p.relics.won == 30);
    memcpy(Game.name, "  AB    ", sizeof(Game.name));
    nw_menusave_progress(&p, 14);
    CHECK(strcmp(p.name, "AB") == 0);
    Game = was;
}

static NwMenuView view;

static void layout_letters(const NwPaint *paint, const char *what)
{
    failures += layout_wrong(paint, what) != 0;
    for (int k = 0; k < paint->n; k++) {
        char text[128];
        const NwPaintItem *t = &paint->item[k];
        const bool draws = t->kind != NW_PAINT_TEXT || t->raw || nw_text3d_encode(t->text, text, sizeof(text));
        if (!draws) {
            fprintf(stderr, "%s: \"%s\" has a letter the font lacks\n", what, t->text);
            failures++;
        }
    }
}

static void layout_buttons(NwMenuIn *in)
{
    static NwPaint paint;
    const NwMenuView was = view;
    for (int k = 0; k < (NW_PROMPT_STYLES + 5) * 2; k++) {
        const int what = k / 2, tab = k % 2, count = tab ? NW_CONTROL_TARGETS : NW_CONTROL_BUTTONS;
        NwMenu menu;
        NwMenuOut out;
        view.f.pad_style = (NwPromptStyle)(what < NW_PROMPT_STYLES ? what : 0);
        view.f.has_pad = what != NW_PROMPT_STYLES;
        view.f.refused = what == NW_PROMPT_STYLES + 1;
        view.f.listening = what < NW_PROMPT_STYLES + 2 ? 0
                           : nw_bind_value((NwBind){ NW_BIND_LISTEN, what == NW_PROMPT_STYLES + 2, 1 });
        for (int i = 0; i < NW_CONTROL_TARGETS * NW_CONTROL_BINDS && what == NW_PROMPT_STYLES + 4; i++) {
            const int target = i / NW_CONTROL_BINDS, bind = i % NW_CONTROL_BINDS;
            view.f.key[i].source = view.s.controls.keys[target][bind] = (uint16_t)(1 + i);
            SDL_strlcpy(view.f.key[i].name, target % 2 ? "Keypad MemSubtract" : "Right Shift",
                        sizeof(view.f.key[i].name));
            if (target < NW_CONTROL_BUTTONS) {
                view.s.controls.pad[target][bind] = (uint16_t)(1 + SDL_GAMEPAD_BUTTON_DPAD_UP + (target + bind) % 4);
            }
        }
        nw_menu_open(&menu, in, NW_SCREEN_BUTTONS, 0);
        nw_menu_step(&menu, in, 0, 0, &out);
        for (int row = -tab; row <= count; row++) {
            char name[96];
            SDL_snprintf(name, sizeof(name), "buttons %d, row %d, language %d, width %.0f, case %d", tab, row,
                         in->language, in->width, what);
            nw_menu_draw(&menu, in, &paint);
            layout_letters(&paint, name);
            const uint16_t key = row < 0 ? R1 : DOWN;
            nw_menu_step(&menu, in, key, key, &out);
            nw_menu_step(&menu, in, 0, 0, &out);
        }
        view = was;
    }
}

static void layout_options(NwMenuIn *in)
{
    static NwPaint paint;
    NwMenu menu;
    NwMenuOut out;
    nw_menu_open(&menu, in, NW_SCREEN_OPTIONS, 0);
    nw_menu_step(&menu, in, 0, 0, &out);
    for (int row = nw_options_chosen(&menu), seen = 0; seen < NW_ROW_COUNT; seen++) {
        const NwRow *r = nw_row(row);
        const int count = r->kind == NW_KIND_SLIDER ? 2 : nw_row_count(r, &view);
        const NwMenuView was = view;
        char what[96];
        SDL_snprintf(what, sizeof(what), "%s, language %d, width %.0f", r->name, in->language, in->width);
        for (int i = 0; i < count; i++) {
            if (r->home == NW_HOME_SETTINGS) {
                CHECK(nw_row_set(r, &view, &view.s, r->kind != NW_KIND_SLIDER ? i : i ? r->max : r->min));
            } else if (r->id == NW_ROW_LANGUAGE) {
                view.save.language = i;
            }
            nw_menu_draw(&menu, in, &paint);
            layout_letters(&paint, what);
        }
        view = was;
        nw_menu_step(&menu, in, DOWN, DOWN, &out);
        nw_menu_step(&menu, in, 0, 0, &out);
        if (nw_options_chosen(&menu) <= row) {
            nw_menu_step(&menu, in, R1, R1, &out);
            nw_menu_step(&menu, in, 0, 0, &out);
        }
        row = nw_options_chosen(&menu);
    }
}

static void layout(void)
{
    nw_settings_defaults(&view.s);
    view.f.resolutions = 1;
    view.f.resolution[0] = (NwResolution){ 3840, 2160 };
    view.f.cards = 1;
    SDL_strlcpy(view.f.card[0], "NVIDIA GeForce RTX 4080 Laptop GPU And More Name", sizeof(view.f.card[0]));
    view.f.can_pick_card = view.f.play = view.save.can_language = view.save.can_autosave = true;
    view.f.custom = view.s.movement;
    view.f.custom.monkey_bar_speed++;
    view.save.music = view.save.sfx = 100;
    static const float widths[] = { 960.0f, 1152.0f, 1280.0f, 1680.0f, 2560.0f };
    static char wide[] = "WWWWWWWW";
    static NwPaint paint;
    struct game_s was = Game;
    for (int won = 0; won < 2; won++) {
        for (int language = 0; language < NW_WORD_LANGUAGES; language++) {
            for (int level = 0; level < (int)SDL_arraysize(LevelName); level++) {
                if (level != 0x25 && (level > 34 || LData[level].hub < 0)) {
                    continue;
                }
                memset(Game.level, 0, sizeof(Game.level));
                if (won) {
                    OpenGame();
                }
                NwProgress p;
                nw_menusave_progress(&p, level);
                SDL_strlcpy(p.name, wide, sizeof(p.name));
                const int l = language;
                NwGameWords words = { .level = LevelName[level][l], .resume = tRESUME[l], .options = tOPTIONS[l],
                                      .warp_room = tWARPROOM[l], .quit = tQUIT[l], .restart_trial = tRESTARTTRIAL[l],
                                      .yes = tYES[l], .no = tNO[l], .crystals = tCRYSTALS[l], .gems = tGEMS[l],
                                      .relics = tRELICS[l], .on = tON[l], .off = tOFF[l], .surround = tSURROUND[l],
                                      .language = tLANGUAGE[l] };
                memcpy(words.languages, LanguageName, sizeof(words.languages));
                for (int k = 0; k < (int)SDL_arraysize(widths) * 2; k++) {
                    NwMenuIn in = { .language = l, .in_hub = level == 0x25, .time_trial = k & 1, .desktop = "WINDOWS",
                                    .version = "NUWORLD V10.10.10 TEST 1234567-DIRTY",
                                    .width = widths[k / 2], .progress = &p, .view = &view, .game = &words,
                                    .measure = nw_menupaint_letters };
                    char what[64];
                    SDL_snprintf(what, sizeof(what), "level %d, language %d, width %.0f", level, l, in.width);
                    NwMenu menu;
                    nw_menu_open(&menu, &in, NW_SCREEN_PAUSE, 0);
                    nw_menu_draw(&menu, &in, &paint);
                    failures += layout_wrong(&paint, what) != 0;
                    for (int ask = 0; ask < NW_ASK_COUNT; ask++) {
                        nw_menu_open(&menu, &in, NW_SCREEN_QUESTION, ask);
                        nw_menu_draw(&menu, &in, &paint);
                        failures += layout_wrong(&paint, what) != 0;
                    }
                    nw_menu_open(&menu, &in, NW_SCREEN_OPTIONS, 0);
                    nw_menu_draw(&menu, &in, &paint);
                    failures += layout_wrong(&paint, what) != 0;
                    if (!won && level == 14 && !(k & 1)) {
                        layout_options(&in);
                        layout_buttons(&in);
                    }
                }
            }
            for (int w = 0; w < NW_WORD_COUNT; w++) {
                char out[128];
                CHECK(nw_text3d_encode(nw_word((NwWord)w, language), out, sizeof(out)) && out[0]);
            }
        }
    }
    Game = was;
}

/* The row that leaves to the desktop, which a browser does not have. */
static void desktop_row(void)
{
    struct nupad_s pad = { 0 };
    pad.paddata_db = 0x40; /* confirm */

    for (int language = 0; language <= 1; language++) {
        LANGUAGEOPTION = language;
        for (int trial = 0; trial <= 1; trial++) {
            TimeTrial = trial;
            for (int menu = 0; menu <= 3; menu += 3) {
                struct cursor_s cursor = open_menu(menu);
                CHECK(cursor.y_max == (menu == 0 ? 2 + language : 3 + trial));
                /* Recomputing bounds must not append the row twice. */
                GetMenuInfo(&cursor);
                CHECK(cursor.y_max == (menu == 0 ? 2 + language : 3 + trial));
                ProcMenu(&cursor, &pad);
                CHECK(!quit_event());
                CHECK(cursor.menu == (menu == 0 ? 34 : 35) && cursor.y == 1);
                CHECK(new_level == -1 && new_mode == -1);
                cursor.item_frame = 1;
                ProcMenu(&cursor, &pad);
                CHECK(cursor.menu == menu && cursor.y == cursor.y_max && !quit_event());
                cursor.item_frame = 1;
                ProcMenu(&cursor, &pad);
                cursor.item_frame = 1;
                cursor.y = 0;
                ProcMenu(&cursor, &pad);
                CHECK(quit_event() && !quit_event());
            }
        }
    }

    LANGUAGEOPTION = 0;
    TimeTrial = 0;
    struct cursor_s cursor = open_menu(0);
    /* The former language row is now exit: left/right must not change the language. */
    pad.paddata_db = 0x2000;
    ProcMenu(&cursor, &pad);
    CHECK(Game.language == 3 && !quit_event());

    cursor = open_menu(0);
    cursor.y = 0;
    pad.paddata_db = 0x1040;
    ProcMenu(&cursor, &pad);
    CHECK(cursor.menu == 34 && cursor.y == 1 && !quit_event());

    cursor = open_menu(3);
    pause_dir = 0;
    pad.paddata_db = 0x4040;
    ProcMenu(&cursor, &pad);
    CHECK(cursor.y == 0 && pause_dir == 2 && !quit_event());

    pad.paddata_db = 0x40;
    cursor = open_menu(0);
    cursor.item_frame = 0;
    ProcMenu(&cursor, &pad);
    CHECK(!quit_event());
    cursor = open_menu(0);
    cursor.button_lock = 2;
    ProcMenu(&cursor, &pad);
    CHECK(!quit_event());
    cursor = open_menu(0);
    cursor.wait = 2;
    ProcMenu(&cursor, &pad);
    CHECK(!quit_event());
    cursor = open_menu(0);
    fadeval = 1;
    ProcMenu(&cursor, &pad);
    CHECK(!quit_event());
    cursor = open_menu(3);
    Paused = 24;
    ProcMenu(&cursor, &pad);
    CHECK(!quit_event());
    cursor = open_menu(0);
    ProcMenu(&cursor, NULL);
    CHECK(!quit_event());

    for (int language = 0; language < 6; language++) {
        for (int menu = 0; menu <= 3; menu += 3) {
            cursor = open_menu(menu);
            Game.language = language;
            pad.paddata_db = 0x40;
            ProcMenu(&cursor, &pad);
            CHECK(cursor.menu == (menu == 0 ? 34 : 35) && !quit_event());
            cursor.item_frame = 1;
            pad.paddata_db = 0x10;
            ProcMenu(&cursor, &pad);
            CHECK(cursor.menu == menu && cursor.y == cursor.y_max && !quit_event());
        }
    }

    nw_rev = 1;
    cursor = open_menu(0);
    cursor.y = 0;
    pad.paddata_db = 0x1040;
    ProcMenu(&cursor, &pad);
    CHECK(cursor.menu == 0 && cursor.y == cursor.y_max && !quit_event());
    nw_rev = 0;
}

int main(int argc, char **argv)
{
    CHECK(argc == 2);
    nw_rev = 0;
    CHECK(SDL_Init(SDL_INIT_EVENTS));

    if (nw_menu_desktop()) {
        desktop_row();
    }
    LANGUAGEOPTION = 0;
    TimeTrial = 0;

    struct cursor_s cursor = open_menu(4);
    CHECK(cursor.y_max == 4); /* autosave before DONE */
    cursor = open_menu(8);
    CHECK(cursor.y_max == 1);

    for (size_t i = 0; i < SDL_arraysize(Game.level); i++) {
        LData[i].hub = HubFromLevel((s32)i);
    }
    switched_off();
    native_pause();
    options_of_the_save();
    rumble();
    music_while_chosen();
    if (argc == 2) {
        autosave(argv[1]);
    }
    options_every_row();
    picture_keeps_its_shape();
    native_actions();
    native_from_outside();
    native_disturbed();
    progress();
    layout();
    whole_picture();
    SDL_Quit();
    return failures ? 1 : 0;
}
