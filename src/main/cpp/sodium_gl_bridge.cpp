#include "libremobile_internal.h"
#include "fsr1_mobile.h"
#include "glsl_patcher.h"
#include "shader_cache_prewarm.h"

#include <EGL/egl.h>
#include <ctype.h>
#include <dlfcn.h>
#include <limits.h>
#include <math.h>
#include <pthread.h>
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>

namespace libre {

namespace {

constexpr unsigned int kGlVendor = 0x1F00;
constexpr unsigned int kGlRenderer = 0x1F01;
constexpr unsigned int kGlVersion = 0x1F02;
constexpr unsigned int kGlExtensions = 0x1F03;
constexpr unsigned int kGlNumExtensions = 0x821D;
constexpr unsigned int kGlShadingLanguageVersion = 0x8B8C;
constexpr unsigned int kGlPackAlignment = 0x0D05;
constexpr unsigned int kGlMaxDrawBuffers = 0x8824;
constexpr unsigned int kGlMaxColorAttachments = 0x8CDF;
constexpr unsigned int kGlNoError = 0x0000;
constexpr unsigned int kGlInvalidOperation = 0x0502;
constexpr unsigned int kGlNearest = 0x2600;
constexpr unsigned int kGlColorBufferBit = 0x00004000;
constexpr unsigned int kGlDepthBufferBit = 0x00000100;
constexpr unsigned int kGlStencilBufferBit = 0x00000400;
constexpr unsigned int kGlAliasedLineWidthRange = 0x846E;
constexpr unsigned int kGlShaderType = 0x8B4F;
constexpr unsigned int kGlFragmentShader = 0x8B30;
constexpr unsigned int kGlFramebuffer = 0x8D40;
constexpr unsigned int kGlDrawFramebuffer = 0x8CA9;
constexpr unsigned int kGlDrawFramebufferBinding = 0x8CA6;
constexpr unsigned int kGlDepth = 0x1801;
constexpr unsigned int kGlStencil = 0x1802;
constexpr unsigned int kGlTextureFetchBarrierBit = 0x00000008;
constexpr unsigned int kGlShaderImageAccessBarrierBit = 0x00000020;
constexpr unsigned int kGlBufferUpdateBarrierBit = 0x00000200;
constexpr unsigned int kGlShaderStorageBarrierBit = 0x00002000;

// Core GLES 3.0+ & Desktop GL capabilities
constexpr unsigned int kGlBlend = 0x0BE2;
constexpr unsigned int kGlCullFace = 0x0B44;
constexpr unsigned int kGlDepthTest = 0x0B71;
constexpr unsigned int kGlDither = 0x0BD0;
constexpr unsigned int kGlPolygonOffsetFill = 0x8037;
constexpr unsigned int kGlPrimitiveRestartFixedIndex = 0x8D69;
constexpr unsigned int kGlRasterizerDiscard = 0x8C89;
constexpr unsigned int kGlSampleAlphaToCoverage = 0x809E;
constexpr unsigned int kGlSampleCoverage = 0x80A0;
constexpr unsigned int kGlSampleMask = 0x8E51;
constexpr unsigned int kGlScissorTest = 0x0C11;
constexpr unsigned int kGlStencilTest = 0x0B90;

// Conditional / Desktop GL capabilities
constexpr unsigned int kGlDebugOutput = 0x92E0;
constexpr unsigned int kGlDebugOutputSynchronous = 0x8242;
constexpr unsigned int kGlSampleShading = 0x8C36;
constexpr unsigned int kGlFramebufferSrgb = 0x8DB9;
constexpr unsigned int kGlMultisample = 0x809D;
constexpr unsigned int kGlLineSmooth = 0x0B20;
constexpr unsigned int kGlPointSmooth = 0x0B10;
constexpr unsigned int kGlPolygonSmooth = 0x0B41;
constexpr unsigned int kGlTextureCubeMapSeamless = 0x884F;
constexpr unsigned int kGlProgramPointSize = 0x8642;
constexpr unsigned int kGlDepthClamp = 0x864F;
constexpr unsigned int kGlColorLogicOp = 0x0BF2;
constexpr unsigned int kGlPrimitiveRestart = 0x8F9D;
constexpr unsigned int kGlPolygonOffsetPoint = 0x2A01;
constexpr unsigned int kGlPolygonOffsetLine = 0x2A02;
constexpr unsigned int kGlSampleAlphaToOne = 0x809F;
constexpr unsigned int kGlClipDistance0 = 0x3000;
constexpr unsigned int kGlClipDistance1 = 0x3001;
constexpr unsigned int kGlClipDistance2 = 0x3002;
constexpr unsigned int kGlClipDistance3 = 0x3003;
constexpr unsigned int kGlClipDistance4 = 0x3004;
constexpr unsigned int kGlClipDistance5 = 0x3005;
constexpr unsigned int kGlClipDistance6 = 0x3006;
constexpr unsigned int kGlClipDistance7 = 0x3007;

// Legacy fixed-function no-op capabilities
constexpr unsigned int kGlTexture2d = 0x0DE1;
constexpr unsigned int kGlAlphaTest = 0x0BC0;
constexpr unsigned int kGlFog = 0x0B60;
constexpr unsigned int kGlLighting = 0x0B50;
constexpr unsigned int kGlColorMaterial = 0x0B57;
constexpr unsigned int kGlNormalize = 0x0BA1;
constexpr unsigned int kGlRescaleNormal = 0x803A;

// Proxy texture targets & query enums
constexpr unsigned int kGlProxyTexture1d = 0x8063;
constexpr unsigned int kGlProxyTexture2d = 0x8064;
constexpr unsigned int kGlProxyTexture3d = 0x8070;
constexpr unsigned int kGlProxyTextureCubeMap = 0x851B;
constexpr unsigned int kGlProxyTexture2dArray = 0x8C1B;
constexpr unsigned int kGlTextureWidth = 0x1000;
constexpr unsigned int kGlTextureHeight = 0x1001;
constexpr unsigned int kGlTextureInternalFormat = 0x1003;
constexpr unsigned int kGlTextureDepth = 0x8071;
constexpr unsigned int kGlMaxTextureSize = 0x0D33;
constexpr unsigned int kGlMax3dTextureSize = 0x8073;
constexpr unsigned int kGlMaxCubeMapTextureSize = 0x851C;
constexpr unsigned int kGlMaxArrayTextureLayers = 0x88FF;

constexpr unsigned int kGlMapReadBit = 0x0001;
constexpr unsigned int kGlMapWriteBit = 0x0002;
constexpr unsigned int kGlMapPersistentBit = 0x0040;
constexpr unsigned int kGlMapCoherentBit = 0x0080;

constexpr ptrdiff_t kDrawElementsIndirectCmdSize = 20;
constexpr ptrdiff_t kDrawArraysIndirectCmdSize = 16;

using GLubyte = unsigned char;
using GLenum = unsigned int;
using GLint = int;
using GLuint = unsigned int;
using GLsizei = int;
using GLbitfield = unsigned int;
using GLfloat = float;

using PFNGLGETSTRINGPROC = const GLubyte* (*)(GLenum);
using PFNGLGETSTRINGIPROC = const GLubyte* (*)(GLenum, GLint);
using PFNGLGETINTEGERVPROC = void (*)(GLenum, GLint*);
using PFNGLGETERRORPROC = GLenum (*)(void);
using PFNGLGETFLOATVPROC = void (*)(GLenum, GLfloat*);
using PFNGLDISPATCHCOMPUTEPROC = void (*)(GLuint, GLuint, GLuint);
using PFNGLMEMORYBARRIERPROC = void (*)(GLbitfield);
using PFNGLBLITFRAMEBUFFERPROC = void (*)(GLint, GLint, GLint, GLint, GLint, GLint, GLint, GLint, GLbitfield, GLenum);
using PFNGLLINEWIDTHPROC = void (*)(GLfloat);
using PFNGLPOLYGONOFFSETPROC = void (*)(GLfloat, GLfloat);
using PFNGLSHADERSOURCEPROC = void (*)(GLuint, GLsizei, const char* const*, const GLint*);
using PFNGLGETSHADERIVPROC = void (*)(GLuint, GLenum, GLint*);
using PFNGLINVALIDATEFRAMEBUFFERPROC = void (*)(GLenum, GLsizei, const GLenum*);
using PFNGLBUFFERSTORAGEPROC = void (*)(GLenum, ptrdiff_t, const void*, GLbitfield);
using PFNGLNAMEDBUFFERSTORAGEPROC = void (*)(GLuint, ptrdiff_t, const void*, GLbitfield);
using PFNGLBUFFERDATAPROC = void (*)(GLenum, ptrdiff_t, const void*, GLenum);
using PFNGLMAPBUFFERRANGEPROC = void* (*)(GLenum, ptrdiff_t, ptrdiff_t, GLbitfield);
using PFNGLFLUSHMAPPEDBUFFERRANGEPROC = void (*)(GLenum, ptrdiff_t, ptrdiff_t);
using PFNGLMULTIDRAWELEMENTSINDIRECTPROC = void (*)(GLenum, GLenum, const void*, GLsizei, GLsizei);
using PFNGLMULTIDRAWARRAYSINDIRECTPROC = void (*)(GLenum, const void*, GLsizei, GLsizei);
using PFNGLDRAWELEMENTSINDIRECTPROC = void (*)(GLenum, GLenum, const void*);
using PFNGLDRAWARRAYSINDIRECTPROC = void (*)(GLenum, const void*);
using PFNGLDRAWELEMENTSPROC = void (*)(GLenum, GLsizei, GLenum, const void*);
using PFNGLDRAWARRAYSPROC = void (*)(GLenum, GLint, GLsizei);
using PFNGLDRAWELEMENTSBASEVERTEXPROC = void (*)(GLenum, GLsizei, GLenum, const void*, GLint);
using PFNGLMULTIDRAWELEMENTSPROC = void (*)(GLenum, const GLsizei*, GLenum, const void* const*, GLsizei);
using PFNGLMULTIDRAWARRAYSPROC = void (*)(GLenum, const GLint*, const GLsizei*, GLsizei);
using PFNGLMULTIDRAWELEMENTSBASEVERTEXPROC = void (*)(GLenum, const GLsizei*, GLenum, const void* const*, GLsizei, const GLint*);
using PFNGLFLUSHPROC = void (*)(void);
using PFNGLFINISHPROC = void (*)(void);
using PFNGLCLEARPROC = void (*)(GLbitfield);
using PFNGLCLEARCOLORPROC = void (*)(GLfloat, GLfloat, GLfloat, GLfloat);
using PFNGLVIEWPORTPROC = void (*)(GLint, GLint, GLsizei, GLsizei);
using PFNGLREADPIXELSPROC = void (*)(GLint, GLint, GLsizei, GLsizei, GLenum, GLenum, void*);
using PFNGLPIXELSTOREIPROC = void (*)(GLenum, GLint);
using PFNGLENABLEPROC = void (*)(GLenum);
using PFNGLDISABLEPROC = void (*)(GLenum);
using PFNGLTEXIMAGE1DPROC = void (*)(GLenum, GLint, GLint, GLsizei, GLint, GLenum, GLenum, const void*);
using PFNGLTEXIMAGE2DPROC = void (*)(GLenum, GLint, GLint, GLsizei, GLsizei, GLint, GLenum, GLenum, const void*);
using PFNGLTEXIMAGE3DPROC = void (*)(GLenum, GLint, GLint, GLsizei, GLsizei, GLsizei, GLint, GLenum, GLenum, const void*);
using PFNGLGETTEXLEVELPARAMETERIVPROC = void (*)(GLenum, GLint, GLenum, GLint*);
using PFNGLGETTEXLEVELPARAMETERFVPROC = void (*)(GLenum, GLint, GLenum, GLfloat*);
using PFNGLBINDFRAMEBUFFERPROC = void (*)(GLenum, GLuint);
using PFNGLDELETEFRAMEBUFFERSPROC = void (*)(GLsizei, const GLuint*);
using PFNGLPOPATTRIBPROC = void (*)(void);

using PFNEGLGETDISPLAYPROC = EGLDisplay (*)(EGLNativeDisplayType);
using PFNEGLGETPLATFORMDISPLAYPROC = EGLDisplay (*)(EGLenum, void*, const EGLAttrib*);
using PFNEGLINITIALIZEPROC = EGLBoolean (*)(EGLDisplay, EGLint*, EGLint*);
using PFNEGLTERMINATEPROC = EGLBoolean (*)(EGLDisplay);
using PFNEGLQUERYSTRINGPROC = const char* (*)(EGLDisplay, EGLint);
using PFNEGLGETCONFIGSPROC = EGLBoolean (*)(EGLDisplay, EGLConfig*, EGLint, EGLint*);
using PFNEGLCHOOSECONFIGPROC = EGLBoolean (*)(EGLDisplay, const EGLint*, EGLConfig*, EGLint, EGLint*);
using PFNEGLGETCONFIGATTRIBPROC = EGLBoolean (*)(EGLDisplay, EGLConfig, EGLint, EGLint*);
using PFNEGLCREATEWINDOWSURFACEPROC = EGLSurface (*)(EGLDisplay, EGLConfig, EGLNativeWindowType, const EGLint*);
using PFNEGLCREATEPLATFORMWINDOWSURFACEPROC = EGLSurface (*)(EGLDisplay, EGLConfig, void*, const EGLAttrib*);
using PFNEGLCREATEPBUFFERSURFACEPROC = EGLSurface (*)(EGLDisplay, EGLConfig, const EGLint*);
using PFNEGLCREATEPIXMAPSURFACEPROC = EGLSurface (*)(EGLDisplay, EGLConfig, EGLNativePixmapType, const EGLint*);
using PFNEGLCREATEPBUFFERFROMCLIENTBUFFERPROC = EGLSurface (*)(EGLDisplay, EGLenum, EGLClientBuffer, EGLConfig, const EGLint*);
using PFNEGLCREATEPLATFORMPIXMAPSURFACEPROC = EGLSurface (*)(EGLDisplay, EGLConfig, void*, const EGLAttrib*);
using PFNEGLDESTROYSURFACEPROC = EGLBoolean (*)(EGLDisplay, EGLSurface);
using PFNEGLQUERYSURFACEPROC = EGLBoolean (*)(EGLDisplay, EGLSurface, EGLint, EGLint*);
using PFNEGLSURFACEATTRIBPROC = EGLBoolean (*)(EGLDisplay, EGLSurface, EGLint, EGLint);
using PFNEGLBINDTEXIMAGEPROC = EGLBoolean (*)(EGLDisplay, EGLSurface, EGLint);
using PFNEGLRELEASETEXIMAGEPROC = EGLBoolean (*)(EGLDisplay, EGLSurface, EGLint);
using PFNEGLCOPYBUFFERSPROC = EGLBoolean (*)(EGLDisplay, EGLSurface, EGLNativePixmapType);
using PFNEGLBINDAPIPROC = EGLBoolean (*)(EGLenum);
using PFNEGLQUERYAPIPROC = EGLenum (*)(void);
using PFNEGLWAITCLIENTPROC = EGLBoolean (*)(void);
using PFNEGLWAITGLPROC = EGLBoolean (*)(void);
using PFNEGLWAITNATIVEPROC = EGLBoolean (*)(EGLint);
using PFNEGLCREATECONTEXTPROC = EGLContext (*)(EGLDisplay, EGLConfig, EGLContext, const EGLint*);
using PFNEGLDESTROYCONTEXTPROC = EGLBoolean (*)(EGLDisplay, EGLContext);
using PFNEGLMAKECURRENTPROC = EGLBoolean (*)(EGLDisplay, EGLSurface, EGLSurface, EGLContext);
using PFNEGLGETCURRENTCONTEXTPROC = EGLContext (*)(void);
using PFNEGLGETCURRENTDISPLAYPROC = EGLDisplay (*)(void);
using PFNEGLGETCURRENTSURFACEPROC = EGLSurface (*)(EGLint);
using PFNEGLQUERYCONTEXTPROC = EGLBoolean (*)(EGLDisplay, EGLContext, EGLint, EGLint*);
using PFNEGLSWAPBUFFERSPROC = EGLBoolean (*)(EGLDisplay, EGLSurface);
using PFNEGLSWAPINTERVALPROC = EGLBoolean (*)(EGLDisplay, EGLint);
using PFNEGLGETERRORPROC = EGLint (*)(void);
using PFNEGLRELEASETHREADPROC = EGLBoolean (*)(void);
using PFNEGLCREATESYNCPROC = void* (*)(EGLDisplay, EGLenum, const EGLAttrib*);
using PFNEGLDESTROYSYNCPROC = EGLBoolean (*)(EGLDisplay, void*);
using PFNEGLCLIENTWAITSYNCPROC = EGLint (*)(EGLDisplay, void*, EGLint, uint64_t);
using PFNEGLGETSYNCATTRIBPROC = EGLBoolean (*)(EGLDisplay, void*, EGLint, EGLAttrib*);
using PFNEGLWAITSYNCPROC = EGLBoolean (*)(EGLDisplay, void*, EGLint);
using PFNEGLCREATEIMAGEPROC = void* (*)(EGLDisplay, EGLContext, EGLenum, EGLClientBuffer, const EGLAttrib*);
using PFNEGLDESTROYIMAGEPROC = EGLBoolean (*)(EGLDisplay, void*);

pthread_once_t g_gl_init_once = PTHREAD_ONCE_INIT;
pthread_mutex_t g_ext_mutex = PTHREAD_MUTEX_INITIALIZER;
pthread_mutex_t g_proc_mutex = PTHREAD_MUTEX_INITIALIZER;
pthread_mutex_t g_gl_state_mutex = PTHREAD_MUTEX_INITIALIZER;
thread_local char t_branded_renderer[512] = {0};
thread_local char t_branded_version[512] = {0};

bool g_libre_mobile_active = true;
void* g_current_egl_handle = nullptr;
void* g_system_gles_handle = nullptr;

void* acquire_system_gles_handle() {
    void* h = __atomic_load_n(&g_system_gles_handle, __ATOMIC_ACQUIRE);
    if (h) return h;
    static const char* const kCandidates[] = {
        "libGLESv3.so",
        "libGLESv2.so",
        "libGL.so.1",
        "libGL.so"
    };
    for (const char* soname : kCandidates) {
        h = dlopen(soname, RTLD_NOLOAD);
        if (!h) h = dlopen(soname, RTLD_NOW | RTLD_LOCAL);
        if (h) {
            __atomic_store_n(&g_system_gles_handle, h, __ATOMIC_RELEASE);
            return h;
        }
    }
    return nullptr;
}

PFNGLGETSTRINGPROC g_real_glGetString = nullptr;
PFNGLGETSTRINGIPROC g_real_glGetStringi = nullptr;
PFNGLGETINTEGERVPROC g_real_glGetIntegerv = nullptr;
PFNEGLGETPROCADDRESSPROC g_real_eglGetProcAddress = nullptr;
PFNEGLSWAPBUFFERSPROC g_real_eglSwapBuffers = nullptr;
PFNEGLSWAPINTERVALPROC g_real_eglSwapInterval = nullptr;

PFNGLBUFFERSTORAGEPROC g_real_glBufferStorage = nullptr;
PFNGLBUFFERSTORAGEPROC g_real_glBufferStorageEXT = nullptr;
PFNGLNAMEDBUFFERSTORAGEPROC g_real_glNamedBufferStorage = nullptr;
PFNGLBUFFERDATAPROC g_real_glBufferData = nullptr;
PFNGLMAPBUFFERRANGEPROC g_real_glMapBufferRange = nullptr;
PFNGLFLUSHMAPPEDBUFFERRANGEPROC g_real_glFlushMappedBufferRange = nullptr;
PFNGLMULTIDRAWELEMENTSINDIRECTPROC g_real_glMultiDrawElementsIndirect = nullptr;
PFNGLMULTIDRAWARRAYSINDIRECTPROC g_real_glMultiDrawArraysIndirect = nullptr;
PFNGLDRAWELEMENTSINDIRECTPROC g_real_glDrawElementsIndirect = nullptr;
PFNGLDRAWARRAYSINDIRECTPROC g_real_glDrawArraysIndirect = nullptr;
PFNGLDRAWELEMENTSPROC g_real_glDrawElements = nullptr;
PFNGLDRAWARRAYSPROC g_real_glDrawArrays = nullptr;
PFNGLDRAWELEMENTSBASEVERTEXPROC g_real_glDrawElementsBaseVertex = nullptr;
PFNGLMULTIDRAWELEMENTSPROC g_real_glMultiDrawElements = nullptr;
PFNGLMULTIDRAWARRAYSPROC g_real_glMultiDrawArrays = nullptr;
PFNGLMULTIDRAWELEMENTSBASEVERTEXPROC g_real_glMultiDrawElementsBaseVertex = nullptr;
PFNGLFLUSHPROC g_real_glFlush = nullptr;
PFNGLFINISHPROC g_real_glFinish = nullptr;
PFNGLCLEARPROC g_real_glClear = nullptr;
PFNGLCLEARCOLORPROC g_real_glClearColor = nullptr;
PFNGLVIEWPORTPROC g_real_glViewport = nullptr;
PFNGLREADPIXELSPROC g_real_glReadPixels = nullptr;
PFNGLPIXELSTOREIPROC g_real_glPixelStorei = nullptr;
PFNGLGETERRORPROC g_real_glGetError = nullptr;
PFNGLGETFLOATVPROC g_real_glGetFloatv = nullptr;
PFNGLDISPATCHCOMPUTEPROC g_real_glDispatchCompute = nullptr;
PFNGLMEMORYBARRIERPROC g_real_glMemoryBarrier = nullptr;
PFNGLBLITFRAMEBUFFERPROC g_real_glBlitFramebuffer = nullptr;
PFNGLLINEWIDTHPROC g_real_glLineWidth = nullptr;
PFNGLPOLYGONOFFSETPROC g_real_glPolygonOffset = nullptr;
PFNGLSHADERSOURCEPROC g_real_glShaderSource = nullptr;
PFNGLGETSHADERIVPROC g_real_glGetShaderiv = nullptr;
PFNGLINVALIDATEFRAMEBUFFERPROC g_real_glInvalidateFramebuffer = nullptr;
PFNGLENABLEPROC g_real_glEnable = nullptr;
PFNGLDISABLEPROC g_real_glDisable = nullptr;
PFNGLTEXIMAGE1DPROC g_real_glTexImage1D = nullptr;
PFNGLTEXIMAGE2DPROC g_real_glTexImage2D = nullptr;
PFNGLTEXIMAGE3DPROC g_real_glTexImage3D = nullptr;
PFNGLGETTEXLEVELPARAMETERIVPROC g_real_glGetTexLevelParameteriv = nullptr;
PFNGLGETTEXLEVELPARAMETERFVPROC g_real_glGetTexLevelParameterfv = nullptr;
PFNGLBINDFRAMEBUFFERPROC g_real_glBindFramebuffer = nullptr;
PFNGLDELETEFRAMEBUFFERSPROC g_real_glDeleteFramebuffers = nullptr;
PFNGLPOPATTRIBPROC g_real_glPopAttrib = nullptr;
bool g_is_mali_gpu = false;
bool g_is_adreno_gpu = false;
bool g_is_xclipse_gpu = false;
bool g_allow_glfinish = false;
bool g_backend_is_desktop_gl = false;
int g_vk_bypass_cached = -1;

uint32_t g_gl_state_epoch = 1;
thread_local uint32_t t_cap_epoch = 0;
thread_local uint32_t t_cap_known = 0;
thread_local uint32_t t_cap_enabled = 0;
thread_local GLuint t_bound_draw_fbo = 0;
thread_local bool t_draw_fbo_tracked = false;

int cap_shadow_bit(GLenum cap) {
    // Non-indexed global enable/disable capabilities only.
    // GL_BLEND and GL_SCISSOR_TEST are intentionally excluded because
    // glEnablei/glDisablei can modify them per draw buffer / viewport.
    switch (cap) {
        case kGlCullFace:                   return 0;
        case kGlDepthTest:                  return 1;
        case kGlDither:                     return 2;
        case kGlPolygonOffsetFill:          return 3;
        case kGlPrimitiveRestartFixedIndex: return 4;
        case kGlRasterizerDiscard:          return 5;
        case kGlSampleAlphaToCoverage:      return 6;
        case kGlSampleCoverage:             return 7;
        case kGlSampleMask:                 return 8;
        case kGlStencilTest:                return 9;
        case kGlPrimitiveRestart:
            return __atomic_load_n(&g_backend_is_desktop_gl, __ATOMIC_ACQUIRE) ? 10 : 4;
        case kGlFramebufferSrgb:            return 11;
        case kGlDepthClamp:                 return 12;
        case kGlColorLogicOp:               return 13;
        case kGlProgramPointSize:           return 14;
        case kGlTextureCubeMapSeamless:     return 15;
        case kGlMultisample:                return 16;
        case kGlLineSmooth:                 return 17;
        default:                            return -1;
    }
}

void sync_cap_shadow_epoch() {
    uint32_t epoch = __atomic_load_n(&g_gl_state_epoch, __ATOMIC_ACQUIRE);
    if (t_cap_epoch != epoch) {
        t_cap_epoch = epoch;
        t_cap_known = 0;
        t_cap_enabled = 0;
    }
}

struct GlBackendCaps {
    bool is_gles;
    bool is_desktop_gl;
    int major_version;
    int minor_version;
    bool has_khr_debug;
    bool has_srgb_write_ctrl;
    bool has_depth_clamp;
    bool has_clip_cull_dist;
    bool has_sample_shading;
    GLint max_texture_size;
    GLint max_3d_texture_size;
    GLint max_cube_map_size;
    GLint max_array_layers;
};

GlBackendCaps g_backend_caps = {
    true, false, 3, 0, false, false, false, false, false,
    16384, 2048, 16384, 256
};
bool g_backend_caps_probed = false;

struct ProxyTexState {
    GLint level;
    GLint width;
    GLint height;
    GLint depth;
    GLint internal_format;
};

constexpr size_t kProxySlotCount = 5;
ProxyTexState g_proxy_tex[kProxySlotCount] = {};

constexpr size_t kMaxLoggedUnhandledCaps = 64;
GLenum g_unhandled_caps[kMaxLoggedUnhandledCaps] = {};
size_t g_unhandled_cap_count = 0;

bool g_quirks_probed = false;
bool g_quirk_strip_coherent_fallback = false;
bool g_quirk_emulate_mdi = false;
bool g_allow_buffer_storage_ext = true;
bool g_allow_mdi_ext = true;
bool g_allow_fd_interop_exts = false;

const char* const kRequiredModExts[] = {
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
    "GL_ARB_draw_buffers_blend",
    "GL_ARB_geometry_shader4",
    "GL_EXT_geometry_shader4",
    "GL_ARB_tessellation_shader",
    "GL_EXT_memory_object",
    "GL_EXT_memory_object_fd",
    "GL_EXT_semaphore",
    "GL_EXT_semaphore_fd"
};
constexpr size_t kRequiredModExtCount = sizeof(kRequiredModExts) / sizeof(kRequiredModExts[0]);

const char* g_missing_exts[kRequiredModExtCount];
size_t g_missing_ext_count = 0;
GLint g_cached_real_ext_count = -1;
GLint g_masked_mdi_index = -1;
char* g_cached_ext_str = nullptr;
char* g_fallback_ext_str = nullptr;

bool str_starts_with_ci(const char* s, const char* prefix) {
    if (!s || !prefix) return false;
    while (*prefix != '\0') {
        if (*s == '\0') return false;
        if (tolower(static_cast<unsigned char>(*s)) !=
            tolower(static_cast<unsigned char>(*prefix))) {
            return false;
        }
        ++s;
        ++prefix;
    }
    return true;
}

bool str_equals_ci_n(const char* s, size_t len, const char* lit) {
    size_t l = strlen(lit);
    if (len != l) return false;
    for (size_t i = 0; i < l; ++i) {
        if (tolower(static_cast<unsigned char>(s[i])) !=
            tolower(static_cast<unsigned char>(lit[i]))) {
            return false;
        }
    }
    return true;
}

bool str_starts_with_ci_n(const char* s, size_t len, const char* lit) {
    size_t l = strlen(lit);
    if (len < l) return false;
    for (size_t i = 0; i < l; ++i) {
        if (tolower(static_cast<unsigned char>(s[i])) !=
            tolower(static_cast<unsigned char>(lit[i]))) {
            return false;
        }
    }
    return true;
}

bool str_contains_ci_n(const char* s, size_t len, const char* needle) {
    size_t nlen = strlen(needle);
    if (nlen == 0) return true;
    if (len < nlen) return false;
    for (size_t i = 0; i + nlen <= len; ++i) {
        bool match = true;
        for (size_t j = 0; j < nlen; ++j) {
            if (tolower(static_cast<unsigned char>(s[i + j])) !=
                tolower(static_cast<unsigned char>(needle[j]))) {
                match = false;
                break;
            }
        }
        if (match) return true;
    }
    return false;
}

void trim_inplace(char* s) {
    if (!s) return;
    size_t start = 0;
    while (s[start] == ' ' || s[start] == '\t' || s[start] == '\r' || s[start] == '\n') {
        ++start;
    }
    size_t len = strlen(s + start);
    while (len > 0) {
        char c = s[start + len - 1];
        if (c == ' ' || c == '\t' || c == '\r' || c == '\n') {
            --len;
        } else {
            break;
        }
    }
    if (start > 0 && len > 0) {
        memmove(s, s + start, len);
    }
    s[len] = '\0';
}

void extract_vulkan_version_token(const char* raw_c, char* out, size_t out_cap) {
    if (!out || out_cap == 0) return;
    out[0] = '\0';
    if (!raw_c) return;

    size_t raw_len = strlen(raw_c);
    size_t best_ver_len = 0;
    const char* best_ver_start = nullptr;

    for (size_t i = 0; i + 7 < raw_len; ++i) {
        if (!str_starts_with_ci_n(raw_c + i, raw_len - i, "Vulkan ")) continue;
        const char* p = raw_c + i + 7;
        while (*p == ' ' || *p == '\t') ++p;
        if (!isdigit(static_cast<unsigned char>(*p))) continue;
        const char* vstart = p;
        while (isdigit(static_cast<unsigned char>(*p))) ++p;
        while (*p == '.' && isdigit(static_cast<unsigned char>(p[1]))) {
            ++p;
            while (isdigit(static_cast<unsigned char>(*p))) ++p;
        }
        size_t vlen = static_cast<size_t>(p - vstart);
        if (vlen > best_ver_len) {
            best_ver_len = vlen;
            best_ver_start = vstart;
        }
    }

    if (best_ver_start && best_ver_len > 0) {
        size_t max_v = (out_cap > 8) ? (out_cap - 8) : 0;
        if (best_ver_len > max_v) best_ver_len = max_v;
        snprintf(out, out_cap, "Vulkan %.*s", static_cast<int>(best_ver_len), best_ver_start);
    }
}

void format_short_gl_renderer(const char* raw_c, char* out, size_t out_cap) {
    if (!out || out_cap == 0) return;
    if (!raw_c || raw_c[0] == '\0') {
        snprintf(out, out_cap, "LibreMobile-%s", LIBRE_MOBILE_VERSION_STR);
        return;
    }

    char vk_ver[48];
    extract_vulkan_version_token(raw_c, vk_ver, sizeof(vk_ver));

    char work[512];
    snprintf(work, sizeof(work), "%s", raw_c);
    trim_inplace(work);

    if (strncmp(work, "LibreMobile-", 12) == 0) {
        const char* pipe = strstr(work, " | ");
        if (pipe) {
            size_t tail_len = strlen(pipe + 3);
            memmove(work, pipe + 3, tail_len + 1);
            trim_inplace(work);
        } else {
            snprintf(out, out_cap, "%s", work);
            return;
        }
    }

    if (str_starts_with_ci(work, "zink ")) {
        size_t wlen = strlen(work);
        const char* first_open = strchr(work, '(');
        if (first_open && wlen > 0 && work[wlen - 1] == ')') {
            const char* last_close = work + wlen - 1;
            if (last_close > first_open + 1) {
                size_t inner_len = static_cast<size_t>(last_close - (first_open + 1));
                memmove(work, first_open + 1, inner_len);
                work[inner_len] = '\0';
                trim_inplace(work);
            }
        }
    }

    static const char* const kDriverTags[] = {
        "_PROPRIETARY",
        "MESA_",
        "MALI_",
        "QUALCOMM_",
        "SAMSUNG_",
        "RADV_",
        "TURNIP",
        "LLVMPIPE",
        "ZINK"
    };

    while (true) {
        size_t wlen = strlen(work);
        if (wlen == 0 || work[wlen - 1] != ')') break;

        int depth = 0;
        size_t open_idx = wlen;
        for (size_t i = wlen; i > 0; --i) {
            char c = work[i - 1];
            if (c == ')') {
                ++depth;
            } else if (c == '(') {
                --depth;
                if (depth == 0) {
                    open_idx = i - 1;
                    break;
                }
            }
        }
        if (open_idx >= wlen) break;

        size_t prefix_len = open_idx;
        while (prefix_len > 0 && (work[prefix_len - 1] == ' ' || work[prefix_len - 1] == '\t')) {
            --prefix_len;
        }
        if (prefix_len == 0) break;

        const char* inner = work + open_idx + 1;
        size_t inner_len = (wlen - 1) - (open_idx + 1);
        while (inner_len > 0 && (inner[0] == ' ' || inner[0] == '\t')) {
            ++inner;
            --inner_len;
        }
        while (inner_len > 0 && (inner[inner_len - 1] == ' ' || inner[inner_len - 1] == '\t')) {
            --inner_len;
        }

        bool strip = str_contains_ci_n(inner, inner_len, "Vulkan ");
        if (!strip) {
            for (const char* tag : kDriverTags) {
                if (str_contains_ci_n(inner, inner_len, tag)) {
                    strip = true;
                    break;
                }
            }
        }
        if (!strip && inner_len >= prefix_len) {
            bool dup = true;
            for (size_t i = 0; i < prefix_len; ++i) {
                if (tolower(static_cast<unsigned char>(inner[i])) !=
                    tolower(static_cast<unsigned char>(work[i]))) {
                    dup = false;
                    break;
                }
            }
            if (dup) strip = true;
        }

        if (!strip) break;
        work[prefix_len] = '\0';
        trim_inplace(work);
    }

    if (work[0] == '\0') {
        snprintf(work, sizeof(work), "%s", raw_c);
        trim_inplace(work);
    }

    if (vk_ver[0] != '\0' && strcasestr(work, "Vulkan ") == nullptr) {
        snprintf(out, out_cap, "%s (%s)", work, vk_ver);
    } else {
        snprintf(out, out_cap, "%s", work);
    }
}

void format_short_gl_version(const char* raw_c, bool force_core_330, char* out, size_t out_cap) {
    if (!out || out_cap == 0) return;
    if (!raw_c || raw_c[0] == '\0') {
        snprintf(out, out_cap, "%s LibreMobile-%s",
                 force_core_330 ? "3.3.0" : "4.6.0", LIBRE_MOBILE_VERSION_STR);
        return;
    }

    char lead_ver[32];
    const char* rest = raw_c;
    if (raw_c[0] >= '0' && raw_c[0] <= '9') {
        size_t i = 0;
        while (raw_c[i] != '\0' && raw_c[i] != ' ' && raw_c[i] != '\t' && i < sizeof(lead_ver) - 1) {
            lead_ver[i] = raw_c[i];
            ++i;
        }
        lead_ver[i] = '\0';
        rest = raw_c + i;
        while (*rest == ' ' || *rest == '\t') ++rest;
    } else {
        snprintf(lead_ver, sizeof(lead_ver), "%s", force_core_330 ? "3.3.0" : "4.6.0");
    }

    char detail[256];
    size_t dw = 0;
    bool pending_space = false;
    const char* p = rest;
    while (*p != '\0') {
        if (*p == ' ' || *p == '\t') {
            if (dw > 0) pending_space = true;
            ++p;
            continue;
        }
        if (*p == '(') {
            int depth = 0;
            const char* q = p;
            while (*q != '\0') {
                if (*q == '(') ++depth;
                else if (*q == ')') {
                    --depth;
                    if (depth == 0) break;
                }
                ++q;
            }
            if (*q == ')') {
                const char* inner = p + 1;
                size_t inner_len = static_cast<size_t>(q - inner);
                while (inner_len > 0 && (inner[0] == ' ' || inner[0] == '\t')) {
                    ++inner;
                    --inner_len;
                }
                while (inner_len > 0 && (inner[inner_len - 1] == ' ' || inner[inner_len - 1] == '\t')) {
                    --inner_len;
                }
                bool drop = str_equals_ci_n(inner, inner_len, "Core Profile") ||
                            str_equals_ci_n(inner, inner_len, "Compatibility Profile") ||
                            str_starts_with_ci_n(inner, inner_len, "git-") ||
                            str_starts_with_ci_n(inner, inner_len, "git ");
                if (drop) {
                    p = q + 1;
                    continue;
                }
            }
        }
        if (pending_space && dw + 1 < sizeof(detail)) {
            detail[dw++] = ' ';
            pending_space = false;
        }
        if (dw + 1 < sizeof(detail)) {
            detail[dw++] = *p;
        }
        ++p;
    }
    while (dw > 0 && (detail[dw - 1] == ' ' || detail[dw - 1] == '\t')) {
        --dw;
    }
    detail[dw] = '\0';

    if (detail[0] != '\0') {
        snprintf(out, out_cap, "%s LibreMobile-%s (%s)", lead_ver, LIBRE_MOBILE_VERSION_STR, detail);
    } else {
        snprintf(out, out_cap, "%s LibreMobile-%s", lead_ver, LIBRE_MOBILE_VERSION_STR);
    }
}

bool is_vulkanmod_bypass_active() {
    uint32_t mods = __atomic_load_n(&active_perf_mods, __ATOMIC_ACQUIRE);
    if ((mods & MOD_VULKANMOD) && !(mods & (MOD_SODIUM | MOD_IRIS))) {
        return true;
    }
    int cached = __atomic_load_n(&g_vk_bypass_cached, __ATOMIC_ACQUIRE);
    if (cached >= 0) return cached != 0;
    bool bypass = false;
    if (is_native_vulkan_api_env() && !(mods & MOD_IRIS)) {
        bypass = true;
    } else {
        const char* active_vm = getenv("LIBRE_VULKANMOD_ICD_BYPASS");
        bypass = active_vm && (strcmp(active_vm, "1") == 0 || strcasecmp(active_vm, "true") == 0);
    }
    __atomic_store_n(&g_vk_bypass_cached, bypass ? 1 : 0, __ATOMIC_RELEASE);
    return bypass;
}

bool is_truthy_env(const char* val) {
    return val && (strcmp(val, "1") == 0 || strcasecmp(val, "true") == 0);
}

bool is_falsy_env(const char* val) {
    return val && (strcmp(val, "0") == 0 || strcasecmp(val, "false") == 0);
}

bool is_mobileglues_active() {
    const char* backend = getenv("LIBRE_SODIUM_BACKEND");
    if (backend && strcasecmp(backend, "mobileglues") == 0) return true;
    if (backend && strcasecmp(backend, "zink") == 0) return false;

    if (dlopen("libmobileglues.so", RTLD_NOLOAD) != nullptr) return true;

    const char* libgl_gles = getenv("LIBGL_GLES");
    if (libgl_gles && strcasestr(libgl_gles, "mobileglues") != nullptr) return true;
    const char* libgl_egl = getenv("LIBGL_EGL");
    if (libgl_egl && strcasestr(libgl_egl, "mobileglues") != nullptr) return true;
    return false;
}

bool handle_belongs_to_self(void* handle) {
    if (!handle) return false;
    auto egpa = reinterpret_cast<PFNEGLGETPROCADDRESSPROC>(dlsym(handle, "eglGetProcAddress"));
    return egpa == reinterpret_cast<PFNEGLGETPROCADDRESSPROC>(&eglGetProcAddress) ||
           egpa == reinterpret_cast<PFNEGLGETPROCADDRESSPROC>(&libre_eglGetProcAddress);
}

void* try_open_egl_in_search_dirs(const char* soname) {
    void* h = dlopen(soname, RTLD_NOLOAD);
    if (h && !handle_belongs_to_self(h)) return h;

    static const char* const kDirEnvVars[] = {
        "LIBRE_VERSION_NATIVES_DIR",
        "POJAV_NATIVE_LIB_DIR"
    };
    for (const char* env_key : kDirEnvVars) {
        const char* dir = getenv(env_key);
        if (!dir || dir[0] == '\0') continue;
        char buf[PATH_MAX];
        int n = snprintf(buf, sizeof(buf), "%s/%s", dir, soname);
        if (n > 0 && static_cast<size_t>(n) < sizeof(buf)) {
            h = dlopen(buf, RTLD_NOW | RTLD_LOCAL);
            if (h && !handle_belongs_to_self(h)) return h;
        }
    }

    h = dlopen(soname, RTLD_NOW | RTLD_LOCAL);
    if (h && !handle_belongs_to_self(h)) return h;
    return nullptr;
}

void* resolve_real_gl_sym(const char* name) {
    if (!name) return nullptr;
    auto real_egpa = __atomic_load_n(&g_real_eglGetProcAddress, __ATOMIC_ACQUIRE);
    if (real_egpa) {
        void* p = reinterpret_cast<void*>(real_egpa(name));
        if (p) return p;
    }
    void* cur_egl = __atomic_load_n(&g_current_egl_handle, __ATOMIC_ACQUIRE);
    if (cur_egl && !handle_belongs_to_self(cur_egl)) {
        void* p = dlsym(cur_egl, name);
        if (p) return p;
    }
    void* handles[5] = {
        dlopen("libGL.so", RTLD_NOLOAD),
        dlopen("libGL.so.1", RTLD_NOLOAD),
        dlopen("libGLESv3.so", RTLD_NOLOAD),
        dlopen("libGLESv2.so", RTLD_NOLOAD),
        acquire_system_gles_handle()
    };
    for (void* h : handles) {
        if (!h || handle_belongs_to_self(h)) continue;
        void* p = dlsym(h, name);
        if (p) return p;
    }
    return nullptr;
}

void refresh_egl_handles() {
    if (is_vulkanmod_bypass_active()) return;

    void* handle = acquire_mojoexec_egl_handle();
    if (handle_belongs_to_self(handle)) {
        handle = nullptr;
    }
    if (!handle) handle = dlopen("libEGL_mesa.so", RTLD_NOLOAD);
    if (!handle) handle = dlopen("libmobileglues.so", RTLD_NOLOAD);
    if (!handle) handle = dlopen("libGL.so.1", RTLD_NOLOAD);
    if (handle_belongs_to_self(handle)) handle = nullptr;

    if (!handle) {
        const char* explicit_egl = getenv("LIBRE_REAL_EGL");
        if (explicit_egl && explicit_egl[0] != '\0') {
            handle = try_open_egl_in_search_dirs(explicit_egl);
        }
        if (!handle) handle = try_open_egl_in_search_dirs("libEGL_mesa.so");
        if (!handle) handle = try_open_egl_in_search_dirs("libmobileglues.so");
    }

    // System libEGL.so is strictly the last resort so Mesa/MobileGlues/LIBRE_REAL_EGL always win
    if (!handle) handle = dlopen("libEGL.so", RTLD_NOLOAD);
    if (!handle) handle = try_open_egl_in_search_dirs("libEGL.so");
    if (handle_belongs_to_self(handle)) handle = nullptr;

    if (!handle || handle == __atomic_load_n(&g_current_egl_handle, __ATOMIC_ACQUIRE)) {
        return;
    }

    bool switched = false;
    pthread_mutex_lock(&g_proc_mutex);
    if (handle != g_current_egl_handle) {
        __atomic_store_n(&g_current_egl_handle, handle, __ATOMIC_RELEASE);
        g_quirks_probed = false;
        g_allow_buffer_storage_ext = true;
        g_allow_mdi_ext = true;
        g_allow_fd_interop_exts = false;
        switched = true;
        __atomic_store_n(&g_real_glBufferStorage, nullptr, __ATOMIC_RELEASE);
        __atomic_store_n(&g_real_glBufferStorageEXT, nullptr, __ATOMIC_RELEASE);
        __atomic_store_n(&g_real_glNamedBufferStorage, nullptr, __ATOMIC_RELEASE);
        __atomic_store_n(&g_real_glBufferData, nullptr, __ATOMIC_RELEASE);
        __atomic_store_n(&g_real_glMapBufferRange, nullptr, __ATOMIC_RELEASE);
        __atomic_store_n(&g_real_glFlushMappedBufferRange, nullptr, __ATOMIC_RELEASE);
        __atomic_store_n(&g_real_glMultiDrawElementsIndirect, nullptr, __ATOMIC_RELEASE);
        __atomic_store_n(&g_real_glMultiDrawArraysIndirect, nullptr, __ATOMIC_RELEASE);
        __atomic_store_n(&g_real_glDrawElementsIndirect, nullptr, __ATOMIC_RELEASE);
        __atomic_store_n(&g_real_glDrawArraysIndirect, nullptr, __ATOMIC_RELEASE);
        __atomic_store_n(&g_real_glDrawElements, nullptr, __ATOMIC_RELEASE);
        __atomic_store_n(&g_real_glDrawArrays, nullptr, __ATOMIC_RELEASE);
        __atomic_store_n(&g_real_glDrawElementsBaseVertex, nullptr, __ATOMIC_RELEASE);
        __atomic_store_n(&g_real_glMultiDrawElements, nullptr, __ATOMIC_RELEASE);
        __atomic_store_n(&g_real_glMultiDrawArrays, nullptr, __ATOMIC_RELEASE);
        __atomic_store_n(&g_real_glMultiDrawElementsBaseVertex, nullptr, __ATOMIC_RELEASE);
        __atomic_store_n(&g_real_glFinish, nullptr, __ATOMIC_RELEASE);
        __atomic_store_n(&g_real_glReadPixels, nullptr, __ATOMIC_RELEASE);
        __atomic_store_n(&g_real_glPixelStorei, nullptr, __ATOMIC_RELEASE);
        __atomic_store_n(&g_real_glClear, nullptr, __ATOMIC_RELEASE);
        __atomic_store_n(&g_real_glClearColor, nullptr, __ATOMIC_RELEASE);
        __atomic_store_n(&g_real_glViewport, nullptr, __ATOMIC_RELEASE);
        __atomic_store_n(&g_real_glFlush, nullptr, __ATOMIC_RELEASE);
        __atomic_store_n(&g_real_glGetError, nullptr, __ATOMIC_RELEASE);
        __atomic_store_n(&g_real_glGetFloatv, nullptr, __ATOMIC_RELEASE);
        __atomic_store_n(&g_real_glDispatchCompute, nullptr, __ATOMIC_RELEASE);
        __atomic_store_n(&g_real_glMemoryBarrier, nullptr, __ATOMIC_RELEASE);
        __atomic_store_n(&g_real_glBlitFramebuffer, nullptr, __ATOMIC_RELEASE);
        __atomic_store_n(&g_real_glLineWidth, nullptr, __ATOMIC_RELEASE);
        __atomic_store_n(&g_real_glPolygonOffset, nullptr, __ATOMIC_RELEASE);
        __atomic_store_n(&g_real_glShaderSource, nullptr, __ATOMIC_RELEASE);
        __atomic_store_n(&g_real_glGetShaderiv, nullptr, __ATOMIC_RELEASE);
        __atomic_store_n(&g_real_glInvalidateFramebuffer, nullptr, __ATOMIC_RELEASE);
        __atomic_store_n(&g_real_glGetIntegerv, nullptr, __ATOMIC_RELEASE);
        __atomic_store_n(&g_real_glEnable, nullptr, __ATOMIC_RELEASE);
        __atomic_store_n(&g_real_glDisable, nullptr, __ATOMIC_RELEASE);
        __atomic_store_n(&g_real_glTexImage1D, nullptr, __ATOMIC_RELEASE);
        __atomic_store_n(&g_real_glTexImage2D, nullptr, __ATOMIC_RELEASE);
        __atomic_store_n(&g_real_glTexImage3D, nullptr, __ATOMIC_RELEASE);
        __atomic_store_n(&g_real_glGetTexLevelParameteriv, nullptr, __ATOMIC_RELEASE);
        __atomic_store_n(&g_real_glGetTexLevelParameterfv, nullptr, __ATOMIC_RELEASE);
        __atomic_store_n(&g_real_glBindFramebuffer, nullptr, __ATOMIC_RELEASE);
        __atomic_store_n(&g_real_glDeleteFramebuffers, nullptr, __ATOMIC_RELEASE);
        __atomic_store_n(&g_real_glPopAttrib, nullptr, __ATOMIC_RELEASE);
        __atomic_store_n(&g_backend_caps_probed, false, __ATOMIC_RELEASE);
        __atomic_store_n(&g_backend_is_desktop_gl, false, __ATOMIC_RELEASE);
        __atomic_add_fetch(&g_gl_state_epoch, 1u, __ATOMIC_RELEASE);

        __atomic_store_n(&g_real_eglGetProcAddress, nullptr, __ATOMIC_RELEASE);
        auto egpa = reinterpret_cast<PFNEGLGETPROCADDRESSPROC>(dlsym(handle, "eglGetProcAddress"));
        if (egpa && egpa != reinterpret_cast<PFNEGLGETPROCADDRESSPROC>(&eglGetProcAddress) &&
            egpa != reinterpret_cast<PFNEGLGETPROCADDRESSPROC>(&libre_eglGetProcAddress)) {
            __atomic_store_n(&g_real_eglGetProcAddress, egpa, __ATOMIC_RELEASE);
        }
        __atomic_store_n(&g_real_glGetString, nullptr, __ATOMIC_RELEASE);
        auto glgs = reinterpret_cast<PFNGLGETSTRINGPROC>(dlsym(handle, "glGetString"));
        if (glgs && glgs != reinterpret_cast<PFNGLGETSTRINGPROC>(&glGetString) &&
            glgs != reinterpret_cast<PFNGLGETSTRINGPROC>(&libre_glGetString)) {
            __atomic_store_n(&g_real_glGetString, glgs, __ATOMIC_RELEASE);
        }
        __atomic_store_n(&g_real_glGetStringi, nullptr, __ATOMIC_RELEASE);
        auto glgsi = reinterpret_cast<PFNGLGETSTRINGIPROC>(dlsym(handle, "glGetStringi"));
        if (glgsi && glgsi != reinterpret_cast<PFNGLGETSTRINGIPROC>(&glGetStringi) &&
            glgsi != reinterpret_cast<PFNGLGETSTRINGIPROC>(&libre_glGetStringi)) {
            __atomic_store_n(&g_real_glGetStringi, glgsi, __ATOMIC_RELEASE);
        }
        __atomic_store_n(&g_real_glGetIntegerv, nullptr, __ATOMIC_RELEASE);
        auto glgi = reinterpret_cast<PFNGLGETINTEGERVPROC>(dlsym(handle, "glGetIntegerv"));
        if (glgi && glgi != reinterpret_cast<PFNGLGETINTEGERVPROC>(&glGetIntegerv) &&
            glgi != reinterpret_cast<PFNGLGETINTEGERVPROC>(&libre_glGetIntegerv)) {
            __atomic_store_n(&g_real_glGetIntegerv, glgi, __ATOMIC_RELEASE);
        }
        __atomic_store_n(&g_real_eglSwapBuffers, nullptr, __ATOMIC_RELEASE);
        auto eglsb = reinterpret_cast<PFNEGLSWAPBUFFERSPROC>(dlsym(handle, "eglSwapBuffers"));
        if (eglsb && eglsb != reinterpret_cast<PFNEGLSWAPBUFFERSPROC>(&eglSwapBuffers)) {
            __atomic_store_n(&g_real_eglSwapBuffers, eglsb, __ATOMIC_RELEASE);
        }
        __atomic_store_n(&g_real_eglSwapInterval, nullptr, __ATOMIC_RELEASE);
        auto eglsi = reinterpret_cast<PFNEGLSWAPINTERVALPROC>(dlsym(handle, "eglSwapInterval"));
        if (eglsi && eglsi != reinterpret_cast<PFNEGLSWAPINTERVALPROC>(&eglSwapInterval)) {
            __atomic_store_n(&g_real_eglSwapInterval, eglsi, __ATOMIC_RELEASE);
        }
    }
    pthread_mutex_unlock(&g_proc_mutex);

    if (switched) {
        // Drop cached extension queries after releasing g_proc_mutex to avoid lock-order inversion.
        // Intentionally do not free the prior g_cached_ext_str in case a caller retains the pointer.
        pthread_mutex_lock(&g_ext_mutex);
        g_cached_real_ext_count = -1;
        g_masked_mdi_index = -1;
        g_missing_ext_count = 0;
        g_cached_ext_str = nullptr;
        pthread_mutex_unlock(&g_ext_mutex);
    }
}

void init_gl_pointers_internal() {
    ensure_perf_mods_scanned_before_init();

    const char* lm = getenv("LIBRE_MOBILE_ACTIVE");
    __atomic_store_n(&g_libre_mobile_active, !is_falsy_env(lm), __ATOMIC_RELEASE);

    if (is_vulkanmod_bypass_active() || check_and_log_mod_conflict()) {
        return;
    }

    log_user_settings_once(false);
    start_shader_cache_prewarm();
    refresh_egl_handles();

    if (!__atomic_load_n(&g_real_eglGetProcAddress, __ATOMIC_ACQUIRE)) {
        auto next_egpa = reinterpret_cast<PFNEGLGETPROCADDRESSPROC>(dlsym(RTLD_NEXT, "eglGetProcAddress"));
        if (next_egpa && next_egpa != reinterpret_cast<PFNEGLGETPROCADDRESSPROC>(&eglGetProcAddress) &&
            next_egpa != reinterpret_cast<PFNEGLGETPROCADDRESSPROC>(&libre_eglGetProcAddress)) {
            __atomic_store_n(&g_real_eglGetProcAddress, next_egpa, __ATOMIC_RELEASE);
        }
    }
    if (!__atomic_load_n(&g_real_eglGetProcAddress, __ATOMIC_ACQUIRE)) {
        void* libegl = dlopen("libEGL.so", RTLD_GLOBAL | RTLD_LAZY);
        if (libegl && !handle_belongs_to_self(libegl)) {
            auto libegl_egpa = reinterpret_cast<PFNEGLGETPROCADDRESSPROC>(dlsym(libegl, "eglGetProcAddress"));
            if (libegl_egpa && libegl_egpa != reinterpret_cast<PFNEGLGETPROCADDRESSPROC>(&eglGetProcAddress) &&
                libegl_egpa != reinterpret_cast<PFNEGLGETPROCADDRESSPROC>(&libre_eglGetProcAddress)) {
                __atomic_store_n(&g_real_eglGetProcAddress, libegl_egpa, __ATOMIC_RELEASE);
            }
            if (!__atomic_load_n(&g_real_glGetString, __ATOMIC_ACQUIRE)) {
                auto libegl_glgs = reinterpret_cast<PFNGLGETSTRINGPROC>(dlsym(libegl, "glGetString"));
                if (libegl_glgs && libegl_glgs != reinterpret_cast<PFNGLGETSTRINGPROC>(&glGetString) &&
                    libegl_glgs != reinterpret_cast<PFNGLGETSTRINGPROC>(&libre_glGetString)) {
                    __atomic_store_n(&g_real_glGetString, libegl_glgs, __ATOMIC_RELEASE);
                }
            }
            if (!__atomic_load_n(&g_real_eglSwapBuffers, __ATOMIC_ACQUIRE)) {
                auto fn = reinterpret_cast<PFNEGLSWAPBUFFERSPROC>(dlsym(libegl, "eglSwapBuffers"));
                if (fn && fn != reinterpret_cast<PFNEGLSWAPBUFFERSPROC>(&eglSwapBuffers)) {
                    __atomic_store_n(&g_real_eglSwapBuffers, fn, __ATOMIC_RELEASE);
                }
            }
            if (!__atomic_load_n(&g_real_eglSwapInterval, __ATOMIC_ACQUIRE)) {
                auto fn = reinterpret_cast<PFNEGLSWAPINTERVALPROC>(dlsym(libegl, "eglSwapInterval"));
                if (fn && fn != reinterpret_cast<PFNEGLSWAPINTERVALPROC>(&eglSwapInterval)) {
                    __atomic_store_n(&g_real_eglSwapInterval, fn, __ATOMIC_RELEASE);
                }
            }
        }
    }
    PFNEGLGETPROCADDRESSPROC init_egpa = __atomic_load_n(&g_real_eglGetProcAddress, __ATOMIC_ACQUIRE);
    if (!__atomic_load_n(&g_real_glGetString, __ATOMIC_ACQUIRE) && init_egpa) {
        auto fn = reinterpret_cast<PFNGLGETSTRINGPROC>(init_egpa("glGetString"));
        if (fn && fn != reinterpret_cast<PFNGLGETSTRINGPROC>(&glGetString) &&
            fn != reinterpret_cast<PFNGLGETSTRINGPROC>(&libre_glGetString)) {
            __atomic_store_n(&g_real_glGetString, fn, __ATOMIC_RELEASE);
        }
    }
    if (!__atomic_load_n(&g_real_glGetString, __ATOMIC_ACQUIRE)) {
        auto fn = reinterpret_cast<PFNGLGETSTRINGPROC>(dlsym(RTLD_NEXT, "glGetString"));
        if (fn && fn != reinterpret_cast<PFNGLGETSTRINGPROC>(&glGetString) &&
            fn != reinterpret_cast<PFNGLGETSTRINGPROC>(&libre_glGetString)) {
            __atomic_store_n(&g_real_glGetString, fn, __ATOMIC_RELEASE);
        }
    }
    if (!__atomic_load_n(&g_real_glGetStringi, __ATOMIC_ACQUIRE) && init_egpa) {
        auto fn = reinterpret_cast<PFNGLGETSTRINGIPROC>(init_egpa("glGetStringi"));
        if (fn && fn != reinterpret_cast<PFNGLGETSTRINGIPROC>(&glGetStringi) &&
            fn != reinterpret_cast<PFNGLGETSTRINGIPROC>(&libre_glGetStringi)) {
            __atomic_store_n(&g_real_glGetStringi, fn, __ATOMIC_RELEASE);
        }
    }
    if (!__atomic_load_n(&g_real_glGetStringi, __ATOMIC_ACQUIRE)) {
        auto fn = reinterpret_cast<PFNGLGETSTRINGIPROC>(dlsym(RTLD_NEXT, "glGetStringi"));
        if (fn && fn != reinterpret_cast<PFNGLGETSTRINGIPROC>(&glGetStringi) &&
            fn != reinterpret_cast<PFNGLGETSTRINGIPROC>(&libre_glGetStringi)) {
            __atomic_store_n(&g_real_glGetStringi, fn, __ATOMIC_RELEASE);
        }
    }
    if (!__atomic_load_n(&g_real_glGetIntegerv, __ATOMIC_ACQUIRE) && init_egpa) {
        auto fn = reinterpret_cast<PFNGLGETINTEGERVPROC>(init_egpa("glGetIntegerv"));
        if (fn && fn != reinterpret_cast<PFNGLGETINTEGERVPROC>(&glGetIntegerv) &&
            fn != reinterpret_cast<PFNGLGETINTEGERVPROC>(&libre_glGetIntegerv)) {
            __atomic_store_n(&g_real_glGetIntegerv, fn, __ATOMIC_RELEASE);
        }
    }
    if (!__atomic_load_n(&g_real_glGetIntegerv, __ATOMIC_ACQUIRE)) {
        auto fn = reinterpret_cast<PFNGLGETINTEGERVPROC>(dlsym(RTLD_NEXT, "glGetIntegerv"));
        if (fn && fn != reinterpret_cast<PFNGLGETINTEGERVPROC>(&glGetIntegerv) &&
            fn != reinterpret_cast<PFNGLGETINTEGERVPROC>(&libre_glGetIntegerv)) {
            __atomic_store_n(&g_real_glGetIntegerv, fn, __ATOMIC_RELEASE);
        }
    }
}

void ensure_real_gl_funcs() {
    if (is_vulkanmod_bypass_active()) return;
    if (__atomic_load_n(&g_real_glGetString, __ATOMIC_ACQUIRE) &&
        __atomic_load_n(&g_real_glGetStringi, __ATOMIC_ACQUIRE) &&
        __atomic_load_n(&g_real_glGetIntegerv, __ATOMIC_ACQUIRE)) {
        return;
    }

    void* handles[4] = {
        __atomic_load_n(&g_current_egl_handle, __ATOMIC_ACQUIRE),
        dlopen("libGL.so", RTLD_NOLOAD),
        dlopen("libGL.so.1", RTLD_NOLOAD),
        dlopen("libGLESv2.so", RTLD_NOLOAD)
    };
    for (void* h : handles) {
        if (!h || handle_belongs_to_self(h)) continue;
        if (!__atomic_load_n(&g_real_glGetString, __ATOMIC_ACQUIRE)) {
            auto fn = reinterpret_cast<PFNGLGETSTRINGPROC>(dlsym(h, "glGetString"));
            if (fn && fn != reinterpret_cast<PFNGLGETSTRINGPROC>(&glGetString) &&
                fn != reinterpret_cast<PFNGLGETSTRINGPROC>(&libre_glGetString)) {
                __atomic_store_n(&g_real_glGetString, fn, __ATOMIC_RELEASE);
            }
        }
        if (!__atomic_load_n(&g_real_glGetStringi, __ATOMIC_ACQUIRE)) {
            auto fn = reinterpret_cast<PFNGLGETSTRINGIPROC>(dlsym(h, "glGetStringi"));
            if (fn && fn != reinterpret_cast<PFNGLGETSTRINGIPROC>(&glGetStringi) &&
                fn != reinterpret_cast<PFNGLGETSTRINGIPROC>(&libre_glGetStringi)) {
                __atomic_store_n(&g_real_glGetStringi, fn, __ATOMIC_RELEASE);
            }
        }
        if (!__atomic_load_n(&g_real_glGetIntegerv, __ATOMIC_ACQUIRE)) {
            auto fn = reinterpret_cast<PFNGLGETINTEGERVPROC>(dlsym(h, "glGetIntegerv"));
            if (fn && fn != reinterpret_cast<PFNGLGETINTEGERVPROC>(&glGetIntegerv) &&
                fn != reinterpret_cast<PFNGLGETINTEGERVPROC>(&libre_glGetIntegerv)) {
                __atomic_store_n(&g_real_glGetIntegerv, fn, __ATOMIC_RELEASE);
            }
        }
    }
    PFNEGLGETPROCADDRESSPROC egpa = __atomic_load_n(&g_real_eglGetProcAddress, __ATOMIC_ACQUIRE);
    if (!__atomic_load_n(&g_real_glGetString, __ATOMIC_ACQUIRE) && egpa) {
        auto fn = reinterpret_cast<PFNGLGETSTRINGPROC>(egpa("glGetString"));
        if (fn && fn != reinterpret_cast<PFNGLGETSTRINGPROC>(&glGetString) &&
            fn != reinterpret_cast<PFNGLGETSTRINGPROC>(&libre_glGetString)) {
            __atomic_store_n(&g_real_glGetString, fn, __ATOMIC_RELEASE);
        }
    }
    if (!__atomic_load_n(&g_real_glGetStringi, __ATOMIC_ACQUIRE) && egpa) {
        auto fn = reinterpret_cast<PFNGLGETSTRINGIPROC>(egpa("glGetStringi"));
        if (fn && fn != reinterpret_cast<PFNGLGETSTRINGIPROC>(&glGetStringi) &&
            fn != reinterpret_cast<PFNGLGETSTRINGIPROC>(&libre_glGetStringi)) {
            __atomic_store_n(&g_real_glGetStringi, fn, __ATOMIC_RELEASE);
        }
    }
    if (!__atomic_load_n(&g_real_glGetIntegerv, __ATOMIC_ACQUIRE) && egpa) {
        auto fn = reinterpret_cast<PFNGLGETINTEGERVPROC>(egpa("glGetIntegerv"));
        if (fn && fn != reinterpret_cast<PFNGLGETINTEGERVPROC>(&glGetIntegerv) &&
            fn != reinterpret_cast<PFNGLGETINTEGERVPROC>(&libre_glGetIntegerv)) {
            __atomic_store_n(&g_real_glGetIntegerv, fn, __ATOMIC_RELEASE);
        }
    }
}

void resolve_sodium_gl_procs_locked() {
    if (!g_real_glBufferStorage) {
        g_real_glBufferStorage = reinterpret_cast<PFNGLBUFFERSTORAGEPROC>(resolve_real_gl_sym("glBufferStorage"));
    }
    if (!g_real_glBufferStorageEXT) {
        g_real_glBufferStorageEXT = reinterpret_cast<PFNGLBUFFERSTORAGEPROC>(resolve_real_gl_sym("glBufferStorageEXT"));
    }
    if (!g_real_glNamedBufferStorage) {
        g_real_glNamedBufferStorage = reinterpret_cast<PFNGLNAMEDBUFFERSTORAGEPROC>(resolve_real_gl_sym("glNamedBufferStorage"));
    }
    if (!g_real_glBufferData) {
        g_real_glBufferData = reinterpret_cast<PFNGLBUFFERDATAPROC>(resolve_real_gl_sym("glBufferData"));
    }
    if (!g_real_glMapBufferRange) {
        g_real_glMapBufferRange = reinterpret_cast<PFNGLMAPBUFFERRANGEPROC>(resolve_real_gl_sym("glMapBufferRange"));
    }
    if (!g_real_glFlushMappedBufferRange) {
        g_real_glFlushMappedBufferRange = reinterpret_cast<PFNGLFLUSHMAPPEDBUFFERRANGEPROC>(
            resolve_real_gl_sym("glFlushMappedBufferRange"));
    }
    if (!g_real_glMultiDrawElementsIndirect) {
        g_real_glMultiDrawElementsIndirect = reinterpret_cast<PFNGLMULTIDRAWELEMENTSINDIRECTPROC>(
            resolve_real_gl_sym("glMultiDrawElementsIndirect"));
    }
    if (!g_real_glMultiDrawArraysIndirect) {
        g_real_glMultiDrawArraysIndirect = reinterpret_cast<PFNGLMULTIDRAWARRAYSINDIRECTPROC>(
            resolve_real_gl_sym("glMultiDrawArraysIndirect"));
    }
    if (!g_real_glDrawElementsIndirect) {
        g_real_glDrawElementsIndirect = reinterpret_cast<PFNGLDRAWELEMENTSINDIRECTPROC>(
            resolve_real_gl_sym("glDrawElementsIndirect"));
    }
    if (!g_real_glDrawArraysIndirect) {
        g_real_glDrawArraysIndirect = reinterpret_cast<PFNGLDRAWARRAYSINDIRECTPROC>(
            resolve_real_gl_sym("glDrawArraysIndirect"));
    }
    if (!g_real_glFlush) {
        g_real_glFlush = reinterpret_cast<PFNGLFLUSHPROC>(resolve_real_gl_sym("glFlush"));
    }
    if (!g_real_glFinish) {
        g_real_glFinish = reinterpret_cast<PFNGLFINISHPROC>(resolve_real_gl_sym("glFinish"));
    }
    if (!g_real_glReadPixels) {
        g_real_glReadPixels = reinterpret_cast<PFNGLREADPIXELSPROC>(resolve_real_gl_sym("glReadPixels"));
    }
    if (!g_real_glPixelStorei) {
        g_real_glPixelStorei = reinterpret_cast<PFNGLPIXELSTOREIPROC>(resolve_real_gl_sym("glPixelStorei"));
    }
    if (!g_real_glGetError) {
        g_real_glGetError = reinterpret_cast<PFNGLGETERRORPROC>(resolve_real_gl_sym("glGetError"));
    }
    if (!g_real_glGetFloatv) {
        g_real_glGetFloatv = reinterpret_cast<PFNGLGETFLOATVPROC>(resolve_real_gl_sym("glGetFloatv"));
    }
    if (!g_real_glDispatchCompute) {
        g_real_glDispatchCompute = reinterpret_cast<PFNGLDISPATCHCOMPUTEPROC>(resolve_real_gl_sym("glDispatchCompute"));
    }
    if (!g_real_glMemoryBarrier) {
        g_real_glMemoryBarrier = reinterpret_cast<PFNGLMEMORYBARRIERPROC>(resolve_real_gl_sym("glMemoryBarrier"));
    }
    if (!g_real_glBlitFramebuffer) {
        g_real_glBlitFramebuffer = reinterpret_cast<PFNGLBLITFRAMEBUFFERPROC>(resolve_real_gl_sym("glBlitFramebuffer"));
    }
    if (!g_real_glLineWidth) {
        g_real_glLineWidth = reinterpret_cast<PFNGLLINEWIDTHPROC>(resolve_real_gl_sym("glLineWidth"));
    }
    if (!g_real_glPolygonOffset) {
        g_real_glPolygonOffset = reinterpret_cast<PFNGLPOLYGONOFFSETPROC>(resolve_real_gl_sym("glPolygonOffset"));
    }
    if (!__atomic_load_n(&g_real_glShaderSource, __ATOMIC_ACQUIRE)) {
        auto fn = reinterpret_cast<PFNGLSHADERSOURCEPROC>(resolve_real_gl_sym("glShaderSource"));
        if (fn && fn != reinterpret_cast<PFNGLSHADERSOURCEPROC>(&glShaderSource) &&
            fn != reinterpret_cast<PFNGLSHADERSOURCEPROC>(&libre_glShaderSource)) {
            __atomic_store_n(&g_real_glShaderSource, fn, __ATOMIC_RELEASE);
        }
    }
    if (!__atomic_load_n(&g_real_glGetShaderiv, __ATOMIC_ACQUIRE)) {
        __atomic_store_n(&g_real_glGetShaderiv,
                         reinterpret_cast<PFNGLGETSHADERIVPROC>(resolve_real_gl_sym("glGetShaderiv")),
                         __ATOMIC_RELEASE);
    }
    if (!g_real_glInvalidateFramebuffer) {
        __atomic_store_n(&g_real_glInvalidateFramebuffer,
                         reinterpret_cast<PFNGLINVALIDATEFRAMEBUFFERPROC>(resolve_real_gl_sym("glInvalidateFramebuffer")),
                         __ATOMIC_RELEASE);
    }
    if (!g_real_glBindFramebuffer) {
        auto fn = reinterpret_cast<PFNGLBINDFRAMEBUFFERPROC>(resolve_real_gl_sym("glBindFramebuffer"));
        if (fn && fn != reinterpret_cast<PFNGLBINDFRAMEBUFFERPROC>(&glBindFramebuffer) &&
            fn != reinterpret_cast<PFNGLBINDFRAMEBUFFERPROC>(&libre_glBindFramebuffer)) {
            __atomic_store_n(&g_real_glBindFramebuffer, fn, __ATOMIC_RELEASE);
        }
    }
    if (!g_real_glDeleteFramebuffers) {
        auto fn = reinterpret_cast<PFNGLDELETEFRAMEBUFFERSPROC>(resolve_real_gl_sym("glDeleteFramebuffers"));
        if (fn && fn != reinterpret_cast<PFNGLDELETEFRAMEBUFFERSPROC>(&glDeleteFramebuffers) &&
            fn != reinterpret_cast<PFNGLDELETEFRAMEBUFFERSPROC>(&libre_glDeleteFramebuffers)) {
            __atomic_store_n(&g_real_glDeleteFramebuffers, fn, __ATOMIC_RELEASE);
        }
    }

    if (!g_quirks_probed && (__atomic_load_n(&g_real_glGetString, __ATOMIC_ACQUIRE) ||
                             __atomic_load_n(&g_real_eglGetProcAddress, __ATOMIC_ACQUIRE))) {
        auto glgs = __atomic_load_n(&g_real_glGetString, __ATOMIC_ACQUIRE);
        const char* vendor = glgs ? reinterpret_cast<const char*>(glgs(kGlVendor)) : nullptr;
        const char* renderer = glgs ? reinterpret_cast<const char*>(glgs(kGlRenderer)) : nullptr;
        if ((vendor && vendor[0] != '\0') || (renderer && renderer[0] != '\0')) {
            g_quirks_probed = true;
        }
        __atomic_store_n(&g_allow_glfinish, is_truthy_env(getenv("LIBRE_ALLOW_GLFINISH")), __ATOMIC_RELEASE);
        uint32_t mods = __atomic_load_n(&active_perf_mods, __ATOMIC_ACQUIRE);

        bool has_storage_proc = (g_real_glBufferStorage != nullptr || g_real_glBufferStorageEXT != nullptr);
        bool has_mdi_proc = (g_real_glMultiDrawElementsIndirect != nullptr || g_real_glDrawElementsIndirect != nullptr);
        bool has_mem_fd_proc = (resolve_real_gl_sym("glImportMemoryFdEXT") != nullptr ||
                                resolve_real_gl_sym("glImportSemaphoreFdEXT") != nullptr);

        if (g_quirks_probed && !has_storage_proc) {
            g_allow_buffer_storage_ext = false;
            LOGW("Driver lacks glBufferStorage/glBufferStorageEXT; masking GL_ARB_buffer_storage");
        }
        bool disable_multidraw = is_multidraw_disabled_env();
        if (disable_multidraw) {
            g_allow_mdi_ext = false;
            LOGI("LIBREMOBILE_DISABLE_MULTIDRAW=1; masking GL_ARB_multi_draw_indirect and forcing single-draw fallbacks");
        } else if (g_quirks_probed && !has_mdi_proc) {
            g_allow_mdi_ext = false;
            LOGW("Driver lacks MDI procs; masking GL_ARB_multi_draw_indirect");
        }
        g_allow_fd_interop_exts = has_mem_fd_proc || ((mods & MOD_VOXY) && !is_mobileglues_active());

        bool emulate_mdi = disable_multidraw ||
                           is_truthy_env(getenv("LIBRE_SODIUM_EMULATE_MDI")) ||
                           (!g_real_glMultiDrawElementsIndirect && g_real_glDrawElementsIndirect);
        __atomic_store_n(&g_quirk_emulate_mdi, emulate_mdi, __ATOMIC_RELEASE);

        bool strip_coherent = is_truthy_env(getenv("LIBRE_SODIUM_NO_COHERENT_MAP")) ||
                              (vendor && strcasestr(vendor, "ARM") != nullptr && renderer && strcasestr(renderer, "Zink") == nullptr);
        __atomic_store_n(&g_quirk_strip_coherent_fallback, strip_coherent, __ATOMIC_RELEASE);

        if ((vendor && strcasestr(vendor, "ARM") != nullptr) ||
            (renderer && (strcasestr(renderer, "Mali") != nullptr || strcasestr(renderer, "Immortalis") != nullptr))) {
            __atomic_store_n(&g_is_mali_gpu, true, __ATOMIC_RELEASE);
        }
        if ((vendor && strcasestr(vendor, "Qualcomm") != nullptr) ||
            (renderer && (strcasestr(renderer, "Adreno") != nullptr ||
                          strcasestr(renderer, "Turnip") != nullptr ||
                          strcasestr(renderer, "Freedreno") != nullptr))) {
            __atomic_store_n(&g_is_adreno_gpu, true, __ATOMIC_RELEASE);
        }
        if ((vendor && strcasestr(vendor, "AMD") != nullptr) ||
            (renderer && (strcasestr(renderer, "Xclipse") != nullptr || strcasestr(renderer, "Samsung") != nullptr))) {
            __atomic_store_n(&g_is_xclipse_gpu, true, __ATOMIC_RELEASE);
        }
    }
}

template <typename FnPtr>
FnPtr load_or_resolve_sodium_proc(FnPtr* slot) {
    FnPtr fn = __atomic_load_n(slot, __ATOMIC_ACQUIRE);
    if (__builtin_expect(fn != nullptr, 1)) {
        return fn;
    }
    pthread_mutex_lock(&g_proc_mutex);
    resolve_sodium_gl_procs_locked();
    fn = __atomic_load_n(slot, __ATOMIC_ACQUIRE);
    pthread_mutex_unlock(&g_proc_mutex);
    return fn;
}

ptrdiff_t align_allocation_to_page(ptrdiff_t size) {
    if (size <= 0) return size;
    size_t page = get_system_page_size();
    size_t raw = static_cast<size_t>(size);
    size_t rem = raw % page;
    if (rem == 0) return size;
    size_t pad = page - rem;
    if (raw > static_cast<size_t>(PTRDIFF_MAX) - pad) {
        return size;
    }
    return static_cast<ptrdiff_t>(raw + pad);
}

GLbitfield sanitize_buffer_storage_flags(GLbitfield flags) {
    if ((flags & kGlMapPersistentBit) != 0 &&
        (flags & (kGlMapReadBit | kGlMapWriteBit)) == 0) {
        flags |= kGlMapWriteBit;
    }
    if ((flags & kGlMapCoherentBit) != 0 && (flags & kGlMapPersistentBit) == 0) {
        flags &= ~kGlMapCoherentBit;
    }
    if (__atomic_load_n(&g_quirk_strip_coherent_fallback, __ATOMIC_ACQUIRE) &&
        (flags & kGlMapCoherentBit) != 0) {
        flags &= ~kGlMapCoherentBit;
    }
    return flags;
}

void guarded_glBufferStorage(GLenum target, ptrdiff_t size, const void* data, GLbitfield flags) {
    if (size <= 0) {
        LOGW("Guarded glBufferStorage with non-positive size (%td)", size);
        return;
    }

    PFNGLBUFFERSTORAGEPROC fn = load_or_resolve_sodium_proc(&g_real_glBufferStorage);
    if (!fn) fn = load_or_resolve_sodium_proc(&g_real_glBufferStorageEXT);
    if (!fn) return;

    GLbitfield safe_flags = sanitize_buffer_storage_flags(flags);
    // Page-align only when data == nullptr so we never read past caller-provided source memory.
    ptrdiff_t effective_size = (data == nullptr) ? align_allocation_to_page(size) : size;
    fn(target, effective_size, data, safe_flags);
}

void guarded_glNamedBufferStorage(GLuint buffer, ptrdiff_t size, const void* data, GLbitfield flags) {
    if (size <= 0) {
        LOGW("Guarded glNamedBufferStorage with non-positive size (%td)", size);
        return;
    }

    PFNGLNAMEDBUFFERSTORAGEPROC fn = load_or_resolve_sodium_proc(&g_real_glNamedBufferStorage);
    if (!fn) return;

    GLbitfield safe_flags = sanitize_buffer_storage_flags(flags);
    ptrdiff_t effective_size = (data == nullptr) ? align_allocation_to_page(size) : size;
    fn(buffer, effective_size, data, safe_flags);
}

void guarded_glBufferData(GLenum target, ptrdiff_t size, const void* data, GLenum usage) {
    if (size < 0) return;

    PFNGLBUFFERDATAPROC fn = load_or_resolve_sodium_proc(&g_real_glBufferData);
    if (!fn) return;

    uint32_t mods = __atomic_load_n(&active_perf_mods, __ATOMIC_ACQUIRE);
    ptrdiff_t effective_size =
        (data == nullptr && size > 0 && (mods & (MOD_SODIUM | MOD_FERRITECORE | MOD_IMMEDIATELYFAST | MOD_SKINLAYERS3D)))
            ? align_allocation_to_page(size)
            : size;
    fn(target, effective_size, data, usage);
}

void* guarded_glMapBufferRange(GLenum target, ptrdiff_t offset, ptrdiff_t length, GLbitfield access) {
    if (offset < 0 || length <= 0) return nullptr;

    PFNGLMAPBUFFERRANGEPROC fn = load_or_resolve_sodium_proc(&g_real_glMapBufferRange);
    if (!fn) return nullptr;

    GLbitfield safe_access = access;
    if ((safe_access & kGlMapCoherentBit) != 0 && (safe_access & kGlMapPersistentBit) == 0) {
        safe_access &= ~kGlMapCoherentBit;
    }
    if (__atomic_load_n(&g_quirk_strip_coherent_fallback, __ATOMIC_ACQUIRE) &&
        (safe_access & kGlMapCoherentBit) != 0) {
        safe_access &= ~kGlMapCoherentBit;
    }

    void* mapped = fn(target, offset, length, safe_access);
    if (!mapped && (safe_access & kGlMapCoherentBit) != 0) {
        GLbitfield fallback_access = safe_access & ~kGlMapCoherentBit;
        LOGW("glMapBufferRange returned NULL for coherent flags=0x%x; retrying without coherent bit", safe_access);
        mapped = fn(target, offset, length, fallback_access);
    }
    return mapped;
}

void guarded_glFlushMappedBufferRange(GLenum target, ptrdiff_t offset, ptrdiff_t length) {
    if (offset < 0 || length <= 0) return;

    PFNGLFLUSHMAPPEDBUFFERRANGEPROC fn = load_or_resolve_sodium_proc(&g_real_glFlushMappedBufferRange);
    if (fn) {
        fn(target, offset, length);
    }
}

void guarded_glFinish(void) {
    PFNGLFINISHPROC finish_fn = load_or_resolve_sodium_proc(&g_real_glFinish);
    PFNGLFLUSHPROC flush_fn = __atomic_load_n(&g_real_glFlush, __ATOMIC_ACQUIRE);

    uint32_t mods = __atomic_load_n(&active_perf_mods, __ATOMIC_ACQUIRE);
    if (((mods & (MOD_IMMEDIATELYFAST | MOD_SKINLAYERS3D)) != 0 ||
         __atomic_load_n(&g_is_mali_gpu, __ATOMIC_ACQUIRE)) &&
        (mods & MOD_FLASHBACK) == 0 &&
        !__atomic_load_n(&g_allow_glfinish, __ATOMIC_ACQUIRE)) {
        if (!flush_fn) flush_fn = load_or_resolve_sodium_proc(&g_real_glFlush);
        if (flush_fn) flush_fn();
        return;
    }
    if (finish_fn) finish_fn();
}

void tbdr_invalidate_default_depth_stencil() {
    if (is_vulkanmod_bypass_active()) return;
    bool is_tbdr = (__atomic_load_n(&g_is_mali_gpu, __ATOMIC_ACQUIRE) ||
                    __atomic_load_n(&g_is_adreno_gpu, __ATOMIC_ACQUIRE)) &&
                   !__atomic_load_n(&g_is_xclipse_gpu, __ATOMIC_ACQUIRE);
    if (!is_tbdr) return;

    PFNGLINVALIDATEFRAMEBUFFERPROC inv_fn = load_or_resolve_sodium_proc(&g_real_glInvalidateFramebuffer);
    if (!inv_fn) return;

    GLint draw_fbo = -1;
    if (t_draw_fbo_tracked) {
        draw_fbo = static_cast<GLint>(t_bound_draw_fbo);
    } else {
        PFNGLGETINTEGERVPROC gi_fn = load_or_resolve_sodium_proc(&g_real_glGetIntegerv);
        if (gi_fn) {
            gi_fn(kGlDrawFramebufferBinding, &draw_fbo);
        }
    }
    if (draw_fbo == 0) {
        static const GLenum kDiscardAttachments[2] = { kGlDepth, kGlStencil };
        inv_fn(kGlFramebuffer, 2, kDiscardAttachments);
    }
}

void guarded_glReadPixels(GLint x, GLint y, GLsizei width, GLsizei height,
                          GLenum format, GLenum type, void* pixels) {
    PFNGLREADPIXELSPROC read_fn = load_or_resolve_sodium_proc(&g_real_glReadPixels);
    if (!read_fn) return;

    uint32_t mods = __atomic_load_n(&active_perf_mods, __ATOMIC_ACQUIRE);
    if (mods & MOD_FLASHBACK) {
        PFNGLPIXELSTOREIPROC store_fn = load_or_resolve_sodium_proc(&g_real_glPixelStorei);
        if (store_fn) store_fn(kGlPackAlignment, 1);
    }
    read_fn(x, y, width, height, format, type, pixels);
}

void guarded_glDispatchCompute(GLuint num_groups_x, GLuint num_groups_y, GLuint num_groups_z) {
    PFNGLDISPATCHCOMPUTEPROC compute_fn = load_or_resolve_sodium_proc(&g_real_glDispatchCompute);
    if (!compute_fn) return;
    compute_fn(num_groups_x, num_groups_y, num_groups_z);
    if (LibreMobile_GetActiveCapabilities() & CAP_EXT_COMPUTE_EMULATION) {
        PFNGLMEMORYBARRIERPROC barrier_fn = load_or_resolve_sodium_proc(&g_real_glMemoryBarrier);
        if (barrier_fn) {
            barrier_fn(kGlShaderImageAccessBarrierBit |
                       kGlTextureFetchBarrierBit |
                       kGlBufferUpdateBarrierBit |
                       kGlShaderStorageBarrierBit);
        }
    }
}

void guarded_glBlitFramebuffer(GLint srcX0, GLint srcY0, GLint srcX1, GLint srcY1,
                               GLint dstX0, GLint dstY0, GLint dstX1, GLint dstY1,
                               GLbitfield mask, GLenum filter) {
    PFNGLBLITFRAMEBUFFERPROC blit_fn = load_or_resolve_sodium_proc(&g_real_glBlitFramebuffer);
    if (!blit_fn) return;
    if ((LibreMobile_GetActiveCapabilities() & CAP_FBO_BLIT_MULTISAMPLE_FALLBACK) == 0) {
        blit_fn(srcX0, srcY0, srcX1, srcY1, dstX0, dstY0, dstX1, dstY1, mask, filter);
        return;
    }

    PFNGLGETERRORPROC err_fn = load_or_resolve_sodium_proc(&g_real_glGetError);
    if (err_fn) {
        for (int tries = 0; tries < 16 && err_fn() != kGlNoError; ++tries) {}
    }

    GLbitfield color_bit = mask & kGlColorBufferBit;
    GLbitfield ds_bits = mask & (kGlDepthBufferBit | kGlStencilBufferBit);
    if (color_bit && ds_bits) {
        blit_fn(srcX0, srcY0, srcX1, srcY1, dstX0, dstY0, dstX1, dstY1, color_bit, filter);
        if (err_fn && err_fn() == kGlInvalidOperation) {
            blit_fn(srcX0, srcY0, srcX1, srcY1, dstX0, dstY0, dstX1, dstY1, color_bit, kGlNearest);
        }
        blit_fn(srcX0, srcY0, srcX1, srcY1, dstX0, dstY0, dstX1, dstY1, ds_bits, kGlNearest);
    } else {
        GLenum safe_filter = ds_bits ? kGlNearest : filter;
        blit_fn(srcX0, srcY0, srcX1, srcY1, dstX0, dstY0, dstX1, dstY1, mask, safe_filter);
        if (err_fn && err_fn() == kGlInvalidOperation && safe_filter != kGlNearest) {
            blit_fn(srcX0, srcY0, srcX1, srcY1, dstX0, dstY0, dstX1, dstY1, mask, kGlNearest);
        }
    }
    if (err_fn) {
        for (int tries = 0; tries < 16 && err_fn() != kGlNoError; ++tries) {}
    }
}

void guarded_glLineWidth(GLfloat width) {
    PFNGLLINEWIDTHPROC line_fn = load_or_resolve_sodium_proc(&g_real_glLineWidth);
    if (!line_fn) return;
    if (LibreMobile_GetActiveCapabilities() & CAP_IMMEDIATE_MODE_LINE_SMOOTH) {
        PFNGLGETFLOATVPROC getf_fn = load_or_resolve_sodium_proc(&g_real_glGetFloatv);
        GLfloat clamped = (width > 0.0f) ? width : 1.0f;
        GLfloat range[2] = {1.0f, 1.0f};
        if (getf_fn) {
            getf_fn(kGlAliasedLineWidthRange, range);
            if (!(range[0] > 0.0f)) range[0] = 1.0f;
            if (!(range[1] >= range[0])) range[1] = range[0];
        }
        if (clamped < range[0]) clamped = range[0];
        if (clamped > range[1]) clamped = range[1];
        line_fn(clamped);
        return;
    }
    line_fn(width);
}

void guarded_glPolygonOffset(GLfloat factor, GLfloat units) {
    PFNGLPOLYGONOFFSETPROC poly_fn = load_or_resolve_sodium_proc(&g_real_glPolygonOffset);
    if (!poly_fn) return;
    if (LibreMobile_GetActiveCapabilities() & CAP_POLYGON_OFFSET_FIX) {
        if (units != 0.0f && fabsf(units) < 2.0f) {
            units = (units < 0.0f) ? -2.0f : 2.0f;
        }
    }
    poly_fn(factor, units);
}

void guarded_glMultiDrawElementsIndirect(GLenum mode, GLenum type, const void* indirect,
                                         GLsizei drawcount, GLsizei stride) {
    if (drawcount <= 0 || stride < 0) return;

    PFNGLMULTIDRAWELEMENTSINDIRECTPROC mdi_fn = load_or_resolve_sodium_proc(&g_real_glMultiDrawElementsIndirect);
    bool emulate = __atomic_load_n(&g_quirk_emulate_mdi, __ATOMIC_ACQUIRE);

    GLsizei eff_stride = (stride == 0) ? static_cast<GLsizei>(kDrawElementsIndirectCmdSize) : stride;
    if (mdi_fn && !emulate) {
        mdi_fn(mode, type, indirect, drawcount, eff_stride);
        return;
    }
    PFNGLDRAWELEMENTSINDIRECTPROC single_fn = load_or_resolve_sodium_proc(&g_real_glDrawElementsIndirect);
    if (single_fn) {
        uintptr_t base = reinterpret_cast<uintptr_t>(indirect);
        for (GLsizei i = 0; i < drawcount; ++i) {
            single_fn(mode, type, reinterpret_cast<const void*>(base + static_cast<size_t>(i) * static_cast<size_t>(eff_stride)));
        }
    }
}

void guarded_glMultiDrawArraysIndirect(GLenum mode, const void* indirect,
                                       GLsizei drawcount, GLsizei stride) {
    if (drawcount <= 0 || stride < 0) return;

    PFNGLMULTIDRAWARRAYSINDIRECTPROC mdi_fn = load_or_resolve_sodium_proc(&g_real_glMultiDrawArraysIndirect);
    bool emulate = __atomic_load_n(&g_quirk_emulate_mdi, __ATOMIC_ACQUIRE);

    GLsizei eff_stride = (stride == 0) ? static_cast<GLsizei>(kDrawArraysIndirectCmdSize) : stride;
    if (mdi_fn && !emulate) {
        mdi_fn(mode, indirect, drawcount, eff_stride);
        return;
    }
    PFNGLDRAWARRAYSINDIRECTPROC single_fn = load_or_resolve_sodium_proc(&g_real_glDrawArraysIndirect);
    if (single_fn) {
        uintptr_t base = reinterpret_cast<uintptr_t>(indirect);
        for (GLsizei i = 0; i < drawcount; ++i) {
            single_fn(mode, reinterpret_cast<const void*>(base + static_cast<size_t>(i) * static_cast<size_t>(eff_stride)));
        }
    }
}

void guarded_glMultiDrawElements(GLenum mode, const GLsizei* count, GLenum type,
                                 const void* const* indices, GLsizei drawcount) {
    if (!count || !indices || drawcount <= 0) return;
    if (!is_multidraw_disabled_env()) {
        auto md_fn = __atomic_load_n(&g_real_glMultiDrawElements, __ATOMIC_ACQUIRE);
        if (!md_fn) {
            auto r = reinterpret_cast<PFNGLMULTIDRAWELEMENTSPROC>(resolve_real_gl_sym("glMultiDrawElements"));
            if (r && r != &guarded_glMultiDrawElements) {
                __atomic_store_n(&g_real_glMultiDrawElements, r, __ATOMIC_RELEASE);
                md_fn = r;
            }
        }
        if (md_fn) {
            md_fn(mode, count, type, indices, drawcount);
            return;
        }
    }
    auto fn = __atomic_load_n(&g_real_glDrawElements, __ATOMIC_ACQUIRE);
    if (!fn) {
        auto r = reinterpret_cast<PFNGLDRAWELEMENTSPROC>(resolve_real_gl_sym("glDrawElements"));
        if (r) {
            __atomic_store_n(&g_real_glDrawElements, r, __ATOMIC_RELEASE);
            fn = r;
        }
    }
    if (!fn) return;
    for (GLsizei i = 0; i < drawcount; ++i) {
        if (count[i] > 0) fn(mode, count[i], type, indices[i]);
    }
}

void guarded_glMultiDrawArrays(GLenum mode, const GLint* first, const GLsizei* count, GLsizei drawcount) {
    if (!first || !count || drawcount <= 0) return;
    if (!is_multidraw_disabled_env()) {
        auto md_fn = __atomic_load_n(&g_real_glMultiDrawArrays, __ATOMIC_ACQUIRE);
        if (!md_fn) {
            auto r = reinterpret_cast<PFNGLMULTIDRAWARRAYSPROC>(resolve_real_gl_sym("glMultiDrawArrays"));
            if (r && r != &guarded_glMultiDrawArrays) {
                __atomic_store_n(&g_real_glMultiDrawArrays, r, __ATOMIC_RELEASE);
                md_fn = r;
            }
        }
        if (md_fn) {
            md_fn(mode, first, count, drawcount);
            return;
        }
    }
    auto fn = __atomic_load_n(&g_real_glDrawArrays, __ATOMIC_ACQUIRE);
    if (!fn) {
        auto r = reinterpret_cast<PFNGLDRAWARRAYSPROC>(resolve_real_gl_sym("glDrawArrays"));
        if (r) {
            __atomic_store_n(&g_real_glDrawArrays, r, __ATOMIC_RELEASE);
            fn = r;
        }
    }
    if (!fn) return;
    for (GLsizei i = 0; i < drawcount; ++i) {
        if (count[i] > 0) fn(mode, first[i], count[i]);
    }
}

void guarded_glMultiDrawElementsBaseVertex(GLenum mode, const GLsizei* count, GLenum type,
                                           const void* const* indices, GLsizei drawcount,
                                           const GLint* basevertex) {
    if (!count || !indices || drawcount <= 0) return;
    if (!is_multidraw_disabled_env()) {
        auto md_fn = __atomic_load_n(&g_real_glMultiDrawElementsBaseVertex, __ATOMIC_ACQUIRE);
        if (!md_fn) {
            auto r = reinterpret_cast<PFNGLMULTIDRAWELEMENTSBASEVERTEXPROC>(resolve_real_gl_sym("glMultiDrawElementsBaseVertex"));
            if (r && r != &guarded_glMultiDrawElementsBaseVertex) {
                __atomic_store_n(&g_real_glMultiDrawElementsBaseVertex, r, __ATOMIC_RELEASE);
                md_fn = r;
            }
        }
        if (md_fn) {
            md_fn(mode, count, type, indices, drawcount, basevertex);
            return;
        }
    }
    if (basevertex) {
        auto bv_fn = __atomic_load_n(&g_real_glDrawElementsBaseVertex, __ATOMIC_ACQUIRE);
        if (!bv_fn) {
            auto r = reinterpret_cast<PFNGLDRAWELEMENTSBASEVERTEXPROC>(resolve_real_gl_sym("glDrawElementsBaseVertex"));
            if (r) {
                __atomic_store_n(&g_real_glDrawElementsBaseVertex, r, __ATOMIC_RELEASE);
                bv_fn = r;
            }
        }
        if (bv_fn) {
            for (GLsizei i = 0; i < drawcount; ++i) {
                if (count[i] > 0) bv_fn(mode, count[i], type, indices[i], basevertex[i]);
            }
            return;
        }
    }
    auto fn = __atomic_load_n(&g_real_glDrawElements, __ATOMIC_ACQUIRE);
    if (!fn) {
        auto r = reinterpret_cast<PFNGLDRAWELEMENTSPROC>(resolve_real_gl_sym("glDrawElements"));
        if (r) {
            __atomic_store_n(&g_real_glDrawElements, r, __ATOMIC_RELEASE);
            fn = r;
        }
    }
    if (!fn) return;
    for (GLsizei i = 0; i < drawcount; ++i) {
        if (count[i] > 0) fn(mode, count[i], type, indices[i]);
    }
}

void* fsr1_resolve_gl_sym(const char* name) {
    return resolve_real_gl_sym(name);
}

bool is_extension_permitted(const char* ext) {
    if (!ext) return false;
    if (strcmp(ext, "GL_ARB_buffer_storage") == 0) return g_allow_buffer_storage_ext;
    if (strcmp(ext, "GL_ARB_multi_draw_indirect") == 0) return g_allow_mdi_ext && !is_multidraw_disabled_env();
    if (strncmp(ext, "GL_EXT_memory_object", 20) == 0 ||
        strncmp(ext, "GL_EXT_semaphore", 16) == 0) {
        return g_allow_fd_interop_exts;
    }
    return true;
}

bool has_extension_token(const char* ext_list, const char* ext) {
    if (!ext_list || !ext || !ext[0]) return false;
    size_t ext_len = strlen(ext);
    const char* p = ext_list;
    while ((p = strstr(p, ext)) != nullptr) {
        bool left_ok = (p == ext_list || p[-1] == ' ' || p[-1] == '\t');
        char right = p[ext_len];
        bool right_ok = (right == '\0' || right == ' ' || right == '\t');
        if (left_ok && right_ok) return true;
        p += ext_len;
    }
    return false;
}

void parse_gl_version(const char* ver, int* out_major, int* out_minor) {
    *out_major = 0;
    *out_minor = 0;
    if (!ver) return;
    const char* p = ver;
    while (*p != '\0' && (*p < '0' || *p > '9')) ++p;
    if (*p == '\0') return;
    int major = 0;
    int minor = 0;
    if (sscanf(p, "%d.%d", &major, &minor) >= 1) {
        *out_major = major;
        *out_minor = minor;
    }
}

void query_real_ext_flags(bool is_gles,
                          bool* has_khr_debug,
                          bool* has_srgb_write_ctrl,
                          bool* has_depth_clamp,
                          bool* has_clip_cull_dist,
                          bool* has_sample_shading) {
    *has_khr_debug = false;
    *has_srgb_write_ctrl = false;
    *has_depth_clamp = false;
    *has_clip_cull_dist = false;
    *has_sample_shading = false;

    auto check_ext = [&](const char* ext) {
        if (!ext) return;
        if (strcmp(ext, "GL_KHR_debug") == 0) *has_khr_debug = true;
        else if (strcmp(ext, "GL_EXT_sRGB_write_control") == 0 ||
                 strcmp(ext, "GL_ARB_framebuffer_sRGB") == 0 ||
                 strcmp(ext, "GL_EXT_framebuffer_sRGB") == 0) *has_srgb_write_ctrl = true;
        else if (strcmp(ext, "GL_EXT_depth_clamp") == 0 ||
                 strcmp(ext, "GL_ARB_depth_clamp") == 0) *has_depth_clamp = true;
        else if (strcmp(ext, "GL_EXT_clip_cull_distance") == 0 ||
                 strcmp(ext, "GL_ANGLE_clip_cull_distance") == 0) *has_clip_cull_dist = true;
        else if (strcmp(ext, "GL_OES_sample_shading") == 0 ||
                 strcmp(ext, "GL_ARB_sample_shading") == 0) *has_sample_shading = true;
    };

    GLint num_exts = 0;
    auto glgi = __atomic_load_n(&g_real_glGetIntegerv, __ATOMIC_ACQUIRE);
    auto glgsi = __atomic_load_n(&g_real_glGetStringi, __ATOMIC_ACQUIRE);
    auto glgs = __atomic_load_n(&g_real_glGetString, __ATOMIC_ACQUIRE);
    if (glgi && glgsi) {
        glgi(kGlNumExtensions, &num_exts);
        if (num_exts > 0) {
            for (GLint i = 0; i < num_exts; ++i) {
                const char* ext = reinterpret_cast<const char*>(glgsi(kGlExtensions, i));
                check_ext(ext);
            }
            return;
        }
    }

    if (is_gles && num_exts <= 0 && glgs) {
        const char* ext_str = reinterpret_cast<const char*>(glgs(kGlExtensions));
        if (ext_str && ext_str[0] != '\0') {
            if (has_extension_token(ext_str, "GL_KHR_debug")) *has_khr_debug = true;
            if (has_extension_token(ext_str, "GL_EXT_sRGB_write_control") ||
                has_extension_token(ext_str, "GL_ARB_framebuffer_sRGB") ||
                has_extension_token(ext_str, "GL_EXT_framebuffer_sRGB")) *has_srgb_write_ctrl = true;
            if (has_extension_token(ext_str, "GL_EXT_depth_clamp") ||
                has_extension_token(ext_str, "GL_ARB_depth_clamp")) *has_depth_clamp = true;
            if (has_extension_token(ext_str, "GL_EXT_clip_cull_distance") ||
                has_extension_token(ext_str, "GL_ANGLE_clip_cull_distance")) *has_clip_cull_dist = true;
            if (has_extension_token(ext_str, "GL_OES_sample_shading") ||
                has_extension_token(ext_str, "GL_ARB_sample_shading")) *has_sample_shading = true;
        }
    }
}

GlBackendCaps get_backend_caps() {
    if (__atomic_load_n(&g_backend_caps_probed, __ATOMIC_ACQUIRE)) {
        return g_backend_caps;
    }

    init_gl_subsystem_if_needed();
    refresh_egl_handles();
    ensure_real_gl_funcs();

    pthread_mutex_lock(&g_gl_state_mutex);
    if (__atomic_load_n(&g_backend_caps_probed, __ATOMIC_RELAXED)) {
        GlBackendCaps cached = g_backend_caps;
        pthread_mutex_unlock(&g_gl_state_mutex);
        return cached;
    }

    GlBackendCaps caps = {
        true, false, 3, 0, false, false, false, false, false,
        16384, 2048, 16384, 256
    };

    auto glgs = __atomic_load_n(&g_real_glGetString, __ATOMIC_ACQUIRE);
    auto glgi = __atomic_load_n(&g_real_glGetIntegerv, __ATOMIC_ACQUIRE);
    const char* ver = glgs ? reinterpret_cast<const char*>(glgs(kGlVersion)) : nullptr;
    if (!ver || ver[0] == '\0') {
        pthread_mutex_unlock(&g_gl_state_mutex);
        return caps;
    }

    const char* renderer = glgs ? reinterpret_cast<const char*>(glgs(kGlRenderer)) : nullptr;

    bool is_mg = is_mobileglues_active() ||
                 (ver && strcasestr(ver, "MobileGlues") != nullptr) ||
                 (renderer && strcasestr(renderer, "MobileGlues") != nullptr);
    bool is_gles = is_mg ||
                   (ver && strcasestr(ver, "OpenGL ES") != nullptr) ||
                   (renderer && strcasestr(renderer, "ANGLE") != nullptr);
    bool is_desktop_gl = !is_gles && (ver && ver[0] != '\0');

    int major = 0;
    int minor = 0;
    parse_gl_version(ver, &major, &minor);

    bool ext_khr_debug = false;
    bool ext_srgb_write_ctrl = false;
    bool ext_depth_clamp = false;
    bool ext_clip_cull_dist = false;
    bool ext_sample_shading = false;
    query_real_ext_flags(is_gles, &ext_khr_debug, &ext_srgb_write_ctrl,
                         &ext_depth_clamp, &ext_clip_cull_dist, &ext_sample_shading);

    caps.is_gles = is_gles;
    caps.is_desktop_gl = is_desktop_gl;
    caps.major_version = major;
    caps.minor_version = minor;
    caps.has_khr_debug = (is_desktop_gl && (major > 4 || (major == 4 && minor >= 3))) ||
                         (is_gles && !is_mg && (major > 3 || (major == 3 && minor >= 2))) ||
                         (!is_mg && ext_khr_debug);
    caps.has_sample_shading = (is_desktop_gl && major >= 4) ||
                              (is_gles && !is_mg && (major > 3 || (major == 3 && minor >= 2))) ||
                              (!is_mg && ext_sample_shading);
    caps.has_srgb_write_ctrl = is_desktop_gl || (!is_mg && ext_srgb_write_ctrl);
    caps.has_depth_clamp = is_desktop_gl || (!is_mg && ext_depth_clamp);
    caps.has_clip_cull_dist = is_desktop_gl || (!is_mg && ext_clip_cull_dist);

    if (glgi) {
        GLint val = 0;
        glgi(kGlMaxTextureSize, &val);
        caps.max_texture_size = (val > 0) ? val : 16384;

        val = 0;
        glgi(kGlMax3dTextureSize, &val);
        caps.max_3d_texture_size = (val > 0) ? val : 2048;

        val = 0;
        glgi(kGlMaxCubeMapTextureSize, &val);
        caps.max_cube_map_size = (val > 0) ? val : caps.max_texture_size;

        val = 0;
        glgi(kGlMaxArrayTextureLayers, &val);
        caps.max_array_layers = (val > 0) ? val : 256;
    }

    g_backend_caps = caps;
    __atomic_store_n(&g_backend_is_desktop_gl, caps.is_desktop_gl, __ATOMIC_RELEASE);
    __atomic_store_n(&g_backend_caps_probed, true, __ATOMIC_RELEASE);
    pthread_mutex_unlock(&g_gl_state_mutex);
    return caps;
}

void log_unhandled_cap_once(GLenum cap, bool enable) {
    bool should_log = false;
    pthread_mutex_lock(&g_gl_state_mutex);
    bool seen = false;
    for (size_t i = 0; i < g_unhandled_cap_count; ++i) {
        if (g_unhandled_caps[i] == cap) {
            seen = true;
            break;
        }
    }
    if (!seen && g_unhandled_cap_count < kMaxLoggedUnhandledCaps) {
        g_unhandled_caps[g_unhandled_cap_count++] = cap;
        should_log = true;
    }
    pthread_mutex_unlock(&g_gl_state_mutex);

    if (should_log) {
        LOGW("gl%s: ignoring unhandled capability 0x%04x", enable ? "Enable" : "Disable", cap);
    }
}

PFNGLENABLEPROC resolve_real_glEnable() {
    auto fn = __atomic_load_n(&g_real_glEnable, __ATOMIC_ACQUIRE);
    if (fn) return fn;
    init_gl_subsystem_if_needed();
    refresh_egl_handles();
    auto resolved = reinterpret_cast<PFNGLENABLEPROC>(resolve_real_gl_sym("glEnable"));
    if (resolved && resolved != &glEnable && resolved != &libre_glEnable) {
        __atomic_store_n(&g_real_glEnable, resolved, __ATOMIC_RELEASE);
        return resolved;
    }
    return nullptr;
}

PFNGLDISABLEPROC resolve_real_glDisable() {
    auto fn = __atomic_load_n(&g_real_glDisable, __ATOMIC_ACQUIRE);
    if (fn) return fn;
    init_gl_subsystem_if_needed();
    refresh_egl_handles();
    auto resolved = reinterpret_cast<PFNGLDISABLEPROC>(resolve_real_gl_sym("glDisable"));
    if (resolved && resolved != &glDisable && resolved != &libre_glDisable) {
        __atomic_store_n(&g_real_glDisable, resolved, __ATOMIC_RELEASE);
        return resolved;
    }
    return nullptr;
}

void handle_gl_cap_toggle(GLenum cap, bool enable) {
    if (is_vulkanmod_bypass_active()) return;

    const int bit = cap_shadow_bit(cap);
    uint32_t bit_mask = 0;
    if (bit >= 0) {
        sync_cap_shadow_epoch();
        bit_mask = (1u << static_cast<unsigned int>(bit));
        if ((t_cap_known & bit_mask) != 0 &&
            (((t_cap_enabled & bit_mask) != 0) == enable)) {
            return;
        }
    }

    auto real_fn = enable ? resolve_real_glEnable() : resolve_real_glDisable();
    const GlBackendCaps caps = get_backend_caps();

    bool forwarded = false;
    switch (cap) {
        // Core GLES 3.0+ & Desktop GL capabilities
        case kGlBlend:
        case kGlCullFace:
        case kGlDepthTest:
        case kGlDither:
        case kGlPolygonOffsetFill:
        case kGlPrimitiveRestartFixedIndex:
        case kGlRasterizerDiscard:
        case kGlSampleAlphaToCoverage:
        case kGlSampleCoverage:
        case kGlSampleMask:
        case kGlScissorTest:
        case kGlStencilTest:
            if (real_fn) {
                real_fn(cap);
                forwarded = true;
            }
            break;

        // Map desktop GL_PRIMITIVE_RESTART cleanly on GLES
        case kGlPrimitiveRestart:
            if (real_fn) {
                real_fn(caps.is_desktop_gl ? kGlPrimitiveRestart : kGlPrimitiveRestartFixedIndex);
                forwarded = true;
            }
            break;

        // Extension/version-gated capabilities
        case kGlDebugOutput:
        case kGlDebugOutputSynchronous:
            if (caps.has_khr_debug && real_fn) {
                real_fn(cap);
                forwarded = true;
            }
            break;

        case kGlSampleShading:
            if (caps.has_sample_shading && real_fn) {
                real_fn(cap);
                forwarded = true;
            }
            break;

        case kGlFramebufferSrgb:
            if (caps.has_srgb_write_ctrl && real_fn) {
                real_fn(cap);
                forwarded = true;
            }
            break;

        case kGlDepthClamp:
            if (caps.has_depth_clamp && real_fn) {
                real_fn(cap);
                forwarded = true;
            }
            break;

        case kGlClipDistance0:
        case kGlClipDistance1:
        case kGlClipDistance2:
        case kGlClipDistance3:
        case kGlClipDistance4:
        case kGlClipDistance5:
        case kGlClipDistance6:
        case kGlClipDistance7:
            if (caps.has_clip_cull_dist && real_fn) {
                real_fn(cap);
                forwarded = true;
            }
            break;

        // Desktop-only capabilities (clean no-op on GLES)
        case kGlMultisample:
        case kGlLineSmooth:
        case kGlTextureCubeMapSeamless:
        case kGlProgramPointSize:
        case kGlColorLogicOp:
        case kGlPolygonOffsetPoint:
        case kGlPolygonOffsetLine:
        case kGlSampleAlphaToOne:
            if (caps.is_desktop_gl && real_fn) {
                real_fn(cap);
                forwarded = true;
            }
            break;

        // Legacy fixed-function no-op capabilities
        case kGlPointSmooth:
        case kGlPolygonSmooth:
        case kGlTexture2d:
        case kGlAlphaTest:
        case kGlFog:
        case kGlLighting:
        case kGlColorMaterial:
        case kGlNormalize:
        case kGlRescaleNormal:
            break;

        default:
            log_unhandled_cap_once(cap, enable);
            return;
    }

    if (bit >= 0 && (forwarded || real_fn != nullptr)) {
        t_cap_known |= bit_mask;
        if (enable) t_cap_enabled |= bit_mask;
        else t_cap_enabled &= ~bit_mask;
    }
}

int proxy_slot_index(GLenum target) {
    switch (target) {
        case kGlProxyTexture1d: return 0;
        case kGlProxyTexture2d: return 1;
        case kGlProxyTexture3d: return 2;
        case kGlProxyTextureCubeMap: return 3;
        case kGlProxyTexture2dArray: return 4;
        default: return -1;
    }
}

void store_proxy_tex_state(GLenum target, GLint level, GLint internalformat,
                           GLsizei width, GLsizei height, GLsizei depth, GLint border) {
    int slot = proxy_slot_index(target);
    if (slot < 0) return;

    GlBackendCaps caps = get_backend_caps();
    GLint max_tex = caps.max_texture_size > 0 ? caps.max_texture_size : 16384;
    GLint max_3d = caps.max_3d_texture_size > 0 ? caps.max_3d_texture_size : 2048;
    GLint max_cube = caps.max_cube_map_size > 0 ? caps.max_cube_map_size : max_tex;
    GLint max_layers = caps.max_array_layers > 0 ? caps.max_array_layers : 256;

    bool valid = (border == 0 && level >= 0 && level < 31 &&
                  width > 0 && height > 0 && depth > 0);
    if (valid) {
        switch (target) {
            case kGlProxyTexture1d:
                valid = (width <= (max_tex >> level));
                break;
            case kGlProxyTexture2d:
                valid = (width <= (max_tex >> level) && height <= (max_tex >> level));
                break;
            case kGlProxyTextureCubeMap:
                valid = (width <= (max_cube >> level) && height <= (max_cube >> level) && width == height);
                break;
            case kGlProxyTexture3d:
                valid = (width <= (max_3d >> level) && height <= (max_3d >> level) && depth <= (max_3d >> level));
                break;
            case kGlProxyTexture2dArray:
                valid = (width <= (max_tex >> level) && height <= (max_tex >> level) && depth <= max_layers);
                break;
            default:
                valid = false;
                break;
        }
    }

    pthread_mutex_lock(&g_gl_state_mutex);
    if (valid) {
        g_proxy_tex[slot] = { level, width, height, depth, internalformat };
    } else {
        g_proxy_tex[slot] = { level, 0, 0, 0, 0 };
    }
    pthread_mutex_unlock(&g_gl_state_mutex);
}

bool query_proxy_tex_param(GLenum target, GLint level, GLenum pname, GLint* out_val) {
    int slot = proxy_slot_index(target);
    if (slot < 0) return false;

    pthread_mutex_lock(&g_gl_state_mutex);
    ProxyTexState st = g_proxy_tex[slot];
    pthread_mutex_unlock(&g_gl_state_mutex);

    GLint val = 0;
    if (level >= 0 && level == st.level) {
        switch (pname) {
            case kGlTextureWidth: val = st.width; break;
            case kGlTextureHeight: val = st.height; break;
            case kGlTextureDepth: val = st.depth; break;
            case kGlTextureInternalFormat: val = st.internal_format; break;
            default: val = 0; break;
        }
    }
    if (out_val) *out_val = val;
    return true;
}

char* build_merged_extensions_string(const char* base_exts) {
    bool hide_mdi = is_multidraw_disabled_env() || !g_allow_mdi_ext;
    size_t base_len = base_exts ? strlen(base_exts) : 0;
    size_t extra_len = 0;
    for (size_t i = 0; i < kRequiredModExtCount; ++i) {
        if (!is_extension_permitted(kRequiredModExts[i])) continue;
        if (!has_extension_token(base_exts, kRequiredModExts[i])) {
            extra_len += strlen(kRequiredModExts[i]) + 1;
        }
    }
    char* out = static_cast<char*>(malloc(base_len + extra_len + 2));
    if (!out) return nullptr;
    out[0] = '\0';
    if (base_len > 0) {
        if (!hide_mdi) {
            memcpy(out, base_exts, base_len);
            out[base_len] = '\0';
        } else {
            // Copy base extensions while stripping GL_ARB_multi_draw_indirect
            size_t wp = 0;
            const char* p = base_exts;
            while (*p != '\0') {
                while (*p == ' ' || *p == '\t') ++p;
                if (*p == '\0') break;
                const char* start = p;
                while (*p != '\0' && *p != ' ' && *p != '\t') ++p;
                size_t tok_len = static_cast<size_t>(p - start);
                if (tok_len == 26 && memcmp(start, "GL_ARB_multi_draw_indirect", 26) == 0) {
                    continue;
                }
                if (wp > 0) out[wp++] = ' ';
                memcpy(out + wp, start, tok_len);
                wp += tok_len;
            }
            out[wp] = '\0';
        }
    }
    for (size_t i = 0; i < kRequiredModExtCount; ++i) {
        if (!is_extension_permitted(kRequiredModExts[i])) continue;
        if (!has_extension_token(base_exts, kRequiredModExts[i])) {
            if (out[0] != '\0') strcat(out, " ");
            strcat(out, kRequiredModExts[i]);
        }
    }
    return out;
}

void compute_missing_exts_locked(GLint real_count) {
    bool hide_mdi = is_multidraw_disabled_env() || !g_allow_mdi_ext;
    auto glgsi = __atomic_load_n(&g_real_glGetStringi, __ATOMIC_ACQUIRE);
    if (real_count <= 0 || !glgsi) {
        size_t missing = 0;
        for (size_t i = 0; i < kRequiredModExtCount; ++i) {
            if (is_extension_permitted(kRequiredModExts[i])) {
                g_missing_exts[missing++] = kRequiredModExts[i];
            }
        }
        g_missing_ext_count = missing;
        g_masked_mdi_index = -1;
        g_cached_real_ext_count = real_count;
        return;
    }

    if (g_cached_real_ext_count == real_count) return;

    bool present[kRequiredModExtCount];
    memset(present, 0, sizeof(present));
    GLint mdi_idx = -1;

    for (GLint i = 0; i < real_count; ++i) {
        const char* ext = reinterpret_cast<const char*>(glgsi(kGlExtensions, i));
        if (!ext) continue;
        if (hide_mdi && strcmp(ext, "GL_ARB_multi_draw_indirect") == 0) {
            mdi_idx = i;
        }
        for (size_t j = 0; j < kRequiredModExtCount; ++j) {
            if (!present[j] && strcmp(ext, kRequiredModExts[j]) == 0) {
                present[j] = true;
            }
        }
    }

    size_t missing = 0;
    for (size_t j = 0; j < kRequiredModExtCount; ++j) {
        if (!present[j] && is_extension_permitted(kRequiredModExts[j])) {
            g_missing_exts[missing++] = kRequiredModExts[j];
        }
    }
    g_missing_ext_count = missing;
    g_masked_mdi_index = mdi_idx;
    g_cached_real_ext_count = real_count;
}

template <typename FnPtr>
FnPtr resolve_egl_entry(const char* name, FnPtr self_ptr) {
    init_gl_subsystem_if_needed();
    if (is_vulkanmod_bypass_active() || check_and_log_mod_conflict()) {
        return nullptr;
    }
    refresh_egl_handles();
    void* cur = __atomic_load_n(&g_current_egl_handle, __ATOMIC_ACQUIRE);
    if (cur && !handle_belongs_to_self(cur)) {
        auto fn = reinterpret_cast<FnPtr>(dlsym(cur, name));
        if (fn && fn != self_ptr) return fn;
    }
    auto next_fn = reinterpret_cast<FnPtr>(dlsym(RTLD_NEXT, name));
    if (next_fn && next_fn != self_ptr) {
        Dl_info info{};
        if (!dladdr(reinterpret_cast<void*>(next_fn), &info) ||
            !info.dli_fname || strstr(info.dli_fname, "libmojort.so") == nullptr) {
            return next_fn;
        }
    }

    void* libegl = dlopen("libEGL.so", RTLD_NOW | RTLD_LOCAL);
    if (libegl && !handle_belongs_to_self(libegl)) {
        auto fn = reinterpret_cast<FnPtr>(dlsym(libegl, name));
        if (fn && fn != self_ptr) return fn;
    }
    LOGE("Missing EGL symbol via dlsym: %s", name);
    return nullptr;
}

} // namespace

void invalidate_vk_bypass_cache() {
    __atomic_store_n(&g_vk_bypass_cached, -1, __ATOMIC_RELEASE);
}

void init_gl_subsystem_if_needed() {
    pthread_once(&g_gl_init_once, init_gl_pointers_internal);
}

void configure_sodium_gl_backend(int isAdreno, int isMali, int isXclipse) {
    if (check_and_log_mod_conflict()) return;
    invalidate_vk_bypass_cache();

    uint32_t mods = __atomic_load_n(&active_perf_mods, __ATOMIC_ACQUIRE);
    bool use_mobileglues = is_mobileglues_active();
    setenv("LIBRE_SODIUM_ACTIVE", (mods & MOD_SODIUM) ? "1" : "0", 1);
    setenv("LIBRE_MOBILE_ACTIVE", "1", 1);
    __atomic_store_n(&g_libre_mobile_active, true, __ATOMIC_RELEASE);

    setenv("MESA_GL_VERSION_OVERRIDE", "4.6", 0);
    setenv("MESA_GLSL_VERSION_OVERRIDE", "460", 0);
    if ((LibreMobile_GetActiveCapabilities() & CAP_FBO_BLIT_MULTISAMPLE_FALLBACK) == 0) {
        setenv("MESA_NO_ERROR", "1", 0);
        setenv("LIBGL_NOERROR", "1", 0);
    } else {
        unsetenv("MESA_NO_ERROR");
        unsetenv("LIBGL_NOERROR");
    }
    setenv("glsl_zero_init", "false", 0);
    setenv("mesa_glthread", is_truthy_env(getenv("LIBRE_GLTHREAD")) ? "true" : "false", 0);
    const char* default_cache_size = (isXclipse && !use_mobileglues) ? "1024M" : "512M";
    const char* disk_disable = getenv("MESA_DISK_CACHE_DISABLE");
    const char* shader_disable = getenv("MESA_SHADER_CACHE_DISABLE");
    bool cache_disabled = is_truthy_env(disk_disable) || is_truthy_env(shader_disable);
    if (!cache_disabled) {
        setenv("MESA_DISK_CACHE_SINGLE_FILE", "1", 0);
        setenv("MESA_SHADER_CACHE_MAX_SIZE", default_cache_size, 0);
        setenv("MESA_GLSL_CACHE_MAX_SIZE", default_cache_size, 0);
        setenv("MESA_SHADER_CACHE_DISABLE", "false", 0);
    }
    if (isMali) {
        __atomic_store_n(&g_is_mali_gpu, true, __ATOMIC_RELEASE);
    }
    if (isAdreno) {
        __atomic_store_n(&g_is_adreno_gpu, true, __ATOMIC_RELEASE);
    }
    if (isXclipse) {
        __atomic_store_n(&g_is_xclipse_gpu, true, __ATOMIC_RELEASE);
    }
    bool vsync_forced = is_truthy_env(getenv("FORCE_VSYNC"));
    setenv("FORCE_VSYNC", vsync_forced ? "1" : "0", 0);
    setenv("vblank_mode", vsync_forced ? "1" : "0", 0);
    setenv("LIBRE_UNCAPPED_FPS", vsync_forced ? "0" : "1", 0);

    if (mods & MOD_IMMEDIATELYFAST) {
        setenv("LIBRE_IMMEDIATELYFAST_FAST_VBO", "1", 1);
    }
    if (mods & MOD_SKINLAYERS3D) {
        setenv("LIBRE_SKINLAYERS3D_PERSISTENT", "1", 1);
    }
    if (mods & MOD_FLASHBACK) {
        setenv("LIBRE_FLASHBACK_FAST_PBO", "1", 1);
    }
    if (mods & MOD_IRIS) {
        setenv("LIBRE_IRIS_GL46_PIPELINE", "1", 1);
    }
    if (mods & MOD_VOXY) {
        setenv("LIBRE_VOXY_COMPUTE_MDI", "1", 1);
    }

    if (use_mobileglues) {
        unsetenv("MESA_LOADER_DRIVER_OVERRIDE");
        setenv("LIBRE_SODIUM_BACKEND", "mobileglues", 1);
        LOGI("GL 4.6 / GLSL 460 backend configured for MobileGlues (mods=0x%x)", mods);
    } else {
        setenv("LIBRE_SODIUM_BACKEND", "zink", 1);
        setenv("MESA_LOADER_DRIVER_OVERRIDE", "zink", 1);
        setenv("ZINK_DESCRIPTORS", "auto", 1);
        setenv("MESA_VK_WSI_PRESENT_MODE", vsync_forced ? "fifo" : "mailbox", 0);

        uint32_t vk_ver = probe_vulkan_api_version_internal();
        if (vk_ver != 0) {
            char vk_buf[32];
            snprintf(vk_buf, sizeof(vk_buf), "%u.%u",
                     (vk_ver >> 22), ((vk_ver >> 12) & 0x3FFu));
            setenv("LIBRE_ZINK_VULKAN_VERSION", vk_buf, 1);
        }
        LOGI("GL 4.6 / GLSL 460 backend configured for Zink over Vulkan %s (Adreno=%d, Mali=%d, Xclipse=%d, mods=0x%x)",
             getenv("LIBRE_ZINK_VULKAN_VERSION") ? getenv("LIBRE_ZINK_VULKAN_VERSION") : "auto",
             isAdreno, isMali, isXclipse, mods);
    }

    if (isMali && !use_mobileglues) {
        setenv("ZINK_DEBUG", "compact", 0);
    } else if (isXclipse && !use_mobileglues) {
        unsetenv("ZINK_DEBUG");
        unsetenv("RADV_DEBUG");
    }
}

} // namespace libre

