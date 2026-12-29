#ifndef NUWORLD_GAMEPLAY_NATIVEMENU_H
#define NUWORLD_GAMEPLAY_NATIVEMENU_H

#include <stdbool.h>

struct cursor_s;
struct nupad_s;

bool nw_native_on(void);
bool nw_native_open(int screen, int arg);
bool nw_native_pause(void);
bool nw_native_proc(struct cursor_s *cursor, struct nupad_s *pad);
void nw_native_draw(int paused);
void nw_native_input(void);

#endif
