#include "libremobile_internal.h"
#include "fsr1_mobile.h"
#include "shader_cache_prewarm.h"

#include <android/native_window.h>
#include <atomic>
#include <ctype.h>
#include <dlfcn.h>
#include <pthread.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <sys/resource.h>
#include <sys/system_properties.h>
#include <unistd.h>

namespace libre {

namespace {

using PFN_MOJOEXEC_ACQ_HANDLE = void* (*)(void);

pthread_mutex_t g_mojo_mutex = PTHREAD_MUTEX_INITIALIZER;
PFN_MOJOEXEC_ACQ_HANDLE g_pfn_mojoexec_acq_egl = nullptr;
PFN_MOJOEXEC_ACQ_HANDLE g_pfn_mojoexec_acq_vulkan = nullptr;
std::atomic<uint64_t> g_capability_mask{0};

const uint16_t kFlagshipSocIds[] = {
    339, 356, 361, 362, 367, 393, 400, 415, 439, 456, 457, 459, 482,
    501, 502, 519, 530, 531, 536, 540, 552, 557, 577, 603, 619, 621, 623,
    673, 674, 693, 709, 710,
    475, 499, 506, 507, 537, 538, 546, 591, 592, 608, 609,
    645, 646, 649, 655, 656, 681, 682, 686, 687, 697
};
constexpr size_t kFlagshipSocCount = sizeof(kFlagshipSocIds) / sizeof(kFlagshipSocIds[0]);

const uint16_t kAdreno7xx8xxSocIds[] = {
    457, 482, 519, 530, 531, 536, 540, 552, 557, 577, 603, 619, 621, 623, 673, 674, 693, 709, 710
};
constexpr size_t kAdreno7xx8xxSocCount = sizeof(kAdreno7xx8xxSocIds) / sizeof(kAdreno7xx8xxSocIds[0]);

const char* const kFlagshipPlatformNames[] = {
    "sm8150", "sm8250", "sm8350", "sm8450", "sm8475", "sm8550", "sm8650", "sm8735", "sm8750", "sm8850",
    "sm7475", "sm7675", "kona", "lahaina", "taro", "kalama", "pineapple", "sun", "canoe",
    "sm7325", "sm7350", "sm7435", "sm7450", "sm7550", "sm7635", "sm7750",
    "sm6435", "sm6450", "sm6475", "sm6635",
    "yupik", "cedros", "cape", "parrot", "crow", "volcano", "cliffs"
};
constexpr size_t kFlagshipPlatformCount = sizeof(kFlagshipPlatformNames) / sizeof(kFlagshipPlatformNames[0]);

const char* const kAdreno7xx8xxNames[] = {
    "sm8450", "sm8475", "sm8550", "sm8650", "sm8735", "sm8750", "sm8850",
    "sm7475", "sm7550", "sm7635", "sm7675", "sm7750",
    "taro", "cape", "kalama", "pineapple", "sun", "canoe", "volcano", "cliffs"
};
constexpr size_t kAdreno7xx8xxNameCount = sizeof(kAdreno7xx8xxNames) / sizeof(kAdreno7xx8xxNames[0]);

bool id_in_array(uint16_t id, const uint16_t* arr, size_t count) {
    for (size_t i = 0; i < count; ++i) {
        if (arr[i] == id) return true;
    }
    return false;
}

bool has_digit(const char* s) {
    for (; *s != '\0'; ++s) {
        if (isdigit(static_cast<unsigned char>(*s))) return true;
    }
    return false;
}

bool match_word_ci(const char* target, const char* needle) {
    size_t nlen = strlen(needle);
    if (nlen == 0) return false;
    const char* p = target;
    while ((p = strcasestr(p, needle)) != nullptr) {
        bool left_ok = (p == target || !isalnum(static_cast<unsigned char>(p[-1])));
        bool right_ok = !isalnum(static_cast<unsigned char>(p[nlen]));
        if (left_ok && right_ok) return true;
        p += 1;
    }
    return false;
}

bool str_in_list(const char* target, const char* const* list, size_t count) {
    if (!target || !target[0]) return false;
    for (size_t i = 0; i < count; ++i) {
        if (has_digit(list[i])) {
            if (strcasestr(target, list[i]) != nullptr) return true;
        } else {
            if (match_word_ci(target, list[i])) return true;
        }
    }
    return false;
}

uint16_t read_soc_id() {
    FILE* fp = fopen("/sys/devices/soc0/soc_id", "r");
    if (!fp) {
        fp = fopen("/sys/devices/system/soc/soc0/id", "r");
    }
    if (!fp) return 0;
    char buf[32];
    uint16_t id = 0;
    if (fgets(buf, sizeof(buf), fp) != nullptr) {
        id = static_cast<uint16_t>(atoi(buf));
    }
    fclose(fp);
    return id;
}

bool match_soc_properties(const char* const* names, size_t name_count) {
    static const char* const kPropKeys[] = {
        "ro.soc.model",
        "ro.board.platform",
        "ro.hardware.chipname",
        "ro.chipname",
        "ro.product.board",
        "ro.hardware"
    };
    char prop[PROP_VALUE_MAX];
    for (const char* key : kPropKeys) {
        if (__system_property_get(key, prop) > 0) {
            if (str_in_list(prop, names, name_count)) return true;
        }
    }
    return false;
}

void resolve_mojoexec_symbols_locked() {
    if (!g_pfn_mojoexec_acq_egl) {
        g_pfn_mojoexec_acq_egl = reinterpret_cast<PFN_MOJOEXEC_ACQ_HANDLE>(
            dlsym(RTLD_DEFAULT, "mojoexec_acq_egl_handle"));
        if (!g_pfn_mojoexec_acq_egl) {
            void* me = dlopen("libmojoexec.so", RTLD_NOLOAD);
            if (me) {
                g_pfn_mojoexec_acq_egl = reinterpret_cast<PFN_MOJOEXEC_ACQ_HANDLE>(
                    dlsym(me, "mojoexec_acq_egl_handle"));
            }
        }
    }
    if (!g_pfn_mojoexec_acq_vulkan) {
        g_pfn_mojoexec_acq_vulkan = reinterpret_cast<PFN_MOJOEXEC_ACQ_HANDLE>(
            dlsym(RTLD_DEFAULT, "mojoexec_acq_vulkan_handle"));
        if (!g_pfn_mojoexec_acq_vulkan) {
            void* me = dlopen("libmojoexec.so", RTLD_NOLOAD);
            if (me) {
                g_pfn_mojoexec_acq_vulkan = reinterpret_cast<PFN_MOJOEXEC_ACQ_HANDLE>(
                    dlsym(me, "mojoexec_acq_vulkan_handle"));
            }
        }
    }
}

void set_gl_compat_env_flags() {
    setenv("allow_higher_compat_version", "true", 0);
    setenv("allow_glsl_extension_directive_midshader", "true", 0);
    setenv("allow_glsl_builtin_variable_redeclaration", "true", 0);
    setenv("allow_glsl_cross_stage_interpolation_mismatch", "true", 0);
    setenv("allow_glsl_layout_qualifier_on_function_parameters", "true", 0);
    setenv("force_glsl_extensions_warn", "true", 0);

    const char* disk_disable = getenv("MESA_DISK_CACHE_DISABLE");
    const char* shader_disable = getenv("MESA_SHADER_CACHE_DISABLE");
    bool cache_disabled = (disk_disable && (strcmp(disk_disable, "1") == 0 || strcasecmp(disk_disable, "true") == 0)) ||
                          (shader_disable && (strcmp(shader_disable, "1") == 0 || strcasecmp(shader_disable, "true") == 0));
    if (!cache_disabled) {
        setenv("MESA_DISK_CACHE_SINGLE_FILE", "1", 0);
        setenv("MESA_SHADER_CACHE_MAX_SIZE", "512M", 0);
        setenv("MESA_GLSL_CACHE_MAX_SIZE", "512M", 0);
    }

    if (is_multidraw_disabled_env()) {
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
               "-GL_ARB_multi_draw_indirect "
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
               "+GL_ARB_ES3_compatibility", 0);
    } else {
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
               "+GL_ARB_ES3_compatibility", 0);
    }
}

