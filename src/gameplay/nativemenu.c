#include "gameplay/nativemenu.h"

#include <SDL3/SDL.h>

#include "nu_port.h"
#include "nu_types.h"
#include "game/creature.h"
#include "game/game.h"
#include "game/gametypes.h"
#include "gameplay/gameplay.h"
#include "gameplay/menupaint.h"
#include "gameplay/menupics.h"
#include "gameplay/menusave.h"
#include "menus/link.h"
#include "menus/menu.h"
#include "menus/options.h"
#include "menus/progress.h"
#include "nups2/ps2ctl.h"
#include "port/autosave.h"
#include "port/menu.h"

/* Declared by no header. */
extern struct cursor_s Cursor;
extern struct game_s Game;
extern struct ldata_s *LDATA;
extern struct nupad_s *Pad[2];
extern char *LevelName[44][6], *HubName[6][6], *tBESTTIME[6];
extern char *tRESUME[6], *tOPTIONS[6], *tWARPROOM[6], *tQUIT[6], *tRESTARTTRIAL[6], *tYES[6], *tNO[6];
extern char *tCRYSTALS[6], *tGEMS[6], *tRELICS[6];
extern char *tON[6], *tOFF[6], *tSURROUND[6], *tLANGUAGE[6], *LanguageName[6];
extern u8 temp_surround, temp_music_volume;
extern s32 Level, TimeTrial, GameMode, Paused, pause_dir, PLAYERCOUNT, LivesLost;
extern s32 new_mode, new_level, fadeval, editor_active, cutmovie, stick_bits, stick_bits_db, last_hub, boss_dead;
extern s32 Hub, Demo;
extern u16 new_lev_flags;
extern int cut_on;
extern u64 LBIT;
extern f32 tumble_time, tumble_duration;
void GameSfx(s32 sfx, struct nuvec_s *pos);
void PauseGame(void);
void ResetCheckpoint(s32 iRAIL, s32 iALONG, f32 fALONG, struct nuvec_s *pos);
void GameAudioUpdate__retail(void);
s32 HubFromLevel(s32 level);

#define NW_MENU_PAUSE 3
#define NW_MENU_SOUND 5
#define NW_MENU_SOUND_MUSIC 2
#define NW_LEVEL_HUB 0x25
#define NW_LEVEL_TITLE 0x23
#define NW_PAUSED NW_HZ(25, 30)
#define NW_PAD_PAGE 0xA0
#define NW_PAD_START 0x800
#define NW_PAD_DIRECTIONS 0xF000

static struct {
    bool on;
    NwMenu menu;
    int under;
    int language;
    uint32_t tick;
    uint16_t page;
    NwProgress progress;
    NwGameWords words;
    NwMenuView view;
} nw_native;

bool nw_native_on(void)
{
    if (!nw_menu_is_open(&nw_native.menu) && Paused <= 1 && pause_dir != 2) {
        nw_native.on = nw_profile.native_menus && (u32)Game.language < NW_WORD_LANGUAGES;
    }
    return nw_native.on;
}

static bool nw_native_counted(void)
{
    return false;
}

static void nw_native_speak(int l)
{
    nw_native.language = l;
    nw_native.words = (NwGameWords){
        .level = Level == NW_LEVEL_HUB                     ? tWARPROOM[l]
                 : (u32)Level < SDL_arraysize(LevelName) ? LevelName[Level][l]
                                                         : "",
        .resume = tRESUME[l],
        .options = tOPTIONS[l],
        .warp_room = tWARPROOM[l],
        .quit = tQUIT[l],
        .restart_trial = tRESTARTTRIAL[l],
        .yes = tYES[l],
        .no = tNO[l],
        .crystals = tCRYSTALS[l],
        .gems = tGEMS[l],
        .relics = tRELICS[l],
        .on = tON[l],
        .off = tOFF[l],
        .surround = tSURROUND[l],
        .language = tLANGUAGE[l],
    };
    SDL_memcpy(nw_native.words.languages, LanguageName, sizeof(nw_native.words.languages));
    for (int room = 0; room < NW_ROOMS; room++) {
        nw_native.words.rooms[room] = HubName[room][l];
    }
    for (int level = 0; level < NW_LEVELS; level++) {
        nw_native.words.levels[level] = LevelName[level][l];
    }
    nw_native.words.best_time = tBESTTIME[l];
}

