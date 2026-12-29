#include "platform/androidlower.h"

#include <android/native_window_jni.h>
#include <jni.h>
#include <pthread.h>

#include "gfx/lowerview.h"
#include "platform/log.h"

static pthread_mutex_t nw_android_lower_lock = PTHREAD_MUTEX_INITIALIZER;
static ANativeWindow *nw_android_lower;

JNIEXPORT void JNICALL Java_com_crashwoc_nuworld_NuWorldLower_surface(JNIEnv *env, jclass cls, jobject surface,
                                                                      jint width, jint height)
{
    ANativeWindow *window = surface ? ANativeWindow_fromSurface(env, surface) : NULL;
    (void)cls;
    pthread_mutex_lock(&nw_android_lower_lock);
    ANativeWindow *before = nw_android_lower;
    nw_android_lower = window;
    pthread_mutex_unlock(&nw_android_lower_lock);
    if (before) {
        ANativeWindow_release(before);
    }
    if (window) {
        nw_log_info(NW_LOG_GFX, "lower screen: %d x %d", (int)width, (int)height);
    }
    nw_lowerview_size(window ? width : 0, window ? height : 0);
}

static void nw_android_lower_show(void *user, const NwSoftImage *picture)
{
    ANativeWindow_Buffer to;
    (void)user;
    pthread_mutex_lock(&nw_android_lower_lock);
    if (nw_android_lower &&
        ANativeWindow_setBuffersGeometry(nw_android_lower, picture->w, picture->h, WINDOW_FORMAT_RGBX_8888) == 0 &&
        ANativeWindow_lock(nw_android_lower, &to, NULL) == 0) {
        const size_t wide = (size_t)SDL_min(picture->w, to.width) * 4;
        for (int y = 0; y < SDL_min(picture->h, to.height); y++) {
            SDL_memcpy((uint8_t *)to.bits + (size_t)y * (size_t)to.stride * 4,
                       picture->rgba + (size_t)y * (size_t)picture->w * 4, wide);
        }
        ANativeWindow_unlockAndPost(nw_android_lower);
    }
    pthread_mutex_unlock(&nw_android_lower_lock);
}

void nw_android_lower_start(void)
{
    nw_lowerview_start(nw_android_lower_show, NULL);
}
