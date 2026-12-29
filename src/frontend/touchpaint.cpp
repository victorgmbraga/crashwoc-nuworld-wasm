#include "frontend/touchpaint.h"

#include "imgui.h"

#include "frontend/ui.h"
#include "platform/touch.h"
#include "shim/shim.h"

typedef struct NwTouchPen {
    ImDrawList *list;
    float unit, strength;
} NwTouchPen;

static ImU32 nw_touch_ink(const NwTouchPen *p, int shade, float alpha)
{
    return IM_COL32(shade, shade, shade, (int)(255.0f * SDL_clamp(alpha * p->strength, 0.0f, 1.0f)));
}

static void nw_touch_disc(const NwTouchPen *p, float x, float y, float r, bool held)
{
    p->list->AddCircleFilled(ImVec2(x, y), r, nw_touch_ink(p, held ? 255 : 0, held ? 0.7f : 0.4f));
    p->list->AddCircle(ImVec2(x, y), r, nw_touch_ink(p, 255, 1.0f), 0, 1.5f * p->unit);
}

static void nw_touch_pill(const NwTouchPen *p, const NwTouchBox *b, bool held)
{
    const ImVec2 lo(b->x - b->w, b->y - b->h), hi(b->x + b->w, b->y + b->h);
    p->list->AddRectFilled(lo, hi, nw_touch_ink(p, held ? 255 : 0, held ? 0.7f : 0.4f), b->h);
    p->list->AddRect(lo, hi, nw_touch_ink(p, 255, 1.0f), b->h, 1.5f * p->unit);
}

static void nw_touch_word(const NwTouchPen *p, const NwTouchBox *b, const char *text, float size, bool held)
{
    const float high = size * b->h * 2.0f;
    nw_ui_push_font(NW_UI_BOLD, 1.0f);
    const ImVec2 wide = ImGui::GetFont()->CalcTextSizeA(high, FLT_MAX, 0.0f, text);
    p->list->AddText(ImGui::GetFont(), high, ImVec2(b->x - wide.x * 0.5f, b->y - wide.y * 0.5f),
                     nw_touch_ink(p, held ? 0 : 255, 1.0f), text);
    nw_ui_pop_font();
}

static void nw_touch_sign(const NwTouchPen *p, uint16_t button, float x, float y, float r, bool held)
{
    const ImU32 ink = nw_touch_ink(p, held ? 0 : 255, 1.0f);
    const float thick = r * 0.22f, k = r * 0.8f;
    if (button == NW_PAD_CROSS) {
        p->list->AddLine(ImVec2(x - k, y - k), ImVec2(x + k, y + k), ink, thick);
        p->list->AddLine(ImVec2(x + k, y - k), ImVec2(x - k, y + k), ink, thick);
    } else if (button == NW_PAD_CIRCLE) {
        p->list->AddCircle(ImVec2(x, y), r, ink, 0, thick);
    } else if (button == NW_PAD_SQUARE) {
        p->list->AddRect(ImVec2(x - k, y - k), ImVec2(x + k, y + k), ink, 0.0f, thick);
    } else {
        p->list->AddTriangle(ImVec2(x, y - r), ImVec2(x + r, y + r * 0.75f), ImVec2(x - r, y + r * 0.75f), ink, thick);
    }
}

static void nw_touch_diamond(const NwTouchPen *p, const NwTouchView *v)
{
    static const struct {
        uint16_t button;
        float x, y;
    } faces[] = { { NW_PAD_TRIANGLE, 0.0f, -1.0f }, { NW_PAD_CIRCLE, 1.0f, 0.0f },
                  { NW_PAD_CROSS, 0.0f, 1.0f },     { NW_PAD_SQUARE, -1.0f, 0.0f } };
    const NwTouchBox *b = &v->part[NW_TOUCH_ACTIONS];
    const float r = b->w / 3.0f;
    for (size_t i = 0; i < SDL_arraysize(faces); i++) {
        const float x = b->x + faces[i].x * r * 2.0f, y = b->y + faces[i].y * r * 2.0f;
        const bool held = (v->held & faces[i].button) != 0;
        nw_touch_disc(p, x, y, r, held);
        nw_touch_sign(p, faces[i].button, x, y, r * 0.42f, held);
    }
}

