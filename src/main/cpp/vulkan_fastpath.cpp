#define VK_NO_PROTOTYPES 1

#include "libremobile_internal.h"

#include <android/native_window.h>
#include <dlfcn.h>
#include <limits.h>
#include <pthread.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <vulkan/vulkan.h>
#include <vulkan/vulkan_android.h>

#ifndef VK_API_VERSION_1_4
#define VK_API_VERSION_1_4 VK_MAKE_API_VERSION(0, 1, 4, 0)
#endif

#ifndef VK_VERSION_MAJOR
#define VK_VERSION_MAJOR(v) (((uint32_t)(v)) >> 22)
#define VK_VERSION_MINOR(v) ((((uint32_t)(v)) >> 12) & 0x3FFU)
#define VK_VERSION_PATCH(v) (((uint32_t)(v)) & 0xFFFU)
#endif

#if defined(VK_VERSION_1_4)
using LibreVkPhysicalDeviceVulkan14Features = VkPhysicalDeviceVulkan14Features;
static constexpr VkStructureType kStructTypeVulkan14Features = VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_VULKAN_1_4_FEATURES;
#else
static constexpr VkStructureType kStructTypeVulkan14Features = static_cast<VkStructureType>(55);
struct LibreVkPhysicalDeviceVulkan14Features {
    VkStructureType sType;
    void*           pNext;
    VkBool32        globalPriorityQuery;
    VkBool32        shaderSubgroupRotate;
    VkBool32        shaderSubgroupRotateClustered;
    VkBool32        shaderFloatControls2;
    VkBool32        shaderExpectAssume;
    VkBool32        rectangularLines;
    VkBool32        bresenhamLines;
    VkBool32        smoothLines;
    VkBool32        stippledRectangularLines;
    VkBool32        stippledBresenhamLines;
    VkBool32        stippledSmoothLines;
    VkBool32        vertexAttributeInstanceRateDivisor;
    VkBool32        vertexAttributeInstanceRateZeroDivisor;
    VkBool32        indexTypeUint8;
    VkBool32        dynamicRenderingLocalRead;
    VkBool32        maintenance5;
    VkBool32        maintenance6;
    VkBool32        pipelineProtectedAccess;
    VkBool32        pipelineRobustness;
    VkBool32        hostImageCopy;
    VkBool32        pushDescriptor;
};
#endif

LIBRE_EXPORT PFN_vkVoidFunction VKAPI_CALL vkGetInstanceProcAddr(VkInstance instance, const char* pName);
LIBRE_EXPORT PFN_vkVoidFunction VKAPI_CALL vkGetDeviceProcAddr(VkDevice device, const char* pName);

