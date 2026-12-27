// The Last Story on Android: phone check (phase 1 of docs/android.md).
// Answers the questions the port depends on, on the player's real phone:
//   1. may the app start a program it ships (the compiler), and load a library it wrote (the game)?
//   2. does the 4 GB memory reservation the port uses (wiikit/runtime/mem.cpp) work?
//   3. what do OpenGL ES and Vulkan offer on this graphics chip?
//   4. how fast is each kind of processor core, and does the fast one hold its speed when warm?
#define _GNU_SOURCE
#include <android/dlext.h>
#include <dlfcn.h>
#include <errno.h>
#include <fcntl.h>
#include <jni.h>
#include <sched.h>
#include <spawn.h>
#include <stdarg.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/mman.h>
#include <sys/stat.h>
#include <sys/syscall.h>
#include <sys/wait.h>
#include <time.h>
#include <unistd.h>

#include <EGL/egl.h>
#include <GLES3/gl32.h>
#define VK_NO_PROTOTYPES
#include <vulkan/vulkan.h>

extern char** environ;

// ---- report text -------------------------------------------------------------------------
static char* g_out;
static size_t g_len, g_cap;
static void out(const char* fmt, ...) {
    char buf[4096];
    va_list ap;
    va_start(ap, fmt);
    int n = vsnprintf(buf, sizeof buf, fmt, ap);
    va_end(ap);
    if (n < 0) return;
    if ((size_t)n >= sizeof buf) n = sizeof buf - 1;
    if (g_len + n + 1 > g_cap) {
        g_cap = (g_len + n + 1) * 2;
        g_out = realloc(g_out, g_cap);
    }
    memcpy(g_out + g_len, buf, n + 1);
    g_len += n;
}
static jstring take(JNIEnv* env) {
    jstring s = (*env)->NewStringUTF(env, g_out ? g_out : "");
    free(g_out);
    g_out = NULL;
    g_len = g_cap = 0;
    return s;
}
static double now_s(void) {
    struct timespec t;
    clock_gettime(CLOCK_MONOTONIC, &t);
    return t.tv_sec + t.tv_nsec * 1e-9;
}

static int copy_file(const char* from, const char* to, mode_t mode) {
    int in = open(from, O_RDONLY);
    if (in < 0) return -errno;
    int o = open(to, O_WRONLY | O_CREAT | O_TRUNC, mode);
    if (o < 0) { int e = errno; close(in); return -e; }
    char buf[65536];
    ssize_t n;
    while ((n = read(in, buf, sizeof buf)) > 0) if (write(o, buf, n) != n) break;
    close(in);
    close(o);
    chmod(to, mode);
    return 0;
}

// ---- 1. running a shipped program, loading a written library ------------------------------
static void spawn_test(const char* label, const char* path) {
    int fds[2];
    if (pipe(fds)) { out("%s: FAIL (pipe: %s)\n", label, strerror(errno)); return; }
    posix_spawn_file_actions_t fa;
    posix_spawn_file_actions_init(&fa);
    posix_spawn_file_actions_adddup2(&fa, fds[1], 1);
    posix_spawn_file_actions_addclose(&fa, fds[0]);
    char* argv[] = {(char*)path, "one", "two", NULL};
    pid_t pid;
    int rc = posix_spawn(&pid, path, &fa, NULL, argv, environ);
    posix_spawn_file_actions_destroy(&fa);
    close(fds[1]);
    if (rc) { out("%s: FAIL (%s)\n", label, strerror(rc)); close(fds[0]); return; }
    char buf[256] = {0};
    ssize_t n = read(fds[0], buf, sizeof buf - 1);
    close(fds[0]);
    int status = 0;
    waitpid(pid, &status, 0);
    if (n > 0 && buf[n - 1] == '\n') buf[n - 1] = 0;
    if (WIFEXITED(status) && WEXITSTATUS(status) == 7)
        out("%s: PASS (\"%s\")\n", label, buf);
    else if (WIFEXITED(status) && WEXITSTATUS(status) == 127)
        out("%s: FAIL (refused, exit 127)\n", label);
    else
        out("%s: FAIL (status %d, \"%s\")\n", label, status, buf);
}

