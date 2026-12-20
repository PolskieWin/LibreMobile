#pragma once

#include <stddef.h>
#include <stdint.h>

namespace libre {

struct PatchedShader {
    char* data;
    int length;
    int pool_idx; /* >= 0 for static pool cell, -1 for heap malloc */
};

/*
 * Lightweight single-pass GLSL rewriter guarded by CAP_AUTO_GLSL_PRECISION.
 * Returns true if the shader was rewritten into `out` (caller MUST pass `out`
 * to the real glShaderSource and then call release_patched_shader(&out)).
 * Returns false if unchanged (repeated clean shaders hit an O(1) FNV-1a cache).
 */
bool maybe_patch_glsl_source(
    int count,
    const char* const* strings,
    const int* lengths,
    bool is_fragment,
    bool is_mali,
    bool force_core_330,
    PatchedShader* out);

void release_patched_shader(PatchedShader* patched);

} // namespace libre
