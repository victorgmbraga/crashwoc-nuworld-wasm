#include "menus/pause.h"

#include <SDL3/SDL.h>

#include "menus/progress.h"
#include "menus/question.h"

#define NW_PAUSE_ROWS(X) \
    X(NW_TEXT_GAME(restart_trial), NW_PAUSE_IN_TRIAL, NW_SCREEN_NONE, 0, NW_ACT_RESTART) \
    X(NW_TEXT_GAME(resume), NW_PAUSE_ALWAYS, NW_SCREEN_NONE, 0, NW_ACT_RESUME) \
    X(NW_TEXT_GAME(options), NW_PAUSE_ALWAYS, NW_SCREEN_OPTIONS, 0, NW_ACT_NONE) \
    X(NW_TEXT_WORD(LEVEL_SELECT), NW_PAUSE_ALWAYS, NW_SCREEN_LEVELS, 0, NW_ACT_NONE) \
    X(NW_TEXT_GAME(warp_room), NW_PAUSE_IN_LEVEL, NW_SCREEN_QUESTION, NW_ASK_WARP_ROOM, NW_ACT_WARP_ROOM) \
    X(NW_TEXT_GAME(quit), NW_PAUSE_IN_HUB, NW_SCREEN_QUESTION, NW_ASK_TITLE, NW_ACT_TITLE) \
    X(NW_TEXT_WORD(DESKTOP), NW_PAUSE_TO_DESKTOP, NW_SCREEN_QUESTION, NW_ASK_DESKTOP, NW_ACT_DESKTOP)

#define NW_PAUSE_ROW(...) { __VA_ARGS__ },
static const NwPauseRow nw_pause_table[] = { NW_PAUSE_ROWS(NW_PAUSE_ROW) };
#undef NW_PAUSE_ROW

#define NW_ROW_SIZE 46.0f
#define NW_ROW_GAP 6.0f
#define NW_ROW_TOP 252.0f
#define NW_ROWS_HIGH 372.0f
#define NW_ROW_IN 56.0f
#define NW_WUMPA_SIZE 40.0f
#define NW_CARD_PAD 24.0f
#define NW_CARD_ROW 40.0f
#define NW_CARD_ICON 34.0f
#define NW_CARD_SOCKET_PAD 3.0f

enum {
    NW_P_OVER = 1,
    NW_P_SHADE,
    NW_P_PAUSED,
    NW_P_LEVEL,
    NW_P_ROW,
    NW_P_WUMPA,
    NW_P_CARD,
    NW_P_NAME,
    NW_P_PERCENT,
    NW_P_OF,
    NW_P_BAR,
    NW_P_LINE,
    NW_P_LABEL,
    NW_P_COUNT,
    NW_P_ICON,
    NW_P_GEM,
    NW_P_GEMS,
    NW_P_GEMS_TEXT,
    NW_P_GRADE,
    NW_P_GRADE_TEXT,
    NW_P_THIS_LEVEL,
    NW_P_ITEM,
};
#define NW_P(element, index) NW_SLOT(NW_SCREEN_PAUSE, element, index)

typedef struct NwPauseState {
    int row;
} NwPauseState;

const NwPauseRow *nw_pause_rows(int *count)
{
    *count = (int)SDL_arraysize(nw_pause_table);
    return nw_pause_table;
}

bool nw_pause_shown(const NwPauseRow *row, const NwMenuIn *in)
{
    switch (row->when) {
    case NW_PAUSE_IN_TRIAL: return in->time_trial;
    case NW_PAUSE_IN_LEVEL: return !in->in_hub;
    case NW_PAUSE_IN_HUB: return in->in_hub;
    case NW_PAUSE_TO_DESKTOP: return in->desktop != NULL;
    default: return true;
    }
}

static bool nw_pause_closed(const NwPauseRow *row, const NwMenuIn *in)
{
    return row->push == NW_SCREEN_LEVELS && in->counted;
}

