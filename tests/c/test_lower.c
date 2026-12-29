#include <stdio.h>

#include <SDL3/SDL.h>

#include "gfx/lowerview.h"
#include "gfx/softpaint.h"
#include "menulayout.h"
#include "menus/lower.h"
#include "port/text3d.h"

static int failures;
#define CHECK(cond) \
    do { \
        if (!(cond)) { \
            fprintf(stderr, "%s:%d: CHECK(%s) failed\n", __FILE__, __LINE__, #cond); \
            failures++; \
        } \
    } while (0)

static float measure(const char *text, bool raw)
{
    char game[128];
    float cells = 0.0f;
    if (!raw && !nw_text3d_encode(text, game, sizeof(game))) {
        return 0.0f;
    }
    for (const char *c = raw ? text : game; *c; c++) {
        cells += *c == ':' || *c == '.' ? 0.5f : 1.0f;
    }
    return cells;
}

static NwLower room(int language, bool full)
{
    static const char *const crystals[] = { "CRYSTALS", "CRISTAUX", "KRISTALLE", "CRISTALLI", "CRISTALES",
                                            "KRISTALLEN" };
    static const char *const relics[] = { "RELICS", "RELIQUES", "RELIKTE", "RELIQUIE", "RELIQUIAS", "RELIKWIEËN" };
    NwProgress g = { 0 };
    NwLower l = { .kind = NW_LOWER_ROOM, .language = language };
    SDL_strlcpy(g.name, full ? "WWWWWWWWWWWWWWW" : "", sizeof(g.name));
    g.percent = (NwCount){ full ? 106 : 0, 106 };
    g.crystals = (NwCount){ full ? 25 : 0, 25 };
    g.crate_gems = g.relics = (NwCount){ full ? 30 : 0, 30 };
    g.clear_gems = (NwCount){ full ? 11 : 0, 11 };
    g.grades = NW_GRADE_COUNT;
    for (int i = 0; i < NW_GRADE_COUNT; i++) {
        g.grade[i].won = full ? 30 : 0;
        g.grade[i].object = nw_grades[i].object;
    }
    for (int i = NW_LEVEL_GEM_RED; i < NW_LEVEL_GEM_COUNT; i++) {
        g.gem[i] = full;
    }
    nw_lower_progress(&l, &g);
    CHECK(nw_text3d_encode(crystals[language], l.crystals_word, sizeof(l.crystals_word)));
    CHECK(nw_text3d_encode(relics[language], l.relics_word, sizeof(l.relics_word)));
    return l;
}

static NwLower level(const char *name, bool counted, int won, int all, int lives)
{
    NwLower l = { .kind = NW_LOWER_LEVEL, .counted = counted, .crates = { won, all }, .lives = lives };
    SDL_strlcpy(l.title, name, sizeof(l.title));
    return l;
}

static int texts(const NwPaint *p, const char *text)
{
    int n = 0;
    for (int k = 0; k < p->n; k++) {
        n += p->item[k].kind == NW_PAINT_TEXT && SDL_strcmp(p->item[k].text, text) == 0;
    }
    return n;
}

static int models(const NwPaint *p, int model, bool have)
{
    int n = 0;
    for (int k = 0; k < p->n; k++) {
        n += p->item[k].kind == NW_PAINT_MODEL && p->item[k].model == model && p->item[k].dark == !have;
    }
    return n;
}

static void layouts(void)
{
    static const float widths[] = { 720.0f * 1240.0f / 1080.0f, 720.0f * 1080.0f / 1240.0f, 720.0f, 1280.0f };
    static NwPaint p;
    char what[64];
    for (size_t w = 0; w < SDL_arraysize(widths); w++) {
        const NwLower levels[] = {
            level("SMOKEY AND THE BANDICOOT", true, 0, 0, 0), level("W", true, 999, 999, 99),
            level("THAT SINKING FEELING", true, 41, 143, 7),  level("ELEMENT OF SURPRISE", false, 0, 0, 99),
        };
        for (int language = 0; language < NW_WORD_LANGUAGES; language++) {
            for (int full = 0; full < 2; full++) {
                const NwLower l = room(language, full != 0);
                nw_lower_draw(&l, widths[w], measure, &p);
                SDL_snprintf(what, sizeof(what), "room %d %d %.0f", language, full, widths[w]);
                failures += layout_wrong(&p, what);
                CHECK(p.n > 0 && p.item[0].w == widths[w] && p.item[0].h == NW_PAINT_HEIGHT);
            }
        }
        for (size_t i = 0; i < SDL_arraysize(levels); i++) {
            nw_lower_draw(&levels[i], widths[w], measure, &p);
            SDL_snprintf(what, sizeof(what), "level %d %.0f", (int)i, widths[w]);
            failures += layout_wrong(&p, what);
        }
    }
    const NwLower dark = { .kind = NW_LOWER_DARK };
    nw_lower_draw(&dark, 800.0f, measure, &p);
    CHECK(p.n == 0);
}

static void room_values(void)
{
    static NwPaint p;
    NwLower l = room(2, false);
    SDL_strlcpy(l.title, "CRASH", sizeof(l.title));
    l.percent.won = 47;
    l.crystals.won = 18;
    l.crate_gems.won = 9;
    l.clear_gems.won = 4;
    l.relics.won = 7;
    l.gem[NW_LEVEL_GEM_RED] = l.gem[NW_LEVEL_GEM_PURPLE] = true;
    l.grade_won[NW_GRADE_SAPPHIRE] = 5;
    l.grade_won[NW_GRADE_GOLD] = 2;
    nw_lower_draw(&l, 826.0f, measure, &p);
    CHECK(texts(&p, "CRASH") == 1 && texts(&p, "47%") == 1 && texts(&p, "KRISTALLE") == 1);
    CHECK(texts(&p, "18/25") == 1 && texts(&p, "9/30") == 1 && texts(&p, "4/11") == 1 && texts(&p, "7/30") == 1);
    CHECK(texts(&p, "5") == 1 && texts(&p, "2") == 1 && texts(&p, "0") == 1);
    CHECK(models(&p, NW_MODEL_GEM_RED, true) == 1 && models(&p, NW_MODEL_GEM_PURPLE, true) == 1);
    CHECK(models(&p, NW_MODEL_GEM_GREEN, false) == 1 && models(&p, NW_MODEL_GEM_BLUE, false) == 1);
    CHECK(models(&p, NW_MODEL_GEM_YELLOW, false) == 1 && models(&p, NW_MODEL_CRYSTAL, true) == 1);
    CHECK(models(&p, NW_MODEL_RELIC_SAPPHIRE, true) == 2 && models(&p, NW_MODEL_RELIC_GOLD, true) == 1);
    CHECK(models(&p, NW_MODEL_RELIC_PLATINUM, false) == 1);
    l.title[0] = '\0';
    nw_lower_draw(&l, 826.0f, measure, &p);
    CHECK(texts(&p, "") == 0 && texts(&p, "47%") == 1);
}

static bool centred(const NwPaint *p)
{
    float left = p->width, right = 0.0f;
    for (int k = 0; k < p->n; k++) {
        const NwPaintItem *i = &p->item[k];
        if (i->y > 200.0f && i->y < 440.0f) {
            left = SDL_min(left, i->x);
            right = SDL_max(right, i->x + i->w);
        }
    }
    return SDL_fabsf(left + right - p->width) < 2.0f;
}

static void level_values(void)
{
    static NwPaint p;
    for (int won = 7; won < 200; won *= 5) {
        const NwLower even = level("JUNGLE RUMBLE", true, won, 183, 7);
        nw_lower_draw(&even, 960.0f, measure, &p);
        CHECK(centred(&p));
    }
    NwLower l = level("JUNGLE RUMBLE", true, 41, 83, 7);
    nw_lower_draw(&l, 826.0f, measure, &p);
    CHECK(texts(&p, "JUNGLE RUMBLE") == 1 && texts(&p, "41") == 1 && texts(&p, "/83") == 1 && texts(&p, "7") == 1);
    CHECK(models(&p, NW_MODEL_CRATE, true) == 1 && models(&p, NW_MODEL_LIFE_CRASH, true) == 1);
    l.counted = false;
    l.coco = true;
    nw_lower_draw(&l, 826.0f, measure, &p);
    CHECK(texts(&p, "41") == 0 && texts(&p, "/83") == 0 && texts(&p, "7") == 1);
    CHECK(models(&p, NW_MODEL_CRATE, true) == 0 && models(&p, NW_MODEL_LIFE_COCO, true) == 1);
}

static uint32_t pixel(const NwSoftImage *i, int x, int y)
{
    const uint8_t *p = i->rgba + ((size_t)y * (size_t)i->w + (size_t)x) * 4;
    return (uint32_t)p[0] << 24 | (uint32_t)p[1] << 16 | (uint32_t)p[2] << 8 | p[3];
}

static bool near(uint32_t a, uint32_t b)
{
    for (int k = 0; k < 32; k += 8) {
        if (SDL_abs((int)(a >> k & 0xFF) - (int)(b >> k & 0xFF)) > 2) {
            return false;
        }
    }
    return true;
}

static void painting(void)
{
    const uint32_t black[4] = { 0xFF, 0xFF, 0xFF, 0xFF }, half[4] = { 0xFF000080, 0xFF000080, 0xFF000080, 0xFF000080 };
    const uint32_t fade[4] = { 0x000000FF, 0xFFFFFFFF, 0x000000FF, 0xFFFFFFFF };
    NwSoftImage to, dot;
    CHECK(!nw_soft_make(&to, 0, 8) && !to.rgba && !to.w);
    CHECK(nw_soft_make(&to, 16, 16) && nw_soft_make(&dot, 2, 2) && pixel(&to, 3, 3) == 0);
    nw_soft_rect(&to, 0.0f, 0.0f, 16.0f, 16.0f, black);
    CHECK(pixel(&to, 0, 0) == 0xFF && pixel(&to, 15, 15) == 0xFF);
    nw_soft_rect(&to, 4.0f, 4.0f, 4.5f, 2.0f, half);
    CHECK(near(pixel(&to, 4, 4), 0x800000FF) && near(pixel(&to, 7, 5), 0x800000FF));
    CHECK(near(pixel(&to, 8, 4), 0x400000FF) && pixel(&to, 9, 4) == 0xFF && pixel(&to, 4, 3) == 0xFF);
    nw_soft_rect(&to, -100.0f, -100.0f, 101.0f, 101.0f, half);
    CHECK(near(pixel(&to, 0, 0), 0x800000FF) && pixel(&to, 1, 1) == 0xFF);
    nw_soft_rect(&to, 12.0f, 20.0f, 100.0f, 100.0f, half);
    nw_soft_rect(&to, 0.0f, 12.0f, 16.0f, 1.0f, fade);
    CHECK(pixel(&to, 0, 12) >> 24 < 12 && pixel(&to, 15, 12) >> 24 > 242 && near(pixel(&to, 8, 12), 0x878787FF));
    SDL_memset(dot.rgba, 0xFF, 16);
    nw_soft_draw(&to, &dot, 10.0f, 8.0f, 2.0f, 2.0f);
    CHECK(pixel(&to, 10, 8) == 0xFFFFFFFF && pixel(&to, 11, 9) == 0xFFFFFFFF);
    CHECK(pixel(&to, 9, 8) == 0xFF && pixel(&to, 12, 9) == 0xFF && pixel(&to, 10, 10) == 0xFF);
    nw_soft_draw(&to, &dot, 15.5f, 15.5f, 4.0f, 4.0f);
    nw_soft_free(&dot);
    nw_soft_draw(&to, &dot, 0.0f, 0.0f, 4.0f, 4.0f);
    nw_soft_free(&to);
    CHECK(!to.rgba && !to.w);
}

static NwPortraitMesh square(float x, float y, float half, const float tint[3])
{
    static const uint32_t tri[2][4] = { { 0, 1, 2, 0 }, { 1, 3, 2, 0 } };
    NwPortraitMesh m = { .nv = 4, .ntri = 2, .nsurf = 1 };
    m.v = SDL_calloc(4, sizeof(*m.v));
    m.tri = SDL_malloc(sizeof(tri));
    m.surf = SDL_calloc(1, sizeof(*m.surf));
    SDL_memcpy(m.tri, tri, sizeof(tri));
    SDL_memcpy(m.surf[0].tint, tint, sizeof(m.surf[0].tint));
    for (int k = 0; k < 4; k++) {
        m.v[k].p[0] = x + (k & 1 ? half : -half);
        m.v[k].p[1] = y + (k & 2 ? half : -half);
    }
    return m;
}

static NwPortraitMesh roof(void)
{
    static const float grey[3] = { 0.5f, 0.5f, 0.5f };
    static const uint32_t tri[4][4] = { { 0, 1, 2, 0 }, { 1, 3, 2, 0 }, { 1, 4, 3, 0 }, { 4, 5, 3, 0 } };
    NwPortraitMesh m = square(0.0f, 0.0f, 1.0f, grey);
    m.v = SDL_realloc(m.v, 6 * sizeof(*m.v));
    m.tri = SDL_realloc(m.tri, sizeof(tri));
    SDL_memcpy(m.tri, tri, sizeof(tri));
    m.nv = 6;
    m.ntri = 4;
    for (int k = 0; k < 6; k++) {
        const int column = k < 4 ? k & 1 : 2, row = k < 4 ? k >> 1 : k - 4;
        const float x = (float)column - 1.0f, y = (float)row * 2.0f - 1.0f;
        m.v[k] = (NwPortraitVert){ .p = { x, y, column == 1 ? -0.6f : 0.0f } };
    }
    return m;
}

static int ridge(const NwPortraitMesh *m, bool flat, uint8_t middle[4])
{
    uint8_t *px = nw_portrait_render(m, &(NwPortraitLook){ .fit = 0.96f, .flat = flat }, 64, 2);
    CHECK(px != NULL);
    if (!px) {
        return -1;
    }
    const uint8_t *row = px + 32 * 64 * 4;
    SDL_memcpy(middle, row + 16 * 4, 4);
    const int apart = SDL_abs(row[29 * 4 + 2] - row[34 * 4 + 2]);
    SDL_free(px);
    return apart;
}

static void looks(void)
{
    uint8_t stone[4], gem[4];
    NwPortraitMesh m = roof();
    CHECK(ridge(&m, true, stone) > ridge(&m, false, stone) + 12);
    CHECK(SDL_abs(stone[3] - stone[2]) < 40);
    m.surf[0].gem = (NwGemInfo){ NW_GEM_COLOUR, NW_GEM_BODY, { 1.0f, 0.1f, 0.1f } };
    CHECK(ridge(&m, false, gem) >= 0 && gem[0] == 0xFF && gem[3] > gem[2] + 60 && gem[3] > gem[1] + 60);
    SDL_free(m.v);
    SDL_free(m.tri);
    SDL_free(m.surf);
}

typedef struct Shown {
    SDL_AtomicInt pictures;
    int count, w, h;
    uint32_t letter, side, model, unlit, corner;
} Shown;

static void show(void *user, const NwSoftImage *picture)
{
    Shown *s = user;
    const int middle = picture->h / 2;
    s->count++;
    s->w = picture->w;
    s->h = picture->h;
    s->letter = pixel(picture, 32, 40);
    s->side = pixel(picture, 32, 60);
    s->model = pixel(picture, 100, middle);
    s->unlit = pixel(picture, 140, middle);
    s->corner = pixel(picture, 0, 0);
    SDL_AddAtomicInt(&s->pictures, 1);
}

static void resized(void)
{
    static NwPaint p;
    Shown shown = { .count = 0 };
    nw_lowerview_start(show, &shown);
    nw_lowerview_size(180, 360);
    nw_paint_begin(&p, 360.0f, measure);
    nw_lowerview_draw(&p);
    for (int k = 0; k < 500 && !SDL_GetAtomicInt(&shown.pictures); k++) {
        SDL_Delay(10);
    }
    CHECK(SDL_GetAtomicInt(&shown.pictures) == 1);
    nw_lowerview_size(200, 150);
    nw_lowerview_draw(&p);
    nw_lowerview_stop();
    CHECK(shown.count == 2 && shown.w == 200 && shown.h == 150);
}

static void view(void)
{
    static const float red[3] = { 1.0f, 0.0f, 0.0f }, green[3] = { 0.0f, 1.0f, 0.0f };
    static NwPaint p;
    Shown shown = { .count = 0 };
    uint32_t first, next;
    float width = 0.0f;
    nw_lowerview_start(show, &shown);
    CHECK(!nw_lowerview_wanted(&first, &width) && !nw_lowerview_used());
    nw_lowerview_size(NW_LOWER_SIDE + 1, 100);
    CHECK(!nw_lowerview_wanted(&first, &width) && !nw_lowerview_used());
    nw_lowerview_size(180, 360);
    CHECK(nw_lowerview_wanted(&first, &width) && nw_lowerview_used() && width == 360.0f);

    NwPortraitMesh letter = square(0.0f, 0.25f, 0.25f, green), model = square(5.0f, 5.0f, 2.0f, red);
    NwPortraitSurface tone = { .tint = { 0.0f, 0.0f, 1.0f } };
    nw_lowerview_letter('A', &letter, 1);
    nw_lowerview_tone(NW_TONE_TITLE, &tone);
    CHECK(!letter.v && !letter.surf && !nw_lowerview_has_letters());
    nw_lowerview_lettered();
    CHECK(nw_lowerview_has_letters() && !nw_lowerview_has_model(NW_MODEL_CRATE));
    nw_lowerview_model(NW_MODEL_CRATE, &model, &(NwPortraitLook){ .fit = 1.0f }, 0x102040);
    CHECK(!model.v && nw_lowerview_has_model(NW_MODEL_CRATE));
    model = square(0.0f, 0.0f, 1.0f, green);
    nw_lowerview_model(NW_MODEL_CRATE, &model, &(NwPortraitLook){ .fit = 1.0f }, 0);
    CHECK(!model.v);

    nw_paint_begin(&p, width, measure);
    nw_paint_text(&p, 1, NW_TONE_TITLE, NW_ALIGN_LEFT, 90.0f, 40.0f, 60.0f, 300.0f, "A", true);
    nw_paint_model(&p, 2, NW_MODEL_CRATE, 180.0f, 340.0f, 40.0f, true);
    nw_paint_model(&p, 3, NW_MODEL_CRATE, 260.0f, 340.0f, 40.0f, false);
    nw_paint_model(&p, 4, NW_MODEL_WUMPA, 0.0f, 0.0f, 40.0f, true);
    nw_lowerview_draw(&p);
    nw_lowerview_draw(&p);
    nw_lowerview_size(180, 360);
    CHECK(nw_lowerview_wanted(&next, &width) && next != first);
    nw_lowerview_stop();
    CHECK(shown.count >= 1 && shown.count <= 2 && shown.w == 180 && shown.h == 360);
    CHECK((shown.letter >> 8 & 0xFF) > 0xC0 && shown.letter >> 24 < 0x60 && shown.side == 0xFF);
    CHECK(shown.model >> 24 > 0xC0 && (shown.model >> 8 & 0xFF) < 0x60 && shown.corner == 0xFF);
    const uint32_t r = shown.unlit >> 24, g = shown.unlit >> 16 & 0xFF, b = shown.unlit >> 8 & 0xFF;
    CHECK(r > 0 && r < g && g < b && b < 0x80);
    CHECK(!nw_lowerview_wanted(&first, &width));
}

int main(void)
{
    layouts();
    room_values();
    level_values();
    painting();
    looks();
    view();
    resized();
    if (failures) {
        fprintf(stderr, "%d failure(s)\n", failures);
        return 1;
    }
    printf("lower screen: ok\n");
    return 0;
}
