#include "menus/menu.h"

#include <SDL3/SDL.h>

#include "menus/question.h"

#define NW_LEVELS_TOP 158.0f
#define NW_LEVELS_COLUMNS 3
#define NW_LEVELS_GAP 14.0f
#define NW_LEVELS_SMALL 20.0f
#define NW_LEVELS_DARK 0x484C58FFu
#define NW_CARD_HIGH 206.0f
#define NW_CARD_PICTURE 130.0f
#define NW_CARD_PAD 12.0f
#define NW_CARD_LINE 20.0f
#define NW_CARD_ICON 26.0f
#define NW_CARD_FRAME 3.0f
#define NW_TAB_TOP 104.0f
#define NW_TAB_ICON 18.0f
#define NW_DETAIL_HIGH 482.0f
#define NW_DETAIL_PAD 20.0f
#define NW_DETAIL_ROW 28.0f
#define NW_LADDER_HIGH 52.0f
#define NW_SUMMARY_TOP 598.0f
#define NW_SUMMARY_HIGH 42.0f

enum {
    NW_V_OVER = 1,
    NW_V_TITLE,
    NW_V_SAVE,
    NW_V_NAME,
    NW_V_PERCENT,
    NW_V_SHOULDER,
    NW_V_TAB,
    NW_V_TAB_BAR,
    NW_V_TAB_COUNT,
    NW_V_CARD,
    NW_V_CARD_FRAME,
    NW_V_CARD_PICTURE,
    NW_V_CARD_SHADE,
    NW_V_CARD_NAME,
    NW_V_CARD_NUMBER,
    NW_V_CARD_ITEM,
    NW_V_CARD_STATUS,
    NW_V_DETAIL,
    NW_V_DETAIL_PICTURE,
    NW_V_DETAIL_NUMBER,
    NW_V_DETAIL_PLACE,
    NW_V_DETAIL_NAME,
    NW_V_DETAIL_LINE,
    NW_V_HEAD,
    NW_V_HEAD_NUMBER,
    NW_V_NEED,
    NW_V_NEED_TEXT,
    NW_V_NEED_TIME,
    NW_V_BEST,
    NW_V_BEST_TIME,
    NW_V_GRADE,
    NW_V_GRADE_TIME,
    NW_V_ROOM,
    NW_V_ROOM_NAME,
    NW_V_ROOM_ITEM,
    NW_V_ROOM_COUNT,
};
#define NW_V(element, index) NW_SLOT(NW_SCREEN_LEVELS, element, index)

_Static_assert(NW_WORD_PURPLE_GEM - NW_WORD_CLEAR_GEM == NW_LEVEL_GEM_PURPLE - NW_LEVEL_GEM_CLEAR,
               "the gems' words as in NwLevelGem");

static const NwLevelCard *nw_levels_card(const NwMenuIn *in, const NwPlace *s)
{
    return &in->progress->room[s->room].card[s->card];
}

static int nw_levels_last(const NwMenuIn *in, int room)
{
    int card = NW_ROOM_CARDS - 1;
    while (card > 0 && in->progress->room[room].card[card].level < 0) {
        card--;
    }
    return card;
}

static void nw_levels_open(void *st, const NwMenuIn *in, int arg)
{
    (void)arg;
    *(NwPlace *)st = in->progress->start;
}

static void nw_levels_play(const NwMenuIn *in, const NwPlace *s, NwMenuOut *out)
{
    out->act = NW_ACT_PLAY;
    out->value = nw_levels_card(in, s)->level;
}

static void nw_levels_back(void *st, const NwMenuIn *in, int from, int result, NwMenuOut *out)
{
    (void)from;
    if (result) {
        nw_levels_play(in, st, out);
    }
}