static void call_plugin(const char* label, void* h) {
    if (!h) { out("%s: FAIL (%s)\n", label, dlerror()); return; }
    int (*add)(int, int) = (int (*)(int, int))dlsym(h, "probe_plugin_add");
    if (!add) { out("%s: FAIL (no symbol)\n", label); return; }
    int r = add(2, 3);
    out("%s: %s (2+3+1000 = %d)\n", label, r == 1005 ? "PASS" : "FAIL", r);
}

static void code_tests(const char* libdir, const char* files) {
    char exe[512], copy[512], plug[512], pcopy[512];
    snprintf(exe, sizeof exe, "%s/libprobeexe.so", libdir);
    snprintf(copy, sizeof copy, "%s/probeexe", files);
    snprintf(plug, sizeof plug, "%s/libprobeplugin.so", libdir);
    snprintf(pcopy, sizeof pcopy, "%s/game-test.so", files);

    out("\n== Running and loading code ==\n");
    spawn_test("Start a program shipped in the app (the compiler)", exe);
    int rc = copy_file(exe, copy, 0755);
    if (rc) out("Copy program to app storage: FAIL (%s)\n", strerror(-rc));
    else spawn_test("Start a program from app storage (expected to fail)", copy);

    rc = copy_file(plug, pcopy, 0644);
    if (rc) { out("Copy library to app storage: FAIL (%s)\n", strerror(-rc)); return; }
    call_plugin("Load a library the app wrote (the game)", dlopen(pcopy, RTLD_NOW | RTLD_LOCAL));

    // Fallback 1: the same bytes through an anonymous memory file.
    int mfd = (int)syscall(__NR_memfd_create, "game", 0);
    if (mfd < 0) out("Load a library from memory: FAIL (memfd: %s)\n", strerror(errno));
    else {
        int in = open(pcopy, O_RDONLY);
        char buf[65536];
        ssize_t n;
        while (in >= 0 && (n = read(in, buf, sizeof buf)) > 0) write(mfd, buf, n);
        if (in >= 0) close(in);
        android_dlextinfo info = {0};
        info.flags = ANDROID_DLEXT_USE_LIBRARY_FD;
        info.library_fd = mfd;
        call_plugin("Load a library from memory", android_dlopen_ext("game-memfd.so", RTLD_NOW, &info));
        close(mfd);
    }

    // Fallback 2: code placed in memory by the app itself (how a JIT works).
    static const uint32_t code[] = {0x52800540u /* mov w0,#42 */, 0xd65f03c0u /* ret */};
    void* p = mmap(NULL, 4096, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANONYMOUS, -1, 0);
    if (p == MAP_FAILED) out("Run code made in memory: FAIL (mmap)\n");
    else {
        memcpy(p, code, sizeof code);
        if (mprotect(p, 4096, PROT_READ | PROT_EXEC)) out("Run code made in memory: FAIL (%s)\n", strerror(errno));
        else {
            __builtin___clear_cache((char*)p, (char*)p + sizeof code);
            int r = ((int (*)(void))p)();
            out("Run code made in memory: %s (%d)\n", r == 42 ? "PASS" : "FAIL", r);
        }
        munmap(p, 4096);
    }
}

// ---- 2. memory -------------------------------------------------------------------------------
static void memory_tests(const char* files) {
    out("\n== Memory ==\n");
    out("Page size: %ld bytes\n", sysconf(_SC_PAGESIZE));
    const size_t span = (size_t)1 << 32;
    uint8_t* base = mmap(NULL, span, PROT_NONE, MAP_PRIVATE | MAP_ANONYMOUS | MAP_NORESERVE, -1, 0);
    if (base == MAP_FAILED) { out("Reserve 4 GB for the Wii's memory: FAIL (%s)\n", strerror(errno)); return; }
    int ok = !mprotect(base + 0x80000000u, 0x01800000u, PROT_READ | PROT_WRITE) &&
             !mprotect(base + 0x90000000u, 0x04000000u, PROT_READ | PROT_WRITE) &&
             !mprotect(base + 0xE0000000u, 0x4000u, PROT_READ | PROT_WRITE);
    if (ok) {
        memset(base + 0x80000000u, 0x5a, 0x01800000u);
        memset(base + 0x90000000u, 0xa5, 0x04000000u);
    }
    out("Reserve 4 GB for the Wii's memory: %s\n", ok ? "PASS" : "FAIL");
    munmap(base, span);
    (void)files;
}

