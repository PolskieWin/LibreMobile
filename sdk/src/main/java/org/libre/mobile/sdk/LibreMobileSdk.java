package org.libre.mobile.sdk;

import android.content.Context;

import java.io.BufferedReader;
import java.io.IOException;
import java.io.InputStream;
import java.io.InputStreamReader;
import java.nio.charset.StandardCharsets;
import java.util.LinkedHashMap;
import java.util.Locale;
import java.util.Map;

/**
 * Lightweight zero-dependency helper for integrating LibreMobile (libremobile.so)
 * into Android Minecraft: Java Edition launchers.
 */
public final class LibreMobileSdk {
    public static final String VERSION = "4.30";
    public static final String LIBRARY_NAME = "remobile";
    public static final String LIBRARY_FILENAME = "libremobile.so";
    public static final String COMPAT_ASSET_PATH = "compat/list.txt";

    // Layer 1 native C++ capability bitmask flags (matches libremobile_caps.h)
    public static final long CAP_EXT_COMPUTE_EMULATION         = 1L << 0;
    public static final long CAP_FBO_BLIT_MULTISAMPLE_FALLBACK = 1L << 1;
    public static final long CAP_IMMEDIATE_MODE_LINE_SMOOTH    = 1L << 2;
    public static final long CAP_POLYGON_OFFSET_FIX            = 1L << 3;
    public static final long CAP_FORCE_CORE_PROFILE_330        = 1L << 4;
    public static final long CAP_IGNORE_UNSUPPORTED_DSA        = 1L << 5;
    public static final long CAP_AUTO_GLSL_PRECISION           = 1L << 6;

    private LibreMobileSdk() {}

    /** Load bundled libremobile.so from the host APK's nativeLibraryDir. */
    public static boolean loadNativeLibrary() {
        try {
            System.loadLibrary(LIBRARY_NAME);
            return true;
        } catch (Throwable ignored) {
            return false;
        }
    }

    /** Parse a comma-separated RULE_V1 flags column from compat/list.txt into a capability bitmask. */
    public static long parseCapabilitiesCsv(String csv) {
        if (csv == null || csv.trim().isEmpty()) return 0L;
        long mask = 0L;
        for (String raw : csv.split(",")) {
            String token = raw.trim().toUpperCase(Locale.ROOT);
            if ("EXT_COMPUTE_EMULATION".equals(token)) {
                mask |= CAP_EXT_COMPUTE_EMULATION;
            } else if ("FBO_BLIT_MULTISAMPLE_FALLBACK".equals(token)) {
                mask |= CAP_FBO_BLIT_MULTISAMPLE_FALLBACK;
            } else if ("IMMEDIATE_MODE_LINE_SMOOTH".equals(token)) {
                mask |= CAP_IMMEDIATE_MODE_LINE_SMOOTH;
            } else if ("POLYGON_OFFSET_FIX".equals(token)) {
                mask |= CAP_POLYGON_OFFSET_FIX;
            } else if ("FORCE_CORE_PROFILE_330".equals(token)) {
                mask |= CAP_FORCE_CORE_PROFILE_330;
            } else if ("IGNORE_UNSUPPORTED_DSA".equals(token)) {
                mask |= CAP_IGNORE_UNSUPPORTED_DSA;
            } else if ("AUTO_GLSL_PRECISION".equals(token)) {
                mask |= CAP_AUTO_GLSL_PRECISION;
            }
        }
        return mask;
    }

    /**
     * Build the recommended environment variables for launching Minecraft with LibreMobile.
     * Pass capabilityMask = 0L when no special Layer 2 compatibility rules are active.
     */
    public static Map<String, String> buildDefaultEnvironment(long capabilityMask) {
        Map<String, String> env = new LinkedHashMap<>();
        env.put("LIBRE_MOBILE_ACTIVE", "1");
        env.put("LIBREMOBILE_CAP_MASK", "0x" + Long.toHexString(capabilityMask));
        env.put("MESA_LOADER_DRIVER_OVERRIDE", "zink");
        env.put("MESA_GLSL_VERSION_OVERRIDE", "460");
        env.put("MESA_GL_VERSION_OVERRIDE", "4.6");
        env.put("mesa_glthread", "false");
        env.put("MESA_DISK_CACHE_SINGLE_FILE", "1");
        env.put("MESA_SHADER_CACHE_MAX_SIZE", "512M");
        env.put("MESA_GLSL_CACHE_MAX_SIZE", "512M");
        env.put("MESA_SHADER_CACHE_DISABLE", "false");
        env.put("FORCE_VSYNC", "0");
        env.put("LIBRE_UNCAPPED_FPS", "1");
        env.put("vblank_mode", "0");
        env.put("MESA_VK_WSI_PRESENT_MODE", "mailbox");
        env.put("ZINK_DESCRIPTORS", "auto");
        env.put("allow_higher_compat_version", "true");
        env.put("allow_glsl_extension_directive_midshader", "true");
        env.put("glsl_zero_init", "false");
        if ((capabilityMask & CAP_FBO_BLIT_MULTISAMPLE_FALLBACK) == 0L) {
            env.put("MESA_NO_ERROR", "1");
            env.put("LIBGL_NOERROR", "1");
        }
        return env;
    }

    /** Read the bundled Layer 2 compat/list.txt manifest packaged inside this AAR. */
    public static String readBundledCompatList(Context context) throws IOException {
        if (context == null) return "";
        StringBuilder sb = new StringBuilder();
        try (InputStream is = context.getAssets().open(COMPAT_ASSET_PATH);
             BufferedReader br = new BufferedReader(new InputStreamReader(is, StandardCharsets.UTF_8))) {
            String line;
            while ((line = br.readLine()) != null) {
                sb.append(line).append('\n');
            }
        }
        return sb.toString();
    }
}
