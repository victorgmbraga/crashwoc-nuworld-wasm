#include "menus/options.h"

#include <SDL3/SDL.h>

#include "menus/list.h"

#define NW_CHIP_HIGH 32.0f
#define NW_CHIP_PAD 8.0f

typedef struct NwOptionsState {
    NwListState list;
    bool armed;
} NwOptionsState;

int nw_options_chosen(const NwMenu *m)
{
    return nw_menu_top(m) == NW_SCREEN_OPTIONS ? ((const NwOptionsState *)m->slot[m->depth - 1].state)->list.row
                                               : NW_OPTIONS_NONE;
}

static NwLineKind nw_options_kind(int tab, int line)
{
    const NwRow *r = nw_row(line);
    return r->tab != tab ? NW_LINE_NONE : r->kind == NW_KIND_SECTION ? NW_LINE_SECTION : NW_LINE_ROW;
}

static void nw_options_item(const NwMenuIn *in, int tab, int line, NwListItem *item)
{
    (void)tab;
    const NwRow *r = nw_row(line);
    item->id = r->id;
    item->label = nw_row_label(r, in);
    if (r->kind == NW_KIND_SECTION) {
        return;
    }
    item->closed = !nw_row_open(r, in->view, in->counted);
    item->arrows = r->kind != NW_KIND_LINK;
    if (r->kind == NW_KIND_LINK) {
        item->value = (NwRowText){ ">", true };
        item->value_tone = NW_TONE_LABEL;
        return;
    }
    item->value = nw_row_value(r, in, item->text, sizeof(((NwPaintItem *)0)->text));
    item->cut = r->type == NW_TYPE_TEXT && item->value.text == item->text;
    item->slider = r->kind == NW_KIND_SLIDER ? r : NULL;
    item->at = nw_row_get(r, in->view);
}

static const NwList nw_options_list = {
    NW_SCREEN_OPTIONS, NW_TAB_COUNT, NW_ROW_COUNT, nw_options_kind, nw_tab_word, nw_options_item,
};

static void nw_options_open(void *st, const NwMenuIn *in, int arg)
{
    (void)in;
    (void)arg;
    nw_list_tab(&nw_options_list, &((NwOptionsState *)st)->list, 0);
}

static void nw_options_set(NwOptionsState *s, NwMenuOut *out, int value)
{
    out->act = NW_ACT_SET;
    out->row = s->list.row;
    out->value = value;
    out->sound = NW_SOUND_MOVE;
}

static void nw_options_change(NwOptionsState *s, const NwMenuIn *in, uint32_t key, NwMenuOut *out)
{
    const NwRow *r = nw_row(s->list.row);
    if (!nw_row_open(r, in->view, in->counted) || (key == NW_KEY_OK && r->kind == NW_KIND_SLIDER)) {
        return;
    }
    if (r->kind == NW_KIND_LINK) {
        if (key == NW_KEY_OK) {
            out->push = NW_SCREEN_BUTTONS;
            out->sound = NW_SOUND_OK;
        }
        return;
    }
    const int now = nw_row_get(r, in->view);
    const int value = nw_row_step(r, in->view, key & NW_KEY_LEFT ? -1 : 1, (key & NW_KEY_AGAIN) != 0);
    if (r->id == NW_ROW_AUTOSAVE && value == NW_AUTOSAVE_ON && in->view->save.newer_autosave) {
        s->armed = value != now;
        out->sound = s->armed ? NW_SOUND_MOVE : NW_SOUND_NONE;
    } else if (value != now) {
        nw_options_set(s, out, value);
    }
}

static void nw_options_step(void *st, const NwMenuIn *in, uint32_t key, NwMenuOut *out)
{
    NwOptionsState *s = st;
    const uint32_t sides = NW_KEY_LEFT | NW_KEY_RIGHT;
    if (s->armed && key && !((key & sides) && (key & NW_KEY_AGAIN))) {
        s->armed = false;
        if (key == NW_KEY_OK) {
            nw_options_set(s, out, NW_AUTOSAVE_OVER_NEWER);
        }
        if (key & (sides | NW_KEY_OK)) {
            return;
        }
    }
    if (nw_list_key(&nw_options_list, &s->list, key)) {
        out->sound = NW_SOUND_MOVE;
    } else if (key & (sides | NW_KEY_OK)) {
        nw_options_change(s, in, key, out);
    } else if (key == NW_KEY_BACK) {
        out->pop = true;
        out->sound = NW_SOUND_BACK;
    }
}