// ---- 3. graphics -----------------------------------------------------------------------------
static int has_ext(const char* list, const char* name) {
    size_t n = strlen(name);
    for (const char* p = list; p && (p = strstr(p, name)); p += n)
        if ((p == list || p[-1] == ' ') && (p[n] == ' ' || p[n] == 0)) return 1;
    return 0;
}

static void gles_tests(void) {
    out("\n== OpenGL ES ==\n");
    EGLDisplay d = eglGetDisplay(EGL_DEFAULT_DISPLAY);
    if (!eglInitialize(d, NULL, NULL)) { out("EGL: FAIL\n"); return; }
    const EGLint cfg_attr[] = {EGL_RENDERABLE_TYPE, EGL_OPENGL_ES3_BIT, EGL_SURFACE_TYPE, EGL_PBUFFER_BIT,
                               EGL_RED_SIZE, 8, EGL_GREEN_SIZE, 8, EGL_BLUE_SIZE, 8, EGL_NONE};
    EGLConfig cfg;
    EGLint n = 0;
    if (!eglChooseConfig(d, cfg_attr, &cfg, 1, &n) || n < 1) { out("EGL config: FAIL\n"); return; }
    const EGLint pb[] = {EGL_WIDTH, 16, EGL_HEIGHT, 16, EGL_NONE};
    EGLSurface s = eglCreatePbufferSurface(d, cfg, pb);
    const EGLint ctx_attr[] = {EGL_CONTEXT_MAJOR_VERSION, 3, EGL_CONTEXT_MINOR_VERSION, 2, EGL_NONE};
    EGLContext c = eglCreateContext(d, cfg, EGL_NO_CONTEXT, ctx_attr);
    if (c == EGL_NO_CONTEXT) { out("OpenGL ES 3.2 context: FAIL\n"); eglTerminate(d); return; }
    eglMakeCurrent(d, s, s, c);
    out("Version: %s\n", glGetString(GL_VERSION));
    out("Chip: %s (%s)\n", glGetString(GL_RENDERER), glGetString(GL_VENDOR));
    out("Shaders: %s\n", glGetString(GL_SHADING_LANGUAGE_VERSION));
    GLint ni = 0;
    glGetIntegerv(GL_NUM_EXTENSIONS, &ni);
    size_t cap = 1;
    for (GLint i = 0; i < ni; i++) cap += strlen((const char*)glGetStringi(GL_EXTENSIONS, i)) + 1;
    char* all = calloc(1, cap);
    for (GLint i = 0; i < ni; i++) {
        if (i) strcat(all, " ");
        strcat(all, (const char*)glGetStringi(GL_EXTENSIONS, i));
    }
    static const struct { const char* ext; const char* why; } want[] = {
        {"GL_EXT_blend_func_extended", "dual-source blending (the Wii's alpha blend)"},
        {"GL_EXT_clip_control", "clip control (the Wii's depth range)"},
        {"GL_EXT_buffer_storage", "persistent buffers (fast uploads)"},
        {"GL_EXT_shader_framebuffer_fetch", "framebuffer fetch (logic operations in shaders)"},
        {"GL_ARM_shader_framebuffer_fetch", "ARM framebuffer fetch"},
        {"GL_EXT_shader_framebuffer_fetch_non_coherent", "framebuffer fetch, non-coherent"},
        {"GL_EXT_depth_clamp", "depth clamp"},
        {"GL_EXT_texture_compression_s3tc", "S3TC textures (the Wii's CMPR)"},
        {"GL_EXT_texture_compression_bptc", "BC7 textures (HD packs)"},
        {"GL_KHR_texture_compression_astc_ldr", "ASTC textures"},
        {"GL_EXT_texture_border_clamp", "texture border clamp"},
        {"GL_EXT_multi_draw_indirect", "multi-draw indirect"},
        {"GL_EXT_disjoint_timer_query", "GPU timers (for the log)"},
        {"GL_OES_get_program_binary", "saved shaders"},
    };
    for (size_t i = 0; i < sizeof want / sizeof want[0]; i++)
        out("  %-3s %s: %s\n", has_ext(all, want[i].ext) ? "yes" : "no", want[i].ext, want[i].why);
    GLint v = 0;
    glGetIntegerv(GL_MAX_TEXTURE_SIZE, &v);
    out("Largest texture: %d\n", v);
    GLint nb = 0;
    glGetIntegerv(GL_NUM_PROGRAM_BINARY_FORMATS, &nb);
    out("Saved shader formats: %d\n", nb);
    out("All extensions (%d): %s\n", ni, all);
    free(all);
    eglMakeCurrent(d, EGL_NO_SURFACE, EGL_NO_SURFACE, EGL_NO_CONTEXT);
    eglDestroyContext(d, c);
    eglDestroySurface(d, s);
    eglTerminate(d);
}

