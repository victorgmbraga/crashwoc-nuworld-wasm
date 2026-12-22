/* The browser page around the game (web/app.js): its storage, the files the player picks, its controls. */
#ifndef NUWORLD_WEB_H
#define NUWORLD_WEB_H

#include <stdbool.h>
#include <stdint.h>

struct SDL_IOStream;
struct NwPadInput;

#define NW_WEB_ROOT "/opfs"      /* the origin's private file system; a folder in memory where there is none */
#define NW_WEB_PICKED "/picked/" /* + the name of a file the player picked */

/* First in main: where the file system the page's --data-dir names comes from. */
void nw_web_mount(int argc, char **argv);

/* Read in place, never copied: NULL if path is not under NW_WEB_PICKED. */
struct SDL_IOStream *nw_web_open(const char *path);

/* false: the player cancelled. */
bool nw_web_progress(uint64_t done, uint64_t total);

/* Runs frame on requestAnimationFrame until it returns false, then exits with finish's result. Does not return.
 * restore: the browser took the WebGL context away and gave an empty one back; false ends the game. */
typedef struct NwWebLoop {
    bool (*frame)(void *user);
    bool (*restore)(void *user);
    int (*finish)(void *user);
    void *user;
} NwWebLoop;
int nw_web_loop(const NwWebLoop *loop);

/* Ends the program from any thread without the C runtime's cleanup: the game's threads stand still with their files open, and
 * WASMFS asserts against that. */
_Noreturn void nw_web_exit(int code);

/* The page's volume slider: true with the new value (0 to 100) after it moved. The game's own value goes to it. */
bool nw_web_volume(int current, int *volume);

/* The touch buttons over the game's picture. */
void nw_web_touch(struct NwPadInput *in);

#endif
