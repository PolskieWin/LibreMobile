#include "libremobile_internal.h"

#include <ctype.h>
#include <dirent.h>
#include <limits.h>
#include <pthread.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <sys/stat.h>
#include <unistd.h>
#include <zlib.h>

LIBRE_EXPORT uint32_t active_perf_mods = LIBRE_MOD_NONE;

namespace libre {

namespace {

pthread_mutex_t g_scan_mutex = PTHREAD_MUTEX_INITIALIZER;
char g_last_scanned_dir[PATH_MAX] = {0};
bool g_has_scanned = false;

constexpr size_t kMaxManifestCompBytes = 1024u * 1024u;
constexpr size_t kMaxManifestOutBytes = 512u * 1024u;

uint16_t read_le16(const uint8_t* p) {
    return static_cast<uint16_t>(p[0]) | (static_cast<uint16_t>(p[1]) << 8);
}

uint32_t read_le32(const uint8_t* p) {
    return static_cast<uint32_t>(p[0]) |
           (static_cast<uint32_t>(p[1]) << 8) |
           (static_cast<uint32_t>(p[2]) << 16) |
           (static_cast<uint32_t>(p[3]) << 24);
}

bool is_existing_dir(const char* path) {
    if (!path || path[0] == '\0') return false;
    struct stat st{};
    if (stat(path, &st) != 0) return false;
    return S_ISDIR(st.st_mode);
}

bool is_existing_regular_file(const char* path) {
    if (!path || path[0] == '\0') return false;
    struct stat st{};
    if (stat(path, &st) != 0) return false;
    return S_ISREG(st.st_mode);
}

bool join_path_if_dir(const char* base, const char* sub, char* out, size_t out_cap) {
    if (!base || base[0] == '\0' || !sub || !out || out_cap == 0) return false;
    int written = snprintf(out, out_cap, "%s/%s", base, sub);
    if (written <= 0 || static_cast<size_t>(written) >= out_cap) return false;
    return is_existing_dir(out);
}

bool resolve_mods_directory(const char* explicit_dir, char* out, size_t out_cap) {
    if (!out || out_cap == 0) return false;
    out[0] = '\0';

    if (explicit_dir && explicit_dir[0] != '\0') {
        if (join_path_if_dir(explicit_dir, "mods", out, out_cap)) return true;
        if (join_path_if_dir(explicit_dir, ".minecraft/mods", out, out_cap)) return true;
        if (is_existing_dir(explicit_dir)) {
            snprintf(out, out_cap, "%s", explicit_dir);
            return true;
        }
        return false;
    }

    static const char* const kDirectModsEnvVars[] = {
        "LIBRE_MODS_DIR",
        "MODS_DIR"
    };
    for (const char* key : kDirectModsEnvVars) {
        const char* val = getenv(key);
        if (is_existing_dir(val)) {
            snprintf(out, out_cap, "%s", val);
            return true;
        }
    }

    static const char* const kProfileEnvVars[] = {
        "LIBRE_PROFILE_DIR",
        "LIBRE_GAME_DIR",
        "POJAV_GAME_DIR",
        "MINECRAFT_DIR",
        "GAME_DIR"
    };
    for (const char* key : kProfileEnvVars) {
        const char* val = getenv(key);
        if (!val || val[0] == '\0') continue;
        if (join_path_if_dir(val, "mods", out, out_cap)) return true;
        if (join_path_if_dir(val, ".minecraft/mods", out, out_cap)) return true;
    }

    char cwd[PATH_MAX];
    if (getcwd(cwd, sizeof(cwd)) != nullptr) {
        if (join_path_if_dir(cwd, "mods", out, out_cap)) return true;
        if (join_path_if_dir(cwd, ".minecraft/mods", out, out_cap)) return true;
    }

    const char* home = getenv("HOME");
    if (home && home[0] != '\0') {
        if (join_path_if_dir(home, "mods", out, out_cap)) return true;
        if (join_path_if_dir(home, ".minecraft/mods", out, out_cap)) return true;
    }

    return false;
}

uint32_t mod_id_to_flag(const char* mod_id) {
    if (!mod_id || mod_id[0] == '\0') return LIBRE_MOD_NONE;
    if (strcasecmp(mod_id, "vulkanmod") == 0 || strcasecmp(mod_id, "vulkan-mod") == 0) {
        return MOD_VULKANMOD;
    }
    if (strcasecmp(mod_id, "sodium") == 0 || strcasecmp(mod_id, "embeddium") == 0) {
        return MOD_SODIUM;
    }
    if (strcasecmp(mod_id, "lithium") == 0) {
        return MOD_LITHIUM;
    }
    if (strcasecmp(mod_id, "ferritecore") == 0 || strcasecmp(mod_id, "ferrite-core") == 0) {
        return MOD_FERRITECORE;
    }
    if (strcasecmp(mod_id, "immediatelyfast") == 0 || strcasecmp(mod_id, "immediately-fast") == 0) {
        return MOD_IMMEDIATELYFAST;
    }
    if (strcasecmp(mod_id, "iris") == 0 || strcasecmp(mod_id, "oculus") == 0) {
        return MOD_IRIS;
    }
    if (strcasecmp(mod_id, "c2me") == 0 ||
        strncasecmp(mod_id, "c2me-", 5) == 0 ||
        strncasecmp(mod_id, "c2me_", 5) == 0) {
        return MOD_C2ME;
    }
    if (strcasecmp(mod_id, "entityculling") == 0 ||
        strcasecmp(mod_id, "entity-culling") == 0 ||
        strcasecmp(mod_id, "entity_culling") == 0 ||
        strcasecmp(mod_id, "moreculling") == 0 ||
        strcasecmp(mod_id, "more-culling") == 0) {
        return MOD_ENTITYCULLING;
    }
    if (strcasecmp(mod_id, "modernfix") == 0 ||
        strcasecmp(mod_id, "modern-fix") == 0 ||
        strcasecmp(mod_id, "modern_fix") == 0) {
        return MOD_MODERNFIX;
    }
    if (strcasecmp(mod_id, "flashback") == 0 ||
        strcasecmp(mod_id, "replaymod") == 0 ||
        strcasecmp(mod_id, "replay-mod") == 0) {
        return MOD_FLASHBACK;
    }
    if (strcasecmp(mod_id, "voxy") == 0 ||
        strcasecmp(mod_id, "distanthorizons") == 0 ||
        strcasecmp(mod_id, "distant-horizons") == 0 ||
        strcasecmp(mod_id, "distant_horizons") == 0) {
        return MOD_VOXY;
    }
    if (strcasecmp(mod_id, "skinlayers3d") == 0 ||
        strcasecmp(mod_id, "3dskinlayers") == 0 ||
        strcasecmp(mod_id, "skinlayers-3d") == 0 ||
        strcasecmp(mod_id, "3d-skin-layers") == 0) {
        return MOD_SKINLAYERS3D;
    }
    if (strcasecmp(mod_id, "e4mc") == 0 ||
        strcasecmp(mod_id, "e4mc_minecraft") == 0 ||
        strcasecmp(mod_id, "e4mc-minecraft") == 0) {
        return MOD_E4MC;
    }
    return LIBRE_MOD_NONE;
}

bool match_filename_stem(const char* fname, const char* stem) {
    size_t stem_len = strlen(stem);
    if (strncasecmp(fname, stem, stem_len) != 0) return false;
    char next = fname[stem_len];
    if (next == '\0') return true;
    if (strcasecmp(fname + stem_len, ".jar") == 0) return true;
    if (next != '-' && next != '_' && next != '+') return false;

    const char* rest = fname + stem_len + 1;
    if (isdigit(static_cast<unsigned char>(rest[0]))) return true;
    if (strncasecmp(rest, "fabric", 6) == 0 ||
        strncasecmp(rest, "neoforge", 8) == 0 ||
        strncasecmp(rest, "forge", 5) == 0 ||
        strncasecmp(rest, "quilt", 5) == 0 ||
        strncasecmp(rest, "mc", 2) == 0 ||
        strncasecmp(rest, "v", 1) == 0) {
        return true;
    }
    return false;
}

uint32_t detect_from_manifestless_filename(const char* filename) {
    if (!filename || filename[0] == '\0') return LIBRE_MOD_NONE;
    if (match_filename_stem(filename, "vulkanmod") || match_filename_stem(filename, "vulkan-mod")) {
        return MOD_VULKANMOD;
    }
    if (match_filename_stem(filename, "sodium") || match_filename_stem(filename, "embeddium")) {
        return MOD_SODIUM;
    }
    if (match_filename_stem(filename, "lithium")) {
        return MOD_LITHIUM;
    }
    if (match_filename_stem(filename, "ferritecore") || match_filename_stem(filename, "ferrite-core")) {
        return MOD_FERRITECORE;
    }
    if (match_filename_stem(filename, "immediatelyfast") || match_filename_stem(filename, "immediately-fast")) {
        return MOD_IMMEDIATELYFAST;
    }
    if (match_filename_stem(filename, "iris") || match_filename_stem(filename, "oculus")) {
        return MOD_IRIS;
    }
    if (match_filename_stem(filename, "c2me") || strncasecmp(filename, "c2me-", 5) == 0) {
        return MOD_C2ME;
    }
    if (match_filename_stem(filename, "entityculling") ||
        match_filename_stem(filename, "entity-culling") ||
        match_filename_stem(filename, "moreculling") ||
        match_filename_stem(filename, "more-culling")) {
        return MOD_ENTITYCULLING;
    }
    if (match_filename_stem(filename, "modernfix") || match_filename_stem(filename, "modern-fix")) {
        return MOD_MODERNFIX;
    }
    if (match_filename_stem(filename, "flashback") ||
        match_filename_stem(filename, "replaymod") ||
        match_filename_stem(filename, "replay-mod")) {
        return MOD_FLASHBACK;
    }
    if (match_filename_stem(filename, "voxy") ||
        match_filename_stem(filename, "distanthorizons") ||
        match_filename_stem(filename, "distant-horizons") ||
        match_filename_stem(filename, "DistantHorizons")) {
        return MOD_VOXY;
    }
    if (match_filename_stem(filename, "skinlayers3d") ||
        match_filename_stem(filename, "3dskinlayers") ||
        match_filename_stem(filename, "3d-skin-layers")) {
        return MOD_SKINLAYERS3D;
    }
    if (match_filename_stem(filename, "e4mc")) {
        return MOD_E4MC;
    }
    return LIBRE_MOD_NONE;
}

const char* parse_json_string_token(const char* p, char* out, size_t out_cap) {
    if (!p || *p != '\"') return p;
    ++p;
    size_t idx = 0;
    while (*p != '\0' && *p != '\"') {
        if (*p == '\\' && p[1] != '\0') {
            ++p;
            char escaped = *p;
            if (out && idx + 1 < out_cap) {
                switch (escaped) {
                    case 'n': out[idx++] = '\n'; break;
                    case 'r': out[idx++] = '\r'; break;
                    case 't': out[idx++] = '\t'; break;
                    default: out[idx++] = escaped; break;
                }
            }
            ++p;
            continue;
        }
        if (out && idx + 1 < out_cap) {
            out[idx++] = *p;
        }
        ++p;
    }
    if (out && out_cap > 0) {
        out[idx] = '\0';
    }
    if (*p == '\"') ++p;
    return p;
}

const char* skip_ws(const char* p) {
    while (*p == ' ' || *p == '\t' || *p == '\r' || *p == '\n') ++p;
    return p;
}

bool extract_mod_id_from_json(const char* json, bool is_quilt, char* out_id, size_t out_cap) {
    if (!json || !out_id || out_cap == 0) return false;
    out_id[0] = '\0';

    int obj_depth = 0;
    int arr_depth = 0;
    bool expecting_key = false;
    bool in_quilt_loader = false;
    int quilt_loader_depth = -1;
    char key_buf[128];

    const char* p = json;
    while (*p != '\0') {
        p = skip_ws(p);
        if (*p == '\0') break;

        if (*p == '{') {
            ++obj_depth;
            expecting_key = true;
            ++p;
            continue;
        }
        if (*p == '}') {
            if (in_quilt_loader && obj_depth == quilt_loader_depth) {
                in_quilt_loader = false;
                quilt_loader_depth = -1;
            }
            if (obj_depth > 0) --obj_depth;
            expecting_key = false;
            ++p;
            continue;
        }
        if (*p == '[') {
            ++arr_depth;
            expecting_key = false;
            ++p;
            continue;
        }
        if (*p == ']') {
            if (arr_depth > 0) --arr_depth;
            expecting_key = false;
            ++p;
            continue;
        }
        if (*p == ',') {
            expecting_key = (arr_depth == 0 || obj_depth > 0);
            ++p;
            continue;
        }

        if (*p == '\"') {
            bool target_scope = (!is_quilt && obj_depth == 1 && arr_depth == 0) ||
                                (is_quilt && obj_depth == 1 && arr_depth == 0) ||
                                (is_quilt && in_quilt_loader && obj_depth == quilt_loader_depth && arr_depth == 0);
            if (expecting_key && target_scope) {
                p = parse_json_string_token(p, key_buf, sizeof(key_buf));
                p = skip_ws(p);
                expecting_key = false;
                if (*p == ':') {
                    ++p;
                    p = skip_ws(p);
                    if (!is_quilt && strcmp(key_buf, "id") == 0 && *p == '\"') {
                        parse_json_string_token(p, out_id, out_cap);
                        return out_id[0] != '\0';
                    }
                    if (is_quilt && obj_depth == 1 && strcmp(key_buf, "quilt_loader") == 0 && *p == '{') {
                        ++obj_depth;
                        in_quilt_loader = true;
                        quilt_loader_depth = obj_depth;
                        expecting_key = true;
                        ++p;
                        continue;
                    }
                    if (is_quilt && in_quilt_loader && strcmp(key_buf, "id") == 0 && *p == '\"') {
                        parse_json_string_token(p, out_id, out_cap);
                        return out_id[0] != '\0';
                    }
                }
                continue;
            }
            p = parse_json_string_token(p, nullptr, 0);
            expecting_key = false;
            continue;
        }

        expecting_key = false;
        ++p;
    }

    return false;
}

uint32_t extract_mod_flags_from_toml(const char* toml) {
    if (!toml) return LIBRE_MOD_NONE;

    uint32_t flags = LIBRE_MOD_NONE;
    char mod_id[128];
    bool in_mods = false;
    const char* p = toml;
    while (*p != '\0') {
        const char* line_start = p;
        while (*p != '\0' && *p != '\n') ++p;
        size_t line_len = static_cast<size_t>(p - line_start);
        if (*p == '\n') ++p;

        while (line_len > 0 && (*line_start == ' ' || *line_start == '\t' || *line_start == '\r')) {
            ++line_start;
            --line_len;
        }
        if (line_len == 0 || *line_start == '#') continue;

        if (strncmp(line_start, "[[mods]]", 8) == 0 || strncmp(line_start, "[mods]", 6) == 0) {
            in_mods = true;
            continue;
        }
        if (*line_start == '[') {
            in_mods = false;
            continue;
        }
        if (!in_mods) continue;

        const char* eq = static_cast<const char*>(memchr(line_start, '=', line_len));
        if (!eq) continue;

        const char* k_end = eq;
        while (k_end > line_start && (k_end[-1] == ' ' || k_end[-1] == '\t')) --k_end;
        size_t k_len = static_cast<size_t>(k_end - line_start);
        if (k_len != 5 || strncasecmp(line_start, "modId", 5) != 0) continue;

        const char* v_start = eq + 1;
        const char* v_end = line_start + line_len;
        while (v_start < v_end && (*v_start == ' ' || *v_start == '\t')) ++v_start;
        const char* comment = static_cast<const char*>(memchr(v_start, '#', static_cast<size_t>(v_end - v_start)));
        if (comment) v_end = comment;
        while (v_end > v_start && (v_end[-1] == ' ' || v_end[-1] == '\t' || v_end[-1] == '\r')) --v_end;
        if (v_end > v_start + 1 &&
            ((*v_start == '\"' && v_end[-1] == '\"') || (*v_start == '\'' && v_end[-1] == '\''))) {
            ++v_start;
            --v_end;
        }
        size_t v_len = static_cast<size_t>(v_end - v_start);
        if (v_len == 0) continue;
        size_t copy_len = v_len < sizeof(mod_id) - 1 ? v_len : sizeof(mod_id) - 1;
        memcpy(mod_id, v_start, copy_len);
        mod_id[copy_len] = '\0';
        flags |= mod_id_to_flag(mod_id);
    }

    return flags;
}

bool decompress_raw_deflate(const uint8_t* in_data, size_t in_size, char* out_buf, size_t out_cap) {
    if (!in_data || in_size == 0 || !out_buf || out_cap < 2) return false;

    z_stream strm{};
    strm.next_in = const_cast<Bytef*>(in_data);
    strm.avail_in = static_cast<uInt>(in_size);
    strm.next_out = reinterpret_cast<Bytef*>(out_buf);
    strm.avail_out = static_cast<uInt>(out_cap - 1);

    if (inflateInit2(&strm, -MAX_WBITS) != Z_OK) {
        return false;
    }

    int ret = inflate(&strm, Z_FINISH);
    size_t produced = static_cast<size_t>(strm.total_out);
    inflateEnd(&strm);

    if (ret != Z_STREAM_END && !(ret == Z_BUF_ERROR && produced > 0) && ret != Z_OK) {
        return false;
    }
    if (produced >= out_cap) produced = out_cap - 1;
    out_buf[produced] = '\0';
    return produced > 0;
}

bool read_zip_entry_payload(FILE* fp, uint32_t local_offset, uint16_t method, uint32_t comp_size,
                            char* out_buf, size_t out_cap) {
    if (!fp || !out_buf || out_cap < 2) return false;
    if (comp_size == 0 || comp_size > kMaxManifestCompBytes) return false;
    if (method != 0 && method != 8) return false;

    if (fseeko(fp, static_cast<off_t>(local_offset), SEEK_SET) != 0) return false;

    uint8_t lhdr[30];
    if (fread(lhdr, 1, sizeof(lhdr), fp) != sizeof(lhdr)) return false;
    if (lhdr[0] != 0x50 || lhdr[1] != 0x4B || lhdr[2] != 0x03 || lhdr[3] != 0x04) return false;

    uint16_t l_fname = read_le16(lhdr + 26);
    uint16_t l_extra = read_le16(lhdr + 28);
    if (fseeko(fp, static_cast<off_t>(l_fname) + static_cast<off_t>(l_extra), SEEK_CUR) != 0) {
        return false;
    }

    if (method == 0) {
        size_t to_read = comp_size < (out_cap - 1) ? static_cast<size_t>(comp_size) : (out_cap - 1);
        size_t got = fread(out_buf, 1, to_read, fp);
        out_buf[got] = '\0';
        return got > 0;
    }

    uint8_t* raw = static_cast<uint8_t*>(malloc(comp_size));
    if (!raw) return false;
    bool ok = false;
    if (fread(raw, 1, comp_size, fp) == comp_size) {
        ok = decompress_raw_deflate(raw, comp_size, out_buf, out_cap);
    }
    free(raw);
    return ok;
}

enum class ManifestKind {
    None = 0,
    FabricJson,
    QuiltJson,
    ModsToml
};

ManifestKind classify_manifest_entry(const char* name) {
    if (!name) return ManifestKind::None;
    if (strncmp(name, "./", 2) == 0) name += 2;
    if (strcmp(name, "fabric.mod.json") == 0) return ManifestKind::FabricJson;
    if (strcmp(name, "quilt.mod.json") == 0) return ManifestKind::QuiltJson;
    if (strcasecmp(name, "META-INF/neoforge.mods.toml") == 0 ||
        strcasecmp(name, "META-INF/mods.toml") == 0) {
        return ManifestKind::ModsToml;
    }
    return ManifestKind::None;
}

struct ManifestRecord {
    ManifestKind kind = ManifestKind::None;
    uint16_t method = 0;
    uint32_t comp_size = 0;
    uint32_t local_offset = 0;
};

uint32_t inspect_jar_mod_flags(const char* full_path, const char* filename, char* scratch, size_t scratch_cap) {
    FILE* fp = fopen(full_path, "rb");
    if (!fp) return LIBRE_MOD_NONE;

    if (fseeko(fp, 0, SEEK_END) != 0) {
        fclose(fp);
        return LIBRE_MOD_NONE;
    }
    off_t file_len = ftello(fp);
    if (file_len < 22) {
        fclose(fp);
        return detect_from_manifestless_filename(filename);
    }

    off_t search_len = file_len > 65557 ? 65557 : file_len;
    if (fseeko(fp, file_len - search_len, SEEK_SET) != 0) {
        fclose(fp);
        return LIBRE_MOD_NONE;
    }

    uint8_t* tail = static_cast<uint8_t*>(malloc(static_cast<size_t>(search_len)));
    if (!tail) {
        fclose(fp);
        return LIBRE_MOD_NONE;
    }
    if (fread(tail, 1, static_cast<size_t>(search_len), fp) != static_cast<size_t>(search_len)) {
        free(tail);
        fclose(fp);
        return LIBRE_MOD_NONE;
    }

    off_t eocd_pos = -1;
    for (off_t i = search_len - 22; i >= 0; --i) {
        if (tail[i] == 0x50 && tail[i + 1] == 0x4B && tail[i + 2] == 0x05 && tail[i + 3] == 0x06) {
            uint16_t comment_len = read_le16(tail + i + 20);
            if (i + 22 + static_cast<off_t>(comment_len) <= search_len) {
                eocd_pos = i;
                break;
            }
        }
    }

    if (eocd_pos < 0) {
        free(tail);
        fclose(fp);
        return detect_from_manifestless_filename(filename);
    }

    uint16_t total_entries = read_le16(tail + eocd_pos + 10);
    uint32_t cd_offset = read_le32(tail + eocd_pos + 16);
    free(tail);

    if (static_cast<off_t>(cd_offset) >= file_len || fseeko(fp, static_cast<off_t>(cd_offset), SEEK_SET) != 0) {
        fclose(fp);
        return detect_from_manifestless_filename(filename);
    }

    ManifestRecord chosen{};
    for (uint16_t i = 0; i < total_entries; ++i) {
        uint8_t chdr[46];
        if (fread(chdr, 1, sizeof(chdr), fp) != sizeof(chdr)) break;
        if (chdr[0] != 0x50 || chdr[1] != 0x4B || chdr[2] != 0x01 || chdr[3] != 0x02) break;

        uint16_t method = read_le16(chdr + 10);
        uint32_t comp_size = read_le32(chdr + 20);
        uint16_t fname_len = read_le16(chdr + 28);
        uint16_t extra_len = read_le16(chdr + 30);
        uint16_t comment_len = read_le16(chdr + 32);
        uint32_t local_offset = read_le32(chdr + 42);

        char entry_name[256];
        size_t read_len = fname_len < sizeof(entry_name) - 1 ? fname_len : sizeof(entry_name) - 1;
        if (read_len > 0 && fread(entry_name, 1, read_len, fp) != read_len) break;
        entry_name[read_len] = '\0';

        off_t skip_bytes = static_cast<off_t>(fname_len - read_len) +
                           static_cast<off_t>(extra_len) +
                           static_cast<off_t>(comment_len);
        if (skip_bytes > 0 && fseeko(fp, skip_bytes, SEEK_CUR) != 0) break;

        if (fname_len < sizeof(entry_name)) {
            ManifestKind kind = classify_manifest_entry(entry_name);
            if (kind != ManifestKind::None) {
                bool prefer = (chosen.kind == ManifestKind::None) ||
                              (kind == ManifestKind::FabricJson && chosen.kind != ManifestKind::FabricJson);
                if (prefer) {
                    chosen.kind = kind;
                    chosen.method = method;
                    chosen.comp_size = comp_size;
                    chosen.local_offset = local_offset;
                    if (kind == ManifestKind::FabricJson) {
                        break;
                    }
                }
            }
        }
    }

    uint32_t detected = LIBRE_MOD_NONE;
    if (chosen.kind != ManifestKind::None) {
        if (read_zip_entry_payload(fp, chosen.local_offset, chosen.method, chosen.comp_size,
                                   scratch, scratch_cap)) {
            char mod_id[128] = {0};
            if (chosen.kind == ManifestKind::FabricJson) {
                if (extract_mod_id_from_json(scratch, false, mod_id, sizeof(mod_id))) {
                    detected = mod_id_to_flag(mod_id);
                }
            } else if (chosen.kind == ManifestKind::QuiltJson) {
                if (extract_mod_id_from_json(scratch, true, mod_id, sizeof(mod_id))) {
                    detected = mod_id_to_flag(mod_id);
                }
            } else if (chosen.kind == ManifestKind::ModsToml) {
                detected = extract_mod_flags_from_toml(scratch);
            }
        }
    } else {
        detected = detect_from_manifestless_filename(filename);
    }

    fclose(fp);
    return detected;
}

uint32_t scan_mods_dir_internal(const char* mods_dir) {
    DIR* dir = opendir(mods_dir);
    if (!dir) return LIBRE_MOD_NONE;

    char* scratch = static_cast<char*>(malloc(kMaxManifestOutBytes));
    if (!scratch) {
        closedir(dir);
        return LIBRE_MOD_NONE;
    }

    uint32_t mask = LIBRE_MOD_NONE;
    struct dirent* entry = nullptr;
    char full_path[PATH_MAX];

    while ((entry = readdir(dir)) != nullptr) {
        const char* name = entry->d_name;
        if (name[0] == '.') continue;
        size_t len = strlen(name);
        if (len <= 4 || strcasecmp(name + len - 4, ".jar") != 0) continue;

        int written = snprintf(full_path, sizeof(full_path), "%s/%s", mods_dir, name);
        if (written <= 0 || static_cast<size_t>(written) >= sizeof(full_path)) continue;
        if (!is_existing_regular_file(full_path)) continue;

        uint32_t mod_flags = inspect_jar_mod_flags(full_path, name, scratch, kMaxManifestOutBytes);
        if (mod_flags != LIBRE_MOD_NONE) {
            LOGI("Detected optimization mod in %s (flags=0x%x)", name, mod_flags);
            mask |= mod_flags;
        }
    }

    free(scratch);
    closedir(dir);
    return mask;
}

} // namespace

bool ensure_perf_mods_scanned_before_init() {
    char resolved_dir[PATH_MAX];
    bool has_dir = resolve_mods_directory(nullptr, resolved_dir, sizeof(resolved_dir));

    pthread_mutex_lock(&g_scan_mutex);
    if (!g_has_scanned ||
        (has_dir && strcmp(resolved_dir, g_last_scanned_dir) != 0) ||
        (!has_dir && g_last_scanned_dir[0] != '\0')) {
        uint32_t mask = LIBRE_MOD_NONE;
        if (has_dir) {
            mask = scan_mods_dir_internal(resolved_dir);
            snprintf(g_last_scanned_dir, sizeof(g_last_scanned_dir), "%s", resolved_dir);
            LOGI("Scanned mods directory '%s' -> active_perf_mods=0x%x (vk=%d, sod=%d, lit=%d, fer=%d, ifast=%d, iris=%d, c2me=%d, cull=%d, mfix=%d, fb=%d, voxy=%d, skin3d=%d, e4mc=%d)",
                 resolved_dir,
                 mask,
                 (mask & MOD_VULKANMOD) ? 1 : 0,
                 (mask & MOD_SODIUM) ? 1 : 0,
                 (mask & MOD_LITHIUM) ? 1 : 0,
                 (mask & MOD_FERRITECORE) ? 1 : 0,
                 (mask & MOD_IMMEDIATELYFAST) ? 1 : 0,
                 (mask & MOD_IRIS) ? 1 : 0,
                 (mask & MOD_C2ME) ? 1 : 0,
                 (mask & MOD_ENTITYCULLING) ? 1 : 0,
                 (mask & MOD_MODERNFIX) ? 1 : 0,
                 (mask & MOD_FLASHBACK) ? 1 : 0,
                 (mask & MOD_VOXY) ? 1 : 0,
                 (mask & MOD_SKINLAYERS3D) ? 1 : 0,
                 (mask & MOD_E4MC) ? 1 : 0);
        } else {
            g_last_scanned_dir[0] = '\0';
            LOGI("No active mods/ directory found during pre-init scan; active_perf_mods=0x0");
        }
        __atomic_store_n(&active_perf_mods, mask, __ATOMIC_RELEASE);
        invalidate_vk_bypass_cache();
        g_has_scanned = true;
    }
    pthread_mutex_unlock(&g_scan_mutex);
    return true;
}

bool is_native_vulkan_api_env() {
    const char* gfx_api = getenv("LIBRE_GRAPHICS_API");
    return gfx_api && strcasecmp(gfx_api, "vulkan") == 0;
}

bool check_and_log_mod_conflict() {
    uint32_t mask = __atomic_load_n(&active_perf_mods, __ATOMIC_ACQUIRE);
    if ((mask & (MOD_VULKANMOD | MOD_SODIUM)) == (MOD_VULKANMOD | MOD_SODIUM)) {
        LOGE("Conflicting graphics mods detected: VulkanMod and Sodium cannot be loaded together (active_perf_mods=0x%x). Aborting graphics backend init.", mask);
        fprintf(stderr, "[LibreMobile] ERROR: VulkanMod and Sodium conflict detected (active_perf_mods=0x%x); aborting graphics init.\n", mask);
        setenv("LIBRE_MOD_CONFLICT", "vulkanmod+sodium", 1);
        return true;
    }
    if ((mask & (MOD_VULKANMOD | MOD_IRIS)) == (MOD_VULKANMOD | MOD_IRIS)) {
        LOGE("Conflicting graphics mods detected: Iris requires OpenGL/Sodium and cannot run with VulkanMod (active_perf_mods=0x%x). Aborting graphics backend init.", mask);
        fprintf(stderr, "[LibreMobile] ERROR: Iris and VulkanMod conflict detected (active_perf_mods=0x%x); aborting graphics init.\n", mask);
        setenv("LIBRE_MOD_CONFLICT", "vulkanmod+iris", 1);
        return true;
    }
    if ((mask & MOD_IRIS) && is_native_vulkan_api_env()) {
        LOGE("Iris requires OpenGL and cannot run in native Vulkan mode (Graphics API = Vulkan, active_perf_mods=0x%x). Aborting graphics init.", mask);
        fprintf(stderr, "[LibreMobile] ERROR: Iris incompatible with native Vulkan mode (active_perf_mods=0x%x).\n", mask);
        setenv("LIBRE_MOD_CONFLICT", "iris+vulkan", 1);
        return true;
    }
    unsetenv("LIBRE_MOD_CONFLICT");
    return false;
}

bool check_and_log_vulkan_iris_conflict() {
    uint32_t mask = __atomic_load_n(&active_perf_mods, __ATOMIC_ACQUIRE);
    if (mask & MOD_IRIS) {
        LOGE("Iris requires OpenGL/Sodium and cannot run on VulkanMod/native Vulkan mode (active_perf_mods=0x%x). Aborting Vulkan init.", mask);
        fprintf(stderr, "[LibreMobile] ERROR: Iris incompatible with native Vulkan init (active_perf_mods=0x%x).\n", mask);
        setenv("LIBRE_MOD_CONFLICT", "iris+vulkan", 1);
        return true;
    }
    return false;
}

} // namespace libre

