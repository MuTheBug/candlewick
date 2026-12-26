// net/http.hpp for Android: requests go through OkHttp (NativeHttp.kt), which
// uses the system's TLS, certificates, proxy settings and HTTP/2. The native
// thread starts a call, then polls it every 100 ms so a cancel flag set by
// another thread (Stop, a closing window) aborts the transfer.
#include <chrono>
#include <vector>

#include "jni_env.hpp"
#include "net/http.hpp"

namespace cw {

void httpGlobalInit() {}
void httpGlobalCleanup() {}

HttpResponse httpRequest(const std::string& method, const std::string& url, const std::vector<std::string>& headers,
                         const std::string& body, long timeoutSeconds, const std::atomic<bool>* cancel) {
    HttpResponse resp;
    JNIEnv* e = jni::env();
    const auto& r = jni::refs();
    if (!e || !r.http || !r.httpStart) {
        resp.error = "HTTP is not available (JNI not initialised)";
        return resp;
    }
    if (cancel && cancel->load()) {
        resp.error = "cancelled";
        return resp;
    }
    jobjectArray hdrs = e->NewObjectArray(static_cast<jsize>(headers.size()), r.string, nullptr);
    for (size_t i = 0; i < headers.size(); ++i) {
        jstring h = jni::jstr(e, headers[i]);
        e->SetObjectArrayElement(hdrs, static_cast<jsize>(i), h);
        e->DeleteLocalRef(h);
    }
    jstring jm = jni::jstr(e, method), ju = jni::jstr(e, url);
    jstring jb = body.empty() ? nullptr : jni::jstr(e, body);
    jlong id = e->CallStaticLongMethod(r.http, r.httpStart, jm, ju, hdrs, jb, static_cast<jint>(timeoutSeconds));
    e->DeleteLocalRef(jm);
    e->DeleteLocalRef(ju);
    if (jb) e->DeleteLocalRef(jb);
    e->DeleteLocalRef(hdrs);
    if (jni::clearException(e, "http start") || id <= 0) {
        resp.error = "could not start the request";
        return resp;
    }
    for (;;) {
        if (cancel && cancel->load()) {
            e->CallStaticVoidMethod(r.http, r.httpCancel, id);
            jni::clearException(e, "http cancel");
            resp.error = "cancelled";
            return resp;
        }
        auto res = static_cast<jobjectArray>(e->CallStaticObjectMethod(r.http, r.httpPoll, id, static_cast<jint>(100)));
        if (jni::clearException(e, "http poll")) {
            resp.error = "request failed";
            return resp;
        }
        if (!res) continue;  // still running
        auto get = [&](jsize i) {
            auto s = static_cast<jstring>(e->GetObjectArrayElement(res, i));
            std::string v = jni::str(e, s);
            if (s) e->DeleteLocalRef(s);
            return v;
        };
        std::string status = get(0);
        if (url.size() > 4 && url.compare(url.size() - 4, 4, ".zip") == 0) {
            // NativeHttp.kt sends a zip file as one character per byte.
            auto s = static_cast<jstring>(e->GetObjectArrayElement(res, 1));
            const jsize n = s ? e->GetStringLength(s) : 0;
            std::vector<jchar> u(static_cast<size_t>(n));
            if (n > 0) e->GetStringRegion(s, 0, n, u.data());
            resp.body.assign(u.begin(), u.end());
            if (s) e->DeleteLocalRef(s);
        } else {
            resp.body = get(1);
        }
        resp.error = get(2);
        resp.status = status.empty() ? 0 : std::stol(status);
        e->DeleteLocalRef(res);
        return resp;
    }
}

std::string urlEncode(const std::string& s) {
    static const char* hex = "0123456789ABCDEF";
    std::string out;
    for (unsigned char c : s) {
        if ((c >= 'A' && c <= 'Z') || (c >= 'a' && c <= 'z') || (c >= '0' && c <= '9') || c == '-' || c == '_' ||
            c == '.' || c == '~') {
            out.push_back(static_cast<char>(c));
        } else {
            out.push_back('%');
            out.push_back(hex[c >> 4]);
            out.push_back(hex[c & 15]);
        }
    }
    return out;
}

}  // namespace cw