void set_mod_compat_hints(uint32_t mods) {
    bool native_vk = is_native_vulkan_api_env();
    bool has_vm = (mods & MOD_VULKANMOD) != 0;
    setenv("LIBRE_MOD_COMPAT_SOAK_DRAIN", "1", 1);
    setenv("LIBRE_MOD_COMPAT_SODIUM", (has_vm || native_vk) ? "0" : "1", 1);
    setenv("LIBRE_MOD_COMPAT_IRIS", (has_vm || native_vk) ? "0" : "1", 1);
    setenv("LIBRE_MOD_COMPAT_IMMEDIATELYFAST", "1", 1);
    setenv("LIBRE_MOD_COMPAT_VULKANMOD", (has_vm && !(mods & (MOD_SODIUM | MOD_IRIS))) ? "1" : "0", 1);
    setenv("LIBRE_MOD_COMPAT_VOXY_LOD", "1", 1);
    setenv("LIBRE_MOD_COMPAT_DH_LOD", "1", 1);
    setenv("LIBRE_MOD_COMPAT_BOBBY_LOD", "1", 1);
    setenv("LIBRE_MOD_COMPAT_FERRITECORE", "1", 1);
    setenv("LIBRE_MOD_COMPAT_MODERNFIX", "1", 1);
    setenv("LIBRE_MOD_COMPAT_LITHIUM", "1", 1);
    setenv("LIBRE_MOD_COMPAT_C2ME", "1", 1);
    setenv("LIBRE_MOD_COMPAT_ENTITYCULLING", "1", 1);
    setenv("LIBRE_MOD_COMPAT_SKINLAYERS3D", "1", 1);
    setenv("LIBRE_MOD_COMPAT_MEMORY_TRIM", "1", 1);
    setenv("LIBRE_MOD_COMPAT_FLASHBACK", "1", 1);
    setenv("LIBRE_MOD_COMPAT_E4MC", "1", 1);
}