LIBRE_EXPORT const unsigned char* libre_glGetString(unsigned int name) {
    libre::init_gl_subsystem_if_needed();
    if (libre::is_vulkanmod_bypass_active()) {
        static const unsigned char kEmpty[] = "";
        return kEmpty;
    }
    libre::refresh_egl_handles();
    libre::ensure_real_gl_funcs();

    pthread_mutex_lock(&libre::g_proc_mutex);
    libre::resolve_sodium_gl_procs_locked();
    pthread_mutex_unlock(&libre::g_proc_mutex);

    bool active = !libre::is_falsy_env(getenv("LIBRE_MOBILE_ACTIVE"));
    __atomic_store_n(&libre::g_libre_mobile_active, active, __ATOMIC_RELEASE);
    if (active) {
        LibreMobile_InitCapabilitiesFromEnv();
    }

    libre::PFNGLGETSTRINGPROC glgs = __atomic_load_n(&libre::g_real_glGetString, __ATOMIC_ACQUIRE);
    if (active && name == libre::kGlRenderer) {
        const char* raw_c = glgs ? reinterpret_cast<const char*>(glgs(libre::kGlRenderer)) : nullptr;
        libre::format_short_gl_renderer(raw_c, libre::t_branded_renderer, sizeof(libre::t_branded_renderer));
        return reinterpret_cast<const unsigned char*>(libre::t_branded_renderer);
    }

    if (active && name == libre::kGlVersion) {
        const char* raw_c = glgs ? reinterpret_cast<const char*>(glgs(libre::kGlVersion)) : nullptr;
        if (raw_c && raw_c[0] != '\0' && strstr(raw_c, "LibreMobile-") == nullptr) {
            bool force_core_330 = (LibreMobile_GetActiveCapabilities() & CAP_FORCE_CORE_PROFILE_330) != 0;
            libre::format_short_gl_version(raw_c, force_core_330,
                                           libre::t_branded_version, sizeof(libre::t_branded_version));
            return reinterpret_cast<const unsigned char*>(libre::t_branded_version);
        }
    }

    if (name == libre::kGlExtensions) {
        const char* raw = glgs ? reinterpret_cast<const char*>(glgs(libre::kGlExtensions)) : nullptr;
        pthread_mutex_lock(&libre::g_ext_mutex);
        if (raw && raw[0] != '\0') {
            if (!libre::g_cached_ext_str) {
                libre::g_cached_ext_str = libre::build_merged_extensions_string(raw);
            }
            const unsigned char* cached = reinterpret_cast<const unsigned char*>(libre::g_cached_ext_str);
            pthread_mutex_unlock(&libre::g_ext_mutex);
            if (cached) return cached;
        } else {
            if (!libre::g_fallback_ext_str) {
                libre::g_fallback_ext_str = libre::build_merged_extensions_string(nullptr);
            }
            const unsigned char* fb = reinterpret_cast<const unsigned char*>(libre::g_fallback_ext_str);
            pthread_mutex_unlock(&libre::g_ext_mutex);
            if (fb) return fb;
        }
    }

    if (glgs) {
        const unsigned char* str = glgs(name);
        if (str != nullptr) return str;
    }

    if (name == libre::kGlVendor) {
        static const unsigned char kVendor[] = "Libre Launcher";
        return kVendor;
    }
    if (name == libre::kGlRenderer) {
        static const unsigned char kRendererFb[] = "LibreMobile-" LIBRE_MOBILE_VERSION_STR;
        return kRendererFb;
    }
    if (name == libre::kGlVersion) {
        static const unsigned char kVersion[] = "4.6.0 LibreMobile-" LIBRE_MOBILE_VERSION_STR;
        return kVersion;
    }
    if (name == libre::kGlShadingLanguageVersion) {
        static const unsigned char kGlsl[] = "4.60 LibreMobile-" LIBRE_MOBILE_VERSION_STR;
        return kGlsl;
    }
    static const unsigned char kEmpty[] = "";
    return kEmpty;
}

