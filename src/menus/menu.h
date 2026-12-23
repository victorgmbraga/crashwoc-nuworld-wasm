#ifndef NUWORLD_MENUS_MENU_H
#define NUWORLD_MENUS_MENU_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include "menus/paint.h"
#include "menus/progress.h"
#include "menus/words.h"

#define NW_MENU_DEPTH 6
#define NW_SCREEN_STATE 512

typedef enum NwMenuKey {
    NW_KEY_UP = 1,
    NW_KEY_DOWN = 2,
    NW_KEY_LEFT = 4,
    NW_KEY_RIGHT = 8,
    NW_KEY_OK = 0x10,
    NW_KEY_BACK = 0x20,
    NW_KEY_START = 0x40,
    NW_KEY_PREV = 0x80,
    NW_KEY_NEXT = 0x100,
    NW_KEY_EXTRA = 0x200,
    NW_KEY_OTHER = 0x400,
    NW_KEY_AGAIN = 0x800,
} NwMenuKey;

typedef enum NwMenuSound { NW_SOUND_NONE, NW_SOUND_MOVE, NW_SOUND_OK, NW_SOUND_BACK } NwMenuSound;

#define NW_MENU_ACTS(X) X(NONE) X(RESUME) X(WARP_ROOM) X(TITLE) X(DESKTOP) X(RESTART) X(SET) X(PLAY)

#define NW_MENU_ACT(id) NW_ACT_##id,
typedef enum NwMenuAct { NW_MENU_ACTS(NW_MENU_ACT) NW_ACT_COUNT } NwMenuAct;
#undef NW_MENU_ACT

typedef struct NwGameWords {
    const char *level;
    const char *resume, *options, *warp_room, *quit, *restart_trial, *yes, *no, *crystals, *gems, *relics;
    const char *on, *off, *surround, *language;
    const char *languages[NW_WORD_LANGUAGES];
    const char *rooms[NW_ROOMS], *levels[NW_LEVELS], *best_time;
} NwGameWords;

typedef struct NwMenuIn {
    int language;
    bool in_hub, time_trial;
    bool counted, awards;
    const char *desktop, *version;
    uint32_t tick;
    float width;
    uint64_t pictures;
    const NwProgress *progress;
    const struct NwMenuView *view;
    const NwGameWords *game;
    NwMeasure measure;
} NwMenuIn;

#define NW_SCREEN_NONE (-1)

typedef struct NwMenuOut {
    NwMenuAct act;
    NwMenuSound sound;
    int push, push_arg;
    bool pop;
    int result;
    int row, value;
} NwMenuOut;

typedef struct NwScreen {
    size_t state;
    void (*open)(void *st, const NwMenuIn *in, int arg);
    void (*back)(void *st, const NwMenuIn *in, int from, int result, NwMenuOut *out);
    void (*step)(void *st, const NwMenuIn *in, uint32_t key, NwMenuOut *out);
    void (*draw)(const void *st, const NwMenuIn *in, NwPaint *p);
    bool over;
} NwScreen;

#define NW_SCREENS(X) X(PAUSE, pause) X(QUESTION, question) X(OPTIONS, options) X(BUTTONS, buttons) X(LEVELS, levels)

#define NW_SCREEN_ID(id, name) NW_SCREEN_##id,
enum { NW_SCREENS(NW_SCREEN_ID) NW_SCREEN_COUNT };
#undef NW_SCREEN_ID
#define NW_SCREEN_EXTERN(id, name) extern const NwScreen nw_screen_##name;
NW_SCREENS(NW_SCREEN_EXTERN)
#undef NW_SCREEN_EXTERN

typedef struct NwMenuSlot {
    int screen;
    uint64_t state[NW_SCREEN_STATE / sizeof(uint64_t)];
} NwMenuSlot;

typedef struct NwMenu {
    int depth;
    bool done, fresh;
    uint8_t held, stale;
    int wait;
    NwMenuSlot slot[NW_MENU_DEPTH];
} NwMenu;

void nw_menu_open(NwMenu *m, const NwMenuIn *in, int screen, int arg);
bool nw_menu_is_open(const NwMenu *m);
int nw_menu_top(const NwMenu *m);
void nw_menu_step(NwMenu *m, const NwMenuIn *in, uint16_t held, uint16_t pressed, NwMenuOut *out);
void nw_menu_draw(const NwMenu *m, const NwMenuIn *in, NwPaint *p);
uint32_t nw_menu_key(NwMenu *m, uint16_t held, uint16_t pressed);
void nw_menu_close(NwMenu *m);

typedef struct NwText {
    NwWord word; /* NW_WORD_COUNT: the game's */
    size_t game;
} NwText;

#define NW_TEXT_GAME(field) { NW_WORD_COUNT, offsetof(NwGameWords, field) }
#define NW_TEXT_WORD(id) { NW_WORD_##id, 0 }

float nw_menu_text(NwPaint *p, const NwMenuIn *in, uint32_t slot, NwTone tone, NwPaintAlign align, float size,
                   float x, float y, float room, const NwText *text);

#endif
