#include "platform/touch.h"

#include <SDL3/SDL.h>

#include "shim/shim.h"

#define NW_TOUCH_FINGERS 10
#define NW_TOUCH_HIGH 270.0f
#define NW_TOUCH_WIDE 650.0f
#define NW_TOUCH_STICK_FULL 44.0f
#define NW_TOUCH_STICK_DEAD 6.0f
#define NW_TOUCH_KNOB 22.0f
#define NW_TOUCH_DPAD_REACH 1.5f
#define NW_TOUCH_REACH 1.35f
#define NW_TOUCH_EXTRA 12.0f
#define NW_TOUCH_CENTRE 0.2f
#define NW_TOUCH_ONE 27.0f
#define NW_TOUCH_TOOL 24.0f
#define NW_TOUCH_SIZE_MIN 50
#define NW_TOUCH_SIZE_MAX 200
#define NW_TOUCH_SIZE_STEP 10
#define NW_TOUCH_FIT 0.9f
#define NW_TOUCH_TAP_MS 500
#define NW_TOUCH_KNOCK 4
#define NW_TOUCH_KNOCK_MS 500
#define NW_TOUCH_OFFER_TOP 0.3f
#define NW_TOUCH_OFFER_BOTTOM 0.16f

typedef struct NwTouchScreen {
    float width, height;
    float x, y, w, h;
    float density;
} NwTouchScreen;

typedef enum NwTouchHold { NW_HOLD_NOTHING, NW_HOLD_PART, NW_HOLD_DRAG } NwTouchHold;

typedef struct NwTouchFinger {
    bool on;
    uint64_t id, at;
    NwTouchHold hold;
    NwTouchPart part;
    float x, y, dx, dy;
    NwTouchBox box;
    bool latches;
} NwTouchFinger;

static const char *const nw_touch_sides[NW_TOUCH_SIDES] = { "left", "center", "right" };

static const struct {
    NwTouchPlace place;
    float w, h;
    uint16_t bits;
} nw_touch_parts[NW_TOUCH_PARTS] = {
    [NW_TOUCH_STICK] = { { NW_TOUCH_LEFT, true, 108, 104, 100 }, 52.0f, 52.0f, 0 },
    [NW_TOUCH_ACTIONS] = { { NW_TOUCH_RIGHT, true, 108, 106, 100 }, 93.0f, 93.0f, 0 },
    [NW_TOUCH_L1] = { { NW_TOUCH_LEFT, false, 66, 32, 100 }, 52.0f, 22.0f, NW_PAD_L1 },
    [NW_TOUCH_L2] = { { NW_TOUCH_LEFT, false, 158, 28, 100 }, 30.0f, 18.0f, NW_PAD_L2 },
    [NW_TOUCH_R1] = { { NW_TOUCH_RIGHT, false, 178, 28, 100 }, 30.0f, 18.0f, NW_PAD_R1 },
    [NW_TOUCH_R2] = { { NW_TOUCH_RIGHT, false, 76, 32, 100 }, 62.0f, 22.0f, NW_PAD_R2 },
    [NW_TOUCH_SELECT] = { { NW_TOUCH_CENTER, false, -38, 22, 100 }, 34.0f, 13.0f, NW_PAD_SELECT },
    [NW_TOUCH_START] = { { NW_TOUCH_CENTER, false, 38, 22, 100 }, 34.0f, 13.0f, NW_PAD_START },
};

static struct {
    bool on, shown, covered, paused, walking, arranging, placed;
    float offer;
    int scene;
    NwTouchScreen screen;
    NwTouchOptions o;
    NwTouchFinger finger[NW_TOUCH_FINGERS];
    uint16_t held, due, sent, latched;
    uint64_t pressed[16];
    unsigned reads;
    float stick_x, stick_y, lean_x, lean_y;
    NwTouchPart picked;
    SDL_AtomicInt margin[4];
} nw_touch = { .shown = true, .picked = NW_TOUCH_NONE };

void nw_touch_defaults(NwTouchOptions *o)
{
    SDL_zerop(o);
    o->size = 100;
    o->opacity = 50;
}

