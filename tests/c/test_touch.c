#include <stdio.h>
#include <string.h>

#include <SDL3/SDL.h>

#include "platform/touch.h"
#include "shim/shim.h"

static int failures;

#define CHECK(cond) \
    do { \
        if (!(cond)) { \
            fprintf(stderr, "%s:%d: check failed: %s\n", __FILE__, __LINE__, #cond); \
            failures++; \
        } \
    } while (0)

typedef struct Screen {
    int width, height, left, top, right, bottom;
    float density;
} Screen;

static const Screen phone = { 2400, 1080, 96, 0, 96, 20, 2.625f };
static const Screen square = { 1600, 1200, 0, 0, 0, 0, 2.625f };
static const Screen screens[] = {
    { 2400, 1080, 96, 0, 96, 20, 2.625f }, { 1920, 1080, 0, 0, 0, 0, 2.5f },  { 1600, 1200, 0, 24, 0, 36, 1.5f },
    { 2560, 1600, 0, 0, 0, 0, 2.0f },      { 2520, 1080, 80, 0, 80, 0, 3.5f }, { 640, 480, 0, 0, 0, 0, 1.0f },
    { 1080, 1240, 0, 60, 0, 60, 2.6f },    { 2340, 1080, 120, 72, 90, 84, 3.0f },
};
static NwTouchOptions options;
static unsigned reads;

static NwTouchView view(void)
{
    NwTouchView v;
    nw_touch_view(&v);
    return v;
}

static NwPadInput pad(void)
{
    NwPadInput in = { 0, 0x80, 0x80, 0x80, 0x80, 0, 0 };
    nw_touch_read(&in, reads);
    nw_touch_sent(reads);
    return in;
}

static NwPadInput played(void)
{
    const NwPadInput in = pad();
    reads++;
    return in;
}

static bool press(uint64_t finger, float x, float y)
{
    return nw_touch_down(finger, x / (float)phone.width, y / (float)phone.height);
}

static void slide(uint64_t finger, float x, float y)
{
    nw_touch_move(finger, x / (float)phone.width, y / (float)phone.height);
}

static bool press_part(uint64_t finger, NwTouchPart part)
{
    const NwTouchBox b = view().part[part];
    return press(finger, b.x, b.y);
}

static void look_at(const Screen *s)
{
    nw_touch_set_margins(s->left, s->top, s->right, s->bottom);
    nw_touch_set_screen(s->width, s->height, s->density);
}

static void start(void)
{
    nw_touch_enable(true);
    nw_touch_defaults(&options);
    nw_touch_set_options(&options);
    look_at(&phone);
    nw_touch_show(false);
    nw_touch_show(true);
    nw_touch_cover(false);
    nw_touch_scene(false, true, 1);
    played();
    played();
}

static void test_shoulders(void)
{
    static const struct {
        NwTouchPart part;
        uint16_t button;
    } all[] = { { NW_TOUCH_L1, NW_PAD_L1 }, { NW_TOUCH_L2, NW_PAD_L2 },         { NW_TOUCH_R1, NW_PAD_R1 },
                { NW_TOUCH_R2, NW_PAD_R2 }, { NW_TOUCH_SELECT, NW_PAD_SELECT }, { NW_TOUCH_START, NW_PAD_START } };
    start();
    CHECK(pad().buttons == 0 && pad().lx == 0x80 && pad().ly == 0x80);
    for (size_t i = 0; i < SDL_arraysize(all); i++) {
        const NwTouchBox b = view().part[all[i].part];
        CHECK(press_part(1, all[i].part) && played().buttons == all[i].button);
        CHECK((pad().l2 == 0xFF) == (all[i].button == NW_PAD_L2) && (pad().r2 == 0xFF) == (all[i].button == NW_PAD_R2));
        slide(1, b.x, b.y + 900.0f);
        CHECK(played().buttons == all[i].button);
        nw_touch_up(1);
        CHECK(played().buttons == 0);
        CHECK(press(1, b.x, b.y + b.h + 5.0f * view().unit) && played().buttons == all[i].button);
        nw_touch_up(1);
        played();
    }
}

static void test_actions(void)
{
    static const struct {
        float x, y;
        uint16_t buttons;
    } at[] = { { 0, -1, NW_PAD_TRIANGLE },
               { 1, 0, NW_PAD_CIRCLE },
               { 0, 1, NW_PAD_CROSS },
               { -1, 0, NW_PAD_SQUARE },
               { 0.7f, 0.7f, NW_PAD_CROSS | NW_PAD_CIRCLE },
               { -0.7f, 0.7f, NW_PAD_CROSS | NW_PAD_SQUARE },
               { 0.7f, -0.7f, NW_PAD_TRIANGLE | NW_PAD_CIRCLE },
               { -0.7f, -0.7f, NW_PAD_TRIANGLE | NW_PAD_SQUARE },
               { 0.4f, 0.9f, NW_PAD_CROSS },
               { -0.4f, 0.9f, NW_PAD_CROSS },
               { 0.9f, -0.4f, NW_PAD_CIRCLE },
               { 0.9f, 0.4f, NW_PAD_CIRCLE },
               { 0.05f, 0.05f, 0 } };
    start();
    const NwTouchBox b = view().part[NW_TOUCH_ACTIONS];
    const float reach = b.w * 2.0f / 3.0f;
    for (size_t i = 0; i < SDL_arraysize(at); i++) {
        CHECK(press(1, b.x + at[i].x * reach, b.y + at[i].y * reach));
        CHECK(played().buttons == at[i].buttons);
        nw_touch_up(1);
        CHECK(played().buttons == 0);
    }
    CHECK(press(1, b.x, b.y + reach) && played().buttons == NW_PAD_CROSS);
    slide(1, b.x - 0.7f * reach, b.y + 0.7f * reach);
    CHECK(played().buttons == (NW_PAD_CROSS | NW_PAD_SQUARE));
    slide(1, b.x - reach, b.y);
    CHECK(played().buttons == NW_PAD_SQUARE);
    slide(1, b.x - 6.0f * reach, b.y);
    CHECK(played().buttons == NW_PAD_SQUARE);
    look_at(&square);
    CHECK(played().buttons == NW_PAD_SQUARE);
    look_at(&phone);
    CHECK(press(2, b.x, b.y + reach) && played().buttons == (NW_PAD_SQUARE | NW_PAD_CROSS));
    nw_touch_up(1);
    CHECK(played().buttons == NW_PAD_CROSS);
    nw_touch_up(2);
    CHECK(played().buttons == 0);
    CHECK(press(1, b.x - b.w * 1.3f, b.y) && played().buttons == NW_PAD_SQUARE);
    nw_touch_up(1);
    CHECK(!press(1, b.x, b.y - b.w * 1.4f) && played().buttons == 0);
    nw_touch_up(1);
}

static void test_read_once(void)
{
    start();
    CHECK(press_part(1, NW_TOUCH_START));
    nw_touch_up(1);
    CHECK(pad().buttons == NW_PAD_START && pad().buttons == NW_PAD_START);
    reads++;
    CHECK(pad().buttons == 0);

    pad();
    CHECK(press_part(1, NW_TOUCH_L1));
    nw_touch_up(1);
    reads++;
    CHECK(pad().buttons == NW_PAD_L1);
    reads++;
    CHECK(pad().buttons == 0);

    const NwTouchBox b = view().part[NW_TOUCH_ACTIONS];
    CHECK(press(1, b.x - b.w * 0.67f, b.y));
    slide(1, b.x, b.y + b.w * 0.67f);
    CHECK(played().buttons == (NW_PAD_SQUARE | NW_PAD_CROSS) && played().buttons == NW_PAD_CROSS);
    nw_touch_up(1);
    CHECK(played().buttons == 0);

    CHECK(press_part(1, NW_TOUCH_START) && press_part(2, NW_TOUCH_R1));
    nw_touch_up(1);
    CHECK(pad().buttons == (NW_PAD_START | NW_PAD_R1));
    SDL_Delay(520);
    CHECK(press_part(3, NW_TOUCH_L1));
    nw_touch_up(3);
    CHECK(pad().buttons == (NW_PAD_L1 | NW_PAD_R1));
    nw_touch_up(2);
    played();
    CHECK(played().buttons == 0);
}

static void test_stick(void)
{
    start();
    const float unit = view().unit;
    CHECK(press(1, 700.0f, 600.0f));
    NwPadInput in = played();
    CHECK(in.buttons == 0 && in.lx == 0x80 && in.ly == 0x80);
    CHECK(view().stick.x == 700.0f && view().stick.y == 600.0f);
    slide(1, 700.0f + 4.0f * unit, 600.0f);
    CHECK(played().lx == 0x80);
    slide(1, 700.0f + 25.0f * unit, 600.0f);
    in = played();
    CHECK(in.lx > 0xB8 && in.lx < 0xC8 && in.ly == 0x80);
    slide(1, 700.0f, 600.0f - 44.0f * unit);
    in = played();
    CHECK(in.lx == 0x80 && in.ly == 0x00 && view().stick.y == 600.0f);
    slide(1, 700.0f + 244.0f * unit, 600.0f);
    in = played();
    CHECK(in.lx == 0xFF && SDL_abs(in.ly - 0x80) < 8);
    CHECK(SDL_fabsf(view().stick.x - (700.0f + 200.0f * unit)) < 3.0f * unit);
    slide(1, 700.0f + 180.0f * unit, 600.0f);
    CHECK(played().lx < 0x60);
    CHECK(!press(2, 400.0f, 700.0f));
    CHECK(press_part(3, NW_TOUCH_R2) && played().buttons == NW_PAD_R2);
    CHECK(played().lx < 0x60);
    nw_touch_up(1);
    CHECK(played().lx == 0x80 && played().buttons == NW_PAD_R2);
    nw_touch_up(2);
    nw_touch_up(3);
    CHECK(!press(1, 1200.0f, 700.0f) && !press(2, 1150.0f, 700.0f));
    nw_touch_up(1);
    nw_touch_up(2);
    CHECK(press_part(1, NW_TOUCH_L1) && played().buttons == NW_PAD_L1);
    nw_touch_up(1);

    CHECK(press(1, 700.0f, 600.0f));
    slide(1, 700.0f + 44.0f * unit, 600.0f);
    CHECK(SDL_fabsf(view().knob.x - view().stick.x - 44.0f * unit) < 1.0f);
    look_at(&square);
    CHECK(played().lx == 0xFF);
    look_at(&phone);
    nw_touch_up(1);
    CHECK(played().lx == 0x80);

    CHECK(nw_touch_place_parse("right 108 bottom 104 200", &options.place[NW_TOUCH_STICK]) &&
          nw_touch_place_parse("left 108 bottom 106 100", &options.place[NW_TOUCH_ACTIONS]));
    nw_touch_set_options(&options);
    CHECK(!press(1, 700.0f, 400.0f) && press(2, 1700.0f, 600.0f));
    slide(2, 1700.0f - 44.0f * unit, 600.0f);
    CHECK(played().lx > 0x20);
    slide(2, 1700.0f - 88.0f * unit, 600.0f);
    CHECK(played().lx == 0x00);
    nw_touch_up(1);
    nw_touch_up(2);
}

static void test_dpad(void)
{
    static const struct {
        float x, y;
        uint16_t buttons;
    } at[] = { { 0, -1, NW_PAD_UP },
               { 1, 0, NW_PAD_RIGHT },
               { 0, 1, NW_PAD_DOWN },
               { -1, 0, NW_PAD_LEFT },
               { 0.7f, 0.7f, NW_PAD_RIGHT | NW_PAD_DOWN },
               { -0.7f, -0.7f, NW_PAD_LEFT | NW_PAD_UP },
               { 0.3f, 1.0f, NW_PAD_DOWN },
               { 0.05f, 0.05f, 0 } };
    start();
    options.dpad = true;
    nw_touch_set_options(&options);
    const NwTouchBox b = view().part[NW_TOUCH_STICK];
    CHECK(view().dpad && !press(1, b.x + b.w * 2.5f, b.y));
    nw_touch_up(1);
    CHECK(press(1, b.x, b.y));
    for (size_t i = 0; i < SDL_arraysize(at); i++) {
        slide(1, b.x + at[i].x * b.w, b.y + at[i].y * b.w);
        played();
        CHECK(played().buttons == at[i].buttons && pad().lx == 0x80 && pad().ly == 0x80);
    }
    slide(1, b.x + b.w * 0.5f, b.y);
    played();
    for (options.size = 60; options.size <= 150; options.size += 10) {
        nw_touch_set_options(&options);
        CHECK(played().buttons == NW_PAD_RIGHT);
        slide(1, b.x + b.w * 0.5f + 1.0f, b.y);
        CHECK(played().buttons == NW_PAD_RIGHT);
    }
    nw_touch_up(1);
    CHECK(played().buttons == 0);
}

static void test_latch(void)
{
    static const struct {
        NwTouchPart part;
        uint16_t button;
        bool latches;
    } all[] = { { NW_TOUCH_L1, NW_PAD_L1, true },
                { NW_TOUCH_L2, NW_PAD_L2, true },
                { NW_TOUCH_R2, NW_PAD_R2, true },
                { NW_TOUCH_R1, NW_PAD_R1, false } };
    start();
    options.latch = true;
    nw_touch_set_options(&options);
    for (size_t i = 0; i < SDL_arraysize(all); i++) {
        CHECK(press_part(1, all[i].part) && played().buttons == all[i].button);
        nw_touch_up(1);
        CHECK(played().buttons == (all[i].latches ? all[i].button : 0));
        CHECK((view().held != 0) == all[i].latches);
        CHECK(press_part(1, all[i].part) && played().buttons == (all[i].latches ? 0 : all[i].button));
        nw_touch_up(1);
        CHECK(played().buttons == 0);
    }
    nw_touch_scene(false, false, 1);
    CHECK(press_part(1, NW_TOUCH_L1) && played().buttons == NW_PAD_L1);
    nw_touch_up(1);
    CHECK(played().buttons == 0);
    nw_touch_scene(false, true, 1);
    press_part(1, NW_TOUCH_L1);
    nw_touch_up(1);
    CHECK(played().buttons == NW_PAD_L1);
    nw_touch_scene(false, false, 1);
    CHECK(played().buttons == 0);
    nw_touch_scene(false, true, 1);

    const NwTouchBox b = view().part[NW_TOUCH_R2];
    CHECK(press(1, b.x, b.y) && played().buttons == NW_PAD_R2);
    nw_touch_scene(false, false, 1);
    slide(1, b.x + 1.0f, b.y);
    CHECK(played().buttons == 0);
    nw_touch_up(1);
    CHECK(press(1, b.x, b.y) && played().buttons == NW_PAD_R2);
    nw_touch_scene(false, true, 1);
    slide(1, b.x + 1.0f, b.y);
    CHECK(played().buttons == NW_PAD_R2);
    nw_touch_up(1);
    CHECK(played().buttons == 0);
    for (int i = 0; i < 6; i++) {
        press_part(1, NW_TOUCH_R2);
        nw_touch_up(1);
        CHECK(played().buttons == NW_PAD_R2);
        if (i == 0) {
            nw_touch_scene(true, true, 1);
        } else if (i == 1) {
            nw_touch_scene(true, true, 2);
        } else if (i == 2) {
            nw_touch_scene(false, true, 2);
        } else if (i == 3) {
            nw_touch_drop();
        } else if (i == 4) {
            nw_touch_show(false);
            nw_touch_show(true);
        } else {
            options.latch = false;
            nw_touch_set_options(&options);
        }
        CHECK(played().buttons == 0);
    }
}

static void test_shown(void)
{
    start();
    CHECK(press_part(1, NW_TOUCH_R2) && press(2, 700.0f, 600.0f));
    nw_touch_show(false);
    CHECK(!nw_touch_shown() && !view().shown && played().buttons == 0);
    CHECK(!press_part(3, NW_TOUCH_START) && nw_touch_shown() && played().buttons == 0);
    slide(1, 1200.0f, 700.0f);
    slide(2, 900.0f, 600.0f);
    CHECK(played().buttons == 0 && pad().lx == 0x80);
    nw_touch_up(1);
    nw_touch_up(2);
    nw_touch_up(3);
    CHECK(press_part(3, NW_TOUCH_START) && played().buttons == NW_PAD_START);

    nw_touch_cover(true);
    CHECK(nw_touch_shown() && !view().shown && played().buttons == 0);
    CHECK(!press_part(4, NW_TOUCH_START) && played().buttons == 0);
    nw_touch_cover(false);
    CHECK(view().shown && played().buttons == 0);

    CHECK(!press(5, 40.0f, 600.0f) && !press(6, 700.0f, 1075.0f) && played().lx == 0x80);
    for (uint64_t i = 3; i <= 6; i++) {
        nw_touch_up(i);
    }
    CHECK(press_part(7, NW_TOUCH_R1));
    nw_touch_drop();
    CHECK(played().buttons == 0);
    slide(7, 1000.0f, 600.0f);
    CHECK(played().buttons == 0);

    nw_touch_enable(false);
    CHECK(!nw_touch_shown() && !view().shown && !press_part(1, NW_TOUCH_R1) && played().buttons == 0);
    nw_touch_enable(true);
    for (uint64_t i = 100; i < 140; i++) {
        press_part(i, NW_TOUCH_R1);
    }
    for (uint64_t i = 100; i < 140; i++) {
        nw_touch_up(i);
    }
    played();
    CHECK(played().buttons == 0);
}

static bool apart(const NwTouchBox *a, const NwTouchBox *b)
{
    return SDL_fabsf(a->x - b->x) >= a->w + b->w || SDL_fabsf(a->y - b->y) >= a->h + b->h;
}

static bool inside(const Screen *s, const NwTouchBox *b)
{
    return b->x - b->w >= (float)s->left - 0.5f && b->y - b->h >= (float)s->top - 0.5f &&
           b->x + b->w <= (float)(s->width - s->right) + 0.5f && b->y + b->h <= (float)(s->height - s->bottom) + 0.5f;
}

static void land(uint64_t first, int count)
{
    for (int i = 0; i < count; i++) {
        press(first + (uint64_t)i, 500.0f + 200.0f * (float)i, 300.0f);
    }
}

static void lift(uint64_t first, int count)
{
    for (int i = 0; i < count; i++) {
        nw_touch_up(first + (uint64_t)i);
    }
}

static void test_knock(void)
{
    start();
    land(1, 3);
    CHECK(!nw_touch_knocked());
    land(4, 1);
    CHECK(nw_touch_knocked());
    land(5, 1);
    CHECK(!nw_touch_knocked());
    lift(1, 5);
    CHECK(!nw_touch_knocked());
    land(1, 2);
    SDL_Delay(550);
    land(3, 2);
    CHECK(!nw_touch_knocked());
    lift(1, 4);
    nw_touch_cover(true);
    land(1, 4);
    CHECK(!nw_touch_knocked());
    lift(1, 4);
    nw_touch_cover(false);
    nw_touch_show(false);
    land(1, 4);
    CHECK(nw_touch_knocked());
    lift(1, 4);
}

static void test_offer(void)
{
    start();
    const float x = (float)phone.width * 0.8f, y = (float)phone.height * 0.27f;
    CHECK(!(press(1, x, y) && played().buttons));
    nw_touch_up(1);
    nw_touch_offer(1.0f);
    CHECK(press(1, x, y) && played().buttons == NW_PAD_L2);
    CHECK(played().buttons == 0);
    nw_touch_up(1);
    CHECK(!press(1, x, (float)phone.height * 0.4f));
    nw_touch_up(1);
    press(1, (float)phone.width * 0.45f, y);
    CHECK(played().buttons == 0);
    nw_touch_up(1);
    CHECK(press_part(1, NW_TOUCH_R2) && played().buttons == NW_PAD_R2);
    nw_touch_up(1);
    played();
    nw_touch_show(false);
    CHECK(!press(1, x, y));
    nw_touch_up(1);
    CHECK(played().buttons == 0);
    CHECK(press(1, x, y) && played().buttons == NW_PAD_L2);
    nw_touch_up(1);

    static const int sizes[] = { NW_TOUCH_SMALLEST, 100, NW_TOUCH_LARGEST };
    static const float highs[] = { 1.0f, 0.66f, 0.375f };
    for (size_t i = 0; i < SDL_arraysize(screens) * SDL_arraysize(sizes) * SDL_arraysize(highs); i++) {
        const float high = highs[i % 3];
        start();
        options.size = sizes[i / 3 % 3];
        nw_touch_set_options(&options);
        look_at(&screens[i / 9]);
        nw_touch_offer(high);
        for (int at = 0; at < 6; at++) {
            const float across = 0.55f + 0.2f * (float)(at % 3), along = 0.5f - (at < 3 ? 0.245f : 0.2f) * high;
            CHECK(nw_touch_down(1, across, along) && played().buttons == NW_PAD_L2);
            nw_touch_up(1);
            CHECK(played().buttons == 0);
        }
    }
    nw_touch_offer(0.0f);
}

static void test_layout(void)
{
    static const int sizes[] = { 60, 100, 150 };
    for (size_t i = 0; i < SDL_arraysize(screens); i++) {
        for (size_t j = 0; j < SDL_arraysize(sizes); j++) {
            start();
            options.size = sizes[j];
            nw_touch_set_options(&options);
            look_at(&screens[i]);
            const NwTouchView v = view();
            CHECK(v.unit > 0.0f);
            for (int a = 0; a < NW_TOUCH_PARTS; a++) {
                CHECK(inside(&screens[i], &v.part[a]) && apart(&v.part[a], &v.arrange));
                for (int b = 0; b < a; b++) {
                    CHECK(apart(&v.part[a], &v.part[b]));
                }
            }
            CHECK(inside(&screens[i], &v.arrange));
            for (int a = 0; a < NW_TOUCH_TOOLS; a++) {
                CHECK(inside(&screens[i], &v.tool[a]));
                CHECK(a == 0 || apart(&v.tool[a - 1], &v.tool[a]));
            }
        }
    }
}

static void test_sizes(void)
{
    for (size_t i = 0; i < SDL_arraysize(screens); i++) {
        float before = 0.0f;
        start();
        look_at(&screens[i]);
        for (options.size = NW_TOUCH_SMALLEST; options.size <= NW_TOUCH_LARGEST; options.size += 10) {
            options.opacity = options.size - 50;
            nw_touch_set_options(&options);
            CHECK(view().unit > before * 1.01f && view().opacity == options.opacity);
            before = view().unit;
        }
    }
}

static bool use(NwTouchTool tool)
{
    const NwTouchBox b = view().tool[tool];
    const bool used = press(9, b.x, b.y);
    nw_touch_up(9);
    return used;
}

static void arrange(void)
{
    const NwTouchBox b = view().arrange;
    CHECK(press(9, b.x, b.y) && view().arranging);
    nw_touch_up(9);
}

static void test_arrange(void)
{
    NwTouchPlace place[NW_TOUCH_PARTS];
    start();
    const NwTouchBox symbol = view().arrange;
    press(1, symbol.x, symbol.y);
    nw_touch_up(1);
    CHECK(!view().can_arrange && !view().arranging && !nw_touch_placed(place));
    played();
    nw_touch_scene(true, false, 1);
    CHECK(view().can_arrange);
    arrange();
    CHECK(played().buttons == 0);

    const NwTouchBox was = view().part[NW_TOUCH_L1];
    CHECK(press(1, was.x + 10.0f, was.y) && view().picked == NW_TOUCH_L1 && played().buttons == 0);
    slide(1, 1000.0f + 10.0f, 700.0f);
    NwTouchBox now = view().part[NW_TOUCH_L1];
    CHECK(SDL_fabsf(now.x - 1000.0f) < 2.0f && SDL_fabsf(now.y - 700.0f) < 2.0f);
    CHECK(press_part(2, NW_TOUCH_R1));
    slide(2, 1300.0f, 700.0f);
    CHECK(SDL_fabsf(view().part[NW_TOUCH_R1].x - 1300.0f) > 100.0f);
    nw_touch_up(2);
    slide(1, -500.0f, -500.0f);
    now = view().part[NW_TOUCH_L1];
    CHECK(inside(&phone, &now));
    slide(1, 400.0f, 500.0f);
    nw_touch_up(1);
    CHECK(nw_touch_placed(place) && !nw_touch_placed(place));
    CHECK(place[NW_TOUCH_L1].side == NW_TOUCH_LEFT && place[NW_TOUCH_L1].size == 100 && place[NW_TOUCH_L2].size == 0);

    const float w = view().part[NW_TOUCH_L1].w;
    CHECK(press_part(1, NW_TOUCH_L1));
    nw_touch_up(1);
    CHECK(use(NW_TOUCH_BIGGER) && view().part[NW_TOUCH_L1].w > w * 1.09f);
    CHECK(use(NW_TOUCH_SMALLER) && use(NW_TOUCH_SMALLER) && view().part[NW_TOUCH_L1].w < w * 0.91f);
    for (int i = 0; i < 40; i++) {
        use(NW_TOUCH_BIGGER);
    }
    CHECK(nw_touch_placed(place) && place[NW_TOUCH_L1].size == 200);
    for (int i = 0; i < 40; i++) {
        use(NW_TOUCH_SMALLER);
    }
    CHECK(nw_touch_placed(place) && place[NW_TOUCH_L1].size == 50);
    CHECK(press_part(1, NW_TOUCH_ACTIONS));
    nw_touch_up(1);
    CHECK(use(NW_TOUCH_BIGGER) && nw_touch_placed(place) && place[NW_TOUCH_ACTIONS].size == 110);
    CHECK(use(NW_TOUCH_RESET) && nw_touch_placed(place) && place[NW_TOUCH_L1].size == 0);
    now = view().part[NW_TOUCH_L1];
    CHECK(memcmp(&now, &was, sizeof(was)) == 0);
    CHECK(use(NW_TOUCH_DONE) && !view().arranging && played().buttons == 0);

    CHECK(press_part(1, NW_TOUCH_R2) && played().buttons == NW_PAD_R2);
    arrange();
    CHECK(use(NW_TOUCH_DONE) && played().buttons == 0);
    nw_touch_up(1);

    arrange();
    now = view().tool[NW_TOUCH_BIGGER];
    CHECK(press_part(1, NW_TOUCH_START));
    slide(1, now.x, now.y + 5.0f);
    nw_touch_up(1);
    NwTouchView v = view();
    for (int i = 0; i < NW_TOUCH_TOOLS; i++) {
        CHECK(apart(&v.part[NW_TOUCH_START], &v.tool[i]));
    }
    CHECK(SDL_fabsf(v.part[NW_TOUCH_START].x - now.x) < 2.0f && v.part[NW_TOUCH_START].y > now.y);
    CHECK(press_part(1, NW_TOUCH_START));
    slide(1, now.x, now.y - 5.0f);
    CHECK(use(NW_TOUCH_DONE));
    const NwTouchBox left = view().part[NW_TOUCH_START];
    v = view();
    CHECK(apart(&left, &v.tool[NW_TOUCH_BIGGER]) && left.y < now.y);
    slide(1, 300.0f, 300.0f);
    nw_touch_up(1);
    now = view().part[NW_TOUCH_START];
    CHECK(memcmp(&now, &left, sizeof(left)) == 0);

    arrange();
    CHECK(nw_touch_leave() && !nw_touch_leave() && !view().arranging);
    arrange();
    nw_touch_scene(false, true, 1);
    CHECK(!view().arranging);
    nw_touch_scene(true, false, 1);
    arrange();
    nw_touch_show(false);
    nw_touch_show(true);
    CHECK(!view().arranging);
}

static void test_anchor(void)
{
    static const float corner[][2] = { { 300.0f, 300.0f }, { 1200.0f, 300.0f }, { 2100.0f, 900.0f }, { 400.0f, 900.0f } };
    for (size_t i = 0; i < SDL_arraysize(corner); i++) {
        start();
        nw_touch_scene(true, false, 1);
        arrange();
        const NwTouchBox was = view().part[NW_TOUCH_L2];
        CHECK(press(1, was.x, was.y));
        slide(1, corner[i][0], corner[i][1]);
        nw_touch_up(1);
        CHECK(nw_touch_placed(options.place));
        const NwTouchBox b = view().part[NW_TOUCH_L2];
        const float unit = view().unit;
        nw_touch_set_options(&options);
        look_at(&square);
        const NwTouchBox c = view().part[NW_TOUCH_L2];
        CHECK(inside(&square, &c));
        const float k = view().unit / unit;
        if (i == 0) {
            CHECK(SDL_fabsf((b.x - (float)phone.left) * k - c.x) < 3.0f && SDL_fabsf(b.y * k - c.y) < 3.0f);
        } else if (i == 1) {
            CHECK(SDL_fabsf((b.x - 1200.0f) * k - (c.x - 800.0f)) < 3.0f);
        } else if (i == 2) {
            CHECK(SDL_fabsf(((float)(phone.width - phone.right) - b.x) * k - (1600.0f - c.x)) < 3.0f);
            CHECK(SDL_fabsf(((float)(phone.height - phone.bottom) - b.y) * k - (1200.0f - c.y)) < 3.0f);
        }
    }
}

static void test_text(void)
{
    static const char *const bad[] = { "", "left", "left 1 top 2", "middle 1 top 2 100", "left 1 above 2 100",
                                       "left 99999 top 2 100", "left x top 2 100" };
    char text[32];
    NwTouchPlace p = { 0 }, q;
    CHECK(strcmp(nw_touch_place_format(&p, text, sizeof(text)), "auto") == 0);
    CHECK(nw_touch_place_parse("center -9999 bottom -9999 200", &p));
    CHECK(p.side == NW_TOUCH_CENTER && p.bottom && p.x == -9999 && p.y == -9999 && p.size == 200);
    CHECK(strcmp(nw_touch_place_format(&p, text, sizeof(text)), "center -9999 bottom -9999 200") == 0);
    CHECK(nw_touch_place_parse("right 12 top 34 5", &q) && q.size == 50 && !q.bottom && q.side == NW_TOUCH_RIGHT);
    CHECK(nw_touch_place_parse("right 12 top 34 500", &q) && q.size == 200);
    p = q;
    for (size_t i = 0; i < SDL_arraysize(bad); i++) {
        CHECK(!nw_touch_place_parse(bad[i], &q) && memcmp(&p, &q, sizeof(p)) == 0);
    }
    CHECK(nw_touch_place_parse("auto", &q) && q.size == 0);
}

int main(void)
{
    test_shoulders();
    test_actions();
    test_read_once();
    test_stick();
    test_dpad();
    test_latch();
    test_shown();
    test_knock();
    test_offer();
    test_layout();
    test_sizes();
    test_arrange();
    test_anchor();
    test_text();
    if (failures) {
        fprintf(stderr, "test_touch: %d checks failed\n", failures);
        return 1;
    }
    puts("test_touch: ok");
    return 0;
}
