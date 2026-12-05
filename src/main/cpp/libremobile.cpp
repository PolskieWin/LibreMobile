#include "libremobile.h"
#include <android/log.h>
#include <sys/resource.h>
#include <sys/syscall.h>
#include <sys/system_properties.h>
#include <unistd.h>
#include <fcntl.h>
#include <malloc.h>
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
#define LIBRE_MOBILE_VERSION_STR "2.30"
#define LOGI(...) __android_log_print(ANDROID_LOG_INFO, TAG, __VA_ARGS__)
#define LOGW(...) __android_log_print(ANDROID_LOG_WARN, TAG, __VA_ARGS__)

#define GL_VENDOR                   0x1F00
#define GL_RENDERER                 0x1F01
#define GL_VERSION                  0x1F02
#define GL_EXTENSIONS               0x1F03
#define GL_NUM_EXTENSIONS           0x821D
#define GL_SHADING_LANGUAGE_VERSION 0x8B8C

#ifndef VK_API_VERSION_MAJOR
#define VK_VERSION_MAJOR(v) (((uint32_t)(v)) >> 22)
#define VK_VERSION_MINOR(v) ((((uint32_t)(v)) >> 12) & 0x3FFU)
#endif

typedef unsigned char GLubyte;
typedef unsigned int GLenum;
typedef int GLint;
typedef const GLubyte* (*PFNGLGETSTRINGPROC)(GLenum);
typedef const GLubyte* (*PFNGLGETSTRINGIPROC)(GLenum, GLint);
typedef void (*PFNGLGETINTEGERVPROC)(GLenum, GLint*);
typedef EGLBoolean (*PFNEGLSWAPBUFFERSPROC)(EGLDisplay, EGLSurface);
typedef EGLBoolean (*PFNEGLSWAPINTERVALPROC)(EGLDisplay, EGLint);
typedef void* (*PFN_MOJOEXEC_ACQ_HANDLE)(void);
typedef void (*PFN_VOID_FUNC)(void);
typedef int (*PFN_VK_ENUM_INSTANCE_VER)(uint32_t*);
typedef void* (*PFN_VK_GET_INSTANCE_PROC_ADDR)(void*, const char*);

struct APerformanceHintManager;
typedef struct APerformanceHintManager APerformanceHintManager;
struct APerformanceHintSession;
typedef struct APerformanceHintSession APerformanceHintSession;

typedef APerformanceHintManager* (*pfn_APerformanceHint_getManager)(void);
typedef APerformanceHintSession* (*pfn_APerformanceHint_createSession)(
        APerformanceHintManager*, const int32_t*, size_t, int64_t);
typedef int (*pfn_APerformanceHint_reportActualWorkDuration)(
        APerformanceHintSession*, int64_t);
typedef int (*pfn_APerformanceHint_updateTargetWorkDuration)(
        APerformanceHintSession*, int64_t);
typedef void (*pfn_APerformanceHint_closeSession)(APerformanceHintSession*);

static pthread_once_t s_init_once = PTHREAD_ONCE_INIT;
static pthread_mutex_t s_ext_mutex = PTHREAD_MUTEX_INITIALIZER;
static pthread_mutex_t s_adpf_mutex = PTHREAD_MUTEX_INITIALIZER;

static bool s_libre_mobile_active = false;
static void* s_current_egl_handle = NULL;
static PFNGLGETSTRINGPROC s_real_glGetString = NULL;
static PFNGLGETSTRINGIPROC s_real_glGetStringi = NULL;
static PFNGLGETINTEGERVPROC s_real_glGetIntegerv = NULL;
static PFNEGLGETPROCADDRESSPROC s_real_eglGetProcAddress = NULL;
static PFNEGLSWAPBUFFERSPROC s_real_eglSwapBuffers = NULL;
static PFNEGLSWAPINTERVALPROC s_real_eglSwapInterval = NULL;
static PFN_MOJOEXEC_ACQ_HANDLE s_pfn_mojoexec_acq_egl = NULL;
static PFN_MOJOEXEC_ACQ_HANDLE s_pfn_mojoexec_acq_vulkan = NULL;

static pfn_APerformanceHint_getManager s_pfn_getManager = NULL;
static pfn_APerformanceHint_createSession s_pfn_createSession = NULL;
static pfn_APerformanceHint_reportActualWorkDuration s_pfn_reportActualWorkDuration = NULL;
static pfn_APerformanceHint_updateTargetWorkDuration s_pfn_updateTargetWorkDuration = NULL;
static pfn_APerformanceHint_closeSession s_pfn_closeSession = NULL;

static void* s_libandroid_handle = NULL;
static APerformanceHintManager* s_adpf_manager = NULL;
static APerformanceHintSession* s_adpf_session = NULL;
static bool s_adpf_session_attempted = false;
static int32_t s_adpf_session_tid = 0;
static int64_t s_adpf_target_duration_ns = 16666667LL;
static struct timespec s_last_swap_time = {0, 0};

static _Thread_local bool t_big_core_affine = false;
static cpu_set_t s_bigcore_affinity_set;
static bool s_has_affinity_set = false;
static pthread_mutex_t s_affinity_mutex = PTHREAD_MUTEX_INITIALIZER;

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