static int nw_levels_move(int card, int last, uint32_t key)
{
    const int column = card % NW_LEVELS_COLUMNS;
    if (key & NW_KEY_LEFT) {
        card -= column > 0;
    } else if (key & NW_KEY_RIGHT) {
        card += column < NW_LEVELS_COLUMNS - 1;
    } else if (key & NW_KEY_UP) {
        card -= card >= NW_LEVELS_COLUMNS ? NW_LEVELS_COLUMNS : 0;
    } else {
        card += card < NW_LEVELS_COLUMNS ? NW_LEVELS_COLUMNS : 0;
    }
    return SDL_min(card, last);
}

static void nw_levels_step(void *st, const NwMenuIn *in, uint32_t key, NwMenuOut *out)
{
    NwPlace *s = st;
    if (key & (NW_KEY_LEFT | NW_KEY_RIGHT | NW_KEY_UP | NW_KEY_DOWN)) {
        const int card = nw_levels_move(s->card, nw_levels_last(in, s->room), key);
        out->sound = card != s->card ? NW_SOUND_MOVE : NW_SOUND_NONE;
        s->card = card;
    } else if (key & (NW_KEY_PREV | NW_KEY_NEXT)) {
        s->room = (s->room + (key == NW_KEY_PREV ? NW_ROOMS - 1 : 1)) % NW_ROOMS;
        s->card = SDL_min(s->card, nw_levels_last(in, s->room));
        out->sound = NW_SOUND_MOVE;
    } else if (key == NW_KEY_OK && nw_levels_card(in, s)->open && !in->awards) {
        out->sound = NW_SOUND_OK;
        if (in->in_hub) {
            nw_levels_play(in, s, out);
        } else {
            out->push = NW_SCREEN_QUESTION;
            out->push_arg = NW_ASK_PLAY;
        }
    } else if (key == NW_KEY_BACK) {
        out->pop = true;
        out->sound = NW_SOUND_BACK;
    }
}

static int nw_levels_relic(const NwMenuIn *in, int grade)
{
    return NW_MODEL_OBJECT + in->progress->grade[SDL_max(grade, 0)].object;
}

static float nw_levels_middle(float y, float high, float size)
{
    return y + (high - nw_paint_cap(size)) * 0.5f;
}

static float nw_levels_count(NwPaint *p, uint32_t model_slot, uint32_t text_slot, int model, NwCount n, float icon,
                             float x, float y, float high)
{
    char s[16];
    SDL_snprintf(s, sizeof(s), "%d/%d", n.won, n.all);
    nw_paint_model(p, model_slot, model, x, y + (high - icon) * 0.5f, icon, n.won > 0);
    return icon + 6.0f + nw_paint_text(p, text_slot, NW_TONE_WHITE, NW_ALIGN_LEFT, NW_LEVELS_SMALL, x + icon + 6.0f,
                                       nw_levels_middle(y, high, NW_LEVELS_SMALL), p->right - x, s, true);
}

static void nw_levels_head(NwPaint *p, const NwMenuIn *in)
{
    const float left = p->left + p->margin, right = p->right - p->margin, size = 26.0f, high = 40.0f, y = 42.0f;
    const NwText title = NW_TEXT_WORD(LEVEL_SELECT);
    const float wide = nw_menu_text(p, in, NW_V(NW_V_TITLE, 0), NW_TONE_TITLE, NW_ALIGN_LEFT, 44.0f, left, 48.0f,
                                    (right - left) * 0.5f, &title);
    char s[16];
    SDL_snprintf(s, sizeof(s), "%d%%", in->progress->percent.won);
    const float top = nw_levels_middle(y, high, size);
    float x = right - 16.0f;
    x -= nw_paint_text(p, NW_V(NW_V_PERCENT, 0), NW_TONE_LABEL, NW_ALIGN_RIGHT, size, x, top, 100.0f, s, true) + 12.0f;
    x -= nw_paint_text(p, NW_V(NW_V_NAME, 0), NW_TONE_TITLE, NW_ALIGN_RIGHT, size, x, top, x - left - wide - 40.0f,
                       in->progress->name, true);
    nw_paint_plate(p, NW_LAYER_PLATE, NW_V(NW_V_SAVE, 0), x - 16.0f, y, right - x + 16.0f, high, NW_PLATE_FILL,
                   NW_PLATE_FRAME);
}