LIBRE_EXPORT const unsigned char* libre_glGetStringi(unsigned int name, int index) {
    libre::init_gl_subsystem_if_needed();
    if (libre::is_vulkanmod_bypass_active()) {
        static const unsigned char kEmpty[] = "";
        return kEmpty;
    }
    libre::refresh_egl_handles();
    libre::ensure_real_gl_funcs();

    pthread_mutex_lock(&libre::g_proc_mutex);
    libre::resolve_sodium_gl_procs_locked();
    pthread_mutex_unlock(&libre::g_proc_mutex);

    libre::PFNGLGETINTEGERVPROC glgi = __atomic_load_n(&libre::g_real_glGetIntegerv, __ATOMIC_ACQUIRE);
    libre::PFNGLGETSTRINGIPROC glgsi = __atomic_load_n(&libre::g_real_glGetStringi, __ATOMIC_ACQUIRE);
    if (name == libre::kGlExtensions && index >= 0) {
        libre::GLint real_count = 0;
        if (glgi) {
            glgi(libre::kGlNumExtensions, &real_count);
        }
        if (real_count < 0) real_count = 0;

        pthread_mutex_lock(&libre::g_ext_mutex);
        libre::compute_missing_exts_locked(real_count);
        libre::GLint masked_idx = libre::g_masked_mdi_index;
        libre::GLint visible_real_count = real_count - (masked_idx >= 0 ? 1 : 0);
        if (glgsi && index < visible_real_count) {
            libre::GLint raw_index = (masked_idx >= 0 && index >= masked_idx) ? (index + 1) : index;
            pthread_mutex_unlock(&libre::g_ext_mutex);
            return glgsi(name, raw_index);
        }

        if (index >= visible_real_count) {
            size_t extra_idx = static_cast<size_t>(index - visible_real_count);
            const char* ext = (extra_idx < libre::g_missing_ext_count) ? libre::g_missing_exts[extra_idx] : nullptr;
            pthread_mutex_unlock(&libre::g_ext_mutex);
            if (ext) return reinterpret_cast<const unsigned char*>(ext);
        } else {
            pthread_mutex_unlock(&libre::g_ext_mutex);
        }
    }
    if (glgsi) {
        return glgsi(name, index);
    }
    static const unsigned char kEmpty[] = "";
    return kEmpty;
}