/* OpenGL extensions required/checked by Sodium, Iris, ImmediatelyFast, Distant Horizons, Voxy, Bobby, etc. */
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
    "GL_ARB_debug_output",
    "GL_ARB_uniform_buffer_object",
    "GL_ARB_framebuffer_object",
    "GL_ARB_vertex_array_object",
    "GL_ARB_map_buffer_range",
    "GL_ARB_sync",
    "GL_ARB_texture_buffer_object",
    "GL_ARB_texture_buffer_range",
    "GL_ARB_copy_image",
    "GL_ARB_invalidate_subdata",
    "GL_ARB_indirect_parameters",
    "GL_ARB_spirv_extensions",
    "GL_EXT_shader_image_load_formatted",
    "GL_ARB_base_instance",
    "GL_ARB_draw_elements_base_vertex",
    "GL_ARB_draw_indirect",
    "GL_ARB_instanced_arrays",
    "GL_ARB_sampler_objects",
    "GL_ARB_texture_storage_multisample",
    "GL_ARB_depth_buffer_float",
    "GL_ARB_framebuffer_sRGB",
    "GL_EXT_framebuffer_sRGB",
    "GL_ARB_pixel_buffer_object",
    "GL_ARB_vertex_type_2_10_10_10_rev",
    "GL_ARB_half_float_vertex",
    "GL_ARB_half_float_pixel",
    "GL_ARB_separate_shader_objects",
    "GL_ARB_shading_language_420pack",
    "GL_ARB_shader_bit_encoding",
    "GL_ARB_texture_swizzle",
    "GL_ARB_timer_query",
    "GL_ARB_get_program_binary",
    "GL_ARB_texture_view",
    "GL_ARB_stencil_texturing",
    "GL_ARB_seamless_cube_map",
    "GL_ARB_enhanced_layouts",
    "GL_ARB_ES3_compatibility",
    "GL_ARB_ES3_1_compatibility",
    "GL_ARB_conditional_render_inverted",
    "GL_ARB_occlusion_query2",
    "GL_ARB_texture_rg",
    "GL_ARB_texture_float",
    "GL_ARB_draw_buffers_blend"
};
static const size_t s_required_mod_ext_count = sizeof(s_required_mod_exts) / sizeof(s_required_mod_exts[0]);

static const char* s_missing_exts[sizeof(s_required_mod_exts) / sizeof(s_required_mod_exts[0])];
static size_t s_missing_ext_count = 0;
static GLint s_cached_real_ext_count = -1;
static char* s_cached_ext_str = NULL;

static inline int32_t get_current_tid(void) {
    return (int32_t)syscall(SYS_gettid);
}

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

static bool has_extension_token(const char* ext_list, const char* ext) {
    if (!ext_list || !ext || !ext[0]) return false;
    size_t ext_len = strlen(ext);
    const char* p = ext_list;
    while ((p = strstr(p, ext)) != NULL) {
        bool left_ok = (p == ext_list || p[-1] == ' ' || p[-1] == '\t');
        char right = p[ext_len];
        bool right_ok = (right == '\0' || right == ' ' || right == '\t');
        if (left_ok && right_ok) return true;
        p += ext_len;
    }
    return false;
}

static void create_bigcore_affinity_set_locked(void) {
    if (s_has_affinity_set) return;

    unsigned long core_freq[32];
    memset(core_freq, 0, sizeof(core_freq));
    unsigned long max_freq = 0;
    unsigned long min_freq = ~0UL;
    unsigned int corecnt = 0;

    while (corecnt < 32) {
        char path[128];
        snprintf(path, sizeof(path),
                 "/sys/devices/system/cpu/cpu%u/cpufreq/cpuinfo_max_freq", corecnt);
        int fd = open(path, O_RDONLY);
        if (fd == -1) break;
        char buf[64];
        ssize_t n = read(fd, buf, sizeof(buf) - 1);
        close(fd);
        if (n > 0) {
            buf[n] = '\0';
            unsigned long freq = strtoul(buf, NULL, 10);
            core_freq[corecnt] = freq;
            if (freq > max_freq) max_freq = freq;
            if (freq < min_freq) min_freq = freq;
        }
        corecnt++;
    }

    CPU_ZERO(&s_bigcore_affinity_set);
    unsigned int set_count = 0;
    unsigned long threshold = (min_freq != ~0UL && max_freq > min_freq)
            ? (min_freq + (max_freq - min_freq) / 2)
            : max_freq;
    for (unsigned int i = 0; i < corecnt; i++) {
        if (core_freq[i] >= threshold && core_freq[i] > 0) {
            CPU_SET_S(i, CPU_SETSIZE, &s_bigcore_affinity_set);
            set_count++;
        }
    }
    if (set_count == 0 && corecnt > 0) {
        for (unsigned int i = 0; i < corecnt; i++) {
            CPU_SET_S(i, CPU_SETSIZE, &s_bigcore_affinity_set);
        }
    }
    s_has_affinity_set = true;
}

static void libre_make_big_core_affine(void) {
    if (t_big_core_affine) return;

    PFN_VOID_FUNC host_affine = (PFN_VOID_FUNC)dlsym(RTLD_DEFAULT, "make_big_core_affine");
    if (host_affine) {
        host_affine();
        t_big_core_affine = true;
        return;
    }

    pthread_mutex_lock(&s_affinity_mutex);
    create_bigcore_affinity_set_locked();
    pthread_mutex_unlock(&s_affinity_mutex);

    if (sched_setaffinity(0, sizeof(cpu_set_t), &s_bigcore_affinity_set) == 0) {
        t_big_core_affine = true;
    }
}

