#include "libremobile.h"
#include <android/log.h>
#include <sys/resource.h>
#include <sys/system_properties.h>
#include <unistd.h>
#include <sched.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <dlfcn.h>
#include <stdint.h>
#include <pthread.h>
#include <time.h>
#include <EGL/egl.h>

#define TAG "LibreMobile"
#define LOGI(...) __android_log_print(ANDROID_LOG_INFO, TAG, __VA_ARGS__)
#define LOGW(...) __android_log_print(ANDROID_LOG_WARN, TAG, __VA_ARGS__)

#define GL_VENDOR   0x1F00
#define GL_RENDERER 0x1F01
#define GL_VERSION  0x1F02
#define GL_EXTENSIONS 0x1F03
#define GL_NUM_EXTENSIONS 0x821D
#define GL_SHADING_LANGUAGE_VERSION 0x8B8C

typedef unsigned char GLubyte;
typedef unsigned int GLenum;
typedef int GLint;
typedef const GLubyte* (*PFNGLGETSTRINGPROC)(GLenum);
typedef const GLubyte* (*PFNGLGETSTRINGIPROC)(GLenum, GLint);
typedef void (*PFNGLGETINTEGERVPROC)(GLenum, GLint*);

struct APerformanceHintManager;
typedef struct APerformanceHintManager APerformanceHintManager;
struct APerformanceHintSession;
typedef struct APerformanceHintSession APerformanceHintSession;

typedef APerformanceHintManager* (*pfn_APerformanceHint_getManager)();
typedef APerformanceHintSession* (*pfn_APerformanceHint_createSession)(
        APerformanceHintManager*, const int32_t*, size_t, int64_t);
typedef int (*pfn_APerformanceHint_reportActualWorkDuration)(
        APerformanceHintSession*, int64_t);
typedef int (*pfn_APerformanceHint_updateTargetWorkDuration)(
        APerformanceHintSession*, int64_t);
typedef void (*pfn_APerformanceHint_closeSession)(APerformanceHintSession*);

extern "C" void make_big_core_affine();
extern "C" void* mojoexec_acq_egl_handle();
extern "C" EGLBoolean eglSwapBuffers(EGLDisplay dpy, EGLSurface surf);
extern "C" EGLBoolean eglSwapInterval(EGLDisplay dpy, EGLint interval);

static pthread_once_t s_init_once = PTHREAD_ONCE_INIT;
static bool s_libre_mobile_active = false;
static void* s_current_egl_handle = NULL;
static PFNGLGETSTRINGPROC s_real_glGetString = NULL;
static PFNGLGETSTRINGIPROC s_real_glGetStringi = NULL;
static PFNGLGETINTEGERVPROC s_real_glGetIntegerv = NULL;
static PFNEGLGETPROCADDRESSPROC s_real_eglGetProcAddress = NULL;

static pfn_APerformanceHint_getManager s_pfn_getManager = NULL;
static pfn_APerformanceHint_createSession s_pfn_createSession = NULL;
static pfn_APerformanceHint_reportActualWorkDuration s_pfn_reportActualWorkDuration = NULL;
static pfn_APerformanceHint_updateTargetWorkDuration s_pfn_updateTargetWorkDuration = NULL;
static pfn_APerformanceHint_closeSession s_pfn_closeSession = NULL;

static APerformanceHintManager* s_adpf_manager = NULL;
static APerformanceHintSession* s_adpf_session = NULL;
static bool s_adpf_session_attempted = false;
static int32_t s_adpf_session_tid = 0;
static int64_t s_adpf_target_duration_ns = 16666667LL;
static pthread_mutex_t s_adpf_mutex = PTHREAD_MUTEX_INITIALIZER;
static struct timespec s_last_swap_time = {0, 0};

static const uint16_t s_flagship_soc_ids[] = {
    339, 356, 361, 362, 367, 393, 400, 415, 439, 456, 457, 459, 482,
    501, 502, 519, 530, 531, 536, 540, 552, 557, 577, 603, 619, 621, 623,
    673, 674, 693, 709, 710,
    475, 499, 506, 507, 537, 538, 546, 591, 592, 608, 609,
    645, 646, 649, 655, 656, 681, 682, 686, 687, 697
};
static const size_t s_flagship_soc_count = sizeof(s_flagship_soc_ids) / sizeof(s_flagship_soc_ids[0]);