LIBRE_EXPORT void libre_glGetIntegerv(unsigned int pname, int* params) {
    libre::init_gl_subsystem_if_needed();
    if (libre::is_vulkanmod_bypass_active()) {
        if (params) *params = 0;
        return;
    }
    libre::refresh_egl_handles();
    libre::ensure_real_gl_funcs();

    pthread_mutex_lock(&libre::g_proc_mutex);
    libre::resolve_sodium_gl_procs_locked();
    pthread_mutex_unlock(&libre::g_proc_mutex);

    libre::PFNGLGETINTEGERVPROC glgi = __atomic_load_n(&libre::g_real_glGetIntegerv, __ATOMIC_ACQUIRE);
    if (glgi) {
        glgi(pname, params);
    } else if (params) {
        *params = 0;
    }

    if (pname == libre::kGlNumExtensions && params) {
        libre::GLint real_count = *params > 0 ? *params : 0;
        pthread_mutex_lock(&libre::g_ext_mutex);
        libre::compute_missing_exts_locked(real_count);
        libre::GLint visible_real = real_count - (libre::g_masked_mdi_index >= 0 ? 1 : 0);
        *params = visible_real + static_cast<libre::GLint>(libre::g_missing_ext_count);
        pthread_mutex_unlock(&libre::g_ext_mutex);
        return;
    }

    uint32_t mods = __atomic_load_n(&active_perf_mods, __ATOMIC_ACQUIRE);
    if ((mods & MOD_IRIS) && params &&
        (pname == libre::kGlMaxDrawBuffers || pname == libre::kGlMaxColorAttachments) &&
        *params < 8) {
        LOGW("Clamping GL MRT query (0x%x) from %d to 8 for Iris shader pipeline", pname, *params);
        *params = 8;
    }
}