bool nw_touch_place_parse(const char *text, NwTouchPlace *out)
{
    char side[8], edge[8];
    NwTouchPlace p;
    if (SDL_strcmp(text, "auto") == 0) {
        SDL_zerop(out);
        return true;
    }
    if (SDL_sscanf(text, "%7s %d %7s %d %d", side, &p.x, edge, &p.y, &p.size) != 5) {
        return false;
    }
    p.side = 0;
    while (p.side < NW_TOUCH_SIDES && SDL_strcmp(side, nw_touch_sides[p.side]) != 0) {
        p.side++;
    }
    p.bottom = SDL_strcmp(edge, "bottom") == 0;
    if (p.side == NW_TOUCH_SIDES || (!p.bottom && SDL_strcmp(edge, "top") != 0) || SDL_abs(p.x) > 9999 ||
        SDL_abs(p.y) > 9999) {
        return false;
    }
    p.size = SDL_clamp(p.size, NW_TOUCH_SIZE_MIN, NW_TOUCH_SIZE_MAX);
    *out = p;
    return true;
}

const char *nw_touch_place_format(const NwTouchPlace *p, char *buf, int size)
{
    if (!p->size) {
        return "auto";
    }
    SDL_snprintf(buf, size, "%s %d %s %d %d", nw_touch_sides[p->side], p->x, p->bottom ? "bottom" : "top", p->y,
                 p->size);
    return buf;
}

static const NwTouchPlace *nw_touch_place(NwTouchPart part)
{
    return nw_touch.o.place[part].size ? &nw_touch.o.place[part] : &nw_touch_parts[part].place;
}

static float nw_touch_unit(void)
{
    const NwTouchScreen *s = &nw_touch.screen;
    const float fit = SDL_min(s->h / NW_TOUCH_HIGH, s->w / NW_TOUCH_WIDE);
    const float normal = SDL_min(s->density, fit * NW_TOUCH_FIT);
    const float most = SDL_min(normal * (float)NW_TOUCH_LARGEST / 100.0f, fit);
    const float size = (float)nw_touch.o.size;
    return size <= 100.0f ? normal * size / 100.0f
                          : normal + (most - normal) * (size - 100.0f) / (float)(NW_TOUCH_LARGEST - 100);
}

static NwTouchBox nw_touch_box(NwTouchPart part)
{
    const NwTouchScreen *s = &nw_touch.screen;
    const NwTouchPlace *p = nw_touch_place(part);
    const float unit = nw_touch_unit(), size = unit * (float)p->size / 100.0f;
    NwTouchBox b = { 0.0f, 0.0f, nw_touch_parts[part].w * size, nw_touch_parts[part].h * size };
    b.x = p->side == NW_TOUCH_LEFT     ? s->x + (float)p->x * unit
          : p->side == NW_TOUCH_CENTER ? s->x + s->w * 0.5f + (float)p->x * unit
                                       : s->x + s->w - (float)p->x * unit;
    b.y = p->bottom ? s->y + s->h - (float)p->y * unit : s->y + (float)p->y * unit;
    b.x = SDL_clamp(b.x, s->x + SDL_min(b.w, s->w * 0.5f), s->x + s->w - SDL_min(b.w, s->w * 0.5f));
    b.y = SDL_clamp(b.y, s->y + SDL_min(b.h, s->h * 0.5f), s->y + s->h - SDL_min(b.h, s->h * 0.5f));
    return b;
}

static NwTouchBox nw_touch_arrange_box(void)
{
    const float unit = nw_touch_unit();
    const NwTouchBox start = nw_touch_box(NW_TOUCH_START);
    const float r = 13.0f * unit, right = nw_touch.screen.x + nw_touch.screen.w;
    float x = start.x + start.w + r + 10.0f * unit;
    if (x + r > right) {
        x = start.x - start.w - r - 10.0f * unit;
    }
    return (NwTouchBox){ x, start.y, r, r };
}

static NwTouchBox nw_touch_tool_box(int tool)
{
    const NwTouchScreen *s = &nw_touch.screen;
    const float unit = nw_touch_unit(), r = NW_TOUCH_TOOL * unit;
    const float x = ((float)tool - (float)(NW_TOUCH_TOOLS - 1) * 0.5f) * r * 2.4f;
    return (NwTouchBox){ s->x + s->w * 0.5f + x, s->y + s->h * 0.5f, r, r };
}