namespace libre {

namespace {

pthread_mutex_t g_vk_mutex = PTHREAD_MUTEX_INITIALIZER;

void* g_vk_driver_handle = nullptr;
bool g_is_adreno_hint = false;
PFN_vkGetInstanceProcAddr g_real_vkGetInstanceProcAddr = nullptr;
PFN_vkGetDeviceProcAddr g_real_vkGetDeviceProcAddr = nullptr;
PFN_vkEnumerateInstanceVersion g_real_vkEnumerateInstanceVersion = nullptr;
PFN_vkCreateInstance g_real_vkCreateInstance = nullptr;
PFN_vkDestroyInstance g_real_vkDestroyInstance = nullptr;
PFN_vkCreateDevice g_real_vkCreateDevice = nullptr;
PFN_vkDestroyDevice g_real_vkDestroyDevice = nullptr;
PFN_vkEnumeratePhysicalDevices g_real_vkEnumeratePhysicalDevices = nullptr;
PFN_vkGetPhysicalDeviceProperties g_real_vkGetPhysicalDeviceProperties = nullptr;
PFN_vkGetPhysicalDeviceProperties2 g_real_vkGetPhysicalDeviceProperties2 = nullptr;
PFN_vkGetPhysicalDeviceProperties2 g_real_vkGetPhysicalDeviceProperties2KHR = nullptr;

struct LibreVkBaseOutStructure {
    int32_t sType;
    void* pNext;
};

struct LibreVkPhysicalDeviceDriverProperties {
    int32_t sType;
    void* pNext;
    uint32_t driverID;
    char driverName[256];
    char driverInfo[256];
    uint8_t conformanceVersion[4];
};

void trim_vk_driver_props(VkPhysicalDeviceProperties2* pProperties2) {
    if (!pProperties2) return;
    auto* cur = static_cast<LibreVkBaseOutStructure*>(pProperties2->pNext);
    while (cur != nullptr) {
        // VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_DRIVER_PROPERTIES = 1000196001
        if (cur->sType == 1000196001) {
            auto* dp = reinterpret_cast<LibreVkPhysicalDeviceDriverProperties*>(cur);
            dp->driverInfo[0] = '\0';
        }
        cur = static_cast<LibreVkBaseOutStructure*>(cur->pNext);
    }
}

void brand_vk_device_name(char device_name[VK_MAX_PHYSICAL_DEVICE_NAME_SIZE]) {
    if (!device_name) return;
    if (strstr(device_name, "LibreMobile-") != nullptr) return;
    char orig[VK_MAX_PHYSICAL_DEVICE_NAME_SIZE];
    snprintf(orig, sizeof(orig), "%s", device_name);
    if (orig[0] != '\0') {
        snprintf(device_name, VK_MAX_PHYSICAL_DEVICE_NAME_SIZE,
                 "LibreMobile-%s | %s", LIBRE_MOBILE_VERSION_STR, orig);
    } else {
        snprintf(device_name, VK_MAX_PHYSICAL_DEVICE_NAME_SIZE,
                 "LibreMobile-%s", LIBRE_MOBILE_VERSION_STR);
    }
}

bool is_branding_active() {
    const char* lm = getenv("LIBRE_MOBILE_ACTIVE");
    return !(lm && (strcmp(lm, "0") == 0 || strcasecmp(lm, "false") == 0));
}

void VKAPI_CALL hook_vkGetPhysicalDeviceProperties(
        VkPhysicalDevice physicalDevice,
        VkPhysicalDeviceProperties* pProperties) {
    pthread_mutex_lock(&g_vk_mutex);
    PFN_vkGetPhysicalDeviceProperties fn = g_real_vkGetPhysicalDeviceProperties;
    pthread_mutex_unlock(&g_vk_mutex);
    if (!fn) return;
    fn(physicalDevice, pProperties);
    if (pProperties && is_branding_active()) {
        brand_vk_device_name(pProperties->deviceName);
    }
}

void VKAPI_CALL hook_vkGetPhysicalDeviceProperties2(
        VkPhysicalDevice physicalDevice,
        VkPhysicalDeviceProperties2* pProperties) {
    pthread_mutex_lock(&g_vk_mutex);
    PFN_vkGetPhysicalDeviceProperties2 fn = g_real_vkGetPhysicalDeviceProperties2;
    pthread_mutex_unlock(&g_vk_mutex);
    if (!fn) return;
    fn(physicalDevice, pProperties);
    if (pProperties && is_branding_active()) {
        brand_vk_device_name(pProperties->properties.deviceName);
        trim_vk_driver_props(pProperties);
    }
}

void VKAPI_CALL hook_vkGetPhysicalDeviceProperties2KHR(
        VkPhysicalDevice physicalDevice,
        VkPhysicalDeviceProperties2* pProperties) {
    pthread_mutex_lock(&g_vk_mutex);
    PFN_vkGetPhysicalDeviceProperties2 fn = g_real_vkGetPhysicalDeviceProperties2KHR;
    pthread_mutex_unlock(&g_vk_mutex);
    if (!fn) return;
    fn(physicalDevice, pProperties);
    if (pProperties && is_branding_active()) {
        brand_vk_device_name(pProperties->properties.deviceName);
        trim_vk_driver_props(pProperties);
    }
}

uint32_t g_negotiated_vk_version = 0;
VkPresentModeKHR g_preferred_present_mode = VK_PRESENT_MODE_FIFO_KHR;

VkInstance g_owned_instance = VK_NULL_HANDLE;
VkSurfaceKHR g_owned_surface = VK_NULL_HANDLE;
PFN_vkDestroySurfaceKHR g_owned_destroy_surface = nullptr;
PFN_vkDestroyInstance g_owned_destroy_instance = nullptr;

struct TrackedVkInstance {
    VkInstance instance;
    PFN_vkDestroyInstance destroy_instance;
    PFN_vkEnumeratePhysicalDevices enum_phys;
    PFN_vkGetPhysicalDeviceProperties get_phys_props;
    PFN_vkGetPhysicalDeviceProperties2 get_phys_props2;
    PFN_vkGetPhysicalDeviceFeatures get_phys_feats;
    PFN_vkGetPhysicalDeviceFeatures2 get_phys_feats2;
    PFN_vkEnumerateDeviceExtensionProperties enum_dev_exts;
    PFN_vkGetPhysicalDeviceSurfaceCapabilitiesKHR get_surface_caps;
    PFN_vkGetPhysicalDeviceSurfacePresentModesKHR get_present_modes;
};

struct TrackedVkDevice {
    VkDevice device;
    VkInstance instance;
    VkPhysicalDevice physical_device;
    PFN_vkGetDeviceProcAddr real_gdpa;
    PFN_vkCreateSwapchainKHR real_create_swapchain;
    PFN_vkCreateImage real_create_image;
    PFN_vkQueuePresentKHR real_queue_present;
    PFN_vkDestroyDevice real_destroy_device;
};

constexpr size_t kMaxTrackedInstances = 8;
constexpr size_t kMaxTrackedDevices = 16;
TrackedVkInstance g_tracked_instances[kMaxTrackedInstances] = {};
TrackedVkDevice g_tracked_devices[kMaxTrackedDevices] = {};

bool is_truthy_env(const char* val) {
    return val && (strcmp(val, "1") == 0 || strcasecmp(val, "true") == 0);
}

bool ends_with_ci(const char* str, const char* suffix) {
    if (!str || !suffix) return false;
    size_t slen = strlen(str);
    size_t suflen = strlen(suffix);
    if (slen < suflen) return false;
    return strcasecmp(str + slen - suflen, suffix) == 0;
}

bool extract_icd_library_path_from_json(const char* json_path, char* out_path, size_t out_cap) {
    FILE* fp = fopen(json_path, "rb");
    if (!fp) return false;
    char buf[4096];
    size_t n = fread(buf, 1, sizeof(buf) - 1, fp);
    fclose(fp);
    buf[n] = '\0';

    const char* key = strstr(buf, "\"library_path\"");
    if (!key) return false;
    const char* p = key + strlen("\"library_path\"");
    while (*p == ' ' || *p == '\t' || *p == '\r' || *p == '\n' || *p == ':') ++p;
    if (*p != '\"') return false;
    ++p;

    char raw_lib[PATH_MAX];
    size_t i = 0;
    while (*p != '\0' && *p != '\"' && i + 1 < sizeof(raw_lib)) {
        if (*p == '\\' && p[1] != '\0') ++p;
        raw_lib[i++] = *p++;
    }
    raw_lib[i] = '\0';
    if (raw_lib[0] == '\0') return false;

    if (raw_lib[0] == '/' || strchr(raw_lib, '/') == nullptr) {
        snprintf(out_path, out_cap, "%s", raw_lib);
        return true;
    }

    const char* slash = strrchr(json_path, '/');
    if (slash) {
        size_t dir_len = static_cast<size_t>(slash - json_path);
        if (dir_len + 1 + strlen(raw_lib) < out_cap) {
            memcpy(out_path, json_path, dir_len);
            out_path[dir_len] = '/';
            snprintf(out_path + dir_len + 1, out_cap - dir_len - 1, "%s", raw_lib);
            return true;
        }
    }
    snprintf(out_path, out_cap, "%s", raw_lib);
    return true;
}

void* dlopen_vulkan_candidate(const char* candidate) {
    if (!candidate || candidate[0] == '\0') return nullptr;
    if (ends_with_ci(candidate, ".json")) {
        char resolved_so[PATH_MAX];
        if (extract_icd_library_path_from_json(candidate, resolved_so, sizeof(resolved_so))) {
            void* h = dlopen(resolved_so, RTLD_NOW | RTLD_LOCAL);
            if (h) {
                LOGI("Loaded custom Vulkan ICD '%s' from manifest '%s'", resolved_so, candidate);
                return h;
            }
        }
        return nullptr;
    }
    void* h = dlopen(candidate, RTLD_NOW | RTLD_LOCAL);
    if (h) {
        LOGI("Loaded Vulkan driver library '%s' (%p)", candidate, h);
    }
    return h;
}

bool has_explicit_custom_vulkan_driver_env() {
    static const char* const kDriverEnvKeys[] = {
        "LIBRE_CUSTOM_VULKAN_DRIVER",
        "LIBRE_VULKAN_DRIVER",
        "LIBRE_TURNIP_DRIVER",
        "VULKAN_DRIVER_PATH",
        "VK_ICD_FILENAMES",
        "VK_DRIVER_FILES"
    };
    for (const char* key : kDriverEnvKeys) {
        const char* val = getenv(key);
        if (val && val[0] != '\0') return true;
    }
    return false;
}

void* acquire_vulkan_driver_locked(const char* custom_driver_path) {
    if (g_vk_driver_handle && (!custom_driver_path || custom_driver_path[0] == '\0')) {
        return g_vk_driver_handle;
    }

    bool allow_custom_probe = (custom_driver_path && custom_driver_path[0] != '\0')
        || has_explicit_custom_vulkan_driver_env()
        || g_is_adreno_hint;

    void* handle = nullptr;
    if (custom_driver_path && custom_driver_path[0] != '\0') {
        handle = dlopen_vulkan_candidate(custom_driver_path);
    }

    if (!handle && allow_custom_probe) {
        handle = acquire_mojoexec_vulkan_handle();
    }
    if (!handle && allow_custom_probe) {
        handle = dlopen("libmjlvlk.so", RTLD_NOLOAD);
    }

    if (!handle) {
        static const char* const kDriverEnvKeys[] = {
            "LIBRE_CUSTOM_VULKAN_DRIVER",
            "LIBRE_VULKAN_DRIVER",
            "LIBRE_TURNIP_DRIVER",
            "VULKAN_DRIVER_PATH",
            "VK_ICD_FILENAMES",
            "VK_DRIVER_FILES"
        };
        for (const char* key : kDriverEnvKeys) {
            const char* val = getenv(key);
            if (!val || val[0] == '\0') continue;
            if (strchr(val, ':') != nullptr) {
                char copy[4096];
                snprintf(copy, sizeof(copy), "%s", val);
                char* saveptr = nullptr;
                for (char* tok = strtok_r(copy, ":", &saveptr); tok != nullptr; tok = strtok_r(nullptr, ":", &saveptr)) {
                    handle = dlopen_vulkan_candidate(tok);
                    if (handle) break;
                }
            } else {
                handle = dlopen_vulkan_candidate(val);
            }
            if (handle) break;
        }
    }

    if (!handle && g_is_adreno_hint) {
        handle = dlopen("libvulkan_freedreno.so", RTLD_NOLOAD);
    }
    if (!handle && g_is_adreno_hint) {
        handle = dlopen("vulkan.adreno.so", RTLD_NOLOAD);
    }
    if (!handle) {
#if defined(__LP64__)
        const char* sys_vk_path = "/system/lib64/libvulkan.so";
#else
        const char* sys_vk_path = "/system/lib/libvulkan.so";
#endif
        handle = dlopen(sys_vk_path, RTLD_NOW | RTLD_LOCAL);
        if (handle) {
            LOGI("Loaded system Vulkan loader '%s' (%p)", sys_vk_path, handle);
        } else {
            const char* err1 = dlerror();
            handle = dlopen("libvulkan.so", RTLD_NOW | RTLD_LOCAL);
            if (handle) {
                LOGI("Loaded system Vulkan loader libvulkan.so (%p)", handle);
            } else {
                const char* err2 = dlerror();
                LOGW("Failed to acquire Vulkan driver handle (%s: %s; libvulkan.so: %s)",
                     sys_vk_path, err1 ? err1 : "unknown", err2 ? err2 : "unknown");
                return nullptr;
            }
        }
    }

    auto self_gipa = reinterpret_cast<PFN_vkGetInstanceProcAddr>(&libre_vkGetInstanceProcAddr);
    auto self_export_gipa = reinterpret_cast<PFN_vkGetInstanceProcAddr>(&vkGetInstanceProcAddr);
    auto self_gdpa = reinterpret_cast<PFN_vkGetDeviceProcAddr>(&libre_vkGetDeviceProcAddr);
    auto self_export_gdpa = reinterpret_cast<PFN_vkGetDeviceProcAddr>(&vkGetDeviceProcAddr);

    PFN_vkGetInstanceProcAddr gipa = reinterpret_cast<PFN_vkGetInstanceProcAddr>(
        dlsym(handle, "vkGetInstanceProcAddr"));
    if (!gipa || gipa == self_gipa || gipa == self_export_gipa) {
        gipa = reinterpret_cast<PFN_vkGetInstanceProcAddr>(dlsym(handle, "vk_icdGetInstanceProcAddr"));
    }
    if (!gipa || gipa == self_gipa || gipa == self_export_gipa) {
        LOGW("Vulkan handle %p lacks vkGetInstanceProcAddr / vk_icdGetInstanceProcAddr", handle);
        return nullptr;
    }

    Dl_info dli{};
    const char* resolved_path = "unknown";
    if (dladdr(reinterpret_cast<void*>(gipa), &dli) != 0 && dli.dli_fname) {
        resolved_path = dli.dli_fname;
    }
    LOGI("Resolved Vulkan loader path='%s' handle=%p (adreno_hint=%d, custom_env=%d)",
         resolved_path, handle, g_is_adreno_hint ? 1 : 0,
         has_explicit_custom_vulkan_driver_env() ? 1 : 0);

    PFN_vkGetDeviceProcAddr gdpa = reinterpret_cast<PFN_vkGetDeviceProcAddr>(
        dlsym(handle, "vkGetDeviceProcAddr"));
    if (gdpa == self_gdpa || gdpa == self_export_gdpa) {
        gdpa = nullptr;
    }

    g_vk_driver_handle = handle;
    g_real_vkGetInstanceProcAddr = gipa;
    if (gdpa) {
        g_real_vkGetDeviceProcAddr = gdpa;
    }
    g_real_vkEnumerateInstanceVersion = reinterpret_cast<PFN_vkEnumerateInstanceVersion>(
        gipa(VK_NULL_HANDLE, "vkEnumerateInstanceVersion"));
    if (!g_real_vkEnumerateInstanceVersion) {
        g_real_vkEnumerateInstanceVersion = reinterpret_cast<PFN_vkEnumerateInstanceVersion>(
            dlsym(handle, "vkEnumerateInstanceVersion"));
    }

    return g_vk_driver_handle;
}

uint32_t negotiate_vulkan_api_version_locked() {
    if (!g_vk_driver_handle && !acquire_vulkan_driver_locked(nullptr)) {
        return 0;
    }

    uint32_t reported = VK_API_VERSION_1_0;
    if (g_real_vkEnumerateInstanceVersion) {
        uint32_t queried = 0;
        if (g_real_vkEnumerateInstanceVersion(&queried) == VK_SUCCESS && queried != 0) {
            reported = queried;
        }
    }

    uint32_t negotiated = (reported >= VK_API_VERSION_1_4) ? VK_API_VERSION_1_4 : reported;
    g_negotiated_vk_version = negotiated;
    LOGI("Vulkan loader reported API %u.%u.%u -> target VkApplicationInfo.apiVersion=%u.%u.%u",
         VK_VERSION_MAJOR(reported), VK_VERSION_MINOR(reported), VK_VERSION_PATCH(reported),
         VK_VERSION_MAJOR(negotiated), VK_VERSION_MINOR(negotiated), VK_VERSION_PATCH(negotiated));
    return negotiated;
}

void register_instance_procs_locked(VkInstance instance) {
    if (instance == VK_NULL_HANDLE || !g_real_vkGetInstanceProcAddr) return;
    TrackedVkInstance* slot = nullptr;
    for (auto& entry : g_tracked_instances) {
        if (entry.instance == instance) {
            slot = &entry;
            break;
        }
        if (!slot && entry.instance == VK_NULL_HANDLE) {
            slot = &entry;
        }
    }
    if (!slot) slot = &g_tracked_instances[0];

    slot->instance = instance;
    slot->destroy_instance = reinterpret_cast<PFN_vkDestroyInstance>(
        g_real_vkGetInstanceProcAddr(instance, "vkDestroyInstance"));
    slot->enum_phys = reinterpret_cast<PFN_vkEnumeratePhysicalDevices>(
        g_real_vkGetInstanceProcAddr(instance, "vkEnumeratePhysicalDevices"));
    slot->get_phys_props = reinterpret_cast<PFN_vkGetPhysicalDeviceProperties>(
        g_real_vkGetInstanceProcAddr(instance, "vkGetPhysicalDeviceProperties"));
    slot->get_phys_props2 = reinterpret_cast<PFN_vkGetPhysicalDeviceProperties2>(
        g_real_vkGetInstanceProcAddr(instance, "vkGetPhysicalDeviceProperties2"));
    if (!slot->get_phys_props2) {
        slot->get_phys_props2 = reinterpret_cast<PFN_vkGetPhysicalDeviceProperties2>(
            g_real_vkGetInstanceProcAddr(instance, "vkGetPhysicalDeviceProperties2KHR"));
    }
    slot->get_phys_feats = reinterpret_cast<PFN_vkGetPhysicalDeviceFeatures>(
        g_real_vkGetInstanceProcAddr(instance, "vkGetPhysicalDeviceFeatures"));
    slot->get_phys_feats2 = reinterpret_cast<PFN_vkGetPhysicalDeviceFeatures2>(
        g_real_vkGetInstanceProcAddr(instance, "vkGetPhysicalDeviceFeatures2"));
    if (!slot->get_phys_feats2) {
        slot->get_phys_feats2 = reinterpret_cast<PFN_vkGetPhysicalDeviceFeatures2>(
            g_real_vkGetInstanceProcAddr(instance, "vkGetPhysicalDeviceFeatures2KHR"));
    }
    slot->enum_dev_exts = reinterpret_cast<PFN_vkEnumerateDeviceExtensionProperties>(
        g_real_vkGetInstanceProcAddr(instance, "vkEnumerateDeviceExtensionProperties"));
    slot->get_surface_caps = reinterpret_cast<PFN_vkGetPhysicalDeviceSurfaceCapabilitiesKHR>(
        g_real_vkGetInstanceProcAddr(instance, "vkGetPhysicalDeviceSurfaceCapabilitiesKHR"));
    slot->get_present_modes = reinterpret_cast<PFN_vkGetPhysicalDeviceSurfacePresentModesKHR>(
        g_real_vkGetInstanceProcAddr(instance, "vkGetPhysicalDeviceSurfacePresentModesKHR"));
}

TrackedVkInstance* find_instance_locked(VkInstance instance) {
    if (instance == VK_NULL_HANDLE) {
        for (auto& entry : g_tracked_instances) {
            if (entry.instance != VK_NULL_HANDLE) return &entry;
        }
        return nullptr;
    }
    for (auto& entry : g_tracked_instances) {
        if (entry.instance == instance) return &entry;
    }
    return nullptr;
}

TrackedVkDevice* find_device_locked(VkDevice device) {
    for (auto& entry : g_tracked_devices) {
        if (entry.device == device) return &entry;
    }
    return nullptr;
}

void query_and_log_vulkan_1_4_features(const TrackedVkInstance& inst, VkPhysicalDevice phys) {
    if (phys == VK_NULL_HANDLE || !inst.get_phys_props) return;

    VkPhysicalDeviceProperties base_props{};
    inst.get_phys_props(phys, &base_props);

    VkPhysicalDeviceDriverProperties driver_props{};
    driver_props.sType = VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_DRIVER_PROPERTIES;
    driver_props.pNext = nullptr;

    VkPhysicalDeviceProperties2 props2{};
    props2.sType = VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_PROPERTIES_2;
    props2.pNext = (base_props.apiVersion >= VK_API_VERSION_1_2) ? &driver_props : nullptr;
    if (inst.get_phys_props2) {
        inst.get_phys_props2(phys, &props2);
    }

    if (inst.get_phys_feats2 && base_props.apiVersion >= VK_API_VERSION_1_1) {
        VkPhysicalDeviceVulkan11Features v11{};
        v11.sType = VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_VULKAN_1_1_FEATURES;
        VkPhysicalDeviceVulkan12Features v12{};
        v12.sType = VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_VULKAN_1_2_FEATURES;
        VkPhysicalDeviceVulkan13Features v13{};
        v13.sType = VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_VULKAN_1_3_FEATURES;
        LibreVkPhysicalDeviceVulkan14Features v14{};
        v14.sType = kStructTypeVulkan14Features;

        void* next_ptr = nullptr;
        if (base_props.apiVersion >= VK_API_VERSION_1_4) {
            v14.pNext = next_ptr;
            next_ptr = &v14;
        }
        if (base_props.apiVersion >= VK_API_VERSION_1_3) {
            v13.pNext = next_ptr;
            next_ptr = &v13;
        }
        if (base_props.apiVersion >= VK_API_VERSION_1_2) {
            v12.pNext = next_ptr;
            next_ptr = &v12;
        }
        v11.pNext = next_ptr;

        VkPhysicalDeviceFeatures2 feats2{};
        feats2.sType = VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_FEATURES_2;
        feats2.pNext = &v11;
        inst.get_phys_feats2(phys, &feats2);

        LOGI("Vulkan GPU '%s' (API %u.%u.%u, driver='%s %s', dynRender=%u, sync2=%u, maint5=%u, maint6=%u, pushDesc=%u, hostImgCopy=%u, uint8Idx=%u, dynRead=%u)",
             base_props.deviceName,
             VK_VERSION_MAJOR(base_props.apiVersion),
             VK_VERSION_MINOR(base_props.apiVersion),
             VK_VERSION_PATCH(base_props.apiVersion),
             driver_props.driverName[0] ? driver_props.driverName : "unknown",
             driver_props.driverInfo[0] ? driver_props.driverInfo : "",
             v13.dynamicRendering,
             v13.synchronization2,
             v14.maintenance5,
             v14.maintenance6,
             v14.pushDescriptor,
             v14.hostImageCopy,
             v14.indexTypeUint8,
             v14.dynamicRenderingLocalRead);
    } else if (inst.get_phys_feats) {
        VkPhysicalDeviceFeatures feats{};
        inst.get_phys_feats(phys, &feats);
        LOGI("Vulkan GPU '%s' (API %u.%u.%u, multiDrawIndirect=%u)",
             base_props.deviceName,
             VK_VERSION_MAJOR(base_props.apiVersion),
             VK_VERSION_MINOR(base_props.apiVersion),
             VK_VERSION_PATCH(base_props.apiVersion),
             feats.multiDrawIndirect);
    }
}

VkPresentModeKHR select_low_latency_present_mode(PFN_vkGetPhysicalDeviceSurfacePresentModesKHR fn_modes,
                                                 VkPhysicalDevice phys,
                                                 VkSurfaceKHR surface,
                                                 bool prefer_safe_fifo) {
    if (prefer_safe_fifo || !fn_modes || phys == VK_NULL_HANDLE || surface == VK_NULL_HANDLE) {
        return VK_PRESENT_MODE_FIFO_KHR;
    }

    uint32_t count = 0;
    if (fn_modes(phys, surface, &count, nullptr) != VK_SUCCESS || count == 0) {
        return VK_PRESENT_MODE_FIFO_KHR;
    }
    if (count > 16) count = 16;

    VkPresentModeKHR modes[16];
    VkResult mres = fn_modes(phys, surface, &count, modes);
    if (mres != VK_SUCCESS && mres != VK_INCOMPLETE) {
        return VK_PRESENT_MODE_FIFO_KHR;
    }

    bool has_mailbox = false;
    bool has_immediate = false;
    for (uint32_t i = 0; i < count; ++i) {
        if (modes[i] == VK_PRESENT_MODE_MAILBOX_KHR) has_mailbox = true;
        if (modes[i] == VK_PRESENT_MODE_IMMEDIATE_KHR) has_immediate = true;
    }

    if (has_mailbox) return VK_PRESENT_MODE_MAILBOX_KHR;
    if (has_immediate) return VK_PRESENT_MODE_IMMEDIATE_KHR;
    return VK_PRESENT_MODE_FIFO_KHR;
}

const char* present_mode_name(VkPresentModeKHR mode) {
    switch (mode) {
        case VK_PRESENT_MODE_IMMEDIATE_KHR: return "VK_PRESENT_MODE_IMMEDIATE_KHR";
        case VK_PRESENT_MODE_MAILBOX_KHR:   return "VK_PRESENT_MODE_MAILBOX_KHR";
        case VK_PRESENT_MODE_FIFO_KHR:      return "VK_PRESENT_MODE_FIFO_KHR";
        case VK_PRESENT_MODE_FIFO_RELAXED_KHR: return "VK_PRESENT_MODE_FIFO_RELAXED_KHR";
        default: return "UNKNOWN";
    }
}

VkResult VKAPI_CALL hook_vkCreateInstance(const VkInstanceCreateInfo* pCreateInfo,
                                          const VkAllocationCallbacks* pAllocator,
                                          VkInstance* pInstance) {
    if (check_and_log_mod_conflict()) {
        return VK_ERROR_INITIALIZATION_FAILED;
    }

    pthread_mutex_lock(&g_vk_mutex);
    if (!g_real_vkCreateInstance && g_real_vkGetInstanceProcAddr) {
        g_real_vkCreateInstance = reinterpret_cast<PFN_vkCreateInstance>(
            g_real_vkGetInstanceProcAddr(VK_NULL_HANDLE, "vkCreateInstance"));
    }
    PFN_vkCreateInstance real_create = g_real_vkCreateInstance;
    uint32_t negotiated = negotiate_vulkan_api_version_locked();
    pthread_mutex_unlock(&g_vk_mutex);

    if (!real_create) {
        return VK_ERROR_INITIALIZATION_FAILED;
    }

    uint32_t mods = __atomic_load_n(&active_perf_mods, __ATOMIC_ACQUIRE);
    if (mods & MOD_VULKANMOD) {
        if (check_and_log_vulkan_iris_conflict()) {
            return VK_ERROR_INITIALIZATION_FAILED;
        }
    }
    if (!(mods & MOD_VULKANMOD) || !pCreateInfo) {
        VkResult res = real_create(pCreateInfo, pAllocator, pInstance);
        if (res == VK_SUCCESS && pInstance && *pInstance != VK_NULL_HANDLE) {
            pthread_mutex_lock(&g_vk_mutex);
            register_instance_procs_locked(*pInstance);
            pthread_mutex_unlock(&g_vk_mutex);
        }
        return res;
    }

    VkInstanceCreateInfo ci_copy = *pCreateInfo;
    VkApplicationInfo app_copy{};
    if (pCreateInfo->pApplicationInfo) {
        app_copy = *pCreateInfo->pApplicationInfo;
    } else {
        app_copy.sType = VK_STRUCTURE_TYPE_APPLICATION_INFO;
        app_copy.pApplicationName = "LibreMobile";
        app_copy.pEngineName = "LibreMobile";
    }

    if (negotiated != 0) {
        app_copy.apiVersion = negotiated;
    } else if (app_copy.apiVersion == 0) {
        app_copy.apiVersion = VK_API_VERSION_1_0;
    }
    ci_copy.pApplicationInfo = &app_copy;

    VkResult res = real_create(&ci_copy, pAllocator, pInstance);
    if (res == VK_SUCCESS && pInstance && *pInstance != VK_NULL_HANDLE) {
        pthread_mutex_lock(&g_vk_mutex);
        register_instance_procs_locked(*pInstance);
        TrackedVkInstance* inst = find_instance_locked(*pInstance);
        if (inst && inst->enum_phys) {
            VkPhysicalDevice phys = VK_NULL_HANDLE;
            uint32_t one = 1;
            VkResult eres = inst->enum_phys(*pInstance, &one, &phys);
            if ((eres == VK_SUCCESS || eres == VK_INCOMPLETE) && one > 0 && phys != VK_NULL_HANDLE) {
                query_and_log_vulkan_1_4_features(*inst, phys);
            }
        }
        pthread_mutex_unlock(&g_vk_mutex);
    }
    return res;
}

bool device_ext_listed(const char* const* exts, uint32_t count, const char* target) {
    for (uint32_t i = 0; i < count; ++i) {
        if (exts[i] && strcmp(exts[i], target) == 0) return true;
    }
    return false;
}

VkResult VKAPI_CALL hook_vkCreateDevice(VkPhysicalDevice physicalDevice,
                                        const VkDeviceCreateInfo* pCreateInfo,
                                        const VkAllocationCallbacks* pAllocator,
                                        VkDevice* pDevice) {
    pthread_mutex_lock(&g_vk_mutex);
    PFN_vkCreateDevice real_create = g_real_vkCreateDevice;
    TrackedVkInstance* inst = find_instance_locked(VK_NULL_HANDLE);
    PFN_vkEnumerateDeviceExtensionProperties fn_enum_dev_exts = inst ? inst->enum_dev_exts : nullptr;
    pthread_mutex_unlock(&g_vk_mutex);

    if (!real_create) return VK_ERROR_INITIALIZATION_FAILED;

    uint32_t mods = __atomic_load_n(&active_perf_mods, __ATOMIC_ACQUIRE);
    VkDeviceCreateInfo ci_copy{};
    const VkDeviceCreateInfo* effective_ci = pCreateInfo;
    const char* ext_storage[128];

    if (pCreateInfo && (mods & MOD_VOXY) && fn_enum_dev_exts &&
        pCreateInfo->enabledExtensionCount < 124) {
        uint32_t avail_count = 0;
        if (fn_enum_dev_exts(physicalDevice, nullptr, &avail_count, nullptr) == VK_SUCCESS && avail_count > 0) {
            if (avail_count > 256) avail_count = 256;
            VkExtensionProperties avail[256];
            VkResult dev_ext_res = fn_enum_dev_exts(physicalDevice, nullptr, &avail_count, avail);
            if (dev_ext_res == VK_SUCCESS || dev_ext_res == VK_INCOMPLETE) {
                bool supports_mem_fd = false;
                bool supports_sem_fd = false;
                for (uint32_t i = 0; i < avail_count; ++i) {
                    if (strcmp(avail[i].extensionName, VK_KHR_EXTERNAL_MEMORY_FD_EXTENSION_NAME) == 0) {
                        supports_mem_fd = true;
                    } else if (strcmp(avail[i].extensionName, VK_KHR_EXTERNAL_SEMAPHORE_FD_EXTENSION_NAME) == 0) {
                        supports_sem_fd = true;
                    }
                }
                uint32_t new_count = pCreateInfo->enabledExtensionCount;
                for (uint32_t i = 0; i < pCreateInfo->enabledExtensionCount; ++i) {
                    ext_storage[i] = pCreateInfo->ppEnabledExtensionNames[i];
                }
                bool added_mem = false;
                bool added_sem = false;
                if (supports_mem_fd &&
                    !device_ext_listed(ext_storage, new_count, VK_KHR_EXTERNAL_MEMORY_FD_EXTENSION_NAME)) {
                    ext_storage[new_count++] = VK_KHR_EXTERNAL_MEMORY_FD_EXTENSION_NAME;
                    added_mem = true;
                }
                if (supports_sem_fd &&
                    !device_ext_listed(ext_storage, new_count, VK_KHR_EXTERNAL_SEMAPHORE_FD_EXTENSION_NAME)) {
                    ext_storage[new_count++] = VK_KHR_EXTERNAL_SEMAPHORE_FD_EXTENSION_NAME;
                    added_sem = true;
                }
                if (added_mem || added_sem) {
                    ci_copy = *pCreateInfo;
                    ci_copy.enabledExtensionCount = new_count;
                    ci_copy.ppEnabledExtensionNames = ext_storage;
                    effective_ci = &ci_copy;
                    LOGI("Voxy Vulkan 1.4 interop enabled (external_memory_fd=%d, external_semaphore_fd=%d)",
                         supports_mem_fd ? 1 : 0, supports_sem_fd ? 1 : 0);
                }
            }
        }
    }

    VkResult res = real_create(physicalDevice, effective_ci, pAllocator, pDevice);
    if (res == VK_SUCCESS && pDevice && *pDevice != VK_NULL_HANDLE) {
        pthread_mutex_lock(&g_vk_mutex);
        TrackedVkInstance* cur_inst = find_instance_locked(VK_NULL_HANDLE);
        TrackedVkDevice* slot = nullptr;
        for (auto& entry : g_tracked_devices) {
            if (entry.device == *pDevice || entry.device == VK_NULL_HANDLE) {
                slot = &entry;
                break;
            }
        }
        if (!slot) slot = &g_tracked_devices[0];

        slot->device = *pDevice;
        slot->instance = cur_inst ? cur_inst->instance : VK_NULL_HANDLE;
        slot->physical_device = physicalDevice;
        slot->real_gdpa = g_real_vkGetDeviceProcAddr;
        if (!slot->real_gdpa && g_real_vkGetInstanceProcAddr && slot->instance != VK_NULL_HANDLE) {
            slot->real_gdpa = reinterpret_cast<PFN_vkGetDeviceProcAddr>(
                g_real_vkGetInstanceProcAddr(slot->instance, "vkGetDeviceProcAddr"));
        }
        if (slot->real_gdpa) {
            slot->real_create_swapchain = reinterpret_cast<PFN_vkCreateSwapchainKHR>(
                slot->real_gdpa(*pDevice, "vkCreateSwapchainKHR"));
            slot->real_create_image = reinterpret_cast<PFN_vkCreateImage>(
                slot->real_gdpa(*pDevice, "vkCreateImage"));
            slot->real_queue_present = reinterpret_cast<PFN_vkQueuePresentKHR>(
                slot->real_gdpa(*pDevice, "vkQueuePresentKHR"));
            slot->real_destroy_device = reinterpret_cast<PFN_vkDestroyDevice>(
                slot->real_gdpa(*pDevice, "vkDestroyDevice"));
        }
        pthread_mutex_unlock(&g_vk_mutex);
    }
    return res;
}

VkResult VKAPI_CALL hook_vkCreateImage(VkDevice device,
                                       const VkImageCreateInfo* pCreateInfo,
                                       const VkAllocationCallbacks* pAllocator,
                                       VkImage* pImage) {
    pthread_mutex_lock(&g_vk_mutex);
    TrackedVkDevice* dev = find_device_locked(device);
    PFN_vkCreateImage real_create_img = dev ? dev->real_create_image : nullptr;
    if (!real_create_img && g_real_vkGetDeviceProcAddr) {
        real_create_img = reinterpret_cast<PFN_vkCreateImage>(
            g_real_vkGetDeviceProcAddr(device, "vkCreateImage"));
    }
    pthread_mutex_unlock(&g_vk_mutex);

    if (!real_create_img) return VK_ERROR_INITIALIZATION_FAILED;
    if (!pCreateInfo) return real_create_img(device, pCreateInfo, pAllocator, pImage);

    uint32_t mods = __atomic_load_n(&active_perf_mods, __ATOMIC_ACQUIRE);
    if ((mods & MOD_FLASHBACK) &&
        pCreateInfo->imageType == VK_IMAGE_TYPE_2D &&
        (pCreateInfo->usage & (VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT | VK_IMAGE_USAGE_SAMPLED_BIT | VK_IMAGE_USAGE_STORAGE_BIT)) != 0 &&
        (pCreateInfo->usage & VK_IMAGE_USAGE_TRANSIENT_ATTACHMENT_BIT) == 0 &&
        (pCreateInfo->usage & VK_IMAGE_USAGE_TRANSFER_SRC_BIT) == 0) {
        VkImageCreateInfo ci_copy = *pCreateInfo;
        ci_copy.usage |= VK_IMAGE_USAGE_TRANSFER_SRC_BIT;
        return real_create_img(device, &ci_copy, pAllocator, pImage);
    }
    return real_create_img(device, pCreateInfo, pAllocator, pImage);
}

void VKAPI_CALL hook_vkDestroyInstance(VkInstance instance, const VkAllocationCallbacks* pAllocator) {
    PFN_vkDestroyInstance real_destroy = nullptr;
    pthread_mutex_lock(&g_vk_mutex);
    if (instance != VK_NULL_HANDLE) {
        TrackedVkInstance* inst = find_instance_locked(instance);
        if (inst) {
            real_destroy = inst->destroy_instance;
            memset(inst, 0, sizeof(*inst));
        }
        for (auto& dev : g_tracked_devices) {
            if (dev.instance == instance) {
                dev.instance = VK_NULL_HANDLE;
            }
        }
    }
    if (!real_destroy) {
        real_destroy = g_real_vkDestroyInstance;
    }
    pthread_mutex_unlock(&g_vk_mutex);

    if (real_destroy && real_destroy != &hook_vkDestroyInstance) {
        real_destroy(instance, pAllocator);
    }
}

void VKAPI_CALL hook_vkDestroyDevice(VkDevice device, const VkAllocationCallbacks* pAllocator) {
    PFN_vkDestroyDevice real_destroy = nullptr;
    pthread_mutex_lock(&g_vk_mutex);
    TrackedVkDevice* dev = find_device_locked(device);
    if (dev) {
        real_destroy = dev->real_destroy_device;
        memset(dev, 0, sizeof(*dev));
    } else {
        real_destroy = g_real_vkDestroyDevice;
    }
    pthread_mutex_unlock(&g_vk_mutex);

    if (real_destroy) {
        real_destroy(device, pAllocator);
    }
}

VkResult VKAPI_CALL hook_vkCreateSwapchainKHR(VkDevice device,
                                              const VkSwapchainCreateInfoKHR* pCreateInfo,
                                              const VkAllocationCallbacks* pAllocator,
                                              VkSwapchainKHR* pSwapchain) {
    pthread_mutex_lock(&g_vk_mutex);
    TrackedVkDevice* dev = find_device_locked(device);
    PFN_vkCreateSwapchainKHR real_create = dev ? dev->real_create_swapchain : nullptr;
    if (!real_create && g_real_vkGetDeviceProcAddr) {
        real_create = reinterpret_cast<PFN_vkCreateSwapchainKHR>(
            g_real_vkGetDeviceProcAddr(device, "vkCreateSwapchainKHR"));
    }
    VkPhysicalDevice phys = dev ? dev->physical_device : VK_NULL_HANDLE;
    TrackedVkInstance* inst = dev ? find_instance_locked(dev->instance) : find_instance_locked(VK_NULL_HANDLE);
    PFN_vkGetPhysicalDeviceSurfaceCapabilitiesKHR fn_caps = inst ? inst->get_surface_caps : nullptr;
    PFN_vkGetPhysicalDeviceSurfacePresentModesKHR fn_modes = inst ? inst->get_present_modes : nullptr;
    pthread_mutex_unlock(&g_vk_mutex);

    if (!real_create) return VK_ERROR_INITIALIZATION_FAILED;
    if (!pCreateInfo) return real_create(device, pCreateInfo, pAllocator, pSwapchain);

    uint32_t mods = __atomic_load_n(&active_perf_mods, __ATOMIC_ACQUIRE);
    VkSwapchainCreateInfoKHR sc_copy = *pCreateInfo;
    bool modified = false;

    if ((mods & MOD_FLASHBACK) && !(sc_copy.imageUsage & VK_IMAGE_USAGE_TRANSFER_SRC_BIT)) {
        if (fn_caps && phys != VK_NULL_HANDLE && sc_copy.surface != VK_NULL_HANDLE) {
            VkSurfaceCapabilitiesKHR caps{};
            if (fn_caps(phys, sc_copy.surface, &caps) == VK_SUCCESS &&
                (caps.supportedUsageFlags & VK_IMAGE_USAGE_TRANSFER_SRC_BIT) != 0) {
                sc_copy.imageUsage |= VK_IMAGE_USAGE_TRANSFER_SRC_BIT;
                modified = true;
            }
        } else {
            sc_copy.imageUsage |= VK_IMAGE_USAGE_TRANSFER_SRC_BIT;
            modified = true;
        }
    }

    bool force_fifo = is_truthy_env(getenv("LIBRE_VULKANMOD_SAFE_WSI")) || is_truthy_env(getenv("FORCE_VSYNC"));
    if (((mods & MOD_VULKANMOD) || is_native_vulkan_api_env()) && !force_fifo &&
        sc_copy.presentMode == VK_PRESENT_MODE_FIFO_KHR &&
        fn_modes && phys != VK_NULL_HANDLE && sc_copy.surface != VK_NULL_HANDLE) {
        VkPresentModeKHR preferred = select_low_latency_present_mode(fn_modes, phys, sc_copy.surface, false);
        if (preferred != sc_copy.presentMode) {
            sc_copy.presentMode = preferred;
            modified = true;
            pthread_mutex_lock(&g_vk_mutex);
            g_preferred_present_mode = preferred;
            pthread_mutex_unlock(&g_vk_mutex);
            LOGI("Native Vulkan swapchain presentMode tuned to %s", present_mode_name(preferred));
        }
    }

    return real_create(device, modified ? &sc_copy : pCreateInfo, pAllocator, pSwapchain);
}

VkResult VKAPI_CALL hook_vkQueuePresentKHR(VkQueue queue, const VkPresentInfoKHR* pPresentInfo) {
    report_adpf_swap_internal();

    PFN_vkQueuePresentKHR real_present = nullptr;
    pthread_mutex_lock(&g_vk_mutex);
    for (const auto& entry : g_tracked_devices) {
        if (entry.real_queue_present) {
            real_present = entry.real_queue_present;
            break;
        }
    }
    if (!real_present && g_vk_driver_handle) {
        real_present = reinterpret_cast<PFN_vkQueuePresentKHR>(dlsym(g_vk_driver_handle, "vkQueuePresentKHR"));
    }
    pthread_mutex_unlock(&g_vk_mutex);

    if (real_present) {
        return real_present(queue, pPresentInfo);
    }
    return VK_ERROR_DEVICE_LOST;
}

PFN_vkVoidFunction VKAPI_CALL dispatch_device_proc(VkDevice device, const char* pName) {
    if (!pName) return nullptr;
    ensure_perf_mods_scanned_before_init();
    if (check_and_log_mod_conflict()) return nullptr;

    if (strcmp(pName, "vkGetDeviceProcAddr") == 0) {
        return reinterpret_cast<PFN_vkVoidFunction>(&dispatch_device_proc);
    }
    if (strcmp(pName, "vkCreateSwapchainKHR") == 0) {
        return reinterpret_cast<PFN_vkVoidFunction>(&hook_vkCreateSwapchainKHR);
    }
    if (strcmp(pName, "vkCreateImage") == 0) {
        return reinterpret_cast<PFN_vkVoidFunction>(&hook_vkCreateImage);
    }
    if (strcmp(pName, "vkQueuePresentKHR") == 0) {
        return reinterpret_cast<PFN_vkVoidFunction>(&hook_vkQueuePresentKHR);
    }
    if (strcmp(pName, "vkDestroyDevice") == 0) {
        return reinterpret_cast<PFN_vkVoidFunction>(&hook_vkDestroyDevice);
    }

    pthread_mutex_lock(&g_vk_mutex);
    TrackedVkDevice* dev = find_device_locked(device);
    PFN_vkGetDeviceProcAddr real_gdpa = dev ? dev->real_gdpa : g_real_vkGetDeviceProcAddr;
    if (!real_gdpa) {
        if (!g_vk_driver_handle) {
            acquire_vulkan_driver_locked(nullptr);
        }
        real_gdpa = g_real_vkGetDeviceProcAddr;
        if (!real_gdpa && g_real_vkGetInstanceProcAddr) {
            TrackedVkInstance* inst = dev ? find_instance_locked(dev->instance) : find_instance_locked(VK_NULL_HANDLE);
            VkInstance vk_inst = inst ? inst->instance : VK_NULL_HANDLE;
            PFN_vkVoidFunction fn = g_real_vkGetInstanceProcAddr(vk_inst, "vkGetDeviceProcAddr");
            if (fn && fn != reinterpret_cast<PFN_vkVoidFunction>(&dispatch_device_proc) &&
                fn != reinterpret_cast<PFN_vkVoidFunction>(&vkGetDeviceProcAddr)) {
                real_gdpa = reinterpret_cast<PFN_vkGetDeviceProcAddr>(fn);
                g_real_vkGetDeviceProcAddr = real_gdpa;
            }
        }
    }
    pthread_mutex_unlock(&g_vk_mutex);

    return real_gdpa ? real_gdpa(device, pName) : nullptr;
}

VkResult VKAPI_CALL hook_vkEnumeratePhysicalDevices(
        VkInstance instance,
        uint32_t* pPhysicalDeviceCount,
        VkPhysicalDevice* pPhysicalDevices) {
    pthread_mutex_lock(&g_vk_mutex);
    PFN_vkEnumeratePhysicalDevices real_enum = g_real_vkEnumeratePhysicalDevices;
    PFN_vkGetInstanceProcAddr real_gipa = g_real_vkGetInstanceProcAddr;
    PFN_vkGetPhysicalDeviceProperties fn_props = g_real_vkGetPhysicalDeviceProperties;
    void* vk_handle = g_vk_driver_handle;
    pthread_mutex_unlock(&g_vk_mutex);

    if (!real_enum) {
        LOGE("vkEnumeratePhysicalDevices: original function pointer is null");
        return VK_ERROR_INITIALIZATION_FAILED;
    }
    VkResult res = real_enum(instance, pPhysicalDeviceCount, pPhysicalDevices);
    uint32_t count = pPhysicalDeviceCount ? *pPhysicalDeviceCount : 0;
    LOGI("vkEnumeratePhysicalDevices(list=%d) -> VkResult=%d count=%u",
         pPhysicalDevices != nullptr ? 1 : 0, static_cast<int>(res), count);

    if ((res == VK_SUCCESS || res == VK_INCOMPLETE) && pPhysicalDevices != nullptr && count > 0) {
        if (!fn_props && real_gipa) {
            fn_props = reinterpret_cast<PFN_vkGetPhysicalDeviceProperties>(
                real_gipa(instance, "vkGetPhysicalDeviceProperties"));
        }
        if (!fn_props && vk_handle) {
            fn_props = reinterpret_cast<PFN_vkGetPhysicalDeviceProperties>(
                dlsym(vk_handle, "vkGetPhysicalDeviceProperties"));
        }
        PFN_vkGetPhysicalDeviceQueueFamilyProperties fn_queues = nullptr;
        if (real_gipa) {
            fn_queues = reinterpret_cast<PFN_vkGetPhysicalDeviceQueueFamilyProperties>(
                real_gipa(instance, "vkGetPhysicalDeviceQueueFamilyProperties"));
        }
        if (!fn_queues && vk_handle) {
            fn_queues = reinterpret_cast<PFN_vkGetPhysicalDeviceQueueFamilyProperties>(
                dlsym(vk_handle, "vkGetPhysicalDeviceQueueFamilyProperties"));
        }
        uint32_t inspect = count > 8 ? 8 : count;
        for (uint32_t i = 0; i < inspect; ++i) {
            VkPhysicalDeviceProperties props{};
            if (fn_props) fn_props(pPhysicalDevices[i], &props);
            uint32_t q_count = 0;
            uint32_t q_flags_or = 0;
            if (fn_queues) {
                fn_queues(pPhysicalDevices[i], &q_count, nullptr);
                if (q_count > 0) {
                    uint32_t cap = q_count > 16 ? 16 : q_count;
                    VkQueueFamilyProperties q_props[16];
                    fn_queues(pPhysicalDevices[i], &cap, q_props);
                    for (uint32_t q = 0; q < cap; ++q) {
                        q_flags_or |= q_props[q].queueFlags;
                    }
                }
            }
            LOGI("  GPU[%u]: name='%s' type=%u api=%u.%u.%u vendor=0x%04x device=0x%04x queues=%u queueFlags=0x%x",
                 i, props.deviceName, static_cast<unsigned>(props.deviceType),
                 VK_VERSION_MAJOR(props.apiVersion), VK_VERSION_MINOR(props.apiVersion),
                 VK_VERSION_PATCH(props.apiVersion), props.vendorID, props.deviceID,
                 q_count, q_flags_or);
        }
    }
    return res;
}

PFN_vkVoidFunction VKAPI_CALL dispatch_instance_proc(VkInstance instance, const char* pName) {
    if (!pName) return nullptr;
    ensure_perf_mods_scanned_before_init();
    if (check_and_log_mod_conflict()) return nullptr;

    pthread_mutex_lock(&g_vk_mutex);
    if (!g_real_vkGetInstanceProcAddr) {
        acquire_vulkan_driver_locked(nullptr);
    }
    PFN_vkGetInstanceProcAddr real_gipa = g_real_vkGetInstanceProcAddr;
    pthread_mutex_unlock(&g_vk_mutex);

    if (!real_gipa) return nullptr;

    if (strcmp(pName, "vkGetInstanceProcAddr") == 0) {
        return reinterpret_cast<PFN_vkVoidFunction>(&dispatch_instance_proc);
    }
    if (strcmp(pName, "vkGetDeviceProcAddr") == 0) {
        PFN_vkVoidFunction real_gdpa = real_gipa(instance, "vkGetDeviceProcAddr");
        if (real_gdpa && real_gdpa != reinterpret_cast<PFN_vkVoidFunction>(&dispatch_device_proc)) {
            pthread_mutex_lock(&g_vk_mutex);
            g_real_vkGetDeviceProcAddr = reinterpret_cast<PFN_vkGetDeviceProcAddr>(real_gdpa);
            pthread_mutex_unlock(&g_vk_mutex);
        }
        return reinterpret_cast<PFN_vkVoidFunction>(&dispatch_device_proc);
    }

    PFN_vkVoidFunction fn = real_gipa(instance, pName);
    if (!fn) return nullptr;

    if (strcmp(pName, "vkCreateInstance") == 0) {
        pthread_mutex_lock(&g_vk_mutex);
        g_real_vkCreateInstance = reinterpret_cast<PFN_vkCreateInstance>(fn);
        pthread_mutex_unlock(&g_vk_mutex);
        return reinterpret_cast<PFN_vkVoidFunction>(&hook_vkCreateInstance);
    }
    if (strcmp(pName, "vkDestroyInstance") == 0) {
        pthread_mutex_lock(&g_vk_mutex);
        if (fn != reinterpret_cast<PFN_vkVoidFunction>(&hook_vkDestroyInstance)) {
            g_real_vkDestroyInstance = reinterpret_cast<PFN_vkDestroyInstance>(fn);
        }
        pthread_mutex_unlock(&g_vk_mutex);
        return reinterpret_cast<PFN_vkVoidFunction>(&hook_vkDestroyInstance);
    }
    if (strcmp(pName, "vkCreateDevice") == 0) {
        pthread_mutex_lock(&g_vk_mutex);
        g_real_vkCreateDevice = reinterpret_cast<PFN_vkCreateDevice>(fn);
        pthread_mutex_unlock(&g_vk_mutex);
        return reinterpret_cast<PFN_vkVoidFunction>(&hook_vkCreateDevice);
    }
    if (strcmp(pName, "vkDestroyDevice") == 0) {
        pthread_mutex_lock(&g_vk_mutex);
        g_real_vkDestroyDevice = reinterpret_cast<PFN_vkDestroyDevice>(fn);
        pthread_mutex_unlock(&g_vk_mutex);
        return reinterpret_cast<PFN_vkVoidFunction>(&hook_vkDestroyDevice);
    }
    if (strcmp(pName, "vkEnumeratePhysicalDevices") == 0) {
        pthread_mutex_lock(&g_vk_mutex);
        if (fn != reinterpret_cast<PFN_vkVoidFunction>(&hook_vkEnumeratePhysicalDevices)) {
            g_real_vkEnumeratePhysicalDevices = reinterpret_cast<PFN_vkEnumeratePhysicalDevices>(fn);
        }
        pthread_mutex_unlock(&g_vk_mutex);
        return reinterpret_cast<PFN_vkVoidFunction>(&hook_vkEnumeratePhysicalDevices);
    }
    if (strcmp(pName, "vkGetPhysicalDeviceProperties") == 0) {
        pthread_mutex_lock(&g_vk_mutex);
        g_real_vkGetPhysicalDeviceProperties = reinterpret_cast<PFN_vkGetPhysicalDeviceProperties>(fn);
        pthread_mutex_unlock(&g_vk_mutex);
        return reinterpret_cast<PFN_vkVoidFunction>(&hook_vkGetPhysicalDeviceProperties);
    }
    if (strcmp(pName, "vkGetPhysicalDeviceProperties2") == 0) {
        pthread_mutex_lock(&g_vk_mutex);
        g_real_vkGetPhysicalDeviceProperties2 = reinterpret_cast<PFN_vkGetPhysicalDeviceProperties2>(fn);
        pthread_mutex_unlock(&g_vk_mutex);
        return reinterpret_cast<PFN_vkVoidFunction>(&hook_vkGetPhysicalDeviceProperties2);
    }
    if (strcmp(pName, "vkGetPhysicalDeviceProperties2KHR") == 0) {
        pthread_mutex_lock(&g_vk_mutex);
        g_real_vkGetPhysicalDeviceProperties2KHR = reinterpret_cast<PFN_vkGetPhysicalDeviceProperties2>(fn);
        pthread_mutex_unlock(&g_vk_mutex);
        return reinterpret_cast<PFN_vkVoidFunction>(&hook_vkGetPhysicalDeviceProperties2KHR);
    }
    if (strcmp(pName, "vkCreateSwapchainKHR") == 0) {
        return reinterpret_cast<PFN_vkVoidFunction>(&hook_vkCreateSwapchainKHR);
    }
    if (strcmp(pName, "vkCreateImage") == 0) {
        return reinterpret_cast<PFN_vkVoidFunction>(&hook_vkCreateImage);
    }
    if (strcmp(pName, "vkQueuePresentKHR") == 0) {
        return reinterpret_cast<PFN_vkVoidFunction>(&hook_vkQueuePresentKHR);
    }

    return fn;
}

int score_physical_device(const VkPhysicalDeviceProperties& props) {
    int score = 0;
    if (props.deviceType == VK_PHYSICAL_DEVICE_TYPE_DISCRETE_GPU) score += 1000;
    else if (props.deviceType == VK_PHYSICAL_DEVICE_TYPE_INTEGRATED_GPU) score += 800;
    else if (props.deviceType == VK_PHYSICAL_DEVICE_TYPE_VIRTUAL_GPU) score += 400;
    else if (props.deviceType == VK_PHYSICAL_DEVICE_TYPE_CPU) score += 100;
    if (props.apiVersion >= VK_API_VERSION_1_4) score += 200;
    else if (props.apiVersion >= VK_API_VERSION_1_3) score += 100;
    return score;
}

} // namespace

void unset_gl_translation_env_for_vulkanmod() {
    static const char* const kGlTranslationVars[] = {
        "MESA_LOADER_DRIVER_OVERRIDE",
        "MESA_GL_VERSION_OVERRIDE",
        "MESA_GLSL_VERSION_OVERRIDE",
        "MESA_EXTENSION_OVERRIDE",
        "MESA_NO_ERROR",
        "mesa_glthread",
        "allow_higher_compat_version",
        "allow_glsl_extension_directive_midshader",
        "glsl_zero_init",
        "ZINK_DESCRIPTORS",
        "ZINK_DEBUG",
        "PAN_MESA_DEBUG",
        "LIBGL_NOERROR",
        "LIBGL_EGL",
        "LIBGL_GLES"
    };
    for (const char* key : kGlTranslationVars) {
        unsetenv(key);
    }
}

uint32_t probe_vulkan_api_version_internal() {
    pthread_mutex_lock(&g_vk_mutex);
    uint32_t ver = negotiate_vulkan_api_version_locked();
    pthread_mutex_unlock(&g_vk_mutex);
    return ver;
}

int prepare_vulkanmod_fastpath(int isAdreno, int isMali, int isXclipse, bool explicit_vulkanmod) {
    if (check_and_log_mod_conflict()) {
        return 0;
    }
    if (explicit_vulkanmod && check_and_log_vulkan_iris_conflict()) {
        return 0;
    }

    uint32_t mods = __atomic_load_n(&active_perf_mods, __ATOMIC_ACQUIRE);
    bool has_vulkanmod = (mods & MOD_VULKANMOD) != 0;
    bool force_fifo = is_truthy_env(getenv("LIBRE_VULKANMOD_SAFE_WSI")) || is_truthy_env(getenv("FORCE_VSYNC"));
    if (explicit_vulkanmod) {
        unset_gl_translation_env_for_vulkanmod();
        if (has_vulkanmod) {
            setenv("LIBRE_VULKANMOD_ACTIVE", "1", 1);
        }
        setenv("LIBRE_VULKANMOD_ICD_BYPASS", "1", 1);
        invalidate_vk_bypass_cache();
        setenv("LIBRE_UNCAPPED_FPS", force_fifo ? "0" : "1", 1);
        if ((mods & MOD_FLASHBACK) && !is_truthy_env(getenv("LIBRE_FLASHBACK_VULKAN_BRIDGE"))) {
            LOGW("Flashback detected alongside VulkanMod without a Flashback-Vulkan compatibility bridge; enabling VK_IMAGE_USAGE_TRANSFER_SRC_BIT on swapchain/images");
        }
        if (mods & MOD_VOXY) {
            setenv("LIBRE_VOXY_VULKAN_EXT_FD", "1", 1);
        }
    }

    apply_fd_and_memory_optimizations();

    pthread_mutex_lock(&g_vk_mutex);
    g_is_adreno_hint = (isAdreno != 0);
    pthread_mutex_unlock(&g_vk_mutex);

    uint32_t vk_ver = probe_vulkan_api_version_internal();
    if (vk_ver != 0) {
        char ver_buf[32];
        snprintf(ver_buf, sizeof(ver_buf), "%u.%u.%u",
                 VK_VERSION_MAJOR(vk_ver), VK_VERSION_MINOR(vk_ver), VK_VERSION_PATCH(vk_ver));
        setenv("LIBRE_VULKANMOD_API_VERSION", ver_buf, 1);
        LOGI("Native Vulkan fast-path ready (Vulkan %s, Adreno=%d, Mali=%d, Xclipse=%d, bypass=%d, vulkanmod=%d)",
             ver_buf, isAdreno, isMali, isXclipse, explicit_vulkanmod ? 1 : 0, has_vulkanmod ? 1 : 0);
    }

    setenv("VK_LOADER_DEBUG", "error", 0);
    setenv("MESA_VK_ABORT_ON_DEVICE_LOSS", "0", 0);
    setenv("MESA_DISK_CACHE_SINGLE_FILE", "1", 0);
    setenv("MESA_SHADER_CACHE_MAX_SIZE", "2048M", 0);

    if (isAdreno) {
        bool isFlagship = detect_is_flagship_adreno();
        bool is7xx8xx = detect_is_adreno_7xx_8xx();
        unsetenv("FD_DEV_FEATURES");
        const char* existing_tu = getenv("TU_DEBUG");
        if (!existing_tu || existing_tu[0] == '\0') {
            unsetenv("TU_DEBUG");
        }
        if (force_fifo) {
            setenv("MESA_VK_WSI_PRESENT_MODE", "fifo", 1);
        } else {
            setenv("MESA_VK_WSI_PRESENT_MODE", "mailbox", 0);
        }
        if (explicit_vulkanmod) {
            LOGI("Native Vulkan Turnip/Adreno profile ready (flagship=%d, 7xx/8xx=%d, present=%s)",
                 isFlagship, is7xx8xx, force_fifo ? "fifo" : "mailbox");
        }
    } else if (isMali) {
        unsetenv("FD_DEV_FEATURES");
        unsetenv("TU_DEBUG");
        if (explicit_vulkanmod) {
            if (force_fifo) {
                setenv("LIBRE_VULKANMOD_PREFER_FIFO", "1", 1);
                setenv("MESA_VK_WSI_PRESENT_MODE", "fifo", 1);
            } else {
                setenv("MESA_VK_WSI_PRESENT_MODE", "mailbox", 0);
            }
        }
    } else if (isXclipse) {
        unsetenv("FD_DEV_FEATURES");
        unsetenv("TU_DEBUG");
        unsetenv("ZINK_DEBUG");
        unsetenv("RADV_DEBUG");
        setenv("MESA_VK_WSI_PRESENT_MODE", force_fifo ? "fifo" : "mailbox", force_fifo ? 1 : 0);
    } else {
        unsetenv("FD_DEV_FEATURES");
        unsetenv("TU_DEBUG");
    }

    return vk_ver != 0 ? 1 : 0;
}

} // namespace libre

