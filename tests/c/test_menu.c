#include <stdio.h>
#include <string.h>

#include <SDL3/SDL.h>

#include "game/creature.h"
#include "game/game.h"
#include "game/gametypes.h"
#include "game/panel.h"
#include "gameplay/gameplay.h"
#include "gameplay/lowerscreen.h"
#include "gameplay/menupaint.h"
#include "gameplay/menupics.h"
#include "gameplay/menusave.h"
#include "gameplay/nativemenu.h"
#include "gameplay/previews.h"
#include "gfx/lowerview.h"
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
#include "nu3d/nugobj.h"
#include "nu3d/nugscn.h"
#include "nu3d/numtl.h"
#include "nu3d/nurndr.h"
#include "nu3d/nutex.h"
#include "nu3d/nuvport.h"
#include "numath/nutrig.h"
#include "nups2/ps2ctl.h"
#include "platform/paths.h"
#include "platform/update.h"
#include "port/autosave.h"
#include "port/menu.h"
#include "port/names.h"
#include "port/presence.h"
#include "port/rev.h"
#include "port/saves.h"
#include "port/text3d.h"
#include "port/wide.h"
#include "shim/shim.h"

extern struct game_s Game;
extern s32 LANGUAGEOPTION, TimeTrial, Level, Paused, fadeval, editor_active, ForceRestart;
extern s32 cutmovie, new_mode, new_level, stick_bits, stick_bits_db, pause_dir;
extern s32 Hub, last_hub, jonframe1, Demo;
extern u8 hublevelopen[6][6];
extern u16 plr_items, new_lev_flags;
extern struct panelcount_s plr_crates, plr_lives;
extern volatile s32 bgload_complete;
extern s32 DESTRUCTIBLECRATECOUNT, DESTRUCTIBLEBONUSCRATECOUNT, bonus_crates_destroyed, bonus_lives;
extern s32 GameMode, LivesLost, Bonus, Death, GemPath, qseed, sapphire_relics, gold_relics, platinum_relics;
extern int nw_hz, no_default_font, ps2video_novsync, PS2_REZ_W, PS2_REZ_H, PS2_VCNTR_X, PS2_VCNTR_Y;
extern struct numtx_s numtx_identity;
extern struct numtl_s *pause_src_mtl;
extern struct cursor_s Cursor;
extern struct nupad_s *Pad[2];
struct hdata_s {
    s8 level[6];
    s8 i_spl[2];
    u8 barrier;
    u8 i_gdeb;
    short sfx;
};
extern struct hdata_s HData[6];
extern struct ldata_s *LDATA, LData[44];
extern char *LevelName[44][6], *HubName[6][6], *tBESTTIME[6];
extern char *tRESUME[6], *tOPTIONS[6], *tWARPROOM[6], *tQUIT[6], *tRESTARTTRIAL[6], *tYES[6], *tNO[6];
extern char *tCRYSTALS[6], *tGEMS[6], *tRELICS[6];
extern char *tON[6], *tOFF[6], *tSURROUND[6], *tLANGUAGE[6], *LanguageName[6], *tSNEAKSHOES[6];
extern struct powerdata_s PData[6];
extern u8 temp_surround, temp_music_volume;
extern s32 game_music;
extern f32 musicvol_mul;
extern struct crateeditor_s crate_list[];
extern struct nugscn_s *crate_scene;
int NuPs2ScreenSwap(int vsync);
void InitObjectTable(void);
void MiniGameReset(void);
void tbInit(void);
void GameAudioUpdate(void);
void GetMenuInfo(struct cursor_s *cursor);
void ProcMenu(struct cursor_s *cursor, struct nupad_s *pad);
void NewMenu(struct cursor_s *cursor, s32 menu, s32 y, s32 level);
void DoInput(void);
void GameTiming(void);
void OpenGame(void);
void CalculateGamePercentage(struct game_s *game);
s32 HubFromLevel(s32 level);
void HubSelect(struct creature_s *c);
void MakeTimeI(s32 time, s32 hours, char *txt);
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
#define L2 0x1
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