static const uint16_t s_adreno_7xx_8xx_soc_ids[] = {
    457, 482, 519, 530, 531, 536, 540, 552, 557, 577, 603, 619, 621, 623, 673, 674, 693, 709, 710
};
static const size_t s_adreno_7xx_8xx_soc_count = sizeof(s_adreno_7xx_8xx_soc_ids) / sizeof(s_adreno_7xx_8xx_soc_ids[0]);

static const char* const s_flagship_platform_names[] = {
    "sm8150", "sm8250", "sm8350", "sm8450", "sm8475", "sm8550", "sm8650", "sm8735", "sm8750", "sm8850",
    "sm7475", "sm7675", "kona", "lahaina", "taro", "kalama", "pineapple", "sun", "canoe",
    "sm7325", "sm7350", "sm7435", "sm7450", "sm7550", "sm7635", "sm7750",
    "sm6435", "sm6450", "sm6475", "sm6635",
    "yupik", "cedros", "cape", "parrot", "crow", "volcano", "cliffs"
};
static const size_t s_flagship_platform_count = sizeof(s_flagship_platform_names) / sizeof(s_flagship_platform_names[0]);

static const char* const s_adreno_7xx_8xx_names[] = {
    "sm8450", "sm8475", "sm8550", "sm8650", "sm8735", "sm8750", "sm8850",
    "sm7475", "sm7550", "sm7635", "sm7675", "sm7750",
    "taro", "cape", "kalama", "pineapple", "sun", "canoe", "volcano", "cliffs"
};
static const size_t s_adreno_7xx_8xx_name_count = sizeof(s_adreno_7xx_8xx_names) / sizeof(s_adreno_7xx_8xx_names[0]);

static const char* const s_required_mod_exts[] = {
    "GL_EXT_texture_filter_anisotropic",
    "GL_ARB_buffer_storage",
    "GL_ARB_clip_control",
    "GL_ARB_shader_draw_parameters",
    "GL_ARB_direct_state_access",
    "GL_ARB_vertex_attrib_binding",
    "GL_ARB_multi_bind",
    "GL_ARB_gpu_shader5",
    "GL_EXT_clip_cull_distance",
    "GL_ARB_shader_storage_buffer_object",
    "GL_ARB_compute_shader",
    "GL_ARB_explicit_uniform_location",
    "GL_ARB_multi_draw_indirect",
    "GL_ARB_texture_query_levels",
    "GL_ARB_conservative_depth",
    "GL_ARB_shader_image_load_store",
    "GL_ARB_shading_language_include",
    "GL_ARB_polygon_offset_clamp",
    "GL_ARB_texture_storage",
    "GL_ARB_arrays_of_arrays",
    "GL_ARB_clear_texture",
    "GL_KHR_debug",
    "GL_ARB_uniform_buffer_object",
    "GL_ARB_framebuffer_object",
    "GL_ARB_vertex_array_object",
    "GL_ARB_map_buffer_range",
    "GL_ARB_sync",
    "GL_ARB_texture_buffer_object",
    "GL_ARB_copy_image",
    "GL_ARB_invalidate_subdata",
    "GL_ARB_indirect_parameters",
    "GL_ARB_spirv_extensions",
    "GL_EXT_shader_image_load_formatted"
};
static const size_t s_required_mod_ext_count = sizeof(s_required_mod_exts) / sizeof(s_required_mod_exts[0]);

static bool id_in_array(uint16_t id, const uint16_t* arr, size_t count) {
    for (size_t i = 0; i < count; i++) {
        if (arr[i] == id) return true;
    }
    return false;
}

static bool str_in_list(const char* target, const char* const* list, size_t count) {
    if (!target || !target[0]) return false;
    for (size_t i = 0; i < count; i++) {
        if (strcasestr(target, list[i]) != NULL) return true;
    }
    return false;
}

