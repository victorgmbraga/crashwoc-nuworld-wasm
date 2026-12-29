#include "updater/appupdate.h"

#include "platform/log.h"
#include "platform/paths.h"
#include "platform/update.h"
#include "updater/apply.h"
#include "updater/pubkey.h"

#define NW_APPUPDATE_TIMEOUT_MS 10000
#define NW_APPUPDATE_CHECK_MS 60000
#define NW_APPUPDATE_AGAIN ((SDL_Time)24 * 60 * 60 * SDL_NS_PER_SECOND)
#define NW_APPUPDATE_MOST ((uint64_t)128 << 20)
#define NW_APPUPDATE_SPARE ((uint64_t)16 << 20)

enum {
    NW_APPUPDATE_IDLE,
    NW_APPUPDATE_CHECKING,
    NW_APPUPDATE_FOUND,
    NW_APPUPDATE_LOADING,
    NW_APPUPDATE_LOADED,
    NW_APPUPDATE_FAILED,
};

typedef struct NwAppUpdateFound {
    char version[32], hash[NW_SHA256_HEX];
    uint64_t size;
} NwAppUpdateFound;

static struct {
    NwAppUpdateConfig config;
    char *version, *dir;
    bool on, wanted;
    SDL_Thread *thread;
    SDL_AtomicInt state, percent;
    SDL_Time checking, checked;
    uint64_t deadline;
    int before;
    NwAppUpdateStep failure;
    NwAppUpdateFound found;
} nw_appupdate;

void nw_appupdate_url(const char *version, const char *name, char *url, size_t size)
{
    if (SDL_strcmp(name, NW_APPUPDATE_LATEST) == 0) {
        SDL_strlcpy(url, "https://api.github.com/repos/" NW_UPDATE_REPO "/releases/latest", size);
    } else {
        SDL_snprintf(url, size, "https://github.com/" NW_UPDATE_REPO "/releases/download/v%s/%s",
                     version + (*version == 'v'), name);
    }
}

static bool nw_appupdate_github(void *user, const char *name, const char *path, uint64_t max, NwHttpProgress progress,
                                void *progress_user)
{
    (void)user;
    char url[256], agent[64];
    nw_appupdate_url(nw_appupdate.found.version, name, url, sizeof(url));
    SDL_snprintf(agent, sizeof(agent), "NuWorld/%s", nw_appupdate.version);
    return nw_http_download(url, agent, NW_APPUPDATE_TIMEOUT_MS, path, max, progress, progress_user);
}

bool nw_appupdate_folder(void *user, const char *name, const char *path, uint64_t max, NwHttpProgress progress,
                         void *progress_user)
{
    char *from = NULL;
    SDL_IOStream *in = SDL_asprintf(&from, "%s/%s", (const char *)user, name) >= 0 ? SDL_IOFromFile(from, "rb") : NULL;
    SDL_IOStream *out = in ? SDL_IOFromFile(path, "wb") : NULL;
    const Sint64 total = in ? SDL_GetIOSize(in) : 0;
    uint8_t part[16384];
    uint64_t done = 0;
    bool ok = out && total >= 0;
    for (size_t n = 1; ok && n;) {
        n = SDL_ReadIO(in, part, sizeof(part));
        done += n;
        ok = done <= max && SDL_WriteIO(out, part, n) == n && (n || SDL_GetIOStatus(in) == SDL_IO_STATUS_EOF) &&
             (!progress || progress(progress_user, done, (uint64_t)total));
    }
    if (in) {
        SDL_CloseIO(in);
    }
    ok = out && SDL_CloseIO(out) && ok;
    SDL_free(from);
    return ok;
}

static const char *nw_appupdate_value(const char *key)
{
    for (key++; *key != '"'; key++) {
    }
    for (key++; *key == ' ' || *key == ':'; key++) {
    }
    return key;
}