static NwMenuIn nw_native_in(void)
{
    if (nw_native.language != Game.language && (u32)Game.language < NW_WORD_LANGUAGES) {
        nw_native_speak(Game.language);
    }
    nw_link_view(&nw_native.view);
    nw_menusave_options(&nw_native.view.save);
    if (!Game.vibration) {
        nw_native.view.s.controls.rumble = 0;
    }
    return (NwMenuIn){
        .language = nw_native.language,
        .in_hub = Level == NW_LEVEL_HUB,
        .time_trial = TimeTrial != 0,
        .counted = nw_native_counted(),
        .awards = Level == NW_LEVEL_HUB && new_lev_flags != 0,
        .desktop = nw_menu_desktop(),
        .version = nw_menu_version(),
        .tick = nw_native.tick,
        .width = nw_menupaint_width(),
        .pictures = nw_menupics_ready(),
        .progress = &nw_native.progress,
        .view = &nw_native.view,
        .game = &nw_native.words,
        .measure = nw_menupaint_letters,
    };
}

static void nw_native_begin(struct cursor_s *cursor, int under, int screen, int arg)
{
    nw_native.under = under;
    nw_native.tick = 0;
    nw_native.page = 0;
    nw_native_speak(Game.language);
    nw_menusave_progress(&nw_native.progress, Level);
    nw_menupics_retry();
    NwMenuIn in = nw_native_in();
    nw_menu_open(&nw_native.menu, &in, screen, arg);
    nw_link_set_open(true);
    cursor->menu = NW_MENU_NATIVE;
}

static void nw_native_close(void)
{
    nw_menu_close(&nw_native.menu);
    nw_link_set_open(false);
}

static void nw_native_take(struct cursor_s *cursor)
{
    if (cursor->menu == NW_MENU_PAUSE && nw_native_on()) {
        nw_native_begin(cursor, NW_MENU_PAUSE, NW_SCREEN_PAUSE, 0);
    }
}

static bool nw_native_may_pause(void)
{
    if (!(LDATA->flags & 1) || new_mode != -1 || new_level != -1 || fadeval != 0 || editor_active || GameMode == 1 ||
        cutmovie != -1 || Paused != 0) {
        return false;
    }
    if (PLAYERCOUNT != 0 &&
        (player->obj.finished != 0 || (Level == NW_LEVEL_HUB && tumble_time < tumble_duration && last_hub != -1))) {
        return false;
    }
    return !NW_REV(0, (LBIT & 0x3E00000) != 0 && boss_dead == 2);
}

bool nw_native_open(int screen, int arg)
{
    if (!nw_native_on() || Cursor.wait || Cursor.menu == NW_MENU_NATIVE) {
        return false;
    }
    int under = Cursor.menu;
    if (under == -1) {
        if (!nw_native_may_pause()) {
            return false;
        }
        PauseGame();
        under = NW_MENU_PAUSE;
    }
    nw_native_begin(&Cursor, under, screen, arg);
    return true;
}

bool nw_native_pause(void)
{
    if (pause_dir == 2) {
        return false;
    }
    if (Paused != 0 || Demo != 0 || Level == NW_LEVEL_HUB || Cursor.menu != -1) {
        return true;
    }
    if (!nw_native_may_pause()) {
        return false;
    }
    PauseGame();
    return true;
}

static bool nw_native_ready(const struct cursor_s *cursor, const struct nupad_s *pad)
{
    if (cursor->wait || fadeval > 0 || editor_active || Paused - 1U < NW_PAUSED - 1U || !pad) {
        return false;
    }
    return cutmovie != -1 ? cut_on != 0 : new_mode == -1 && new_level == -1;
}

static void nw_native_act(struct cursor_s *cursor, const NwMenuOut *out)
{
    switch (out->act) {
    case NW_ACT_RESUME:
        if (nw_native.under == NW_MENU_PAUSE) {
            pause_dir = 2;
        } else {
            nw_native_close();
            cursor->menu = (signed char)nw_native.under;
            cursor->item_frame = 0;
        }
        break;
    case NW_ACT_WARP_ROOM:
        new_level = NW_LEVEL_HUB;
        break;
    case NW_ACT_TITLE:
        new_level = Level == NW_LEVEL_HUB ? NW_LEVEL_TITLE : NW_LEVEL_HUB;
        nw_autosave_checkpoint(false);
        break;
    case NW_ACT_DESKTOP:
        nw_menu_to_desktop();
        break;
    case NW_ACT_PLAY:
        nw_autosave_checkpoint(false);
        new_level = out->value;
        Hub = HubFromLevel(new_level);
        break;
    case NW_ACT_RESTART:
        new_mode = GameMode;
        ResetCheckpoint(-1, -1, 0.0f, NULL);
        LivesLost = 0;
        ResetBonus();
        ResetDeath();
        ResetGemPath();
        break;
    default:
        break;
    }
}