static NwCount nw_levels_first(const NwMenuIn *in, const NwRoom *r, int *model)
{
    *model = r->crystals.all ? NW_MODEL_CRYSTAL : nw_levels_relic(in, 0);
    return r->crystals.all ? r->crystals : r->relics;
}

static void nw_levels_room_name(const NwMenuIn *in, int room, char *text, size_t size)
{
    SDL_snprintf(text, size, "%d %s", room + 1, in->game->rooms[room]);
}

static void nw_levels_tabs(NwPaint *p, const NwMenuIn *in, int room)
{
    const float left = p->left + p->margin, right = p->right - p->margin, size = 22.0f, gap = 12.0f, y = NW_TAB_TOP;
    const float l1 = nw_paint_wide(p, size, "q", true), r1 = nw_paint_wide(p, size, "r", true);
    const float wide = (right - left - l1 - r1 - gap * (NW_ROOMS + 1)) / NW_ROOMS;
    float x = left + l1 + gap;
    nw_paint_text(p, NW_V(NW_V_SHOULDER, 0), NW_TONE_LABEL, NW_ALIGN_LEFT, size, left, nw_levels_middle(y, 48.0f, size),
                  l1, "q", true);
    nw_paint_text(p, NW_V(NW_V_SHOULDER, 1), NW_TONE_LABEL, NW_ALIGN_RIGHT, size, right,
                  nw_levels_middle(y, 48.0f, size), r1, "r", true);
    for (int i = 0; i < NW_ROOMS; i++, x += wide + gap) {
        const NwRoom *r = &in->progress->room[i];
        const float middle = x + wide * 0.5f;
        char s[40];
        nw_levels_room_name(in, i, s, sizeof(s));
        nw_paint_text(p, NW_V(NW_V_TAB, i), i == room ? NW_TONE_SELECTED : r->open ? NW_TONE_LABEL : NW_TONE_DIM,
                      NW_ALIGN_CENTRE, size, middle, y + 2.0f, wide, s, true);
        if (i == room) {
            nw_paint_rect(p, NW_LAYER_ON, NW_V(NW_V_TAB_BAR, i), x, y + 44.0f, wide, 4.0f, 0x2F9DFFFFu);
        }
        if (!r->open) {
            nw_paint_text(p, NW_V(NW_V_TAB_COUNT, i), NW_TONE_DIM, NW_ALIGN_CENTRE, NW_LEVELS_SMALL, middle, y + 24.0f,
                          wide, nw_word(NW_WORD_LOCKED, in->language), false);
            continue;
        }
        int model;
        const NwCount n = nw_levels_first(in, r, &model);
        SDL_snprintf(s, sizeof(s), "%d/%d", n.won, n.all);
        const float all = NW_TAB_ICON + 6.0f + nw_paint_wide(p, NW_LEVELS_SMALL, s, true);
        nw_levels_count(p, NW_V(NW_V_TAB_COUNT, i), NW_V(NW_V_TAB_COUNT, i), model, n, NW_TAB_ICON, middle - all * 0.5f,
                        y + 22.0f, NW_TAB_ICON);
    }
}

static bool nw_levels_picture(NwPaint *p, const NwMenuIn *in, uint32_t picture, uint32_t number, const NwLevelCard *c,
                              int at, float x, float y, float w, float h)
{
    const bool there = in->pictures >> c->level & 1;
    nw_paint_picture(p, picture, c->level, x, y, w, h, c->open ? 0xFFFFFFFFu : NW_LEVELS_DARK);
    if (!there && !c->boss) {
        const char s[2] = { (char)('1' + at), 0 };
        nw_paint_text(p, number, c->open ? NW_TONE_LABEL : NW_TONE_DIM, NW_ALIGN_CENTRE, 64.0f, x + w * 0.5f, y + 20.0f,
                      w, s, true);
    }
    return there;
}