void apply_common_gl_optimizations(int isAdreno, int isMali, int isXclipse) {
    configure_sodium_gl_backend(isAdreno, isMali, isXclipse);
    set_gl_compat_env_flags();
}

void apply_gpu_profile(int isAdreno, int isMali, int isXclipse) {
    const char* force_vsync = getenv("FORCE_VSYNC");
    bool vsync_forced = force_vsync && (strcmp(force_vsync, "1") == 0 || strcasecmp(force_vsync, "true") == 0);
    const char* present_mode = vsync_forced ? "fifo" : "mailbox";

    if (isAdreno) {
        bool isFlagship = detect_is_flagship_adreno();
        bool is7xx8xx = detect_is_adreno_7xx_8xx();
        LOGI("Configuring %s Turnip profile (7xx/8xx=%d, present=%s)",
             isFlagship ? "Flagship Tuned" : "Mid-Range Standard", is7xx8xx, present_mode);
        setenv("MESA_VK_WSI_PRESENT_MODE", present_mode, 0);
        unsetenv("FD_DEV_FEATURES");
        const char* existing_tu = getenv("TU_DEBUG");
        if (!existing_tu || existing_tu[0] == '\0') {
            unsetenv("TU_DEBUG");
        }
    } else if (isMali) {
        LOGI("Configuring MediaTek / ARM Mali-Immortalis profile (present=%s)", present_mode);
        unsetenv("FD_DEV_FEATURES");
        unsetenv("TU_DEBUG");
        setenv("MESA_VK_WSI_PRESENT_MODE", present_mode, 0);
        setenv("ZINK_DEBUG", "compact", 0);
    } else if (isXclipse) {
        LOGI("Configuring Samsung Xclipse profile (present=%s)", present_mode);
        unsetenv("FD_DEV_FEATURES");
        unsetenv("TU_DEBUG");
        unsetenv("ZINK_DEBUG");
        unsetenv("RADV_DEBUG");
        setenv("MESA_VK_WSI_PRESENT_MODE", present_mode, 0);
        setenv("MESA_SHADER_CACHE_MAX_SIZE", "1024M", 0);
        setenv("MESA_GLSL_CACHE_MAX_SIZE", "1024M", 0);
    } else {
        unsetenv("FD_DEV_FEATURES");
        unsetenv("TU_DEBUG");
        setenv("MESA_VK_WSI_PRESENT_MODE", present_mode, 0);
    }
}

} // namespace