static bool nw_native_set(int row, int value)
{
    if (nw_row(row)->home == NW_HOME_SAVE) {
        return nw_menusave_set(row, value);
    }
    if ((row != NW_ROW_RUMBLE || value > 0) && !nw_link_ask(row, value)) {
        return false;
    }
    if (row == NW_ROW_RUMBLE) {
        Game.vibration = value > 0;
    }
    return true;
}

static uint16_t nw_native_bits(uint32_t pad, s32 stick)
{
    return (uint16_t)(pad & NW_PAD_DIRECTIONS ? pad : pad | (uint32_t)stick);
}

bool nw_native_proc(struct cursor_s *cursor, struct nupad_s *pad)
{
    static const s32 sfx[] = { [NW_SOUND_MOVE] = 0x18, [NW_SOUND_OK] = 0x36, [NW_SOUND_BACK] = 0x3C };
    uint16_t page = nw_native.page;
    nw_native.page = 0;
    if (cursor->menu != NW_MENU_NATIVE) {
        nw_native_close();
        nw_native_take(cursor);
        return cursor->menu == NW_MENU_NATIVE;
    }
    nw_native.tick++;
    if (!nw_native_ready(cursor, pad)) {
        return true;
    }
    uint16_t held = 0, pressed = 0;
    if (cursor->button_lock) {
        cursor->button_lock--;
    }
    if (!cursor->button_lock) {
        held = nw_native_bits(pad->paddata, stick_bits);
        pressed = nw_native_bits(pad->paddata_db, stick_bits_db) | page;
    }
    if (nw_native.under == NW_MENU_PAUSE) {
        pressed &= (uint16_t)~NW_PAD_START;
    }
    NwMenuIn in = nw_native_in();
    NwMenuOut out;
    nw_menu_step(&nw_native.menu, &in, held, pressed, &out);
    if (out.act == NW_ACT_SET && !nw_native_set(out.row, out.value)) {
        out.sound = NW_SOUND_NONE;
    }
    if (out.sound != NW_SOUND_NONE) {
        GameSfx(sfx[out.sound], NULL);
    }
    nw_native_act(cursor, &out);
    return true;
}

void nw_native_draw(int paused)
{
    static NwPaint paint;
    const float full = NW_PAUSED, begin = full * (16.0f / 25.0f);
    float behind = nw_native.under == NW_MENU_PAUSE ? (float)paused / full : 1.0f;
    float front = nw_native.under == NW_MENU_PAUSE ? ((float)paused - begin) / (full - begin) : 1.0f;
    NwMenuIn in = nw_native_in();
    nw_menu_draw(&nw_native.menu, &in, &paint);
    nw_menupics_want(&paint);
    nw_menupaint(&paint, nw_native.tick, behind, SDL_clamp(front, 0.0f, 1.0f));
}

void GameAudioUpdate(void)
{
    const struct cursor_s cursor = Cursor;
    const u8 music = temp_music_volume, surround = temp_surround;
    const bool heard = nw_options_chosen(&nw_native.menu) == NW_ROW_MUSIC;
    if (heard) {
        Cursor.menu = NW_MENU_SOUND;
        Cursor.y = NW_MENU_SOUND_MUSIC;
        temp_music_volume = Game.music_volume;
        temp_surround = Game.surround;
    }
    GameAudioUpdate__retail();
    if (heard) {
        Cursor = cursor;
        temp_music_volume = music;
        temp_surround = surround;
    }
}

void nw_native_input(void)
{
    if (Cursor.menu == NW_MENU_NATIVE && Pad[0]) {
        nw_native.page = (uint16_t)(Pad[0]->paddata_db & NW_PAD_PAGE);
        Pad[0]->paddata_db &= ~(u32)NW_PAD_PAGE;
    }
}