static float nw_touch_near(const NwTouchBox *b, float x, float y, float extra)
{
    return SDL_max(SDL_fabsf(x - b->x) / (b->w + extra), SDL_fabsf(y - b->y) / (b->h + extra));
}

static float nw_touch_round(const NwTouchBox *b, float x, float y, float reach)
{
    const float dx = x - b->x, dy = y - b->y;
    return SDL_sqrtf(dx * dx + dy * dy) / (b->w * reach);
}

static NwTouchPart nw_touch_hit(float x, float y, bool whole)
{
    NwTouchPart best = NW_TOUCH_NONE;
    float nearest = 1.0f;
    const float extra = NW_TOUCH_EXTRA * nw_touch_unit();
    for (int i = 0; i < NW_TOUCH_PARTS; i++) {
        const NwTouchBox b = nw_touch_box(i);
        float d;
        if (i == NW_TOUCH_STICK) {
            d = whole || nw_touch.o.dpad ? nw_touch_round(&b, x, y, NW_TOUCH_DPAD_REACH) : 1.0f;
        } else if (i == NW_TOUCH_ACTIONS) {
            d = nw_touch_round(&b, x, y, NW_TOUCH_REACH);
        } else {
            d = nw_touch_near(&b, x, y, extra);
        }
        if (d < nearest) {
            nearest = d;
            best = i;
        }
    }
    if (best == NW_TOUCH_NONE && !whole && !nw_touch.o.dpad) {
        const float middle = nw_touch.screen.x + nw_touch.screen.w * 0.5f;
        const bool left = nw_touch_box(NW_TOUCH_STICK).x < middle;
        const float gap = nw_touch.screen.w * 0.05f;
        if (left ? x < middle - gap : x > middle + gap) {
            best = NW_TOUCH_STICK;
        }
    }
    return best;
}

static uint16_t nw_touch_actions(float dx, float dy, float reach)
{
    static const uint16_t round[4] = { NW_PAD_CIRCLE, NW_PAD_CROSS, NW_PAD_SQUARE, NW_PAD_TRIANGLE };
    if (SDL_sqrtf(dx * dx + dy * dy) < reach * NW_TOUCH_CENTRE) {
        return 0;
    }
    float angle = SDL_atan2f(dy, dx) * 180.0f / SDL_PI_F;
    angle += angle < 0.0f ? 360.0f : 0.0f;
    const int at = (int)((angle + 45.0f) / 90.0f) % 4;
    float off = angle - (float)at * 90.0f;
    off -= off > 180.0f ? 360.0f : 0.0f;
    uint16_t bits = round[at];
    if (SDL_fabsf(off) > NW_TOUCH_ONE) {
        bits |= round[(at + (off > 0.0f ? 1 : 3)) % 4];
    }
    return bits;
}

static uint16_t nw_touch_directions(float dx, float dy, float dead)
{
    if (SDL_sqrtf(dx * dx + dy * dy) < dead) {
        return 0;
    }
    const float ax = SDL_fabsf(dx), ay = SDL_fabsf(dy), slope = 0.41421356f;
    uint16_t bits = 0;
    if (ax > ay * slope) {
        bits |= dx > 0.0f ? NW_PAD_RIGHT : NW_PAD_LEFT;
    }
    if (ay > ax * slope) {
        bits |= dy > 0.0f ? NW_PAD_DOWN : NW_PAD_UP;
    }
    return bits;
}

static bool nw_touch_latches(NwTouchPart part)
{
    return nw_touch.o.latch && nw_touch.walking && (part == NW_TOUCH_L1 || part == NW_TOUCH_L2 || part == NW_TOUCH_R2);
}

static NwTouchFinger *nw_touch_find(uint64_t id)
{
    for (int i = 0; i < NW_TOUCH_FINGERS; i++) {
        if (nw_touch.finger[i].on && nw_touch.finger[i].id == id) {
            return &nw_touch.finger[i];
        }
    }
    return NULL;
}

static bool nw_touch_holds(NwTouchHold hold, NwTouchPart part)
{
    for (int i = 0; i < NW_TOUCH_FINGERS; i++) {
        const NwTouchFinger *f = &nw_touch.finger[i];
        if (f->on && f->hold == hold && (f->part == part || part == NW_TOUCH_NONE)) {
            return true;
        }
    }
    return false;
}

