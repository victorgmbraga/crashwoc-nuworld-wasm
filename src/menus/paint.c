#include "menus/paint.h"

#include <SDL3/SDL.h>

#define NW_CONTENT_LEAST 960.0f
#define NW_CONTENT_MOST 1280.0f
#define NW_MARGIN_LEAST 48.0f
#define NW_MARGIN_MOST 96.0f
#define NW_FONT_PX 90.0f
#define NW_CELL_PX 48.0f
#define NW_CAP_PX 65.0f
#define NW_FONT_LEAST (0.22f * NW_FONT_PX)
#define NW_OVERHANG 0.15f
#define NW_OVERHANG_PERCENT 0.3f

#define NW_FRAME_PX 1.5f
#define NW_SOCKET_FILL 0x04060EB3u
#define NW_SOCKET_FRAME 0xFFFFFF1Fu
#define NW_SOCKET_LIT 0xFFB21E1Au
#define NW_SOCKET_LIT_FRAME 0xFFB21E73u

#define NW_BAR_MIDDLE 672.0f
#define NW_BAR_SIZE 22.0f
#define NW_BAR_GAP 34.0f
#define NW_BAR_PAD 14.0f
#define NW_BAR_HIGH 40.0f

#define NW_SLOT_PART(slot, part) ((slot) | (uint32_t)(part) << 12)

void nw_paint_begin(NwPaint *p, float width, NwMeasure measure)
{
    float content = SDL_clamp(width, NW_CONTENT_LEAST, NW_CONTENT_MOST);
    p->width = width;
    p->left = (width - content) * 0.5f;
    p->right = p->left + content;
    p->margin = nw_paint_between(p, NW_MARGIN_LEAST, NW_MARGIN_MOST);
    p->measure = measure;
    p->covered = p->over = false;
    p->n = p->dropped = 0;
}

float nw_paint_between(const NwPaint *p, float from, float to)
{
    return from + (to - from) * (p->right - p->left - NW_CONTENT_LEAST) / (NW_CONTENT_MOST - NW_CONTENT_LEAST);
}

float nw_paint_cap(float size)
{
    return size * (NW_CAP_PX / NW_FONT_PX);
}

static NwPaintItem *nw_paint_add(NwPaint *p, NwPaintKind kind, uint32_t slot, float x, float y, float w, float h)
{
    if (p->n == NW_PAINT_ITEMS) {
        p->dropped++;
        return NULL;
    }
    NwPaintItem *i = &p->item[p->n++];
    SDL_zerop(i);
    i->kind = (uint8_t)kind;
    i->slot = slot;
    i->over = p->over;
    i->x = x;
    i->y = y;
    i->w = w;
    i->h = h;
    return i;
}

void nw_paint_shade(NwPaint *p, NwPaintLayer layer, uint32_t slot, float x, float y, float w, float h,
                    const uint32_t rgba[4])
{
    NwPaintItem *i = nw_paint_add(p, NW_PAINT_RECT, slot, x, y, w, h);
    if (i) {
        i->layer = (uint8_t)layer;
        SDL_memcpy(i->rgba, rgba, sizeof(i->rgba));
    }
}

void nw_paint_rect(NwPaint *p, NwPaintLayer layer, uint32_t slot, float x, float y, float w, float h, uint32_t rgba)
{
    nw_paint_shade(p, layer, slot, x, y, w, h, (const uint32_t[4]){ rgba, rgba, rgba, rgba });
}

void nw_paint_picture(NwPaint *p, uint32_t slot, int picture, float x, float y, float w, float h, uint32_t rgba)
{
    const int at = p->n;
    nw_paint_rect(p, NW_LAYER_PICTURE, slot, x, y, w, h, rgba);
    if (p->n > at) {
        p->item[at].picture = (int16_t)picture;
    }
}

void nw_paint_plate(NwPaint *p, NwPaintLayer layer, uint32_t slot, float x, float y, float w, float h, uint32_t fill,
                    uint32_t frame)
{
    const float f = NW_FRAME_PX;
    nw_paint_rect(p, layer, slot, x, y, w, h, fill);
    nw_paint_rect(p, layer, NW_SLOT_PART(slot, 1), x, y, w, f, frame);
    nw_paint_rect(p, layer, NW_SLOT_PART(slot, 2), x, y + h - f, w, f, frame);
    nw_paint_rect(p, layer, NW_SLOT_PART(slot, 3), x, y + f, f, h - f * 2.0f, frame);
    nw_paint_rect(p, layer, NW_SLOT_PART(slot, 4), x + w - f, y + f, f, h - f * 2.0f, frame);
}

static float nw_paint_cells(const NwPaint *p, const char *text, bool raw)
{
    size_t n = SDL_strlen(text);
    if (n == 0) {
        return 0.0f;
    }
    return p->measure(text, raw) * NW_CELL_PX / NW_FONT_PX +
           (text[n - 1] == '%' ? NW_OVERHANG_PERCENT : NW_OVERHANG);
}

