// JNI entry points of com.candlewick.app.core.Native.
#include <jni.h>

#include "engine/engine.hpp"
#include "jni_env.hpp"

namespace cw {
void androidWsEvent(int64_t id, int kind, const std::string& text);
}

extern "C" {

JNIEXPORT jint JNICALL JNI_OnLoad(JavaVM* vm, void*) {
    JNIEnv* env = nullptr;
    if (vm->GetEnv(reinterpret_cast<void**>(&env), JNI_VERSION_1_6) != JNI_OK) return JNI_ERR;
    cw::jni::onLoad(vm, env);
    return JNI_VERSION_1_6;
}

JNIEXPORT void JNICALL Java_com_candlewick_app_core_Native_init(JNIEnv* env, jclass, jstring filesDir) {
    cw::Engine::get().init(cw::jni::str(env, filesDir));
}

// Saves everything and stops the engine (before the app restarts to run on a VPS).
JNIEXPORT void JNICALL Java_com_candlewick_app_core_Native_shutdown(JNIEnv*, jclass) { cw::Engine::get().shutdown(); }

JNIEXPORT jstring JNICALL Java_com_candlewick_app_core_Native_call(JNIEnv* env, jclass, jstring request) {
    std::string req = cw::jni::str(env, request);
    return cw::jni::jstr(env, cw::Engine::get().call(req));
}

JNIEXPORT jlong JNICALL Java_com_candlewick_app_core_Native_chartVersion(JNIEnv*, jclass) {
    return static_cast<jlong>(cw::Engine::get().chartVersion());
}

// Returns {header JSON, double[] data}.
JNIEXPORT jobjectArray JNICALL Java_com_candlewick_app_core_Native_chartFrame(JNIEnv* env, jclass) {
    cw::ChartFrame f = cw::Engine::get().chartFrame();
    jclass objCls = env->FindClass("java/lang/Object");
    jobjectArray out = env->NewObjectArray(2, objCls, nullptr);
    jstring h = cw::jni::jstr(env, f.header);
    jdoubleArray d = env->NewDoubleArray(static_cast<jsize>(f.data.size()));
    if (!f.data.empty()) env->SetDoubleArrayRegion(d, 0, static_cast<jsize>(f.data.size()), f.data.data());
    env->SetObjectArrayElement(out, 0, h);
    env->SetObjectArrayElement(out, 1, d);
    env->DeleteLocalRef(h);
    env->DeleteLocalRef(d);
    env->DeleteLocalRef(objCls);
    return out;
}

JNIEXPORT void JNICALL Java_com_candlewick_app_core_Native_wsEvent(JNIEnv* env, jclass, jlong id, jint kind, jstring text) {
    cw::androidWsEvent(static_cast<int64_t>(id), static_cast<int>(kind), cw::jni::str(env, text));
}

}  // extern "C"