static int nw_pause_next(int row, int by, const NwMenuIn *in)
{
    const int count = (int)SDL_arraysize(nw_pause_table);
    do {
        row = (row + by + count) % count;
    } while (!nw_pause_shown(&nw_pause_table[row], in));
    return row;
}

static void nw_pause_open(void *st, const NwMenuIn *in, int arg)
{
    (void)arg;
    ((NwPauseState *)st)->row = nw_pause_next(-1, 1, in);
}

static void nw_pause_back(void *st, const NwMenuIn *in, int from, int result, NwMenuOut *out)
{
    (void)in;
    if (from == NW_SCREEN_QUESTION && result) {
        out->act = nw_pause_table[((NwPauseState *)st)->row].act;
    }
}

static void nw_pause_step(void *st, const NwMenuIn *in, uint32_t key, NwMenuOut *out)
{
    NwPauseState *s = st;
    const NwPauseRow *row = &nw_pause_table[s->row];
    if (key & (NW_KEY_UP | NW_KEY_DOWN)) {
        s->row = nw_pause_next(s->row, key & NW_KEY_UP ? -1 : 1, in);
        out->sound = NW_SOUND_MOVE;
    } else if (key == NW_KEY_OK && !nw_pause_closed(row, in)) {
        out->sound = NW_SOUND_OK;
        out->push = row->push;
        out->push_arg = row->arg;
        out->act = row->push == NW_SCREEN_NONE ? row->act : NW_ACT_NONE;
    } else if (key == NW_KEY_BACK) {
        out->pop = true;
        out->sound = NW_SOUND_BACK;
    }
}

static void nw_pause_backdrop(NwPaint *p)
{
    static const struct {
        float at;
        uint32_t rgba;
    } stop[] = { { 0.0f, 0x04060EDBu }, { 0.42f, 0x04060E99u }, { 0.62f, 0x04060E33u }, { 1.0f, 0x04060E73u } };
    nw_paint_rect(p, NW_LAYER_BACK, NW_P(NW_P_OVER, 0), 0.0f, 0.0f, p->width, NW_PAINT_HEIGHT, 0x04060E61u);
    for (uint32_t i = 0; i + 1 < SDL_arraysize(stop); i++) {
        uint32_t l = stop[i].rgba, r = stop[i + 1].rgba;
        nw_paint_shade(p, NW_LAYER_BACK, NW_P(NW_P_SHADE, i), p->width * stop[i].at, 0.0f,
                       p->width * (stop[i + 1].at - stop[i].at), NW_PAINT_HEIGHT, (const uint32_t[4]){ l, r, l, r });
    }
}

typedef struct NwCard {
    NwPaint *p;
    const NwMenuIn *in;
    float left, right, socket, y;
} NwCard;

static void nw_card_line(NwCard *c, uint32_t index)
{
    nw_paint_rect(c->p, NW_LAYER_ON, NW_P(NW_P_LINE, index), c->left, c->y, c->right - c->left, 1.5f, NW_PLATE_FRAME);
    c->y += 16.0f;
}

static float nw_card_number(NwCard *c, uint32_t slot, NwTone tone, float size, float x, float y, float room,
                            const char *format, int won, int all)
{
    char s[32];
    SDL_snprintf(s, sizeof(s), format, won, all);
    return nw_paint_text(c->p, slot, tone, NW_ALIGN_RIGHT, size, x, y, room, s, true);
}

static void nw_card_count(NwCard *c, uint32_t index, int model, const char *label, NwCount n)
{
    const float x = c->left + NW_CARD_ICON + 12.0f, y = c->y + (NW_CARD_ROW - nw_paint_cap(22.0f)) * 0.5f;
    nw_paint_model(c->p, NW_P(NW_P_ICON, index), model, c->left, c->y + (NW_CARD_ROW - NW_CARD_ICON) * 0.5f,
                   NW_CARD_ICON, n.won > 0);
    float w = nw_card_number(c, NW_P(NW_P_COUNT, index), NW_TONE_TITLE, 22.0f, c->right, y, 90.0f, "%d/%d", n.won,
                             n.all);
    nw_paint_text(c->p, NW_P(NW_P_LABEL, index), NW_TONE_LABEL, NW_ALIGN_LEFT, 22.0f, x, y, c->right - w - 12.0f - x,
                  label, true);
    c->y += NW_CARD_ROW;
}

