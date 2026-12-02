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
import java.util.HashSet;
import java.util.Set;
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
    // The supplied GShade/ReShade libraries exceed 512 entries after nested ZIP expansion.
    private static final long MAX_PACK_TOTAL_BYTES = 512L << 20;
    private static final long MAX_PACK_ENTRY_BYTES = 32L << 20;
    private static final int MAX_PACK_ENTRIES = 8192;
    private static final int MAX_NESTED_ZIP_DEPTH = 3;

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

    private static final class PackImportStats {
        int entries;
        int assets;
        int effects;
        int includes;
        int textures;
        long totalBytes;
        String bundledPreset;
        final Set<String> installedPaths = new HashSet<>();
    }

    private static boolean allowedPackAsset(String name) {
        String lower = name.toLowerCase(Locale.ROOT);
        String leaf = lower.substring(lower.lastIndexOf('/') + 1);
        if (leaf.equals("readme") || leaf.startsWith("readme.") ||
                leaf.equals("license") || leaf.startsWith("license.") ||
                leaf.equals("licence") || leaf.startsWith("licence.") ||
                leaf.startsWith("copying") || leaf.startsWith("notice"))
            return true;
        return lower.endsWith(".fx") || lower.endsWith(".fxh") ||
                lower.endsWith(".png") || lower.endsWith(".dds") ||
                lower.endsWith(".jpg") || lower.endsWith(".jpeg") ||
                lower.endsWith(".bmp") || lower.endsWith(".tga") ||
                lower.endsWith(".hdr") || lower.endsWith(".tif") ||
                lower.endsWith(".tiff") || lower.endsWith(".h") ||
                lower.endsWith(".hpp") || lower.endsWith(".inc") ||
                lower.endsWith(".hlsl") || lower.endsWith(".glslinc") ||
                lower.endsWith(".ini") ||
                lower.endsWith(".md") || lower.endsWith(".txt") ||
                lower.endsWith(".yml") || lower.endsWith(".yaml");
    }

    private static String safeZipRelativePath(String raw) throws Exception {
        if (raw == null || raw.length() > 360)
            throw new Exception("The ZIP contains an overlong or invalid path.");
        String value = raw.replace('\\', '/');
        if (value.startsWith("/") || value.indexOf(':') >= 0 || value.indexOf(0) >= 0)
            throw new Exception("The ZIP contains an absolute or invalid path.");
        StringBuilder clean = new StringBuilder();
        String[] parts = value.split("/");
        for (String part : parts) {
            if (part.isEmpty() || part.equals(".")) continue;
            if (part.equals(".."))
                throw new Exception("The ZIP contains a path-traversal entry.");
            for (int i = 0; i < part.length(); i++) {
                char ch = part.charAt(i);
                if (ch < 0x20 || ch == 0x7f)
                    throw new Exception("The ZIP contains a control character in a filename.");
            }
            if (part.length() > 180)
                throw new Exception("The ZIP contains an overlong path component.");
            if (clean.length() > 0) clean.append('/');
            clean.append(part);
        }
        return clean.toString();
    }

    private static void ensureInside(File root, File candidate) throws Exception {
        String rootPath = root.getCanonicalPath();
        String candidatePath = candidate.getCanonicalPath();
        if (!candidatePath.equals(rootPath) &&
                !candidatePath.startsWith(rootPath + File.separator))
            throw new Exception("A ZIP entry escapes its staging directory.");
    }

    private static void ensureDirectory(File root, File directory) throws Exception {
        ensureInside(root, directory);
        if (!directory.isDirectory() && !directory.mkdirs())
            throw new Exception("Cannot create ZIP directory " + directory.getName());
        ensureInside(root, directory);
    }

    private static void accountEntry(PackImportStats stats) throws Exception {
        if (++stats.entries > MAX_PACK_ENTRIES)
            throw new Exception("The expanded ZIP library exceeds the " + MAX_PACK_ENTRIES + " entry limit.");
    }

    private static long copyEntry(ZipInputStream zip, File output, PackImportStats stats) throws Exception {
        File parent = output.getParentFile();
        if (parent != null) ensureDirectory(parent.getParentFile(), parent);
        File tmp = new File(output.getPath() + ".importing");
        if (tmp.exists() && !tmp.delete())
            throw new Exception("Cannot clear temporary ZIP entry " + output.getName());
        long entryBytes = 0;
        byte[] buffer = new byte[32 * 1024];
        try (FileOutputStream out = new FileOutputStream(tmp)) {
            for (int n; (n = zip.read(buffer)) != -1; ) {
                if (n == 0) continue;
                entryBytes += n;
                stats.totalBytes += n;
                if (entryBytes > MAX_PACK_ENTRY_BYTES || stats.totalBytes > MAX_PACK_TOTAL_BYTES)
                    throw new Exception("The expanded ZIP library exceeds its safety size limits.");
                out.write(buffer, 0, n);
            }
            out.flush();
            out.getFD().sync();
        } catch (Exception e) {
            tmp.delete();
            throw e;
        }
        if (entryBytes <= 0) {
            tmp.delete();
            throw new Exception("The ZIP contains an empty asset: " + output.getName());
        }
        if (output.exists()) {
            tmp.delete();
            throw new Exception("The ZIP contains a duplicate path: " + output.getName());
        }
        if (!tmp.renameTo(output)) {
            tmp.delete();
            throw new Exception("Cannot install ZIP entry " + output.getName());
        }
        return entryBytes;
    }

    private static void drainEntry(ZipInputStream zip, PackImportStats stats) throws Exception {
        long entryBytes = 0;
        byte[] buffer = new byte[32 * 1024];
        for (int n; (n = zip.read(buffer)) != -1; ) {
            if (n == 0) continue;
            entryBytes += n;
            stats.totalBytes += n;
            if (entryBytes > MAX_PACK_ENTRY_BYTES || stats.totalBytes > MAX_PACK_TOTAL_BYTES)
                throw new Exception("The ZIP contains an oversized ignored entry.");
        }
    }

    private static void removeTree(File file) {
        if (file == null || !file.exists()) return;
        try {
            // Never recurse through a symlink when cleaning a staging or backup tree.
            if (!file.getAbsolutePath().equals(file.getCanonicalPath())) {
                if (!file.delete()) Log.w(TAG, "could not remove symlink " + file);
                return;
            }
        } catch (Exception e) {
            if (!file.delete()) Log.w(TAG, "could not remove path after canonicalization failure " + file);
            return;
        }
        if (file.isDirectory()) {
            File[] children = file.listFiles();
            if (children != null) {
                for (File child : children) removeTree(child);
            }
        }
        // Staging trees are created by this importer and contain no symlinks.
        if (!file.delete()) Log.w(TAG, "could not remove temporary shader import path " + file);
    }

    private static boolean isReShadePresetIni(File file) {
        if (file == null || !file.isFile() || file.length() <= 0 || file.length() > MAX_INI_BYTES)
            return false;
        try (InputStream in = new java.io.FileInputStream(file)) {
            byte[] bytes = new byte[(int) file.length()];
            int offset = 0;
            while (offset < bytes.length) {
                int count = in.read(bytes, offset, bytes.length - offset);
                if (count < 0) break;
                if (count == 0) continue;
                offset += count;
            }
            if (offset != bytes.length) return false;
            String contents = new String(bytes, "UTF-8");
            for (String rawLine : contents.split("\\r?\\n")) {
                String line = rawLine.trim();
                if (!line.isEmpty() && line.charAt(0) == '\\uFEFF')
                    line = line.substring(1).trim();
                if (line.isEmpty() || line.startsWith(";") || line.startsWith("#")) continue;
                int equals = line.indexOf('=');
                if (equals <= 0) continue;
                if ("Techniques".equalsIgnoreCase(line.substring(0, equals).trim()))
                    return true;
            }
        } catch (Exception e) {
            Log.w(TAG, "could not inspect bundled INI " + file.getName() + ": " + e);
        }
        return false;
    }

    private static void extractZip(InputStream source, File destinationRoot, File scratch,
                                   int depth, PackImportStats stats) throws Exception {
        ensureDirectory(destinationRoot, destinationRoot);
        int archiveEntries = 0;
        try (ZipInputStream zip = new ZipInputStream(source)) {
            for (ZipEntry entry; (entry = zip.getNextEntry()) != null; ) {
                archiveEntries++;
                accountEntry(stats);
                String relative = safeZipRelativePath(entry.getName());
                if (relative.isEmpty()) {
                    zip.closeEntry();
                    continue;
                }
                File target = new File(destinationRoot, relative);
                ensureInside(destinationRoot, target);
                String key = target.getCanonicalPath().toLowerCase(Locale.ROOT);
                if (!stats.installedPaths.add(key))
                    throw new Exception("The ZIP library repeats a path (case-insensitive): " + relative);

                if (entry.isDirectory()) {
                    ensureDirectory(destinationRoot, target);
                    zip.closeEntry();
                    continue;
                }

                String lower = relative.toLowerCase(Locale.ROOT);
                if (lower.endsWith(".zip")) {
                    if (depth >= MAX_NESTED_ZIP_DEPTH)
                        throw new Exception("Nested ZIP depth exceeds the supported limit at " + relative);
                    File nestedArchive = new File(scratch, "nested-" + stats.entries + ".zip");
                    try {
                        copyEntry(zip, nestedArchive, stats);
                        zip.closeEntry();
                        String nestedName = relative.substring(0, relative.length() - 4);
                        File nestedRoot = new File(destinationRoot, nestedName);
                        ensureDirectory(destinationRoot, nestedRoot);
                        try (InputStream nestedInput = new java.io.FileInputStream(nestedArchive)) {
                            extractZip(nestedInput, nestedRoot, scratch, depth + 1, stats);
                        }
                    } finally {
                        if (nestedArchive.exists() && !nestedArchive.delete())
                            Log.w(TAG, "could not remove nested ZIP staging file " + nestedArchive);
                    }
                    continue;
                }

                if (!allowedPackAsset(relative)) {
                    drainEntry(zip, stats);
                    zip.closeEntry();
                    continue; // Executables, shared libraries, fonts, audio, and unrelated files are not installed.
                }

                File parent = target.getParentFile();
                if (parent != null) ensureDirectory(destinationRoot, parent);
                copyEntry(zip, target, stats);
                if (lower.endsWith(".fx")) stats.effects++;
                else if (lower.endsWith(".fxh") || lower.endsWith(".h") ||
                        lower.endsWith(".hpp") || lower.endsWith(".inc") ||
                        lower.endsWith(".hlsl") || lower.endsWith(".glslinc")) stats.includes++;
                else if (lower.endsWith(".png") || lower.endsWith(".jpg") ||
                        lower.endsWith(".jpeg") || lower.endsWith(".dds") ||
                        lower.endsWith(".bmp") || lower.endsWith(".tga") ||
                        lower.endsWith(".hdr") || lower.endsWith(".tif") || lower.endsWith(".tiff"))
                    stats.textures++;
                stats.assets++;
                if (depth == 0 && relative.indexOf('/') < 0 && lower.endsWith(".ini") &&
                        isReShadePresetIni(target)) {
                    if (stats.bundledPreset == null) stats.bundledPreset = relative;
                    else stats.bundledPreset = ""; // More than one root-level ReShade preset is ambiguous.
                }
                zip.closeEntry();
            }
        }
        if (archiveEntries == 0)
            throw new Exception("A ZIP archive is empty or unreadable.");
    }

    private String installBundledPreset(File packageRoot, File shaderRoot, String relative) throws Exception {
        File source = new File(packageRoot, relative);
        ensureInside(packageRoot, source);
        if (!source.isFile() || source.length() <= 0 || source.length() > MAX_INI_BYTES)
            throw new Exception("The bundled ReShade preset is missing or exceeds the INI size limit.");

        File directory = new File(shaderRoot, "presets");
        if (!directory.isDirectory() && !directory.mkdirs())
            throw new Exception("Cannot create the ReShade presets folder.");
        String name = safeName(source.getName());
        File target = new File(directory, name);
        File tmp = new File(directory, name + ".importing");
        File backup = new File(directory, name + ".previous");
        if (tmp.exists() && !tmp.delete())
            throw new Exception("Cannot clear the bundled preset temporary file.");

        long total = 0;
        try (InputStream in = new java.io.FileInputStream(source);
             FileOutputStream out = new FileOutputStream(tmp)) {
            byte[] buffer = new byte[32 * 1024];
            for (int n; (n = in.read(buffer)) != -1; ) {
                if (n == 0) continue;
                total += n;
                if (total > MAX_INI_BYTES)
                    throw new Exception("The bundled ReShade preset exceeds the INI size limit.");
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
            throw new Exception("The bundled ReShade preset is empty.");
        }

        if (backup.exists() && !backup.delete()) {
            tmp.delete();
            throw new Exception("Cannot clear the previous preset backup.");
        }
        boolean hadTarget = target.exists();
        if (hadTarget && !target.renameTo(backup)) {
            tmp.delete();
            throw new Exception("Cannot preserve the previous preset.");
        }
        if (!tmp.renameTo(target)) {
            if (hadTarget) backup.renameTo(target);
            tmp.delete();
            throw new Exception("Cannot install the bundled ReShade preset.");
        }
        if (backup.exists()) backup.delete();
        selectReShadePreset(shaderRoot, name);
        return name;
    }

    private void importShaderPack(Uri uri, File shaderRoot) throws Exception {
        if (!shaderRoot.isDirectory() && !shaderRoot.mkdirs())
            throw new Exception("Cannot create the shaders folder.");

        String archiveName = safeName(new File(displayName(uri)).getName());
        if (archiveName.toLowerCase(Locale.ROOT).endsWith(".zip"))
            archiveName = archiveName.substring(0, archiveName.length() - 4);
        if (archiveName.isEmpty()) archiveName = "ImportedPack";
        if (archiveName.length() > 80) archiveName = archiveName.substring(0, 80);

        File libraryRoot = new File(shaderRoot, "library");
        if (!libraryRoot.isDirectory() && !libraryRoot.mkdirs())
            throw new Exception("Cannot create the ReShade library folder.");
        File staging = new File(libraryRoot, "." + archiveName + ".importing-" + System.currentTimeMillis());
        File scratch = new File(staging, ".nested-archives");
        if (staging.exists()) removeTree(staging);
        if (!staging.mkdirs() || !scratch.mkdirs())
            throw new Exception("Cannot create a temporary shader library staging directory.");

        PackImportStats stats = new PackImportStats();
        boolean installed = false;
        try {
            InputStream raw = getContentResolver().openInputStream(uri);
            if (raw == null) throw new Exception("Cannot read the selected ZIP file.");
            extractZip(raw, staging, scratch, 0, stats);
            removeTree(scratch);
            if (stats.assets == 0 || stats.effects == 0)
                throw new Exception("The archive contains no supported ReShade FX effects.");

            File target = new File(libraryRoot, archiveName);
            File backup = new File(libraryRoot, "." + archiveName + ".previous");
            if (backup.exists()) removeTree(backup);
            boolean hadTarget = target.exists();
            if (hadTarget && !target.renameTo(backup))
                throw new Exception("Cannot preserve the previous library package.");
            if (!staging.renameTo(target)) {
                if (hadTarget && !backup.renameTo(target))
                    Log.e(TAG, "failed to restore previous shader library package " + target);
                throw new Exception("Cannot atomically install the expanded shader library.");
            }
            installed = true;
            if (backup.exists()) removeTree(backup);
            String selectedPreset = null;
            if (stats.bundledPreset != null && !stats.bundledPreset.isEmpty())
                selectedPreset = installBundledPreset(target, shaderRoot, stats.bundledPreset);
            nativeShaderFilesChanged();
            Log.i(TAG, "ReShade library installed: " + archiveName + ", " + stats.effects +
                    " FX, " + stats.includes + " FXH, " + stats.textures + " textures, " +
                    stats.assets + " assets, " + stats.totalBytes + " bytes" +
                    (selectedPreset != null ? ", selected preset=" + selectedPreset : ""));
            Toast.makeText(this, "Library installed: " + stats.effects + " effects, " +
                    stats.includes + " includes, " + stats.textures + " textures." +
                    (selectedPreset != null ? " ReShade preset selected: " + selectedPreset + "." :
                            " No single root-level preset was found; current selection was kept."),
                    Toast.LENGTH_LONG).show();
        } finally {
            if (!installed && staging.exists()) removeTree(staging);
        }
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
