#include "fsr1_mobile.h"

#include <android/log.h>
#include <math.h>
#include <pthread.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>

#define FSR1_TAG "LibreMobile"
#define FSR1_LOGI(...) __android_log_print(ANDROID_LOG_INFO, FSR1_TAG, __VA_ARGS__)
#define FSR1_LOGW(...) __android_log_print(ANDROID_LOG_WARN, FSR1_TAG, __VA_ARGS__)

namespace libre {

namespace {

using GLenum = unsigned int;
using GLboolean = unsigned char;
using GLuint = unsigned int;
using GLint = int;
using GLsizei = int;
using GLfloat = float;
using GLchar = char;

constexpr GLenum kGlFalse = 0;
constexpr GLenum kGlTrue = 1;
constexpr GLenum kGlTriangles = 0x0004u;
constexpr GLenum kGlTexture2d = 0x0DE1u;
constexpr GLenum kGlTexture0 = 0x84C0u;
constexpr GLenum kGlRgba = 0x1908u;
constexpr GLenum kGlRgba8 = 0x8058u;
constexpr GLenum kGlUnsignedByte = 0x1401u;
constexpr GLenum kGlLinear = 0x2601u;
constexpr GLenum kGlClampToEdge = 0x812Fu;
constexpr GLenum kGlTextureMinFilter = 0x2801u;
constexpr GLenum kGlTextureMagFilter = 0x2800u;
constexpr GLenum kGlTextureWrapS = 0x2802u;
constexpr GLenum kGlTextureWrapT = 0x2803u;
constexpr GLenum kGlVertexShader = 0x8B31u;
constexpr GLenum kGlFragmentShader = 0x8B30u;
constexpr GLenum kGlCompileStatus = 0x8B81u;
constexpr GLenum kGlLinkStatus = 0x8B82u;
constexpr GLenum kGlDrawFramebuffer = 0x8CA9u;
constexpr GLenum kGlReadFramebuffer = 0x8CA8u;
constexpr GLenum kGlDrawFramebufferBinding = 0x8CA6u;
constexpr GLenum kGlReadFramebufferBinding = 0x8CAAu;
constexpr GLenum kGlCurrentProgram = 0x8B8Du;
constexpr GLenum kGlVertexArrayBinding = 0x85B5u;
constexpr GLenum kGlActiveTexture = 0x84E0u;
constexpr GLenum kGlTextureBinding2d = 0x8069u;
constexpr GLenum kGlSamplerBinding = 0x8919u;
constexpr GLenum kGlViewport = 0x0BA2u;
constexpr GLenum kGlColorWritemask = 0x0C23u;
constexpr GLenum kGlDepthWritemask = 0x0B72u;
constexpr GLenum kGlBlend = 0x0BE2u;
constexpr GLenum kGlCullFace = 0x0B44u;
constexpr GLenum kGlDepthTest = 0x0B71u;
constexpr GLenum kGlScissorTest = 0x0C11u;
constexpr GLenum kGlStencilTest = 0x0B90u;
constexpr GLenum kGlDither = 0x0BD0u;
constexpr GLenum kGlFramebufferSrgb = 0x8DB9u;
constexpr GLenum kGlPixelUnpackBuffer = 0x88ECu;
constexpr GLenum kGlPixelUnpackBufferBinding = 0x88EFu;

using PFN_glCreateShader = GLuint (*)(GLenum);
using PFN_glShaderSource = void (*)(GLuint, GLsizei, const GLchar* const*, const GLint*);
using PFN_glCompileShader = void (*)(GLuint);
using PFN_glGetShaderiv = void (*)(GLuint, GLenum, GLint*);
using PFN_glGetShaderInfoLog = void (*)(GLuint, GLsizei, GLsizei*, GLchar*);
using PFN_glDeleteShader = void (*)(GLuint);
using PFN_glCreateProgram = GLuint (*)(void);
using PFN_glAttachShader = void (*)(GLuint, GLuint);
using PFN_glLinkProgram = void (*)(GLuint);
using PFN_glGetProgramiv = void (*)(GLuint, GLenum, GLint*);
using PFN_glGetProgramInfoLog = void (*)(GLuint, GLsizei, GLsizei*, GLchar*);
using PFN_glDeleteProgram = void (*)(GLuint);
using PFN_glUseProgram = void (*)(GLuint);
using PFN_glGetUniformLocation = GLint (*)(GLuint, const GLchar*);
using PFN_glUniform1i = void (*)(GLint, GLint);
using PFN_glUniform1f = void (*)(GLint, GLfloat);
using PFN_glUniform2f = void (*)(GLint, GLfloat, GLfloat);
using PFN_glGenTextures = void (*)(GLsizei, GLuint*);
using PFN_glDeleteTextures = void (*)(GLsizei, const GLuint*);
using PFN_glBindTexture = void (*)(GLenum, GLuint);
using PFN_glActiveTexture = void (*)(GLenum);
using PFN_glTexParameteri = void (*)(GLenum, GLenum, GLint);
using PFN_glTexImage2D = void (*)(GLenum, GLint, GLint, GLsizei, GLsizei, GLint, GLenum, GLenum, const void*);
using PFN_glCopyTexSubImage2D = void (*)(GLenum, GLint, GLint, GLint, GLint, GLint, GLsizei, GLsizei);
using PFN_glGenVertexArrays = void (*)(GLsizei, GLuint*);
using PFN_glDeleteVertexArrays = void (*)(GLsizei, const GLuint*);
using PFN_glBindVertexArray = void (*)(GLuint);
using PFN_glBindSampler = void (*)(GLuint, GLuint);
using PFN_glBindFramebuffer = void (*)(GLenum, GLuint);
using PFN_glBindBuffer = void (*)(GLenum, GLuint);
using PFN_glGetIntegerv = void (*)(GLenum, GLint*);
using PFN_glGetBooleanv = void (*)(GLenum, GLboolean*);
using PFN_glIsEnabled = GLboolean (*)(GLenum);
using PFN_glEnable = void (*)(GLenum);
using PFN_glDisable = void (*)(GLenum);
using PFN_glViewport = void (*)(GLint, GLint, GLsizei, GLsizei);
using PFN_glColorMask = void (*)(GLboolean, GLboolean, GLboolean, GLboolean);
using PFN_glDepthMask = void (*)(GLboolean);
using PFN_glDrawArrays = void (*)(GLenum, GLint, GLsizei);

struct Fsr1Procs {
    PFN_glCreateShader create_shader;
    PFN_glShaderSource shader_source;
    PFN_glCompileShader compile_shader;
    PFN_glGetShaderiv get_shader_iv;
    PFN_glGetShaderInfoLog get_shader_log;
    PFN_glDeleteShader delete_shader;
    PFN_glCreateProgram create_program;
    PFN_glAttachShader attach_shader;
    PFN_glLinkProgram link_program;
    PFN_glGetProgramiv get_program_iv;
    PFN_glGetProgramInfoLog get_program_log;
    PFN_glDeleteProgram delete_program;
    PFN_glUseProgram use_program;
    PFN_glGetUniformLocation get_uniform_loc;
    PFN_glUniform1i uniform1i;
    PFN_glUniform1f uniform1f;
    PFN_glUniform2f uniform2f;
    PFN_glGenTextures gen_textures;
    PFN_glDeleteTextures delete_textures;
    PFN_glBindTexture bind_texture;
    PFN_glActiveTexture active_texture;
    PFN_glTexParameteri tex_param_i;
    PFN_glTexImage2D tex_image_2d;
    PFN_glCopyTexSubImage2D copy_tex_sub_image_2d;
    PFN_glGenVertexArrays gen_vaos;
    PFN_glDeleteVertexArrays delete_vaos;
    PFN_glBindVertexArray bind_vao;
    PFN_glBindSampler bind_sampler;
    PFN_glBindFramebuffer bind_fbo;
    PFN_glBindBuffer bind_buffer;
    PFN_glGetIntegerv get_integer_v;
    PFN_glGetBooleanv get_boolean_v;
    PFN_glIsEnabled is_enabled;
    PFN_glEnable enable;
    PFN_glDisable disable;
    PFN_glViewport viewport;
    PFN_glColorMask color_mask;
    PFN_glDepthMask depth_mask;
    PFN_glDrawArrays draw_arrays;
};

struct Fsr1State {
    bool config_loaded;
    Fsr1Config config;
    bool permanently_disabled;
    bool initialized;
    uint32_t epoch;
    void* last_ctx;
    GLuint program;
    GLuint vao;
    GLuint copy_tex;
    GLsizei tex_w;
    GLsizei tex_h;
    GLint loc_tex;
    GLint loc_texel;
    GLint loc_sharpness;
    Fsr1Procs gl;
    bool procs_resolved;
};

pthread_mutex_t g_fsr1_mutex = PTHREAD_MUTEX_INITIALIZER;
Fsr1State g_fsr1 = {};

// Fullscreen triangle generated from gl_VertexID (no VBO needed).
const char* const kFsr1VertBody =
    "out highp vec2 vUv;\n"
    "void main() {\n"
    "    vec2 p = vec2((gl_VertexID == 1) ? 3.0 : -1.0,\n"
    "                  (gl_VertexID == 2) ? 3.0 : -1.0);\n"
    "    vUv = p * 0.5 + 0.5;\n"
    "    gl_Position = vec4(p, 0.0, 1.0);\n"
    "}\n";

// Mobile-tuned FP16 (mediump) FSR 1 fragment pass: directional EASU reconstruction + RCAS sharpening.
// Keep UV coordinates and texel step highp to avoid 10-bit FP16 quantization shimmer above 1024px.
const char* const kFsr1FragBody =
    "uniform sampler2D uTex;\n"
    "uniform highp vec2 uTexelSize;\n"
    "uniform mediump float uSharpness;\n"
    "in highp vec2 vUv;\n"
    "layout(location = 0) out mediump vec4 fragColor;\n"
    "mediump float luma(mediump vec3 c) {\n"
    "    return dot(c, vec3(0.299, 0.587, 0.114));\n"
    "}\n"
    "void main() {\n"
    "    highp vec2 o = uTexelSize;\n"
    "    mediump vec3 c  = texture(uTex, vUv).rgb;\n"
    "    mediump vec3 n  = texture(uTex, vUv + vec2(0.0,  o.y)).rgb;\n"
    "    mediump vec3 s  = texture(uTex, vUv + vec2(0.0, -o.y)).rgb;\n"
    "    mediump vec3 e  = texture(uTex, vUv + vec2( o.x, 0.0)).rgb;\n"
    "    mediump vec3 w  = texture(uTex, vUv + vec2(-o.x, 0.0)).rgb;\n"
    "    mediump float lc = luma(c);\n"
    "    mediump float ln = luma(n);\n"
    "    mediump float ls = luma(s);\n"
    "    mediump float le = luma(e);\n"
    "    mediump float lw = luma(w);\n"
    "    // EASU-style directional edge weight (FP16-safe, zero FP32 compute cost)\n"
    "    mediump float gradH = abs(le - lw);\n"
    "    mediump float gradV = abs(ln - ls);\n"
    "    mediump float dirWeight = clamp((gradH - gradV) / (gradH + gradV + 0.004), -1.0, 1.0);\n"
    "    mediump vec3 edgeAvg = mix(0.5 * (e + w), 0.5 * (n + s), dirWeight * 0.5 + 0.5);\n"
    "    mediump vec3 baseCol = mix(c, edgeAvg, 0.12);\n"
    "    // RCAS-style adaptive sharpening with anti-ringing neighborhood clamp\n"
    "    mediump vec3 mn = min(min(n, s), min(e, w));\n"
    "    mediump vec3 mx = max(max(n, s), max(e, w));\n"
    "    mediump float lMin = min(lc, min(min(ln, ls), min(le, lw)));\n"
    "    mediump float lMax = max(lc, max(max(ln, ls), max(le, lw)));\n"
    "    mediump float hitMin = lMin / max(4.0 * lMax, 0.0001);\n"
    "    mediump float hitMax = (1.0 - lMax) / max(4.0 * (1.0 - lMin), 0.0001);\n"
    "    mediump float lobe = max(-hitMin, -hitMax);\n"
    "    mediump float wRcas = clamp(lobe, -0.1875, 0.0) * clamp(uSharpness, 0.0, 1.0);\n"
    "    mediump float norm = 1.0 / (1.0 + 4.0 * wRcas);\n"
    "    mediump vec3 sharp = (baseCol + wRcas * (n + s + e + w)) * norm;\n"
    "    fragColor = vec4(clamp(sharp, min(mn, c), max(mx, c)), 1.0);\n"
    "}\n";

bool is_truthy(const char* v) {
    return v && (strcmp(v, "1") == 0 || strcasecmp(v, "true") == 0);
}

bool resolve_procs(Fsr1ResolveProc resolve, Fsr1Procs* out) {
    if (!resolve || !out) return false;
    memset(out, 0, sizeof(*out));
    out->create_shader = reinterpret_cast<PFN_glCreateShader>(resolve("glCreateShader"));
    out->shader_source = reinterpret_cast<PFN_glShaderSource>(resolve("glShaderSource"));
    out->compile_shader = reinterpret_cast<PFN_glCompileShader>(resolve("glCompileShader"));
    out->get_shader_iv = reinterpret_cast<PFN_glGetShaderiv>(resolve("glGetShaderiv"));
    out->get_shader_log = reinterpret_cast<PFN_glGetShaderInfoLog>(resolve("glGetShaderInfoLog"));
    out->delete_shader = reinterpret_cast<PFN_glDeleteShader>(resolve("glDeleteShader"));
    out->create_program = reinterpret_cast<PFN_glCreateProgram>(resolve("glCreateProgram"));
    out->attach_shader = reinterpret_cast<PFN_glAttachShader>(resolve("glAttachShader"));
    out->link_program = reinterpret_cast<PFN_glLinkProgram>(resolve("glLinkProgram"));
    out->get_program_iv = reinterpret_cast<PFN_glGetProgramiv>(resolve("glGetProgramiv"));
    out->get_program_log = reinterpret_cast<PFN_glGetProgramInfoLog>(resolve("glGetProgramInfoLog"));
    out->delete_program = reinterpret_cast<PFN_glDeleteProgram>(resolve("glDeleteProgram"));
    out->use_program = reinterpret_cast<PFN_glUseProgram>(resolve("glUseProgram"));
    out->get_uniform_loc = reinterpret_cast<PFN_glGetUniformLocation>(resolve("glGetUniformLocation"));
    out->uniform1i = reinterpret_cast<PFN_glUniform1i>(resolve("glUniform1i"));
    out->uniform1f = reinterpret_cast<PFN_glUniform1f>(resolve("glUniform1f"));
    out->uniform2f = reinterpret_cast<PFN_glUniform2f>(resolve("glUniform2f"));
    out->gen_textures = reinterpret_cast<PFN_glGenTextures>(resolve("glGenTextures"));
    out->delete_textures = reinterpret_cast<PFN_glDeleteTextures>(resolve("glDeleteTextures"));
    out->bind_texture = reinterpret_cast<PFN_glBindTexture>(resolve("glBindTexture"));
    out->active_texture = reinterpret_cast<PFN_glActiveTexture>(resolve("glActiveTexture"));
    out->tex_param_i = reinterpret_cast<PFN_glTexParameteri>(resolve("glTexParameteri"));
    out->tex_image_2d = reinterpret_cast<PFN_glTexImage2D>(resolve("glTexImage2D"));
    out->copy_tex_sub_image_2d = reinterpret_cast<PFN_glCopyTexSubImage2D>(resolve("glCopyTexSubImage2D"));
    out->gen_vaos = reinterpret_cast<PFN_glGenVertexArrays>(resolve("glGenVertexArrays"));
    out->delete_vaos = reinterpret_cast<PFN_glDeleteVertexArrays>(resolve("glDeleteVertexArrays"));
    out->bind_vao = reinterpret_cast<PFN_glBindVertexArray>(resolve("glBindVertexArray"));
    out->bind_sampler = reinterpret_cast<PFN_glBindSampler>(resolve("glBindSampler"));
    out->bind_fbo = reinterpret_cast<PFN_glBindFramebuffer>(resolve("glBindFramebuffer"));
    out->bind_buffer = reinterpret_cast<PFN_glBindBuffer>(resolve("glBindBuffer"));
    out->get_integer_v = reinterpret_cast<PFN_glGetIntegerv>(resolve("glGetIntegerv"));
    out->get_boolean_v = reinterpret_cast<PFN_glGetBooleanv>(resolve("glGetBooleanv"));
    out->is_enabled = reinterpret_cast<PFN_glIsEnabled>(resolve("glIsEnabled"));
    out->enable = reinterpret_cast<PFN_glEnable>(resolve("glEnable"));
    out->disable = reinterpret_cast<PFN_glDisable>(resolve("glDisable"));
    out->viewport = reinterpret_cast<PFN_glViewport>(resolve("glViewport"));
    out->color_mask = reinterpret_cast<PFN_glColorMask>(resolve("glColorMask"));
    out->depth_mask = reinterpret_cast<PFN_glDepthMask>(resolve("glDepthMask"));
    out->draw_arrays = reinterpret_cast<PFN_glDrawArrays>(resolve("glDrawArrays"));

    return out->create_shader && out->shader_source && out->compile_shader &&
           out->get_shader_iv && out->delete_shader && out->create_program &&
           out->attach_shader && out->link_program && out->get_program_iv &&
           out->delete_program && out->use_program && out->get_uniform_loc &&
           out->uniform1i && out->uniform1f && out->uniform2f &&
           out->gen_textures && out->delete_textures && out->bind_texture &&
           out->active_texture && out->tex_param_i && out->tex_image_2d &&
           out->copy_tex_sub_image_2d && out->get_integer_v && out->viewport &&
           out->draw_arrays;
}

GLuint compile_stage(const Fsr1Procs& gl, GLenum stage, const char* header, const char* body) {
    GLuint sh = gl.create_shader(stage);
    if (!sh) return 0;
    const GLchar* srcs[2] = { header, body };
    gl.shader_source(sh, 2, srcs, nullptr);
    gl.compile_shader(sh);
    GLint ok = 0;
    gl.get_shader_iv(sh, kGlCompileStatus, &ok);
    if (!ok) {
        if (gl.get_shader_log) {
            GLchar log_buf[512];
            GLsizei log_len = 0;
            gl.get_shader_log(sh, static_cast<GLsizei>(sizeof(log_buf)), &log_len, log_buf);
            if (log_len > 0) {
                FSR1_LOGW("[LibreMobile] FSR1 %s shader compile error: %s",
                          stage == kGlVertexShader ? "vert" : "frag", log_buf);
            }
        }
        gl.delete_shader(sh);
        return 0;
    }
    return sh;
}

GLuint build_program(const Fsr1Procs& gl, bool desktop_gl) {
    const char* header = desktop_gl
        ? "#version 330 core\nprecision mediump float;\nprecision mediump int;\n"
        : "#version 300 es\nprecision mediump float;\nprecision mediump int;\n";
    GLuint vs = compile_stage(gl, kGlVertexShader, header, kFsr1VertBody);
    if (!vs) return 0;
    GLuint fs = compile_stage(gl, kGlFragmentShader, header, kFsr1FragBody);
    if (!fs) {
        gl.delete_shader(vs);
        return 0;
    }
    GLuint prog = gl.create_program();
    if (!prog) {
        gl.delete_shader(vs);
        gl.delete_shader(fs);
        return 0;
    }
    gl.attach_shader(prog, vs);
    gl.attach_shader(prog, fs);
    gl.link_program(prog);
    gl.delete_shader(vs);
    gl.delete_shader(fs);

    GLint ok = 0;
    gl.get_program_iv(prog, kGlLinkStatus, &ok);
    if (!ok) {
        if (gl.get_program_log) {
            GLchar log_buf[512];
            GLsizei log_len = 0;
            gl.get_program_log(prog, static_cast<GLsizei>(sizeof(log_buf)), &log_len, log_buf);
            if (log_len > 0) {
                FSR1_LOGW("[LibreMobile] FSR1 program link error: %s", log_buf);
            }
        }
        gl.delete_program(prog);
        return 0;
    }
    return prog;
}

void drop_handles_locked() {
    g_fsr1.program = 0;
    g_fsr1.vao = 0;
    g_fsr1.copy_tex = 0;
    g_fsr1.tex_w = 0;
    g_fsr1.tex_h = 0;
    g_fsr1.loc_tex = -1;
    g_fsr1.loc_texel = -1;
    g_fsr1.loc_sharpness = -1;
    g_fsr1.initialized = false;
    g_fsr1.procs_resolved = false;
}

void set_cap(const Fsr1Procs& gl, GLenum cap, GLboolean want) {
    if (want) {
        if (gl.enable) gl.enable(cap);
    } else {
        if (gl.disable) gl.disable(cap);
    }
}

} // namespace

Fsr1Config fsr1_read_config_from_env() {
    Fsr1Config cfg{};
    cfg.sharpness = 0.25f;
    cfg.scale_percent = 100;

    const char* scale_env = getenv("LIBREMOBILE_SCALE_PERCENT");
    if (scale_env && scale_env[0] != '\0') {
        int parsed = atoi(scale_env);
        if (parsed >= 10 && parsed <= 200) {
            cfg.scale_percent = parsed;
        }
    }

    const char* sharp_env = getenv("LIBREMOBILE_FSR1_SHARPNESS");
    if (sharp_env && sharp_env[0] != '\0') {
        char* endptr = nullptr;
        float parsed = strtof(sharp_env, &endptr);
        if (endptr != sharp_env && isfinite(parsed)) {
            if (parsed < 0.0f) parsed = 0.0f;
            if (parsed > 1.0f) parsed = 1.0f;
            cfg.sharpness = parsed;
        }
    }

    cfg.enabled = is_truthy(getenv("LIBREMOBILE_FSR1")) && (cfg.scale_percent < 95);
    return cfg;
}

void fsr1_reset_state() {
    pthread_mutex_lock(&g_fsr1_mutex);
    drop_handles_locked();
    g_fsr1.config_loaded = false;
    g_fsr1.permanently_disabled = false;
    g_fsr1.epoch = 0;
    g_fsr1.last_ctx = nullptr;
    pthread_mutex_unlock(&g_fsr1_mutex);
}

void fsr1_run_before_swap(int surface_w,
                          int surface_h,
                          uint32_t gl_epoch,
                          void* current_ctx,
                          bool is_desktop_gl,
                          Fsr1ResolveProc resolve_proc) {
    if (!resolve_proc) return;

    pthread_mutex_lock(&g_fsr1_mutex);
    if (!g_fsr1.config_loaded) {
        g_fsr1.config = fsr1_read_config_from_env();
        g_fsr1.config_loaded = true;
    }
    if (!g_fsr1.config.enabled || g_fsr1.permanently_disabled) {
        pthread_mutex_unlock(&g_fsr1_mutex);
        return;
    }

    if (g_fsr1.epoch != gl_epoch || (current_ctx && g_fsr1.last_ctx != current_ctx)) {
        drop_handles_locked();
        g_fsr1.epoch = gl_epoch;
        g_fsr1.last_ctx = current_ctx;
    }

    if (!g_fsr1.procs_resolved) {
        if (!resolve_procs(resolve_proc, &g_fsr1.gl)) {
            FSR1_LOGW("[LibreMobile] FSR1 missing required GL entrypoints; falling back to bilinear scaling");
            g_fsr1.permanently_disabled = true;
            pthread_mutex_unlock(&g_fsr1_mutex);
            return;
        }
        g_fsr1.procs_resolved = true;
    }

    const Fsr1Procs& gl = g_fsr1.gl;

    GLint draw_fbo = 0;
    gl.get_integer_v(kGlDrawFramebufferBinding, &draw_fbo);
    if (draw_fbo != 0) {
        pthread_mutex_unlock(&g_fsr1_mutex);
        return;
    }

    GLint prev_vp[4] = {0, 0, 0, 0};
    gl.get_integer_v(kGlViewport, prev_vp);

    GLsizei w = (surface_w >= 16) ? surface_w : prev_vp[2];
    GLsizei h = (surface_h >= 16) ? surface_h : prev_vp[3];
    if (w < 16 || h < 16 || w > 8192 || h > 8192) {
        pthread_mutex_unlock(&g_fsr1_mutex);
        return;
    }

    if (!g_fsr1.initialized) {
        GLuint prog = build_program(gl, is_desktop_gl);
        if (!prog) {
            prog = build_program(gl, !is_desktop_gl);
        }
        if (!prog) {
            FSR1_LOGW("[LibreMobile] FSR1 shader compile/link failed; falling back to bilinear scaling");
            g_fsr1.permanently_disabled = true;
            pthread_mutex_unlock(&g_fsr1_mutex);
            return;
        }
        g_fsr1.program = prog;
        g_fsr1.loc_tex = gl.get_uniform_loc(prog, "uTex");
        g_fsr1.loc_texel = gl.get_uniform_loc(prog, "uTexelSize");
        g_fsr1.loc_sharpness = gl.get_uniform_loc(prog, "uSharpness");
        if (gl.gen_vaos) {
            gl.gen_vaos(1, &g_fsr1.vao);
        }
        gl.gen_textures(1, &g_fsr1.copy_tex);
        if (!g_fsr1.copy_tex) {
            FSR1_LOGW("[LibreMobile] FSR1 failed to allocate texture; falling back to bilinear scaling");
            gl.delete_program(g_fsr1.program);
            if (g_fsr1.vao && gl.delete_vaos) gl.delete_vaos(1, &g_fsr1.vao);
            drop_handles_locked();
            g_fsr1.permanently_disabled = true;
            pthread_mutex_unlock(&g_fsr1_mutex);
            return;
        }
        g_fsr1.initialized = true;
        FSR1_LOGI("[LibreMobile] FSR1 FP16 fragment pass initialized (sharpness=%.2f, scale=%d%%)",
                  g_fsr1.config.sharpness, g_fsr1.config.scale_percent);
    }

    // Save GL state that this pass modifies so game/mod state stays untouched
    GLint prev_read_fbo = 0;
    GLint prev_prog = 0;
    GLint prev_vao = 0;
    GLint prev_active_tex = static_cast<GLint>(kGlTexture0);
    GLint prev_tex2d = 0;
    GLint prev_sampler = 0;
    GLboolean prev_color_mask[4] = { kGlTrue, kGlTrue, kGlTrue, kGlTrue };
    GLboolean prev_depth_mask = kGlTrue;

    gl.get_integer_v(kGlReadFramebufferBinding, &prev_read_fbo);
    gl.get_integer_v(kGlCurrentProgram, &prev_prog);
    gl.get_integer_v(kGlVertexArrayBinding, &prev_vao);
    gl.get_integer_v(kGlActiveTexture, &prev_active_tex);
    gl.active_texture(kGlTexture0);
    gl.get_integer_v(kGlTextureBinding2d, &prev_tex2d);
    if (gl.bind_sampler) {
        gl.get_integer_v(kGlSamplerBinding, &prev_sampler);
    }
    if (gl.get_boolean_v) {
        gl.get_boolean_v(kGlColorWritemask, prev_color_mask);
        gl.get_boolean_v(kGlDepthWritemask, &prev_depth_mask);
    }
    GLboolean prev_blend = gl.is_enabled ? gl.is_enabled(kGlBlend) : kGlFalse;
    GLboolean prev_cull = gl.is_enabled ? gl.is_enabled(kGlCullFace) : kGlFalse;
    GLboolean prev_depth = gl.is_enabled ? gl.is_enabled(kGlDepthTest) : kGlFalse;
    GLboolean prev_scissor = gl.is_enabled ? gl.is_enabled(kGlScissorTest) : kGlFalse;
    GLboolean prev_stencil = gl.is_enabled ? gl.is_enabled(kGlStencilTest) : kGlFalse;
    GLboolean prev_dither = gl.is_enabled ? gl.is_enabled(kGlDither) : kGlFalse;
    GLboolean prev_srgb = (is_desktop_gl && gl.is_enabled) ? gl.is_enabled(kGlFramebufferSrgb) : kGlFalse;

    if (gl.bind_fbo) {
        gl.bind_fbo(kGlReadFramebuffer, 0);
        gl.bind_fbo(kGlDrawFramebuffer, 0);
    }
    gl.bind_texture(kGlTexture2d, g_fsr1.copy_tex);
    if (gl.bind_sampler) gl.bind_sampler(0, 0);

    if (g_fsr1.tex_w != w || g_fsr1.tex_h != h) {
        GLint prev_unpack_pbo = 0;
        if (gl.bind_buffer) {
            gl.get_integer_v(kGlPixelUnpackBufferBinding, &prev_unpack_pbo);
            if (prev_unpack_pbo != 0) gl.bind_buffer(kGlPixelUnpackBuffer, 0);
        }
        gl.tex_param_i(kGlTexture2d, kGlTextureMinFilter, static_cast<GLint>(kGlLinear));
        gl.tex_param_i(kGlTexture2d, kGlTextureMagFilter, static_cast<GLint>(kGlLinear));
        gl.tex_param_i(kGlTexture2d, kGlTextureWrapS, static_cast<GLint>(kGlClampToEdge));
        gl.tex_param_i(kGlTexture2d, kGlTextureWrapT, static_cast<GLint>(kGlClampToEdge));
        gl.tex_image_2d(kGlTexture2d, 0, static_cast<GLint>(kGlRgba8), w, h, 0, kGlRgba, kGlUnsignedByte, nullptr);
        if (gl.bind_buffer && prev_unpack_pbo != 0) {
            gl.bind_buffer(kGlPixelUnpackBuffer, static_cast<GLuint>(prev_unpack_pbo));
        }
        g_fsr1.tex_w = w;
        g_fsr1.tex_h = h;
    }

    gl.copy_tex_sub_image_2d(kGlTexture2d, 0, 0, 0, 0, 0, w, h);

    if (gl.disable) {
        gl.disable(kGlBlend);
        gl.disable(kGlCullFace);
        gl.disable(kGlDepthTest);
        gl.disable(kGlScissorTest);
        gl.disable(kGlStencilTest);
        gl.disable(kGlDither);
        if (is_desktop_gl && prev_srgb) gl.disable(kGlFramebufferSrgb);
    }
    if (gl.color_mask) gl.color_mask(kGlTrue, kGlTrue, kGlTrue, kGlTrue);
    if (gl.depth_mask) gl.depth_mask(kGlFalse);
    gl.viewport(0, 0, w, h);

    gl.use_program(g_fsr1.program);
    if (g_fsr1.loc_tex >= 0) gl.uniform1i(g_fsr1.loc_tex, 0);
    if (g_fsr1.loc_texel >= 0) gl.uniform2f(g_fsr1.loc_texel, 1.0f / static_cast<float>(w), 1.0f / static_cast<float>(h));
    if (g_fsr1.loc_sharpness >= 0) gl.uniform1f(g_fsr1.loc_sharpness, g_fsr1.config.sharpness);

    if (gl.bind_vao && g_fsr1.vao) gl.bind_vao(g_fsr1.vao);
    gl.draw_arrays(kGlTriangles, 0, 3);

    // Restore caller GL state
    if (gl.bind_vao) gl.bind_vao(static_cast<GLuint>(prev_vao));
    gl.use_program(static_cast<GLuint>(prev_prog));
    if (gl.bind_sampler) gl.bind_sampler(0, static_cast<GLuint>(prev_sampler));
    gl.bind_texture(kGlTexture2d, static_cast<GLuint>(prev_tex2d));
    gl.active_texture(static_cast<GLenum>(prev_active_tex));
    if (gl.bind_fbo) {
        gl.bind_fbo(kGlReadFramebuffer, static_cast<GLuint>(prev_read_fbo));
        gl.bind_fbo(kGlDrawFramebuffer, static_cast<GLuint>(draw_fbo));
    }
    gl.viewport(prev_vp[0], prev_vp[1], prev_vp[2], prev_vp[3]);
    if (gl.color_mask) gl.color_mask(prev_color_mask[0], prev_color_mask[1], prev_color_mask[2], prev_color_mask[3]);
    if (gl.depth_mask) gl.depth_mask(prev_depth_mask);
    set_cap(gl, kGlBlend, prev_blend);
    set_cap(gl, kGlCullFace, prev_cull);
    set_cap(gl, kGlDepthTest, prev_depth);
    set_cap(gl, kGlScissorTest, prev_scissor);
    set_cap(gl, kGlStencilTest, prev_stencil);
    set_cap(gl, kGlDither, prev_dither);
    if (is_desktop_gl) set_cap(gl, kGlFramebufferSrgb, prev_srgb);

    pthread_mutex_unlock(&g_fsr1_mutex);
}

} // namespace libre