bool nw_appupdate_asset(const char *json, const char *name, uint64_t *size)
{
    char want[128];
    const size_t length = (size_t)SDL_snprintf(want, sizeof(want), "\"%s\"", name);
    for (const char *p = json; (p = SDL_strstr(p, "\"name\"")) != NULL;) {
        p = nw_appupdate_value(p);
        if (SDL_strncmp(p, want, length) != 0) {
            continue;
        }
        const char *next = SDL_strstr(p, "\"name\""), *at = SDL_strstr(p, "\"size\"");
        if (!at || (next && next < at)) {
            return false;
        }
        *size = SDL_strtoull(nw_appupdate_value(at), NULL, 10);
        return *size > 0;
    }
    return SDL_SetError("%s is not in the release", name);
}

static bool nw_appupdate_get(const char *name, uint64_t max, NwHttpProgress progress, char **path)
{
    const NwAppUpdateConfig *c = &nw_appupdate.config;
    if (SDL_asprintf(path, "%s%s", nw_appupdate.dir, name) < 0) {
        *path = NULL;
        return false;
    }
    return c->fetch(c->fetch_user, name, *path, max, progress, NULL);
}

static bool nw_appupdate_hurry(void *user, uint64_t done, uint64_t total)
{
    (void)user, (void)done, (void)total;
    return SDL_GetTicks() < nw_appupdate.deadline;
}

static char *nw_appupdate_text(const char *name, uint64_t max, size_t *size)
{
    char *path = NULL;
    char *text = nw_appupdate_get(name, max, nw_appupdate_hurry, &path) ? SDL_LoadFile(path, size) : NULL;
    if (path) {
        SDL_RemovePath(path);
    }
    SDL_free(path);
    return text;
}

static void nw_appupdate_name(const char *version, char *name, size_t size)
{
    SDL_snprintf(name, size, "CrashWOC-NuWorld-v%s-" NW_APPUPDATE_ARCHIVE, version + (*version == 'v'));
}

static bool nw_appupdate_search(NwAppUpdateFound *found, bool *answered)
{
    const NwAppUpdateConfig *c = &nw_appupdate.config;
    char name[96];
    int order = 0;
    size_t size = 0, signature_size = 0;
    char *sums = NULL, *signature = NULL, *json = nw_appupdate_text(NW_APPUPDATE_LATEST, 1 << 20, &size);
    *answered = json && nw_update_tag(json, found->version, sizeof(found->version)) &&
                nw_update_compare(found->version, nw_appupdate.version, &order);
    nw_appupdate_name(found->version, name, sizeof(name));
    bool newer = *answered && order > 0 && nw_appupdate_asset(json, name, &found->size);
    if (newer && found->size > NW_APPUPDATE_MOST) {
        newer = SDL_SetError("%s is over %llu bytes", name, (unsigned long long)NW_APPUPDATE_MOST);
    }
    if (newer) {
        nw_appupdate.found = *found;
        sums = nw_appupdate_text("SHA256SUMS", 1 << 16, &size);
        signature = sums ? nw_appupdate_text("SHA256SUMS.sig", 1 << 10, &signature_size) : NULL;
        *answered = signature != NULL;
        newer = signature && nw_updater_signed(c->keys, c->key_count, sums, size, signature, signature_size) &&
                nw_updater_listed(sums, name, found->hash);
    }
    if (!*answered || (order > 0 && !newer)) {
        nw_log_info(NW_LOG_NET, "update: %s", SDL_GetError());
    }
    SDL_free(json);
    SDL_free(sums);
    SDL_free(signature);
    return newer;
}

static int SDLCALL nw_appupdate_check(void *unused)
{
    (void)unused;
    const NwAppUpdateFound known = nw_appupdate.found;
    NwAppUpdateFound found = { 0 };
    bool answered = false;
    SDL_ClearError();
    int state = nw_appupdate_search(&found, &answered) ? NW_APPUPDATE_FOUND : NW_APPUPDATE_IDLE;
    if (answered) {
        nw_appupdate.checked = nw_appupdate.checking;
        nw_appupdate.found = found;
    } else {
        state = nw_appupdate.before;
        nw_appupdate.found = known;
    }
    if (state == NW_APPUPDATE_FOUND) {
        nw_log_info(NW_LOG_NET, "update: %s is out", nw_appupdate.found.version);
    }
    SDL_SetAtomicInt(&nw_appupdate.state, state);
    return 0;
}