static void nw_touch_cross(const NwTouchPen *p, const NwTouchView *v)
{
    static const struct {
        uint16_t button;
        float x, y;
    } arms[] = { { NW_PAD_UP, 0.0f, -1.0f }, { NW_PAD_RIGHT, 1.0f, 0.0f },
                 { NW_PAD_DOWN, 0.0f, 1.0f }, { NW_PAD_LEFT, -1.0f, 0.0f } };
    const NwTouchBox *b = &v->part[NW_TOUCH_STICK];
    nw_touch_disc(p, b->x, b->y, b->w, false);
    for (size_t i = 0; i < SDL_arraysize(arms); i++) {
        const float ax = arms[i].x, ay = arms[i].y, far = b->w * 0.82f, near = b->w * 0.45f, side = b->w * 0.24f;
        const ImU32 ink = nw_touch_ink(p, 255, v->held & arms[i].button ? 1.0f : 0.6f);
        p->list->AddTriangleFilled(ImVec2(b->x + ax * far, b->y + ay * far),
                                   ImVec2(b->x + ax * near - ay * side, b->y + ay * near + ax * side),
                                   ImVec2(b->x + ax * near + ay * side, b->y + ay * near - ax * side), ink);
    }
}

static void nw_touch_stick(const NwTouchPen *p, const NwTouchView *v)
{
    nw_touch_disc(p, v->stick.x, v->stick.y, v->stick.w, false);
    p->list->AddCircleFilled(ImVec2(v->knob.x, v->knob.y), v->knob.w, nw_touch_ink(p, 255, 0.7f));
}

static void nw_touch_grips(const NwTouchPen *p, const NwTouchBox *b)
{
    const float r = b->w * 0.42f;
    const ImU32 ink = nw_touch_ink(p, 255, 1.0f);
    p->list->AddLine(ImVec2(b->x - r, b->y), ImVec2(b->x + r, b->y), ink, 1.5f * p->unit);
    p->list->AddLine(ImVec2(b->x, b->y - r), ImVec2(b->x, b->y + r), ink, 1.5f * p->unit);
    for (int i = 0; i < 4; i++) {
        const float ax = i == 0 ? 1.0f : i == 1 ? -1.0f : 0.0f, ay = i == 2 ? 1.0f : i == 3 ? -1.0f : 0.0f;
        const float tip = b->w * 0.72f, side = b->w * 0.22f;
        p->list->AddTriangleFilled(ImVec2(b->x + ax * tip, b->y + ay * tip),
                                   ImVec2(b->x + ax * r - ay * side, b->y + ay * r + ax * side),
                                   ImVec2(b->x + ax * r + ay * side, b->y + ay * r - ax * side), ink);
    }
}