LIBRE_EXPORT const unsigned char* glGetString(unsigned int name) {
    return libre_glGetString(name);
}

LIBRE_EXPORT const unsigned char* glGetStringi(unsigned int name, int index) {
    return libre_glGetStringi(name, index);
}

LIBRE_EXPORT void glGetIntegerv(unsigned int pname, int* params) {
    libre_glGetIntegerv(pname, params);
}

LIBRE_EXPORT void libre_glEnable(unsigned int cap) {
    libre::handle_gl_cap_toggle(cap, true);
}

LIBRE_EXPORT void glEnable(unsigned int cap) {
    libre_glEnable(cap);
}

LIBRE_EXPORT void libre_glDisable(unsigned int cap) {
    libre::handle_gl_cap_toggle(cap, false);
}

LIBRE_EXPORT void glDisable(unsigned int cap) {
    libre_glDisable(cap);
}

LIBRE_EXPORT void libre_glTexImage1D(unsigned int target, int level, int internalformat,
                                     int width, int border, unsigned int format,
                                     unsigned int type, const void* pixels) {
    if (libre::proxy_slot_index(target) >= 0) {
        libre::store_proxy_tex_state(target, level, internalformat, width, 1, 1, border);
        return;
    }
    auto fn = __atomic_load_n(&libre::g_real_glTexImage1D, __ATOMIC_ACQUIRE);
    if (!fn) {
        libre::init_gl_subsystem_if_needed();
        libre::refresh_egl_handles();
        auto resolved = reinterpret_cast<libre::PFNGLTEXIMAGE1DPROC>(libre::resolve_real_gl_sym("glTexImage1D"));
        if (resolved && resolved != &glTexImage1D && resolved != &libre_glTexImage1D) {
            __atomic_store_n(&libre::g_real_glTexImage1D, resolved, __ATOMIC_RELEASE);
            fn = resolved;
        }
    }
    if (fn) fn(target, level, internalformat, width, border, format, type, pixels);
}