LIBRE_EXPORT uint32_t libre_scan_perf_mods(const char* mods_or_profile_dir) {
    char resolved_dir[PATH_MAX];
    bool has_dir = libre::resolve_mods_directory(mods_or_profile_dir, resolved_dir, sizeof(resolved_dir));

    pthread_mutex_lock(&libre::g_scan_mutex);
    uint32_t mask = LIBRE_MOD_NONE;
    if (has_dir) {
        mask = libre::scan_mods_dir_internal(resolved_dir);
        snprintf(libre::g_last_scanned_dir, sizeof(libre::g_last_scanned_dir), "%s", resolved_dir);
        LOGI("Scanned mods directory '%s' -> active_perf_mods=0x%x (vk=%d, sod=%d, lit=%d, fer=%d, ifast=%d, iris=%d, c2me=%d, cull=%d, mfix=%d, fb=%d, voxy=%d, skin3d=%d, e4mc=%d)",
             resolved_dir,
             mask,
             (mask & MOD_VULKANMOD) ? 1 : 0,
             (mask & MOD_SODIUM) ? 1 : 0,
             (mask & MOD_LITHIUM) ? 1 : 0,
             (mask & MOD_FERRITECORE) ? 1 : 0,
             (mask & MOD_IMMEDIATELYFAST) ? 1 : 0,
             (mask & MOD_IRIS) ? 1 : 0,
             (mask & MOD_C2ME) ? 1 : 0,
             (mask & MOD_ENTITYCULLING) ? 1 : 0,
             (mask & MOD_MODERNFIX) ? 1 : 0,
             (mask & MOD_FLASHBACK) ? 1 : 0,
             (mask & MOD_VOXY) ? 1 : 0,
             (mask & MOD_SKINLAYERS3D) ? 1 : 0,
             (mask & MOD_E4MC) ? 1 : 0);
    } else {
        libre::g_last_scanned_dir[0] = '\0';
        LOGI("Mods directory not found (%s); active_perf_mods=0x0",
             mods_or_profile_dir ? mods_or_profile_dir : "auto");
    }
    __atomic_store_n(&active_perf_mods, mask, __ATOMIC_RELEASE);
    libre::invalidate_vk_bypass_cache();
    libre::g_has_scanned = true;
    pthread_mutex_unlock(&libre::g_scan_mutex);

    libre::check_and_log_mod_conflict();
    return mask;
}

LIBRE_EXPORT uint32_t libre_get_active_perf_mods(void) {
    libre::ensure_perf_mods_scanned_before_init();
    return __atomic_load_n(&active_perf_mods, __ATOMIC_ACQUIRE);
}

LIBRE_EXPORT int libre_has_mod_conflict(void) {
    libre::ensure_perf_mods_scanned_before_init();
    return libre::check_and_log_mod_conflict() ? 1 : 0;
}