static void nw_touch_tools(const NwTouchPen *p, const NwTouchView *v)
{
    for (int i = 0; i < NW_TOUCH_TOOLS; i++) {
        const NwTouchBox *b = &v->tool[i];
        const float r = b->w * 0.45f, thick = b->w * 0.14f;
        const bool idle = v->picked == NW_TOUCH_NONE && (i == NW_TOUCH_SMALLER || i == NW_TOUCH_BIGGER);
        const ImU32 ink = nw_touch_ink(p, 255, idle ? 0.35f : 1.0f);
        p->list->AddCircleFilled(ImVec2(b->x, b->y), b->w, nw_touch_ink(p, 0, 0.8f));
        p->list->AddCircle(ImVec2(b->x, b->y), b->w, ink, 0, 1.5f * p->unit);
        if (i == NW_TOUCH_SMALLER || i == NW_TOUCH_BIGGER) {
            p->list->AddLine(ImVec2(b->x - r, b->y), ImVec2(b->x + r, b->y), ink, thick);
        }
        if (i == NW_TOUCH_BIGGER) {
            p->list->AddLine(ImVec2(b->x, b->y - r), ImVec2(b->x, b->y + r), ink, thick);
        } else if (i == NW_TOUCH_DONE) {
            const ImVec2 tick[] = { ImVec2(b->x - r, b->y), ImVec2(b->x - r * 0.25f, b->y + r * 0.7f),
                                    ImVec2(b->x + r, b->y - r * 0.7f) };
            p->list->AddPolyline(tick, 3, ink, thick);
        } else if (i == NW_TOUCH_RESET) {
            const float end = SDL_PI_F * 1.75f;
            const ImVec2 at(b->x + SDL_cosf(end) * r, b->y + SDL_sinf(end) * r);
            p->list->PathArcTo(ImVec2(b->x, b->y), r, SDL_PI_F * 0.25f, end);
            p->list->PathStroke(ink, thick);
            p->list->AddTriangleFilled(ImVec2(at.x + thick * 1.6f, at.y - thick * 1.8f),
                                       ImVec2(at.x + thick * 1.6f, at.y + thick * 1.4f),
                                       ImVec2(at.x - thick * 1.6f, at.y + thick * 1.4f), ink);
        }
    }
}

static void nw_touch_frame(const NwTouchPen *p, const NwTouchBox *b)
{
    const float room = 5.0f * p->unit;
    p->list->AddRect(ImVec2(b->x - b->w - room, b->y - b->h - room), ImVec2(b->x + b->w + room, b->y + b->h + room),
                     IM_COL32(255, 210, 63, 255), 6.0f * p->unit, 2.0f * p->unit);
}

void nw_touch_paint(void)
{
    static const struct {
        NwTouchPart part;
        uint16_t button;
        const char *word;
        float size;
    } pills[] = { { NW_TOUCH_L1, NW_PAD_L1, "L1", 0.5f },
                  { NW_TOUCH_L2, NW_PAD_L2, "L2", 0.5f },
                  { NW_TOUCH_R1, NW_PAD_R1, "R1", 0.5f },
                  { NW_TOUCH_R2, NW_PAD_R2, "R2", 0.5f },
                  { NW_TOUCH_SELECT, NW_PAD_SELECT, "SELECT", 0.6f },
                  { NW_TOUCH_START, NW_PAD_START, "START", 0.6f } };
    NwTouchView v;
    nw_touch_view(&v);
    if (!v.shown || !ImGui::GetCurrentContext()) {
        return;
    }
    nw_ui_begin();
    NwTouchPen p = { ImGui::GetBackgroundDrawList(), v.unit, v.arranging ? 1.0f : (float)v.opacity / 100.0f };
    if (v.arranging) {
        p.list->AddRectFilled(ImVec2(0.0f, 0.0f), ImGui::GetIO().DisplaySize, IM_COL32(0, 0, 0, 140));
    }
    if (v.dpad) {
        nw_touch_cross(&p, &v);
    } else {
        nw_touch_stick(&p, &v);
    }
    nw_touch_diamond(&p, &v);
    for (size_t i = 0; i < SDL_arraysize(pills); i++) {
        const bool held = (v.held & pills[i].button) != 0;
        nw_touch_pill(&p, &v.part[pills[i].part], held);
        nw_touch_word(&p, &v.part[pills[i].part], pills[i].word, pills[i].size, held);
    }
    if (v.arranging) {
        if (v.picked != NW_TOUCH_NONE) {
            nw_touch_frame(&p, &v.part[v.picked]);
        }
        nw_touch_tools(&p, &v);
    } else if (v.can_arrange) {
        nw_touch_disc(&p, v.arrange.x, v.arrange.y, v.arrange.w, false);
        nw_touch_grips(&p, &v.arrange);
    }
    nw_ui_end();
}
