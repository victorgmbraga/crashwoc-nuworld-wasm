#include "menus/list.h"

#include <SDL3/SDL.h>

#define NW_LIST_TOP 186.0f
#define NW_LIST_HIGH 430.0f
#define NW_LIST_ROW 46.0f
#define NW_LIST_SECTION 38.0f
#define NW_LIST_IN 56.0f
#define NW_LIST_MARK 6.0f
#define NW_LIST_MARK_ROOM 16.0f
#define NW_LIST_WUMPA 34.0f
#define NW_LIST_SIZE 28.0f
#define NW_LIST_ARROW 26.0f
#define NW_LIST_GAP 14.0f
#define NW_LIST_BLOCKS 10
#define NW_LIST_NUMBER "400%"
#define NW_CARD_PAD 24.0f
#define NW_CARD_LINE 26.0f
#define NW_CARD_LINES 9

static int nw_list_line(const NwList *l, int tab, int line, int by)
{
    do {
        line += by;
    } while (line >= 0 && line < l->lines && !l->kind(tab, line));
    return line >= 0 && line < l->lines ? line : NW_LIST_NONE;
}

static int nw_list_row(const NwList *l, int tab, int row, int by)
{
    do {
        row = (row + by + l->lines) % l->lines;
    } while (l->kind(tab, row) != NW_LINE_ROW);
    return row;
}

static float nw_list_high(const NwList *l, int tab, int from, int to)
{
    float high = 0.0f;
    for (int i = from; i <= to; i++) {
        const NwLineKind kind = l->kind(tab, i);
        high += !kind ? 0.0f : kind == NW_LINE_SECTION ? NW_LIST_SECTION : NW_LIST_ROW;
    }
    return high;
}

static void nw_list_scroll(const NwList *l, NwListState *s, int by)
{
    const int next = nw_list_row(l, s->tab, s->row, by);
    int from = by < 0 && next < s->row ? next : s->row, to = by > 0 && next > s->row ? next : s->row;
    const int above = nw_list_line(l, s->tab, from, -1);
    if (above != NW_LIST_NONE && l->kind(s->tab, above) == NW_LINE_SECTION) {
        from = above;
    }
    s->first = SDL_min(s->first, from);
    while (nw_list_high(l, s->tab, s->first, to) > NW_LIST_HIGH) {
        s->first = nw_list_line(l, s->tab, s->first, 1);
    }
}

void nw_list_tab(const NwList *l, NwListState *s, int tab)
{
    s->tab = tab;
    s->row = nw_list_row(l, tab, l->lines - 1, 1);
    s->first = nw_list_line(l, tab, -1, 1);
}

bool nw_list_key(const NwList *l, NwListState *s, uint32_t key)
{
    if (key & (NW_KEY_UP | NW_KEY_DOWN)) {
        const int by = key & NW_KEY_UP ? -1 : 1;
        s->row = nw_list_row(l, s->tab, s->row, by);
        nw_list_scroll(l, s, by);
        return true;
    }
    if (key & (NW_KEY_PREV | NW_KEY_NEXT)) {
        nw_list_tab(l, s, (s->tab + (key == NW_KEY_PREV ? l->tabs - 1 : 1)) % l->tabs);
        return true;
    }
    return false;
}

static void nw_list_head(const NwList *l, NwPaint *p, const NwMenuIn *in, NwRowText title)
{
    const float left = p->left + p->margin, right = p->right - p->margin;
    const NwText level = NW_TEXT_GAME(level);
    const float wide = nw_paint_text(p, NW_SLOT(l->screen, NW_L_TITLE, 0), NW_TONE_TITLE, NW_ALIGN_LEFT, 52.0f, left,
                                     52.0f, (right - left) * 0.45f, title.text, title.raw);
    const float room = right - left - wide - NW_CARD_PAD;
    const float name = nw_menu_text(p, in, NW_SLOT(l->screen, NW_L_LEVEL, 0), NW_TONE_LABEL, NW_ALIGN_RIGHT, 20.0f,
                                    right, 70.0f, room * 0.65f, &level);
    nw_paint_text(p, NW_SLOT(l->screen, NW_L_PAUSED, 0), NW_TONE_DIM, NW_ALIGN_RIGHT, 20.0f, right - name - 8.0f,
                  70.0f, room - name - 8.0f, nw_word(NW_WORD_PAUSED_IN, in->language), false);
}

