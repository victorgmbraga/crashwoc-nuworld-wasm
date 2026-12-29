#include "gameplay/lowerscreen.h"

#include <string.h>

#include <SDL3/SDL.h>

#include "nu_types.h"
#include "game/creature.h"
#include "game/font3d.h"
#include "game/gametypes.h"
#include "gameplay/menupaint.h"
#include "gameplay/menusave.h"
#include "gameplay/picmesh.h"
#include "gfx/lowerview.h"
#include "menus/words.h"
#include "nu3d/nugobj.h"
#include "nu3d/nugscn.h"
#include "nu3d/numtl.h"
#include "numath/numtx.h"
#include "port/font3d.h"
#include "port/level.h"
#include "port/presence.h"
#include "port/text3d.h"

/* Declared by no header. */
extern struct objtab_s ObjTab[201];
extern struct crateeditor_s crate_list[];
extern struct nugscn_s *crate_scene, *font3d_scene;
extern struct numtl_s *Font3DMtlTab[5][2];
extern struct game_s Game;
extern struct ldata_s *LDATA;
extern struct panelcount_s plr_crates, plr_lives;
extern char *LevelName[44][6], *tCRYSTALS[6], *tRELICS[6];
extern s32 DESTRUCTIBLECRATECOUNT, DESTRUCTIBLEBONUSCRATECOUNT, bonus_crates_destroyed, bonus_lives;
extern f32 FONT3DSIZE, PANEL3DMULX;
s32 NuSpecialFind(struct nugscn_s *scene, struct nuhspecial_s *obj, char *name);

#define NW_LOWER_CRATE 5
#define NW_LOWER_BONUS 2
#define NW_LOWER_FADE 64

static const struct {
    int16_t model;
    NwPortraitLook look;
} nw_lower_models[] = {
    { NW_MODEL_CRYSTAL, { .yaw = 20.0f, .pitch = 8.0f, .fit = 0.96f } },
    { NW_MODEL_CRATE_GEM, { .yaw = 57.0f, .pitch = 5.0f, .fit = 0.96f } },
    { NW_MODEL_GEM_CLEAR, { .yaw = 57.0f, .pitch = 6.0f, .fit = 0.96f } },
    { NW_MODEL_GEM_RED, { .yaw = 12.0f, .pitch = 6.0f, .fit = 0.96f } },
    { NW_MODEL_GEM_GREEN, { .yaw = 12.0f, .pitch = 8.0f, .fit = 0.96f } },
    { NW_MODEL_GEM_BLUE, { .yaw = 12.0f, .pitch = 5.0f, .fit = 0.96f } },
    { NW_MODEL_GEM_YELLOW, { .yaw = 57.0f, .pitch = 6.0f, .fit = 0.96f } },
    { NW_MODEL_GEM_PURPLE, { .yaw = 57.0f, .pitch = 8.0f, .fit = 0.96f } },
    { NW_MODEL_RELIC_PLATINUM, { .yaw = 18.0f, .pitch = 6.0f, .fit = 0.96f } },
    { NW_MODEL_RELIC_GOLD, { .yaw = 18.0f, .pitch = 6.0f, .fit = 0.96f } },
    { NW_MODEL_RELIC_SAPPHIRE, { .yaw = 18.0f, .pitch = 6.0f, .fit = 0.96f } },
    { NW_MODEL_LIFE_CRASH, { .yaw = -30.0f, .pitch = 8.0f, .fit = 0.96f } },
    { NW_MODEL_LIFE_COCO, { .yaw = -18.0f, .pitch = 8.0f, .fit = 0.96f } },
    { NW_MODEL_CRATE, { .yaw = 32.0f, .pitch = 20.0f, .fit = 0.96f, .flat = true } },
};

static struct {
    bool started, drawn;
    uint32_t view;
    NwLower last;
    NwPaint paint;
} nw_lower_game;

static struct numtx_s nw_lower_scale(float x, float y, float z)
{
    struct numtx_s m;
    memset(&m, 0, sizeof(m));
    m._00 = x;
    m._11 = y;
    m._22 = z;
    m._33 = 1.0f;
    return m;
}

