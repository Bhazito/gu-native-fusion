package com.mhgu.recomp;

import android.app.Activity;
import android.content.Intent;
import android.database.Cursor;
import android.net.Uri;
import android.os.Bundle;
import android.provider.OpenableColumns;
import android.util.Log;
import android.widget.Toast;

import java.io.File;
import java.io.FileOutputStream;
import java.io.InputStream;
import java.util.Locale;
import java.util.zip.ZipEntry;
import java.util.zip.ZipInputStream;

/**
 * Imports GLSL shaders, ReShade FX effects, and ReShade INI presets.
 * INI files are stored separately from effect sources; their referenced .fx/.fxh and textures
 * must be available in the shader library as independent files.
 */
public final class ShaderImportActivity extends Activity {
    private static final String TAG = "MHGU";
    private static final int PICK_SHADER = 1;
    private static final long MAX_GLSL_BYTES = 2L << 20;
    private static final long MAX_FX_BYTES = 8L << 20;
    private static final long MAX_INI_BYTES = 4L << 20;

    private static native void nativeShaderFilesChanged();

    @Override
    protected void onCreate(Bundle state) {
        super.onCreate(state);
        Intent pick = new Intent(Intent.ACTION_OPEN_DOCUMENT);
        pick.addCategory(Intent.CATEGORY_OPENABLE);
        pick.setType("*/*");
        try {
            startActivityForResult(pick, PICK_SHADER);
        } catch (Exception e) {
            Log.e(TAG, "shader/preset picker: " + e);
            Toast.makeText(this, "No file picker is available on this device.", Toast.LENGTH_LONG).show();
            finish();
        }
    }

    @Override
    protected void onActivityResult(int request, int result, Intent data) {
        super.onActivityResult(request, result, data);
        if (request != PICK_SHADER) return;
        if (result == RESULT_OK && data != null && data.getData() != null) {
            try {
                Uri uri = data.getData();
                String name = safeName(displayName(uri));
                String lower = name.toLowerCase(Locale.ROOT);
                boolean glsl = lower.endsWith(".glsl");
                boolean reshade = lower.endsWith(".fx");
                boolean preset = lower.endsWith(".ini");
                boolean pack = lower.endsWith(".zip");
                if (!glsl && !reshade && !preset && !pack)
                    throw new Exception("Choose a .glsl shader, ReShade .fx effect, ReShade .ini preset, or shader-pack .zip.");

                File shaderRoot = new File(AppHome.home(this), "shaders");
                if (pack) {
                    importShaderPack(uri, shaderRoot);
                    nativeShaderFilesChanged();
                    Toast.makeText(this, "Shader pack imported. Open Settings → Shader → ReShade to review its preset and dependency statuses.",
                            Toast.LENGTH_LONG).show();
                } else if (preset) {
                    File presetDir = new File(shaderRoot, "presets");
                    copyDocument(uri, presetDir, name, MAX_INI_BYTES, "ReShade INI presets");
                    selectReShadePreset(shaderRoot, name);
                    nativeShaderFilesChanged();
                    Toast.makeText(this, "Imported and selected ReShade preset " + name +
                            ". Install its referenced .fx/.fxh files and textures separately.", Toast.LENGTH_LONG).show();
                } else {
                    copyDocument(uri, shaderRoot, name, reshade ? MAX_FX_BYTES : MAX_GLSL_BYTES,
                            reshade ? "ReShade FX files" : "GLSL files");
                    if (reshade) {
                        selectReShadeEffect(shaderRoot, name);
                        Toast.makeText(this, "Imported and selected " + name +
                                ". ReShade rendering is still being integrated.", Toast.LENGTH_LONG).show();
                    } else {
                        // Importing a GLSL file does not switch the renderer or overwrite the last GLSL selection.
                        Toast.makeText(this, "Imported " + name + ". Select it in Settings → Shader → GLSL.", Toast.LENGTH_LONG).show();
                    }
                    nativeShaderFilesChanged();
                }
            } catch (Exception e) {
                Log.e(TAG, "shader/preset import: " + e);
                Toast.makeText(this, "Import failed: " + e.getMessage(), Toast.LENGTH_LONG).show();
            }
        }
        finish();
    }