static void nw_touch_lean(const NwTouchFinger *f)
{
    const float unit = nw_touch_unit() * (float)nw_touch_place(NW_TOUCH_STICK)->size / 100.0f;
    const float full = NW_TOUCH_STICK_FULL * unit, dead = NW_TOUCH_STICK_DEAD * unit;
    float dx = f->x - nw_touch.stick_x, dy = f->y - nw_touch.stick_y, r = SDL_sqrtf(dx * dx + dy * dy);
    if (r > full) {
        nw_touch.stick_x += dx * (r - full) / r;
        nw_touch.stick_y += dy * (r - full) / r;
        dx *= full / r;
        dy *= full / r;
        r = full;
    }
    const float k = r > dead ? (r - dead) / (full - dead) / r : 0.0f;
    nw_touch.lean_x = dx * k;
    nw_touch.lean_y = dy * k;
}

static void nw_touch_press_bits(uint16_t bits)
{
    for (int i = 0; i < 16; i++) {
        if (bits >> i & 1) {
            nw_touch.pressed[i] = SDL_GetTicks();
        }
    }
    nw_touch.due |= bits;
}

static void nw_touch_expire(void)
{
    for (int i = 0; i < 16; i++) {
        if (nw_touch.due >> i & 1 && SDL_GetTicks() - nw_touch.pressed[i] >= NW_TOUCH_TAP_MS) {
            nw_touch.due &= (uint16_t)~(1u << i);
        }
    }
}

static void nw_touch_refresh(void)
{
    uint16_t held = nw_touch.latched;
    nw_touch.lean_x = nw_touch.lean_y = 0.0f;
    for (int i = 0; i < NW_TOUCH_FINGERS; i++) {
        const NwTouchFinger *f = &nw_touch.finger[i];
        if (!f->on || f->hold != NW_HOLD_PART) {
            continue;
        }
        const NwTouchBox *b = &f->box;
        if (f->part == NW_TOUCH_ACTIONS) {
            held |= nw_touch_actions(f->x - b->x, f->y - b->y, b->w);
        } else if (f->part == NW_TOUCH_STICK && nw_touch.o.dpad) {
            held |= nw_touch_directions(f->x - b->x, f->y - b->y, b->w * NW_TOUCH_CENTRE);
        } else if (f->part == NW_TOUCH_STICK) {
            nw_touch_lean(f);
        } else if (!f->latches) {
            held |= nw_touch_parts[f->part].bits;
        }
    }
    nw_touch_press_bits(held & ~nw_touch.held);
    nw_touch.held = held;
}

static void nw_touch_store(NwTouchPart part, float x, float y)
{
    const NwTouchScreen *s = &nw_touch.screen;
    NwTouchPlace *p = &nw_touch.o.place[part];
    const float unit = nw_touch_unit(), from = x - s->x, down = y - s->y;
    p->size = nw_touch_place(part)->size;
    p->side = from < s->w / 3.0f ? NW_TOUCH_LEFT : from > s->w * 2.0f / 3.0f ? NW_TOUCH_RIGHT : NW_TOUCH_CENTER;
    p->bottom = down > s->h * 0.5f;
    p->x = (int)SDL_lroundf((p->side == NW_TOUCH_LEFT     ? from
                             : p->side == NW_TOUCH_CENTER ? from - s->w * 0.5f
                                                          : s->w - from) /
                            unit);
    p->y = (int)SDL_lroundf((p->bottom ? s->h - down : down) / unit);
    const NwTouchBox b = nw_touch_box(part);
    if (SDL_fabsf(b.x - x) > unit || SDL_fabsf(b.y - y) > unit) {
        const float bx = b.x - s->x, by = b.y - s->y;
        p->x = (int)SDL_lroundf((p->side == NW_TOUCH_LEFT     ? bx
                                 : p->side == NW_TOUCH_CENTER ? bx - s->w * 0.5f
                                                              : s->w - bx) /
                                unit);
        p->y = (int)SDL_lroundf((p->bottom ? s->h - by : by) / unit);
    }
    nw_touch.placed = true;
}

