#include "platform/androidupdate.h"

#include <jni.h>
#include <sys/statvfs.h>

#include "platform/buildid.h"
#include "platform/log.h"
#include "platform/touch.h"
#include "platform/update.h"
#include "updater/appupdate.h"

static struct {
    bool ready, off;
    char *folder;
    uint8_t key[1][32];
} nw_android_update;

static uint64_t nw_android_space(const char *dir)
{
    struct statvfs disk;
    return statvfs(dir, &disk) == 0 ? (uint64_t)disk.f_bavail * disk.f_frsize : 0;
}

static bool nw_android_key(const char *hex)
{
    for (size_t i = 0; i < sizeof(nw_android_update.key[0]); i++) {
        const char byte[3] = { hex[i * 2], hex[i * 2] ? hex[i * 2 + 1] : '\0', '\0' };
        char *end = NULL;
        nw_android_update.key[0][i] = (uint8_t)SDL_strtoul(byte, &end, 16);
        if (end != byte + 2) {
            return false;
        }
    }
    return true;
}

static char *nw_android_text(JNIEnv *env, jobjectArray list, int at)
{
    jstring text = (*env)->GetObjectArrayElement(env, list, at);
    const char *chars = text ? (*env)->GetStringUTFChars(env, text, NULL) : NULL;
    char *copy = chars ? SDL_strdup(chars) : NULL;
    if (chars) {
        (*env)->ReleaseStringUTFChars(env, text, chars);
    }
    return copy;
}

static bool nw_android_source(void)
{
    JNIEnv *env = SDL_GetAndroidJNIEnv();
    if (!env || (*env)->PushLocalFrame(env, 16) != 0) {
        return false;
    }
    jobject activity = SDL_GetAndroidActivity();
    jclass cls = activity ? (*env)->GetObjectClass(env, activity) : NULL;
    jmethodID updates = cls ? (*env)->GetMethodID(env, cls, "updates", "()[Ljava/lang/String;") : NULL;
    jobjectArray from = updates ? (*env)->CallObjectMethod(env, activity, updates) : NULL;
    const jsize count = from ? (*env)->GetArrayLength(env, from) : -1;
    if (count == 2) {
        char *key = nw_android_text(env, from, 1);
        nw_android_update.folder = key && nw_android_key(key) ? nw_android_text(env, from, 0) : NULL;
        SDL_free(key);
    }
    (*env)->ExceptionClear(env);
    (*env)->PopLocalFrame(env, NULL);
    return count == 0 || nw_android_update.folder;
}

static bool SDLCALL nw_android_returned(void *user, SDL_Event *event)
{
    (void)user;
    SDL_Time now = 0;
    if (event->type == SDL_EVENT_DID_ENTER_FOREGROUND && SDL_GetCurrentTime(&now)) {
        nw_appupdate_returned(now);
    }
    return true;
}

static bool nw_android_update_start(void)
{
    char *dir = NULL;
    const char *cache = SDL_GetAndroidCachePath();
    NwAppUpdateConfig config = { .version = nw_build_version, .space = nw_android_space };
    if (!cache || !nw_android_source() || SDL_asprintf(&dir, "%s/update/", cache) < 0) {
        return false;
    }
    config.dir = dir;
    if (nw_android_update.folder) {
        config.fetch = nw_appupdate_folder;
        config.fetch_user = nw_android_update.folder;
        config.keys = nw_android_update.key;
        config.key_count = 1;
    }
    const bool ok = nw_appupdate_start(&config) && SDL_AddEventWatch(nw_android_returned, NULL);
    if (!ok) {
        nw_log_warn(NW_LOG_NET, "update: %s", SDL_GetError());
    }
    SDL_free(dir);
    return ok;
}

void nw_android_update_enable(bool on)
{
    SDL_Time now = 0;
    if (!nw_android_update.ready && !nw_android_update.off && on) {
        nw_android_update.ready = nw_android_update_start();
        nw_android_update.off = !nw_android_update.ready;
    }
    if (nw_android_update.ready && SDL_GetCurrentTime(&now)) {
        nw_appupdate_enable(on, now);
    }
}

static bool nw_android_ask(const char *question)
{
    JNIEnv *env = SDL_GetAndroidJNIEnv();
    if (!env || (*env)->PushLocalFrame(env, 16) != 0) {
        return false;
    }
    jobject activity = SDL_GetAndroidActivity();
    jclass cls = activity ? (*env)->GetObjectClass(env, activity) : NULL;
    jmethodID method = cls ? (*env)->GetMethodID(env, cls, question, "()Z") : NULL;
    const bool yes = method && (*env)->CallBooleanMethod(env, activity, method) && !(*env)->ExceptionCheck(env);
    (*env)->ExceptionClear(env);
    (*env)->PopLocalFrame(env, NULL);
    return yes;
}

bool nw_android_update_trusted(void)
{
    return nw_android_ask("trusted");
}

bool nw_android_update_trust(void)
{
    return nw_android_ask("trust");
}

void nw_android_update_frame(bool title, void (*keep)(void *user), void *user)
{
    static const NwUpdateNotice notices[] = { [NW_APPUPDATE_OUT] = NW_UPDATE_OUT,
                                              [NW_APPUPDATE_LOAD] = NW_UPDATE_LOADS,
                                              [NW_APPUPDATE_INSTALL] = NW_UPDATE_OUT,
                                              [NW_APPUPDATE_FAILS] = NW_UPDATE_FAILS,
                                              [NW_APPUPDATE_NO_SPACE] = NW_UPDATE_FULL };
    if (!nw_android_update.ready) {
        return;
    }
    const NwAppUpdateStep step = nw_appupdate_poll(title, nw_update_asked());
    if (step == NW_APPUPDATE_INSTALL) {
        nw_log_info(NW_LOG_NET, "update: Android installs %s", nw_appupdate_version());
        keep(user);
        if (!nw_android_ask("install")) {
            nw_log_warn(NW_LOG_NET, "update: Android has no installer");
            nw_appupdate_fail();
        }
    }
    nw_update_show(&(NwUpdateState){ .notice = notices[step], .percent = nw_appupdate_percent(),
                                     .tap = nw_touch_shown() });
}