static NwTone nw_levels_status(const NwMenuIn *in, const NwLevelCard *c, char *text, size_t size)
{
    int missing;
    const NwStatus status = nw_card_status(c, &missing);
    text[0] = '\0';
    switch (status) {
    case NW_STATUS_LOCKED: SDL_strlcpy(text, nw_word(NW_WORD_LOCKED, in->language), size); return NW_TONE_DIM;
    case NW_STATUS_BEATEN: SDL_strlcpy(text, nw_word(NW_WORD_BEATEN, in->language), size); return NW_TONE_TITLE;
    case NW_STATUS_NEW: SDL_strlcpy(text, nw_word(NW_WORD_NEW, in->language), size); return NW_TONE_WHITE;
    case NW_STATUS_MISSING:
        SDL_snprintf(text, size, nw_word(NW_WORD_MISSING, in->language), missing);
        return NW_TONE_LABEL;
    case NW_STATUS_TIME: nw_card_time(text, size, c->time.best); return NW_TONE_TIME;
    default: return NW_TONE_DIM;
    }
}

static void nw_levels_items(NwPaint *p, const NwMenuIn *in, const NwLevelCard *c, float x, float y)
{
    const struct {
        int model;
        bool can, won;
    } items[] = {
        { NW_MODEL_CRYSTAL, c->can.crystal, c->won.crystal },
        { NW_MODEL_CRATE_GEM, c->can.crate_gem, c->won.crate_gem },
        { NW_MODEL_GEM_CLEAR + (int)c->can.gem - NW_LEVEL_GEM_CLEAR, c->can.gem != NW_LEVEL_GEM_NONE,
          c->won.gem != NW_LEVEL_GEM_NONE },
        { nw_levels_relic(in, c->best), c->can.relic, c->won.relic },
    };
    for (int i = 0; i < (int)SDL_arraysize(items); i++) {
        if (items[i].can) {
            nw_paint_model(p, NW_V(NW_V_CARD_ITEM, c->level * 8 + i), items[i].model, x, y, NW_CARD_ICON, items[i].won);
            x += NW_CARD_ICON + 8.0f;
        }
    }
}

static void nw_levels_paint_card(NwPaint *p, const NwMenuIn *in, const NwLevelCard *c, int at, bool chosen, float x,
                                 float y, float w)
{
    static const uint32_t shade[4] = { 0x04060E00u, 0x04060E00u, 0x04060EE6u, 0x04060EE6u };
    const uint32_t id = (uint32_t)c->level;
    const float left = x + NW_CARD_PAD, room = w - NW_CARD_PAD * 2.0f, top = y + 44.0f, end = y + NW_CARD_PICTURE;
    if (nw_levels_picture(p, in, NW_V(NW_V_CARD_PICTURE, id), NW_V(NW_V_CARD_NUMBER, id), c, at, x, y, w,
                          NW_CARD_PICTURE)) {
        nw_paint_shade(p, NW_LAYER_ON, NW_V(NW_V_CARD_SHADE, id), x, top, w, end - top, shade);
    }
    const int first = p->n;
    const int lines = nw_paint_lines(p, NW_V(NW_V_CARD_NAME, id), chosen ? NW_TONE_SELECTED : c->open ? NW_TONE_TITLE
                                                                                                      : NW_TONE_DIM,
                                     NW_ALIGN_LEFT, NW_LEVELS_SMALL, left, end - 10.0f - nw_paint_cap(NW_LEVELS_SMALL),
                                     room, NW_CARD_LINE, 2, in->game->levels[id], true);
    for (int i = first; i < p->n; i++) {
        p->item[i].y -= NW_CARD_LINE * (float)(lines - 1);
    }
    nw_levels_items(p, in, c, left, end + 8.0f);
    char s[40];
    const NwTone tone = nw_levels_status(in, c, s, sizeof(s));
    if (s[0]) {
        nw_paint_text(p, NW_V(NW_V_CARD_STATUS, id), tone, NW_ALIGN_LEFT, NW_LEVELS_SMALL, left, end + 44.0f, room, s,
                      false);
    }
    nw_paint_plate(p, NW_LAYER_PLATE, NW_V(NW_V_CARD, id), x, y, w, NW_CARD_HIGH, NW_PLATE_FILL, NW_PLATE_FRAME);
    if (chosen) {
        const float f = NW_CARD_FRAME, h = NW_CARD_HIGH;
        const float bar[4][4] = { { x, y, w, f }, { x, y + h - f, w, f }, { x, y + f, f, h - f * 2.0f },
                                  { x + w - f, y + f, f, h - f * 2.0f } };
        for (uint32_t i = 0; i < SDL_arraysize(bar); i++) {
            nw_paint_rect(p, NW_LAYER_ON, NW_V(NW_V_CARD_FRAME, id * 4 + i), bar[i][0], bar[i][1], bar[i][2], bar[i][3],
                          0x2F9DFFFFu);
        }
    }
}