std::atomic<bool> g_user_settings_logged{false};

bool is_multidraw_disabled_env() {
    const char* v = getenv("LIBREMOBILE_DISABLE_MULTIDRAW");
    return v && (strcmp(v, "1") == 0 || strcasecmp(v, "true") == 0);
}

void log_user_settings_once(bool force_log) {
    bool expected = false;
    if (!force_log && !g_user_settings_logged.compare_exchange_strong(
            expected, true, std::memory_order_acq_rel, std::memory_order_relaxed)) {
        return;
    }
    if (force_log) {
        g_user_settings_logged.store(true, std::memory_order_release);
    }
    const char* gl_override = getenv("LIBREMOBILE_GL_VERSION_OVERRIDE");
    if (!gl_override || gl_override[0] == '\0') {
        gl_override = getenv("MESA_GL_VERSION_OVERRIDE");
    }
    if (!gl_override || gl_override[0] == '\0') {
        gl_override = "auto";
    }
    bool disable_md = is_multidraw_disabled_env();
    Fsr1Config fsr = fsr1_read_config_from_env();
    bool glsl_prec = (g_capability_mask.load(std::memory_order_acquire) & CAP_AUTO_GLSL_PRECISION) != 0;
    const char* sf_env = getenv("MESA_DISK_CACHE_SINGLE_FILE");
    const char* dis_env = getenv("MESA_DISK_CACHE_DISABLE");
    const char* sdis_env = getenv("MESA_SHADER_CACHE_DISABLE");
    bool cache_disabled = (dis_env && (strcmp(dis_env, "1") == 0 || strcasecmp(dis_env, "true") == 0)) ||
                          (sdis_env && (strcmp(sdis_env, "1") == 0 || strcasecmp(sdis_env, "true") == 0));
    bool single_file = !cache_disabled &&
                       (!sf_env || sf_env[0] == '\0' || strcmp(sf_env, "1") == 0 || strcasecmp(sf_env, "true") == 0);
    LOGI("gl_override=%s, disable_multidraw=%d, fsr1=%d, sharpness=%.2f, scale=%d%%, glsl_precision=%d, single_file_cache=%d",
         gl_override, disable_md ? 1 : 0, fsr.enabled ? 1 : 0, fsr.sharpness,
         fsr.scale_percent, glsl_prec ? 1 : 0, single_file ? 1 : 0);
}

bool detect_is_flagship_adreno() {
    uint16_t soc_id = read_soc_id();
    if (soc_id > 0 && id_in_array(soc_id, kFlagshipSocIds, kFlagshipSocCount)) {
        return true;
    }
    return match_soc_properties(kFlagshipPlatformNames, kFlagshipPlatformCount);
}

bool detect_is_adreno_7xx_8xx() {
    uint16_t soc_id = read_soc_id();
    if (soc_id > 0 && id_in_array(soc_id, kAdreno7xx8xxSocIds, kAdreno7xx8xxSocCount)) {
        return true;
    }
    return match_soc_properties(kAdreno7xx8xxNames, kAdreno7xx8xxNameCount);
}

void* acquire_mojoexec_egl_handle() {
    pthread_mutex_lock(&g_mojo_mutex);
    resolve_mojoexec_symbols_locked();
    PFN_MOJOEXEC_ACQ_HANDLE fn = g_pfn_mojoexec_acq_egl;
    pthread_mutex_unlock(&g_mojo_mutex);
    return fn ? fn() : nullptr;
}

void* acquire_mojoexec_vulkan_handle() {
    pthread_mutex_lock(&g_mojo_mutex);
    resolve_mojoexec_symbols_locked();
    PFN_MOJOEXEC_ACQ_HANDLE fn = g_pfn_mojoexec_acq_vulkan;
    pthread_mutex_unlock(&g_mojo_mutex);
    return fn ? fn() : nullptr;
}