static void vulkan_tests(void) {
    out("\n== Vulkan ==\n");
    void* lib = dlopen("libvulkan.so", RTLD_NOW);
    if (!lib) { out("Vulkan: FAIL (no libvulkan)\n"); return; }
    PFN_vkGetInstanceProcAddr gipa = (PFN_vkGetInstanceProcAddr)dlsym(lib, "vkGetInstanceProcAddr");
    PFN_vkCreateInstance create = (PFN_vkCreateInstance)gipa(NULL, "vkCreateInstance");
    VkApplicationInfo app = {VK_STRUCTURE_TYPE_APPLICATION_INFO};
    app.apiVersion = VK_API_VERSION_1_1;
    app.pApplicationName = "laststory-probe";
    VkInstanceCreateInfo ci = {VK_STRUCTURE_TYPE_INSTANCE_CREATE_INFO};
    ci.pApplicationInfo = &app;
    VkInstance inst;
    if (create(&ci, NULL, &inst) != VK_SUCCESS) { out("Vulkan instance: FAIL\n"); return; }
#define IP(name) PFN_##name name = (PFN_##name)gipa(inst, #name)
    IP(vkEnumeratePhysicalDevices);
    IP(vkGetPhysicalDeviceProperties);
    IP(vkGetPhysicalDeviceFeatures);
    IP(vkGetPhysicalDeviceMemoryProperties);
    IP(vkEnumerateDeviceExtensionProperties);
    IP(vkDestroyInstance);
    uint32_t nd = 0;
    vkEnumeratePhysicalDevices(inst, &nd, NULL);
    VkPhysicalDevice devs[4];
    if (nd > 4) nd = 4;
    vkEnumeratePhysicalDevices(inst, &nd, devs);
    for (uint32_t i = 0; i < nd; i++) {
        VkPhysicalDeviceProperties p;
        vkGetPhysicalDeviceProperties(devs[i], &p);
        out("Chip: %s, Vulkan %u.%u.%u, driver 0x%08x\n", p.deviceName, VK_API_VERSION_MAJOR(p.apiVersion),
            VK_API_VERSION_MINOR(p.apiVersion), VK_API_VERSION_PATCH(p.apiVersion), p.driverVersion);
        VkPhysicalDeviceFeatures f;
        vkGetPhysicalDeviceFeatures(devs[i], &f);
        out("  %-3s dualSrcBlend\n  %-3s logicOp\n  %-3s depthClamp\n  %-3s shaderClipDistance\n"
            "  %-3s textureCompressionBC\n  %-3s textureCompressionASTC_LDR\n  %-3s multiDrawIndirect\n"
            "  %-3s samplerAnisotropy\n  %-3s geometryShader\n  %-3s fragmentStoresAndAtomics\n",
            f.dualSrcBlend ? "yes" : "no", f.logicOp ? "yes" : "no", f.depthClamp ? "yes" : "no",
            f.shaderClipDistance ? "yes" : "no", f.textureCompressionBC ? "yes" : "no",
            f.textureCompressionASTC_LDR ? "yes" : "no", f.multiDrawIndirect ? "yes" : "no",
            f.samplerAnisotropy ? "yes" : "no", f.geometryShader ? "yes" : "no",
            f.fragmentStoresAndAtomics ? "yes" : "no");
        uint32_t ne = 0;
        vkEnumerateDeviceExtensionProperties(devs[i], NULL, &ne, NULL);
        VkExtensionProperties* ex = calloc(ne ? ne : 1, sizeof *ex);
        vkEnumerateDeviceExtensionProperties(devs[i], NULL, &ne, ex);
        static const char* want[] = {
            "VK_KHR_dynamic_rendering", "VK_KHR_push_descriptor", "VK_EXT_extended_dynamic_state3",
            "VK_EXT_graphics_pipeline_library", "VK_EXT_shader_object", "VK_KHR_pipeline_binary",
            "VK_EXT_rasterization_order_attachment_access", "VK_ARM_rasterization_order_attachment_access",
            "VK_KHR_dynamic_rendering_local_read", "VK_EXT_depth_clip_control", "VK_EXT_depth_clamp_zero_one",
            "VK_KHR_timeline_semaphore", "VK_EXT_custom_border_color", "VK_KHR_present_wait",
            "VK_GOOGLE_display_timing", "VK_EXT_swapchain_maintenance1"};
        for (size_t w = 0; w < sizeof want / sizeof want[0]; w++) {
            int found = 0;
            for (uint32_t k = 0; k < ne; k++) found |= !strcmp(ex[k].extensionName, want[w]);
            out("  %-3s %s\n", found ? "yes" : "no", want[w]);
        }
        out("  (%u extensions in all)\n", ne);
        free(ex);
        VkPhysicalDeviceMemoryProperties mp;
        vkGetPhysicalDeviceMemoryProperties(devs[i], &mp);
        for (uint32_t h = 0; h < mp.memoryHeapCount; h++)
            out("  memory heap %u: %.0f MB%s\n", h, mp.memoryHeaps[h].size / 1048576.0,
                (mp.memoryHeaps[h].flags & VK_MEMORY_HEAP_DEVICE_LOCAL_BIT) ? " (graphics)" : "");
    }
    vkDestroyInstance(inst, NULL);
}