static uint16_t read_soc_id() {
    FILE* fp = fopen("/sys/devices/soc0/soc_id", "r");
    if (!fp) {
        fp = fopen("/sys/devices/system/soc/soc0/id", "r");
    }
    if (!fp) return 0;
    char buf[32];
    uint16_t id = 0;
    if (fgets(buf, sizeof(buf), fp) != NULL) {
        id = (uint16_t)atoi(buf);
    }
    fclose(fp);
    return id;
}

static bool detect_is_flagship_adreno() {
    uint16_t soc_id = read_soc_id();
    if (soc_id > 0 && id_in_array(soc_id, s_flagship_soc_ids, s_flagship_soc_count)) {
        return true;
    }
    static const char* const prop_keys[] = {
        "ro.soc.model",
        "ro.board.platform",
        "ro.hardware.chipname",
        "ro.chipname",
        "ro.product.board",
        "ro.hardware"
    };
    char prop[PROP_VALUE_MAX];
    for (size_t k = 0; k < sizeof(prop_keys) / sizeof(prop_keys[0]); k++) {
        if (__system_property_get(prop_keys[k], prop) > 0) {
            if (str_in_list(prop, s_flagship_platform_names, s_flagship_platform_count)) return true;
        }
    }
    return false;
}

static bool detect_is_adreno_7xx_8xx() {
    uint16_t soc_id = read_soc_id();
    if (soc_id > 0 && id_in_array(soc_id, s_adreno_7xx_8xx_soc_ids, s_adreno_7xx_8xx_soc_count)) {
        return true;
    }
    static const char* const prop_keys[] = {
        "ro.soc.model",
        "ro.board.platform",
        "ro.hardware.chipname",
        "ro.chipname",
        "ro.product.board",
        "ro.hardware"
    };
    char prop[PROP_VALUE_MAX];
    for (size_t k = 0; k < sizeof(prop_keys) / sizeof(prop_keys[0]); k++) {
        if (__system_property_get(prop_keys[k], prop) > 0) {
            if (str_in_list(prop, s_adreno_7xx_8xx_names, s_adreno_7xx_8xx_name_count)) return true;
        }
    }
    return false;
}

static void* s_libandroid_handle = NULL;

static void init_adpf() {
    if (s_libandroid_handle) return;
    void* libandroid = dlopen("libandroid.so", RTLD_NOW | RTLD_LOCAL);
    if (!libandroid) return;

    s_pfn_getManager = (pfn_APerformanceHint_getManager)dlsym(libandroid, "APerformanceHint_getManager");
    s_pfn_createSession = (pfn_APerformanceHint_createSession)dlsym(libandroid, "APerformanceHint_createSession");
    s_pfn_reportActualWorkDuration = (pfn_APerformanceHint_reportActualWorkDuration)dlsym(libandroid, "APerformanceHint_reportActualWorkDuration");
    s_pfn_updateTargetWorkDuration = (pfn_APerformanceHint_updateTargetWorkDuration)dlsym(libandroid, "APerformanceHint_updateTargetWorkDuration");
    s_pfn_closeSession = (pfn_APerformanceHint_closeSession)dlsym(libandroid, "APerformanceHint_closeSession");

    if (s_pfn_getManager) {
        s_adpf_manager = s_pfn_getManager();
    }

    if (!s_adpf_manager || !s_pfn_createSession || !s_pfn_reportActualWorkDuration) {
        dlclose(libandroid);
        s_pfn_getManager = NULL;
        s_pfn_createSession = NULL;
        s_pfn_reportActualWorkDuration = NULL;
        s_pfn_updateTargetWorkDuration = NULL;
        s_pfn_closeSession = NULL;
        s_adpf_manager = NULL;
    } else {
        s_libandroid_handle = libandroid;
    }
}

