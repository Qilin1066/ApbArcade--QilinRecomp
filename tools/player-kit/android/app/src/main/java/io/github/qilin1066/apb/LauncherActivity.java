package io.github.qilin1066.apb;

import android.app.Activity;
import android.app.AlertDialog;
import android.content.Context;
import android.content.Intent;
import android.content.pm.FeatureInfo;
import android.content.pm.PackageManager;
import android.net.Uri;
import android.os.Bundle;
import android.provider.DocumentsContract;
import android.widget.Button;
import android.widget.LinearLayout;
import android.widget.TextView;
import java.io.File;
import java.io.FileInputStream;
import java.io.FileOutputStream;
import java.io.IOException;
import java.io.InputStream;
import java.io.OutputStream;

// Import the player's extracted APB ROM set and build APB on the device.
public final class LauncherActivity extends Activity {
    private static final int IMPORT = 1, EXPORT_LOG = 2;
    private static final long COPY_LIMIT = 256L << 20;
    // What a failure says to the player: a full device in plain words, not the system's errno text.
    static String explain(Exception e) {
        String text = e.getMessage() != null ? e.getMessage() : e.toString();
        for (Throwable t = e; t != null; t = t.getCause()) {
            String m = t.getMessage();
            if (m != null && (m.contains("ENOSPC") || m.contains("No space left")))
                return "This device ran out of storage space. Free some space (the build needs a few hundred MB) and try again.";
        }
        if (e instanceof DocumentTree.TooLarge)
            return text + " Choose the folder holding the 36 files of your APB ROM set, not a folder of many games.";
        return text;
    }
    private Button play, choose, log;
    private boolean copying, building;
    private TextView status;
    static File gameFolder(Context context) {
        return DeviceBuild.importedImage(context, importDestination(context));
    }
    private static File importDestination(Context context) {
        File directory = context.getExternalFilesDir(null);
        return new File(directory != null ? directory : context.getFilesDir(), "disc");
    }

    private static boolean complete(File folder) {
        File[] parts = folder.listFiles(File::isFile);
        return parts != null && parts.length > 0;
    }
    private boolean hasVulkan13() {
        for (FeatureInfo f : getPackageManager().getSystemAvailableFeatures())
            if (PackageManager.FEATURE_VULKAN_HARDWARE_VERSION.equals(f.name) && f.version >= 0x00403000) return true;
        return false;
    }
    private String title() { return getString(R.string.app_name); }
    @Override public void onCreate(Bundle state) {
        super.onCreate(state);
        LinearLayout view = new LinearLayout(this);
        view.setOrientation(LinearLayout.VERTICAL);
        int pad = Math.round(20 * getResources().getDisplayMetrics().density);
        view.setPadding(pad, pad, pad, pad);
        TextView name = new TextView(this);
        name.setText(title()); name.setTextSize(28);
        name.setTypeface(null, android.graphics.Typeface.BOLD); view.addView(name);
        TextView notice = new TextView(this);
        notice.setText("Experimental Android build\nAndroid 13+ · ARM64 · Vulkan 1.3");
        notice.setTextSize(14); notice.setPadding(0, 8, 0, pad); view.addView(notice);
        status = new TextView(this); status.setTextSize(18);
        status.setTypeface(null, android.graphics.Typeface.BOLD); view.addView(status);
        TextView instruction = new TextView(this);
        instruction.setText("Select the folder containing all 36 extracted files from your APB ROM set. "
            + "APB Arcade copies that folder and builds the game on this device.");
        instruction.setPadding(0, 8, 0, 12); view.addView(instruction);
        choose = new Button(this); choose.setAllCaps(false); view.addView(choose);
        choose.setOnClickListener(v -> startActivityForResult(new Intent(Intent.ACTION_OPEN_DOCUMENT_TREE), IMPORT));
        play = new Button(this); play.setText("Play"); play.setAllCaps(false); view.addView(play);
        play.setOnClickListener(v -> {
            if (DeviceBuild.ready(this)) startActivity(new Intent(this, GameActivity.class));
            else buildGame();
        });
        Button help = new Button(this);
        help.setText("Setup help");
        view.addView(help);
        help.setOnClickListener(v -> message("APB Arcade",
            "Import your own extracted APB ROM set. Connect a game controller to play."));
        log = new Button(this); log.setText("Save troubleshooting log"); log.setAllCaps(false); view.addView(log);
        log.setOnClickListener(v -> {
            if (!logFile().isFile()) { message("No log yet", "Start the game first."); return; }
            startActivityForResult(new Intent(Intent.ACTION_CREATE_DOCUMENT).setType("text/plain")
                .addCategory(Intent.CATEGORY_OPENABLE).putExtra(Intent.EXTRA_TITLE, logFile().getName()), EXPORT_LOG);
        });
        android.widget.ScrollView scroll = new android.widget.ScrollView(this);
        scroll.addView(view); setContentView(scroll);
        update();
        // CI's check of the toolchain in an emulator (a debug APK only): see DeviceBuild.selfTest.
        // Once per launch: not again when the activity is recreated (a rotation, say).
        if (BuildConfig.DEBUG && state == null && getIntent().getBooleanExtra("qilin.selftest", false)) selfTest();
    }
    // Back from the game or another app: the build may have been removed, the folder changed.
    @Override protected void onResume() {
        super.onResume();
        update();
    }
    private void selfTest() {
        building = true; update();
        new Thread(() -> {
            String result;
            try {
                DeviceBuild.selfTest(this, value -> runOnUiThread(() -> status.setText(value)));
                result = "SELFTEST OK\n";
            } catch (Exception e) {
                result = "SELFTEST FAILED: " + e + "\n";
            }
            try {
                java.nio.file.Files.write(DeviceBuild.log(this).toPath(), result.getBytes(java.nio.charset.StandardCharsets.UTF_8),
                    java.nio.file.StandardOpenOption.CREATE, java.nio.file.StandardOpenOption.APPEND);
            } catch (IOException ignored) {}
            String shown = result.trim();
            runOnUiThread(() -> { building = false; update(); status.setText(shown); });
        }, "self-test").start();
    }
    // The newer of the build's log and the game's: the build's is there after every build, and
    // taking it whenever it was there meant a game that then failed could never have its own log
    // (and its crash report) saved.
    private File logFile() {
        File buildLog = DeviceBuild.log(this);
        String game = getString(R.string.qilin_game);
        File gameLog = new File(getFilesDir(), "qilin/" + game + "/" + game + ".log");
        if (!gameLog.isFile()) return buildLog;
        if (!buildLog.isFile()) return gameLog;
        return gameLog.lastModified() >= buildLog.lastModified() ? gameLog : buildLog;
    }
    private void update() {
        choose.setEnabled(!copying && !building);
        log.setEnabled(!copying && !building);
        if (copying || building) { play.setEnabled(false); return; }
        boolean supported = hasVulkan13();
        boolean imported = complete(gameFolder(this));
        boolean ready = imported && DeviceBuild.ready(this);
        status.setText(!supported ? "This device needs a Vulkan 1.3 driver to play."
            : ready ? "Ready to play" : imported ? "Ready to build on this device" : "Choose your ROM folder to get started");
        choose.setText(imported ? "Change game folder" : "Choose game folder");
        play.setText(ready ? "Play" : "Build game");
        play.setEnabled(supported && imported);
    }
    private void buildGame() {
        if (building || copying) return;
        building = true;
        update();
        new Thread(() -> {
            try {
                DeviceBuild.build(this, value -> runOnUiThread(() -> status.setText(value)));
                runOnUiThread(() -> { building = false; update(); });
            } catch (Exception e) {
                runOnUiThread(() -> {
                    building = false;
                    update();
                    message("Could not build the game", explain(e));
                });
            }
        }, "game-build").start();
    }