LIBRE_EXPORT void glTexImage1D(unsigned int target, int level, int internalformat,
                               int width, int border, unsigned int format,
                               unsigned int type, const void* pixels) {
    libre_glTexImage1D(target, level, internalformat, width, border, format, type, pixels);
}

LIBRE_EXPORT void libre_glTexImage2D(unsigned int target, int level, int internalformat,
                                     int width, int height, int border, unsigned int format,
                                     unsigned int type, const void* pixels) {
    if (libre::proxy_slot_index(target) >= 0) {
        libre::store_proxy_tex_state(target, level, internalformat, width, height, 1, border);
        return;
    }
    auto fn = __atomic_load_n(&libre::g_real_glTexImage2D, __ATOMIC_ACQUIRE);
    if (!fn) {
        libre::init_gl_subsystem_if_needed();
        libre::refresh_egl_handles();
        auto resolved = reinterpret_cast<libre::PFNGLTEXIMAGE2DPROC>(libre::resolve_real_gl_sym("glTexImage2D"));
        if (resolved && resolved != &glTexImage2D && resolved != &libre_glTexImage2D) {
            __atomic_store_n(&libre::g_real_glTexImage2D, resolved, __ATOMIC_RELEASE);
            fn = resolved;
        }
    }
    if (fn) fn(target, level, internalformat, width, height, border, format, type, pixels);
}

LIBRE_EXPORT void glTexImage2D(unsigned int target, int level, int internalformat,
                               int width, int height, int border, unsigned int format,
                               unsigned int type, const void* pixels) {
    libre_glTexImage2D(target, level, internalformat, width, height, border, format, type, pixels);
}

LIBRE_EXPORT void libre_glTexImage3D(unsigned int target, int level, int internalformat,
                                     int width, int height, int depth, int border,
                                     unsigned int format, unsigned int type, const void* pixels) {
    if (libre::proxy_slot_index(target) >= 0) {
        libre::store_proxy_tex_state(target, level, internalformat, width, height, depth, border);
        return;
    }
    auto fn = __atomic_load_n(&libre::g_real_glTexImage3D, __ATOMIC_ACQUIRE);
    if (!fn) {
        libre::init_gl_subsystem_if_needed();
        libre::refresh_egl_handles();
        auto resolved = reinterpret_cast<libre::PFNGLTEXIMAGE3DPROC>(libre::resolve_real_gl_sym("glTexImage3D"));
        if (resolved && resolved != &glTexImage3D && resolved != &libre_glTexImage3D) {
            __atomic_store_n(&libre::g_real_glTexImage3D, resolved, __ATOMIC_RELEASE);
            fn = resolved;
        }
    }
    if (fn) fn(target, level, internalformat, width, height, depth, border, format, type, pixels);
}

LIBRE_EXPORT void glTexImage3D(unsigned int target, int level, int internalformat,
                               int width, int height, int depth, int border,
                               unsigned int format, unsigned int type, const void* pixels) {
    libre_glTexImage3D(target, level, internalformat, width, height, depth, border, format, type, pixels);
}

LIBRE_EXPORT void libre_glGetTexLevelParameteriv(unsigned int target, int level,
                                                 unsigned int pname, int* params) {
    libre::GLint proxy_val = 0;
    if (libre::query_proxy_tex_param(target, level, pname, &proxy_val)) {
        if (params) *params = proxy_val;
        return;
    }
    auto fn = __atomic_load_n(&libre::g_real_glGetTexLevelParameteriv, __ATOMIC_ACQUIRE);
    if (!fn) {
        libre::init_gl_subsystem_if_needed();
        libre::refresh_egl_handles();
        auto resolved = reinterpret_cast<libre::PFNGLGETTEXLEVELPARAMETERIVPROC>(
            libre::resolve_real_gl_sym("glGetTexLevelParameteriv"));
        if (resolved && resolved != &glGetTexLevelParameteriv && resolved != &libre_glGetTexLevelParameteriv) {
            __atomic_store_n(&libre::g_real_glGetTexLevelParameteriv, resolved, __ATOMIC_RELEASE);
            fn = resolved;
        }
    }
    if (fn) fn(target, level, pname, params);
    else if (params) *params = 0;
}

LIBRE_EXPORT void glGetTexLevelParameteriv(unsigned int target, int level,
                                           unsigned int pname, int* params) {
    libre_glGetTexLevelParameteriv(target, level, pname, params);
}

