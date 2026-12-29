#include "gfx/softpaint.h"

#include <math.h>
#include <string.h>

#include <SDL3/SDL.h>

bool nw_soft_make(NwSoftImage *i, int w, int h)
{
    i->rgba = w > 0 && h > 0 ? SDL_calloc((size_t)w * (size_t)h, 4) : NULL;
    i->w = i->rgba ? w : 0;
    i->h = i->rgba ? h : 0;
    return i->rgba != NULL;
}

void nw_soft_free(NwSoftImage *i)
{
    SDL_free(i->rgba);
    SDL_zerop(i);
}

static void nw_soft_over(uint8_t *to, const float from[4])
{
    const float rest = 1.0f - from[3] / 255.0f;
    for (int i = 0; i < 4; i++) {
        to[i] = (uint8_t)SDL_min(from[i] + (float)to[i] * rest + 0.5f, 255.0f);
    }
}

static float nw_soft_cover(int pixel, float from, float to)
{
    return SDL_min((float)pixel + 1.0f, to) - SDL_max((float)pixel, from);
}

static bool nw_soft_same(const uint32_t rgba[4])
{
    return rgba[0] == rgba[1] && rgba[0] == rgba[2] && rgba[0] == rgba[3];
}

static void nw_soft_corner(float out[4], uint32_t rgba)
{
    out[3] = (float)(rgba & 0xFF);
    for (int i = 0; i < 3; i++) {
        out[i] = (float)(rgba >> (24 - 8 * i) & 0xFF) * out[3] / 255.0f;
    }
}

typedef struct NwSoftBox {
    int x0, x1, y0, y1;
} NwSoftBox;

static bool nw_soft_box(NwSoftBox *b, const NwSoftImage *to, float x, float y, float w, float h)
{
    b->x0 = SDL_max((int)floorf(x), 0);
    b->y0 = SDL_max((int)floorf(y), 0);
    b->x1 = SDL_min((int)ceilf(x + w), to->w);
    b->y1 = SDL_min((int)ceilf(y + h), to->h);
    return w > 0.0f && h > 0.0f && b->x0 < b->x1 && b->y0 < b->y1;
}

void nw_soft_rect(NwSoftImage *to, float x, float y, float w, float h, const uint32_t rgba[4])
{
    NwSoftBox b;
    float corner[4][4];
    if (!nw_soft_box(&b, to, x, y, w, h)) {
        return;
    }
    const bool same = nw_soft_same(rgba);
    for (int k = 0; k < 4; k++) {
        nw_soft_corner(corner[k], rgba[k]);
    }
    for (int py = b.y0; py < b.y1; py++) {
        const float down = SDL_clamp(((float)py + 0.5f - y) / h, 0.0f, 1.0f), high = nw_soft_cover(py, y, y + h);
        uint8_t *row = to->rgba + (size_t)py * (size_t)to->w * 4;
        for (int px = b.x0; px < b.x1; px++) {
            const float across = SDL_clamp(((float)px + 0.5f - x) / w, 0.0f, 1.0f);
            const float cover = high * nw_soft_cover(px, x, x + w);
            float c[4];
            for (int i = 0; i < 4; i++) {
                const float top = corner[0][i] + (corner[1][i] - corner[0][i]) * across;
                const float bottom = corner[2][i] + (corner[3][i] - corner[2][i]) * across;
                c[i] = (same ? corner[0][i] : top + (bottom - top) * down) * cover;
            }
            nw_soft_over(row + (size_t)px * 4, c);
        }
    }
}

static void nw_soft_sample(const NwSoftImage *from, float x, float y, float out[4])
{
    const float fx = floorf(x), fy = floorf(y), ax = x - fx, ay = y - fy;
    out[0] = out[1] = out[2] = out[3] = 0.0f;
    for (int k = 0; k < 4; k++) {
        const int sx = (int)fx + (k & 1), sy = (int)fy + (k >> 1);
        const float part = (k & 1 ? ax : 1.0f - ax) * (k >> 1 ? ay : 1.0f - ay);
        if (sx < 0 || sy < 0 || sx >= from->w || sy >= from->h || part <= 0.0f) {
            continue;
        }
        const uint8_t *c = from->rgba + ((size_t)sy * (size_t)from->w + (size_t)sx) * 4;
        for (int i = 0; i < 4; i++) {
            out[i] += part * (float)c[i];
        }
    }
}

void nw_soft_draw(NwSoftImage *to, const NwSoftImage *from, float x, float y, float w, float h)
{
    NwSoftBox b;
    if (!from->rgba || !nw_soft_box(&b, to, x - 1.0f, y - 1.0f, w + 2.0f, h + 2.0f)) {
        return;
    }
    const float sx = (float)from->w / w, sy = (float)from->h / h;
    for (int py = b.y0; py < b.y1; py++) {
        uint8_t *row = to->rgba + (size_t)py * (size_t)to->w * 4;
        for (int px = b.x0; px < b.x1; px++) {
            float c[4];
            nw_soft_sample(from, ((float)px + 0.5f - x) * sx - 0.5f, ((float)py + 0.5f - y) * sy - 0.5f, c);
            if (c[3] > 0.0f) {
                nw_soft_over(row + (size_t)px * 4, c);
            }
        }
    }
}