    private String displayName(Uri uri) throws Exception {
        try (Cursor c = getContentResolver().query(uri, new String[] {OpenableColumns.DISPLAY_NAME}, null, null, null)) {
            if (c != null && c.moveToFirst()) {
                int column = c.getColumnIndex(OpenableColumns.DISPLAY_NAME);
                if (column >= 0) {
                    String name = c.getString(column);
                    if (name != null && !name.trim().isEmpty()) return name.trim();
                }
            }
        }
        String tail = uri.getLastPathSegment();
        if (tail == null || tail.trim().isEmpty()) throw new Exception("The selected file has no filename.");
        return tail.trim();
    }

    private static String safeName(String input) {
        String name = input.replace('\\', '_').replace('/', '_')
                .replaceAll("[^A-Za-z0-9 ._()\\[\\]-]+", "_").trim();
        while (name.contains("..")) name = name.replace("..", ".");
        if (name.isEmpty() || name.startsWith(".") || name.startsWith("_")) name = "shader_" + name;
        if (name.length() > 240) {
            int extensionAt = name.lastIndexOf('.');
            String extension = extensionAt > 0 ? name.substring(extensionAt) : "";
            String stem = extensionAt > 0 ? name.substring(0, extensionAt) : name;
            int keep = Math.max(1, 240 - extension.length());
            name = stem.substring(0, Math.min(stem.length(), keep)) + extension;
        }
        return name;
    }

    private void saveMarker(File root, String markerName, String value) throws Exception {
        if (!root.isDirectory() && !root.mkdirs()) throw new Exception("Cannot create the shaders folder.");
        File marker = new File(root, markerName);
        File tmp = new File(root, markerName + ".tmp");
        try (FileOutputStream out = new FileOutputStream(tmp)) {
            out.write((value + "\n").getBytes("UTF-8"));
            out.flush();
            out.getFD().sync();
        }
        // Keep a backup so a failed rename does not destroy a previously saved selection.
        File backup = new File(root, markerName + ".previous");
        if (backup.exists() && !backup.delete()) {
            tmp.delete();
            throw new Exception("Cannot clear the marker backup.");
        }
        boolean hadMarker = marker.exists();
        if (hadMarker && !marker.renameTo(backup)) {
            tmp.delete();
            throw new Exception("Cannot back up " + markerName + ".");
        }
        if (!tmp.renameTo(marker)) {
            if (hadMarker) backup.renameTo(marker);
            tmp.delete();
            throw new Exception("Cannot save " + markerName + ".");
        }
        if (backup.exists()) backup.delete();
    }

    private void selectReShadeEffect(File root, String name) throws Exception {
        saveMarker(root, "reshade_active.txt", name);
        saveMarker(root, "active_reshade_kind.txt", "effect");
        saveMarker(root, "active_system.txt", "reshade");
    }

    private void selectReShadePreset(File root, String name) throws Exception {
        saveMarker(root, "active_preset.txt", name);
        saveMarker(root, "active_reshade_kind.txt", "preset");
        saveMarker(root, "active_system.txt", "reshade");
    }

    private static boolean allowedPackAsset(String name) {
        String lower = name.toLowerCase(Locale.ROOT);
        return lower.endsWith(".fx") || lower.endsWith(".fxh") ||
                lower.endsWith(".png") || lower.endsWith(".dds") ||
                lower.endsWith(".jpg") || lower.endsWith(".jpeg") ||
                lower.endsWith(".bmp") || lower.endsWith(".tga") ||
                lower.endsWith(".hdr") || lower.endsWith(".tif") ||
                lower.endsWith(".tiff");
    }