typedef struct NwDetail {
    NwPaint *p;
    const NwMenuIn *in;
    const NwLevelCard *c;
    float left, right, y;
} NwDetail;

static uint32_t nw_detail_slot(const NwDetail *d, uint32_t element, int part)
{
    return NW_V(element, d->c->level * 8 + part);
}

static void nw_detail_heading(NwDetail *d, NwTone tone, NwWord word, int number)
{
    char s[16] = "";
    float wide = 0.0f;
    if (number) {
        SDL_snprintf(s, sizeof(s), "%d", number);
        wide = nw_paint_text(d->p, nw_detail_slot(d, NW_V_HEAD_NUMBER, 0), tone, NW_ALIGN_RIGHT, 22.0f, d->right, d->y,
                             60.0f, s, true) + 12.0f;
    }
    nw_paint_text(d->p, nw_detail_slot(d, NW_V_HEAD, 0), tone, NW_ALIGN_LEFT, 22.0f, d->left, d->y,
                  d->right - d->left - wide, nw_word(word, d->in->language), false);
    d->y += 26.0f;
}

static void nw_detail_row(NwDetail *d, int id, int model, bool have, const char *text, const char *right, NwTone tone,
                          bool raw)
{
    const float x = d->left + (model ? NW_CARD_ICON + 10.0f : 0.0f), gap = 12.0f, size = NW_LEVELS_SMALL;
    const float y = nw_levels_middle(d->y, NW_DETAIL_ROW, size);
    const float name = nw_paint_wide(d->p, size, text, false), side = nw_paint_wide(d->p, size, right, raw);
    const float narrow = SDL_min((d->right - x - (side > 0.0f ? gap : 0.0f)) / (name + side), 1.0f);
    if (model) {
        nw_paint_model(d->p, nw_detail_slot(d, NW_V_NEED, id), model, d->left,
                       d->y + (NW_DETAIL_ROW - NW_CARD_ICON) * 0.5f, NW_CARD_ICON, have);
    }
    nw_paint_text(d->p, nw_detail_slot(d, NW_V_NEED_TEXT, id), NW_TONE_LABEL, NW_ALIGN_LEFT, size, x, y, name * narrow,
                  text, false);
    if (right[0]) {
        nw_paint_text(d->p, nw_detail_slot(d, NW_V_NEED_TIME, id), tone, NW_ALIGN_RIGHT, size, d->right, y,
                      side * narrow, right, raw);
    }
    d->y += NW_DETAIL_ROW;
}