__attribute__((constructor))
void libre_on_library_load() {
    LibreMobile_InitCapabilitiesFromEnv();
    log_user_settings_once(false);
    start_shader_cache_prewarm();
    ensure_perf_mods_scanned_before_init();
    uint32_t mods = __atomic_load_n(&active_perf_mods, __ATOMIC_ACQUIRE);
    bool native_vk = is_native_vulkan_api_env();
    if (mods == LIBRE_MOD_NONE && !native_vk) return;

    if (check_and_log_mod_conflict()) return;
    if (mods != LIBRE_MOD_NONE) {
        set_mod_compat_hints(mods);
    }
    if (mods & MOD_VULKANMOD) {
        unset_gl_translation_env_for_vulkanmod();
        setenv("LIBRE_VULKANMOD_ACTIVE", "1", 1);
        setenv("LIBRE_VULKANMOD_ICD_BYPASS", "1", 1);
        invalidate_vk_bypass_cache();
    } else if (native_vk) {
        unset_gl_translation_env_for_vulkanmod();
        setenv("LIBRE_VULKANMOD_ICD_BYPASS", "1", 1);
        invalidate_vk_bypass_cache();
    }
    if (mods & (MOD_LITHIUM | MOD_C2ME | MOD_ENTITYCULLING | MOD_E4MC)) {
        libre_bind_worker_threads(LIBRE_THREAD_TIER_AUTO);
    }
    if (mods & MOD_E4MC) {
        libre_tune_active_sockets();
    }
}

__attribute__((destructor))
void libre_on_library_unload() {
    fsr1_reset_state();
    stop_background_affinity_worker();
    stop_shader_cache_prewarm();
}

} // namespace libre

LIBRE_EXPORT const char* libre_get_version(void) {
    return LIBRE_MOBILE_VERSION_STR;
}

LIBRE_EXPORT void libre_start_shader_cache_prewarm(void) {
    libre::start_shader_cache_prewarm();
}

LIBRE_EXPORT void LibreMobile_SetCapabilityMask(uint64_t mask) {
    libre::g_capability_mask.store(mask, std::memory_order_release);
}

LIBRE_EXPORT uint64_t LibreMobile_GetActiveCapabilities(void) {
    return libre::g_capability_mask.load(std::memory_order_acquire);
}

LIBRE_EXPORT uint64_t LibreMobile_InitCapabilitiesFromEnv(void) {
    uint64_t caps = libre::g_capability_mask.load(std::memory_order_acquire);
    const char* mask_env = getenv("LIBREMOBILE_CAP_MASK");
    if (mask_env && mask_env[0] != '\0') {
        char* endptr = nullptr;
        unsigned long long parsed = strtoull(mask_env, &endptr, 0);
        if (endptr != mask_env) {
            caps |= static_cast<uint64_t>(parsed);
        }
    }
    const char* prec_env = getenv("LIBREMOBILE_GLSL_PRECISION");
    if (prec_env && prec_env[0] != '\0') {
        if (strcmp(prec_env, "0") == 0 || strcasecmp(prec_env, "false") == 0) {
            caps &= ~CAP_AUTO_GLSL_PRECISION;
        } else if (strcmp(prec_env, "1") == 0 || strcasecmp(prec_env, "true") == 0) {
            caps |= CAP_AUTO_GLSL_PRECISION;
        }
    }
    libre::g_capability_mask.store(caps, std::memory_order_release);
    return caps;
}