LIBRE_EXPORT void* libre_acquire_vulkan_driver(const char* custom_driver_path) {
    libre::ensure_perf_mods_scanned_before_init();
    if (libre::check_and_log_mod_conflict()) return nullptr;

    pthread_mutex_lock(&libre::g_vk_mutex);
    void* h = libre::acquire_vulkan_driver_locked(custom_driver_path);
    if (h) {
        libre::negotiate_vulkan_api_version_locked();
    }
    pthread_mutex_unlock(&libre::g_vk_mutex);
    return h;
}

LIBRE_EXPORT void* libre_vkGetInstanceProcAddr(void* instance, const char* pName) {
    return reinterpret_cast<void*>(
        libre::dispatch_instance_proc(static_cast<VkInstance>(instance), pName));
}

LIBRE_EXPORT void* libre_vkGetDeviceProcAddr(void* device, const char* pName) {
    return reinterpret_cast<void*>(
        libre::dispatch_device_proc(static_cast<VkDevice>(device), pName));
}

LIBRE_EXPORT PFN_vkVoidFunction VKAPI_CALL vkGetInstanceProcAddr(VkInstance instance, const char* pName) {
    return libre::dispatch_instance_proc(instance, pName);
}

LIBRE_EXPORT PFN_vkVoidFunction VKAPI_CALL vkGetDeviceProcAddr(VkDevice device, const char* pName) {
    return libre::dispatch_device_proc(device, pName);
}

