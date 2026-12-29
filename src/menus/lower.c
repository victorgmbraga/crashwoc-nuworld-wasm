#include "menus/lower.h"

#include <SDL3/SDL.h>

#include "menus/words.h"

#define NW_SCREEN_LOWER 0xFEu
enum {
    NW_LO_BACK = 1,
    NW_LO_TITLE,
    NW_LO_PERCENT,
    NW_LO_BAR,
    NW_LO_ICON,
    NW_LO_LABEL,
    NW_LO_COUNT,
    NW_LO_GEM,
    NW_LO_GRADE,
    NW_LO_GRADE_TEXT,
    NW_LO_ALL,
};
#define NW_LO(element, index) NW_SLOT(NW_SCREEN_LOWER, element, index)

#define NW_LO_WIDE 900.0f
#define NW_LO_MARGIN 44.0f
#define NW_LO_FILL 0x070B18FFu
#define NW_LO_ROW 70.0f
#define NW_LO_MODEL 58.0f
#define NW_LO_TEXT 36.0f

typedef struct NwLo {
    NwPaint *p;
    float left, right;
} NwLo;

void nw_lower_progress(NwLower *l, const NwProgress *g)
{
    SDL_strlcpy(l->title, g->name, sizeof(l->title));
    l->percent = g->percent;
    l->crystals = g->crystals;
    l->crate_gems = g->crate_gems;
    l->clear_gems = g->clear_gems;
    l->relics = g->relics;
    for (int i = 0; i < NW_LEVEL_GEM_COUNT; i++) {
        l->gem[i] = g->gem[i];
    }
    l->grades = g->grades;
    for (int i = 0; i < g->grades; i++) {
        l->grade_won[i] = g->grade[i].won;
        l->grade_object[i] = g->grade[i].object;
    }
}

static float nw_lo_number(NwLo *c, uint32_t slot, NwTone tone, NwPaintAlign align, float size, float x, float y,
                          float room, const char *format, int won, int all)
{
    char s[32];
    SDL_snprintf(s, sizeof(s), format, won, all);
    return nw_paint_text(c->p, slot, tone, align, size, x, y, room, s, true);
}

static void nw_lo_row(NwLo *c, uint32_t index, float y, int model, const char *label, bool raw, NwCount n)
{
    const float x = c->left + NW_LO_MODEL + 22.0f, text = y + (NW_LO_ROW - nw_paint_cap(NW_LO_TEXT)) * 0.5f;
    nw_paint_model(c->p, NW_LO(NW_LO_ICON, index), model, c->left, y + (NW_LO_ROW - NW_LO_MODEL) * 0.5f, NW_LO_MODEL,
                   n.won > 0);
    const float w = nw_lo_number(c, NW_LO(NW_LO_COUNT, index), NW_TONE_TITLE, NW_ALIGN_RIGHT, NW_LO_TEXT, c->right,
                                 text, 170.0f, "%d/%d", n.won, n.all);
    nw_paint_text(c->p, NW_LO(NW_LO_LABEL, index), NW_TONE_LABEL, NW_ALIGN_LEFT, NW_LO_TEXT, x, text,
                  c->right - w - 24.0f - x, label, raw);
}

static void nw_lo_room(NwLo *c, const NwLower *l)
{
    const float full = c->right - c->left, gap = 14.0f, pad = 9.0f;
    const int gems = NW_LEVEL_GEM_COUNT - NW_LEVEL_GEM_RED;
    const float percent = nw_lo_number(c, NW_LO(NW_LO_PERCENT, 0), NW_TONE_TITLE, NW_ALIGN_RIGHT, 60.0f, c->right,
                                       40.0f, 200.0f, "%d%%", l->percent.won, 0);
    if (l->title[0]) {
        nw_paint_text(c->p, NW_LO(NW_LO_TITLE, 0), NW_TONE_TITLE, NW_ALIGN_LEFT, 60.0f, c->left, 40.0f,
                      full - percent - 30.0f, l->title, true);
    }
    nw_paint_rect(c->p, NW_LAYER_ON, NW_LO(NW_LO_BAR, 0), c->left, 102.0f, full, 10.0f, NW_PLATE_FRAME);
    nw_paint_rect(c->p, NW_LAYER_ON, NW_LO(NW_LO_BAR, 1), c->left, 102.0f,
                  full * (float)l->percent.won / (float)SDL_max(l->percent.all, 1), 10.0f, 0xFFB21EFFu);
    nw_lo_row(c, 0, 124.0f, NW_MODEL_CRYSTAL, l->crystals_word, true, l->crystals);
    nw_lo_row(c, 1, 194.0f, NW_MODEL_CRATE_GEM, nw_word(NW_WORD_CRATE, l->language), false, l->crate_gems);
    nw_lo_row(c, 2, 264.0f, NW_MODEL_GEM_CLEAR, nw_word(NW_WORD_CLEAR, l->language), false, l->clear_gems);
    const float socket = SDL_min((full - gap * (float)(gems - 1)) / (float)gems, 104.0f);
    const float step = (full - socket) / (float)(gems - 1);
    for (int i = 0; i < gems; i++) {
        const float x = c->left + step * (float)i;
        const bool have = l->gem[NW_LEVEL_GEM_RED + i];
        nw_paint_socket(c->p, NW_LAYER_ON, NW_LO(NW_LO_GEM, i), x, 346.0f, socket, socket, have);
        nw_paint_model(c->p, NW_LO(NW_LO_GEM, i), NW_MODEL_GEM_RED + i, x + pad, 346.0f + pad, socket - pad * 2.0f,
                       have);
    }
    nw_paint_rect(c->p, NW_LAYER_ON, NW_LO(NW_LO_BAR, 2), c->left, 471.0f, full, 1.5f, NW_PLATE_FRAME);
    nw_lo_row(c, 3, 483.0f, NW_MODEL_OBJECT + l->grade_object[0], l->relics_word, true, l->relics);
    const float n = (float)SDL_max(l->grades, 1), wide = (full - gap * (n - 1.0f)) / n, high = 104.0f;
    const float icon = SDL_min(80.0f, wide * 0.44f);
    for (int i = 0; i < l->grades; i++) {
        const float x = c->left + (wide + gap) * (float)i, y = 568.0f;
        const bool have = l->grade_won[i] > 0;
        nw_paint_socket(c->p, NW_LAYER_ON, NW_LO(NW_LO_GRADE, i), x, y, wide, high, have);
        nw_paint_model(c->p, NW_LO(NW_LO_GRADE, i), NW_MODEL_OBJECT + l->grade_object[i], x + pad,
                       y + (high - icon) * 0.5f, icon, have);
        nw_lo_number(c, NW_LO(NW_LO_GRADE_TEXT, i), have ? NW_TONE_TITLE : NW_TONE_DIM, NW_ALIGN_RIGHT, 48.0f,
                     x + wide - pad * 2.0f, y + (high - nw_paint_cap(48.0f)) * 0.5f, wide - icon - pad * 4.0f, "%d",
                     l->grade_won[i], 0);
    }
}

