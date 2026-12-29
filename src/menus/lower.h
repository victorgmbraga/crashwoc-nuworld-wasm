#ifndef NUWORLD_MENUS_LOWER_H
#define NUWORLD_MENUS_LOWER_H

#include <stdbool.h>
#include <stdint.h>

#include "menus/paint.h"
#include "menus/progress.h"

typedef enum NwLowerKind { NW_LOWER_DARK, NW_LOWER_ROOM, NW_LOWER_LEVEL } NwLowerKind;

typedef struct NwLower {
    NwLowerKind kind;
    int language;
    char title[72];
    char crystals_word[32], relics_word[32];
    NwCount percent, crystals, crate_gems, clear_gems, relics;
    bool gem[NW_LEVEL_GEM_COUNT];
    int grades, grade_won[NW_GRADES_MOST], grade_object[NW_GRADES_MOST];
    bool counted;
    bool coco;
    NwCount crates;
    int lives;
} NwLower;

void nw_lower_progress(NwLower *l, const NwProgress *g);
void nw_lower_draw(const NwLower *l, float width, NwMeasure measure, NwPaint *p);

#endif