static void refresh_egl_handles() {
    void* handle = mojoexec_acq_egl_handle();
    if (!handle) {
        handle = dlopen("libEGL_mesa.so", RTLD_NOLOAD);
    }
    if (handle && handle != s_current_egl_handle) {
        s_current_egl_handle = handle;
        PFNEGLGETPROCADDRESSPROC egpa = (PFNEGLGETPROCADDRESSPROC)dlsym(handle, "eglGetProcAddress");
        if (egpa && egpa != (PFNEGLGETPROCADDRESSPROC)&eglGetProcAddress && egpa != (PFNEGLGETPROCADDRESSPROC)&libre_eglGetProcAddress) {
            s_real_eglGetProcAddress = egpa;
        }
        PFNGLGETSTRINGPROC glgs = (PFNGLGETSTRINGPROC)dlsym(handle, "glGetString");
        if (glgs && glgs != (PFNGLGETSTRINGPROC)&glGetString && glgs != (PFNGLGETSTRINGPROC)&libre_glGetString) {
            s_real_glGetString = glgs;
        }
        PFNGLGETSTRINGIPROC glgsi = (PFNGLGETSTRINGIPROC)dlsym(handle, "glGetStringi");
        if (glgsi) {
            s_real_glGetStringi = glgsi;
        }
        PFNGLGETINTEGERVPROC glgi = (PFNGLGETINTEGERVPROC)dlsym(handle, "glGetIntegerv");
        if (glgi) {
            s_real_glGetIntegerv = glgi;
        }
    }
}

static void init_libremobile_pointers_internal() {
    const char* lm = getenv("LIBRE_MOBILE_ACTIVE");
    s_libre_mobile_active = (lm != NULL && (strcmp(lm, "1") == 0 || strcasecmp(lm, "true") == 0));

    refresh_egl_handles();

    if (!s_real_eglGetProcAddress) {
        PFNEGLGETPROCADDRESSPROC next_egpa = (PFNEGLGETPROCADDRESSPROC)dlsym(RTLD_NEXT, "eglGetProcAddress");
        if (next_egpa && next_egpa != (PFNEGLGETPROCADDRESSPROC)&eglGetProcAddress && next_egpa != (PFNEGLGETPROCADDRESSPROC)&libre_eglGetProcAddress) {
            s_real_eglGetProcAddress = next_egpa;
        }
    }
    if (!s_real_eglGetProcAddress) {
        void* libegl = dlopen("libEGL.so", RTLD_GLOBAL | RTLD_LAZY);
        if (libegl) {
            PFNEGLGETPROCADDRESSPROC libegl_egpa = (PFNEGLGETPROCADDRESSPROC)dlsym(libegl, "eglGetProcAddress");
            if (libegl_egpa && libegl_egpa != (PFNEGLGETPROCADDRESSPROC)&eglGetProcAddress && libegl_egpa != (PFNEGLGETPROCADDRESSPROC)&libre_eglGetProcAddress) {
                s_real_eglGetProcAddress = libegl_egpa;
            }
            if (!s_real_glGetString) {
                PFNGLGETSTRINGPROC libegl_glgs = (PFNGLGETSTRINGPROC)dlsym(libegl, "glGetString");
                if (libegl_glgs && libegl_glgs != (PFNGLGETSTRINGPROC)&glGetString && libegl_glgs != (PFNGLGETSTRINGPROC)&libre_glGetString) {
                    s_real_glGetString = libegl_glgs;
                }
            }
        }
    }
    if (!s_real_glGetString && s_real_eglGetProcAddress) {
        PFNGLGETSTRINGPROC egpa_glgs = (PFNGLGETSTRINGPROC)s_real_eglGetProcAddress("glGetString");
        if (egpa_glgs && egpa_glgs != (PFNGLGETSTRINGPROC)&glGetString && egpa_glgs != (PFNGLGETSTRINGPROC)&libre_glGetString) {
            s_real_glGetString = egpa_glgs;
        }
    }
    if (!s_real_glGetString) {
        PFNGLGETSTRINGPROC next_glgs = (PFNGLGETSTRINGPROC)dlsym(RTLD_NEXT, "glGetString");
        if (next_glgs && next_glgs != (PFNGLGETSTRINGPROC)&glGetString && next_glgs != (PFNGLGETSTRINGPROC)&libre_glGetString) {
            s_real_glGetString = next_glgs;
        }
    }
    if (!s_real_glGetStringi && s_real_eglGetProcAddress) {
        s_real_glGetStringi = (PFNGLGETSTRINGIPROC)s_real_eglGetProcAddress("glGetStringi");
    }
    if (!s_real_glGetStringi) {
        s_real_glGetStringi = (PFNGLGETSTRINGIPROC)dlsym(RTLD_NEXT, "glGetStringi");
    }
    if (!s_real_glGetIntegerv && s_real_eglGetProcAddress) {
        s_real_glGetIntegerv = (PFNGLGETINTEGERVPROC)s_real_eglGetProcAddress("glGetIntegerv");
    }
    if (!s_real_glGetIntegerv) {
        s_real_glGetIntegerv = (PFNGLGETINTEGERVPROC)dlsym(RTLD_NEXT, "glGetIntegerv");
    }

    init_adpf();
}