// ---- 4. processor ----------------------------------------------------------------------------
static long read_long(const char* path) {
    FILE* f = fopen(path, "r");
    long v = -1;
    if (f) { if (fscanf(f, "%ld", &v) != 1) v = -1; fclose(f); }
    return v;
}

// A workload shaped like the recompiled game: big-endian loads and stores, integer and
// floating-point work, data-dependent branches, over 8 MB (bigger than the caches).
static uint8_t* g_arena;
#define ARENA (8u << 20)
static uint32_t ld(uint32_t a) { uint32_t v; memcpy(&v, g_arena + (a & (ARENA - 4)), 4); return __builtin_bswap32(v); }
static void st(uint32_t a, uint32_t v) { v = __builtin_bswap32(v); memcpy(g_arena + (a & (ARENA - 4)), &v, 4); }
static double work(int rounds) {
    uint32_t r3 = 0x12345678, r4 = 0x9abcdef0, r5 = 1, addr = 0x1000;
    double f1 = 1.0, f2 = 0.5;
    for (int i = 0; i < rounds; i++) {
        uint32_t v = ld(addr);
        r3 = r3 * 1664525u + v + 1013904223u;
        r4 ^= (r3 >> 13) | (r3 << 19);
        if (r3 & 0x40) { r5 += r4 & 0xff; f1 = f1 * 0.999 + (double)(float)(r5 & 0xffff) * 1e-6; }
        else { r5 -= r3 >> 24; f2 = f2 * 1.0001 - f1 * 1e-7; }
        st(addr ^ 0x2000, r3 + r5);
        addr = (i & 3) ? addr + 4 : (r4 & 0x7ffffc);
    }
    return f1 + f2 + r5;
}
static volatile double g_sink;
// Rounds per millisecond on the calling thread, measured over about `seconds`.
static double bench(double seconds) {
    int rounds = 200000;
    double t0 = now_s(), t;
    long total = 0;
    do { g_sink += work(rounds); total += rounds; t = now_s(); } while (t - t0 < seconds);
    return total / ((t - t0) * 1000.0);
}
static int pin(int cpu) {
    cpu_set_t set;
    CPU_ZERO(&set);
    CPU_SET(cpu, &set);
    return sched_setaffinity(0, sizeof set, &set);
}