LIBRE_EXPORT void libre_setup_mod_compat(void) {
    libre::ensure_perf_mods_scanned_before_init();
    if (libre::check_and_log_mod_conflict()) {
        return;
    }

    uint32_t mods = __atomic_load_n(&active_perf_mods, __ATOMIC_ACQUIRE);
    libre::apply_fd_and_memory_optimizations();
    if (mods & MOD_FERRITECORE) {
        libre::apply_ferritecore_memory_tuning();
    }
    if (mods & MOD_MODERNFIX) {
        libre::apply_modernfix_memory_tuning();
    }
    if (mods & MOD_LITHIUM) {
        libre::apply_lithium_thread_tuning();
    }
    if (mods & (MOD_C2ME | MOD_ENTITYCULLING)) {
        libre::apply_c2me_and_culling_affinity();
    }
    if (mods & MOD_E4MC) {
        libre::apply_e4mc_tuning();
    }

    libre::set_mod_compat_hints(mods);

    if ((mods & MOD_VULKANMOD) || libre::is_native_vulkan_api_env()) {
        libre::unset_gl_translation_env_for_vulkanmod();
        setenv("LIBRE_VULKANMOD_ICD_BYPASS", "1", 1);
        libre::invalidate_vk_bypass_cache();
        setenv("MESA_DISK_CACHE_SINGLE_FILE", "1", 0);
        setenv("MESA_SHADER_CACHE_MAX_SIZE", "512M", 0);
        setenv("MESA_GLSL_CACHE_MAX_SIZE", "512M", 0);
        return;
    }

    libre::set_gl_compat_env_flags();
}

LIBRE_EXPORT int libre_setup_vulkanmod(int isAdreno, int isMali, int isXclipse) {
    libre::ensure_perf_mods_scanned_before_init();
    if (libre::check_and_log_mod_conflict() || libre::check_and_log_vulkan_iris_conflict()) {
        return 0;
    }

    libre::make_big_core_affine();
    setpriority(PRIO_PROCESS, 0, -10);

    uint32_t mods = __atomic_load_n(&active_perf_mods, __ATOMIC_ACQUIRE);
    if (mods & MOD_FERRITECORE) {
        libre::apply_ferritecore_memory_tuning();
    }
    if (mods & MOD_MODERNFIX) {
        libre::apply_modernfix_memory_tuning();
    }
    if (mods & MOD_LITHIUM) {
        libre::apply_lithium_thread_tuning();
    }
    if (mods & (MOD_C2ME | MOD_ENTITYCULLING)) {
        libre::apply_c2me_and_culling_affinity();
    }
    if (mods & MOD_E4MC) {
        libre::apply_e4mc_tuning();
    }

    libre::set_mod_compat_hints(mods | MOD_VULKANMOD);
    return libre::prepare_vulkanmod_fastpath(isAdreno, isMali, isXclipse, true);
}

LIBRE_EXPORT JNIEXPORT jboolean JNICALL
Java_git_artdeell_mojo_game_renderer_impl_LibreMobileRenderSpec_nativeIsFlagshipAdreno(
        JNIEnv *env,
        jclass clazz) {
    (void)env;
    (void)clazz;
    return libre::detect_is_flagship_adreno() ? JNI_TRUE : JNI_FALSE;
}

LIBRE_EXPORT JNIEXPORT jboolean JNICALL
Java_git_artdeell_mojo_game_renderer_impl_LibreMobileRenderSpec_nativeSetupMobile(
        JNIEnv *env,
        jclass clazz,
        jboolean isAdreno,
        jboolean isMali,
        jboolean isXclipse) {
    (void)env;
    (void)clazz;

    libre::ensure_perf_mods_scanned_before_init();
    if (libre::check_and_log_mod_conflict()) {
        return JNI_FALSE;
    }

    uint64_t active_caps = LibreMobile_InitCapabilitiesFromEnv();
    libre::log_user_settings_once(true);
    uint32_t mods = __atomic_load_n(&active_perf_mods, __ATOMIC_ACQUIRE);
    LOGI("Activating LibreMobile Engine v%s (Adreno=%d, Mali=%d, Xclipse=%d, mods=0x%x, caps=0x%llx)",
         LIBRE_MOBILE_VERSION_STR, isAdreno, isMali, isXclipse, mods,
         static_cast<unsigned long long>(active_caps));

    libre::make_big_core_affine();
    setpriority(PRIO_PROCESS, 0, -10);
    libre::apply_fd_and_memory_optimizations();

    if (mods & MOD_FERRITECORE) {
        libre::apply_ferritecore_memory_tuning();
    }
    if (mods & MOD_MODERNFIX) {
        libre::apply_modernfix_memory_tuning();
    }
    if (mods & MOD_LITHIUM) {
        libre::apply_lithium_thread_tuning();
    }
    if (mods & (MOD_C2ME | MOD_ENTITYCULLING)) {
        libre::apply_c2me_and_culling_affinity();
    }
    if (mods & MOD_E4MC) {
        libre::apply_e4mc_tuning();
    }

    if ((mods & MOD_VULKANMOD) || libre::is_native_vulkan_api_env()) {
        LOGI("Routing directly to native Vulkan fast-path (VulkanMod=%d, skipping GL/EGL/ANGLE/MobileGlues/Zink)",
             (mods & MOD_VULKANMOD) ? 1 : 0);
        libre::set_mod_compat_hints(mods);
        int ok = libre::prepare_vulkanmod_fastpath(isAdreno ? 1 : 0, isMali ? 1 : 0, isXclipse ? 1 : 0, true);
        return ok ? JNI_TRUE : JNI_FALSE;
    }

    libre::apply_common_gl_optimizations(isAdreno ? 1 : 0, isMali ? 1 : 0, isXclipse ? 1 : 0);
    libre::set_mod_compat_hints(mods);
    libre::apply_gpu_profile(isAdreno ? 1 : 0, isMali ? 1 : 0, isXclipse ? 1 : 0);

    const char* backend = getenv("LIBRE_SODIUM_BACKEND");
    if (!backend || strcasecmp(backend, "mobileglues") != 0) {
        libre::prepare_vulkanmod_fastpath(isAdreno ? 1 : 0, isMali ? 1 : 0, isXclipse ? 1 : 0, false);
    }

    return JNI_TRUE;
}

