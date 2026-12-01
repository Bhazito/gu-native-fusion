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
 * Imports a user GLSL or ReShade FX file through Android's system document picker. Shader selection and
 * removal stay in Settings -> Shader in-game.
 */
public final class ShaderImportActivity extends Activity {
    private static final String TAG = "MHGU";
    private static final int PICK_SHADER = 1;
    private static final long MAX_SHADER_BYTES = 2L << 20;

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
            Log.e(TAG, "shader picker: " + e);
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
                String name = displayName(data.getData());
                String lower = name.toLowerCase(Locale.ROOT);
                boolean glsl = lower.endsWith(".glsl");
                boolean reshade = lower.endsWith(".fx");
                if (!glsl && !reshade) throw new Exception("Choose a .glsl or ReShade .fx file.");
                name = safeName(name);
                lower = name.toLowerCase(Locale.ROOT);
                glsl = lower.endsWith(".glsl");
                reshade = lower.endsWith(".fx");
                if (!glsl && !reshade) throw new Exception("The filename must end in .glsl or .fx.");
                copyShader(data.getData(), name);
                if (reshade) selectReShadeEffect(name);
                else saveFormat("glsl");
                nativeShaderFilesChanged();  // refresh after the atomic file install succeeds
                String message = reshade
                        ? "Imported and selected " + name + ". ReShade FX rendering is not connected yet."
                        : "Imported " + name + ". Select it in Settings → Shader.";
                Toast.makeText(this, message, Toast.LENGTH_LONG).show();
            } catch (Exception e) {
                Log.e(TAG, "shader import: " + e);
                Toast.makeText(this, "Shader import failed: " + e.getMessage(), Toast.LENGTH_LONG).show();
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

    private void saveFormat(String format) throws Exception {
        File dir = new File(AppHome.home(this), "shaders");
        if (!dir.isDirectory() && !dir.mkdirs()) throw new Exception("Cannot create the shaders folder.");
        File marker = new File(dir, "format.txt");
        try (FileOutputStream out = new FileOutputStream(marker)) {
            out.write((format + "\n").getBytes("UTF-8"));
            out.flush();
            out.getFD().sync();
        }
    }

    private void selectReShadeEffect(String name) throws Exception {
        saveFormat("reshade");
        File dir = new File(AppHome.home(this), "shaders");
        File glsl = new File(dir, "active.txt");
        if (glsl.exists() && !glsl.delete()) throw new Exception("Cannot disable the active GLSL shader.");
        File marker = new File(dir, "reshade_active.txt");
        File tmp = new File(dir, "reshade_active.txt.tmp");
        try (FileOutputStream out = new FileOutputStream(tmp)) {
            out.write(name.getBytes("UTF-8"));
            out.flush();
            out.getFD().sync();
        }
        if (marker.exists() && !marker.delete()) {
            tmp.delete();
            throw new Exception("Cannot replace the selected ReShade effect.");
        }
        if (!tmp.renameTo(marker)) {
            tmp.delete();
            throw new Exception("Cannot save the selected ReShade effect.");
        }
    }

    private void copyShader(Uri uri, String name) throws Exception {
        File dir = new File(AppHome.home(this), "shaders");
        if (!dir.isDirectory() && !dir.mkdirs()) throw new Exception("Cannot create the shaders folder.");
        File target = new File(dir, name);
        File tmp = new File(dir, name + ".importing");
        File backup = new File(dir, name + ".previous");
        if (tmp.exists() && !tmp.delete()) throw new Exception("Cannot clear the temporary import file.");

        long total = 0;
        try (InputStream in = getContentResolver().openInputStream(uri);
             FileOutputStream out = new FileOutputStream(tmp)) {
            if (in == null) throw new Exception("Cannot read the selected document.");
            byte[] buffer = new byte[32 * 1024];
            for (int n; (n = in.read(buffer)) != -1; ) {
                if (n == 0) continue;
                total += n;
                long limit = name.toLowerCase(Locale.ROOT).endsWith(".fx") ? (8L << 20) : MAX_SHADER_BYTES;
                if (total > limit) throw new Exception(name.toLowerCase(Locale.ROOT).endsWith(".fx")
                        ? "ReShade FX files must be no larger than 8 MB."
                        : "GLSL files must be no larger than 2 MB.");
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
            throw new Exception("The selected shader file is empty.");
        }

        if (backup.exists() && !backup.delete()) {
            tmp.delete();
            throw new Exception("Cannot clear the previous-file backup.");
        }
        boolean hadTarget = target.exists();
        if (hadTarget && !target.renameTo(backup)) {
            tmp.delete();
            throw new Exception("Cannot replace the existing shader.");
        }
        if (!tmp.renameTo(target)) {
            if (hadTarget) backup.renameTo(target);
            tmp.delete();
            throw new Exception("Cannot install the shader file.");
        }
        if (backup.exists()) backup.delete();
        Log.i(TAG, "shader imported through system picker: " + target);
    }
}