static void cpu_tests(void) {
    out("\n== Processor ==\n");
    int ncpu = (int)sysconf(_SC_NPROCESSORS_CONF);
    long maxf[32] = {0};
    if (ncpu > 32) ncpu = 32;
    for (int i = 0; i < ncpu; i++) {
        char p[128];
        snprintf(p, sizeof p, "/sys/devices/system/cpu/cpu%d/cpufreq/cpuinfo_max_freq", i);
        maxf[i] = read_long(p);
    }
    if (!g_arena) g_arena = calloc(1, ARENA);
    // One core of each speed.
    for (int i = 0; i < ncpu; i++) {
        int first = 1;
        for (int j = 0; j < i; j++) if (maxf[j] == maxf[i]) first = 0;
        if (!first) continue;
        int count = 0;
        for (int j = 0; j < ncpu; j++) count += maxf[j] == maxf[i];
        if (pin(i)) { out("core %d: could not pin\n", i); continue; }
        bench(0.3);  // wake it up
        double score = bench(1.5);
        out("Cores at %.2f GHz (x%d, e.g. core %d): %.0f rounds/ms\n", maxf[i] / 1e6, count, i, score);
    }
    cpu_set_t all;
    CPU_ZERO(&all);
    for (int i = 0; i < ncpu; i++) CPU_SET(i, &all);
    sched_setaffinity(0, sizeof all, &all);
}

static int fastest_core(void) {
    int ncpu = (int)sysconf(_SC_NPROCESSORS_CONF), best = 0;
    long bf = -1;
    for (int i = 0; i < ncpu && i < 32; i++) {
        char p[128];
        snprintf(p, sizeof p, "/sys/devices/system/cpu/cpu%d/cpufreq/cpuinfo_max_freq", i);
        long f = read_long(p);
        if (f > bf) { bf = f; best = i; }
    }
    return best;
}

JNIEXPORT jstring JNICALL Java_com_laststory_probe_MainActivity_runChecks(JNIEnv* env, jclass cls, jstring jlib,
                                                                           jstring jfiles) {
    (void)cls;
    const char* lib = (*env)->GetStringUTFChars(env, jlib, NULL);
    const char* files = (*env)->GetStringUTFChars(env, jfiles, NULL);
    double t0 = now_s();
    code_tests(lib, files);
    memory_tests(files);
    gles_tests();
    vulkan_tests();
    cpu_tests();
    out("\n(checks took %.1f s)\n", now_s() - t0);
    (*env)->ReleaseStringUTFChars(env, jlib, lib);
    (*env)->ReleaseStringUTFChars(env, jfiles, files);
    return take(env);
}

// One step of the heat test: `seconds` of work on the fastest core; returns rounds/ms and
// that core's current clock in MHz (packed as score * 10000 + MHz).
JNIEXPORT jdoubleArray JNICALL Java_com_laststory_probe_MainActivity_heatStep(JNIEnv* env, jclass cls,
                                                                             jdouble seconds) {
    (void)cls;
    int core = fastest_core();
    if (!g_arena) g_arena = calloc(1, ARENA);
    pin(core);
    double score = bench(seconds);
    char p[128];
    snprintf(p, sizeof p, "/sys/devices/system/cpu/cpu%d/cpufreq/scaling_cur_freq", core);
    double mhz = read_long(p) / 1000.0;
    jdoubleArray a = (*env)->NewDoubleArray(env, 3);
    jdouble v[3] = {score, mhz, core};
    (*env)->SetDoubleArrayRegion(env, a, 0, 3, v);
    return a;
}
