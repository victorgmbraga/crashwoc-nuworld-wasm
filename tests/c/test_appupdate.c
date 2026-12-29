#include <stdio.h>

#include <SDL3/SDL.h>

#include "monocypher-ed25519.h"
#include "platform/paths.h"
#include "platform/update.h"
#include "updater/appupdate.h"
#include "vfs/sha256.h"

#define APK "CrashWOC-NuWorld-v9.9.9-" NW_APPUPDATE_ARCHIVE
#define DAY ((SDL_Time)24 * 60 * 60 * SDL_NS_PER_SECOND)

static int failures;
static char *release, *stage;
static uint8_t secret[64], key[1][32];

#define CHECK(cond) \
    do { \
        if (!(cond)) { \
            fprintf(stderr, "%s:%d: CHECK(%s) failed (%s)\n", __FILE__, __LINE__, #cond, SDL_GetError()); \
            failures++; \
        } \
    } while (0)

static SDL_AtomicInt fetched, offline, gate, missing;
static uint64_t room;
static uint8_t apk[100000];

static bool fetch(void *user, const char *name, const char *path, uint64_t max, NwHttpProgress progress,
                  void *progress_user)
{
    CHECK(progress != NULL);
    SDL_AddAtomicInt(&fetched, 1);
    while (SDL_GetAtomicInt(&gate) > 0 && progress(progress_user, 25000, 0)) {
        SDL_Delay(1);
    }
    if (SDL_GetAtomicInt(&offline) || (SDL_GetAtomicInt(&missing) && SDL_strncmp(name, "SHA256SUMS", 10) == 0)) {
        return SDL_SetError("offline");
    }
    return nw_appupdate_folder(user, name, path, max, progress, progress_user);
}

static uint64_t space(const char *dir)
{
    CHECK(SDL_strcmp(dir, stage) == 0);
    return room;
}

static void put(const char *name, const void *data, size_t size)
{
    char *path = NULL;
    CHECK(SDL_asprintf(&path, "%s%s", release, name) >= 0 && SDL_SaveFile(path, data, size));
    SDL_free(path);
}

static int files(const char *dir)
{
    int count = 0;
    char **names = SDL_GlobDirectory(dir, NULL, 0, &count);
    SDL_free(names);
    return count;
}

static void make_of(const char *tag, const char *name, const char *size)
{
    char json[512], sums[200], hex[NW_SHA256_HEX];
    uint8_t digest[NW_SHA256_SIZE], signature[64];
    nw_paths_remove_tree(release);
    CHECK(SDL_CreateDirectory(release));
    nw_sha256(apk, sizeof(apk), digest);
    nw_sha256_hex(digest, hex);
    const int n = SDL_snprintf(sums, sizeof(sums), "%s  %s\n", hex, name);
    crypto_ed25519_sign(signature, secret, (const uint8_t *)sums, (size_t)n);
    const int length = SDL_snprintf(json, sizeof(json),
                                    "{\"tag_name\":\"%s\",\"name\":\"NuWorld\",\"assets\":["
                                    "{\"name\":\"SHA256SUMS\",\"size\":7},"
                                    "{\"name\":\"%s\",\"label\":\"\",\"size\":%s,\"state\":\"uploaded\"}]}",
                                    tag, name, size);
    put(NW_APPUPDATE_LATEST, json, (size_t)length);
    put("SHA256SUMS", sums, (size_t)n);
    put("SHA256SUMS.sig", signature, sizeof(signature));
    put(name, apk, sizeof(apk));
}

static void make(const char *tag, const char *name)
{
    char size[16];
    SDL_snprintf(size, sizeof(size), "%d", (int)sizeof(apk));
    make_of(tag, name, size);
}

static void start(const char *version)
{
    NwAppUpdateConfig config = { .version = version, .dir = stage, .space = space, .fetch = fetch,
                                 .fetch_user = release, .keys = key, .key_count = 1 };
    room = 1 << 30;
    SDL_SetAtomicInt(&fetched, 0);
    CHECK(nw_appupdate_start(&config));
    CHECK(files(stage) == 0);
}

static bool until(bool (*done)(int), int want)
{
    const uint64_t end = SDL_GetTicks() + 60000;
    while (!done(want) && SDL_GetTicks() < end) {
        SDL_Delay(1);
    }
    return done(want);
}

static bool begun(int want)
{
    return SDL_GetAtomicInt(&fetched) >= want;
}

static bool idle(int unused)
{
    (void)unused;
    return !nw_appupdate_busy();
}

static bool at(int percent)
{
    return nw_appupdate_percent() == percent;
}

static NwAppUpdateStep ended(void)
{
    CHECK(until(idle, 0));
    return nw_appupdate_poll(true, false);
}

static NwAppUpdateStep load(void)
{
    CHECK(nw_appupdate_poll(true, true) == NW_APPUPDATE_LOAD);
    return ended();
}

static bool settled(int want)
{
    return until(idle, 0) && SDL_GetAtomicInt(&fetched) == want;
}

static bool quiet(int want)
{
    return settled(want) && nw_appupdate_poll(true, true) == NW_APPUPDATE_NOTHING && files(stage) == 0;
}

static bool shows(int want)
{
    return settled(want) && nw_appupdate_poll(true, false) == NW_APPUPDATE_OUT &&
           SDL_strcmp(nw_appupdate_version(), "9.9.9") == 0;
}

static void test_asset(void)
{
    uint64_t size = 0;
    CHECK(nw_appupdate_asset("[{\"name\" : \"a.apk\", \"size\" : 42}]", "a.apk", &size) && size == 42);
    CHECK(nw_appupdate_asset("{\"name\":\"xa.apk\",\"size\":1},{\"name\":\"a.apk\",\"size\":5000000000}", "a.apk", &size) &&
          size == 5000000000);
    CHECK(!nw_appupdate_asset("{\"name\":\"a.apk\"},{\"name\":\"b.apk\",\"size\":2}", "a.apk", &size));
    CHECK(!nw_appupdate_asset("{\"name\":\"a.apk.idsig\",\"size\":2}", "a.apk", &size));
    CHECK(!nw_appupdate_asset("{\"name\":\"a.apk\",\"size\":0}", "a.apk", &size));
    CHECK(!nw_appupdate_asset("{\"body\":\"\\\"name\\\":\\\"a.apk\\\"\",\"size\":3}", "a.apk", &size));
    CHECK(!nw_appupdate_asset("", "a.apk", &size) && SDL_strcmp(SDL_GetError(), "a.apk is not in the release") == 0);
}

static void test_url(void)
{
    char url[256];
    nw_appupdate_url("v1.2.3", NW_APPUPDATE_LATEST, url, sizeof(url));
    CHECK(SDL_strcmp(url, "https://api.github.com/repos/denzi-gh/crashwoc-nuworld/releases/latest") == 0);
    for (int i = 0; i < 2; i++) {
        nw_appupdate_url(&"v1.2.3"[i], "SHA256SUMS", url, sizeof(url));
        CHECK(SDL_strcmp(url, "https://github.com/denzi-gh/crashwoc-nuworld/releases/download/v1.2.3/SHA256SUMS") == 0);
    }
}

static void test_notice(void)
{
    make("v9.9.9", APK);
    start("9.9.8");
    CHECK(nw_appupdate_poll(true, true) == NW_APPUPDATE_NOTHING);
    nw_appupdate_enable(false, DAY);
    CHECK(quiet(0));
    nw_appupdate_enable(true, DAY);
    CHECK(shows(3) && nw_appupdate_poll(false, false) == NW_APPUPDATE_OUT);
    CHECK(nw_appupdate_poll(false, true) == NW_APPUPDATE_OUT);
    nw_appupdate_enable(false, DAY);
    CHECK(nw_appupdate_poll(true, true) == NW_APPUPDATE_NOTHING);
    nw_appupdate_enable(true, DAY);
    CHECK(shows(3));
    nw_appupdate_returned(DAY + DAY - 1);
    CHECK(shows(3));
    nw_appupdate_returned(DAY + DAY);
    CHECK(shows(6));
    nw_appupdate_returned(DAY);
    CHECK(shows(9));

    SDL_SetAtomicInt(&gate, 1);
    nw_appupdate_returned(DAY * 3);
    CHECK(until(begun, 10) && nw_appupdate_poll(true, false) == NW_APPUPDATE_OUT);
    CHECK(nw_appupdate_poll(true, true) == NW_APPUPDATE_LOAD && nw_appupdate_percent() == 0);
    CHECK(nw_appupdate_poll(false, false) == NW_APPUPDATE_OUT && nw_appupdate_poll(true, false) == NW_APPUPDATE_OUT);
    CHECK(nw_appupdate_poll(true, true) == NW_APPUPDATE_LOAD && nw_appupdate_poll(true, false) == NW_APPUPDATE_LOAD);
    SDL_SetAtomicInt(&gate, 0);
    CHECK(settled(12) && nw_appupdate_poll(true, false) == NW_APPUPDATE_LOAD);
    CHECK(ended() == NW_APPUPDATE_INSTALL && shows(13));
}

static void test_network(void)
{
    make("v9.9.9", APK);
    start("9.9.8");
    SDL_SetAtomicInt(&offline, 1);
    nw_appupdate_enable(true, DAY);
    CHECK(quiet(1));
    nw_appupdate_returned(DAY + 1);
    CHECK(quiet(2));
    SDL_SetAtomicInt(&offline, 0);
    nw_appupdate_returned(DAY + 2);
    CHECK(shows(5));
    SDL_SetAtomicInt(&offline, 1);
    nw_appupdate_returned(DAY * 3);
    CHECK(shows(6));
    CHECK(load() == NW_APPUPDATE_FAILS && settled(7));
    CHECK(nw_appupdate_poll(true, false) == NW_APPUPDATE_FAILS);
    CHECK(nw_appupdate_poll(false, true) == NW_APPUPDATE_FAILS && settled(7));
    nw_appupdate_returned(DAY * 3 + 1);
    CHECK(settled(8) && nw_appupdate_poll(true, false) == NW_APPUPDATE_FAILS);
    SDL_SetAtomicInt(&offline, 0);
    nw_appupdate_returned(DAY * 3 + 2);
    CHECK(shows(11));
    SDL_SetAtomicInt(&offline, 1);
    CHECK(load() == NW_APPUPDATE_FAILS && settled(12));
    SDL_SetAtomicInt(&offline, 0);
    CHECK(load() == NW_APPUPDATE_INSTALL && settled(13));

    start("9.9.8");
    SDL_SetAtomicInt(&missing, 1);
    nw_appupdate_enable(true, DAY);
    CHECK(quiet(2));
    SDL_SetAtomicInt(&missing, 0);
    nw_appupdate_returned(DAY + 1);
    CHECK(shows(5));
    make("v9.9.10", "CrashWOC-NuWorld-v9.9.10-" NW_APPUPDATE_ARCHIVE);
    SDL_SetAtomicInt(&missing, 1);
    nw_appupdate_returned(DAY * 3);
    CHECK(shows(7));
    SDL_SetAtomicInt(&missing, 0);
}

static void test_silence(void)
{
    static const char other[] = "0000000000000000000000000000000000000000000000000000000000000000  other.apk\n";
    uint8_t signature[64];
    make("v9.9.9", APK);
    start("9.9.9");
    nw_appupdate_enable(true, DAY);
    CHECK(quiet(1));
    start("10.0.0");
    nw_appupdate_enable(true, DAY);
    CHECK(quiet(1));
    make("v9.9.9", "CrashWOC-NuWorld-v9.9.9-linux-arm64.tar.gz");
    start("9.9.8");
    nw_appupdate_enable(true, DAY);
    CHECK(quiet(1));
    make_of("v9.9.9", APK, "134217729");
    start("9.9.8");
    nw_appupdate_enable(true, DAY);
    CHECK(quiet(1));
    make_of("v9.9.9", APK, "9223372036854775808");
    start("9.9.8");
    nw_appupdate_enable(true, DAY);
    CHECK(quiet(1));
    make("nightly", APK);
    start("9.9.8");
    nw_appupdate_enable(true, DAY);
    CHECK(quiet(1));

    make("v9.9.9", APK);
    SDL_zero(signature);
    put("SHA256SUMS.sig", signature, sizeof(signature));
    start("9.9.8");
    nw_appupdate_enable(true, DAY);
    CHECK(quiet(3));
    nw_appupdate_returned(DAY + 1);
    CHECK(quiet(3));
    crypto_ed25519_sign(signature, secret, (const uint8_t *)other, sizeof(other) - 1);
    put("SHA256SUMS", other, sizeof(other) - 1);
    put("SHA256SUMS.sig", signature, sizeof(signature));
    start("9.9.8");
    nw_appupdate_enable(true, DAY);
    CHECK(quiet(3));
}

static bool found(void)
{
    start("9.9.8");
    nw_appupdate_enable(true, DAY);
    return shows(3);
}

static void test_download(void)
{
    char *path = NULL;
    size_t size = 0;
    make("v9.9.9", APK);
    CHECK(found());
    SDL_SetAtomicInt(&gate, 1);
    CHECK(nw_appupdate_poll(true, true) == NW_APPUPDATE_LOAD);
    CHECK(until(at, 25) && nw_appupdate_poll(true, true) == NW_APPUPDATE_LOAD);
    nw_appupdate_returned(DAY * 4);
    SDL_SetAtomicInt(&gate, 0);
    CHECK(ended() == NW_APPUPDATE_INSTALL && nw_appupdate_percent() == 100);
    CHECK(SDL_asprintf(&path, "%s" NW_APPUPDATE_FILE, stage) >= 0);
    void *data = SDL_LoadFile(path, &size);
    CHECK(data && size == sizeof(apk) && SDL_memcmp(data, apk, size) == 0 && files(stage) == 1);
    SDL_free(data);
    CHECK(shows(4));
    CHECK(load() == NW_APPUPDATE_INSTALL && shows(4));
    CHECK(SDL_SaveFile(path, apk, sizeof(apk) - 1));
    CHECK(load() == NW_APPUPDATE_INSTALL && shows(5));
    nw_appupdate_fail();
    CHECK(nw_appupdate_poll(true, false) == NW_APPUPDATE_FAILS && load() == NW_APPUPDATE_INSTALL && shows(5));

    CHECK(found());
    CHECK(nw_appupdate_poll(true, true) == NW_APPUPDATE_LOAD && until(idle, 0));
    CHECK(nw_appupdate_poll(false, false) == NW_APPUPDATE_OUT && shows(4));
    CHECK(load() == NW_APPUPDATE_INSTALL && shows(4));

    CHECK(found());
    SDL_SetAtomicInt(&gate, 1);
    CHECK(nw_appupdate_poll(true, true) == NW_APPUPDATE_LOAD);
    nw_appupdate_enable(false, DAY);
    CHECK(nw_appupdate_poll(true, false) == NW_APPUPDATE_NOTHING);
    SDL_SetAtomicInt(&gate, 0);
    CHECK(ended() == NW_APPUPDATE_NOTHING && nw_appupdate_poll(true, true) == NW_APPUPDATE_NOTHING);
    nw_appupdate_enable(true, DAY);
    CHECK(shows(4));

    apk[5]++;
    put(APK, apk, sizeof(apk));
    CHECK(found());
    CHECK(load() == NW_APPUPDATE_FAILS && settled(4) && files(stage) == 0);
    nw_appupdate_returned(DAY + 1);
    CHECK(shows(7));

    make("v9.9.9", APK);
    CHECK(found());
    CHECK(nw_paths_remove_tree(stage));
    room = 2 * sizeof(apk) + (16 << 20) - 1;
    CHECK(load() == NW_APPUPDATE_NO_SPACE && settled(3));
    CHECK(nw_appupdate_poll(true, false) == NW_APPUPDATE_NO_SPACE);
    room++;
    CHECK(load() == NW_APPUPDATE_INSTALL && settled(4));
    CHECK(found());
    SDL_SetAtomicInt(&gate, 1);
    CHECK(nw_appupdate_poll(true, true) == NW_APPUPDATE_LOAD && until(begun, 4));
    room = 0;
    SDL_SetAtomicInt(&offline, 1);
    SDL_SetAtomicInt(&gate, 0);
    CHECK(ended() == NW_APPUPDATE_NO_SPACE);
    SDL_SetAtomicInt(&offline, 0);
    SDL_free(path);
}

static void test_folder(void)
{
    char *path = NULL;
    CHECK(SDL_asprintf(&path, "%scopy", stage) >= 0);
    make("v9.9.9", APK);
    CHECK(nw_appupdate_folder(release, APK, path, sizeof(apk), NULL, NULL));
    CHECK(!nw_appupdate_folder(release, APK, path, sizeof(apk) - 1, NULL, NULL));
    CHECK(!nw_appupdate_folder(release, "missing", path, sizeof(apk), NULL, NULL));
    SDL_free(path);
}

int main(int argc, char **argv)
{
    uint8_t seed[32] = { 3 };
    if (argc != 2 || SDL_asprintf(&release, "%s/release/", argv[1]) < 0 ||
        SDL_asprintf(&stage, "%s/stage/", argv[1]) < 0) {
        return 2;
    }
    nw_paths_remove_tree(argv[1]);
    crypto_ed25519_key_pair(secret, key[0], seed);
    for (size_t i = 0; i < sizeof(apk); i++) {
        apk[i] = (uint8_t)(i * 7);
    }
    test_asset();
    test_url();
    test_notice();
    test_network();
    test_silence();
    test_download();
    test_folder();
    if (failures) {
        fprintf(stderr, "%d checks failed\n", failures);
    }
    return failures != 0;
}