LIBRE_EXPORT void libre_glGetTexLevelParameterfv(unsigned int target, int level,
                                                 unsigned int pname, float* params) {
    libre::GLint proxy_val = 0;
    if (libre::query_proxy_tex_param(target, level, pname, &proxy_val)) {
        if (params) *params = static_cast<float>(proxy_val);
        return;
    }
    auto fn = __atomic_load_n(&libre::g_real_glGetTexLevelParameterfv, __ATOMIC_ACQUIRE);
    if (!fn) {
        libre::init_gl_subsystem_if_needed();
        libre::refresh_egl_handles();
        auto resolved = reinterpret_cast<libre::PFNGLGETTEXLEVELPARAMETERFVPROC>(
            libre::resolve_real_gl_sym("glGetTexLevelParameterfv"));
        if (resolved && resolved != &glGetTexLevelParameterfv && resolved != &libre_glGetTexLevelParameterfv) {
            __atomic_store_n(&libre::g_real_glGetTexLevelParameterfv, resolved, __ATOMIC_RELEASE);
            fn = resolved;
        }
    }
    if (fn) fn(target, level, pname, params);
    else if (params) *params = 0.0f;
}

LIBRE_EXPORT void glGetTexLevelParameterfv(unsigned int target, int level,
                                           unsigned int pname, float* params) {
    libre_glGetTexLevelParameterfv(target, level, pname, params);
}

LIBRE_EXPORT void libre_glBindFramebuffer(unsigned int target, unsigned int framebuffer) {
    auto fn = __atomic_load_n(&libre::g_real_glBindFramebuffer, __ATOMIC_ACQUIRE);
    if (!fn) {
        libre::init_gl_subsystem_if_needed();
        libre::refresh_egl_handles();
        auto resolved = reinterpret_cast<libre::PFNGLBINDFRAMEBUFFERPROC>(
            libre::resolve_real_gl_sym("glBindFramebuffer"));
        if (resolved && resolved != &glBindFramebuffer && resolved != &libre_glBindFramebuffer) {
            __atomic_store_n(&libre::g_real_glBindFramebuffer, resolved, __ATOMIC_RELEASE);
            fn = resolved;
        }
    }
    if (fn) {
        if (target == libre::kGlFramebuffer || target == libre::kGlDrawFramebuffer) {
            libre::t_bound_draw_fbo = framebuffer;
            libre::t_draw_fbo_tracked = true;
        }
        fn(target, framebuffer);
    }
}

LIBRE_EXPORT void glBindFramebuffer(unsigned int target, unsigned int framebuffer) {
    libre_glBindFramebuffer(target, framebuffer);
}

LIBRE_EXPORT void libre_glDeleteFramebuffers(int n, const unsigned int* framebuffers) {
    auto fn = __atomic_load_n(&libre::g_real_glDeleteFramebuffers, __ATOMIC_ACQUIRE);
    if (!fn) {
        libre::init_gl_subsystem_if_needed();
        libre::refresh_egl_handles();
        auto resolved = reinterpret_cast<libre::PFNGLDELETEFRAMEBUFFERSPROC>(
            libre::resolve_real_gl_sym("glDeleteFramebuffers"));
        if (resolved && resolved != &glDeleteFramebuffers && resolved != &libre_glDeleteFramebuffers) {
            __atomic_store_n(&libre::g_real_glDeleteFramebuffers, resolved, __ATOMIC_RELEASE);
            fn = resolved;
        }
    }
    if (fn) {
        if (libre::t_draw_fbo_tracked && libre::t_bound_draw_fbo != 0 && framebuffers && n > 0) {
            for (int i = 0; i < n; ++i) {
                if (framebuffers[i] == libre::t_bound_draw_fbo) {
                    libre::t_bound_draw_fbo = 0;
                    break;
                }
            }
        }
        fn(n, framebuffers);
    }
}

LIBRE_EXPORT void glDeleteFramebuffers(int n, const unsigned int* framebuffers) {
    libre_glDeleteFramebuffers(n, framebuffers);
}

LIBRE_EXPORT void libre_glPopAttrib(void) {
    libre::t_cap_known = 0;
    libre::t_cap_enabled = 0;
    auto fn = __atomic_load_n(&libre::g_real_glPopAttrib, __ATOMIC_ACQUIRE);
    if (!fn) {
        libre::init_gl_subsystem_if_needed();
        libre::refresh_egl_handles();
        auto resolved = reinterpret_cast<libre::PFNGLPOPATTRIBPROC>(
            libre::resolve_real_gl_sym("glPopAttrib"));
        if (resolved && resolved != &glPopAttrib && resolved != &libre_glPopAttrib) {
            __atomic_store_n(&libre::g_real_glPopAttrib, resolved, __ATOMIC_RELEASE);
            fn = resolved;
        }
    }
    if (fn) fn();
}

LIBRE_EXPORT void glPopAttrib(void) {
    libre_glPopAttrib();
}

LIBRE_EXPORT void libre_glShaderSource(unsigned int shader, int count, const char* const* string, const int* length) {
    libre::init_gl_subsystem_if_needed();
    libre::refresh_egl_handles();

    libre::PFNGLSHADERSOURCEPROC real_fn = libre::load_or_resolve_sodium_proc(&libre::g_real_glShaderSource);
    if (!real_fn) return;

    uint64_t caps = LibreMobile_GetActiveCapabilities();
    if ((caps & CAP_AUTO_GLSL_PRECISION) == 0 || count <= 0 || !string) {
        real_fn(shader, count, string, length);
        return;
    }

    libre::PFNGLGETSHADERIVPROC get_shader_fn = libre::load_or_resolve_sodium_proc(&libre::g_real_glGetShaderiv);
    bool is_mali = __atomic_load_n(&libre::g_is_mali_gpu, __ATOMIC_ACQUIRE);

    libre::GLint shader_type = 0;
    if (get_shader_fn) {
        get_shader_fn(shader, libre::kGlShaderType, &shader_type);
    }
    bool is_fragment = (shader_type == static_cast<libre::GLint>(libre::kGlFragmentShader));
    bool force_core_330 = (caps & CAP_FORCE_CORE_PROFILE_330) != 0;

    libre::PatchedShader patched{};
    if (libre::maybe_patch_glsl_source(count, string, length, is_fragment, is_mali, force_core_330, &patched)) {
        const char* patched_ptr = patched.data;
        libre::GLint patched_len = patched.length;
        real_fn(shader, 1, &patched_ptr, &patched_len);
        libre::release_patched_shader(&patched);
        return;
    }
    real_fn(shader, count, string, length);
}

LIBRE_EXPORT void glShaderSource(unsigned int shader, int count, const char* const* string, const int* length) {
    libre_glShaderSource(shader, count, string, length);
}

LIBRE_EXPORT void glClear(unsigned int mask) {
    auto fn = __atomic_load_n(&libre::g_real_glClear, __ATOMIC_ACQUIRE);
    if (!fn) {
        libre::init_gl_subsystem_if_needed();
        auto resolved = reinterpret_cast<libre::PFNGLCLEARPROC>(libre::resolve_real_gl_sym("glClear"));
        if (resolved && resolved != &glClear) {
            __atomic_store_n(&libre::g_real_glClear, resolved, __ATOMIC_RELEASE);
            fn = resolved;
        }
    }
    if (fn) fn(mask);
}

LIBRE_EXPORT void glClearColor(float r, float g, float b, float a) {
    auto fn = __atomic_load_n(&libre::g_real_glClearColor, __ATOMIC_ACQUIRE);
    if (!fn) {
        libre::init_gl_subsystem_if_needed();
        auto resolved = reinterpret_cast<libre::PFNGLCLEARCOLORPROC>(libre::resolve_real_gl_sym("glClearColor"));
        if (resolved && resolved != &glClearColor) {
            __atomic_store_n(&libre::g_real_glClearColor, resolved, __ATOMIC_RELEASE);
            fn = resolved;
        }
    }
    if (fn) fn(r, g, b, a);
}

LIBRE_EXPORT void glViewport(int x, int y, int width, int height) {
    auto fn = __atomic_load_n(&libre::g_real_glViewport, __ATOMIC_ACQUIRE);
    if (!fn) {
        libre::init_gl_subsystem_if_needed();
        auto resolved = reinterpret_cast<libre::PFNGLVIEWPORTPROC>(libre::resolve_real_gl_sym("glViewport"));
        if (resolved && resolved != &glViewport) {
            __atomic_store_n(&libre::g_real_glViewport, resolved, __ATOMIC_RELEASE);
            fn = resolved;
        }
    }
    if (fn) fn(x, y, width, height);
}

LIBRE_EXPORT unsigned int glGetError(void) {
    auto fn = __atomic_load_n(&libre::g_real_glGetError, __ATOMIC_ACQUIRE);
    if (!fn) {
        libre::init_gl_subsystem_if_needed();
        auto resolved = reinterpret_cast<libre::PFNGLGETERRORPROC>(libre::resolve_real_gl_sym("glGetError"));
        if (resolved && resolved != &glGetError) {
            __atomic_store_n(&libre::g_real_glGetError, resolved, __ATOMIC_RELEASE);
            fn = resolved;
        }
    }
    return fn ? fn() : 0u;
}

LIBRE_EXPORT void glFlush(void) {
    auto fn = __atomic_load_n(&libre::g_real_glFlush, __ATOMIC_ACQUIRE);
    if (!fn) {
        libre::init_gl_subsystem_if_needed();
        auto resolved = reinterpret_cast<libre::PFNGLFLUSHPROC>(libre::resolve_real_gl_sym("glFlush"));
        if (resolved && resolved != &glFlush) {
            __atomic_store_n(&libre::g_real_glFlush, resolved, __ATOMIC_RELEASE);
            fn = resolved;
        }
    }
    if (fn) fn();
}

LIBRE_EXPORT void glFinish(void) {
    libre::init_gl_subsystem_if_needed();
    libre::guarded_glFinish();
}

LIBRE_EXPORT void* libre_eglGetProcAddress(const char* procname) {
    if (!procname) return nullptr;
    libre::init_gl_subsystem_if_needed();

    if (libre::check_and_log_mod_conflict() || libre::is_vulkanmod_bypass_active()) {
        return nullptr;
    }

    libre::refresh_egl_handles();

    if (strcmp(procname, "glGetString") == 0) {
        return reinterpret_cast<void*>(&libre_glGetString);
    }
    if (strcmp(procname, "glGetStringi") == 0) {
        return reinterpret_cast<void*>(&libre_glGetStringi);
    }
    if (strcmp(procname, "glGetIntegerv") == 0) {
        return reinterpret_cast<void*>(&libre_glGetIntegerv);
    }
    if (strcmp(procname, "glEnable") == 0) {
        return reinterpret_cast<void*>(&libre_glEnable);
    }
    if (strcmp(procname, "glDisable") == 0) {
        return reinterpret_cast<void*>(&libre_glDisable);
    }
    if (strcmp(procname, "glTexImage1D") == 0) {
        return reinterpret_cast<void*>(&libre_glTexImage1D);
    }
    if (strcmp(procname, "glTexImage2D") == 0) {
        return reinterpret_cast<void*>(&libre_glTexImage2D);
    }
    if (strcmp(procname, "glTexImage3D") == 0) {
        return reinterpret_cast<void*>(&libre_glTexImage3D);
    }
    if (strcmp(procname, "glGetTexLevelParameteriv") == 0) {
        return reinterpret_cast<void*>(&libre_glGetTexLevelParameteriv);
    }
    if (strcmp(procname, "glGetTexLevelParameterfv") == 0) {
        return reinterpret_cast<void*>(&libre_glGetTexLevelParameterfv);
    }
    if (strcmp(procname, "glBindFramebuffer") == 0 ||
        strcmp(procname, "glBindFramebufferEXT") == 0) {
        return reinterpret_cast<void*>(&libre_glBindFramebuffer);
    }
    if (strcmp(procname, "glDeleteFramebuffers") == 0 ||
        strcmp(procname, "glDeleteFramebuffersEXT") == 0) {
        return reinterpret_cast<void*>(&libre_glDeleteFramebuffers);
    }
    if (strcmp(procname, "glPopAttrib") == 0) {
        return reinterpret_cast<void*>(&libre_glPopAttrib);
    }
    if (strcmp(procname, "glBufferStorage") == 0 || strcmp(procname, "glBufferStorageEXT") == 0) {
        pthread_mutex_lock(&libre::g_proc_mutex);
        libre::resolve_sodium_gl_procs_locked();
        bool available = (libre::g_real_glBufferStorage != nullptr || libre::g_real_glBufferStorageEXT != nullptr);
        pthread_mutex_unlock(&libre::g_proc_mutex);
        return available ? reinterpret_cast<void*>(&libre::guarded_glBufferStorage) : nullptr;
    }
    if (strcmp(procname, "glNamedBufferStorage") == 0) {
        pthread_mutex_lock(&libre::g_proc_mutex);
        libre::resolve_sodium_gl_procs_locked();
        bool available = (libre::g_real_glNamedBufferStorage != nullptr);
        pthread_mutex_unlock(&libre::g_proc_mutex);
        return available ? reinterpret_cast<void*>(&libre::guarded_glNamedBufferStorage) : nullptr;
    }
    if (strcmp(procname, "glBufferData") == 0) {
        pthread_mutex_lock(&libre::g_proc_mutex);
        libre::resolve_sodium_gl_procs_locked();
        bool available = (libre::g_real_glBufferData != nullptr);
        pthread_mutex_unlock(&libre::g_proc_mutex);
        if (available) return reinterpret_cast<void*>(&libre::guarded_glBufferData);
    }
    if (strcmp(procname, "glMapBufferRange") == 0) {
        pthread_mutex_lock(&libre::g_proc_mutex);
        libre::resolve_sodium_gl_procs_locked();
        bool available = (libre::g_real_glMapBufferRange != nullptr);
        pthread_mutex_unlock(&libre::g_proc_mutex);
        if (available) return reinterpret_cast<void*>(&libre::guarded_glMapBufferRange);
    }
    if (strcmp(procname, "glFlushMappedBufferRange") == 0) {
        pthread_mutex_lock(&libre::g_proc_mutex);
        libre::resolve_sodium_gl_procs_locked();
        bool available = (libre::g_real_glFlushMappedBufferRange != nullptr);
        pthread_mutex_unlock(&libre::g_proc_mutex);
        if (available) return reinterpret_cast<void*>(&libre::guarded_glFlushMappedBufferRange);
    }
    if (strcmp(procname, "glFinish") == 0) {
        pthread_mutex_lock(&libre::g_proc_mutex);
        libre::resolve_sodium_gl_procs_locked();
        bool available = (libre::g_real_glFinish != nullptr || libre::g_real_glFlush != nullptr);
        pthread_mutex_unlock(&libre::g_proc_mutex);
        if (available) return reinterpret_cast<void*>(&libre::guarded_glFinish);
    }
    if (strcmp(procname, "glReadPixels") == 0) {
        pthread_mutex_lock(&libre::g_proc_mutex);
        libre::resolve_sodium_gl_procs_locked();
        bool available = (libre::g_real_glReadPixels != nullptr);
        pthread_mutex_unlock(&libre::g_proc_mutex);
        if (available) return reinterpret_cast<void*>(&libre::guarded_glReadPixels);
    }
    if (strcmp(procname, "glDispatchCompute") == 0) {
        pthread_mutex_lock(&libre::g_proc_mutex);
        libre::resolve_sodium_gl_procs_locked();
        bool available = (__atomic_load_n(&libre::g_real_glDispatchCompute, __ATOMIC_ACQUIRE) != nullptr);
        pthread_mutex_unlock(&libre::g_proc_mutex);
        if (available) return reinterpret_cast<void*>(&libre::guarded_glDispatchCompute);
    }
    if (strcmp(procname, "glBlitFramebuffer") == 0) {
        pthread_mutex_lock(&libre::g_proc_mutex);
        libre::resolve_sodium_gl_procs_locked();
        bool available = (__atomic_load_n(&libre::g_real_glBlitFramebuffer, __ATOMIC_ACQUIRE) != nullptr);
        pthread_mutex_unlock(&libre::g_proc_mutex);
        if (available) return reinterpret_cast<void*>(&libre::guarded_glBlitFramebuffer);
    }
    if (strcmp(procname, "glLineWidth") == 0) {
        pthread_mutex_lock(&libre::g_proc_mutex);
        libre::resolve_sodium_gl_procs_locked();
        bool available = (__atomic_load_n(&libre::g_real_glLineWidth, __ATOMIC_ACQUIRE) != nullptr);
        pthread_mutex_unlock(&libre::g_proc_mutex);
        if (available) return reinterpret_cast<void*>(&libre::guarded_glLineWidth);
    }
    if (strcmp(procname, "glPolygonOffset") == 0) {
        pthread_mutex_lock(&libre::g_proc_mutex);
        libre::resolve_sodium_gl_procs_locked();
        bool available = (__atomic_load_n(&libre::g_real_glPolygonOffset, __ATOMIC_ACQUIRE) != nullptr);
        pthread_mutex_unlock(&libre::g_proc_mutex);
        if (available) return reinterpret_cast<void*>(&libre::guarded_glPolygonOffset);
    }
    if (strcmp(procname, "glShaderSource") == 0) {
        pthread_mutex_lock(&libre::g_proc_mutex);
        libre::resolve_sodium_gl_procs_locked();
        bool available = (__atomic_load_n(&libre::g_real_glShaderSource, __ATOMIC_ACQUIRE) != nullptr);
        pthread_mutex_unlock(&libre::g_proc_mutex);
        if (available) return reinterpret_cast<void*>(&libre_glShaderSource);
    }
    if (strcmp(procname, "glMultiDrawElementsIndirect") == 0) {
        pthread_mutex_lock(&libre::g_proc_mutex);
        libre::resolve_sodium_gl_procs_locked();
        bool available = (libre::g_real_glMultiDrawElementsIndirect != nullptr ||
                          libre::g_real_glDrawElementsIndirect != nullptr);
        pthread_mutex_unlock(&libre::g_proc_mutex);
        if (available) return reinterpret_cast<void*>(&libre::guarded_glMultiDrawElementsIndirect);
    }
    if (strcmp(procname, "glMultiDrawArraysIndirect") == 0) {
        pthread_mutex_lock(&libre::g_proc_mutex);
        libre::resolve_sodium_gl_procs_locked();
        bool available = (libre::g_real_glMultiDrawArraysIndirect != nullptr ||
                          libre::g_real_glDrawArraysIndirect != nullptr);
        pthread_mutex_unlock(&libre::g_proc_mutex);
        if (available) return reinterpret_cast<void*>(&libre::guarded_glMultiDrawArraysIndirect);
    }
    if (libre::is_multidraw_disabled_env()) {
        if (strcmp(procname, "glMultiDrawElements") == 0) {
            return reinterpret_cast<void*>(&libre::guarded_glMultiDrawElements);
        }
        if (strcmp(procname, "glMultiDrawArrays") == 0) {
            return reinterpret_cast<void*>(&libre::guarded_glMultiDrawArrays);
        }
        if (strcmp(procname, "glMultiDrawElementsBaseVertex") == 0) {
            return reinterpret_cast<void*>(&libre::guarded_glMultiDrawElementsBaseVertex);
        }
    }
    if (strcmp(procname, "eglSwapBuffers") == 0) {
        return reinterpret_cast<void*>(&eglSwapBuffers);
    }
    if (strcmp(procname, "eglSwapInterval") == 0) {
        return reinterpret_cast<void*>(&eglSwapInterval);
    }
    if (strcmp(procname, "eglGetProcAddress") == 0) {
        return reinterpret_cast<void*>(&libre_eglGetProcAddress);
    }
    if (strcmp(procname, "glXGetProcAddress") == 0) {
        return reinterpret_cast<void*>(&glXGetProcAddress);
    }
    if (strcmp(procname, "glXGetProcAddressARB") == 0) {
        return reinterpret_cast<void*>(&glXGetProcAddressARB);
    }
    if (strncmp(procname, "egl", 3) == 0) {
        if (strcmp(procname, "eglGetDisplay") == 0) return reinterpret_cast<void*>(&eglGetDisplay);
        if (strcmp(procname, "eglGetPlatformDisplay") == 0) return reinterpret_cast<void*>(&eglGetPlatformDisplay);
        if (strcmp(procname, "eglInitialize") == 0) return reinterpret_cast<void*>(&eglInitialize);
        if (strcmp(procname, "eglTerminate") == 0) return reinterpret_cast<void*>(&eglTerminate);
        if (strcmp(procname, "eglQueryString") == 0) return reinterpret_cast<void*>(&eglQueryString);
        if (strcmp(procname, "eglGetConfigs") == 0) return reinterpret_cast<void*>(&eglGetConfigs);
        if (strcmp(procname, "eglChooseConfig") == 0) return reinterpret_cast<void*>(&eglChooseConfig);
        if (strcmp(procname, "eglGetConfigAttrib") == 0) return reinterpret_cast<void*>(&eglGetConfigAttrib);
        if (strcmp(procname, "eglCreateWindowSurface") == 0) return reinterpret_cast<void*>(&eglCreateWindowSurface);
        if (strcmp(procname, "eglCreatePlatformWindowSurface") == 0) return reinterpret_cast<void*>(&eglCreatePlatformWindowSurface);
        if (strcmp(procname, "eglCreatePbufferSurface") == 0) return reinterpret_cast<void*>(&eglCreatePbufferSurface);
        if (strcmp(procname, "eglCreatePixmapSurface") == 0) return reinterpret_cast<void*>(&eglCreatePixmapSurface);
        if (strcmp(procname, "eglCreatePbufferFromClientBuffer") == 0) return reinterpret_cast<void*>(&eglCreatePbufferFromClientBuffer);
        if (strcmp(procname, "eglCreatePlatformPixmapSurface") == 0) return reinterpret_cast<void*>(&eglCreatePlatformPixmapSurface);
        if (strcmp(procname, "eglDestroySurface") == 0) return reinterpret_cast<void*>(&eglDestroySurface);
        if (strcmp(procname, "eglQuerySurface") == 0) return reinterpret_cast<void*>(&eglQuerySurface);
        if (strcmp(procname, "eglSurfaceAttrib") == 0) return reinterpret_cast<void*>(&eglSurfaceAttrib);
        if (strcmp(procname, "eglBindTexImage") == 0) return reinterpret_cast<void*>(&eglBindTexImage);
        if (strcmp(procname, "eglReleaseTexImage") == 0) return reinterpret_cast<void*>(&eglReleaseTexImage);
        if (strcmp(procname, "eglCopyBuffers") == 0) return reinterpret_cast<void*>(&eglCopyBuffers);
        if (strcmp(procname, "eglBindAPI") == 0) return reinterpret_cast<void*>(&eglBindAPI);
        if (strcmp(procname, "eglQueryAPI") == 0) return reinterpret_cast<void*>(&eglQueryAPI);
        if (strcmp(procname, "eglWaitClient") == 0) return reinterpret_cast<void*>(&eglWaitClient);
        if (strcmp(procname, "eglWaitGL") == 0) return reinterpret_cast<void*>(&eglWaitGL);
        if (strcmp(procname, "eglWaitNative") == 0) return reinterpret_cast<void*>(&eglWaitNative);
        if (strcmp(procname, "eglCreateContext") == 0) return reinterpret_cast<void*>(&eglCreateContext);
        if (strcmp(procname, "eglDestroyContext") == 0) return reinterpret_cast<void*>(&eglDestroyContext);
        if (strcmp(procname, "eglMakeCurrent") == 0) return reinterpret_cast<void*>(&eglMakeCurrent);
        if (strcmp(procname, "eglGetCurrentContext") == 0) return reinterpret_cast<void*>(&eglGetCurrentContext);
        if (strcmp(procname, "eglGetCurrentDisplay") == 0) return reinterpret_cast<void*>(&eglGetCurrentDisplay);
        if (strcmp(procname, "eglGetCurrentSurface") == 0) return reinterpret_cast<void*>(&eglGetCurrentSurface);
        if (strcmp(procname, "eglQueryContext") == 0) return reinterpret_cast<void*>(&eglQueryContext);
        if (strcmp(procname, "eglGetError") == 0) return reinterpret_cast<void*>(&eglGetError);
        if (strcmp(procname, "eglReleaseThread") == 0) return reinterpret_cast<void*>(&eglReleaseThread);
        if (strcmp(procname, "eglCreateSync") == 0) return reinterpret_cast<void*>(&eglCreateSync);
        if (strcmp(procname, "eglDestroySync") == 0) return reinterpret_cast<void*>(&eglDestroySync);
        if (strcmp(procname, "eglClientWaitSync") == 0) return reinterpret_cast<void*>(&eglClientWaitSync);
        if (strcmp(procname, "eglGetSyncAttrib") == 0) return reinterpret_cast<void*>(&eglGetSyncAttrib);
        if (strcmp(procname, "eglWaitSync") == 0) return reinterpret_cast<void*>(&eglWaitSync);
        if (strcmp(procname, "eglCreateImage") == 0) return reinterpret_cast<void*>(&eglCreateImage);
        if (strcmp(procname, "eglDestroyImage") == 0) return reinterpret_cast<void*>(&eglDestroyImage);
    }
    auto real_egpa = __atomic_load_n(&libre::g_real_eglGetProcAddress, __ATOMIC_ACQUIRE);
    if (real_egpa &&
        real_egpa != reinterpret_cast<PFNEGLGETPROCADDRESSPROC>(&libre_eglGetProcAddress) &&
        real_egpa != reinterpret_cast<PFNEGLGETPROCADDRESSPROC>(&eglGetProcAddress)) {
        void* ptr = reinterpret_cast<void*>(real_egpa(procname));
        if (ptr) return ptr;
    }
    void* cur_egl = __atomic_load_n(&libre::g_current_egl_handle, __ATOMIC_ACQUIRE);
    if (cur_egl && !libre::handle_belongs_to_self(cur_egl)) {
        void* ptr = dlsym(cur_egl, procname);
        if (ptr) return ptr;
    }
    if (void* gles = libre::acquire_system_gles_handle()) {
        if (!libre::handle_belongs_to_self(gles)) {
            void* ptr = dlsym(gles, procname);
            if (ptr) return ptr;
        }
    }
    if (void* next = dlsym(RTLD_NEXT, procname)) {
        if (next != reinterpret_cast<void*>(&libre_eglGetProcAddress) &&
            next != reinterpret_cast<void*>(&eglGetProcAddress)) {
            return next;
        }
    }
    return nullptr;
}