LIBRE_EXPORT void VKAPI_CALL vkGetPhysicalDeviceProperties(
        VkPhysicalDevice physicalDevice,
        VkPhysicalDeviceProperties* pProperties) {
    pthread_mutex_lock(&libre::g_vk_mutex);
    if (!libre::g_real_vkGetPhysicalDeviceProperties) {
        if (!libre::g_real_vkGetInstanceProcAddr) {
            libre::acquire_vulkan_driver_locked(nullptr);
        }
        if (libre::g_real_vkGetInstanceProcAddr) {
            auto fn = reinterpret_cast<PFN_vkGetPhysicalDeviceProperties>(
                libre::g_real_vkGetInstanceProcAddr(VK_NULL_HANDLE, "vkGetPhysicalDeviceProperties"));
            if (fn && fn != &vkGetPhysicalDeviceProperties &&
                fn != &libre::hook_vkGetPhysicalDeviceProperties) {
                libre::g_real_vkGetPhysicalDeviceProperties = fn;
            }
        }
    }
    pthread_mutex_unlock(&libre::g_vk_mutex);
    libre::hook_vkGetPhysicalDeviceProperties(physicalDevice, pProperties);
}

LIBRE_EXPORT void VKAPI_CALL vkGetPhysicalDeviceProperties2(
        VkPhysicalDevice physicalDevice,
        VkPhysicalDeviceProperties2* pProperties) {
    pthread_mutex_lock(&libre::g_vk_mutex);
    if (!libre::g_real_vkGetPhysicalDeviceProperties2) {
        if (!libre::g_real_vkGetInstanceProcAddr) {
            libre::acquire_vulkan_driver_locked(nullptr);
        }
        if (libre::g_real_vkGetInstanceProcAddr) {
            auto fn = reinterpret_cast<PFN_vkGetPhysicalDeviceProperties2>(
                libre::g_real_vkGetInstanceProcAddr(VK_NULL_HANDLE, "vkGetPhysicalDeviceProperties2"));
            if (fn && fn != &vkGetPhysicalDeviceProperties2 &&
                fn != &libre::hook_vkGetPhysicalDeviceProperties2) {
                libre::g_real_vkGetPhysicalDeviceProperties2 = fn;
            }
        }
    }
    pthread_mutex_unlock(&libre::g_vk_mutex);
    libre::hook_vkGetPhysicalDeviceProperties2(physicalDevice, pProperties);
}