static void nw_lo_level(NwLo *c, const NwLower *l)
{
    const float full = c->right - c->left, icon = 150.0f, gap = 34.0f, room = full - icon - gap;
    const float middle = (c->left + c->right) * 0.5f, big = 130.0f, small = 70.0f;
    nw_paint_text(c->p, NW_LO(NW_LO_TITLE, 0), NW_TONE_TITLE, NW_ALIGN_CENTRE, 66.0f, middle, 58.0f, full, l->title,
                  true);
    nw_paint_rect(c->p, NW_LAYER_ON, NW_LO(NW_LO_BAR, 0), c->left, 142.0f, full, 1.5f, NW_PLATE_FRAME);
    const float line = l->counted ? 535.0f : 431.0f;
    char lives[16];
    SDL_snprintf(lives, sizeof(lives), "%d", l->lives);
    float x = middle - (icon + gap + SDL_min(nw_paint_wide(c->p, big, lives, true), room)) * 0.5f;
    if (l->counted) {
        char won[16], all[16];
        const float y = 245.0f;
        SDL_snprintf(won, sizeof(won), "%d", l->crates.won);
        SDL_snprintf(all, sizeof(all), "/%d", l->crates.all);
        const float most = nw_paint_wide(c->p, big, all + 1, true), rest = nw_paint_wide(c->p, small, all, true);
        const float fit = SDL_min(room / (most + rest), 1.0f);
        x = middle - (icon + gap + (SDL_min(nw_paint_wide(c->p, big, won, true), most) + rest) * fit) * 0.5f;
        nw_paint_model(c->p, NW_LO(NW_LO_ICON, 0), NW_MODEL_CRATE, x, y, icon, true);
        const float text = x + icon + gap, foot = y + (icon + nw_paint_cap(big * fit)) * 0.5f;
        const float w = nw_paint_text(c->p, NW_LO(NW_LO_COUNT, 0), NW_TONE_TITLE, NW_ALIGN_LEFT, big * fit, text,
                                      foot - nw_paint_cap(big * fit), most * fit, won, true);
        nw_paint_text(c->p, NW_LO(NW_LO_ALL, 0), NW_TONE_LABEL, NW_ALIGN_LEFT, small * fit, text + w,
                      foot - nw_paint_cap(small * fit), rest * fit + 1.0f, all, true);
    }
    nw_paint_model(c->p, NW_LO(NW_LO_ICON, 1), l->coco ? NW_MODEL_LIFE_COCO : NW_MODEL_LIFE_CRASH, x,
                   line - icon * 0.5f, icon, true);
    nw_paint_text(c->p, NW_LO(NW_LO_COUNT, 1), NW_TONE_TITLE, NW_ALIGN_LEFT, big, x + icon + gap,
                  line - nw_paint_cap(big) * 0.5f, room, lives, true);
}

void nw_lower_draw(const NwLower *l, float width, NwMeasure measure, NwPaint *p)
{
    nw_paint_begin(p, width, measure);
    if (l->kind == NW_LOWER_DARK) {
        return;
    }
    const float wide = SDL_min(width, NW_LO_WIDE);
    p->left = (width - wide) * 0.5f;
    p->right = p->left + wide;
    p->margin = NW_LO_MARGIN;
    NwLo c = { p, p->left + p->margin, p->right - p->margin };
    nw_paint_rect(p, NW_LAYER_BACK, NW_LO(NW_LO_BACK, 0), 0.0f, 0.0f, width, NW_PAINT_HEIGHT, NW_LO_FILL);
    if (l->kind == NW_LOWER_ROOM) {
        nw_lo_room(&c, l);
    } else {
        nw_lo_level(&c, l);
    }
}
