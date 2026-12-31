// Streaming xdelta3 decoder for Android's document picker. Only the base game
// needs random access. Keep JNI I/O cancellable and propagate Java exceptions.
#include <jni.h>
#include <pthread.h>
#include "xdelta3.h"
#include "xz.h"

static pthread_once_t init_crc = PTHREAD_ONCE_INIT;

static void *bounded_alloc(void *context, size_t count, usize_t size) {
    (void)context;
    if (!size || count > (64U << 20) / size) return NULL;
    return malloc(count * size);
}

JNIEXPORT jboolean JNICALL
Java_org_laststory_nativeport_UndubDelta_decode(JNIEnv *env, jobject self,
                                               jlong length, jbyteArray bytes) {
    jclass cls = (*env)->GetObjectClass(env, self);
    if (!cls) return JNI_FALSE;
    jmethodID read = (*env)->GetMethodID(env, cls, "read", "(J)I");
    if (!read) return JNI_FALSE;
    jmethodID write = (*env)->GetMethodID(env, cls, "write", "(I)V");
    if (!write) return JNI_FALSE;
    const jsize block = (*env)->GetArrayLength(env, bytes);
    if (length <= 0 || block != (256 << 10)) return JNI_FALSE;

    pthread_once(&init_crc, xz_crc32_init);
    xd3_config config;
    xd3_init_config(&config, 0);
    config.alloc = bounded_alloc;
    xd3_stream stream = {0};
    xd3_source source = {0};
    source.blksize = block;
    source.name = "original";
    uint8_t *buffers = malloc(2U * block);
    jboolean complete = JNI_FALSE;
    if (!buffers || xd3_config_stream(&stream, &config) ||
            xd3_set_source_and_size(&stream, &source, length)) goto done;

    for (;;) {
        int state = xd3_decode_input(&stream);
        if (state == XD3_INPUT || state == XD3_GETSRCBLK) {
            jlong offset = -1;
            if (state == XD3_GETSRCBLK) {
                if (source.getblkno > (xoff_t)(length - 1) / block) break;
                offset = (jlong)source.getblkno * block;
            }
            jint n = (*env)->CallIntMethod(env, self, read, offset);
            if ((*env)->ExceptionCheck(env)) break;
            if (n == -1 && state == XD3_INPUT) {
                complete = stream.total_out > 0 && !xd3_close_stream(&stream);
                break;
            }
            if (n <= 0 || n > block) break;
            uint8_t *data = buffers + (state == XD3_INPUT ? 0 : block);
            (*env)->GetByteArrayRegion(env, bytes, 0, n, (jbyte *)data);
            if ((*env)->ExceptionCheck(env)) break;
            if (state == XD3_INPUT) {
                xd3_avail_input(&stream, data, n);
            } else {
                source.curblkno = source.getblkno;
                source.curblk = data;
                source.onblk = n;
            }
        } else if (state == XD3_OUTPUT) {
            for (usize_t pos = 0; pos < stream.avail_out;) {
                usize_t left = stream.avail_out - pos;
                jint n = left > (usize_t)block ? block : (jint)left;
                (*env)->SetByteArrayRegion(env, bytes, 0, n, (jbyte *)(stream.next_out + pos));
                if ((*env)->ExceptionCheck(env)) goto done;
                (*env)->CallVoidMethod(env, self, write, n);
                if ((*env)->ExceptionCheck(env)) goto done;
                pos += n;
            }
            xd3_consume_output(&stream);
        } else if (state != XD3_GOTHEADER && state != XD3_WINSTART && state != XD3_WINFINISH) {
            break;
        }
    }
done:
    xd3_free_stream(&stream);
    free(buffers);
    return complete;
}