static void nw_card_socket(NwCard *c, uint32_t element, int index, int model, float x, bool have)
{
    const float in = NW_CARD_SOCKET_PAD;
    nw_paint_socket(c->p, NW_LAYER_ON, NW_P(element, index), x, c->y, c->socket, c->socket, have);
    nw_paint_model(c->p, NW_P(element, index), model, x + in, c->y + in, c->socket - in * 2.0f, have);
}

static void nw_card_head(NwCard *c, const NwProgress *g)
{
    char of[32];
    float percent = nw_card_number(c, NW_P(NW_P_PERCENT, 0), NW_TONE_TITLE, 50.0f, c->right, c->y, 140.0f, "%d%%",
                                   g->percent.won, 0);
    SDL_snprintf(of, sizeof(of), nw_word(NW_WORD_OF, c->in->language), g->percent.all);
    float all = nw_paint_text(c->p, NW_P(NW_P_OF, 0), NW_TONE_DIM, NW_ALIGN_RIGHT, 20.0f, c->right, c->y + 44.0f,
                              140.0f, of, false);
    float room = c->right - SDL_max(percent, all) - 16.0f - c->left;
    nw_paint_text(c->p, NW_P(NW_P_NAME, 0), NW_TONE_TITLE, NW_ALIGN_LEFT, 44.0f, c->left, c->y, room, g->name, true);
    NwPaintItem *name = &c->p->item[c->p->n - 1];
    name->y = c->y + nw_paint_cap(50.0f) - name->h;
    c->y += 72.0f;
    float full = c->right - c->left;
    nw_paint_rect(c->p, NW_LAYER_ON, NW_P(NW_P_BAR, 0), c->left, c->y, full, 8.0f, NW_PLATE_FRAME);
    nw_paint_rect(c->p, NW_LAYER_ON, NW_P(NW_P_BAR, 1), c->left, c->y,
                  full * (float)g->percent.won / (float)SDL_max(g->percent.all, 1), 8.0f, 0xFFB21EFFu);
    c->y += 24.0f;
}

static float nw_card_step(const NwCard *c)
{
    const int gems = NW_LEVEL_GEM_COUNT - NW_LEVEL_GEM_RED;
    return (c->right - c->left - c->socket) / (float)(gems - 1);
}

static void nw_card_gems(NwCard *c, const NwProgress *g)
{
    for (int i = NW_LEVEL_GEM_RED; i < NW_LEVEL_GEM_COUNT; i++) {
        nw_card_socket(c, NW_P_GEM, i, NW_MODEL_GEM_CLEAR + i - NW_LEVEL_GEM_CLEAR,
                       c->left + nw_card_step(c) * (float)(i - NW_LEVEL_GEM_RED), g->gem[i]);
    }
    c->y += c->socket + 10.0f;
    const struct {
        NwWord word;
        int model;
        NwCount n;
    } box[] = { { NW_WORD_CRATE, NW_MODEL_CRATE_GEM, g->crate_gems },
                { NW_WORD_CLEAR, NW_MODEL_GEM_CLEAR, g->clear_gems } };
    const float gap = 10.0f, high = 50.0f, pad = 8.0f, wide = (c->right - c->left - gap) * 0.5f;
    float x = c->left;
    for (uint32_t i = 0; i < SDL_arraysize(box); i++, x += wide + gap) {
        const bool have = box[i].n.won > 0;
        const float text = x + pad + NW_CARD_ICON + 10.0f, room = x + wide - pad - text;
        char s[32];
        nw_paint_socket(c->p, NW_LAYER_ON, NW_P(NW_P_GEMS, i), x, c->y, wide, high, have);
        nw_paint_model(c->p, NW_P(NW_P_GEMS, i), box[i].model, x + pad, c->y + (high - NW_CARD_ICON) * 0.5f,
                       NW_CARD_ICON, have);
        nw_paint_text(c->p, NW_P(NW_P_GEMS_TEXT, i), NW_TONE_DIM, NW_ALIGN_LEFT, 20.0f, text, c->y + 8.0f, room,
                      nw_word(box[i].word, c->in->language), false);
        SDL_snprintf(s, sizeof(s), "%d/%d", box[i].n.won, box[i].n.all);
        nw_paint_text(c->p, NW_P(NW_P_COUNT, 0x100 + i), have ? NW_TONE_TITLE : NW_TONE_DIM, NW_ALIGN_LEFT, 22.0f,
                      text, c->y + 27.0f, room, s, true);
    }
    c->y += high + 8.0f;
}