    private static String safeZipRelativePath(String raw) throws Exception {
        String value = raw.replace('\\', '/');
        if (value.length() > 360) throw new Exception("The ZIP contains an overlong path.");
        if (value.startsWith("/") || value.indexOf(':') >= 0)
            throw new Exception("The ZIP contains an absolute path.");
        StringBuilder clean = new StringBuilder();
        String[] parts = value.split("/");
        for (String part : parts) {
            if (part.isEmpty() || part.equals(".")) continue;
            if (part.equals("..")) throw new Exception("The ZIP contains a path-traversal entry.");
            if (part.indexOf('\0') >= 0) throw new Exception("The ZIP contains an invalid filename.");
            for (int i = 0; i < part.length(); i++) {
                char ch = part.charAt(i);
                if (ch < 0x20 || ch == 0x7f)
                    throw new Exception("The ZIP contains a control character in a filename.");
            }
            if (clean.length() > 0) clean.append('/');
            clean.append(part);
        }
        return clean.toString();
    }

    private void importShaderPack(Uri uri, File shaderRoot) throws Exception {
        if (!shaderRoot.isDirectory() && !shaderRoot.mkdirs())
            throw new Exception("Cannot create the shaders folder.");
        File presetDir = new File(shaderRoot, "presets");
        if (!presetDir.isDirectory() && !presetDir.mkdirs())
            throw new Exception("Cannot create the presets folder.");
        String archiveName = safeName(new File(displayName(uri)).getName());
        if (archiveName.toLowerCase(Locale.ROOT).endsWith(".zip"))
            archiveName = archiveName.substring(0, archiveName.length() - 4);
        if (archiveName.isEmpty()) archiveName = "ImportedPack";
        if (archiveName.length() > 80) archiveName = archiveName.substring(0, 80);
        File packRoot = new File(presetDir, archiveName);
        if (!packRoot.isDirectory() && !packRoot.mkdirs())
            throw new Exception("Cannot create the shader-pack folder.");
        final String rootPath = packRoot.getCanonicalPath() + File.separator;
        final long maxTotalBytes = 256L << 20;
        final long maxEntryBytes = 32L << 20;
        final int maxEntries = 512;
        long totalBytes = 0;
        int entries = 0, assets = 0;
        String firstPreset = null, firstEffect = null;

        InputStream raw = getContentResolver().openInputStream(uri);
        if (raw == null) throw new Exception("Cannot read the selected ZIP file.");
        try (InputStream input = raw; ZipInputStream zip = new ZipInputStream(input)) {
            byte[] buffer = new byte[32 * 1024];
            for (ZipEntry entry; (entry = zip.getNextEntry()) != null; ) {
                if (++entries > maxEntries) throw new Exception("The ZIP contains too many entries.");
                String relative = safeZipRelativePath(entry.getName());
                if (relative.isEmpty()) {
                    zip.closeEntry();
                    continue;
                }
                if (entry.isDirectory()) {
                    File dir = new File(packRoot, relative);
                    String canonical = dir.getCanonicalPath();
                    if (!canonical.equals(packRoot.getCanonicalPath()) && !canonical.startsWith(rootPath))
                        throw new Exception("The ZIP directory escapes the shaders folder.");
                    if (!dir.isDirectory() && !dir.mkdirs())
                        throw new Exception("Cannot create ZIP directory " + relative);
                    zip.closeEntry();
                    continue;
                }

                String lower = relative.toLowerCase(Locale.ROOT);
                boolean ini = lower.endsWith(".ini");
                if (!ini && !allowedPackAsset(relative)) {
                    zip.closeEntry();
                    continue; // Ignore executables, libraries, scripts, and unrelated files.
                }

                File target = new File(packRoot, relative);
                String canonical = target.getCanonicalPath();
                if (!canonical.startsWith(rootPath))
                    throw new Exception("A ZIP entry escapes the shader library.");

                File parent = target.getParentFile();
                if (parent != null && !parent.isDirectory() && !parent.mkdirs())
                    throw new Exception("Cannot create folder for " + relative);
                File tmp = new File(target.getPath() + ".importing");
                long entryBytes = 0;
                try (FileOutputStream out = new FileOutputStream(tmp)) {
                    for (int n; (n = zip.read(buffer)) != -1; ) {
                        if (n == 0) continue;
                        entryBytes += n;
                        totalBytes += n;
                        if (entryBytes > maxEntryBytes || totalBytes > maxTotalBytes)
                            throw new Exception("The ZIP exceeds the shader-pack extraction limit.");
                        out.write(buffer, 0, n);
                    }
                    out.flush();
                    out.getFD().sync();
                } catch (Exception e) {
                    tmp.delete();
                    throw e;
                }
                if (entryBytes == 0) {
                    tmp.delete();
                    throw new Exception("The ZIP contains an empty asset: " + relative);
                }
                File backup = new File(target.getPath() + ".previous");
                if (backup.exists() && !backup.delete()) {
                    tmp.delete();
                    throw new Exception("Cannot clear backup for " + relative);
                }
                boolean hadTarget = target.exists();
                if (hadTarget && !target.renameTo(backup)) {
                    tmp.delete();
                    throw new Exception("Cannot replace " + relative);
                }
                if (!tmp.renameTo(target)) {
                    if (hadTarget) backup.renameTo(target);
                    tmp.delete();
                    throw new Exception("Cannot install " + relative);
                }
                if (backup.exists()) backup.delete();

                if (ini && firstPreset == null) firstPreset = archiveName + "/" + relative;
                if (lower.endsWith(".fx") && firstEffect == null)
                    firstEffect = "presets/" + archiveName + "/" + relative;
                assets++;
                zip.closeEntry();
            }
        }

        if (assets == 0) throw new Exception("No supported .fx, .fxh, texture, or .ini assets were found in the ZIP.");
        if (firstPreset != null) {
            saveMarker(shaderRoot, "active_preset.txt", firstPreset);
            saveMarker(shaderRoot, "active_reshade_kind.txt", "preset");
            saveMarker(shaderRoot, "active_system.txt", "reshade");
        } else if (firstEffect != null) {
            saveMarker(shaderRoot, "reshade_active.txt", firstEffect);
            saveMarker(shaderRoot, "active_reshade_kind.txt", "effect");
            saveMarker(shaderRoot, "active_system.txt", "reshade");
        }
        Log.i(TAG, "shader pack extracted: " + assets + " asset(s), " + totalBytes + " bytes");
    }

