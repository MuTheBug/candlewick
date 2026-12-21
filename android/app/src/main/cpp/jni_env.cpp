#include "jni_env.hpp"

#include <android/log.h>

#include <string>

namespace cw::jni {

namespace {
JavaVM* g_vm = nullptr;
Refs g_refs;

// Detaches the thread from the VM when it exits (only threads we attached).
struct ThreadAttach {
    JNIEnv* env = nullptr;
    bool attached = false;
    ~ThreadAttach() {
        if (attached && g_vm) g_vm->DetachCurrentThread();
    }
};
thread_local ThreadAttach t_attach;

jclass globalClass(JNIEnv* e, const char* name) {
    jclass local = e->FindClass(name);
    if (!local) {
        clearException(e, name);
        return nullptr;
    }
    auto g = static_cast<jclass>(e->NewGlobalRef(local));
    e->DeleteLocalRef(local);
    return g;
}
}  // namespace

void onLoad(JavaVM* vm, JNIEnv* e) {
    g_vm = vm;
    g_refs.string = globalClass(e, "java/lang/String");
    g_refs.http = globalClass(e, "com/candlewick/app/core/NativeHttp");
    if (g_refs.http) {
        g_refs.httpStart = e->GetStaticMethodID(g_refs.http, "start",
                                                "(Ljava/lang/String;Ljava/lang/String;[Ljava/lang/String;Ljava/lang/String;I)J");
        g_refs.httpPoll = e->GetStaticMethodID(g_refs.http, "poll", "(JI)[Ljava/lang/String;");
        g_refs.httpCancel = e->GetStaticMethodID(g_refs.http, "cancel", "(J)V");
    }
    g_refs.ws = globalClass(e, "com/candlewick/app/core/NativeWs");
    if (g_refs.ws) {
        g_refs.wsOpen = e->GetStaticMethodID(g_refs.ws, "open", "(JLjava/lang/String;)V");
        g_refs.wsSend = e->GetStaticMethodID(g_refs.ws, "send", "(JLjava/lang/String;)Z");
        g_refs.wsClose = e->GetStaticMethodID(g_refs.ws, "close", "(J)V");
    }
    clearException(e, "onLoad");
}

JNIEnv* env() {
    if (t_attach.env) return t_attach.env;
    if (!g_vm) return nullptr;
    JNIEnv* e = nullptr;
    if (g_vm->GetEnv(reinterpret_cast<void**>(&e), JNI_VERSION_1_6) == JNI_OK) {
        t_attach.env = e;  // a Java thread: never detach it
        return e;
    }
    static char threadName[] = "candlewick-native";
    JavaVMAttachArgs args{JNI_VERSION_1_6, threadName, nullptr};
#ifdef __ANDROID__
    if (g_vm->AttachCurrentThread(&e, &args) != JNI_OK) return nullptr;
#else  // the desktop JDK's jni.h (used to test this code on the JVM) takes void**
    if (g_vm->AttachCurrentThread(reinterpret_cast<void**>(&e), &args) != JNI_OK) return nullptr;
#endif
    t_attach.env = e;
    t_attach.attached = true;
    return e;
}

const Refs& refs() { return g_refs; }

// GetStringUTFChars gives "modified UTF-8" (emoji as two 3-byte halves), which
// JSON parsers reject; convert from UTF-16 to standard UTF-8 instead.
std::string str(JNIEnv* e, jstring s) {
    if (!s) return {};
    const jsize n = e->GetStringLength(s);
    const jchar* u = e->GetStringChars(s, nullptr);
    if (!u) return {};
    std::string out;
    out.reserve(static_cast<size_t>(n) + 16);
    for (jsize i = 0; i < n; ++i) {
        char32_t cp = u[i];
        if (cp >= 0xD800 && cp <= 0xDBFF && i + 1 < n && u[i + 1] >= 0xDC00 && u[i + 1] <= 0xDFFF) {
            cp = 0x10000 + ((cp - 0xD800) << 10) + (u[i + 1] - 0xDC00);
            ++i;
        } else if (cp >= 0xD800 && cp <= 0xDFFF) {
            cp = 0xFFFD;  // lone surrogate
        }
        if (cp < 0x80) {
            out.push_back(static_cast<char>(cp));
        } else if (cp < 0x800) {
            out.push_back(static_cast<char>(0xC0 | (cp >> 6)));
            out.push_back(static_cast<char>(0x80 | (cp & 0x3F)));
        } else if (cp < 0x10000) {
            out.push_back(static_cast<char>(0xE0 | (cp >> 12)));
            out.push_back(static_cast<char>(0x80 | ((cp >> 6) & 0x3F)));
            out.push_back(static_cast<char>(0x80 | (cp & 0x3F)));
        } else {
            out.push_back(static_cast<char>(0xF0 | (cp >> 18)));
            out.push_back(static_cast<char>(0x80 | ((cp >> 12) & 0x3F)));
            out.push_back(static_cast<char>(0x80 | ((cp >> 6) & 0x3F)));
            out.push_back(static_cast<char>(0x80 | (cp & 0x3F)));
        }
    }
    e->ReleaseStringChars(s, u);
    return out;
}

// NewStringUTF expects "modified UTF-8"; build the string from UTF-16 so any
// valid UTF-8 (emoji in news titles, AI answers) arrives intact.
jstring jstr(JNIEnv* e, const std::string& s) {
    std::u16string u;
    u.reserve(s.size());
    for (size_t i = 0; i < s.size();) {
        unsigned char c = static_cast<unsigned char>(s[i]);
        char32_t cp = 0xFFFD;
        size_t len = 1;
        if (c < 0x80) {
            cp = c;
        } else if ((c >> 5) == 0x6 && i + 1 < s.size()) {
            cp = ((c & 0x1F) << 6) | (s[i + 1] & 0x3F);
            len = 2;
        } else if ((c >> 4) == 0xE && i + 2 < s.size()) {
            cp = ((c & 0x0F) << 12) | ((s[i + 1] & 0x3F) << 6) | (s[i + 2] & 0x3F);
            len = 3;
        } else if ((c >> 3) == 0x1E && i + 3 < s.size()) {
            cp = ((c & 0x07) << 18) | ((s[i + 1] & 0x3F) << 12) | ((s[i + 2] & 0x3F) << 6) | (s[i + 3] & 0x3F);
            len = 4;
        }
        i += len;
        if (cp >= 0x10000) {
            cp -= 0x10000;
            u.push_back(static_cast<char16_t>(0xD800 + (cp >> 10)));
            u.push_back(static_cast<char16_t>(0xDC00 + (cp & 0x3FF)));
        } else {
            u.push_back(static_cast<char16_t>(cp));
        }
    }
    return e->NewString(reinterpret_cast<const jchar*>(u.data()), static_cast<jsize>(u.size()));
}

bool clearException(JNIEnv* e, const char* where) {
    if (!e->ExceptionCheck()) return false;
    e->ExceptionDescribe();
    e->ExceptionClear();
    __android_log_print(ANDROID_LOG_WARN, "candlewick", "Java exception in %s", where);
    return true;
}

}  // namespace cw::jni