static void nw_card_grades(NwCard *c, const NwProgress *g)
{
    const float gap = 8.0f, high = 54.0f, n = (float)SDL_max(g->grades, 1);
    const float wide = (c->right - c->left - gap * (n - 1.0f)) / n;
    const float icon = SDL_min(40.0f, wide * 0.48f), pad = SDL_min(10.0f, wide * 0.05f);
    float x = c->left;
    for (int i = 0; i < g->grades; i++, x += wide + gap) {
        const bool have = g->grade[i].won > 0;
        nw_paint_socket(c->p, NW_LAYER_ON, NW_P(NW_P_GRADE, i), x, c->y, wide, high, have);
        nw_paint_model(c->p, NW_P(NW_P_GRADE, i), NW_MODEL_OBJECT + g->grade[i].object, x + pad,
                       c->y + (high - icon) * 0.5f, icon, have);
        nw_card_number(c, NW_P(NW_P_GRADE_TEXT, i), have ? NW_TONE_TITLE : NW_TONE_DIM, 24.0f, x + wide - pad,
                       c->y + (high - nw_paint_cap(24.0f)) * 0.5f, wide - icon - pad * 3.0f, "%d", g->grade[i].won, 0);
    }
    c->y += high;
}

static void nw_card_level(NwCard *c, const NwProgress *g)
{
    const int relic = NW_MODEL_OBJECT + g->grade[SDL_max(g->best, 0)].object;
    const struct {
        int model;
        bool can, won;
    } items[] = {
        { NW_MODEL_CRYSTAL, g->can.crystal, g->won.crystal },
        { NW_MODEL_CRATE_GEM, g->can.crate_gem, g->won.crate_gem },
        { NW_MODEL_GEM_CLEAR + (int)g->can.gem - NW_LEVEL_GEM_CLEAR, g->can.gem != NW_LEVEL_GEM_NONE,
          g->won.gem == g->can.gem },
        { relic, g->can.relic, g->won.relic },
    };
    nw_paint_text(c->p, NW_P(NW_P_THIS_LEVEL, 0), NW_TONE_DIM, NW_ALIGN_LEFT, 20.0f, c->left, c->y,
                  c->right - c->left, nw_word(NW_WORD_THIS_LEVEL, c->in->language), false);
    c->y += nw_paint_cap(20.0f) + 9.0f;
    float x = c->left;
    for (int i = 0; i < (int)SDL_arraysize(items); i++) {
        if (items[i].can) {
            nw_card_socket(c, NW_P_ITEM, i, items[i].model, x, items[i].won);
            x += nw_card_step(c);
        }
    }
    c->y += c->socket;
}