static void nw_touch_uncover(NwTouchPart part)
{
    const NwTouchScreen *s = &nw_touch.screen;
    const NwTouchBox b = nw_touch_box(part), first = nw_touch_tool_box(0), last = nw_touch_tool_box(NW_TOUCH_TOOLS - 1);
    const float away = b.h + first.h + 4.0f * nw_touch_unit();
    const float y = b.y < first.y ? first.y - away : first.y + away;
    if (b.x + b.w > first.x - first.w && b.x - b.w < last.x + last.w && SDL_fabsf(b.y - first.y) < away &&
        y - b.h >= s->y && y + b.h <= s->y + s->h) {
        nw_touch_store(part, b.x, y);
    }
}

static void nw_touch_use(NwTouchTool tool)
{
    if (tool == NW_TOUCH_DONE) {
        nw_touch_leave();
    } else if (tool == NW_TOUCH_RESET) {
        SDL_zeroa(nw_touch.o.place);
        nw_touch.placed = true;
    } else if (nw_touch.picked != NW_TOUCH_NONE) {
        NwTouchPlace *p = &nw_touch.o.place[nw_touch.picked];
        const int by = tool == NW_TOUCH_BIGGER ? NW_TOUCH_SIZE_STEP : -NW_TOUCH_SIZE_STEP;
        *p = *nw_touch_place(nw_touch.picked);
        p->size = SDL_clamp(p->size + by, NW_TOUCH_SIZE_MIN, NW_TOUCH_SIZE_MAX);
        nw_touch.placed = true;
    }
}

static void nw_touch_arrange(NwTouchFinger *f)
{
    for (int i = 0; i < NW_TOUCH_TOOLS; i++) {
        const NwTouchBox b = nw_touch_tool_box(i);
        if (nw_touch_near(&b, f->x, f->y, 0.0f) < 1.0f) {
            nw_touch_use(i);
            return;
        }
    }
    nw_touch.picked = nw_touch_hit(f->x, f->y, true);
    if (nw_touch.picked != NW_TOUCH_NONE && !nw_touch_holds(NW_HOLD_DRAG, NW_TOUCH_NONE)) {
        const NwTouchBox b = nw_touch_box(nw_touch.picked);
        f->hold = NW_HOLD_DRAG;
        f->part = nw_touch.picked;
        f->dx = b.x - f->x;
        f->dy = b.y - f->y;
    }
}

static bool nw_touch_on_offer(float x, float y)
{
    const NwTouchScreen *s = &nw_touch.screen;
    const float up = (0.5f - y / s->height) / SDL_max(nw_touch.offer, 0.01f);
    return nw_touch.offer > 0.0f && x > s->width * 0.5f && up > NW_TOUCH_OFFER_BOTTOM && up < NW_TOUCH_OFFER_TOP;
}

static bool nw_touch_press(NwTouchFinger *f)
{
    const NwTouchBox symbol = nw_touch_arrange_box();
    if (nw_touch.paused && nw_touch_near(&symbol, f->x, f->y, 8.0f * nw_touch_unit()) < 1.0f) {
        nw_touch_drop();
        nw_touch.arranging = true;
        return true;
    }
    const NwTouchPart part = nw_touch_hit(f->x, f->y, false);
    const NwTouchBox box = part == NW_TOUCH_NONE ? (NwTouchBox){ 0 } : nw_touch_box(part);
    const bool beside = part <= NW_TOUCH_ACTIONS || nw_touch_near(&box, f->x, f->y, 0.0f) >= 1.0f;
    if (beside && nw_touch_on_offer(f->x, f->y)) {
        nw_touch_press_bits(NW_PAD_L2);
        return true;
    }
    if (part == NW_TOUCH_NONE || (part == NW_TOUCH_STICK && nw_touch_holds(NW_HOLD_PART, part))) {
        return false;
    }
    f->hold = NW_HOLD_PART;
    f->part = part;
    f->box = box;
    f->latches = nw_touch_latches(part);
    if (part == NW_TOUCH_STICK) {
        nw_touch.stick_x = f->x;
        nw_touch.stick_y = f->y;
    } else if (f->latches) {
        nw_touch.latched ^= nw_touch_parts[part].bits;
    }
    nw_touch_refresh();
    return true;
}

