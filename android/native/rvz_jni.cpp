#include "rvz.h"
#include <jni.h>
#include <exception>
#include <string>

namespace {
struct JavaException {};
constexpr uint32_t usaRevision = 0x4eea8b72;
void fail(JNIEnv* env, const char* reason) {
    if (!env->ExceptionCheck()) {
        auto cls = env->FindClass("java/io/IOException");
        if (cls) env->ThrowNew(cls, reason);
    }
}
}

// This library is loaded by the launcher only and has no SDL or game state.
extern "C" JNIEXPORT void JNICALL
Java_org_laststory_nativeport_RvzImport_readImage(JNIEnv* env, jclass, jint fd, jstring path, jobject listener) {
    const char* staging = env->GetStringUTFChars(path, nullptr);
    if (!staging) return;
    try {
        auto cls = env->GetObjectClass(listener);
        auto method = cls ? env->GetMethodID(cls, "progress", "(JJ)V") : nullptr;
        if (cls) env->DeleteLocalRef(cls);
        if (!method) throw JavaException{};
        auto progress = [&](uint64_t done, uint64_t total) {
            env->CallVoidMethod(listener, method, static_cast<jlong>(done), static_cast<jlong>(total));
            if (env->ExceptionCheck()) throw JavaException{};
        };
        rvz::extract(fd, staging, progress, usaRevision);
    } catch (const JavaException&) {
        // Leave the existing exception pending, including user cancellation.
    } catch (const std::filesystem::filesystem_error&) {
        fail(env, "Could not create the extracted files. Check internal storage and retry.");
    } catch (const std::bad_alloc&) {
        fail(env, "Not enough memory to unpack this RVZ.");
    } catch (const std::runtime_error& e) {
        fail(env, e.what());
    } catch (...) {
        fail(env, "Cannot import this RVZ. Check that the file is complete.");
    }
    env->ReleaseStringUTFChars(path, staging);
}