static void nw_options_chips(NwPaint *p, const NwRow *r, float x, float y, float room)
{
    char text[2][24];
    float wide[2], all = 0.0f;
    SDL_snprintf(text[0], sizeof(text[0]), "PS2 %d%%", r->ps2);
    SDL_snprintf(text[1], sizeof(text[1]), "NUWORLD %d%%", r->nuworld);
    for (int i = 0; i < 2; i++) {
        wide[i] = nw_paint_wide(p, 20.0f, text[i], false);
        all += wide[i];
    }
    const float narrow = SDL_min((room - NW_CHIP_PAD * 5.0f) / all, 1.0f);
    for (int i = 0; i < 2; i++) {
        const float w = wide[i] * narrow;
        nw_paint_plate(p, NW_LAYER_ON, NW_SLOT(NW_SCREEN_OPTIONS, NW_L_CHIP, i), x, y, w + NW_CHIP_PAD * 2.0f,
                       NW_CHIP_HIGH, NW_PLATE_FILL, NW_PLATE_FRAME);
        nw_paint_text(p, NW_SLOT(NW_SCREEN_OPTIONS, NW_L_CHIP_TEXT, i), NW_TONE_WHITE, NW_ALIGN_LEFT, 20.0f,
                      x + NW_CHIP_PAD, y + (NW_CHIP_HIGH - nw_paint_cap(20.0f)) * 0.5f, w, text[i], false);
        x += w + NW_CHIP_PAD * 3.0f;
    }
}

static void nw_options_card(NwPaint *p, const NwMenuIn *in, const NwOptionsState *s)
{
    const NwRow *r = nw_row(s->list.row);
    NwListCard c = nw_list_card(&nw_options_list, p);
    nw_list_card_name(&c, r->id, nw_row_label(r, in));
    nw_list_card_text(&c, NW_L_HELP, r->id, NW_TONE_WHITE,
                      s->armed ? nw_word(NW_WORD_NEWER_AUTOSAVE, in->language) : nw_row_help(r, in->language));
    if (r->nuworld) {
        c.y += NW_CARD_GAP;
        nw_options_chips(p, r, c.left, c.y, c.room);
        c.y += NW_CHIP_HIGH;
    }
    const NwWord note = nw_row_waits(r, in->view) ? NW_WORD_NEXT_START
                        : nw_row_open(r, in->view, in->counted) ||
                                  (r->id == NW_ROW_RESOLUTION && !in->view->f.android)
                              ? NW_WORD_COUNT
                              : NW_WORD_NOT_HERE;
    if (note != NW_WORD_COUNT) {
        c.y += NW_CARD_GAP;
        nw_list_card_text(&c, NW_L_NOTE, note, NW_TONE_LABEL, nw_word(note, in->language));
    }
    nw_list_card_end(&c);
}

static void nw_options_draw(const void *st, const NwMenuIn *in, NwPaint *p)
{
    const NwOptionsState *s = st;
    const bool link = nw_row(s->list.row)->kind == NW_KIND_LINK;
    nw_list_draw(&nw_options_list, &s->list, in, (NwRowText){ in->game->options, true }, p);
    nw_options_card(p, in, s);
    const NwBarItem bar[] = { { link ? "x" : "<>", nw_word(link ? NW_WORD_SELECT : NW_WORD_CHANGE, in->language) },
                              { "t", nw_word(NW_WORD_BACK, in->language) } };
    nw_paint_bar(p, bar, 2);
}

const NwScreen nw_screen_options = {
    sizeof(NwOptionsState), nw_options_open, NULL, nw_options_step, nw_options_draw, false,
};