LIBRE_EXPORT JNIEXPORT jboolean JNICALL
Java_git_artdeell_mojo_game_renderer_impl_LibreMobileRenderSpec_nativeSetupSnapdragon(
        JNIEnv *env,
        jclass clazz) {
    return Java_git_artdeell_mojo_game_renderer_impl_LibreMobileRenderSpec_nativeSetupMobile(
            env, clazz, JNI_TRUE, JNI_FALSE, JNI_FALSE);
}

LIBRE_EXPORT JNIEXPORT jboolean JNICALL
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

LIBRE_EXPORT JNIEXPORT void JNICALL
Java_git_artdeell_mojo_game_renderer_impl_LibreMobileRenderSpec_nativeTrimMemory(
        JNIEnv *env,
        jclass clazz,
        jint level) {
    (void)env;
    (void)clazz;
    libre_trim_memory(static_cast<int>(level));
}

LIBRE_EXPORT JNIEXPORT jint JNICALL
Java_git_artdeell_mojo_game_renderer_impl_LibreMobileRenderSpec_nativeScanPerfMods(
        JNIEnv *env,
        jclass clazz,
        jstring modsOrProfileDir) {
    (void)clazz;
    const char* path = nullptr;
    if (env && modsOrProfileDir) {
        path = env->GetStringUTFChars(modsOrProfileDir, nullptr);
    }
    uint32_t mask = libre_scan_perf_mods(path);
    if (env && modsOrProfileDir && path) {
        env->ReleaseStringUTFChars(modsOrProfileDir, path);
    }
    return static_cast<jint>(mask);
}

LIBRE_EXPORT JNIEXPORT jint JNICALL
Java_git_artdeell_mojo_game_renderer_impl_LibreMobileRenderSpec_nativeGetActivePerfMods(
        JNIEnv *env,
        jclass clazz) {
    (void)env;
    (void)clazz;
    return static_cast<jint>(libre_get_active_perf_mods());
}