static void nw_lower_tone(NwTone tone, const struct numtl_s *mtl)
{
    NwPicMesh m = { 0 };
    if (mtl && nw_pic_surface(&m, NULL, mtl, false) == 0) {
        nw_lowerview_tone(tone, &m.m.surf[0]);
    }
    nw_pic_free(&m);
}

static void nw_lower_dim(void)
{
    const uint32_t *rgb = nw_font3d_rgb(NW_FONT3D_DIM);
    NwPortraitSurface s = { .tint = { 1.0f, 1.0f, 1.0f }, .rgba = SDL_malloc(NW_LOWER_FADE * 4), .w = 1,
                            .h = NW_LOWER_FADE };
    for (int y = 0; s.rgba && y < NW_LOWER_FADE; y++) {
        for (int k = 0; k < 3; k++) {
            const int top = (int)(rgb[0] >> (16 - 8 * k) & 0xFF), bottom = (int)(rgb[1] >> (16 - 8 * k) & 0xFF);
            s.rgba[y * 4 + k] = (uint8_t)(top + (bottom - top) * y / (NW_LOWER_FADE - 1));
        }
        s.rgba[y * 4 + 3] = 0xFF;
    }
    nw_lowerview_tone(NW_TONE_DIM, &s);
}

static void nw_lower_letters(void)
{
    if (nw_lowerview_has_letters() || !font3d_scene || PANEL3DMULX <= 0.0f || !Font3DMtlTab[0][1]) {
        return;
    }
    const float cell = FONT3DSIZE / (0.1f * PANEL3DMULX);
    for (int c = 1; c < 256; c++) {
        NwFont3DPart part[2];
        NwPicMesh m = { 0 };
        uint32_t face = 0;
        const int n = nw_font3d_parts((char)c, part);
        for (int i = 0; i < n; i++) {
            const struct numtx_s t = nw_lower_scale(cell, cell, cell * part[i].deep);
            nw_pic_rigid(&m, NULL, part[i].gobj, &t, false);
        }
        for (uint32_t i = 0; i < m.m.nsurf && i < 32; i++) {
            face |= m.mtl[i]->special_id ? 1u << i : 0;
        }
        if (!m.failed) {
            nw_lowerview_letter((uint8_t)c, &m.m, face);
        }
        nw_pic_free(&m);
    }
    nw_lower_tone(NW_TONE_TITLE, Font3DMtlTab[0][1]);
    nw_lower_tone(NW_TONE_LABEL, Font3DMtlTab[2][1]);
    nw_lower_dim();
    nw_lowerview_lettered();
}

static void nw_lower_special(NwPicMesh *m, const struct nuhspecial_s *obj)
{
    const struct numtx_s t = nw_lower_scale(1.0f, 1.0f, 1.0f);
    if (obj->special && obj->scene) {
        nw_pic_rigid(m, NULL, obj->scene->gobjs[obj->special->instance->objid], &t, false);
    }
}

static void nw_lower_model(NwPicMesh *m, int model)
{
    if (model == NW_MODEL_CRATE) {
        struct nuhspecial_s crate = { 0 };
        if (crate_scene && NuSpecialFind(crate_scene, &crate, crate_list[NW_LOWER_CRATE].name)) {
            nw_lower_special(m, &crate);
        }
    } else if (model >= NW_MODEL_OBJECT) {
        nw_lower_special(m, &ObjTab[model - NW_MODEL_OBJECT].obj);
    } else if (CRemap[model] >= 0 && CModel[CRemap[model]].obj) {
        nw_pic_collect(m, CModel[CRemap[model]].obj, NULL, false);
    }
}