static inline void ensure_initialized() {
    pthread_once(&s_init_once, init_libremobile_pointers_internal);
}

static char* build_merged_extensions_string(const char* base_exts) {
    size_t base_len = base_exts ? strlen(base_exts) : 0;
    size_t extra_len = 0;
    for (size_t i = 0; i < s_required_mod_ext_count; i++) {
        if (!base_exts || strstr(base_exts, s_required_mod_exts[i]) == NULL) {
            extra_len += strlen(s_required_mod_exts[i]) + 1;
        }
    }
    char* out = (char*)malloc(base_len + extra_len + 2);
    if (!out) return NULL;
    out[0] = '\0';
    if (base_len > 0) {
        memcpy(out, base_exts, base_len);
        out[base_len] = '\0';
    }
    for (size_t i = 0; i < s_required_mod_ext_count; i++) {
        if (!base_exts || strstr(base_exts, s_required_mod_exts[i]) == NULL) {
            if (out[0] != '\0') strcat(out, " ");
            strcat(out, s_required_mod_exts[i]);
        }
    }
    return out;
}

extern "C" __attribute__((visibility("default")))
const unsigned char* libre_glGetString(unsigned int name) {
    ensure_initialized();
    refresh_egl_handles();

    if (!s_libre_mobile_active) {
        const char* lm = getenv("LIBRE_MOBILE_ACTIVE");
        if (lm != NULL && (strcmp(lm, "1") == 0 || strcasecmp(lm, "true") == 0)) {
            s_libre_mobile_active = true;
        }
    }

    if (s_libre_mobile_active && name == GL_RENDERER) {
        static const unsigned char s_libre_mobile_renderer[] = "Libre Mobile 2.20";
        return s_libre_mobile_renderer;
    }

    if (!s_real_glGetString) {
        void* gl_handle = dlopen("libGL.so", RTLD_NOLOAD);
        if (!gl_handle) gl_handle = dlopen("libGL.so.1", RTLD_NOLOAD);
        if (!gl_handle) gl_handle = dlopen("libGLESv2.so", RTLD_NOLOAD);
        if (gl_handle) {
            s_real_glGetString = (PFNGLGETSTRINGPROC)dlsym(gl_handle, "glGetString");
        }
        if (!s_real_glGetString && s_real_eglGetProcAddress) {
            s_real_glGetString = (PFNGLGETSTRINGPROC)s_real_eglGetProcAddress("glGetString");
        }
        if (!s_real_glGetString) {
            s_real_glGetString = (PFNGLGETSTRINGPROC)dlsym(RTLD_NEXT, "glGetString");
        }
        if (s_real_glGetString == (PFNGLGETSTRINGPROC)&glGetString || s_real_glGetString == (PFNGLGETSTRINGPROC)&libre_glGetString) {
            s_real_glGetString = NULL;
        }
    }

    if (name == GL_EXTENSIONS) {
        static char* s_cached_ext_str = NULL;
        if (!s_cached_ext_str) {
            const char* raw = s_real_glGetString ? (const char*)s_real_glGetString(GL_EXTENSIONS) : NULL;
            s_cached_ext_str = build_merged_extensions_string(raw);
        }
        if (s_cached_ext_str) return (const unsigned char*)s_cached_ext_str;
    }

    if (s_real_glGetString) {
        const unsigned char* str = s_real_glGetString(name);
        if (str != NULL) return str;
    }

    if (name == GL_VENDOR) {
        static const unsigned char s_fallback_vendor[] = "Libre Launcher";
        return s_fallback_vendor;
    } else if (name == GL_RENDERER) {
        static const unsigned char s_fallback_renderer[] = "Libre Mobile 2.20";
        return s_fallback_renderer;
    } else if (name == GL_VERSION) {
        static const unsigned char s_fallback_version[] = "4.6.0 Libre Mobile 2.20";
        return s_fallback_version;
    } else if (name == GL_SHADING_LANGUAGE_VERSION) {
        static const unsigned char s_fallback_glsl[] = "4.60 Libre Mobile 2.20";
        return s_fallback_glsl;
    }
    static const unsigned char s_empty_str[] = "";
    return s_empty_str;
}