bool nw_touch_down(uint64_t finger, float across, float along)
{
    const NwTouchScreen *s = &nw_touch.screen;
    const float x = across * s->width, y = along * s->height;
    NwTouchFinger *f = nw_touch_find(finger);
    for (int i = 0; !f && i < NW_TOUCH_FINGERS; i++) {
        f = nw_touch.finger[i].on ? NULL : &nw_touch.finger[i];
    }
    if (!nw_touch.on || !f) {
        return false;
    }
    *f = (NwTouchFinger){ .on = true, .id = finger, .at = SDL_GetTicks(), .part = NW_TOUCH_NONE, .x = x, .y = y };
    if (!nw_touch.shown) {
        nw_touch.shown = true;
        return false;
    }
    if (nw_touch.covered || x < s->x || y < s->y || x > s->x + s->w || y > s->y + s->h) {
        return false;
    }
    if (nw_touch.arranging) {
        nw_touch_arrange(f);
        return true;
    }
    return nw_touch_press(f);
}

bool nw_touch_knocked(void)
{
    const uint64_t now = SDL_GetTicks();
    int landed = 0;
    for (int i = 0; i < NW_TOUCH_FINGERS; i++) {
        landed += nw_touch.finger[i].on && now - nw_touch.finger[i].at <= NW_TOUCH_KNOCK_MS;
    }
    return landed == NW_TOUCH_KNOCK && !nw_touch.covered;
}

void nw_touch_move(uint64_t finger, float across, float along)
{
    NwTouchFinger *f = nw_touch_find(finger);
    if (!f) {
        return;
    }
    f->x = across * nw_touch.screen.width;
    f->y = along * nw_touch.screen.height;
    if (f->hold == NW_HOLD_DRAG) {
        nw_touch_store(f->part, f->x + f->dx, f->y + f->dy);
    } else if (f->hold == NW_HOLD_PART) {
        nw_touch_refresh();
    }
}

void nw_touch_up(uint64_t finger)
{
    NwTouchFinger *f = nw_touch_find(finger);
    if (f) {
        if (f->hold == NW_HOLD_DRAG) {
            nw_touch_uncover(f->part);
        }
        f->on = false;
        nw_touch_refresh();
    }
}

void nw_touch_drop(void)
{
    SDL_zeroa(nw_touch.finger);
    nw_touch.latched = 0;
    nw_touch_refresh();
    nw_touch.due = nw_touch.sent = 0;
}

void nw_touch_show(bool shown)
{
    if (nw_touch.shown && !shown) {
        nw_touch_drop();
        nw_touch_leave();
    }
    nw_touch.shown = shown;
}

void nw_touch_cover(bool covered)
{
    if (covered && !nw_touch.covered) {
        nw_touch_drop();
        nw_touch_leave();
    }
    nw_touch.covered = covered;
}

bool nw_touch_shown(void)
{
    return nw_touch.on && nw_touch.shown;
}

bool nw_touch_leave(void)
{
    const bool was = nw_touch.arranging;
    for (int i = 0; was && i < NW_TOUCH_FINGERS; i++) {
        if (nw_touch.finger[i].hold == NW_HOLD_DRAG) {
            nw_touch_uncover(nw_touch.finger[i].part);
        }
        nw_touch.finger[i].hold = NW_HOLD_NOTHING;
    }
    nw_touch.arranging = false;
    nw_touch.picked = NW_TOUCH_NONE;
    return was;
}

void nw_touch_enable(bool on)
{
    nw_touch.on = on;
}

bool nw_touch_enabled(void)
{
    return nw_touch.on;
}

void nw_touch_set_margins(int left, int top, int right, int bottom)
{
    const int margin[4] = { left, top, right, bottom };
    for (int i = 0; i < 4; i++) {
        SDL_SetAtomicInt(&nw_touch.margin[i], margin[i]);
    }
}

