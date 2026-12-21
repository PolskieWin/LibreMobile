#include "glsl_patcher.h"

#include <atomic>
#include <ctype.h>
#include <stdlib.h>
#include <string.h>

namespace libre {

namespace {

constexpr size_t kSkipCacheSlots = 256;
constexpr size_t kCellCount = 4;
constexpr size_t kCellSize = 65536;
constexpr size_t kMaxHoistedExts = 64;

std::atomic<uint64_t> g_skip_cache[kSkipCacheSlots];
char g_cell_pool[kCellCount][kCellSize];
std::atomic<uint8_t> g_cell_busy[kCellCount];

struct Span {
    size_t start;
    size_t len;
};

char* acquire_cell(size_t needed, int* out_idx) {
    if (needed <= kCellSize) {
        for (size_t i = 0; i < kCellCount; ++i) {
            uint8_t expected = 0;
            if (g_cell_busy[i].compare_exchange_strong(
                    expected, 1, std::memory_order_acq_rel, std::memory_order_relaxed)) {
                *out_idx = static_cast<int>(i);
                return g_cell_pool[i];
            }
        }
    }
    char* heap = static_cast<char*>(malloc(needed));
    *out_idx = -1;
    return heap;
}

void release_cell(char* ptr, int pool_idx) {
    if (!ptr) return;
    if (pool_idx >= 0 && static_cast<size_t>(pool_idx) < kCellCount) {
        g_cell_busy[pool_idx].store(0, std::memory_order_release);
    } else {
        free(ptr);
    }
}

uint64_t fnv1a_update(uint64_t h, const void* data, size_t len) {
    const unsigned char* p = static_cast<const unsigned char*>(data);
    for (size_t i = 0; i < len; ++i) {
        h ^= static_cast<uint64_t>(p[i]);
        h *= 1099511628211ULL;
    }
    return h;
}

inline bool is_space(char c) {
    return c == ' ' || c == '\t' || c == '\r';
}

inline bool is_ident_char(char c) {
    return isalnum(static_cast<unsigned char>(c)) || c == '_';
}

bool match_word(const char* p, const char* end, const char* word) {
    size_t wlen = strlen(word);
    if (static_cast<size_t>(end - p) < wlen) return false;
    if (memcmp(p, word, wlen) != 0) return false;
    if (static_cast<size_t>(end - p) > wlen && is_ident_char(p[wlen])) return false;
    return true;
}

bool line_is_extension_directive(const char* line, size_t len) {
    const char* p = line;
    const char* end = line + len;
    while (p < end && is_space(*p)) ++p;
    if (p >= end || *p != '#') return false;
    ++p;
    while (p < end && is_space(*p)) ++p;
    if (!match_word(p, end, "extension")) return false;
    // Confirm directive ends with enable|require|warn|disable
    const char* colon = static_cast<const char*>(memchr(p, ':', static_cast<size_t>(end - p)));
    if (!colon) return false;
    const char* b = colon + 1;
    while (b < end && is_space(*b)) ++b;
    return match_word(b, end, "enable") ||
           match_word(b, end, "require") ||
           match_word(b, end, "warn") ||
           match_word(b, end, "disable");
}

bool parse_version_line(const char* line, size_t len, int* out_ver, bool* out_is_es, bool* out_has_profile) {
    const char* p = line;
    const char* end = line + len;
    while (p < end && is_space(*p)) ++p;
    if (p >= end || *p != '#') return false;
    ++p;
    while (p < end && is_space(*p)) ++p;
    if (!match_word(p, end, "version")) return false;
    p += 7;
    while (p < end && is_space(*p)) ++p;
    if (p >= end || !isdigit(static_cast<unsigned char>(*p))) return false;
    int ver = 0;
    while (p < end && isdigit(static_cast<unsigned char>(*p))) {
        ver = ver * 10 + (*p - '0');
        ++p;
    }
    while (p < end && is_space(*p)) ++p;
    bool is_es = false;
    bool has_profile = false;
    if (match_word(p, end, "es")) {
        is_es = true;
        has_profile = true;
    } else if (match_word(p, end, "core") || match_word(p, end, "compatibility")) {
        has_profile = true;
    } else if (ver == 100) {
        is_es = true;
    }
    *out_ver = ver;
    *out_is_es = is_es;
    *out_has_profile = has_profile;
    return true;
}

void detect_precision_decl(const char* line, size_t len, bool* has_float, bool* has_int) {
    const char* p = line;
    const char* end = line + len;
    while (p < end && is_space(*p)) ++p;
    if (!match_word(p, end, "precision")) return;
    p += 9;
    while (p < end && is_space(*p)) ++p;
    if (match_word(p, end, "lowp")) p += 4;
    else if (match_word(p, end, "mediump")) p += 7;
    else if (match_word(p, end, "highp")) p += 5;
    else return;
    while (p < end && is_space(*p)) ++p;
    if (match_word(p, end, "float")) *has_float = true;
    else if (match_word(p, end, "int")) *has_int = true;
}

bool span_contains(const Span* spans, size_t count, size_t line_start) {
    for (size_t i = 0; i < count; ++i) {
        if (spans[i].start == line_start) return true;
    }
    return false;
}

} // namespace

bool maybe_patch_glsl_source(
    int count,
    const char* const* strings,
    const int* lengths,
    bool is_fragment,
    bool is_mali,
    bool force_core_330,
    PatchedShader* out) {
    if (!out || count <= 0 || !strings) return false;
    out->data = nullptr;
    out->length = 0;
    out->pool_idx = -1;

    uint64_t hash = 14695981039346656037ULL;
    uint8_t flags_byte = static_cast<uint8_t>((is_fragment ? 1 : 0) | (is_mali ? 2 : 0) | (force_core_330 ? 4 : 0));
    hash = fnv1a_update(hash, &flags_byte, 1);

    size_t total_len = 0;
    for (int i = 0; i < count; ++i) {
        const char* s = strings[i];
        if (!s) continue;
        size_t slen = (lengths && lengths[i] >= 0) ? static_cast<size_t>(lengths[i]) : strlen(s);
        hash = fnv1a_update(hash, s, slen);
        if (total_len > SIZE_MAX - slen) return false;
        total_len += slen;
    }
    if (total_len == 0) return false;

    const size_t slot = static_cast<size_t>(hash) & (kSkipCacheSlots - 1);
    if (g_skip_cache[slot].load(std::memory_order_relaxed) == hash && hash != 0) {
        return false;
    }

    // Flatten input into a pool cell (or malloc if oversized) for single-pass line scanning
    int in_idx = -1;
    char* input = acquire_cell(total_len + 1, &in_idx);
    if (!input) return false;

    size_t pos = 0;
    for (int i = 0; i < count; ++i) {
        const char* s = strings[i];
        if (!s) continue;
        size_t slen = (lengths && lengths[i] >= 0) ? static_cast<size_t>(lengths[i]) : strlen(s);
        if (slen > 0) {
            memcpy(input + pos, s, slen);
            pos += slen;
        }
    }
    input[pos] = '\0';

    bool has_version = false;
    size_t ver_start = 0;
    size_t ver_end = 0;
    int glsl_ver = 0;
    bool targets_es = false;
    bool has_profile = false;
    bool rewrite_version = false;

    bool seen_code = false;
    bool in_block_comment = false;
    int pp_if_depth = 0;
    bool has_float_prec = false;
    bool has_int_prec = false;

    Span hoisted[kMaxHoistedExts];
    size_t hoisted_count = 0;
    size_t hoisted_bytes = 0;

    size_t offset = 0;
    while (offset < pos) {
        size_t line_start = offset;
        const char* nl = static_cast<const char*>(memchr(input + offset, '\n', pos - offset));
        size_t line_end = nl ? static_cast<size_t>(nl - input) + 1 : pos;
        size_t line_len = nl ? static_cast<size_t>(nl - (input + offset)) : (pos - offset);
        const char* line = input + line_start;

        // Track multi-line block comments safely and record the first non-comment code column
        bool starts_in_comment = in_block_comment;
        size_t ci = 0;
        bool has_non_comment_code = false;
        size_t first_code_col = 0;
        while (ci < line_len) {
            if (in_block_comment) {
                if (ci + 1 < line_len && line[ci] == '*' && line[ci + 1] == '/') {
                    in_block_comment = false;
                    ci += 2;
                } else {
                    ++ci;
                }
            } else if (ci + 1 < line_len && line[ci] == '/' && line[ci + 1] == '/') {
                break;
            } else if (ci + 1 < line_len && line[ci] == '/' && line[ci + 1] == '*') {
                in_block_comment = true;
                ci += 2;
            } else {
                if (!is_space(line[ci])) {
                    if (!has_non_comment_code) {
                        first_code_col = ci;
                        has_non_comment_code = true;
                    }
                }
                ++ci;
            }
        }

        if (has_non_comment_code) {
            const char* code = line + first_code_col;
            size_t code_len = line_len - first_code_col;
            bool whole_line_directive = (!starts_in_comment && first_code_col == 0);

            if (*code == '#') {
                const char* dp = code + 1;
                const char* dend = code + code_len;
                while (dp < dend && is_space(*dp)) ++dp;

                if (match_word(dp, dend, "if") ||
                    match_word(dp, dend, "ifdef") ||
                    match_word(dp, dend, "ifndef")) {
                    ++pp_if_depth;
                } else if (match_word(dp, dend, "endif")) {
                    if (pp_if_depth > 0) --pp_if_depth;
                } else if (!has_version && whole_line_directive &&
                           parse_version_line(code, code_len, &glsl_ver, &targets_es, &has_profile)) {
                    has_version = true;
                    ver_start = line_start;
                    ver_end = line_end;
                    if (force_core_330 && is_mali && !targets_es &&
                        (glsl_ver == 150 || (glsl_ver == 330 && !has_profile))) {
                        rewrite_version = true;
                    }
                } else if (whole_line_directive && pp_if_depth == 0 &&
                           line_is_extension_directive(code, code_len)) {
                    if (seen_code && hoisted_count < kMaxHoistedExts) {
                        hoisted[hoisted_count++] = {line_start, line_end - line_start};
                        hoisted_bytes += (line_end - line_start) + 1;
                    }
                }
            } else {
                seen_code = true;
                if (is_fragment) {
                    detect_precision_decl(code, code_len, &has_float_prec, &has_int_prec);
                }
            }
        }
        offset = line_end;
    }

    const bool inject_es_prec = is_fragment && targets_es && (!has_float_prec || !has_int_prec);
    const bool needs_rewrite = rewrite_version || hoisted_count > 0 || inject_es_prec;

    if (!needs_rewrite) {
        release_cell(input, in_idx);
        if (hash != 0) {
            g_skip_cache[slot].store(hash, std::memory_order_relaxed);
        }
        return false;
    }

    static const char kVer330Core[] = "#version 330 core\n";
    static const char kPrecFloat[] = "precision highp float;\n";
    static const char kPrecInt[] = "precision mediump int;\n";

    size_t extra = hoisted_bytes + sizeof(kVer330Core) + sizeof(kPrecFloat) + sizeof(kPrecInt) + 16;
    int out_idx = -1;
    char* output = acquire_cell(pos + extra + 1, &out_idx);
    if (!output) {
        release_cell(input, in_idx);
        return false;
    }

    size_t w = 0;
    auto emit_bytes = [&](const char* src, size_t n) {
        if (n == 0) return;
        memcpy(output + w, src, n);
        w += n;
    };

    auto emit_header_insertions = [&]() {
        for (size_t i = 0; i < hoisted_count; ++i) {
            emit_bytes(input + hoisted[i].start, hoisted[i].len);
            if (hoisted[i].len == 0 || input[hoisted[i].start + hoisted[i].len - 1] != '\n') {
                output[w++] = '\n';
            }
        }
        if (inject_es_prec) {
            if (!has_float_prec) emit_bytes(kPrecFloat, sizeof(kPrecFloat) - 1);
            if (!has_int_prec) emit_bytes(kPrecInt, sizeof(kPrecInt) - 1);
        }
    };

    bool inserted = false;
    if (!has_version) {
        emit_header_insertions();
        inserted = true;
    }

    offset = 0;
    while (offset < pos) {
        size_t line_start = offset;
        const char* nl = static_cast<const char*>(memchr(input + offset, '\n', pos - offset));
        size_t line_end = nl ? static_cast<size_t>(nl - input) + 1 : pos;
        size_t span_len = line_end - line_start;

        if (has_version && line_start == ver_start && line_end == ver_end) {
            if (rewrite_version) {
                emit_bytes(kVer330Core, sizeof(kVer330Core) - 1);
            } else {
                emit_bytes(input + line_start, span_len);
                if (span_len == 0 || input[line_end - 1] != '\n') {
                    output[w++] = '\n';
                }
            }
            if (!inserted) {
                emit_header_insertions();
                inserted = true;
            }
        } else if (hoisted_count > 0 && span_contains(hoisted, hoisted_count, line_start)) {
            // Preserve approximate line numbers for shader compile diagnostics
            output[w++] = '\n';
        } else {
            emit_bytes(input + line_start, span_len);
        }
        offset = line_end;
    }
    output[w] = '\0';

    release_cell(input, in_idx);
    out->data = output;
    out->length = static_cast<int>(w);
    out->pool_idx = out_idx;
    return true;
}

void release_patched_shader(PatchedShader* patched) {
    if (!patched || !patched->data) return;
    release_cell(patched->data, patched->pool_idx);
    patched->data = nullptr;
    patched->length = 0;
    patched->pool_idx = -1;
}

} // namespace libre
