#ifndef NUWORLD_PLATFORM_TOUCH_H
#define NUWORLD_PLATFORM_TOUCH_H

#include <stdbool.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

#define NW_TOUCH_SMALLEST 60
#define NW_TOUCH_LARGEST 150

typedef struct NwPadInput NwPadInput;

typedef enum NwTouchPart {
    NW_TOUCH_STICK,
    NW_TOUCH_ACTIONS,
    NW_TOUCH_L1,
    NW_TOUCH_L2,
    NW_TOUCH_R1,
    NW_TOUCH_R2,
    NW_TOUCH_SELECT,
    NW_TOUCH_START,
    NW_TOUCH_PARTS,
    NW_TOUCH_NONE = -1,
} NwTouchPart;

typedef enum NwTouchTool {
    NW_TOUCH_SMALLER,
    NW_TOUCH_BIGGER,
    NW_TOUCH_RESET,
    NW_TOUCH_DONE,
    NW_TOUCH_TOOLS,
} NwTouchTool;

typedef enum NwTouchSide { NW_TOUCH_LEFT, NW_TOUCH_CENTER, NW_TOUCH_RIGHT, NW_TOUCH_SIDES } NwTouchSide;

typedef struct NwTouchPlace {
    int side, bottom;
    int x, y;
    int size;
} NwTouchPlace;

typedef struct NwTouchOptions {
    int size, opacity;
    bool dpad, latch;
    NwTouchPlace place[NW_TOUCH_PARTS];
} NwTouchOptions;

typedef struct NwTouchBox {
    float x, y;
    float w, h;
} NwTouchBox;

typedef struct NwTouchView {
    bool shown, arranging, can_arrange, dpad;
    float unit;
    int opacity;
    NwTouchBox part[NW_TOUCH_PARTS];
    uint16_t held;
    NwTouchBox stick, knob;
    NwTouchBox arrange, tool[NW_TOUCH_TOOLS];
    NwTouchPart picked;
} NwTouchView;

void nw_touch_defaults(NwTouchOptions *o);
bool nw_touch_place_parse(const char *text, NwTouchPlace *out);
const char *nw_touch_place_format(const NwTouchPlace *p, char *buf, int size);

void nw_touch_enable(bool on);
bool nw_touch_enabled(void);
void nw_touch_set_screen(int width, int height, float density);
void nw_touch_set_margins(int left, int top, int right, int bottom);
void nw_touch_set_options(const NwTouchOptions *o);
bool nw_touch_placed(NwTouchPlace place[NW_TOUCH_PARTS]);
void nw_touch_scene(bool paused, bool walking, int scene);
void nw_touch_offer(float high);

bool nw_touch_down(uint64_t finger, float across, float along);
void nw_touch_move(uint64_t finger, float across, float along);
void nw_touch_up(uint64_t finger);
void nw_touch_drop(void);
void nw_touch_show(bool shown);
bool nw_touch_shown(void);
void nw_touch_cover(bool covered);
bool nw_touch_leave(void);
bool nw_touch_knocked(void);

void nw_touch_read(NwPadInput *in, unsigned reads);
void nw_touch_sent(unsigned reads);

void nw_touch_view(NwTouchView *out);

#ifdef __cplusplus
}
#endif

#endif