    private void message(String title, String text) {
        // (A build or copy that ends after the player left this screen: there's no window to show
        // it in, and show() would throw and end the whole app.)
        if (isFinishing() || isDestroyed()) return;
        new AlertDialog.Builder(this).setTitle(title).setMessage(text).setPositiveButton("OK", null).show();
    }
    private long copyTree(Uri tree, String id, File into, long copied) throws IOException {
        // An APB ROM set is under 2 MB; every revision side by side, well under 64.
        return DocumentTree.copy(getContentResolver(), tree, id, into, copied, true, 64L << 20, COPY_LIMIT,
            total -> runOnUiThread(() -> status.setText("Preparing your game… " + (total >> 20) + " MB copied")));
    }
    @Override protected void onActivityResult(int request, int result, Intent data) {
        super.onActivityResult(request, result, data);
        if (result != RESULT_OK || data == null || data.getData() == null) return;
        if (copying) return;
        Uri uri = data.getData();
        copying = true; update();
        status.setText(request == IMPORT ? "Copying the game…" : "Exporting log…");
        new Thread(() -> {
            try {
                if (request == IMPORT) {
                    DeviceBuild.importImage(this, importDestination(this), "disc.importing", temporary -> {
                        copyTree(uri, DocumentsContract.getTreeDocumentId(uri), temporary, 0);
                        if (!complete(temporary))
                            throw new IOException("Choose the folder containing all 36 extracted APB ROM files.");
                        DeviceBuild.checkDisc(this, temporary);
                    });
                } else if (request == EXPORT_LOG) {
                    try (InputStream in = new FileInputStream(logFile());
                         OutputStream out = getContentResolver().openOutputStream(uri)) {
                        if (out == null) throw new IOException("Cannot write the log.");
                        byte[] buffer = new byte[65536]; int n;
                        while ((n = in.read(buffer)) != -1) out.write(buffer, 0, n);
                    }
                }
                runOnUiThread(() -> { copying = false; update(); });
            } catch (Exception e) {
                String title = request == IMPORT ? "Could not copy the ROM folder" : "Could not save the log";
                runOnUiThread(() -> { copying = false; update(); message(title, explain(e)); });
            }
        }, "disc-copy").start();
    }
}