static void nw_detail_need(NwDetail *d, const NwNeedRow *row)
{
    const NwMenuIn *in = d->in;
    const NwLevelGem gem = d->c->can.gem;
    char time[16] = "";
    int model = nw_levels_relic(in, row->grade);
    NwWord word = NW_WORD_RELIC;
    switch (row->need) {
    case NW_NEED_CRYSTAL:
        model = NW_MODEL_CRYSTAL;
        word = NW_WORD_CRYSTAL;
        break;
    case NW_NEED_CRATE_GEM:
        model = NW_MODEL_CRATE_GEM;
        word = NW_WORD_CRATE_GEM;
        break;
    case NW_NEED_GEM:
        model = NW_MODEL_GEM_CLEAR + (int)gem - NW_LEVEL_GEM_CLEAR;
        word = (NwWord)(NW_WORD_CLEAR_GEM + (int)gem - NW_LEVEL_GEM_CLEAR);
        break;
    case NW_NEED_NEXT_RELIC:
        d->y += 8.0f;
        word = NW_WORD_NEXT_RELIC;
        break;
    default: break;
    }
    const bool relic = row->need == NW_NEED_RELIC || row->need == NW_NEED_NEXT_RELIC;
    if (relic && !row->after_crystal) {
        nw_card_time(time, sizeof(time), row->grade < 0 ? 0 : d->c->time.grade[row->grade]);
    }
    nw_detail_row(d, (int)row->need, model, false, nw_word(word, in->language),
                  row->after_crystal ? nw_word(NW_WORD_AFTER_CRYSTAL, in->language) : time,
                  row->after_crystal ? NW_TONE_DIM : NW_TONE_TIME, !row->after_crystal);
}

static void nw_detail_locks(NwDetail *d)
{
    const NwMenuIn *in = d->in;
    nw_detail_heading(d, NW_TONE_DIM, NW_WORD_LOCKED, 0);
    for (int i = 0; i < d->c->locks; i++) {
        const NwLock *l = &d->c->lock[i];
        char text[64], count[16];
        if (l->kind == NW_LOCK_BOSS) {
            nw_detail_row(d, i, 0, false, nw_word(NW_WORD_NEED_BOSS, in->language), "", NW_TONE_DIM, true);
            nw_paint_text(d->p, nw_detail_slot(d, NW_V_NEED_TIME, i), NW_TONE_TITLE, NW_ALIGN_LEFT, 24.0f, d->left,
                          d->y, d->right - d->left, in->game->levels[l->boss], true);
            d->y += 28.0f;
            continue;
        }
        const bool relics = l->kind == NW_LOCK_RELICS;
        SDL_snprintf(text, sizeof(text), nw_word(relics ? NW_WORD_NEED_RELICS : NW_WORD_NEED_CRYSTALS, in->language),
                     l->count.all);
        SDL_snprintf(count, sizeof(count), "%d/%d", l->count.won, l->count.all);
        nw_detail_row(d, i, relics ? nw_levels_relic(in, 0) : NW_MODEL_CRYSTAL, l->count.won > 0, text, count,
                      NW_TONE_WHITE, true);
    }
}