void nw_lowerscreen_level(void)
{
    if (!nw_lowerview_used()) {
        return;
    }
    nw_lower_letters();
    for (size_t i = 0; i < SDL_arraysize(nw_lower_models); i++) {
        const int model = nw_lower_models[i].model;
        NwPicMesh m = { 0 };
        if (nw_lowerview_has_model(model)) {
            continue;
        }
        nw_lower_model(&m, model);
        if (!m.failed) {
            nw_lowerview_model(model, &m.m, &nw_lower_models[i].look, nw_menupaint_unlit(model));
        }
        nw_pic_free(&m);
    }
}

void nw_lowerscreen_start(void)
{
    nw_lower_game.started = true;
}

void nw_lowerscreen_leave(void)
{
    nw_lower_game.started = false;
}

NwLowerKind nw_lowerscreen_kind(const NwPresenceSnap *s)
{
    if (!s->valid || s->demo || s->loading || s->minigame || s->cutmovie != -1 || s->game_mode == 1) {
        return NW_LOWER_DARK;
    }
    return s->level == NW_LEVEL_HUB                ? NW_LOWER_ROOM
           : s->level >= 0 && s->level < NW_LEVELS ? NW_LOWER_LEVEL
                                                   : NW_LOWER_DARK;
}

static void nw_lower_word(char *out, size_t size, const char *text)
{
    SDL_strlcpy(out, text ? text : "", size);
}

void nw_lowerscreen_read(NwLower *l)
{
    static NwProgress progress;
    const NwPresenceSnap *s = nw_presence_peek();
    SDL_zerop(l);
    l->kind = nw_lowerscreen_kind(s);
    l->language = Game.language >= 0 && Game.language < NW_WORD_LANGUAGES ? Game.language : 0;
    if (l->kind == NW_LOWER_ROOM) {
        nw_menusave_progress(&progress, s->level);
        nw_lower_progress(l, &progress);
        nw_lower_word(l->crystals_word, sizeof(l->crystals_word), tCRYSTALS[l->language]);
        nw_lower_word(l->relics_word, sizeof(l->relics_word), tRELICS[l->language]);
    } else if (l->kind == NW_LOWER_LEVEL) {
        const bool bonus = s->bonus == NW_LOWER_BONUS;
        nw_lower_word(l->title, sizeof(l->title), LevelName[s->level][l->language]);
        l->counted = LDATA->hub != -1 && !(s->level_flags & 2) && !s->time_trial;
        l->coco = LDATA->character == 1;
        l->crates.won = !l->counted ? 0 : bonus ? bonus_crates_destroyed : plr_crates.count;
        l->crates.all = !l->counted ? 0 : bonus ? DESTRUCTIBLEBONUSCRATECOUNT : DESTRUCTIBLECRATECOUNT;
        l->lives = bonus ? bonus_lives : plr_lives.count;
    }
}

static void nw_lower_encode(NwPaint *p)
{
    for (int k = 0; k < p->n; k++) {
        NwPaintItem *i = &p->item[k];
        char text[sizeof(i->text)];
        if (i->kind == NW_PAINT_TEXT && !i->raw) {
            SDL_strlcpy(i->text, nw_text3d_encode(i->text, text, sizeof(text)) ? text : "", sizeof(i->text));
            i->raw = true;
        }
    }
}

void nw_lowerscreen_swap(void)
{
    uint32_t view;
    float width;
    NwLower now;
    if (!nw_lowerview_wanted(&view, &width)) {
        return;
    }
    nw_lowerscreen_read(&now);
    if (nw_lower_game.started && now.kind != NW_LOWER_DARK && !nw_lowerview_has_letters()) {
        nw_lowerscreen_level();
    }
    if (!nw_lower_game.started || !nw_lowerview_has_letters()) {
        SDL_zero(now);
    }
    if (nw_lower_game.drawn && view == nw_lower_game.view && memcmp(&now, &nw_lower_game.last, sizeof(now)) == 0) {
        return;
    }
    nw_lower_game.drawn = true;
    nw_lower_game.view = view;
    nw_lower_game.last = now;
    nw_lower_draw(&now, width, nw_menupaint_letters, &nw_lower_game.paint);
    nw_lower_encode(&nw_lower_game.paint);
    nw_lowerview_draw(&nw_lower_game.paint);
}