extern "C" __attribute__((visibility("default")))
const unsigned char* libre_glGetStringi(unsigned int name, int index) {
    ensure_initialized();
    refresh_egl_handles();
    if (name == GL_EXTENSIONS && index >= 0) {
        GLint real_count = 0;
        if (s_real_glGetIntegerv) {
            s_real_glGetIntegerv(GL_NUM_EXTENSIONS, &real_count);
        }
        if (s_real_glGetStringi && index < real_count) {
            return s_real_glGetStringi(name, index);
        }
        size_t extra_idx = (size_t)(index - (real_count > 0 ? real_count : 0));
        if (extra_idx < s_required_mod_ext_count) {
            return (const unsigned char*)s_required_mod_exts[extra_idx];
        }
    }
    if (s_real_glGetStringi) {
        return s_real_glGetStringi(name, index);
    }
    static const unsigned char s_empty[] = "";
    return s_empty;
}

extern "C" __attribute__((visibility("default")))
void libre_glGetIntegerv(unsigned int pname, int* params) {
    ensure_initialized();
    refresh_egl_handles();
    if (s_real_glGetIntegerv) {
        s_real_glGetIntegerv(pname, params);
    }
    if (pname == GL_NUM_EXTENSIONS && params) {
        if (*params < (int)s_required_mod_ext_count) {
            *params += (int)s_required_mod_ext_count;
        }
    }
}

extern "C" __attribute__((visibility("default")))
const unsigned char* glGetString(unsigned int name) {
    return libre_glGetString(name);
}

extern "C" __attribute__((visibility("default")))
void libre_adpf_report_swap() {
    ensure_initialized();

    struct timespec now;
    clock_gettime(CLOCK_MONOTONIC, &now);

    int32_t tid = (int32_t)gettid();

    pthread_mutex_lock(&s_adpf_mutex);
    if (s_pfn_createSession && s_adpf_manager) {
        if (!s_adpf_session_attempted) {
            s_adpf_session_attempted = true;
            s_adpf_session_tid = tid;
            s_adpf_session = s_pfn_createSession(s_adpf_manager, &tid, 1, s_adpf_target_duration_ns);
        }
    }

    if (s_last_swap_time.tv_sec != 0 && s_adpf_session && s_pfn_reportActualWorkDuration && tid == s_adpf_session_tid) {
        int64_t dur = (int64_t)(now.tv_sec - s_last_swap_time.tv_sec) * 1000000000LL +
                      (int64_t)(now.tv_nsec - s_last_swap_time.tv_nsec);
        if (dur > 1000000LL && dur < 100000000LL) {
            int64_t new_target = s_adpf_target_duration_ns;
            if (dur <= 4200000LL) {
                new_target = 4166666LL;
            } else if (dur <= 6200000LL) {
                new_target = 6060606LL;
            } else if (dur <= 7200000LL) {
                new_target = 6944444LL;
            } else if (dur <= 9000000LL) {
                new_target = 8333333LL;
            } else if (dur <= 18000000LL) {
                new_target = 16666667LL;
            } else if (dur <= 36000000LL) {
                new_target = 33333333LL;
            }
            if (new_target != s_adpf_target_duration_ns && s_pfn_updateTargetWorkDuration) {
                s_adpf_target_duration_ns = new_target;
                s_pfn_updateTargetWorkDuration(s_adpf_session, new_target);
            }
            s_pfn_reportActualWorkDuration(s_adpf_session, dur);
        }
    }
    pthread_mutex_unlock(&s_adpf_mutex);

    s_last_swap_time = now;
}