LIBRE_EXPORT __eglMustCastToProperFunctionPointerType eglGetProcAddress(const char* procname) {
    return reinterpret_cast<__eglMustCastToProperFunctionPointerType>(libre_eglGetProcAddress(procname));
}

LIBRE_EXPORT void* glXGetProcAddress(const unsigned char* procname) {
    return libre_eglGetProcAddress(reinterpret_cast<const char*>(procname));
}

LIBRE_EXPORT void* glXGetProcAddressARB(const unsigned char* procname) {
    return libre_eglGetProcAddress(reinterpret_cast<const char*>(procname));
}

LIBRE_EXPORT EGLBoolean eglSwapBuffers(EGLDisplay dpy, EGLSurface surf) {
    libre::report_adpf_swap_internal();
    if (!libre::is_vulkanmod_bypass_active() && __atomic_load_n(&libre::g_libre_mobile_active, __ATOMIC_ACQUIRE)) {
        EGLint surf_w = 0;
        EGLint surf_h = 0;
        void* current_ctx = nullptr;
        if (dpy != EGL_NO_DISPLAY && surf != EGL_NO_SURFACE) {
            auto qs = libre::resolve_egl_entry("eglQuerySurface", reinterpret_cast<libre::PFNEGLQUERYSURFACEPROC>(&eglQuerySurface));
            if (qs) {
                qs(dpy, surf, EGL_WIDTH, &surf_w);
                qs(dpy, surf, EGL_HEIGHT, &surf_h);
            }
        }
        auto get_ctx = libre::resolve_egl_entry("eglGetCurrentContext", reinterpret_cast<libre::PFNEGLGETCURRENTCONTEXTPROC>(&eglGetCurrentContext));
        if (get_ctx) {
            current_ctx = reinterpret_cast<void*>(get_ctx());
        }
        libre::GlBackendCaps caps = libre::get_backend_caps();
        uint32_t epoch = __atomic_load_n(&libre::g_gl_state_epoch, __ATOMIC_ACQUIRE);
        libre::fsr1_run_before_swap(surf_w, surf_h, epoch, current_ctx, caps.is_desktop_gl, libre::fsr1_resolve_gl_sym);
    }
    libre::tbdr_invalidate_default_depth_stencil();
    auto fn = __atomic_load_n(&libre::g_real_eglSwapBuffers, __ATOMIC_ACQUIRE);
    if (!fn) {
        fn = libre::resolve_egl_entry("eglSwapBuffers", reinterpret_cast<libre::PFNEGLSWAPBUFFERSPROC>(&eglSwapBuffers));
        if (fn) __atomic_store_n(&libre::g_real_eglSwapBuffers, fn, __ATOMIC_RELEASE);
    }
    return fn ? fn(dpy, surf) : EGL_FALSE;
}

LIBRE_EXPORT EGLBoolean eglSwapInterval(EGLDisplay dpy, EGLint interval) {
    auto fn = __atomic_load_n(&libre::g_real_eglSwapInterval, __ATOMIC_ACQUIRE);
    if (!fn) {
        fn = libre::resolve_egl_entry("eglSwapInterval", reinterpret_cast<libre::PFNEGLSWAPINTERVALPROC>(&eglSwapInterval));
        if (fn) __atomic_store_n(&libre::g_real_eglSwapInterval, fn, __ATOMIC_RELEASE);
    }
    return fn ? fn(dpy, interval) : EGL_FALSE;
}

LIBRE_EXPORT EGLDisplay eglGetDisplay(EGLNativeDisplayType display_id) {
    auto fn = libre::resolve_egl_entry("eglGetDisplay", reinterpret_cast<libre::PFNEGLGETDISPLAYPROC>(&eglGetDisplay));
    return fn ? fn(display_id) : EGL_NO_DISPLAY;
}

LIBRE_EXPORT EGLDisplay eglGetPlatformDisplay(EGLenum platform, void* native_display, const EGLAttrib* attrib_list) {
    auto fn = libre::resolve_egl_entry("eglGetPlatformDisplay", reinterpret_cast<libre::PFNEGLGETPLATFORMDISPLAYPROC>(&eglGetPlatformDisplay));
    return fn ? fn(platform, native_display, attrib_list) : EGL_NO_DISPLAY;
}

LIBRE_EXPORT EGLBoolean eglInitialize(EGLDisplay dpy, EGLint* major, EGLint* minor) {
    auto fn = libre::resolve_egl_entry("eglInitialize", reinterpret_cast<libre::PFNEGLINITIALIZEPROC>(&eglInitialize));
    return fn ? fn(dpy, major, minor) : EGL_FALSE;
}

LIBRE_EXPORT EGLBoolean eglTerminate(EGLDisplay dpy) {
    auto fn = libre::resolve_egl_entry("eglTerminate", reinterpret_cast<libre::PFNEGLTERMINATEPROC>(&eglTerminate));
    return fn ? fn(dpy) : EGL_FALSE;
}

LIBRE_EXPORT const char* eglQueryString(EGLDisplay dpy, EGLint name) {
    auto fn = libre::resolve_egl_entry("eglQueryString", reinterpret_cast<libre::PFNEGLQUERYSTRINGPROC>(&eglQueryString));
    return fn ? fn(dpy, name) : nullptr;
}

LIBRE_EXPORT EGLBoolean eglGetConfigs(EGLDisplay dpy, EGLConfig* configs, EGLint config_size, EGLint* num_config) {
    auto fn = libre::resolve_egl_entry("eglGetConfigs", reinterpret_cast<libre::PFNEGLGETCONFIGSPROC>(&eglGetConfigs));
    return fn ? fn(dpy, configs, config_size, num_config) : EGL_FALSE;
}

LIBRE_EXPORT EGLBoolean eglChooseConfig(EGLDisplay dpy, const EGLint* attrib_list, EGLConfig* configs, EGLint config_size, EGLint* num_config) {
    auto fn = libre::resolve_egl_entry("eglChooseConfig", reinterpret_cast<libre::PFNEGLCHOOSECONFIGPROC>(&eglChooseConfig));
    return fn ? fn(dpy, attrib_list, configs, config_size, num_config) : EGL_FALSE;
}

LIBRE_EXPORT EGLBoolean eglGetConfigAttrib(EGLDisplay dpy, EGLConfig config, EGLint attribute, EGLint* value) {
    auto fn = libre::resolve_egl_entry("eglGetConfigAttrib", reinterpret_cast<libre::PFNEGLGETCONFIGATTRIBPROC>(&eglGetConfigAttrib));
    return fn ? fn(dpy, config, attribute, value) : EGL_FALSE;
}

LIBRE_EXPORT EGLSurface eglCreateWindowSurface(EGLDisplay dpy, EGLConfig config, EGLNativeWindowType win, const EGLint* attrib_list) {
    auto fn = libre::resolve_egl_entry("eglCreateWindowSurface", reinterpret_cast<libre::PFNEGLCREATEWINDOWSURFACEPROC>(&eglCreateWindowSurface));
    return fn ? fn(dpy, config, win, attrib_list) : EGL_NO_SURFACE;
}

LIBRE_EXPORT EGLSurface eglCreatePlatformWindowSurface(EGLDisplay dpy, EGLConfig config, void* native_window, const EGLAttrib* attrib_list) {
    auto fn = libre::resolve_egl_entry("eglCreatePlatformWindowSurface", reinterpret_cast<libre::PFNEGLCREATEPLATFORMWINDOWSURFACEPROC>(&eglCreatePlatformWindowSurface));
    return fn ? fn(dpy, config, native_window, attrib_list) : EGL_NO_SURFACE;
}

LIBRE_EXPORT EGLSurface eglCreatePbufferSurface(EGLDisplay dpy, EGLConfig config, const EGLint* attrib_list) {
    auto fn = libre::resolve_egl_entry("eglCreatePbufferSurface", reinterpret_cast<libre::PFNEGLCREATEPBUFFERSURFACEPROC>(&eglCreatePbufferSurface));
    return fn ? fn(dpy, config, attrib_list) : EGL_NO_SURFACE;
}

LIBRE_EXPORT EGLBoolean eglDestroySurface(EGLDisplay dpy, EGLSurface surface) {
    auto fn = libre::resolve_egl_entry("eglDestroySurface", reinterpret_cast<libre::PFNEGLDESTROYSURFACEPROC>(&eglDestroySurface));
    return fn ? fn(dpy, surface) : EGL_FALSE;
}

LIBRE_EXPORT EGLBoolean eglQuerySurface(EGLDisplay dpy, EGLSurface surface, EGLint attribute, EGLint* value) {
    auto fn = libre::resolve_egl_entry("eglQuerySurface", reinterpret_cast<libre::PFNEGLQUERYSURFACEPROC>(&eglQuerySurface));
    return fn ? fn(dpy, surface, attribute, value) : EGL_FALSE;
}

LIBRE_EXPORT EGLBoolean eglBindAPI(EGLenum api) {
    auto fn = libre::resolve_egl_entry("eglBindAPI", reinterpret_cast<libre::PFNEGLBINDAPIPROC>(&eglBindAPI));
    return fn ? fn(api) : EGL_FALSE;
}

LIBRE_EXPORT EGLenum eglQueryAPI(void) {
    auto fn = libre::resolve_egl_entry("eglQueryAPI", reinterpret_cast<libre::PFNEGLQUERYAPIPROC>(&eglQueryAPI));
    return fn ? fn() : EGL_NONE;
}

LIBRE_EXPORT EGLBoolean eglWaitClient(void) {
    auto fn = libre::resolve_egl_entry("eglWaitClient", reinterpret_cast<libre::PFNEGLWAITCLIENTPROC>(&eglWaitClient));
    return fn ? fn() : EGL_FALSE;
}

LIBRE_EXPORT EGLBoolean eglWaitGL(void) {
    auto fn = libre::resolve_egl_entry("eglWaitGL", reinterpret_cast<libre::PFNEGLWAITGLPROC>(&eglWaitGL));
    return fn ? fn() : EGL_FALSE;
}

LIBRE_EXPORT EGLBoolean eglWaitNative(EGLint engine) {
    auto fn = libre::resolve_egl_entry("eglWaitNative", reinterpret_cast<libre::PFNEGLWAITNATIVEPROC>(&eglWaitNative));
    return fn ? fn(engine) : EGL_FALSE;
}

LIBRE_EXPORT EGLContext eglCreateContext(EGLDisplay dpy, EGLConfig config, EGLContext share_context, const EGLint* attrib_list) {
    auto fn = libre::resolve_egl_entry("eglCreateContext", reinterpret_cast<libre::PFNEGLCREATECONTEXTPROC>(&eglCreateContext));
    return fn ? fn(dpy, config, share_context, attrib_list) : EGL_NO_CONTEXT;
}

LIBRE_EXPORT EGLBoolean eglDestroyContext(EGLDisplay dpy, EGLContext ctx) {
    auto fn = libre::resolve_egl_entry("eglDestroyContext", reinterpret_cast<libre::PFNEGLDESTROYCONTEXTPROC>(&eglDestroyContext));
    return fn ? fn(dpy, ctx) : EGL_FALSE;
}

LIBRE_EXPORT EGLBoolean eglMakeCurrent(EGLDisplay dpy, EGLSurface draw, EGLSurface read, EGLContext ctx) {
    auto fn = libre::resolve_egl_entry("eglMakeCurrent", reinterpret_cast<libre::PFNEGLMAKECURRENTPROC>(&eglMakeCurrent));
    EGLBoolean ok = fn ? fn(dpy, draw, read, ctx) : EGL_FALSE;
    if (ok) {
        __atomic_add_fetch(&libre::g_gl_state_epoch, 1u, __ATOMIC_RELEASE);
        if (ctx != EGL_NO_CONTEXT) {
            __atomic_store_n(&libre::g_backend_caps_probed, false, __ATOMIC_RELEASE);
        }
        libre::t_cap_known = 0;
        libre::t_cap_enabled = 0;
        libre::t_draw_fbo_tracked = false;
        libre::t_bound_draw_fbo = 0;
    }
    return ok;
}

LIBRE_EXPORT EGLContext eglGetCurrentContext(void) {
    auto fn = libre::resolve_egl_entry("eglGetCurrentContext", reinterpret_cast<libre::PFNEGLGETCURRENTCONTEXTPROC>(&eglGetCurrentContext));
    return fn ? fn() : EGL_NO_CONTEXT;
}

LIBRE_EXPORT EGLDisplay eglGetCurrentDisplay(void) {
    auto fn = libre::resolve_egl_entry("eglGetCurrentDisplay", reinterpret_cast<libre::PFNEGLGETCURRENTDISPLAYPROC>(&eglGetCurrentDisplay));
    return fn ? fn() : EGL_NO_DISPLAY;
}

LIBRE_EXPORT EGLSurface eglGetCurrentSurface(EGLint readdraw) {
    auto fn = libre::resolve_egl_entry("eglGetCurrentSurface", reinterpret_cast<libre::PFNEGLGETCURRENTSURFACEPROC>(&eglGetCurrentSurface));
    return fn ? fn(readdraw) : EGL_NO_SURFACE;
}

LIBRE_EXPORT EGLBoolean eglQueryContext(EGLDisplay dpy, EGLContext ctx, EGLint attribute, EGLint* value) {
    auto fn = libre::resolve_egl_entry("eglQueryContext", reinterpret_cast<libre::PFNEGLQUERYCONTEXTPROC>(&eglQueryContext));
    return fn ? fn(dpy, ctx, attribute, value) : EGL_FALSE;
}

LIBRE_EXPORT EGLint eglGetError(void) {
    auto fn = libre::resolve_egl_entry("eglGetError", reinterpret_cast<libre::PFNEGLGETERRORPROC>(&eglGetError));
    return fn ? fn() : EGL_SUCCESS;
}

LIBRE_EXPORT EGLBoolean eglReleaseThread(void) {
    auto fn = libre::resolve_egl_entry("eglReleaseThread", reinterpret_cast<libre::PFNEGLRELEASETHREADPROC>(&eglReleaseThread));
    return fn ? fn() : EGL_TRUE;
}

LIBRE_EXPORT EGLSurface eglCreatePixmapSurface(EGLDisplay dpy, EGLConfig config, EGLNativePixmapType pixmap, const EGLint* attrib_list) {
    auto fn = libre::resolve_egl_entry("eglCreatePixmapSurface", reinterpret_cast<libre::PFNEGLCREATEPIXMAPSURFACEPROC>(&eglCreatePixmapSurface));
    return fn ? fn(dpy, config, pixmap, attrib_list) : EGL_NO_SURFACE;
}

LIBRE_EXPORT EGLSurface eglCreatePbufferFromClientBuffer(EGLDisplay dpy, EGLenum buftype, EGLClientBuffer buffer, EGLConfig config, const EGLint* attrib_list) {
    auto fn = libre::resolve_egl_entry("eglCreatePbufferFromClientBuffer", reinterpret_cast<libre::PFNEGLCREATEPBUFFERFROMCLIENTBUFFERPROC>(&eglCreatePbufferFromClientBuffer));
    return fn ? fn(dpy, buftype, buffer, config, attrib_list) : EGL_NO_SURFACE;
}

LIBRE_EXPORT EGLSurface eglCreatePlatformPixmapSurface(EGLDisplay dpy, EGLConfig config, void* native_pixmap, const EGLAttrib* attrib_list) {
    auto fn = libre::resolve_egl_entry("eglCreatePlatformPixmapSurface", reinterpret_cast<libre::PFNEGLCREATEPLATFORMPIXMAPSURFACEPROC>(&eglCreatePlatformPixmapSurface));
    return fn ? fn(dpy, config, native_pixmap, attrib_list) : EGL_NO_SURFACE;
}

LIBRE_EXPORT EGLBoolean eglSurfaceAttrib(EGLDisplay dpy, EGLSurface surface, EGLint attribute, EGLint value) {
    auto fn = libre::resolve_egl_entry("eglSurfaceAttrib", reinterpret_cast<libre::PFNEGLSURFACEATTRIBPROC>(&eglSurfaceAttrib));
    return fn ? fn(dpy, surface, attribute, value) : EGL_FALSE;
}

LIBRE_EXPORT EGLBoolean eglBindTexImage(EGLDisplay dpy, EGLSurface surface, EGLint buffer) {
    auto fn = libre::resolve_egl_entry("eglBindTexImage", reinterpret_cast<libre::PFNEGLBINDTEXIMAGEPROC>(&eglBindTexImage));
    return fn ? fn(dpy, surface, buffer) : EGL_FALSE;
}

LIBRE_EXPORT EGLBoolean eglReleaseTexImage(EGLDisplay dpy, EGLSurface surface, EGLint buffer) {
    auto fn = libre::resolve_egl_entry("eglReleaseTexImage", reinterpret_cast<libre::PFNEGLRELEASETEXIMAGEPROC>(&eglReleaseTexImage));
    return fn ? fn(dpy, surface, buffer) : EGL_FALSE;
}

LIBRE_EXPORT EGLBoolean eglCopyBuffers(EGLDisplay dpy, EGLSurface surface, EGLNativePixmapType target) {
    auto fn = libre::resolve_egl_entry("eglCopyBuffers", reinterpret_cast<libre::PFNEGLCOPYBUFFERSPROC>(&eglCopyBuffers));
    return fn ? fn(dpy, surface, target) : EGL_FALSE;
}

LIBRE_EXPORT void* eglCreateSync(EGLDisplay dpy, EGLenum type, const EGLAttrib* attrib_list) {
    auto fn = libre::resolve_egl_entry("eglCreateSync", reinterpret_cast<libre::PFNEGLCREATESYNCPROC>(&eglCreateSync));
    return fn ? fn(dpy, type, attrib_list) : nullptr;
}

LIBRE_EXPORT EGLBoolean eglDestroySync(EGLDisplay dpy, void* sync) {
    auto fn = libre::resolve_egl_entry("eglDestroySync", reinterpret_cast<libre::PFNEGLDESTROYSYNCPROC>(&eglDestroySync));
    return fn ? fn(dpy, sync) : EGL_FALSE;
}

LIBRE_EXPORT EGLint eglClientWaitSync(EGLDisplay dpy, void* sync, EGLint flags, uint64_t timeout) {
    auto fn = libre::resolve_egl_entry("eglClientWaitSync", reinterpret_cast<libre::PFNEGLCLIENTWAITSYNCPROC>(&eglClientWaitSync));
    return fn ? fn(dpy, sync, flags, timeout) : 0;
}

LIBRE_EXPORT EGLBoolean eglGetSyncAttrib(EGLDisplay dpy, void* sync, EGLint attribute, EGLAttrib* value) {
    auto fn = libre::resolve_egl_entry("eglGetSyncAttrib", reinterpret_cast<libre::PFNEGLGETSYNCATTRIBPROC>(&eglGetSyncAttrib));
    return fn ? fn(dpy, sync, attribute, value) : EGL_FALSE;
}

LIBRE_EXPORT EGLBoolean eglWaitSync(EGLDisplay dpy, void* sync, EGLint flags) {
    auto fn = libre::resolve_egl_entry("eglWaitSync", reinterpret_cast<libre::PFNEGLWAITSYNCPROC>(&eglWaitSync));
    return fn ? fn(dpy, sync, flags) : EGL_FALSE;
}

LIBRE_EXPORT void* eglCreateImage(EGLDisplay dpy, EGLContext ctx, EGLenum target, EGLClientBuffer buffer, const EGLAttrib* attrib_list) {
    auto fn = libre::resolve_egl_entry("eglCreateImage", reinterpret_cast<libre::PFNEGLCREATEIMAGEPROC>(&eglCreateImage));
    return fn ? fn(dpy, ctx, target, buffer, attrib_list) : nullptr;
}

LIBRE_EXPORT EGLBoolean eglDestroyImage(EGLDisplay dpy, void* image) {
    auto fn = libre::resolve_egl_entry("eglDestroyImage", reinterpret_cast<libre::PFNEGLDESTROYIMAGEPROC>(&eglDestroyImage));
    return fn ? fn(dpy, image) : EGL_FALSE;
}