static bool nw_appupdate_progress(void *user, uint64_t done, uint64_t total)
{
    (void)user;
    total = SDL_max(total, nw_appupdate.found.size);
    SDL_SetAtomicInt(&nw_appupdate.percent, (int)(done * 100 / total));
    return true;
}

static bool nw_appupdate_fits(uint64_t size)
{
    const NwAppUpdateConfig *c = &nw_appupdate.config;
    return !c->space || c->space(nw_appupdate.dir) >= size;
}

static bool nw_appupdate_whole(const char *path)
{
    char got[NW_SHA256_HEX];
    return nw_updater_file_hash(path, got) && SDL_strcmp(got, nw_appupdate.found.hash) == 0;
}

static NwAppUpdateStep nw_appupdate_fetch(const char *file)
{
    char name[96], *path = NULL;
    nw_appupdate_name(nw_appupdate.found.version, name, sizeof(name));
    if (!nw_appupdate_fits(nw_appupdate.found.size * 2 + NW_APPUPDATE_SPARE)) {
        SDL_SetError("there is no room for %s", name);
        return NW_APPUPDATE_NO_SPACE;
    }
    NwAppUpdateStep step = NW_APPUPDATE_INSTALL;
    if (!nw_appupdate_get(name, NW_APPUPDATE_MOST, nw_appupdate_progress, &path)) {
        step = nw_appupdate_fits(NW_APPUPDATE_SPARE / 2) ? NW_APPUPDATE_FAILS : NW_APPUPDATE_NO_SPACE;
    } else if (!nw_appupdate_whole(path)) {
        SDL_SetError("%s does not match SHA256SUMS", name);
        step = NW_APPUPDATE_FAILS;
    } else if (!SDL_RenamePath(path, file)) {
        step = NW_APPUPDATE_NO_SPACE;
    }
    if (step != NW_APPUPDATE_INSTALL && path) {
        SDL_RemovePath(path);
    }
    SDL_free(path);
    return step;
}

static void nw_appupdate_failed(NwAppUpdateStep step)
{
    nw_appupdate.failure = step;
    nw_appupdate.checked = 0;
    SDL_SetAtomicInt(&nw_appupdate.state, NW_APPUPDATE_FAILED);
}

static int SDLCALL nw_appupdate_load(void *unused)
{
    (void)unused;
    char *file = NULL;
    NwAppUpdateStep step = NW_APPUPDATE_FAILS;
    if (SDL_asprintf(&file, "%s" NW_APPUPDATE_FILE, nw_appupdate.dir) >= 0) {
        step = nw_appupdate_whole(file) ? NW_APPUPDATE_INSTALL : nw_appupdate_fetch(file);
    }
    SDL_free(file);
    if (step == NW_APPUPDATE_INSTALL) {
        SDL_SetAtomicInt(&nw_appupdate.state, NW_APPUPDATE_LOADED);
    } else {
        nw_log_info(NW_LOG_NET, "update: %s", SDL_GetError());
        nw_appupdate_failed(step);
    }
    return 0;
}

static void nw_appupdate_run(int state, SDL_ThreadFunction work)
{
    SDL_WaitThread(nw_appupdate.thread, NULL);
    SDL_CreateDirectory(nw_appupdate.dir);
    SDL_SetAtomicInt(&nw_appupdate.state, state);
    nw_appupdate.thread = SDL_CreateThread(work, "update", NULL);
    if (!nw_appupdate.thread) {
        work(NULL);
    }
}

bool nw_appupdate_busy(void)
{
    const int state = SDL_GetAtomicInt(&nw_appupdate.state);
    return state == NW_APPUPDATE_CHECKING || state == NW_APPUPDATE_LOADING;
}

