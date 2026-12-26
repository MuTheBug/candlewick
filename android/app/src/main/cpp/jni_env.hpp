// JNI plumbing shared by the Android transports and the bridge: the JavaVM,
// a JNIEnv for any native thread (attached on first use, detached when the
// thread ends) and the Kotlin classes looked up once at load time (worker
// threads cannot find app classes with FindClass).
#pragma once

#include <jni.h>

#include <string>

namespace cw::jni {

void onLoad(JavaVM* vm, JNIEnv* env);
JNIEnv* env();

struct Refs {
    jclass http = nullptr;     // com.candlewick.app.core.NativeHttp
    jmethodID httpStart = nullptr, httpPoll = nullptr, httpCancel = nullptr;
    jclass ws = nullptr;       // com.candlewick.app.core.NativeWs
    jmethodID wsOpen = nullptr, wsSend = nullptr, wsClose = nullptr;
    jclass string = nullptr;
};
const Refs& refs();

std::string str(JNIEnv* e, jstring s);
jstring jstr(JNIEnv* e, const std::string& s);
// Clears and logs a pending Java exception; true if there was one.
bool clearException(JNIEnv* e, const char* where);

}  // namespace cw::jni