    private void copyDocument(Uri uri, File directory, String name, long limit, String kind) throws Exception {
        if (!directory.isDirectory() && !directory.mkdirs())
            throw new Exception("Cannot create " + directory.getName() + " folder.");
        File target = new File(directory, name);
        File tmp = new File(directory, name + ".importing");
        File backup = new File(directory, name + ".previous");
        if (tmp.exists() && !tmp.delete()) throw new Exception("Cannot clear the temporary import file.");

        long total = 0;
        try (InputStream in = getContentResolver().openInputStream(uri);
             FileOutputStream out = new FileOutputStream(tmp)) {
            if (in == null) throw new Exception("Cannot read the selected document.");
            byte[] buffer = new byte[32 * 1024];
            for (int n; (n = in.read(buffer)) != -1; ) {
                if (n == 0) continue;
                total += n;
                if (total > limit) throw new Exception(kind + " exceed the " + (limit >> 20) + " MB limit.");
                out.write(buffer, 0, n);
            }
            out.flush();
            out.getFD().sync();
        } catch (Exception e) {
            tmp.delete();
            throw e;
        }
        if (total == 0) {
            tmp.delete();
            throw new Exception("The selected file is empty.");
        }

        if (backup.exists() && !backup.delete()) {
            tmp.delete();
            throw new Exception("Cannot clear the previous-file backup.");
        }
        boolean hadTarget = target.exists();
        if (hadTarget && !target.renameTo(backup)) {
            tmp.delete();
            throw new Exception("Cannot replace the existing file.");
        }
        if (!tmp.renameTo(target)) {
            if (hadTarget) backup.renameTo(target);
            tmp.delete();
            throw new Exception("Cannot install the imported file.");
        }
        if (backup.exists()) backup.delete();
        Log.i(TAG, "imported " + target);
    }
}