float nw_paint_wide(const NwPaint *p, float size, const char *text, bool raw)
{
    return nw_paint_cells(p, text, raw) * SDL_max(size, NW_FONT_LEAST);
}

float nw_paint_text(NwPaint *p, uint32_t slot, NwTone tone, NwPaintAlign align, float size, float x, float y,
                    float room, const char *text, bool raw)
{
    float fit = SDL_max(size, NW_FONT_LEAST), narrow = 1.0f;
    float cells = nw_paint_cells(p, text, raw);
    if (cells * fit > room) {
        fit = SDL_clamp(room / (cells * NW_PAINT_NARROW), NW_FONT_LEAST, fit);
        narrow = SDL_clamp(room / (cells * fit), NW_PAINT_NARROW, 1.0f);
    }
    float w = cells * fit * narrow, h = nw_paint_cap(fit);
    x -= align == NW_ALIGN_RIGHT ? w : align == NW_ALIGN_CENTRE ? w * 0.5f : 0.0f;
    y += (nw_paint_cap(size) - h) * 0.5f;
    NwPaintItem *i = nw_paint_add(p, NW_PAINT_TEXT, slot, x, y, w, h);
    if (i) {
        i->tone = (uint8_t)(p->covered && tone == NW_TONE_SELECTED ? NW_TONE_TITLE : tone);
        i->size = fit;
        i->narrow = narrow;
        i->raw = raw;
        SDL_strlcpy(i->text, text, sizeof(i->text));
    }
    return w;
}

int nw_paint_lines(NwPaint *p, uint32_t slot, NwTone tone, NwPaintAlign align, float size, float x, float y,
                   float room, float line, int most, const char *text, bool raw)
{
    int n = 0;
    while (*text && n < most) {
        char row[sizeof(((NwPaintItem *)0)->text)];
        size_t all = SDL_strlen(text), take = n < most - 1 ? 0 : all;
        for (size_t at = 1; n < most - 1 && at <= all; at++) {
            if (at < all && text[at] != ' ' && (take || text[at - 1] != '-')) {
                continue;
            }
            SDL_strlcpy(row, text, SDL_min(at + 1, sizeof(row)));
            if (take && nw_paint_wide(p, size, row, raw) > room) {
                break;
            }
            take = at;
        }
        SDL_strlcpy(row, text, SDL_min(take + 1, sizeof(row)));
        nw_paint_text(p, NW_SLOT_PART(slot, n), tone, align, size, x, y + line * (float)n, room, row, raw);
        text += take;
        text += *text == ' ';
        n++;
    }
    return n;
}

void nw_paint_socket(NwPaint *p, NwPaintLayer layer, uint32_t slot, float x, float y, float w, float h, bool have)
{
    nw_paint_plate(p, layer, slot, x, y, w, h, have ? NW_SOCKET_LIT : NW_SOCKET_FILL,
                   have ? NW_SOCKET_LIT_FRAME : NW_SOCKET_FRAME);
}

void nw_paint_model(NwPaint *p, uint32_t slot, int model, float x, float y, float size, bool have)
{
    NwPaintItem *i = nw_paint_add(p, NW_PAINT_MODEL, slot, x, y, size, size);
    if (i) {
        i->model = (int16_t)model;
        i->size = size;
        i->dark = !have;
    }
}

void nw_paint_bar(NwPaint *p, const NwBarItem *items, int n)
{
    if (p->covered) {
        return;
    }
    float left = p->left + p->margin, x = left, y = NW_BAR_MIDDLE - nw_paint_cap(NW_BAR_SIZE) * 0.5f;
    for (int k = 0; k < n; k++) {
        uint32_t slot = NW_SLOT(NW_SCREEN_SHARED, NW_SHARED_BAR, (unsigned char)items[k].icon[0]);
        x += k ? NW_BAR_GAP : 0.0f;
        x += nw_paint_text(p, slot, NW_TONE_LABEL, NW_ALIGN_LEFT, NW_BAR_SIZE, x, y, p->right - x, items[k].icon, true);
        x += NW_BAR_SIZE * 0.3f;
        x += nw_paint_text(p, NW_SLOT_PART(slot, 1), NW_TONE_LABEL, NW_ALIGN_LEFT, NW_BAR_SIZE, x, y, p->right - x,
                           items[k].word, false);
    }
    nw_paint_rect(p, NW_LAYER_PLATE, NW_SLOT(NW_SCREEN_SHARED, NW_SHARED_BAR_PLATE, 0), left - NW_BAR_PAD,
                  NW_BAR_MIDDLE - NW_BAR_HIGH * 0.5f, x - left + NW_BAR_PAD * 2.0f, NW_BAR_HIGH, NW_PLATE_FILL);
}