LIBRE_EXPORT void VKAPI_CALL vkGetPhysicalDeviceProperties2KHR(
        VkPhysicalDevice physicalDevice,
        VkPhysicalDeviceProperties2* pProperties) {
    pthread_mutex_lock(&libre::g_vk_mutex);
    if (!libre::g_real_vkGetPhysicalDeviceProperties2KHR) {
        if (!libre::g_real_vkGetInstanceProcAddr) {
            libre::acquire_vulkan_driver_locked(nullptr);
        }
        if (libre::g_real_vkGetInstanceProcAddr) {
            auto fn = reinterpret_cast<PFN_vkGetPhysicalDeviceProperties2>(
                libre::g_real_vkGetInstanceProcAddr(VK_NULL_HANDLE, "vkGetPhysicalDeviceProperties2KHR"));
            if (fn && fn != &vkGetPhysicalDeviceProperties2KHR &&
                fn != &libre::hook_vkGetPhysicalDeviceProperties2KHR) {
                libre::g_real_vkGetPhysicalDeviceProperties2KHR = fn;
            }
        }
    }
    pthread_mutex_unlock(&libre::g_vk_mutex);
    libre::hook_vkGetPhysicalDeviceProperties2KHR(physicalDevice, pProperties);
}

LIBRE_EXPORT uint32_t libre_get_negotiated_vulkan_version(void) {
    pthread_mutex_lock(&libre::g_vk_mutex);
    uint32_t ver = libre::g_negotiated_vk_version;
    if (ver == 0) {
        ver = libre::negotiate_vulkan_api_version_locked();
    }
    pthread_mutex_unlock(&libre::g_vk_mutex);
    return ver;
}

