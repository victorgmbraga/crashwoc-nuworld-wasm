#include "menus/question.h"

#define NW_ASK_WIDE 560.0f
#define NW_ASK_HIGH 220.0f
#define NW_ASK_PAD 32.0f
#define NW_ASK_FILL 0x0C101EFFu
#define NW_ASK_FRAME 0xFFFFFF24u
#define NW_ASK_BEHIND 0x02030899u
#define NW_ASK_LINES 2
#define NW_ASK_ANSWER_WIDE 150.0f
#define NW_ASK_ANSWER_HIGH 52.0f
#define NW_ASK_ANSWER_GAP 24.0f

enum { NW_ASK_BACK = 1, NW_ASK_PLATE, NW_ASK_TITLE_TEXT, NW_ASK_LINE, NW_ASK_ANSWER, NW_ASK_ANSWER_TEXT };

#define NW_ASK_ROW(id, title, line) { title, line },
static const struct {
    NwText title;
    NwWord line;
} nw_questions[NW_ASK_COUNT] = { NW_QUESTIONS(NW_ASK_ROW) };
#undef NW_ASK_ROW

static const NwText nw_ask_answers[2] = { NW_TEXT_GAME(no), NW_TEXT_GAME(yes) };

typedef struct NwAskState {
    int question;
    bool yes;
} NwAskState;

static void nw_question_open(void *st, const NwMenuIn *in, int arg)
{
    (void)in;
    ((NwAskState *)st)->question = arg;
}

static void nw_question_step(void *st, const NwMenuIn *in, uint32_t key, NwMenuOut *out)
{
    (void)in;
    NwAskState *s = st;
    if (key & (NW_KEY_UP | NW_KEY_DOWN | NW_KEY_LEFT | NW_KEY_RIGHT)) {
        s->yes = !s->yes;
        out->sound = NW_SOUND_MOVE;
    } else if (key & (NW_KEY_OK | NW_KEY_BACK)) {
        out->pop = true;
        out->result = key == NW_KEY_OK && s->yes;
        out->sound = key == NW_KEY_OK ? NW_SOUND_OK : NW_SOUND_BACK;
    }
}

static void nw_question_draw(const void *st, const NwMenuIn *in, NwPaint *p)
{
    const NwAskState *s = st;
    const float room = NW_ASK_WIDE - NW_ASK_PAD * 2.0f, middle = p->width * 0.5f;
    const float top = (NW_PAINT_HEIGHT - NW_ASK_HIGH) * 0.5f;
    nw_paint_rect(p, NW_LAYER_BACK, NW_SLOT(NW_SCREEN_QUESTION, NW_ASK_BACK, 0), 0.0f, 0.0f, p->width, NW_PAINT_HEIGHT,
                  NW_ASK_BEHIND);
    nw_paint_plate(p, NW_LAYER_PLATE, NW_SLOT(NW_SCREEN_QUESTION, NW_ASK_PLATE, 0), middle - NW_ASK_WIDE * 0.5f, top,
                   NW_ASK_WIDE, NW_ASK_HIGH, NW_ASK_FILL, NW_ASK_FRAME);
    nw_menu_text(p, in, NW_SLOT(NW_SCREEN_QUESTION, NW_ASK_TITLE_TEXT, s->question), NW_TONE_TITLE, NW_ALIGN_CENTRE,
                 38.0f, middle, top + NW_ASK_PAD, room, &nw_questions[s->question].title);
    nw_paint_lines(p, NW_SLOT(NW_SCREEN_QUESTION, NW_ASK_LINE, s->question), NW_TONE_WHITE, NW_ALIGN_CENTRE, 20.0f,
                   middle, top + NW_ASK_PAD + 46.0f, room, 22.0f, NW_ASK_LINES,
                   nw_word(nw_questions[s->question].line, in->language), false);
    float x = middle - NW_ASK_ANSWER_GAP * 0.5f - NW_ASK_ANSWER_WIDE;
    float y = top + NW_ASK_HIGH - NW_ASK_PAD + 4.0f - NW_ASK_ANSWER_HIGH;
    for (int i = 0; i < 2; i++, x += NW_ASK_ANSWER_WIDE + NW_ASK_ANSWER_GAP) {
        bool on = i == s->yes;
        nw_paint_plate(p, NW_LAYER_ON, NW_SLOT(NW_SCREEN_QUESTION, NW_ASK_ANSWER, i), x, y, NW_ASK_ANSWER_WIDE,
                       NW_ASK_ANSWER_HIGH, on ? NW_CHOSEN_FILL : NW_PLATE_FILL, on ? NW_CHOSEN_FRAME : NW_PLATE_FRAME);
        nw_menu_text(p, in, NW_SLOT(NW_SCREEN_QUESTION, NW_ASK_ANSWER_TEXT, i), on ? NW_TONE_SELECTED : NW_TONE_LABEL,
                     NW_ALIGN_CENTRE, 30.0f, x + NW_ASK_ANSWER_WIDE * 0.5f,
                     y + (NW_ASK_ANSWER_HIGH - nw_paint_cap(30.0f)) * 0.5f, NW_ASK_ANSWER_WIDE - 24.0f,
                     &nw_ask_answers[i]);
    }
    const NwBarItem bar[] = { { "x", nw_word(NW_WORD_SELECT, in->language) },
                              { "t", nw_word(NW_WORD_BACK, in->language) } };
    nw_paint_bar(p, bar, 2);
}

const NwScreen nw_screen_question = {
    sizeof(NwAskState), nw_question_open, NULL, nw_question_step, nw_question_draw, true,
};