static float nw_pause_card(NwPaint *p, const NwMenuIn *in)
{
    const float top = 72.0f, wide = nw_paint_between(p, 340.0f, 404.0f), x = p->right - p->margin - wide;
    const NwProgress *g = in->progress;
    const NwGameWords *w = in->game;
    NwCard c = { p, in, x + NW_CARD_PAD, x + wide - NW_CARD_PAD, nw_paint_between(p, 52.0f, 56.0f), top + NW_CARD_PAD };
    nw_card_head(&c, g);
    nw_card_line(&c, 0);
    c.y -= 6.0f;
    nw_card_count(&c, 0, NW_MODEL_CRYSTAL, w->crystals, g->crystals);
    nw_card_count(&c, 1, NW_MODEL_GEM_CLEAR, w->gems, g->gems);
    c.y += 4.0f;
    nw_card_gems(&c, g);
    nw_card_count(&c, 2, NW_MODEL_OBJECT + g->grade[0].object, w->relics, g->relics);
    c.y += 4.0f;
    nw_card_grades(&c, g);
    if (g->can.relic) {
        c.y += 14.0f;
        nw_card_line(&c, 1);
        nw_card_level(&c, g);
    }
    nw_paint_plate(p, NW_LAYER_PLATE, NW_P(NW_P_CARD, 0), x, top, wide, c.y + NW_CARD_PAD - top, NW_PLATE_FILL,
                   NW_PLATE_FRAME);
    return x;
}

void nw_pause_draw(const NwPauseRow *rows, int count, int row, const NwMenuIn *in, NwPaint *p)
{
    const float x = p->left + p->margin;
    nw_pause_backdrop(p);
    const float room = nw_pause_card(p, in) - 24.0f - x;
    nw_paint_text(p, NW_P(NW_P_PAUSED, 0), NW_TONE_DIM, NW_ALIGN_LEFT, 20.0f, x, 84.0f, room,
                  nw_word(NW_WORD_PAUSED, in->language), false);
    nw_paint_text(p, NW_P(NW_P_LEVEL, 0), NW_TONE_TITLE, NW_ALIGN_LEFT, 64.0f, x, 112.0f, room, in->game->level, true);
    int shown = 0;
    for (int i = 0; i < count; i++) {
        shown += nw_pause_shown(&rows[i], in);
    }
    const float step = SDL_min(70.0f, NW_ROWS_HIGH / (float)SDL_max(shown, 1)), high = step - NW_ROW_GAP;
    float y = NW_ROW_TOP;
    for (int i = 0; i < count; i++) {
        if (!nw_pause_shown(&rows[i], in)) {
            continue;
        }
        const NwTone tone = nw_pause_closed(&rows[i], in) ? NW_TONE_DIM : i == row ? NW_TONE_SELECTED : NW_TONE_LABEL;
        nw_menu_text(p, in, NW_P(NW_P_ROW, i), tone, NW_ALIGN_LEFT, NW_ROW_SIZE, x + NW_ROW_IN,
                     y + (high - nw_paint_cap(NW_ROW_SIZE)) * 0.5f, room - NW_ROW_IN - 22.0f, &rows[i].text);
        if (i == row) {
            nw_paint_model(p, NW_P(NW_P_WUMPA, 0), NW_MODEL_WUMPA, x, y + (high - NW_WUMPA_SIZE) * 0.5f,
                           NW_WUMPA_SIZE, true);
        }
        y += step;
    }
    if (in->version) {
        nw_paint_text(p, NW_SLOT(NW_SCREEN_SHARED, NW_SHARED_VERSION, 0), NW_TONE_DIM, NW_ALIGN_LEFT, 22.0f, x, 44.0f,
                      p->right - p->margin - x, in->version, true);
    }
    const NwBarItem bar[] = { { "x", nw_word(NW_WORD_SELECT, in->language) },
                              { "t", nw_word(NW_WORD_BACK, in->language) } };
    nw_paint_bar(p, bar, 2);
}

static void nw_pause_paint(const void *st, const NwMenuIn *in, NwPaint *p)
{
    nw_pause_draw(nw_pause_table, (int)SDL_arraysize(nw_pause_table), ((const NwPauseState *)st)->row, in, p);
}

const NwScreen nw_screen_pause = {
    sizeof(NwPauseState), nw_pause_open, nw_pause_back, nw_pause_step, nw_pause_paint, false,
};
