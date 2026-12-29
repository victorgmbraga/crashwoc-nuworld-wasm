#ifndef NUWORLD_MENUS_PAINT_H
#define NUWORLD_MENUS_PAINT_H

#include <stdbool.h>
#include <stdint.h>

#define NW_PAINT_HEIGHT 720.0f /* design px, origin top left */
#define NW_PAINT_ITEMS 320
#define NW_PAINT_NARROW 0.72f

typedef enum NwPaintKind { NW_PAINT_RECT, NW_PAINT_MODEL, NW_PAINT_TEXT, NW_PAINT_KINDS } NwPaintKind;
typedef enum NwPaintLayer {
    NW_LAYER_BACK,
    NW_LAYER_PLATE,
    NW_LAYER_PICTURE,
    NW_LAYER_ON,
    NW_LAYER_COUNT,
} NwPaintLayer;
typedef enum NwPaintAlign { NW_ALIGN_LEFT, NW_ALIGN_CENTRE, NW_ALIGN_RIGHT } NwPaintAlign;
typedef enum NwTone {
    NW_TONE_TITLE,
    NW_TONE_LABEL,
    NW_TONE_SELECTED,
    NW_TONE_TIME,
    NW_TONE_WHITE,
    NW_TONE_DIM,
} NwTone;

typedef enum NwModel {
    NW_MODEL_CRYSTAL = 0x75,
    NW_MODEL_CRATE_GEM = 0x77,
    NW_MODEL_GEM_CLEAR = 0x78, /* then as in NwLevelGem */
    NW_MODEL_GEM_RED,
    NW_MODEL_GEM_GREEN,
    NW_MODEL_GEM_BLUE,
    NW_MODEL_GEM_YELLOW,
    NW_MODEL_GEM_PURPLE,
    NW_MODEL_OBJECT = 0x100, /* ObjTab */
    NW_MODEL_WUMPA = NW_MODEL_OBJECT,
    NW_MODEL_RELIC_PLATINUM,
    NW_MODEL_RELIC_GOLD,
    NW_MODEL_RELIC_SAPPHIRE,
    NW_MODEL_LIFE_CRASH = NW_MODEL_OBJECT + 0x11,
    NW_MODEL_LIFE_COCO,
    NW_MODEL_CRATE = 0x200,
} NwModel;

/* index: the content, not the place */
#define NW_SLOT(screen, element, index) \
    ((uint32_t)(screen) << 24 | (uint32_t)(element) << 16 | (uint32_t)(index))

#define NW_SCREEN_SHARED 0xFFu
enum { NW_SHARED_BAR = 1, NW_SHARED_BAR_PLATE, NW_SHARED_VERSION };

#define NW_PLATE_FILL 0x0A0E1AD1u
#define NW_PLATE_FRAME 0xFFFFFF1Au
#define NW_CHOSEN_FILL 0x2F9DFF29u
#define NW_CHOSEN_FRAME 0x2F9DFF8Cu

typedef struct NwPaintItem {
    uint8_t kind, tone, layer;
    uint32_t slot;
    float x, y, w, h;
    float size, narrow;
    uint32_t rgba[4];
    int16_t model, picture;
    bool dark, over;
    bool raw; /* the game's encoding */
    char text[72];
} NwPaintItem;

typedef float (*NwMeasure)(const char *text, bool raw);

typedef struct NwPaint {
    float width;
    float left, right, margin;
    NwMeasure measure;
    bool covered, over;
    int n, dropped;
    NwPaintItem item[NW_PAINT_ITEMS];
} NwPaint;

typedef struct NwBarItem {
    const char *icon, *word;
} NwBarItem;

void nw_paint_begin(NwPaint *p, float width, NwMeasure measure);
float nw_paint_cap(float size);
float nw_paint_between(const NwPaint *p, float from, float to);
float nw_paint_wide(const NwPaint *p, float size, const char *text, bool raw);

void nw_paint_rect(NwPaint *p, NwPaintLayer layer, uint32_t slot, float x, float y, float w, float h, uint32_t rgba);
void nw_paint_shade(NwPaint *p, NwPaintLayer layer, uint32_t slot, float x, float y, float w, float h,
                    const uint32_t rgba[4]);
void nw_paint_picture(NwPaint *p, uint32_t slot, int picture, float x, float y, float w, float h, uint32_t rgba);
void nw_paint_plate(NwPaint *p, NwPaintLayer layer, uint32_t slot, float x, float y, float w, float h, uint32_t fill,
                    uint32_t frame);

/* y: the capitals' top */
float nw_paint_text(NwPaint *p, uint32_t slot, NwTone tone, NwPaintAlign align, float size, float x, float y,
                    float room, const char *text, bool raw);
int nw_paint_lines(NwPaint *p, uint32_t slot, NwTone tone, NwPaintAlign align, float size, float x, float y,
                   float room, float line, int most, const char *text, bool raw);
void nw_paint_socket(NwPaint *p, NwPaintLayer layer, uint32_t slot, float x, float y, float w, float h, bool have);
void nw_paint_model(NwPaint *p, uint32_t slot, int model, float x, float y, float size, bool have);
void nw_paint_bar(NwPaint *p, const NwBarItem *items, int n);

#endif