extern "C" __attribute__((visibility("default")))
void* libre_eglGetProcAddress(const char* procname) {
    if (!procname) return NULL;
    ensure_initialized();
    refresh_egl_handles();

    if (strcmp(procname, "glGetString") == 0) {
        return (void*)&libre_glGetString;
    }
    if (strcmp(procname, "glGetStringi") == 0) {
        return (void*)&libre_glGetStringi;
    }
    if (strcmp(procname, "glGetIntegerv") == 0) {
        return (void*)&libre_glGetIntegerv;
    }
    if (strcmp(procname, "eglSwapBuffers") == 0) {
        return (void*)&eglSwapBuffers;
    }
    if (strcmp(procname, "eglSwapInterval") == 0) {
        return (void*)&eglSwapInterval;
    }
    if (strcmp(procname, "eglGetProcAddress") == 0) {
        return (void*)&libre_eglGetProcAddress;
    }
    if (s_real_eglGetProcAddress &&
        s_real_eglGetProcAddress != (PFNEGLGETPROCADDRESSPROC)&libre_eglGetProcAddress &&
        s_real_eglGetProcAddress != (PFNEGLGETPROCADDRESSPROC)&eglGetProcAddress) {
        void* ptr = (void*)s_real_eglGetProcAddress(procname);
        if (ptr) return ptr;
    }
    if (s_current_egl_handle) {
        void* ptr = dlsym(s_current_egl_handle, procname);
        if (ptr) return ptr;
    }
    return NULL;
}

extern "C" __attribute__((visibility("default")))
__eglMustCastToProperFunctionPointerType eglGetProcAddress(const char* procname) {
    return (__eglMustCastToProperFunctionPointerType)libre_eglGetProcAddress(procname);
}

static void apply_common_mobile_optimizations() {
    make_big_core_affine();
    setpriority(PRIO_PROCESS, 0, -10);

    setenv("LIBRE_MOBILE_ACTIVE", "1", 1);
    s_libre_mobile_active = true;
    setenv("MESA_LOADER_DRIVER_OVERRIDE", "zink", 1);
    setenv("MESA_GLSL_VERSION_OVERRIDE", "460", 1);
    setenv("MESA_GL_VERSION_OVERRIDE", "4.6", 1);
    setenv("allow_higher_compat_version", "true", 1);
    setenv("allow_glsl_extension_directive_midshader", "true", 1);
    setenv("MESA_NO_ERROR", "1", 1);
    setenv("LIBGL_NOERROR", "1", 1);
    setenv("glsl_zero_init", "false", 1);
    setenv("mesa_glthread", "false", 1);
    setenv("vblank_mode", "0", 1);
    setenv("LIBRE_UNCAPPED_FPS", "1", 1);
    setenv("MESA_VK_WSI_PRESENT_MODE", "mailbox", 1);
    setenv("ZINK_DESCRIPTORS", "auto", 1);

    setenv("LIBRE_MOD_COMPAT_SOAK_DRAIN", "1", 1);
    setenv("LIBRE_MOD_COMPAT_VOXY_LOD", "1", 1);
    setenv("LIBRE_MOD_COMPAT_DH_LOD", "1", 1);
    setenv("LIBRE_MOD_COMPAT_FLASHBACK", "1", 1);
    setenv("LIBRE_MOD_COMPAT_E4MC", "1", 1);

    setenv("MESA_EXTENSION_OVERRIDE",
           "+GL_EXT_texture_filter_anisotropic "
           "+GL_ARB_buffer_storage "
           "+GL_ARB_clip_control "
           "+GL_ARB_shader_draw_parameters "
           "+GL_ARB_direct_state_access "
           "+GL_ARB_vertex_attrib_binding "
           "+GL_ARB_multi_bind "
           "+GL_ARB_gpu_shader5 "
           "+GL_EXT_clip_cull_distance "
           "+GL_ARB_shader_storage_buffer_object "
           "+GL_ARB_compute_shader "
           "+GL_ARB_explicit_uniform_location "
           "+GL_ARB_multi_draw_indirect "
           "+GL_ARB_texture_query_levels "
           "+GL_ARB_conservative_depth "
           "+GL_ARB_shader_image_load_store "
           "+GL_ARB_shading_language_include "
           "+GL_ARB_polygon_offset_clamp "
           "+GL_ARB_texture_storage "
           "+GL_ARB_arrays_of_arrays "
           "+GL_ARB_clear_texture "
           "+GL_KHR_debug", 1);
}