LIBRE_EXPORT int libre_get_preferred_vk_present_mode(void) {
    pthread_mutex_lock(&libre::g_vk_mutex);
    int mode = static_cast<int>(libre::g_preferred_present_mode);
    pthread_mutex_unlock(&libre::g_vk_mutex);
    return mode;
}

LIBRE_EXPORT void libre_vulkan_shutdown(void) {
    pthread_mutex_lock(&libre::g_vk_mutex);
    if (libre::g_owned_surface != VK_NULL_HANDLE &&
        libre::g_owned_instance != VK_NULL_HANDLE &&
        libre::g_owned_destroy_surface) {
        libre::g_owned_destroy_surface(libre::g_owned_instance, libre::g_owned_surface, nullptr);
        libre::g_owned_surface = VK_NULL_HANDLE;
    }
    if (libre::g_owned_instance != VK_NULL_HANDLE && libre::g_owned_destroy_instance) {
        libre::g_owned_destroy_instance(libre::g_owned_instance, nullptr);
        libre::g_owned_instance = VK_NULL_HANDLE;
    }
    libre::g_owned_destroy_surface = nullptr;
    libre::g_owned_destroy_instance = nullptr;
    pthread_mutex_unlock(&libre::g_vk_mutex);
}

LIBRE_EXPORT int libre_vulkan_init_and_attach_window(void* native_window,
                                                     int isAdreno,
                                                     int isMali,
                                                     int isXclipse) {
    libre::ensure_perf_mods_scanned_before_init();
    if (libre::check_and_log_mod_conflict()) {
        return 0;
    }

    if (!libre::prepare_vulkanmod_fastpath(isAdreno, isMali, isXclipse, true)) {
        LOGE("VulkanMod fast-path driver initialization failed");
        return 0;
    }

    pthread_mutex_lock(&libre::g_vk_mutex);
    if (!libre::g_real_vkGetInstanceProcAddr && !libre::acquire_vulkan_driver_locked(nullptr)) {
        pthread_mutex_unlock(&libre::g_vk_mutex);
        return 0;
    }

    uint32_t target_api = libre::negotiate_vulkan_api_version_locked();
    PFN_vkGetInstanceProcAddr gipa = libre::g_real_vkGetInstanceProcAddr;
    pthread_mutex_unlock(&libre::g_vk_mutex);

    if (!gipa || target_api == 0) return 0;

    auto fn_enum_ext = reinterpret_cast<PFN_vkEnumerateInstanceExtensionProperties>(
        gipa(VK_NULL_HANDLE, "vkEnumerateInstanceExtensionProperties"));
    auto fn_create_inst = reinterpret_cast<PFN_vkCreateInstance>(
        gipa(VK_NULL_HANDLE, "vkCreateInstance"));
    if (!fn_create_inst) {
        LOGE("vkCreateInstance unavailable in Vulkan driver");
        return 0;
    }

    bool has_surface_ext = false;
    bool has_android_surface_ext = false;
    if (fn_enum_ext) {
        uint32_t ext_count = 0;
        if (fn_enum_ext(nullptr, &ext_count, nullptr) == VK_SUCCESS && ext_count > 0) {
            if (ext_count > 256) ext_count = 256;
            VkExtensionProperties exts[256];
            VkResult ext_res = fn_enum_ext(nullptr, &ext_count, exts);
            if (ext_res == VK_SUCCESS || ext_res == VK_INCOMPLETE) {
                for (uint32_t i = 0; i < ext_count; ++i) {
                    if (strcmp(exts[i].extensionName, VK_KHR_SURFACE_EXTENSION_NAME) == 0) {
                        has_surface_ext = true;
                    } else if (strcmp(exts[i].extensionName, VK_KHR_ANDROID_SURFACE_EXTENSION_NAME) == 0) {
                        has_android_surface_ext = true;
                    }
                }
            }
        }
    }

    const char* enabled_exts[2];
    uint32_t enabled_ext_count = 0;
    if (native_window && has_surface_ext && has_android_surface_ext) {
        enabled_exts[enabled_ext_count++] = VK_KHR_SURFACE_EXTENSION_NAME;
        enabled_exts[enabled_ext_count++] = VK_KHR_ANDROID_SURFACE_EXTENSION_NAME;
    }

    VkApplicationInfo app_info{};
    app_info.sType = VK_STRUCTURE_TYPE_APPLICATION_INFO;
    app_info.pApplicationName = "LibreMobile";
    app_info.applicationVersion = VK_MAKE_API_VERSION(0, 4, 30, 0);
    app_info.pEngineName = "LibreMobile";
    app_info.engineVersion = VK_MAKE_API_VERSION(0, 4, 30, 0);
    app_info.apiVersion = target_api;

    VkInstanceCreateInfo inst_ci{};
    inst_ci.sType = VK_STRUCTURE_TYPE_INSTANCE_CREATE_INFO;
    inst_ci.pApplicationInfo = &app_info;
    inst_ci.enabledExtensionCount = enabled_ext_count;
    inst_ci.ppEnabledExtensionNames = enabled_ext_count > 0 ? enabled_exts : nullptr;

    libre_vulkan_shutdown();

    VkInstance instance = VK_NULL_HANDLE;
    VkResult res = fn_create_inst(&inst_ci, nullptr, &instance);
    if (res != VK_SUCCESS || instance == VK_NULL_HANDLE) {
        LOGE("vkCreateInstance failed (VkResult=%d, api=%u.%u)",
             static_cast<int>(res), VK_VERSION_MAJOR(target_api), VK_VERSION_MINOR(target_api));
        return 0;
    }

    auto fn_destroy_inst = reinterpret_cast<PFN_vkDestroyInstance>(gipa(instance, "vkDestroyInstance"));
    auto fn_create_android_surface = reinterpret_cast<PFN_vkCreateAndroidSurfaceKHR>(
        gipa(instance, "vkCreateAndroidSurfaceKHR"));
    auto fn_destroy_surface = reinterpret_cast<PFN_vkDestroySurfaceKHR>(
        gipa(instance, "vkDestroySurfaceKHR"));

    pthread_mutex_lock(&libre::g_vk_mutex);
    libre::register_instance_procs_locked(instance);
    libre::TrackedVkInstance* tracked = libre::find_instance_locked(instance);
    libre::TrackedVkInstance inst_snapshot = tracked ? *tracked : libre::TrackedVkInstance{};
    libre::g_owned_instance = instance;
    libre::g_owned_destroy_instance = fn_destroy_inst;
    libre::g_owned_destroy_surface = fn_destroy_surface;
    pthread_mutex_unlock(&libre::g_vk_mutex);

    VkPhysicalDevice best_phys = VK_NULL_HANDLE;
    if (inst_snapshot.enum_phys && inst_snapshot.get_phys_props) {
        uint32_t phys_count = 0;
        if (inst_snapshot.enum_phys(instance, &phys_count, nullptr) == VK_SUCCESS && phys_count > 0) {
            if (phys_count > 16) phys_count = 16;
            VkPhysicalDevice devices[16];
            VkResult pres = inst_snapshot.enum_phys(instance, &phys_count, devices);
            if (pres == VK_SUCCESS || pres == VK_INCOMPLETE) {
                int best_score = -1;
                for (uint32_t i = 0; i < phys_count; ++i) {
                    VkPhysicalDeviceProperties p{};
                    inst_snapshot.get_phys_props(devices[i], &p);
                    int s = libre::score_physical_device(p);
                    if (s > best_score) {
                        best_score = s;
                        best_phys = devices[i];
                    }
                }
            }
        }
    }

    if (best_phys != VK_NULL_HANDLE) {
        libre::query_and_log_vulkan_1_4_features(inst_snapshot, best_phys);
    }

    if (native_window && fn_create_android_surface && has_surface_ext && has_android_surface_ext) {
        VkAndroidSurfaceCreateInfoKHR surf_ci{};
        surf_ci.sType = VK_STRUCTURE_TYPE_ANDROID_SURFACE_CREATE_INFO_KHR;
        surf_ci.pNext = nullptr;
        surf_ci.flags = 0;
        surf_ci.window = static_cast<ANativeWindow*>(native_window);

        VkSurfaceKHR surface = VK_NULL_HANDLE;
        VkResult sres = fn_create_android_surface(instance, &surf_ci, nullptr, &surface);
        if (sres == VK_SUCCESS && surface != VK_NULL_HANDLE) {
            bool safe_wsi = libre::is_truthy_env(getenv("LIBRE_VULKANMOD_SAFE_WSI")) ||
                            libre::is_truthy_env(getenv("FORCE_VSYNC"));
            VkPresentModeKHR chosen = libre::select_low_latency_present_mode(
                inst_snapshot.get_present_modes, best_phys, surface, safe_wsi);

            pthread_mutex_lock(&libre::g_vk_mutex);
            libre::g_owned_surface = surface;
            libre::g_preferred_present_mode = chosen;
            pthread_mutex_unlock(&libre::g_vk_mutex);

            LOGI("Attached ANativeWindow via VkAndroidSurfaceCreateInfoKHR (presentMode=%s)",
                 libre::present_mode_name(chosen));
        } else {
            LOGW("vkCreateAndroidSurfaceKHR failed (VkResult=%d)", static_cast<int>(sres));
        }
    }

    return 1;
}