static void autosave(const char *root)
{
    char dir[1024];
    SDL_snprintf(dir, sizeof(dir), "%s/", root);
    play(14);
    nw_autosave_leave();
    to_row(NW_ROW_AUTOSAVE);
    tap(CROSS);
    CHECK(!nw_autosave_enabled());
    leave();

    CHECK(nw_paths_remove_tree(root) && SDL_CreateDirectory(root));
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

static void native_pauses_by_itself(void)
{
    play(14);
    CHECK(nw_native_pause() && Cursor.menu == 3 && pause_dir == 1);
    ticks(FULL + 2);
    CHECK(Cursor.menu == NW_MENU_NATIVE && Paused == FULL && nw_native_pause() && Paused == FULL);
    tick(CROSS);
    CHECK(!nw_native_pause());
    resumed();
    fadeval = 1;
    CHECK(!nw_native_pause() && Cursor.menu == -1);
    fadeval = 0;
    Demo = 1;
    CHECK(nw_native_pause() && Cursor.menu == -1 && pause_dir == 0);
    Demo = 0;
    play(0x25);
    CHECK(nw_native_pause() && Cursor.menu == -1 && pause_dir == 0);

    play(14);
    nw_gameplay_rest();
    nw_gameplay_swap();
    CHECK(Cursor.menu == 3 && pause_dir == 1);
    play(14);
    fadeval = 1;
    nw_gameplay_rest();
    for (int i = 0; i < 30; i++) {
        nw_gameplay_swap();
    }
    CHECK(Cursor.menu == -1);
    fadeval = 0;
    nw_gameplay_swap();
    CHECK(Cursor.menu == 3 && pause_dir == 1);
    play(14);
    nw_gameplay_swap();
    CHECK(Cursor.menu == -1);

    play(14);
    pause();
    tick(START);
    CHECK(pause_dir == 2);
    nw_gameplay_rest();
    nw_gameplay_swap();
    for (int i = 0; i < 60 && Cursor.menu != 3; i++) {
        tick(0);
        nw_gameplay_swap();
    }
    CHECK(Cursor.menu == 3 && pause_dir == 1 && Paused == 0);
    play(14);
    nw_gameplay_swap();
    CHECK(Cursor.menu == -1);
}

static void update_from_title(void)
{
    static const struct {
        NwUpdateNotice notice;
        bool asked;
    } cases[] = { { NW_UPDATE_QUIET, false }, { NW_UPDATE_OUT, true }, { NW_UPDATE_LOADS, false },
                  { NW_UPDATE_FAILS, true },  { NW_UPDATE_FULL, true } };
    for (size_t i = 0; i < SDL_arraysize(cases); i++) {
        nw_update_show(&(NwUpdateState){ .notice = cases[i].notice });
        play(14);
        Cursor = open_menu(0);
        ticks(8);
        CHECK(Cursor.menu == 0 && !nw_update_asked());
        tap(L2);
        CHECK(Cursor.menu == 0 && nw_update_asked() == cases[i].asked);
        Cursor = open_menu(3);
        ticks(8);
        tap(L2);
        CHECK(!nw_update_asked());
    }
    nw_update_show(&(NwUpdateState){ .notice = NW_UPDATE_QUIET });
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

static void locks(void)
{
    static struct creature_s far_away;
    const struct game_s was = Game;
    int open = 0, closed = 0;
    play(0x25);
    far_away.obj.pos = far_away.obj.oldpos = (struct nuvec_s){ 1000.0f, 1000.0f, 1000.0f };
    jonframe1 = 1;
    for (int k = 0; k < 8 * 8 * 31; k++) {
        NwProgress p;
        Game.relics = (u8)(k % 31);
        for (int r = 0; r < NW_ROOMS; r++) {
            Game.hub[r].flags = (u8)(k / 31 % 8 + r * (k / 31 / 8));
        }
        for (size_t i = 0; i < SDL_arraysize(Game.level); i++) {
            Game.level[i].flags = (u16)made_up();
        }
        nw_menusave_progress(&p, 0x25);
        HubSelect(&far_away);
        for (int i = 0; i < NW_ROOMS * NW_ROOM_CARDS; i++) {
            const NwLevelCard *c = &p.room[i / NW_ROOM_CARDS].card[i % NW_ROOM_CARDS];
            CHECK(c->open == (hublevelopen[i / NW_ROOM_CARDS][i % NW_ROOM_CARDS] != 0));
            open += c->open;
            closed += c->level >= 0 && !c->open;
        }
    }
    CHECK(open > 10000 && closed > 10000);
    Game = was;
}

static void what_a_level_has(void)
{
    const struct game_s was = Game;
    NwProgress p;
    int cards[SDL_arraysize(Game.level)] = { 0 };
    OpenGame();
    nw_menusave_progress(&p, 14);
    for (int i = 0; i < NW_ROOMS * NW_ROOM_CARDS; i++) {
        const NwLevelCard *c = &p.room[i / NW_ROOM_CARDS].card[i % NW_ROOM_CARDS];
        if (c->level < 0) {
            continue;
        }
        const u16 flags = Game.level[c->level].flags;
        cards[c->level]++;
        CHECK(HubFromLevel(c->level) == i / NW_ROOM_CARDS && c->boss == ((LData[c->level].flags & 2) != 0));
        CHECK(c->can.crystal == ((flags & 8) != 0) && c->can.crate_gem == ((flags & 0x10) != 0));
        CHECK(c->can.relic == ((flags & 7) != 0) && c->beaten == ((flags & 0x800) != 0) && c->open);
        CHECK((c->can.gem ? 0x20u << (c->can.gem - NW_LEVEL_GEM_CLEAR) : 0) == (flags & 0x7E0u));
        CHECK(memcmp(&c->can, &c->won, sizeof(c->can)) == 0);
        for (int g = 0; g < 3 && !c->boss; g++) {
            CHECK(c->time.grade[g] == (int)LData[c->level].time[g] && c->time.grade[g] > 0);
        }
    }
    for (int i = 0; i < (int)SDL_arraysize(cards); i++) {
        CHECK(cards[i] == (Game.level[i].flags != 0));
    }
    Game = was;
}

static void times(void)
{
    char ours[16], game[32];
    for (int i = 0; i < 200000; i++) {
        const int time = i < 40000 ? i + 1 : (int)(made_up() % 1799999) + 1;
        nw_card_time(ours, sizeof(ours), time);
        MakeTimeI(time, 0, game);
        if (strcmp(ours, game) != 0) {
            fprintf(stderr, "%d: \"%s\", the game: \"%s\"\n", time, ours, game);
            failures++;
            break;
        }
    }
    nw_card_time(ours, sizeof(ours), 0);
    CHECK(strcmp(ours, "-:--.--") == 0);
}

static void play_a_level(const char *root)
{
    char dir[1024];
    const struct game_s was = Game;
    SDL_snprintf(dir, sizeof(dir), "%s/", root);
    CHECK(nw_paths_remove_tree(root) && SDL_CreateDirectory(root));
    nw_saves_init(dir);
    for (int k = 0; k < 3; k++) {
        play(k == 1 ? 0x25 : 14);
        Hub = k == 1 ? 1 : -1;
        last_hub = 3;
        for (int r = 0; r < NW_ROOMS; r++) {
            Game.hub[r].flags = 7;
        }
        memset(Game.level, 0, sizeof(Game.level));
        nw_autosave_new(true);
        nw_autosave_finish();
        plr_items = 7;
        new_lev_flags = k == 1 ? 0 : 0x18;
        plr_lives.count = 9;
        pause();
        tap(DOWN);
        tap(DOWN);
        tap(CROSS);
        tap(k == 1 ? DOWN : LEFT);
        tick(CROSS);
        if (k != 1) {
            CHECK(new_level == -1);
            tick(0);
            tap(k == 0 ? CROSS : RIGHT);
            tap(CROSS);
            if (k == 0) {
                CHECK(new_level == -1 && Hub == -1);
                tap(RIGHT);
                tap(CROSS);
            }
        }
        const int level = k == 1 ? 18 : 10;
        CHECK(new_level == level && Hub == HubFromLevel(level) && new_mode == -1 && TimeTrial == 0);
        CHECK(Cursor.menu == NW_MENU_NATIVE && Paused == FULL && plr_items == 7 && last_hub == 3);
        nw_autosave_finish();
        struct game_s saved;
        NwSaveNames names;
        NwSaveTime at;
        NwSaveMeta meta;
        CHECK(nw_save_load_meta(dir, NW_SAVE_GAMES + k, 0, nw_saves_levels(), (uint8_t *)&saved, &names, &at, &meta) ==
              NW_SAVE_OK);
        CHECK(saved.lives == 9 && saved.level[14].flags == 0 && saved.level[level].flags == 0 && saved.percent == 0);
        CHECK(memcmp(saved.level, Game.level, sizeof(saved.level)) == 0);
        nw_autosave_leave();
    }
    plr_items = new_lev_flags = 0;
    nw_saves_init(NULL);
    Game = was;

    play(0x25);
    Hub = 0;
    Game.hub[0].flags = 7;
    new_lev_flags = 1;
    pause();
    tap(DOWN);
    tap(DOWN);
    tap(CROSS);
    tap(CROSS);
    CHECK(new_level == -1);
    new_lev_flags = 0;
    tap(CROSS);
    CHECK(new_level == HData[0].level[0]);
    Game = was;
}

static NwPresenceSnap at(int level)
{
    return (NwPresenceSnap){ .valid = true, .level = level, .hub = -1, .cutmovie = -1, .menu = -1 };
}

static void lower_screen_kinds(void)
{
    static const int dark[] = { -1, 0x23, 0x24, 0x26, 0x27, 0x28, 0x29, 0x2A, 0x2B };
    NwPresenceSnap s = at(0x25);
    CHECK(nw_lowerscreen_kind(&s) == NW_LOWER_ROOM);
    s.hub = 2;
    s.paused = true;
    CHECK(nw_lowerscreen_kind(&s) == NW_LOWER_ROOM);
    for (int level = 0; level < NW_LEVELS; level++) {
        s = at(level);
        CHECK(nw_lowerscreen_kind(&s) == NW_LOWER_LEVEL);
    }
    s.paused = s.time_trial = true;
    s.bonus = 2;
    CHECK(nw_lowerscreen_kind(&s) == NW_LOWER_LEVEL);
    for (size_t i = 0; i < SDL_arraysize(dark); i++) {
        s = at(dark[i]);
        CHECK(nw_lowerscreen_kind(&s) == NW_LOWER_DARK);
    }
    for (int level = 1; level <= 0x25; level += 0x24) {
        NwPresenceSnap off[] = { at(level), at(level), at(level), at(level), at(level), at(level), at(level) };
        off[0].valid = false;
        off[1].demo = true;
        off[2].loading = true;
        off[3].minigame = true;
        off[4].cutmovie = 0;
        off[5].cutmovie = 3;
        off[6].game_mode = 1;
        for (size_t i = 0; i < SDL_arraysize(off); i++) {
            CHECK(nw_lowerscreen_kind(&off[i]) == NW_LOWER_DARK);
        }
    }
}

static NwLower lower_now(void)
{
    NwLower l;
    nw_presence_swap();
    nw_lowerscreen_read(&l);
    return l;
}

static void lower_screen_room(void)
{
    NwProgress p;
    play(0x25);
    memcpy(Game.name, "  AB    ", sizeof(Game.name));
    for (size_t i = 0; i < SDL_arraysize(Game.level); i++) {
        Game.level[i].flags = (u16)made_up();
    }
    Game.gembits = 0x15;
    nw_menusave_progress(&p, 0x25);
    const NwLower l = lower_now();
    CHECK(l.kind == NW_LOWER_ROOM && strcmp(l.title, "AB") == 0 && strcmp(p.name, "AB") == 0);
    CHECK(l.percent.won == p.percent.won && l.crystals.won == p.crystals.won && l.relics.won == p.relics.won);
    CHECK(l.crate_gems.won == p.crate_gems.won && l.clear_gems.won == p.clear_gems.won && l.grades == p.grades);
    CHECK(l.percent.all == 106 && l.crystals.all == 25 && l.relics.all == 30 && l.crate_gems.all == 30);
    for (int g = 0; g < NW_LEVEL_GEM_COUNT; g++) {
        CHECK(l.gem[g] == p.gem[g]);
    }
    for (int i = 0; i < p.grades; i++) {
        CHECK(l.grade_won[i] == p.grade[i].won && l.grade_object[i] == p.grade[i].object);
    }
    CHECK(strcmp(l.crystals_word, tCRYSTALS[0]) == 0 && strcmp(l.relics_word, tRELICS[0]) == 0);
    memcpy(Game.name, "        ", sizeof(Game.name));
    CHECK(lower_now().kind == NW_LOWER_ROOM && !lower_now().title[0]);
    Game.language = 1;
    CHECK(lower_now().language == 1 && strcmp(lower_now().crystals_word, tCRYSTALS[1]) == 0);
}

static void lower_screen_level(void)
{
    play(14);
    NwLower l = lower_now();
    CHECK(l.kind == NW_LOWER_LEVEL && strcmp(l.title, LevelName[14][0]) == 0 && l.counted && !l.coco);
    CHECK(l.crates.won == 12 && l.crates.all == 80 && l.lives == 5);
    Bonus = 2;
    l = lower_now();
    CHECK(l.kind == NW_LOWER_LEVEL && l.crates.won == 3 && l.crates.all == 21 && l.lives == 7);
    Bonus = 1;
    CHECK(lower_now().crates.won == 12 && lower_now().lives == 5);
    Bonus = 0;
    TimeTrial = 1;
    l = lower_now();
    CHECK(l.kind == NW_LOWER_LEVEL && !l.counted && l.crates.won == 0 && l.crates.all == 0 && l.lives == 5);
    TimeTrial = 0;
    LData[14].flags = 2;
    l = lower_now();
    CHECK(l.kind == NW_LOWER_LEVEL && !l.counted && l.crates.all == 0 && l.lives == 5);
    LData[14].flags = 0;
    LData[14].character = 1;
    CHECK(lower_now().coco && lower_now().counted);
    LData[14].character = 0;
    Paused = 1;
    CHECK(lower_now().kind == NW_LOWER_LEVEL && lower_now().crates.won == 12);
    Paused = 0;
}

static void lower_screen_dark(void)
{
    play(14);
    Demo = 1;
    CHECK(lower_now().kind == NW_LOWER_DARK);
    Demo = 0;
    cutmovie = 3;
    CHECK(lower_now().kind == NW_LOWER_DARK);
    cutmovie = -1;
    bgload_complete = 0;
    CHECK(lower_now().kind == NW_LOWER_DARK);
    bgload_complete = 1;
    CHECK(lower_now().kind == NW_LOWER_LEVEL);
    for (Level = 35; Level < 44; Level++) {
        CHECK(lower_now().kind == (Level == 0x25 ? NW_LOWER_ROOM : NW_LOWER_DARK));
    }
}

typedef struct LowerShown {
    SDL_AtomicInt count;
    uint8_t corner[4];
} LowerShown;

static void lower_shown(void *user, const NwSoftImage *picture)
{
    LowerShown *s = user;
    memcpy(s->corner, picture->rgba, 4);
    SDL_AddAtomicInt(&s->count, 1);
}

static struct nugscn_s *lower_crate(void)
{
    static uint32_t tri[3] = { 0, 1, 2 };
    static NwVifVertex v[3] = { { .pos = { 0.0f } }, { .pos = { 1.0f } }, { .pos = { 0.0f, 1.0f } } };
    static NwGpuMesh mesh = { .mesh = { .verts = v, .tris = tri, .nverts = 3, .ntris = 1 } };
    static struct numtl_s mtl;
    static struct nugeom_s geom = { .mtl = &mtl, .dmastream = &mesh };
    static struct nugobj_s gobj = { .geom = &geom }, *gobjs = &gobj;
    static struct nuinstance_s instance;
    static struct nuspecial_s special = { .instance = &instance };
    static struct nugscn_s scene = { .numgobj = 1, .gobjs = &gobjs, .numspecial = 1, .specials = &special };
    special.name = crate_list[5].name;
    return &scene;
}

static uint32_t lower_corner(LowerShown *s, int count)
{
    for (int k = 0; k < 500 && SDL_GetAtomicInt(&s->count) < count; k++) {
        SDL_Delay(10);
    }
    CHECK(SDL_GetAtomicInt(&s->count) == count);
    return (uint32_t)s->corner[0] << 24 | (uint32_t)s->corner[1] << 16 | (uint32_t)s->corner[2] << 8 | s->corner[3];
}

static void lower_screen_pictures(void)
{
    LowerShown s;
    play(14);
    const struct game_s game = Game;
    const struct creature_s crash = Character[0];
    const s32 seed = qseed;
    tbInit();
    ps2video_novsync = fadeval = 1;
    SDL_zero(s);
    crate_scene = lower_crate();
    MiniGameReset();
    InitObjectTable();
    CHECK(!nw_lowerview_has_model(NW_MODEL_CRATE));
    nw_lowerview_start(lower_shown, &s);
    nw_lowerview_size(62, 54);
    NuPs2ScreenSwap(1);
    CHECK(!nw_lowerview_has_model(NW_MODEL_CRATE));
    ResetPanelDebris();
    cutmovie = 0;
    NuPs2ScreenSwap(1);
    CHECK(!nw_lowerview_has_model(NW_MODEL_CRATE));
    cutmovie = -1;
    NuPs2ScreenSwap(1);
    CHECK(nw_lowerview_has_model(NW_MODEL_CRATE));
    CHECK(lower_corner(&s, 1) == 0x000000FFu);
    nw_lowerview_lettered();
    NuPs2ScreenSwap(1);
    CHECK(lower_corner(&s, 2) == 0x070B18FFu);
    Demo = 1;
    NuPs2ScreenSwap(1);
    CHECK(lower_corner(&s, 3) == 0x000000FFu);
    Demo = 0;
    NuPs2ScreenSwap(1);
    CHECK(lower_corner(&s, 4) == 0x070B18FFu);
    nw_profile.loading_minigame = true;
    MiniGameReset();
    nw_profile.loading_minigame = false;
    Level = 8;
    NuPs2ScreenSwap(1);
    CHECK(lower_corner(&s, 5) == 0x000000FFu);
    NuPs2ScreenSwap(1);
    nw_lowerview_stop();
    CHECK(SDL_GetAtomicInt(&s.count) == 5);
    Level = 14;
    nw_lowerview_size(62, 54);
    InitObjectTable();
    CHECK(nw_lowerview_has_model(NW_MODEL_CRATE));
    crate_scene = NULL;
    nw_lowerview_stop();
    ps2video_novsync = fadeval = 0;
    CHECK(memcmp(&game, &Game, sizeof(game)) == 0 && memcmp(&crash, &Character[0], sizeof(crash)) == 0);
    CHECK(qseed == seed && plr_crates.count == 12 && plr_lives.count == 5);
}

static void lower_screen(void)
{
    const struct game_s was = Game;
    const struct ldata_s ldata = LData[14];
    char *name = LevelName[14][0], *words[2][2];
    for (int k = 0; k < 2; k++) {
        words[k][0] = tCRYSTALS[k];
        words[k][1] = tRELICS[k];
    }
    LevelName[14][0] = "GOLD RUSH";
    tCRYSTALS[0] = "CRYSTALS";
    tCRYSTALS[1] = "CRISTAUX";
    tRELICS[0] = tRELICS[1] = "RELICS";
    LData[14].flags = 0;
    LData[14].character = 0;
    bgload_complete = 1;
    plr_crates.count = 12;
    plr_lives.count = 5;
    DESTRUCTIBLECRATECOUNT = 80;
    DESTRUCTIBLEBONUSCRATECOUNT = 21;
    bonus_crates_destroyed = 3;
    bonus_lives = 7;
    lower_screen_kinds();
    lower_screen_room();
    lower_screen_level();
    lower_screen_dark();
    lower_screen_pictures();
    for (int k = 0; k < 2; k++) {
        tCRYSTALS[k] = words[k][0];
        tRELICS[k] = words[k][1];
    }
    LevelName[14][0] = name;
    LData[14] = ldata;
    plr_crates.count = plr_lives.count = 0;
    DESTRUCTIBLECRATECOUNT = DESTRUCTIBLEBONUSCRATECOUNT = bonus_crates_destroyed = bonus_lives = 0;
    bgload_complete = 0;
    Level = 1;
    Game = was;
}

#define FRAMES 3000

static struct {
    uint64_t seq;
    const NwGpuTex *tex[NW_ROOM_CARDS + 1];
} drawn[FRAMES];

static struct {
    SDL_malloc_func malloc;
    SDL_calloc_func calloc;
    SDL_realloc_func realloc;
    SDL_free_func free;
} heap;

static SDL_AtomicInt blocks;

static void *SDLCALL blocks_malloc(size_t size)
{
    void *p = heap.malloc(size);
    SDL_AddAtomicInt(&blocks, p != NULL);
    return p;
}

static void *SDLCALL blocks_calloc(size_t n, size_t size)
{
    void *p = heap.calloc(n, size);
    SDL_AddAtomicInt(&blocks, p != NULL);
    return p;
}

static void *SDLCALL blocks_realloc(void *was, size_t size)
{
    void *p = heap.realloc(was, size);
    SDL_AddAtomicInt(&blocks, !was && p);
    return p;
}

static void SDLCALL blocks_free(void *p)
{
    SDL_AddAtomicInt(&blocks, p ? -1 : 0);
    heap.free(p);
}

static int picture_file(int level)
{
    return level % 11 == 3 ? 0 : level % 11 == 7 ? 1 : level % 5 == 0 ? 2 : 3;
}

static void picture_colour(int level, uint8_t c[4])
{
    c[0] = (uint8_t)(level * 7 + 10);
    c[1] = (uint8_t)(255 - level);
    c[2] = (uint8_t)level;
    c[3] = 128;
}

static void picture_path(const char *root, int level, char *path, size_t size)
{
    SDL_snprintf(path, size, "%s/previews/%s%s.png", root, SDL_strrchr(LData[level].path, '\\') + 1,
                 LData[level].flags & 2 ? "_boss" : "");
}

static void picture_write(const char *path, int level, int kind)
{
    uint8_t c[4];
    picture_colour(level, c);
    SDL_Surface *s = SDL_CreateSurface(kind == 2 ? 2600 : 300, kind == 2 ? 1900 : 213, SDL_PIXELFORMAT_RGBA32);
    CHECK(s && SDL_FillSurfaceRect(s, NULL, SDL_MapSurfaceRGBA(s, c[0], c[1], c[2], 255)) && SDL_SavePNG(s, path));
    SDL_DestroySurface(s);
}

static void picture_files(const char *root)
{
    char path[1024];
    SDL_snprintf(path, sizeof(path), "%s/previews", root);
    CHECK(nw_paths_remove_tree(root) && SDL_CreateDirectory(path));
    for (int level = 0; level < NW_LEVELS; level++) {
        const int kind = picture_file(level);
        picture_path(root, level, path, sizeof(path));
        if (kind == 1) {
            CHECK(SDL_SaveFile(path, "none", 4));
        } else if (kind > 1) {
            picture_write(path, level, kind);
        }
    }
}

static void picture_list(NwPaint *p, int room, int chosen)
{
    nw_paint_begin(p, 1280.0f, nw_menupaint_letters);
    for (int i = -1; i < NW_ROOM_CARDS - (room == NW_ROOMS - 1); i++) {
        nw_paint_picture(p, (uint32_t)(i + 1), HData[room].level[i < 0 ? chosen : i], 0.0f, 0.0f, 10.0f, 10.0f,
                         0xFFFFFFFFu);
    }
}

static void picture_render(int frames)
{
    static NwGpuJob *jobs;
    static uint32_t cap;
    const NwPacket *prev, *p = nw_packet_take_pair(&prev);
    const uint32_t n = nw_gpu_take(p->seq, &jobs, &cap);
    for (uint32_t i = 0; i < n; i++) {
        if (jobs[i].op != NW_GPU_FREE_TEX) {
            continue;
        }
        NwGpuTex *t = jobs[i].obj;
        for (int f = 0; f < frames; f++) {
            for (size_t k = 0; k < SDL_arraysize(drawn[f].tex) && drawn[f].seq >= p->seq; k++) {
                CHECK(drawn[f].tex[k] != t);
            }
        }
        nw_tex_free(&t->tex);
        SDL_free(t);
    }
}

static void picture_frame(const NwPaint *p, int frame, uint64_t *last)
{
    const uint64_t before = nw_menupics_ready();
    nw_menupics_want(p);
    const uint64_t now = nw_menupics_ready();
    uint64_t asked = 0;
    int tids[NW_ROOM_CARDS + 1];
    memset(&drawn[frame], 0, sizeof(drawn[frame]));
    for (int i = 0; i < p->n; i++) {
        const int level = p->item[i].picture;
        NwMenuPic pic = { 0 };
        const bool there = nw_menupics_get(level, &pic);
        asked |= UINT64_C(1) << level;
        CHECK(there == ((now >> level & 1) != 0) && (!there || picture_file(level) > 1));
        CHECK(there || !((before & *last) >> level & 1));
        tids[i] = pic.tid;
        if (!there) {
            continue;
        }
        const NwGpuTex *t = drawn[frame].tex[i] = nw_rndr_texture(pic.tid);
        uint8_t c[4];
        picture_colour(level, c);
        CHECK(t && t->tex.nlevels > 1 && memcmp(t->tex.levels[t->tex.nlevels - 1].texels, c, 4) == 0);
        CHECK(t && pic.width == (int)t->tex.levels[0].width && pic.height == (int)t->tex.levels[0].height);
        CHECK(pic.width == (picture_file(level) == 2 ? 1024 : 300));
        for (int j = 0; j < i; j++) {
            CHECK((tids[j] == pic.tid) == (p->item[j].picture == level));
        }
    }
    *last = asked;
    if (frame && made_up() % 3 == 0) {
        picture_render(frame);
    }
    drawn[frame].seq = nw_packet_publish(0);
}

static void picture_level_start(void)
{
    NuTexInit();
    NuMtlRelease();
    CHECK(nw_menupics_ready() == 0);
}

static bool picture_wanted(const NwPaint *list, int level)
{
    for (int i = 0; i < 60; i++) {
        nw_menupics_want(list);
        SDL_Delay(1);
    }
    return nw_menupics_ready() >> level & 1;
}

static void pictures(const char *root)
{
    static NwPaint list;
    char path[1024];
    int memory = 0;
    SDL_GetMemoryFunctions(&heap.malloc, &heap.calloc, &heap.realloc, &heap.free);
    CHECK(SDL_SetMemoryFunctions(blocks_malloc, blocks_calloc, blocks_realloc, blocks_free));
    picture_files(root);
    nw_previews_init(root);
    for (int run = 0; run < 6; run++) {
        const bool fast = run & 1;
        const int frames = fast ? FRAMES / 3 : FRAMES;
        int room = 0, chosen = 0, changes = 0;
        uint64_t last = 0;
        picture_level_start();
        for (int f = 0; f < frames; f++) {
            if (made_up() % (fast ? 40 : 90) == 0) {
                room = (room + (made_up() & 1 ? 1 : NW_ROOMS - 1)) % NW_ROOMS;
                changes++;
            }
            chosen = made_up() % 8 == 0 ? (int)(made_up() % 5) : chosen;
            if (made_up() % 400 == 0) {
                picture_level_start();
                last = 0;
            }
            picture_list(&list, room, chosen);
            picture_frame(&list, f, &last);
            if (made_up() % 3 == 0) {
                picture_render(f + 1);
            }
            if (fast) {
                SDL_Delay(2);
            }
        }
        for (int i = 0; i < 2000; i++) {
            bool all = true;
            picture_frame(&list, frames - 1, &last);
            for (int k = 0; k < list.n; k++) {
                all &= picture_file(list.item[k].picture) < 2 || (nw_menupics_ready() >> list.item[k].picture & 1);
            }
            if (all) {
                break;
            }
            CHECK(i < 1999);
            SDL_Delay(1);
        }
        CHECK(changes > 10);
        picture_level_start();
        for (int i = 0; i < 3; i++) {
            nw_packet_publish(0);
            picture_render(0);
        }
        CHECK(run < 2 || SDL_GetAtomicInt(&blocks) == memory);
        memory = SDL_GetAtomicInt(&blocks);
    }

    int large = 0;
    while (picture_file(large) != 2 || LData[large].hub < 0) {
        large++;
    }
    nw_paint_begin(&list, 1280.0f, nw_menupaint_letters);
    nw_paint_picture(&list, 0, large, 0.0f, 0.0f, 10.0f, 10.0f, 0xFFFFFFFFu);
    nw_menupics_want(&list);
    picture_level_start();
    memory = SDL_GetAtomicInt(&blocks);
    SDL_Delay(500);
    CHECK(SDL_GetAtomicInt(&blocks) == memory);

    uint64_t last = 0;
    const int some = HData[0].level[4];
    CHECK(picture_file(some) > 1);
    picture_level_start();
    picture_list(&list, 0, 4);
    for (int i = 0; i < 2000 && !nw_menupics_ready(); i++) {
        picture_frame(&list, 0, &last);
        SDL_Delay(1);
    }
    CHECK(nw_menupics_ready() >> some & 1);
    nw_paint_begin(&list, 1280.0f, nw_menupaint_letters);
    int missing = -1;
    for (int level = 0; level < NW_LEVELS; level++) {
        missing = picture_file(level) == 0 && !(LData[level].flags & 2) && LData[level].hub >= 0 ? level : missing;
    }
    CHECK(missing >= 0);
    nw_paint_picture(&list, 0, missing, 0.0f, 0.0f, 10.0f, 10.0f, 0xFFFFFFFFu);
    picture_path(root, missing, path, sizeof(path));
    for (int k = 0; k < 2; k++) {
        CHECK(picture_wanted(&list, missing) == (k == 1));
        picture_write(path, missing, 3);
        CHECK(picture_wanted(&list, missing) == (k == 1));
        picture_level_start();
    }
    CHECK(SDL_RemovePath(path) && !picture_wanted(&list, missing));
    picture_write(path, missing, 3);
    CHECK(!picture_wanted(&list, missing));
    play(14);
    pause();
    CHECK(picture_wanted(&list, missing));
    leave();
    picture_level_start();

    uint64_t twelve = 0;
    nw_paint_begin(&list, 1280.0f, nw_menupaint_letters);
    for (int level = 0; level < NW_LEVELS && list.n < 14; level++) {
        if (picture_file(level) == 3) {
            nw_paint_picture(&list, (uint32_t)level, level, 0.0f, 0.0f, 10.0f, 10.0f, 0xFFFFFFFFu);
        }
    }
    for (int i = 0; i < 400; i++) {
        nw_menupics_want(&list);
        twelve = i == 340 ? nw_menupics_ready() : twelve;
        CHECK(i < 340 || nw_menupics_ready() == twelve);
        SDL_Delay(1);
    }
    int ready = 0;
    for (int level = 0; level < NW_LEVELS; level++) {
        ready += (int)(twelve >> level & 1);
    }
    CHECK(list.n == 14 && ready == NW_MENUPICS);
    picture_level_start();

    nw_previews_init(NULL);
    for (int i = 0; i < 20; i++) {
        nw_menupics_want(&list);
        SDL_Delay(1);
    }
    CHECK(nw_menupics_ready() == 0);
    picture_level_start();
    CHECK(SDL_SetMemoryFunctions(heap.malloc, heap.calloc, heap.realloc, heap.free));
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

static void layout_levels(NwMenuIn *in, NwProgress *p)
{
    static const float widths[] = { 960.0f, 1120.0f, 1280.0f, 1706.0f, 2560.0f };
    static NwPaint paint;
    const struct game_s was = Game;
    const NwMenuIn before = *in;
    for (int k = 0; k < (int)SDL_arraysize(widths) * 8; k++) {
        const int save = k / 2 % 4;
        OpenGame();
        for (int i = 0; i < NW_LEVELS; i++) {
            Game.level[i].flags &= (u16)(save == 0 ? 0 : save == 3 ? 0xFFFF : made_up() & (made_up() | 0x18));
            Game.level[i].time[0].itime = save == 0 ? 0 : save == 3 ? 1799999 : made_up() % 200000;
        }
        for (int r = 0; r < NW_ROOMS; r++) {
            Game.hub[r].flags = (u8)(save == 0 ? 0 : save == 3 ? 7 : made_up() & 7);
        }
        nw_menusave_progress(p, 14);
        SDL_strlcpy(p->name, "WWWWWWWW", sizeof(p->name));
        in->width = widths[k / 8];
        in->pictures = k & 1 ? UINT64_MAX : 0;
        for (int i = 0; i < NW_ROOMS * NW_ROOM_CARDS; i++) {
            p->start = (NwPlace){ i / NW_ROOM_CARDS, i % NW_ROOM_CARDS };
            if (p->room[p->start.room].card[p->start.card].level < 0) {
                continue;
            }
            NwMenu menu;
            char what[96];
            nw_menu_open(&menu, in, NW_SCREEN_LEVELS, 0);
            nw_menu_draw(&menu, in, &paint);
            SDL_snprintf(what, sizeof(what), "room %d, card %d, language %d, width %.0f, save %d", p->start.room,
                         p->start.card, in->language, in->width, save);
            layout_letters(&paint, what);
        }
    }
    *in = before;
    Game = was;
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
                for (int i = 0; i < NW_LEVELS; i++) {
                    words.levels[i] = LevelName[i][l];
                }
                for (int i = 0; i < NW_ROOMS; i++) {
                    words.rooms[i] = HubName[i][l];
                }
                words.best_time = tBESTTIME[l];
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
                    if (!won && level == 14 && k == 0) {
                        layout_levels(&in, &p);
                        nw_menusave_progress(&p, level);
                        SDL_strlcpy(p.name, wide, sizeof(p.name));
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
    native_pauses_by_itself();
    native_disturbed();
    update_from_title();
    progress();
    locks();
    what_a_level_has();
    times();
    layout();
    whole_picture();
    if (argc == 2) {
        play_a_level(argv[1]);
        pictures(argv[1]);
    }
    lower_screen();
    SDL_Quit();
    return failures ? 1 : 0;
}
