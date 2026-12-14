package org.aetherguard;

import android.Manifest;
import android.app.Activity;
import android.content.ClipData;
import android.content.ClipDescription;
import android.content.ClipboardManager;
import android.content.ContentResolver;
import android.content.Context;
import android.content.Intent;
import android.content.pm.PackageManager;
import android.database.Cursor;
import android.net.Uri;
import android.os.Build;
import android.os.Environment;
import android.os.PersistableBundle;
import android.provider.OpenableColumns;
import android.provider.Settings;

import java.io.File;
import java.io.FileInputStream;
import java.io.FileOutputStream;
import java.io.InputStream;
import java.io.OutputStream;

/**
 * Storage Access Framework bridge for AetherGuard.
 *
 * QtQuick.Dialogs FileDialog returns content:// URIs on Android; those
 * are not filesystem paths and can only be read/written through
 * ContentResolver. All methods catch every exception and report failure
 * by return value / null, so the JNI caller never sees a pending
 * exception. No storage permission is needed: the system picker grants
 * access to exactly the document the user picked.
 */
public final class AndroidFiles {
    private AndroidFiles() {
    }

    private static void copyAll(InputStream in, OutputStream out) throws Exception {
        byte[] buffer = new byte[64 * 1024];
        int n;
        while ((n = in.read(buffer)) != -1) {
            if (n > 0) {
                out.write(buffer, 0, n);
            }
        }
        out.flush();
    }

    /** Copies a content:// document into a local file. */
    public static boolean copyUriToFile(Context ctx, String uriString, String destPath) {
        InputStream in = null;
        OutputStream out = null;
        try {
            ContentResolver resolver = ctx.getContentResolver();
            in = resolver.openInputStream(Uri.parse(uriString));
            if (in == null) {
                return false;
            }
            out = new FileOutputStream(new File(destPath));
            copyAll(in, out);
            return true;
        } catch (Exception e) {
            return false;
        } finally {
            closeQuietly(in);
            closeQuietly(out);
        }
    }

    /** Writes a local file over a content:// document ("wt" truncates). */
    public static boolean copyFileToUri(Context ctx, String srcPath, String uriString) {
        InputStream in = null;
        OutputStream out = null;
        try {
            ContentResolver resolver = ctx.getContentResolver();
            out = resolver.openOutputStream(Uri.parse(uriString), "wt");
            if (out == null) {
                return false;
            }
            in = new FileInputStream(new File(srcPath));
            copyAll(in, out);
            return true;
        } catch (Exception e) {
            return false;
        } finally {
            closeQuietly(in);
            closeQuietly(out);
        }
    }

    /** Human-readable document name (OpenableColumns.DISPLAY_NAME). */
    public static String displayName(Context ctx, String uriString) {
        Cursor cursor = null;
        try {
            Uri uri = Uri.parse(uriString);
            cursor = ctx.getContentResolver().query(
                    uri, new String[] {OpenableColumns.DISPLAY_NAME}, null, null, null);
            if (cursor != null && cursor.moveToFirst()) {
                int idx = cursor.getColumnIndex(OpenableColumns.DISPLAY_NAME);
                if (idx >= 0) {
                    String name = cursor.getString(idx);
                    if (name != null && !name.isEmpty()) {
                        return name;
                    }
                }
            }
            String segment = uri.getLastPathSegment();
            return segment == null ? "" : Uri.decode(segment);
        } catch (Exception e) {
            return "";
        } finally {
            if (cursor != null) {
                cursor.close();
            }
        }
    }

    /**
     * Sets the clipboard with the sensitive-content flag (Android 13+),
     * which hides the secret in clipboard previews/suggestions. On older
     * versions the plain text is set; returns false only on failure.
     */
    public static boolean setSensitiveClipboard(Context ctx, String text) {
        try {
            ClipboardManager clipboard =
                    (ClipboardManager) ctx.getSystemService(Context.CLIPBOARD_SERVICE);
            if (clipboard == null) {
                return false;
            }
            ClipData clip = ClipData.newPlainText("AetherGuard", text);
            if (Build.VERSION.SDK_INT >= Build.VERSION_CODES.TIRAMISU) {
                PersistableBundle extras = new PersistableBundle();
                extras.putBoolean(ClipDescription.EXTRA_IS_SENSITIVE, true);
                clip.getDescription().setExtras(extras);
            } else {
                // Pre-33 keyboards that understand the string key.
                PersistableBundle extras = new PersistableBundle();
                extras.putBoolean("android.content.extra.IS_SENSITIVE", true);
                clip.getDescription().setExtras(extras);
            }
            clipboard.setPrimaryClip(clip);
            return true;
        } catch (Exception e) {
            return false;
        }
    }

    /** True when the app may write to shared storage folders directly
     *  (All Files Access on API 30+, legacy write permission below). */
    public static boolean isAllFilesAccessGranted(Context ctx) {
        try {
            if (Build.VERSION.SDK_INT >= Build.VERSION_CODES.R) {
                return Environment.isExternalStorageManager();
            }
            return ctx.checkSelfPermission(Manifest.permission.WRITE_EXTERNAL_STORAGE)
                    == PackageManager.PERMISSION_GRANTED;
        } catch (Exception e) {
            return false;
        }
    }

    /** Asks for All Files Access: opens the system settings screen
     *  (API 30+) or the runtime permission dialog (below). */
    public static boolean requestAllFilesAccess(Context ctx) {
        try {
            if (Build.VERSION.SDK_INT >= Build.VERSION_CODES.R) {
                Intent intent = new Intent(
                        Settings.ACTION_MANAGE_APP_ALL_FILES_ACCESS_PERMISSION,
                        Uri.parse("package:" + ctx.getPackageName()));
                intent.addFlags(Intent.FLAG_ACTIVITY_NEW_TASK);
                ctx.startActivity(intent);
            } else if (ctx instanceof Activity) {
                ((Activity) ctx).requestPermissions(
                        new String[] {Manifest.permission.WRITE_EXTERNAL_STORAGE}, 4242);
            } else {
                return false;
            }
            return true;
        } catch (Exception e) {
            return false;
        }
    }

    private static void closeQuietly(java.io.Closeable stream) {
        if (stream != null) {
            try {
                stream.close();
            } catch (Exception ignored) {
            }
        }
    }
}