extern "C" JNIEXPORT jboolean JNICALL
Java_git_artdeell_mojo_game_renderer_impl_LibreMobileRenderSpec_nativeIsFlagshipAdreno(
        JNIEnv *env,
        jclass clazz) {
    return detect_is_flagship_adreno() ? JNI_TRUE : JNI_FALSE;
}

extern "C" JNIEXPORT jboolean JNICALL
Java_git_artdeell_mojo_game_renderer_impl_LibreMobileRenderSpec_nativeSetupMobile(
        JNIEnv *env,
        jclass clazz,
        jboolean isAdreno,
        jboolean isMali,
        jboolean isXclipse) {
    LOGI("Activating Libre Mobile Universal Engine (Adreno=%d, Mali=%d, Xclipse=%d)",
         isAdreno, isMali, isXclipse);

    apply_common_mobile_optimizations();

    if (isAdreno) {
        bool isFlagship = detect_is_flagship_adreno();
        bool is7xx8xx = detect_is_adreno_7xx_8xx();
        if (isFlagship) {
            LOGI("Configuring Flagship Tuned Turnip profile (7xx/8xx=%d)", is7xx8xx);
            setenv("MESA_VK_WSI_PRESENT_MODE", "mailbox", 1);
            unsetenv("FD_DEV_FEATURES");
            const char* existing_tu = getenv("TU_DEBUG");
            if (!existing_tu || existing_tu[0] == '\0') {
                unsetenv("TU_DEBUG");
            }
        } else {
            LOGI("Configuring Mid-Range Standard Turnip profile (unlocked mailbox WSI)");
            unsetenv("FD_DEV_FEATURES");
            const char* existing_tu = getenv("TU_DEBUG");
            if (!existing_tu || existing_tu[0] == '\0') {
                unsetenv("TU_DEBUG");
            }
            setenv("MESA_VK_WSI_PRESENT_MODE", "mailbox", 1);
        }
    } else if (isMali) {
        LOGI("Configuring ARM Mali / Immortalis profile (unlocked mailbox WSI)");
        unsetenv("FD_DEV_FEATURES");
        unsetenv("TU_DEBUG");
        setenv("MESA_VK_WSI_PRESENT_MODE", "mailbox", 1);
        setenv("ZINK_DEBUG", "compact", 1);
        setenv("PAN_MESA_DEBUG", "gl3", 0);
    } else if (isXclipse) {
        LOGI("Configuring Samsung Xclipse profile (unlocked mailbox WSI)");
        unsetenv("FD_DEV_FEATURES");
        unsetenv("TU_DEBUG");
        setenv("MESA_VK_WSI_PRESENT_MODE", "mailbox", 1);
        setenv("RADV_DEBUG", "nocompact", 0);
    } else {
        unsetenv("FD_DEV_FEATURES");
        unsetenv("TU_DEBUG");
        setenv("MESA_VK_WSI_PRESENT_MODE", "mailbox", 1);
    }

    return JNI_TRUE;
}

extern "C" JNIEXPORT jboolean JNICALL
Java_git_artdeell_mojo_game_renderer_impl_LibreMobileRenderSpec_nativeSetupSnapdragon(
        JNIEnv *env,
        jclass clazz) {
    return Java_git_artdeell_mojo_game_renderer_impl_LibreMobileRenderSpec_nativeSetupMobile(
            env, clazz, JNI_TRUE, JNI_FALSE, JNI_FALSE);
}