static void nw_appupdate_look(SDL_Time now)
{
    const int state = SDL_GetAtomicInt(&nw_appupdate.state);
    const bool rests = state == NW_APPUPDATE_IDLE || state == NW_APPUPDATE_FOUND || state == NW_APPUPDATE_FAILED;
    if (!nw_appupdate.on || !rests ||
        (nw_appupdate.checked && now >= nw_appupdate.checked && now - nw_appupdate.checked < NW_APPUPDATE_AGAIN)) {
        return;
    }
    nw_appupdate.checking = now;
    nw_appupdate.deadline = SDL_GetTicks() + NW_APPUPDATE_CHECK_MS;
    nw_appupdate.before = state;
    nw_appupdate_run(NW_APPUPDATE_CHECKING, nw_appupdate_check);
}

bool nw_appupdate_start(const NwAppUpdateConfig *config)
{
    SDL_WaitThread(nw_appupdate.thread, NULL);
    SDL_free(nw_appupdate.version);
    SDL_free(nw_appupdate.dir);
    SDL_zero(nw_appupdate);
    nw_appupdate.config = *config;
    nw_appupdate.version = SDL_strdup(config->version);
    nw_appupdate.dir = SDL_strdup(config->dir);
    if (!nw_appupdate.config.fetch) {
        nw_appupdate.config.fetch = nw_appupdate_github;
    }
    if (!nw_appupdate.config.keys) {
        nw_appupdate.config.keys = nw_updater_keys;
        nw_appupdate.config.key_count = NW_UPDATER_KEYS;
    }
    return nw_appupdate.version && nw_appupdate.dir && nw_paths_remove_tree(nw_appupdate.dir);
}

void nw_appupdate_enable(bool on, SDL_Time now)
{
    if (nw_appupdate.dir) {
        nw_appupdate.on = on;
        nw_appupdate_look(now);
    }
}

void nw_appupdate_returned(SDL_Time now)
{
    nw_appupdate_look(now);
}

NwAppUpdateStep nw_appupdate_poll(bool title, bool wanted)
{
    const int now = SDL_GetAtomicInt(&nw_appupdate.state);
    const int state = now == NW_APPUPDATE_CHECKING ? nw_appupdate.before : now;
    const bool waits = state == NW_APPUPDATE_FOUND || state == NW_APPUPDATE_FAILED;
    if (now == NW_APPUPDATE_LOADED) {
        SDL_SetAtomicInt(&nw_appupdate.state, NW_APPUPDATE_FOUND);
    }
    nw_appupdate.wanted = nw_appupdate.on && title && waits && (wanted || nw_appupdate.wanted);
    if (!nw_appupdate.on || state == NW_APPUPDATE_IDLE) {
        return NW_APPUPDATE_NOTHING;
    }
    if (state == NW_APPUPDATE_LOADED) {
        return title ? NW_APPUPDATE_INSTALL : NW_APPUPDATE_OUT;
    }
    if (nw_appupdate.wanted) {
        SDL_SetAtomicInt(&nw_appupdate.percent, 0);
        if (now != NW_APPUPDATE_CHECKING) {
            nw_appupdate.wanted = false;
            nw_appupdate_run(NW_APPUPDATE_LOADING, nw_appupdate_load);
        }
        return NW_APPUPDATE_LOAD;
    }
    return !waits ? NW_APPUPDATE_LOAD : state == NW_APPUPDATE_FOUND ? NW_APPUPDATE_OUT : nw_appupdate.failure;
}

void nw_appupdate_fail(void)
{
    nw_appupdate_failed(NW_APPUPDATE_FAILS);
}

const char *nw_appupdate_version(void)
{
    return nw_appupdate.found.version + (nw_appupdate.found.version[0] == 'v');
}

int nw_appupdate_percent(void)
{
    return SDL_clamp(SDL_GetAtomicInt(&nw_appupdate.percent), 0, 100);
}