static void nw_detail_ladder(NwDetail *d)
{
    const NwProgress *g = d->in->progress;
    const float gap = 8.0f, cap = nw_paint_cap(NW_LEVELS_SMALL);
    char s[16];
    int shown = 0;
    for (int i = 0; i < g->grades; i++) {
        shown += d->c->time.grade[i] != 0;
    }
    const float box = (d->right - d->left - gap * (float)(shown - 1)) / (float)SDL_max(shown, 1);
    const bool beside = box > 100.0f;
    const float icon = beside ? 36.0f : 28.0f, high = beside ? NW_LADDER_HIGH : NW_LADDER_HIGH + 8.0f;
    const float top = NW_LEVELS_TOP + NW_DETAIL_HIGH - NW_DETAIL_PAD - high, y = top - 14.0f - cap;
    nw_card_time(s, sizeof(s), d->c->time.best);
    const float wide = nw_paint_text(d->p, nw_detail_slot(d, NW_V_BEST_TIME, 0),
                                     d->c->time.best ? NW_TONE_TIME : NW_TONE_DIM, NW_ALIGN_RIGHT, NW_LEVELS_SMALL,
                                     d->right, y, 120.0f, s, true);
    nw_paint_text(d->p, nw_detail_slot(d, NW_V_BEST, 0), NW_TONE_DIM, NW_ALIGN_LEFT, NW_LEVELS_SMALL, d->left, y,
                  d->right - d->left - wide - 12.0f, d->in->game->best_time, true);
    float x = d->left;
    for (int i = 0; i < g->grades; i++) {
        if (!d->c->time.grade[i]) {
            continue;
        }
        const bool have = d->c->best >= i;
        nw_card_time(s, sizeof(s), d->c->time.grade[i]);
        nw_paint_socket(d->p, NW_LAYER_ON, nw_detail_slot(d, NW_V_GRADE, i), x, top, box, high, have);
        nw_paint_model(d->p, nw_detail_slot(d, NW_V_GRADE, i), nw_levels_relic(d->in, i),
                       beside ? x + 5.0f : x + (box - icon) * 0.5f, beside ? top + (high - icon) * 0.5f : top + 3.0f,
                       icon, have);
        nw_paint_text(d->p, nw_detail_slot(d, NW_V_GRADE_TIME, i), have ? NW_TONE_TITLE : NW_TONE_DIM,
                      beside ? NW_ALIGN_RIGHT : NW_ALIGN_CENTRE, NW_LEVELS_SMALL,
                      beside ? x + box - 7.0f : x + box * 0.5f,
                      beside ? nw_levels_middle(top, high, NW_LEVELS_SMALL) : top + high - 8.0f - cap,
                      beside ? box - icon - 14.0f : box - 6.0f, s, true);
        x += box + gap;
    }
}

static void nw_levels_detail(NwPaint *p, const NwMenuIn *in, const NwPlace *s)
{
    const float wide = nw_paint_between(p, 300.0f, 392.0f), x = p->right - p->margin - wide;
    const NwLevelCard *c = nw_levels_card(in, s);
    NwDetail d = { p, in, c, x + NW_DETAIL_PAD, x + wide - NW_DETAIL_PAD, NW_LEVELS_TOP };
    const float high = c->boss ? 240.0f : 140.0f, room = d.right - d.left;
    char text[64];
    nw_levels_picture(p, in, nw_detail_slot(&d, NW_V_DETAIL_PICTURE, 0), nw_detail_slot(&d, NW_V_DETAIL_NUMBER, 0), c,
                      s->card, x, d.y, wide, high);
    d.y += high + 14.0f;
    SDL_snprintf(text, sizeof(text), nw_word(c->boss ? NW_WORD_ROOM_BOSS : NW_WORD_ROOM_LEVEL, in->language),
                 s->room + 1, s->card + 1);
    nw_paint_text(p, nw_detail_slot(&d, NW_V_DETAIL_PLACE, 0), NW_TONE_DIM, NW_ALIGN_LEFT, NW_LEVELS_SMALL, d.left, d.y,
                  room, text, false);
    d.y += 22.0f;
    nw_paint_text(p, nw_detail_slot(&d, NW_V_DETAIL_NAME, 0), NW_TONE_TITLE, NW_ALIGN_LEFT, 30.0f, d.left, d.y, room,
                  in->game->levels[c->level], true);
    d.y += nw_paint_cap(30.0f) + 11.0f;
    nw_paint_rect(p, NW_LAYER_ON, nw_detail_slot(&d, NW_V_DETAIL_LINE, 0), d.left, d.y, room, 1.5f, NW_PLATE_FRAME);
    d.y += 14.0f;
    if (!c->open) {
        nw_detail_locks(&d);
    } else if (c->beaten) {
        nw_detail_heading(&d, NW_TONE_TITLE, NW_WORD_BEATEN, 0);
    } else if (!c->boss) {
        NwNeedRow row[NW_CARD_ROWS];
        int missing;
        const int rows = nw_card_rows(c, in->progress->grades, row);
        nw_card_status(c, &missing);
        nw_detail_heading(&d, missing ? NW_TONE_LABEL : NW_TONE_TITLE,
                          missing ? NW_WORD_STILL_NEEDED : NW_WORD_COMPLETE, missing);
        for (int i = 0; i < rows; i++) {
            nw_detail_need(&d, &row[i]);
        }
    }
    if (!c->boss) {
        nw_detail_ladder(&d);
    }
    nw_paint_plate(p, NW_LAYER_PLATE, nw_detail_slot(&d, NW_V_DETAIL, 0), x, NW_LEVELS_TOP, wide, NW_DETAIL_HIGH,
                   NW_PLATE_FILL, NW_PLATE_FRAME);
}

