#include <stdio.h>

#include <SDL3/SDL.h>

#include "platform/launcher.h"
#include "platform/update.h"

static int failures;

#define CHECK(cond) \
    do { \
        if (!(cond)) { \
            fprintf(stderr, "%s:%d: CHECK(%s) failed\n", __FILE__, __LINE__, #cond); \
            failures++; \
        } \
    } while (0)

static int order(const char *a, const char *b)
{
    int o = 99;
    return nw_update_compare(a, b, &o) ? o : 99;
}

static bool same(char *got, const char *want)
{
    bool ok = got && want ? SDL_strcmp(got, want) == 0 : !got && !want;
    SDL_free(got);
    return ok;
}

static bool shown(NwUpdateNotice notice, int percent, bool tap)
{
    nw_update_show(&(NwUpdateState){ .notice = notice, .percent = percent, .tap = tap });
    const NwUpdateState s = nw_update_shown();
    return s.notice == notice && s.percent == percent && s.tap == tap;
}

int main(void)
{
    char tag[32];
    CHECK(nw_update_shown().notice == NW_UPDATE_QUIET);
    CHECK(shown(NW_UPDATE_LOADS, 100, true) && shown(NW_UPDATE_FULL, 7, false) && shown(NW_UPDATE_OUT, 0, true));
    CHECK(!nw_update_asked());
    nw_update_ask();
    CHECK(!nw_update_poll(NULL) && nw_update_asked() && !nw_update_asked());
    nw_update_install();
    CHECK(!nw_update_asked());
    CHECK(nw_update_tag("{\"url\":\"x\",\"tag_name\":\"v0.8.0\",\"name\":\"v0.8.0\"}", tag, sizeof(tag)) &&
          SDL_strcmp(tag, "v0.8.0") == 0);
    CHECK(nw_update_tag("{\n  \"tag_name\": \"1.2\",\n  \"body\": \"\"\n}", tag, sizeof(tag)) &&
          SDL_strcmp(tag, "1.2") == 0);
    CHECK(!nw_update_tag("{\"tag_name\":\"build-20261112\"}", tag, sizeof(tag)));
    CHECK(!nw_update_tag("{\"tag_name\":\"v0.8.0/../x\"}", tag, sizeof(tag)));
    CHECK(!nw_update_tag("{\"tag_name\":\"v0.8.0", tag, sizeof(tag)));
    CHECK(!nw_update_tag("{\"tag_name\":\"v0.8.0\"}", tag, 4));
    CHECK(!nw_update_tag("{\"name\":\"v0.8.0\"}", tag, sizeof(tag)));

    CHECK(order("v0.8.0", "0.7.0") > 0);
    CHECK(order("0.7.0", "v0.7.0") == 0);
    CHECK(order("0.7.0", "0.8.0") < 0);
    CHECK(order("0.7.10", "0.7.9") > 0);
    CHECK(order("1", "0.9.9") > 0);
    CHECK(order("1.0", "1.0.0") == 0);
    CHECK(order("0.7.0-beta", "0.7.0") == 99);
    CHECK(order("1.2.3.4", "1.2.3") == 99);
    CHECK(order("", "1") == 99);
    CHECK(order("v", "1") == 99);

    CHECK(same(nw_update_app_of("/Applications/NuWorld.app/Contents/MacOS/NuWorld"), "/Applications/NuWorld.app/"));
    CHECK(same(nw_update_app_of("/w/build/release/NuWorld"), NULL));
    CHECK(same(nw_update_app_of("/w/Contents/MacOS/NuWorld"), NULL));
    CHECK(same(nw_update_app_of("/w/.app/Contents/MacOS/NuWorld"), NULL));
    CHECK(same(nw_update_app_of("Contents/MacOS/NuWorld"), NULL));
    CHECK(same(nw_update_app_of("NuWorld"), NULL));
    CHECK(nw_update_must_move("/private/var/folders/x/T/AppTranslocation/0A1B/d/NuWorld.app/"));
    CHECK(nw_update_must_move("/Volumes/NuWorld/NuWorld.app/"));
    CHECK(!nw_update_must_move("/Applications/NuWorld.app/"));
    CHECK(!nw_update_must_move("/Volumes/Games/nuworld/"));
    CHECK(same(nw_update_stage("/games/nuworld/"), "/games/nuworld/.update"));
    CHECK(same(nw_update_stage("/Applications/NuWorld.app/"), "/Applications/.NuWorld.app.update"));

    CHECK(SDL_unsetenv_unsafe("RECOMPLAUNCHER") == 0 && !nw_launcher_on());
    CHECK(SDL_setenv_unsafe("RECOMPLAUNCHER", "1", 1) == 0 && nw_launcher_on());

    if (failures) {
        fprintf(stderr, "%d failure(s)\n", failures);
        return 1;
    }
    printf("update: ok\n");
    return 0;
}