static void nw_list_tabs(const NwList *l, NwPaint *p, const NwMenuIn *in, int tab)
{
    const float left = p->left + p->margin, right = p->right - p->margin, size = 24.0f, y = 126.0f;
    const float gap = nw_paint_between(p, 16.0f, 26.0f);
    float all = nw_paint_wide(p, size, "q", true) + nw_paint_wide(p, size, "r", true);
    for (int i = 0; i < l->tabs; i++) {
        all += nw_paint_wide(p, size, l->tab(i, in->language), false);
    }
    const float narrow = SDL_min((right - left - gap * (float)(l->tabs + 1)) / all, 1.0f);
    float x = left;
    for (int i = -1; i <= l->tabs; i++) {
        const bool name = i >= 0 && i < l->tabs;
        const char *text = name ? l->tab(i, in->language) : i < 0 ? "q" : "r";
        const float wide = nw_paint_wide(p, size, text, !name) * narrow;
        nw_paint_text(p, name ? NW_SLOT(l->screen, NW_L_TAB, i) : NW_SLOT(l->screen, NW_L_SHOULDER, i < 0),
                      !name ? NW_TONE_LABEL : i == tab ? NW_TONE_SELECTED : NW_TONE_DIM, NW_ALIGN_LEFT, size, x, y,
                      wide, text, !name);
        if (i == tab) {
            nw_paint_rect(p, NW_LAYER_ON, NW_SLOT(l->screen, NW_L_TAB_BAR, i), x, 154.0f, wide, 4.0f, 0x2F9DFFFFu);
        }
        x += wide + gap;
    }
    nw_paint_rect(p, NW_LAYER_ON, NW_SLOT(l->screen, NW_L_LINE, 0), left, 172.0f, right - left, 1.5f, NW_PLATE_FRAME);
}

typedef struct NwListBox {
    float x, right;
    float block, gap;
} NwListBox;

static float nw_list_blocks(const NwListBox *b)
{
    return (b->block + b->gap) * NW_LIST_BLOCKS - b->gap;
}

static void nw_list_slider(const NwList *l, NwPaint *p, const NwListItem *item, const NwListBox *b, float x,
                           float middle)
{
    const NwRow *r = item->slider;
    const int on = ((item->at - r->min) * NW_LIST_BLOCKS + (r->max - r->min) / 2) / (r->max - r->min);
    for (int i = 0; i < NW_LIST_BLOCKS; i++, x += b->block + b->gap) {
        nw_paint_rect(p, NW_LAYER_ON, NW_SLOT(l->screen, NW_L_BLOCK, i), x, middle - 10.0f, b->block, 20.0f,
                      i < on ? 0x3AA6FFFFu : 0xFFFFFF29u);
    }
}

static void nw_list_cut(NwPaint *p, char *text, float room)
{
    size_t n = SDL_strlen(text);
    while (n && (n + 1 >= sizeof(((NwPaintItem *)0)->text) || nw_paint_wide(p, NW_LIST_SIZE, text, false) > room)) {
        do {
            n--;
        } while (n && ((unsigned char)text[n] & 0xC0) == 0x80);
        text[n] = '\0';
    }
}

static void nw_list_item(const NwList *l, NwPaint *p, NwListItem *item, const NwListBox *b, float y, bool chosen)
{
    const float size = NW_LIST_SIZE, x = b->x + NW_LIST_IN, middle = y + NW_LIST_ROW * 0.5f;
    const float top = middle - nw_paint_cap(size) * 0.5f, edge = b->right - NW_LIST_ARROW;
    const bool open = !item->closed, lit = chosen && open;
    const NwRowText label = item->label, value = item->value;
    float room = edge - x - NW_LIST_ARROW - NW_LIST_GAP;
    float name = nw_paint_wide(p, size, label.text, label.raw), wide = nw_paint_wide(p, size, value.text, value.raw);
    float less = edge;
    if (item->slider) {
        const float number = nw_paint_wide(p, size, NW_LIST_NUMBER, true) + NW_LIST_GAP;
        less -= number + nw_list_blocks(b);
        room -= number + nw_list_blocks(b);
        name = SDL_min(name, room);
    } else {
        if (item->cut) {
            nw_list_cut(p, item->text, (room - name * NW_PAINT_NARROW) / NW_PAINT_NARROW);
            wide = nw_paint_wide(p, size, value.text, value.raw);
        }
        const float narrow = SDL_min(room / (name + wide), 1.0f);
        name *= narrow;
        wide *= narrow;
        less -= wide;
    }
    nw_paint_text(p, NW_SLOT(l->screen, NW_L_LABEL, item->id),
                  lit ? NW_TONE_SELECTED : open ? NW_TONE_LABEL : NW_TONE_DIM, NW_ALIGN_LEFT, size, x, top, name,
                  label.text, label.raw);
    if (value.text[0]) {
        nw_paint_text(p, NW_SLOT(l->screen, NW_L_VALUE, item->id),
                      lit ? NW_TONE_SELECTED : open ? item->value_tone : NW_TONE_DIM, NW_ALIGN_RIGHT, size, edge, top,
                      wide, value.text, value.raw);
    }
    if (chosen) {
        nw_paint_model(p, NW_SLOT(l->screen, NW_L_WUMPA, 0), NW_MODEL_WUMPA, b->x, middle - NW_LIST_WUMPA * 0.5f,
                       NW_LIST_WUMPA, true);
    }
    if (lit && item->arrows) {
        const float gap = NW_LIST_ARROW - nw_paint_wide(p, size, ">", true);
        nw_paint_text(p, NW_SLOT(l->screen, NW_L_LESS, item->id), NW_TONE_SELECTED, NW_ALIGN_RIGHT, size, less - gap,
                      top, NW_LIST_ARROW, "<", true);
        nw_paint_text(p, NW_SLOT(l->screen, NW_L_MORE, item->id), NW_TONE_SELECTED, NW_ALIGN_LEFT, size, edge + gap,
                      top, NW_LIST_ARROW, ">", true);
        if (item->slider) {
            nw_list_slider(l, p, item, b, less, middle);
        }
    }
}