static void nw_levels_summary(NwPaint *p, const NwMenuIn *in, int room, float x, float w)
{
    const NwRoom *r = &in->progress->room[room];
    const struct {
        int model;
        NwCount n;
    } kinds[] = { { NW_MODEL_CRYSTAL, r->crystals },
                  { NW_MODEL_CRATE_GEM, r->crate_gems },
                  { NW_MODEL_GEM_CLEAR, r->gems },
                  { nw_levels_relic(in, 0), r->relics } };
    const float y = NW_SUMMARY_TOP, high = NW_SUMMARY_HIGH, gap = nw_paint_between(p, 14.0f, 26.0f);
    char s[40];
    nw_levels_room_name(in, room, s, sizeof(s));
    nw_paint_plate(p, NW_LAYER_PLATE, NW_V(NW_V_ROOM, 0), x, y, w, high, NW_PLATE_FILL, NW_PLATE_FRAME);
    x += 16.0f;
    x += nw_paint_text(p, NW_V(NW_V_ROOM_NAME, room), NW_TONE_TITLE, NW_ALIGN_LEFT, 22.0f, x,
                       nw_levels_middle(y, high, 22.0f), w * 0.35f, s, true) + gap;
    for (int i = 0; i < (int)SDL_arraysize(kinds); i++) {
        if (kinds[i].n.all) {
            x += nw_levels_count(p, NW_V(NW_V_ROOM_ITEM, room * 8 + i), NW_V(NW_V_ROOM_COUNT, room * 8 + i),
                                 kinds[i].model, kinds[i].n, 24.0f, x, y, high) + gap;
        }
    }
}

static void nw_levels_draw(const void *st, const NwMenuIn *in, NwPaint *p)
{
    const NwPlace *s = st;
    const float left = p->left + p->margin;
    const float all = p->right - p->margin - left - nw_paint_between(p, 300.0f, 392.0f) - 24.0f;
    const float wide = (all - NW_LEVELS_GAP * (NW_LEVELS_COLUMNS - 1)) / NW_LEVELS_COLUMNS;
    nw_paint_rect(p, NW_LAYER_BACK, NW_V(NW_V_OVER, 0), 0.0f, 0.0f, p->width, NW_PAINT_HEIGHT, 0x04060EB8u);
    nw_levels_head(p, in);
    nw_levels_tabs(p, in, s->room);
    nw_levels_detail(p, in, s);
    for (int i = 0; i <= nw_levels_last(in, s->room); i++) {
        nw_levels_paint_card(p, in, &in->progress->room[s->room].card[i], i, i == s->card,
                             left + (wide + NW_LEVELS_GAP) * (float)(i % NW_LEVELS_COLUMNS),
                             NW_LEVELS_TOP + (NW_CARD_HIGH + NW_LEVELS_GAP) * (float)(i / NW_LEVELS_COLUMNS), wide);
    }
    nw_levels_summary(p, in, s->room, left, all);
    const bool plays = nw_levels_card(in, s)->open && !in->awards;
    NwBarItem bar[3] = { { "qr", nw_word(NW_WORD_ROOM, in->language) }, { "x", nw_word(NW_WORD_PLAY, in->language) } };
    bar[plays ? 2 : 1] = (NwBarItem){ "t", nw_word(NW_WORD_BACK, in->language) };
    nw_paint_bar(p, bar, plays ? 3 : 2);
}

const NwScreen nw_screen_levels = {
    sizeof(NwPlace), nw_levels_open, nw_levels_back, nw_levels_step, nw_levels_draw, false,
};
