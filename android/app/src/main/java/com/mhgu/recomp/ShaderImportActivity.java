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
                if (!glsl && !reshade && !preset)
                    throw new Exception("Choose a .glsl shader, ReShade .fx effect, or ReShade .ini preset.");

                File shaderRoot = new File(AppHome.home(this), "shaders");
                if (preset) {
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