static void nw_list_lines(const NwList *l, NwPaint *p, const NwMenuIn *in, const NwListState *s)
{
    const float wide = nw_paint_between(p, 540.0f, 704.0f), end = NW_LIST_TOP + NW_LIST_HIGH;
    NwListBox b = { .x = p->left + p->margin, .block = nw_paint_between(p, 8.0f, 14.0f),
                    .gap = nw_paint_between(p, 3.0f, 4.0f) };
    b.right = b.x + wide - NW_LIST_MARK_ROOM;
    float y = NW_LIST_TOP;
    for (int i = s->first; i != NW_LIST_NONE; i = nw_list_line(l, s->tab, i, 1)) {
        const bool section = l->kind(s->tab, i) == NW_LINE_SECTION;
        const float high = section ? NW_LIST_SECTION : NW_LIST_ROW;
        if (y + high + (section ? NW_LIST_ROW : 0.0f) > end) {
            break;
        }
        NwListItem item = { .value_tone = NW_TONE_WHITE };
        l->item(in, s->tab, i, &item);
        if (section) {
            nw_paint_text(p, NW_SLOT(l->screen, NW_L_LABEL, item.id), NW_TONE_DIM, NW_ALIGN_LEFT, 20.0f,
                          b.x + NW_LIST_IN, y + 14.0f, b.right - b.x - NW_LIST_IN, item.label.text, item.label.raw);
        } else {
            nw_list_item(l, p, &item, &b, y, i == s->row);
        }
        y += high;
    }
    const int top = nw_list_line(l, s->tab, -1, 1);
    const float all = nw_list_high(l, s->tab, top, l->lines - 1);
    if (all > NW_LIST_HIGH) {
        const float mark = NW_LIST_HIGH * NW_LIST_HIGH / all;
        const float at = SDL_min(nw_list_high(l, s->tab, top, s->first - 1) / (all - NW_LIST_HIGH), 1.0f);
        nw_paint_rect(p, NW_LAYER_ON, NW_SLOT(l->screen, NW_L_MARK, 0), b.x + wide - NW_LIST_MARK,
                      NW_LIST_TOP + (NW_LIST_HIGH - mark) * at, NW_LIST_MARK, mark, 0xFFFFFF47u);
    }
}

void nw_list_draw(const NwList *l, const NwListState *s, const NwMenuIn *in, NwRowText title, NwPaint *p)
{
    nw_paint_rect(p, NW_LAYER_BACK, NW_SLOT(l->screen, NW_L_OVER, 0), 0.0f, 0.0f, p->width, NW_PAINT_HEIGHT,
                  0x04060EB8u);
    nw_list_head(l, p, in, title);
    nw_list_tabs(l, p, in, s->tab);
    nw_list_lines(l, p, in, s);
}

NwListCard nw_list_card(const NwList *l, NwPaint *p)
{
    const float wide = nw_paint_between(p, 300.0f, 330.0f), x = p->right - p->margin - wide;
    return (NwListCard){ p, l->screen, x, wide, x + NW_CARD_PAD, wide - NW_CARD_PAD * 2.0f,
                         NW_LIST_TOP + NW_CARD_PAD };
}

void nw_list_card_name(NwListCard *c, uint32_t id, NwRowText name)
{
    nw_paint_text(c->p, NW_SLOT(c->screen, NW_L_NAME, id), NW_TONE_LABEL, NW_ALIGN_LEFT, 24.0f, c->left, c->y, c->room,
                  name.text, name.raw);
    c->y += nw_paint_cap(24.0f) + 16.0f;
}

void nw_list_card_text(NwListCard *c, uint32_t element, uint32_t id, NwTone tone, const char *text)
{
    const int lines = nw_paint_lines(c->p, NW_SLOT(c->screen, element, id), tone, NW_ALIGN_LEFT, 20.0f, c->left, c->y,
                                     c->room, NW_CARD_LINE, NW_CARD_LINES, text, false);
    c->y += NW_CARD_LINE * (float)(lines - 1) + nw_paint_cap(20.0f);
}

void nw_list_card_end(NwListCard *c)
{
    nw_paint_plate(c->p, NW_LAYER_PLATE, NW_SLOT(c->screen, NW_L_CARD, 0), c->x, NW_LIST_TOP, c->wide,
                   c->y + NW_CARD_PAD - NW_LIST_TOP, NW_PLATE_FILL, NW_PLATE_FRAME);
}