static uint16_t read_soc_id(void) {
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

static bool detect_is_flagship_adreno(void) {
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

static bool detect_is_adreno_7xx_8xx(void) {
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

static void init_adpf(void) {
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

static void resolve_mojoexec_symbols(void) {
    if (!s_pfn_mojoexec_acq_egl) {
        s_pfn_mojoexec_acq_egl = (PFN_MOJOEXEC_ACQ_HANDLE)dlsym(RTLD_DEFAULT, "mojoexec_acq_egl_handle");
        if (!s_pfn_mojoexec_acq_egl) {
            void* me = dlopen("libmojoexec.so", RTLD_NOLOAD);
            if (me) {
                s_pfn_mojoexec_acq_egl = (PFN_MOJOEXEC_ACQ_HANDLE)dlsym(me, "mojoexec_acq_egl_handle");
            }
        }
    }
    if (!s_pfn_mojoexec_acq_vulkan) {
        s_pfn_mojoexec_acq_vulkan = (PFN_MOJOEXEC_ACQ_HANDLE)dlsym(RTLD_DEFAULT, "mojoexec_acq_vulkan_handle");
        if (!s_pfn_mojoexec_acq_vulkan) {
            void* me = dlopen("libmojoexec.so", RTLD_NOLOAD);
            if (me) {
                s_pfn_mojoexec_acq_vulkan = (PFN_MOJOEXEC_ACQ_HANDLE)dlsym(me, "mojoexec_acq_vulkan_handle");
            }
        }
    }
}

static void refresh_egl_handles(void) {
    resolve_mojoexec_symbols();
    void* handle = s_pfn_mojoexec_acq_egl ? s_pfn_mojoexec_acq_egl() : NULL;
    if (!handle) {
        handle = dlopen("libEGL_mesa.so", RTLD_NOLOAD);
    }
    if (!handle) {
        handle = dlopen("libGL.so.1", RTLD_NOLOAD);
    }
    if (!handle) {
        handle = dlopen("libEGL.so", RTLD_NOLOAD);
    }
    if (handle && handle != s_current_egl_handle) {
        s_current_egl_handle = handle;

        PFNEGLGETPROCADDRESSPROC egpa = (PFNEGLGETPROCADDRESSPROC)dlsym(handle, "eglGetProcAddress");
        if (egpa && egpa != (PFNEGLGETPROCADDRESSPROC)&eglGetProcAddress &&
            egpa != (PFNEGLGETPROCADDRESSPROC)&libre_eglGetProcAddress) {
            s_real_eglGetProcAddress = egpa;
        }
        PFNGLGETSTRINGPROC glgs = (PFNGLGETSTRINGPROC)dlsym(handle, "glGetString");
        if (glgs && glgs != (PFNGLGETSTRINGPROC)&glGetString &&
            glgs != (PFNGLGETSTRINGPROC)&libre_glGetString) {
            s_real_glGetString = glgs;
        }
        PFNGLGETSTRINGIPROC glgsi = (PFNGLGETSTRINGIPROC)dlsym(handle, "glGetStringi");
        if (glgsi && glgsi != (PFNGLGETSTRINGIPROC)&glGetStringi &&
            glgsi != (PFNGLGETSTRINGIPROC)&libre_glGetStringi) {
            s_real_glGetStringi = glgsi;
        }
        PFNGLGETINTEGERVPROC glgi = (PFNGLGETINTEGERVPROC)dlsym(handle, "glGetIntegerv");
        if (glgi && glgi != (PFNGLGETINTEGERVPROC)&glGetIntegerv &&
            glgi != (PFNGLGETINTEGERVPROC)&libre_glGetIntegerv) {
            s_real_glGetIntegerv = glgi;
        }
        PFNEGLSWAPBUFFERSPROC eglsb = (PFNEGLSWAPBUFFERSPROC)dlsym(handle, "eglSwapBuffers");
        if (eglsb) {
            s_real_eglSwapBuffers = eglsb;
        }
        PFNEGLSWAPINTERVALPROC eglsi = (PFNEGLSWAPINTERVALPROC)dlsym(handle, "eglSwapInterval");
        if (eglsi) {
            s_real_eglSwapInterval = eglsi;
        }
    }
}

static void init_libremobile_pointers_internal(void) {
    const char* lm = getenv("LIBRE_MOBILE_ACTIVE");
    s_libre_mobile_active = (lm != NULL && (strcmp(lm, "1") == 0 || strcasecmp(lm, "true") == 0));

    refresh_egl_handles();

    if (!s_real_eglGetProcAddress) {
        PFNEGLGETPROCADDRESSPROC next_egpa = (PFNEGLGETPROCADDRESSPROC)dlsym(RTLD_NEXT, "eglGetProcAddress");
        if (next_egpa && next_egpa != (PFNEGLGETPROCADDRESSPROC)&eglGetProcAddress &&
            next_egpa != (PFNEGLGETPROCADDRESSPROC)&libre_eglGetProcAddress) {
            s_real_eglGetProcAddress = next_egpa;
        }
    }
    if (!s_real_eglGetProcAddress) {
        void* libegl = dlopen("libEGL.so", RTLD_GLOBAL | RTLD_LAZY);
        if (libegl) {
            PFNEGLGETPROCADDRESSPROC libegl_egpa = (PFNEGLGETPROCADDRESSPROC)dlsym(libegl, "eglGetProcAddress");
            if (libegl_egpa && libegl_egpa != (PFNEGLGETPROCADDRESSPROC)&eglGetProcAddress &&
                libegl_egpa != (PFNEGLGETPROCADDRESSPROC)&libre_eglGetProcAddress) {
                s_real_eglGetProcAddress = libegl_egpa;
            }
            if (!s_real_glGetString) {
                PFNGLGETSTRINGPROC libegl_glgs = (PFNGLGETSTRINGPROC)dlsym(libegl, "glGetString");
                if (libegl_glgs && libegl_glgs != (PFNGLGETSTRINGPROC)&glGetString &&
                    libegl_glgs != (PFNGLGETSTRINGPROC)&libre_glGetString) {
                    s_real_glGetString = libegl_glgs;
                }
            }
            if (!s_real_eglSwapBuffers) {
                s_real_eglSwapBuffers = (PFNEGLSWAPBUFFERSPROC)dlsym(libegl, "eglSwapBuffers");
            }
            if (!s_real_eglSwapInterval) {
                s_real_eglSwapInterval = (PFNEGLSWAPINTERVALPROC)dlsym(libegl, "eglSwapInterval");
            }
        }
    }
    if (!s_real_glGetString && s_real_eglGetProcAddress) {
        PFNGLGETSTRINGPROC egpa_glgs = (PFNGLGETSTRINGPROC)s_real_eglGetProcAddress("glGetString");
        if (egpa_glgs && egpa_glgs != (PFNGLGETSTRINGPROC)&glGetString &&
            egpa_glgs != (PFNGLGETSTRINGPROC)&libre_glGetString) {
            s_real_glGetString = egpa_glgs;
        }
    }
    if (!s_real_glGetString) {
        PFNGLGETSTRINGPROC next_glgs = (PFNGLGETSTRINGPROC)dlsym(RTLD_NEXT, "glGetString");
        if (next_glgs && next_glgs != (PFNGLGETSTRINGPROC)&glGetString &&
            next_glgs != (PFNGLGETSTRINGPROC)&libre_glGetString) {
            s_real_glGetString = next_glgs;
        }
    }
    if (!s_real_glGetStringi && s_real_eglGetProcAddress) {
        PFNGLGETSTRINGIPROC egpa_glgsi = (PFNGLGETSTRINGIPROC)s_real_eglGetProcAddress("glGetStringi");
        if (egpa_glgsi && egpa_glgsi != (PFNGLGETSTRINGIPROC)&glGetStringi &&
            egpa_glgsi != (PFNGLGETSTRINGIPROC)&libre_glGetStringi) {
            s_real_glGetStringi = egpa_glgsi;
        }
    }
    if (!s_real_glGetStringi) {
        PFNGLGETSTRINGIPROC next_glgsi = (PFNGLGETSTRINGIPROC)dlsym(RTLD_NEXT, "glGetStringi");
        if (next_glgsi && next_glgsi != (PFNGLGETSTRINGIPROC)&glGetStringi &&
            next_glgsi != (PFNGLGETSTRINGIPROC)&libre_glGetStringi) {
            s_real_glGetStringi = next_glgsi;
        }
    }
    if (!s_real_glGetIntegerv && s_real_eglGetProcAddress) {
        PFNGLGETINTEGERVPROC egpa_glgi = (PFNGLGETINTEGERVPROC)s_real_eglGetProcAddress("glGetIntegerv");
        if (egpa_glgi && egpa_glgi != (PFNGLGETINTEGERVPROC)&glGetIntegerv &&
            egpa_glgi != (PFNGLGETINTEGERVPROC)&libre_glGetIntegerv) {
            s_real_glGetIntegerv = egpa_glgi;
        }
    }
    if (!s_real_glGetIntegerv) {
        PFNGLGETINTEGERVPROC next_glgi = (PFNGLGETINTEGERVPROC)dlsym(RTLD_NEXT, "glGetIntegerv");
        if (next_glgi && next_glgi != (PFNGLGETINTEGERVPROC)&glGetIntegerv &&
            next_glgi != (PFNGLGETINTEGERVPROC)&libre_glGetIntegerv) {
            s_real_glGetIntegerv = next_glgi;
        }
    }

    init_adpf();
}

static inline void ensure_initialized(void) {
    pthread_once(&s_init_once, init_libremobile_pointers_internal);
}

static void ensure_real_gl_funcs(void) {
    if (s_real_glGetString && s_real_glGetStringi && s_real_glGetIntegerv) return;

    void* handles[4] = {
        s_current_egl_handle,
        dlopen("libGL.so", RTLD_NOLOAD),
        dlopen("libGL.so.1", RTLD_NOLOAD),
        dlopen("libGLESv2.so", RTLD_NOLOAD)
    };
    for (int i = 0; i < 4; i++) {
        void* h = handles[i];
        if (!h) continue;
        if (!s_real_glGetString) {
            PFNGLGETSTRINGPROC fn = (PFNGLGETSTRINGPROC)dlsym(h, "glGetString");
            if (fn && fn != (PFNGLGETSTRINGPROC)&glGetString && fn != (PFNGLGETSTRINGPROC)&libre_glGetString) {
                s_real_glGetString = fn;
            }
        }
        if (!s_real_glGetStringi) {
            PFNGLGETSTRINGIPROC fn = (PFNGLGETSTRINGIPROC)dlsym(h, "glGetStringi");
            if (fn && fn != (PFNGLGETSTRINGIPROC)&glGetStringi && fn != (PFNGLGETSTRINGIPROC)&libre_glGetStringi) {
                s_real_glGetStringi = fn;
            }
        }
        if (!s_real_glGetIntegerv) {
            PFNGLGETINTEGERVPROC fn = (PFNGLGETINTEGERVPROC)dlsym(h, "glGetIntegerv");
            if (fn && fn != (PFNGLGETINTEGERVPROC)&glGetIntegerv && fn != (PFNGLGETINTEGERVPROC)&libre_glGetIntegerv) {
                s_real_glGetIntegerv = fn;
            }
        }
    }
    if (!s_real_glGetString && s_real_eglGetProcAddress) {
        PFNGLGETSTRINGPROC fn = (PFNGLGETSTRINGPROC)s_real_eglGetProcAddress("glGetString");
        if (fn && fn != (PFNGLGETSTRINGPROC)&glGetString && fn != (PFNGLGETSTRINGPROC)&libre_glGetString) {
            s_real_glGetString = fn;
        }
    }
    if (!s_real_glGetStringi && s_real_eglGetProcAddress) {
        PFNGLGETSTRINGIPROC fn = (PFNGLGETSTRINGIPROC)s_real_eglGetProcAddress("glGetStringi");
        if (fn && fn != (PFNGLGETSTRINGIPROC)&glGetStringi && fn != (PFNGLGETSTRINGIPROC)&libre_glGetStringi) {
            s_real_glGetStringi = fn;
        }
    }
    if (!s_real_glGetIntegerv && s_real_eglGetProcAddress) {
        PFNGLGETINTEGERVPROC fn = (PFNGLGETINTEGERVPROC)s_real_eglGetProcAddress("glGetIntegerv");
        if (fn && fn != (PFNGLGETINTEGERVPROC)&glGetIntegerv && fn != (PFNGLGETINTEGERVPROC)&libre_glGetIntegerv) {
            s_real_glGetIntegerv = fn;
        }
    }
}

static char* build_merged_extensions_string(const char* base_exts) {
    size_t base_len = base_exts ? strlen(base_exts) : 0;
    size_t extra_len = 0;
    for (size_t i = 0; i < s_required_mod_ext_count; i++) {
        if (!has_extension_token(base_exts, s_required_mod_exts[i])) {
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
        if (!has_extension_token(base_exts, s_required_mod_exts[i])) {
            if (out[0] != '\0') strcat(out, " ");
            strcat(out, s_required_mod_exts[i]);
        }
    }
    return out;
}

static void compute_missing_exts_locked(GLint real_count) {
    if (real_count <= 0 || !s_real_glGetStringi) {
        for (size_t i = 0; i < s_required_mod_ext_count; i++) {
            s_missing_exts[i] = s_required_mod_exts[i];
        }
        s_missing_ext_count = s_required_mod_ext_count;
        s_cached_real_ext_count = real_count;
        return;
    }

    if (s_cached_real_ext_count == real_count) {
        return;
    }

    bool present[sizeof(s_required_mod_exts) / sizeof(s_required_mod_exts[0])];
    memset(present, 0, sizeof(present));

    for (GLint i = 0; i < real_count; i++) {
        const char* ext = (const char*)s_real_glGetStringi(GL_EXTENSIONS, i);
        if (!ext) continue;
        for (size_t j = 0; j < s_required_mod_ext_count; j++) {
            if (!present[j] && strcmp(ext, s_required_mod_exts[j]) == 0) {
                present[j] = true;
            }
        }
    }

    size_t missing = 0;
    for (size_t j = 0; j < s_required_mod_ext_count; j++) {
        if (!present[j]) {
            s_missing_exts[missing++] = s_required_mod_exts[j];
        }
    }
    s_missing_ext_count = missing;
    s_cached_real_ext_count = real_count;
}

static EGLBoolean libre_eglSwapBuffers_wrapper(EGLDisplay dpy, EGLSurface surf) {
    libre_adpf_report_swap();
    if (!s_real_eglSwapBuffers) {
        refresh_egl_handles();
        if (!s_real_eglSwapBuffers) {
            s_real_eglSwapBuffers = (PFNEGLSWAPBUFFERSPROC)dlsym(RTLD_NEXT, "eglSwapBuffers");
        }
    }
    if (s_real_eglSwapBuffers) {
        return s_real_eglSwapBuffers(dpy, surf);
    }
    return EGL_FALSE;
}

extern "C" __attribute__((visibility("default")))
const char* libre_get_version(void) {
    return LIBRE_MOBILE_VERSION_STR;
}

extern "C" __attribute__((visibility("default")))
const unsigned char* libre_glGetString(unsigned int name) {
    ensure_initialized();
    refresh_egl_handles();
    ensure_real_gl_funcs();

    if (!s_libre_mobile_active) {
        const char* lm = getenv("LIBRE_MOBILE_ACTIVE");
        if (lm != NULL && (strcmp(lm, "1") == 0 || strcasecmp(lm, "true") == 0)) {
            s_libre_mobile_active = true;
        }
    }

    if (s_libre_mobile_active && name == GL_RENDERER) {
        static const unsigned char s_libre_mobile_renderer[] = "Libre Mobile " LIBRE_MOBILE_VERSION_STR;
        return s_libre_mobile_renderer;
    }

    if (name == GL_EXTENSIONS) {
        const char* raw = s_real_glGetString ? (const char*)s_real_glGetString(GL_EXTENSIONS) : NULL;
        pthread_mutex_lock(&s_ext_mutex);
        if (raw && raw[0] != '\0') {
            if (!s_cached_ext_str) {
                s_cached_ext_str = build_merged_extensions_string(raw);
            }
            const unsigned char* cached = (const unsigned char*)s_cached_ext_str;
            pthread_mutex_unlock(&s_ext_mutex);
            if (cached) return cached;
        } else {
            pthread_mutex_unlock(&s_ext_mutex);
            static char* s_fallback_ext_str = NULL;
            pthread_mutex_lock(&s_ext_mutex);
            if (!s_fallback_ext_str) {
                s_fallback_ext_str = build_merged_extensions_string(NULL);
            }
            const unsigned char* fb = (const unsigned char*)s_fallback_ext_str;
            pthread_mutex_unlock(&s_ext_mutex);
            if (fb) return fb;
        }
    }

    if (s_real_glGetString) {
        const unsigned char* str = s_real_glGetString(name);
        if (str != NULL) return str;
    }

    if (name == GL_VENDOR) {
        static const unsigned char s_fallback_vendor[] = "Libre Launcher";
        return s_fallback_vendor;
    } else if (name == GL_RENDERER) {
        static const unsigned char s_fallback_renderer[] = "Libre Mobile " LIBRE_MOBILE_VERSION_STR;
        return s_fallback_renderer;
    } else if (name == GL_VERSION) {
        static const unsigned char s_fallback_version[] = "4.6.0 Libre Mobile " LIBRE_MOBILE_VERSION_STR;
        return s_fallback_version;
    } else if (name == GL_SHADING_LANGUAGE_VERSION) {
        static const unsigned char s_fallback_glsl[] = "4.60 Libre Mobile " LIBRE_MOBILE_VERSION_STR;
        return s_fallback_glsl;
    }
    static const unsigned char s_empty_str[] = "";
    return s_empty_str;
}

extern "C" __attribute__((visibility("default")))
const unsigned char* libre_glGetStringi(unsigned int name, int index) {
    ensure_initialized();
    refresh_egl_handles();
    ensure_real_gl_funcs();

    if (name == GL_EXTENSIONS && index >= 0) {
        GLint real_count = 0;
        if (s_real_glGetIntegerv) {
            s_real_glGetIntegerv(GL_NUM_EXTENSIONS, &real_count);
        }
        if (real_count < 0) real_count = 0;

        if (s_real_glGetStringi && index < real_count) {
            return s_real_glGetStringi(name, index);
        }

        pthread_mutex_lock(&s_ext_mutex);
        compute_missing_exts_locked(real_count);
        size_t extra_idx = (size_t)(index - real_count);
        const char* ext = (extra_idx < s_missing_ext_count) ? s_missing_exts[extra_idx] : NULL;
        pthread_mutex_unlock(&s_ext_mutex);

        if (ext) return (const unsigned char*)ext;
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
    ensure_real_gl_funcs();

    if (s_real_glGetIntegerv) {
        s_real_glGetIntegerv(pname, params);
    } else if (params) {
        *params = 0;
    }

    if (pname == GL_NUM_EXTENSIONS && params) {
        GLint real_count = *params > 0 ? *params : 0;
        pthread_mutex_lock(&s_ext_mutex);
        compute_missing_exts_locked(real_count);
        *params = real_count + (GLint)s_missing_ext_count;
        pthread_mutex_unlock(&s_ext_mutex);
    }
}

extern "C" __attribute__((visibility("default")))
const unsigned char* glGetString(unsigned int name) {
    return libre_glGetString(name);
}

extern "C" __attribute__((visibility("default")))
const unsigned char* glGetStringi(unsigned int name, int index) {
    return libre_glGetStringi(name, index);
}

extern "C" __attribute__((visibility("default")))
void glGetIntegerv(unsigned int pname, int* params) {
    libre_glGetIntegerv(pname, params);
}

extern "C" __attribute__((visibility("default")))
void libre_adpf_report_swap(void) {
    ensure_initialized();
    libre_make_big_core_affine();

    struct timespec now;
    clock_gettime(CLOCK_MONOTONIC, &now);

    int32_t tid = get_current_tid();

    pthread_mutex_lock(&s_adpf_mutex);
    if (s_pfn_createSession && s_adpf_manager) {
        if (!s_adpf_session_attempted) {
            s_adpf_session_attempted = true;
            s_adpf_session_tid = tid;
            s_adpf_session = s_pfn_createSession(s_adpf_manager, &tid, 1, s_adpf_target_duration_ns);
        } else if (tid != s_adpf_session_tid && s_pfn_closeSession) {
            /* Handle render thread recreation (e.g. VulkanMod swapchain / world reload) */
            if (s_adpf_session) {
                s_pfn_closeSession(s_adpf_session);
                s_adpf_session = NULL;
            }
            s_adpf_session_tid = tid;
            s_adpf_session = s_pfn_createSession(s_adpf_manager, &tid, 1, s_adpf_target_duration_ns);
            s_last_swap_time.tv_sec = 0;
            s_last_swap_time.tv_nsec = 0;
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
    s_last_swap_time = now;
    pthread_mutex_unlock(&s_adpf_mutex);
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
        void* host_sb = dlsym(RTLD_DEFAULT, "eglSwapBuffers");
        if (host_sb && host_sb != (void*)&libre_eglSwapBuffers_wrapper) {
            return host_sb;
        }
        return (void*)&libre_eglSwapBuffers_wrapper;
    }
    if (strcmp(procname, "eglSwapInterval") == 0) {
        void* host_si = dlsym(RTLD_DEFAULT, "eglSwapInterval");
        if (host_si) return host_si;
        if (s_real_eglSwapInterval) return (void*)s_real_eglSwapInterval;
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

extern "C" __attribute__((visibility("default")))
void libre_trim_memory(int level) {
    (void)level;
#if defined(__BIONIC__) && defined(M_PURGE)
    mallopt(M_PURGE, 0);
#endif
}

static void apply_fd_and_memory_optimizations(void) {
    /* Raise soft FD limit up to hard limit (capped at 65536) for VulkanMod sync FDs,
     * Distant Horizons SQLite/region DBs, Voxy LMDB/Zstd stores, and large modpacks. */
    struct rlimit rl;
    if (getrlimit(RLIMIT_NOFILE, &rl) == 0) {
        rlim_t target = rl.rlim_max;
        if (target == RLIM_INFINITY || target > 65536) {
            target = 65536;
        }
        if (rl.rlim_cur < target) {
            rl.rlim_cur = target;
            if (setrlimit(RLIMIT_NOFILE, &rl) == 0) {
                LOGI("Raised RLIMIT_NOFILE soft limit to %lu", (unsigned long)target);
            }
        }
    }

    /* Limit allocator arenas and encourage timely page decay for FerriteCore/ModernFix/LOD packs */
    setenv("MALLOC_ARENA_MAX", "2", 0);
#if defined(__BIONIC__) && defined(M_DECAY_TIME)
    mallopt(M_DECAY_TIME, 1);
#endif
}

extern "C" __attribute__((visibility("default")))
void libre_setup_mod_compat(void) {
    apply_fd_and_memory_optimizations();

    /* Sodium, Iris, ImmediatelyFast, Distant Horizons, and Voxy GLSL compatibility */
    setenv("allow_higher_compat_version", "true", 1);
    setenv("allow_glsl_extension_directive_midshader", "true", 1);
    setenv("allow_glsl_builtin_variable_redeclaration", "true", 1);
    setenv("allow_glsl_cross_stage_interpolation_mismatch", "true", 1);
    setenv("allow_glsl_layout_qualifier_on_function_parameters", "true", 1);
    setenv("force_glsl_extensions_warn", "true", 1);

    /* Persistent shader cache tuning to eliminate Sodium/Iris/VulkanMod pipeline stutter */
    setenv("MESA_DISK_CACHE_SINGLE_FILE", "1", 0);
    setenv("MESA_SHADER_CACHE_MAX_SIZE", "2048M", 0);
    setenv("MESA_GLSL_CACHE_MAX_SIZE", "2048M", 0);

    /* Mod compatibility environment hints */
    setenv("LIBRE_MOD_COMPAT_SOAK_DRAIN", "1", 1);
    setenv("LIBRE_MOD_COMPAT_SODIUM", "1", 1);
    setenv("LIBRE_MOD_COMPAT_IRIS", "1", 1);
    setenv("LIBRE_MOD_COMPAT_IMMEDIATELYFAST", "1", 1);
    setenv("LIBRE_MOD_COMPAT_VULKANMOD", "1", 1);
    setenv("LIBRE_MOD_COMPAT_VOXY_LOD", "1", 1);
    setenv("LIBRE_MOD_COMPAT_DH_LOD", "1", 1);
    setenv("LIBRE_MOD_COMPAT_BOBBY_LOD", "1", 1);
    setenv("LIBRE_MOD_COMPAT_FERRITECORE", "1", 1);
    setenv("LIBRE_MOD_COMPAT_MODERNFIX", "1", 1);
    setenv("LIBRE_MOD_COMPAT_LITHIUM", "1", 1);
    setenv("LIBRE_MOD_COMPAT_C2ME", "1", 1);
    setenv("LIBRE_MOD_COMPAT_MEMORY_TRIM", "1", 1);
    setenv("LIBRE_MOD_COMPAT_FLASHBACK", "1", 1);
    setenv("LIBRE_MOD_COMPAT_E4MC", "1", 1);
}

static uint32_t probe_vulkan_api_version(void) {
    resolve_mojoexec_symbols();
    void* vk = s_pfn_mojoexec_acq_vulkan ? s_pfn_mojoexec_acq_vulkan() : NULL;
    if (!vk) {
        vk = dlopen("libmjlvlk.so", RTLD_NOLOAD);
    }
    if (!vk) {
        vk = dlopen("libvulkan.so", RTLD_LAZY | RTLD_LOCAL);
    }
    if (!vk) return 0;

    PFN_VK_ENUM_INSTANCE_VER enum_ver = (PFN_VK_ENUM_INSTANCE_VER)dlsym(vk, "vkEnumerateInstanceVersion");
    if (!enum_ver) {
        PFN_VK_GET_INSTANCE_PROC_ADDR gipa = (PFN_VK_GET_INSTANCE_PROC_ADDR)dlsym(vk, "vkGetInstanceProcAddr");
        if (gipa) {
            enum_ver = (PFN_VK_ENUM_INSTANCE_VER)gipa(NULL, "vkEnumerateInstanceVersion");
        }
    }
    uint32_t version = 0;
    if (enum_ver && enum_ver(&version) == 0 && version != 0) {
        return version;
    }
    /* Vulkan 1.0 fallback if vkEnumerateInstanceVersion is absent */
    return (1U << 22);
}

static int setup_vulkanmod_internal(int isAdreno, int isMali, int isXclipse, bool explicit_vulkanmod) {
    apply_fd_and_memory_optimizations();
    libre_setup_mod_compat();

    uint32_t vk_ver = probe_vulkan_api_version();
    if (vk_ver != 0) {
        char ver_buf[32];
        snprintf(ver_buf, sizeof(ver_buf), "%u.%u",
                 VK_VERSION_MAJOR(vk_ver), VK_VERSION_MINOR(vk_ver));
        setenv("LIBRE_VULKANMOD_API_VERSION", ver_buf, 1);
        LOGI("VulkanMod compatibility active (Vulkan %s, Adreno=%d, Mali=%d, Xclipse=%d)",
             ver_buf, isAdreno, isMali, isXclipse);
    }

    setenv("VK_LOADER_DEBUG", "error", 0);
    setenv("MESA_VK_ABORT_ON_DEVICE_LOSS", "0", 0);
    setenv("MESA_DISK_CACHE_SINGLE_FILE", "1", 0);

    if (explicit_vulkanmod) {
        setenv("LIBRE_VULKANMOD_ACTIVE", "1", 1);
        setenv("LIBRE_UNCAPPED_FPS", "1", 1);
    }

    if (isAdreno) {
        bool isFlagship = detect_is_flagship_adreno();
        bool is7xx8xx = detect_is_adreno_7xx_8xx();
        unsetenv("FD_DEV_FEATURES");
        const char* existing_tu = getenv("TU_DEBUG");
        if (!existing_tu || existing_tu[0] == '\0') {
            unsetenv("TU_DEBUG");
        }
        const char* safe_wsi = getenv("LIBRE_VULKANMOD_SAFE_WSI");
        if (safe_wsi && (strcmp(safe_wsi, "1") == 0 || strcasecmp(safe_wsi, "true") == 0)) {
            setenv("MESA_VK_WSI_PRESENT_MODE", "fifo", 1);
        } else {
            setenv("MESA_VK_WSI_PRESENT_MODE", "mailbox", 0);
        }
        if (explicit_vulkanmod) {
            LOGI("VulkanMod Turnip/Adreno profile ready (flagship=%d, 7xx/8xx=%d)", isFlagship, is7xx8xx);
        }
    } else if (isMali) {
        unsetenv("FD_DEV_FEATURES");
        unsetenv("TU_DEBUG");
        /* Proprietary Mali Vulkan WSI often stalls on mailbox; prefer fifo for VulkanMod swapchain */
        if (explicit_vulkanmod) {
            setenv("LIBRE_VULKANMOD_PREFER_FIFO", "1", 1);
            setenv("MESA_VK_WSI_PRESENT_MODE", "fifo", 0);
        }
    } else if (isXclipse) {
        unsetenv("FD_DEV_FEATURES");
        unsetenv("TU_DEBUG");
        setenv("RADV_DEBUG", "nocompact", 0);
        setenv("MESA_VK_WSI_PRESENT_MODE", "mailbox", 0);
    } else {
        unsetenv("FD_DEV_FEATURES");
        unsetenv("TU_DEBUG");
    }

    return vk_ver != 0 ? 1 : 0;
}

extern "C" __attribute__((visibility("default")))
int libre_setup_vulkanmod(int isAdreno, int isMali, int isXclipse) {
    libre_make_big_core_affine();
    setpriority(PRIO_PROCESS, 0, -10);
    return setup_vulkanmod_internal(isAdreno, isMali, isXclipse, true);
}

static void apply_common_mobile_optimizations(void) {
    libre_make_big_core_affine();
    setpriority(PRIO_PROCESS, 0, -10);

    setenv("LIBRE_MOBILE_ACTIVE", "1", 1);
    s_libre_mobile_active = true;
    setenv("MESA_LOADER_DRIVER_OVERRIDE", "zink", 1);
    setenv("MESA_GLSL_VERSION_OVERRIDE", "460", 1);
    setenv("MESA_GL_VERSION_OVERRIDE", "4.6", 1);
    setenv("MESA_NO_ERROR", "1", 1);
    setenv("LIBGL_NOERROR", "1", 1);
    setenv("glsl_zero_init", "false", 1);
    setenv("mesa_glthread", "false", 1);
    setenv("vblank_mode", "0", 1);
    setenv("LIBRE_UNCAPPED_FPS", "1", 1);
    setenv("MESA_VK_WSI_PRESENT_MODE", "mailbox", 1);
    setenv("ZINK_DESCRIPTORS", "auto", 1);

    libre_setup_mod_compat();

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
           "+GL_KHR_debug "
           "+GL_ARB_debug_output "
           "+GL_ARB_base_instance "
           "+GL_ARB_draw_elements_base_vertex "
           "+GL_ARB_draw_indirect "
           "+GL_ARB_instanced_arrays "
           "+GL_ARB_sampler_objects "
           "+GL_ARB_texture_storage_multisample "
           "+GL_ARB_depth_buffer_float "
           "+GL_ARB_framebuffer_sRGB "
           "+GL_ARB_pixel_buffer_object "
           "+GL_ARB_texture_buffer_range "
           "+GL_ARB_vertex_type_2_10_10_10_rev "
           "+GL_ARB_half_float_vertex "
           "+GL_ARB_separate_shader_objects "
           "+GL_ARB_shading_language_420pack "
           "+GL_ARB_shader_bit_encoding "
           "+GL_ARB_texture_swizzle "
           "+GL_ARB_timer_query "
           "+GL_ARB_get_program_binary "
           "+GL_ARB_texture_view "
           "+GL_ARB_enhanced_layouts "
           "+GL_ARB_ES3_compatibility", 1);
}

extern "C" JNIEXPORT jboolean JNICALL
Java_git_artdeell_mojo_game_renderer_impl_LibreMobileRenderSpec_nativeIsFlagshipAdreno(
        JNIEnv *env,
        jclass clazz) {
    (void)env;
    (void)clazz;
    return detect_is_flagship_adreno() ? JNI_TRUE : JNI_FALSE;
}

extern "C" JNIEXPORT jboolean JNICALL
Java_git_artdeell_mojo_game_renderer_impl_LibreMobileRenderSpec_nativeSetupMobile(
        JNIEnv *env,
        jclass clazz,
        jboolean isAdreno,
        jboolean isMali,
        jboolean isXclipse) {
    (void)env;
    (void)clazz;
    LOGI("Activating Libre Mobile Universal Engine v%s (Adreno=%d, Mali=%d, Xclipse=%d)",
         LIBRE_MOBILE_VERSION_STR, isAdreno, isMali, isXclipse);

    apply_common_mobile_optimizations();
    setup_vulkanmod_internal(isAdreno, isMali, isXclipse, false);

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

extern "C" JNIEXPORT jboolean JNICALL
Java_git_artdeell_mojo_game_renderer_impl_LibreMobileRenderSpec_nativeSetupVulkanMod(
        JNIEnv *env,
        jclass clazz,
        jboolean isAdreno,
        jboolean isMali,
        jboolean isXclipse) {
    (void)env;
    (void)clazz;
    return libre_setup_vulkanmod(isAdreno ? 1 : 0, isMali ? 1 : 0, isXclipse ? 1 : 0) ? JNI_TRUE : JNI_FALSE;
}

extern "C" JNIEXPORT void JNICALL
Java_git_artdeell_mojo_game_renderer_impl_LibreMobileRenderSpec_nativeTrimMemory(
        JNIEnv *env,
        jclass clazz,
        jint level) {
    (void)env;
    (void)clazz;
    libre_trim_memory((int)level);
}
