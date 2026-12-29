#include "platform/android.h"

#include <SDL3/SDL.h>
#include <jni.h>

#include "platform/touch.h"
#include "port/autosave.h"

JNIEXPORT jint JNICALL Java_com_crashwoc_nuworld_NuWorldActivity_save(JNIEnv *env, jclass cls)
{
    (void)env;
    (void)cls;
    return nw_autosave_file();
}

JNIEXPORT void JNICALL Java_com_crashwoc_nuworld_NuWorldActivity_margins(JNIEnv *env, jclass cls, jint left, jint top,
                                                                         jint right, jint bottom)
{
    (void)env;
    (void)cls;
    nw_touch_set_margins(left, top, right, bottom);
}

void nw_android_vibrate(int strength, int ms)
{
    JNIEnv *env = SDL_GetAndroidJNIEnv();
    jobject activity = SDL_GetAndroidActivity();
    if (!env || !activity) {
        return;
    }
    jclass cls = (*env)->GetObjectClass(env, activity);
    jmethodID vibrate = (*env)->GetMethodID(env, cls, "vibrate", "(II)V");
    if (vibrate) {
        (*env)->CallVoidMethod(env, activity, vibrate, (jint)strength, (jint)ms);
    }
    (*env)->ExceptionClear(env);
    (*env)->DeleteLocalRef(env, cls);
    (*env)->DeleteLocalRef(env, activity);
}