void nw_touch_set_screen(int width, int height, float density)
{
    float margin[4];
    for (int i = 0; i < 4; i++) {
        margin[i] = (float)SDL_GetAtomicInt(&nw_touch.margin[i]);
    }
    const NwTouchScreen s = { .width = (float)width,
                              .height = (float)height,
                              .x = margin[0],
                              .y = margin[1],
                              .w = SDL_max((float)width - margin[0] - margin[2], 1.0f),
                              .h = SDL_max((float)height - margin[1] - margin[3], 1.0f),
                              .density = density };
    if (SDL_memcmp(&nw_touch.screen, &s, sizeof(s)) != 0) {
        nw_touch.screen = s;
        nw_touch_refresh();
    }
}

void nw_touch_set_options(const NwTouchOptions *o)
{
    if (nw_touch.o.dpad != o->dpad || nw_touch.o.latch != o->latch) {
        nw_touch_drop();
    }
    nw_touch.o = *o;
}

bool nw_touch_placed(NwTouchPlace place[NW_TOUCH_PARTS])
{
    const bool placed = nw_touch.placed;
    if (placed) {
        SDL_memcpy(place, nw_touch.o.place, sizeof(nw_touch.o.place));
        nw_touch.placed = false;
    }
    return placed;
}

void nw_touch_scene(bool paused, bool walking, int scene)
{
    if (paused != nw_touch.paused || walking != nw_touch.walking || scene != nw_touch.scene) {
        nw_touch.latched = 0;
        nw_touch_refresh();
    }
    nw_touch.paused = paused;
    nw_touch.walking = walking;
    nw_touch.scene = scene;
    if (!paused) {
        nw_touch_leave();
    }
}

void nw_touch_offer(float high)
{
    nw_touch.offer = high;
}

static uint8_t nw_touch_axis(float lean)
{
    return (uint8_t)SDL_clamp(SDL_lroundf(128.0f + lean * 128.0f), 0, 255);
}

void nw_touch_read(NwPadInput *in, unsigned reads)
{
    if (reads != nw_touch.reads) {
        nw_touch.due &= ~nw_touch.sent;
        nw_touch.sent = 0;
    }
    nw_touch_expire();
    if (!nw_touch_shown() || nw_touch.covered || nw_touch.arranging) {
        return;
    }
    const uint16_t bits = nw_touch.held | nw_touch.due;
    in->buttons |= bits;
    in->l2 = bits & NW_PAD_L2 ? 0xFF : in->l2;
    in->r2 = bits & NW_PAD_R2 ? 0xFF : in->r2;
    if (nw_touch.lean_x != 0.0f || nw_touch.lean_y != 0.0f) {
        in->lx = nw_touch_axis(nw_touch.lean_x);
        in->ly = nw_touch_axis(nw_touch.lean_y);
    }
}

void nw_touch_sent(unsigned reads)
{
    nw_touch.sent = nw_touch.due;
    nw_touch.reads = reads;
}

void nw_touch_view(NwTouchView *out)
{
    const NwTouchBox rest = nw_touch_box(NW_TOUCH_STICK);
    const float size = nw_touch_unit() * (float)nw_touch_place(NW_TOUCH_STICK)->size / 100.0f;
    const bool stick = nw_touch_holds(NW_HOLD_PART, NW_TOUCH_STICK) && !nw_touch.o.dpad;
    SDL_zerop(out);
    out->shown = nw_touch_shown() && !nw_touch.covered;
    out->arranging = nw_touch.arranging;
    out->can_arrange = nw_touch.paused;
    out->dpad = nw_touch.o.dpad;
    out->unit = nw_touch_unit();
    out->opacity = nw_touch.o.opacity;
    for (int i = 0; i < NW_TOUCH_PARTS; i++) {
        out->part[i] = nw_touch_box(i);
    }
    out->held = nw_touch.held;
    out->stick = stick ? (NwTouchBox){ nw_touch.stick_x, nw_touch.stick_y, rest.w, rest.h } : rest;
    out->knob = (NwTouchBox){ out->stick.x + nw_touch.lean_x * NW_TOUCH_STICK_FULL * size,
                              out->stick.y + nw_touch.lean_y * NW_TOUCH_STICK_FULL * size, NW_TOUCH_KNOB * size,
                              NW_TOUCH_KNOB * size };
    out->arrange = nw_touch_arrange_box();
    for (int i = 0; i < NW_TOUCH_TOOLS; i++) {
        out->tool[i] = nw_touch_tool_box(i);
    }
    out->picked = nw_touch.picked;
}