LIBRE_EXPORT JNIEXPORT jboolean JNICALL
Java_git_artdeell_mojo_game_renderer_impl_LibreMobileRenderSpec_nativeSetupVulkanSurface(
        JNIEnv *env,
        jclass clazz,
        jobject surface,
        jboolean isAdreno,
        jboolean isMali,
        jboolean isXclipse) {
    (void)clazz;
    ANativeWindow* window = nullptr;
    using PFN_ANativeWindow_fromSurface = ANativeWindow* (*)(JNIEnv*, jobject);
    using PFN_ANativeWindow_release = void (*)(ANativeWindow*);
    PFN_ANativeWindow_release fn_release = nullptr;

    if (env && surface) {
        void* libandroid = dlopen("libandroid.so", RTLD_NOLOAD);
        if (!libandroid) {
            libandroid = dlopen("libandroid.so", RTLD_NOW | RTLD_LOCAL);
        }
        if (libandroid) {
            auto fn_from_surface = reinterpret_cast<PFN_ANativeWindow_fromSurface>(
                dlsym(libandroid, "ANativeWindow_fromSurface"));
            fn_release = reinterpret_cast<PFN_ANativeWindow_release>(
                dlsym(libandroid, "ANativeWindow_release"));
            if (fn_from_surface) {
                window = fn_from_surface(env, surface);
            }
        }
    }
    int ok = libre_vulkan_init_and_attach_window(
        window, isAdreno ? 1 : 0, isMali ? 1 : 0, isXclipse ? 1 : 0);
    if (window && fn_release) {
        fn_release(window);
    }
    return ok ? JNI_TRUE : JNI_FALSE;
}

LIBRE_EXPORT JNIEXPORT jint JNICALL
Java_git_artdeell_mojo_game_renderer_impl_LibreMobileRenderSpec_nativePinWorkerThreads(
        JNIEnv *env,
        jclass clazz) {
    (void)env;
    (void)clazz;
    return static_cast<jint>(libre_pin_worker_threads());
}

LIBRE_EXPORT JNIEXPORT jint JNICALL
Java_git_artdeell_mojo_game_renderer_impl_LibreMobileRenderSpec_nativeBindWorkerThreads(
        JNIEnv *env,
        jclass clazz) {
    (void)env;
    (void)clazz;
    return static_cast<jint>(libre_bind_worker_threads(LIBRE_THREAD_TIER_AUTO));
}

LIBRE_EXPORT JNIEXPORT void JNICALL
Java_git_artdeell_mojo_game_renderer_impl_LibreMobileRenderSpec_nativeAdviseOffheapBuffer(
        JNIEnv *env,
        jclass clazz,
        jobject directBuffer,
        jboolean isHot) {
    (void)clazz;
    if (!env || !directBuffer) return;
    void* addr = env->GetDirectBufferAddress(directBuffer);
    jlong cap = env->GetDirectBufferCapacity(directBuffer);
    if (addr && cap > 0) {
        libre_advise_offheap_buffer(addr, static_cast<size_t>(cap), isHot ? 1 : 0);
    }
}

LIBRE_EXPORT JNIEXPORT void JNICALL
Java_git_artdeell_mojo_game_renderer_impl_LibreMobileRenderSpec_nativeEvictOffheapBuffer(
        JNIEnv *env,
        jclass clazz,
        jobject directBuffer) {
    (void)clazz;
    if (!env || !directBuffer) return;
    void* addr = env->GetDirectBufferAddress(directBuffer);
    jlong cap = env->GetDirectBufferCapacity(directBuffer);
    if (addr && cap > 0) {
        libre_evict_offheap_buffer(addr, static_cast<size_t>(cap));
    }
}

LIBRE_EXPORT JNIEXPORT jboolean JNICALL
Java_git_artdeell_mojo_game_renderer_impl_LibreMobileRenderSpec_nativeTuneSocket(
        JNIEnv *env,
        jclass clazz,
        jint sockfd) {
    (void)env;
    (void)clazz;
    return libre_tune_socket_fd(static_cast<int>(sockfd)) ? JNI_TRUE : JNI_FALSE;
}

LIBRE_EXPORT JNIEXPORT void JNICALL
Java_git_artdeell_mojo_game_renderer_impl_LibreMobileRenderSpec_nativeSetCapabilityMask(
        JNIEnv *env,
        jclass clazz,
        jlong mask) {
    (void)env;
    (void)clazz;
    LibreMobile_SetCapabilityMask(static_cast<uint64_t>(mask));
}

LIBRE_EXPORT JNIEXPORT jlong JNICALL
Java_git_artdeell_mojo_game_renderer_impl_LibreMobileRenderSpec_nativeGetActiveCapabilities(
        JNIEnv *env,
        jclass clazz) {
    (void)env;
    (void)clazz;
    return static_cast<jlong>(LibreMobile_GetActiveCapabilities());
}
