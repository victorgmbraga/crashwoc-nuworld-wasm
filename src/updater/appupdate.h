#ifndef NUWORLD_UPDATER_APPUPDATE_H
#define NUWORLD_UPDATER_APPUPDATE_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include <SDL3/SDL.h>

#include "updater/job.h"

#ifdef __cplusplus
extern "C" {
#endif

#define NW_APPUPDATE_LATEST "latest.json"
#define NW_APPUPDATE_ARCHIVE "android-arm64.apk"
#define NW_APPUPDATE_FILE "NuWorld.apk"

typedef enum NwAppUpdateStep {
    NW_APPUPDATE_NOTHING,
    NW_APPUPDATE_OUT,
    NW_APPUPDATE_LOAD,
    NW_APPUPDATE_INSTALL,
    NW_APPUPDATE_FAILS,
    NW_APPUPDATE_NO_SPACE,
} NwAppUpdateStep;

typedef struct NwAppUpdateConfig {
    const char *version;
    const char *dir;
    uint64_t (*space)(const char *dir);
    NwUpdaterFetch fetch;
    void *fetch_user;
    const uint8_t (*keys)[32];
    size_t key_count;
} NwAppUpdateConfig;

bool nw_appupdate_start(const NwAppUpdateConfig *config);
void nw_appupdate_enable(bool on, SDL_Time now);
void nw_appupdate_returned(SDL_Time now);
bool nw_appupdate_busy(void);
NwAppUpdateStep nw_appupdate_poll(bool title, bool wanted);
void nw_appupdate_fail(void);

const char *nw_appupdate_version(void);
int nw_appupdate_percent(void);

void nw_appupdate_url(const char *version, const char *name, char *url, size_t size);
bool nw_appupdate_asset(const char *json, const char *name, uint64_t *size);
bool nw_appupdate_folder(void *user, const char *name, const char *path, uint64_t max, NwHttpProgress progress,
                         void *progress_user);

#ifdef __cplusplus
}
#endif

#endif
