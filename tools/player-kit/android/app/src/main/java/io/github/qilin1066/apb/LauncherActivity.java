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
    private static final int IMPORT = 1, EXPORT_LOG = 2, BACK_UP = 3, RESTORE = 4, NOTIFY = 5;
    private static final long COPY_LIMIT = 256L << 20;
    // What a failure says to the player: a full device in plain words, not the system's errno text.
    static String explain(Exception e) {
        String text = e.getMessage() != null ? e.getMessage() : e.toString();
        for (Throwable t = e; t != null; t = t.getCause()) {
            String m = t.getMessage();
            if (m != null && (m.contains("ENOSPC") || m.contains("No space left")))
                return "This device ran out of storage space. Free some space (the build needs a few hundred MB) and try again.";
        }
        if (LostSource.is(e)) return LostSource.TEXT;
        if (e instanceof DocumentTree.TooLarge)
            return text + " Choose the folder holding the 36 files of your APB ROM set, not a folder of many games.";
        return text;
    }
    private Button play, choose, log, backUp, restore, remove, stop;
    private boolean copying, building;
    private Thread work;                  // the copy or build going on, for Stop
    private volatile boolean stopping;
    private boolean shown, resumed;
    private static LauncherActivity current;
    private static String[] unseen;       // a message (title, text) no screen was there to show; main thread only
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
    private int vulkanVersion() {
        for (FeatureInfo f : getPackageManager().getSystemAvailableFeatures())
            if (PackageManager.FEATURE_VULKAN_HARDWARE_VERSION.equals(f.name)) return f.version;
        return 0;
    }
    private void pick(Intent intent, int request) {
        try {
            startActivityForResult(intent, request);
        } catch (android.content.ActivityNotFoundException e) {
            message("No file picker", "This device has no app to choose files with. Install a file manager that can, then try again.");
        }
    }
    private String title() { return getString(R.string.app_name); }
    @Override public void onCreate(Bundle state) {
        super.onCreate(state);
        LinearLayout view = new LinearLayout(this);
        view.setOrientation(LinearLayout.VERTICAL);
        int pad = Math.round(20 * getResources().getDisplayMetrics().density);
        view.setPadding(pad, pad, pad, pad);
        TextView name = new TextView(this);
        name.setText(Say.it(this, title())); name.setTextSize(28);
        name.setTypeface(null, android.graphics.Typeface.BOLD); view.addView(name);
        TextView notice = new TextView(this);
        notice.setText(Say.it(this, "Experimental Android build\nAndroid 13+ · ARM64 · Vulkan 1.3"));
        notice.setTextSize(14); notice.setPadding(0, 8, 0, pad); view.addView(notice);
        status = new TextView(this); status.setTextSize(18);
        status.setTypeface(null, android.graphics.Typeface.BOLD); view.addView(status);
        TextView instruction = new TextView(this);
        instruction.setText(Say.it(this, "Select the folder containing all 36 extracted files from your APB ROM set. "
            + "APB Arcade copies that folder and builds the game on this device."));
        instruction.setPadding(0, 8, 0, 12); view.addView(instruction);
        choose = new Button(this); choose.setAllCaps(false); view.addView(choose);
        choose.setOnClickListener(v -> pick(new Intent(Intent.ACTION_OPEN_DOCUMENT_TREE), IMPORT));
        play = new Button(this); play.setText(Say.it(this, "Play")); play.setAllCaps(false); view.addView(play);
        play.setOnClickListener(v -> {
            if (DeviceBuild.ready(this)) startGame(80);
            else buildGame();
        });
        stop = new Button(this); stop.setText(Say.it(this, "Stop")); stop.setAllCaps(false); view.addView(stop);
        stop.setOnClickListener(v -> {
            if (work == null) return;
            stopping = true;
            stop.setEnabled(false);
            status.setText(Say.it(this, "Stopping…"));
            work.interrupt();
        });
        Button help = new Button(this);
        help.setText(Say.it(this, "Setup help"));
        view.addView(help);
        help.setOnClickListener(v -> message("APB Arcade",
            "Import your own extracted APB ROM set. Play it by touch or with a game controller."));
        log = new Button(this); log.setText(Say.it(this, "Save troubleshooting log")); log.setAllCaps(false); view.addView(log);
        log.setOnClickListener(v -> {
            if (!logFile().isFile()) { message("No log yet", "Start the game first."); return; }
            pick(new Intent(Intent.ACTION_CREATE_DOCUMENT).setType("text/plain")
                .addCategory(Intent.CATEGORY_OPENABLE).putExtra(Intent.EXTRA_TITLE, logFile().getName()), EXPORT_LOG);
        });
        backUp = new Button(this); backUp.setText(Say.it(this, "Back up saves")); backUp.setAllCaps(false); view.addView(backUp);
        backUp.setOnClickListener(v -> {
            if (SaveBackup.saved(getFilesDir()) == null) { message("No saves yet", "No high scores have been saved on this device."); return; }
            pick(new Intent(Intent.ACTION_CREATE_DOCUMENT).setType("application/zip")
                .addCategory(Intent.CATEGORY_OPENABLE).putExtra(Intent.EXTRA_TITLE, "APB saves.zip"), BACK_UP);
        });
        restore = new Button(this); restore.setText(Say.it(this, "Restore saves")); restore.setAllCaps(false); view.addView(restore);
        restore.setOnClickListener(v -> new AlertDialog.Builder(this).setTitle(Say.it(this, "Restore saves"))
            .setMessage(Say.it(this, "Choose a zip made with \"Back up saves\". Its high scores take the place of the ones on this device, which are kept beside them."))
            .setPositiveButton(Say.it(this, "Choose"), (d, w) -> pick(new Intent(Intent.ACTION_OPEN_DOCUMENT).setType("*/*")
                .addCategory(Intent.CATEGORY_OPENABLE), RESTORE))
            .setNegativeButton(Say.it(this, "Cancel"), null).show());
        remove = new Button(this); remove.setText(Say.it(this, "Remove the game from this device…")); remove.setAllCaps(false); view.addView(remove);
        remove.setOnClickListener(v -> new AlertDialog.Builder(this).setTitle(Say.it(this, "Remove the game?"))
            .setMessage(Say.it(this, "The ROM set's copy and the build are taken off this device. The saves are kept: "
                + "choose the ROM folder again to play on where you were."))
            .setPositiveButton(Say.it(this, "Remove"), (d, w) -> removeGame())
            .setNegativeButton(Say.it(this, "Cancel"), null).show());
        android.widget.ScrollView scroll = new android.widget.ScrollView(this);
        scroll.addView(view); setContentView(scroll);
        // Android 15 draws apps under the status bar, the navigation bar and a camera's cut-out.
        scroll.setOnApplyWindowInsetsListener((v, insets) -> {
            android.graphics.Insets bars = insets.getInsets(
                android.view.WindowInsets.Type.systemBars() | android.view.WindowInsets.Type.displayCutout());
            v.setPadding(bars.left, bars.top, bars.right, bars.bottom);
            return android.view.WindowInsets.CONSUMED;
        });
        if (android.os.Build.VERSION.SDK_INT >= 35) {  // the bars' own icons, white on this light screen
            int dark = android.view.WindowInsetsController.APPEARANCE_LIGHT_STATUS_BARS
                | android.view.WindowInsetsController.APPEARANCE_LIGHT_NAVIGATION_BARS;
            getWindow().getInsetsController().setSystemBarsAppearance(dark, dark);
        }
        current = this;
        update();
        if (unseen != null) {
            String[] text = unseen;
            unseen = null;
            message(text[0], text[1]);
        }
        String cut = DeviceBuild.cutOff(this);
        if (cut != null) message(cut.equals(DeviceBuild.BUILD) ? "The build was cut off" : "The copy was cut off",
            "Android ended the app before it was done: the app was closed, the phone restarted or memory ran short. "
            + (cut.equals(DeviceBuild.BUILD) ? "Tap Build game: it goes on where it was." : "Choose your ROM folder again to copy it."));
        // CI's check of the toolchain in an emulator (a debug APK only): see DeviceBuild.selfTest.
        // Once per launch: not again when the activity is recreated (a rotation, say).
        if (BuildConfig.DEBUG && state == null && getIntent().getBooleanExtra("qilin.selftest", false)) selfTest();
    }
    // Back from the game or another app: the build may have been removed, the folder changed.
    @Override protected void onResume() {
        super.onResume();
        resumed = true;
        update();
        status.postDelayed(this::tellGameExit, 1000);  // (Android notes a process's end a moment after it)
    }
    @Override protected void onPause() {
        play.removeCallbacks(waiting);
        resumed = false;
        super.onPause();
    }
    @Override protected void onStart() {
        super.onStart();
        shown = true;
        WorkService.seen(this);
    }
    @Override protected void onStop() {
        shown = false;
        super.onStop();
    }
    @Override protected void onDestroy() {
        if (current == this) current = null;
        super.onDestroy();
    }
    // A game that has just stopped by itself, said once.
    private void tellGameExit() {
        if (!resumed) return;
        java.util.List<android.app.ApplicationExitInfo> runs = GameExit.last(this);
        if (runs.isEmpty()) return;
        android.app.ApplicationExitInfo run = runs.get(0);
        android.content.SharedPreferences told = getSharedPreferences("launcher", MODE_PRIVATE);
        if (run.getTimestamp() <= told.getLong("exit", 0)) return;
        told.edit().putLong("exit", run.getTimestamp()).apply();
        String text = GameExit.text(run.getReason(), run.getStatus(), run.getImportance());
        if (!text.isEmpty() && System.currentTimeMillis() - run.getTimestamp() < 10 * 60 * 1000) message("The game stopped", text);
    }
    // A copy or a build goes on while the player is in another app (WorkService), and can be stopped.
    // `kind`: DeviceBuild.COPY or BUILD, told at the next start should Android end the app in the middle of it.
    private void begin(String what, String kind, Runnable job, String thread) {
        stopping = false;
        if (checkSelfPermission(android.Manifest.permission.POST_NOTIFICATIONS) != PackageManager.PERMISSION_GRANTED)
            requestPermissions(new String[] { android.Manifest.permission.POST_NOTIFICATIONS }, NOTIFY);
        WorkService.begin(getApplicationContext(), what);
        work = new Thread(() -> {
            DeviceBuild.underWay(this, kind);
            try {
                job.run();
            } finally {
                DeviceBuild.underWay(this, null);
            }
        }, thread);
        update();
        status.setText(Say.it(this, what));
        work.start();
    }
    private void say(String what) {
        runOnUiThread(() -> {
            if (work == null || stopping) return;
            status.setText(Say.it(this, what));
            WorkService.say(what);
        });
    }
    // `failed`: null when all went well. On the main thread.
    private void finished(String failure, String done, Exception failed) {
        boolean stopped = stopping;
        copying = building = stopping = false;
        work = null;
        WorkService.end();
        update();
        if (stopped && failed != null) return;
        String title = failed == null ? title() : failure, text = failed == null ? done : explain(failed);
        if (!shown) WorkService.done(getApplicationContext(), title, text);
        if (failed != null) message(title, text);
    }
    private void selfTest() {
        building = true; update();
        new Thread(() -> {
            String result;
            try {
                DeviceBuild.selfTest(this, value -> runOnUiThread(() -> status.setText(Say.it(this, value))));
                result = "SELFTEST OK\n";
            } catch (Exception e) {
                result = "SELFTEST FAILED: " + e + "\n";
            }
            try {
                java.nio.file.Files.write(DeviceBuild.log(this).toPath(), result.getBytes(java.nio.charset.StandardCharsets.UTF_8),
                    java.nio.file.StandardOpenOption.CREATE, java.nio.file.StandardOpenOption.APPEND);
            } catch (IOException ignored) {}
            String shown = result.trim();
            runOnUiThread(() -> { building = false; update(); status.setText(Say.it(this, shown)); });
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
    // The game was built here and its disc's copy is on the shared storage, which Android doesn't give now. The app
    // asked for the disc again, as if it had never been there.
    private boolean storageAway() {
        return getExternalFilesDir(null) == null && DeviceBuild.library(this).isFile();
    }
    static final String STORAGE_AWAY = "The device's storage isn't available right now, and the game is on it. If this stays so, restart the device.";
    private void update() {
        choose.setEnabled(!copying && !building);
        stop.setVisibility(work != null ? android.view.View.VISIBLE : android.view.View.GONE);
        stop.setEnabled(!stopping);
        for (Button button : new Button[] { log, backUp, restore, remove }) button.setEnabled(!copying && !building);
        if (copying || building) { play.setEnabled(false); return; }  // (its progress stays shown)
        int vulkan = vulkanVersion();
        boolean supported = VulkanSupport.enough(vulkan);
        boolean imported = complete(gameFolder(this));
        remove.setVisibility(imported ? android.view.View.VISIBLE : android.view.View.GONE);
        boolean ready = imported && DeviceBuild.ready(this), away = !imported && storageAway();
        if (away) choose.setEnabled(false);
        status.setText(Say.it(this, !supported ? VulkanSupport.status(vulkan)
            : ready ? "Ready to play" : imported ? "Ready to build on this device" : away ? STORAGE_AWAY : "Choose your ROM folder to get started"));
        choose.setText(Say.it(this, imported ? "Change game folder" : "Choose game folder"));
        play.setText(Say.it(this, ready ? "Play" : "Build game"));
        play.setEnabled(supported && imported);
    }
    private void removeGame() {
        if (building || copying) return;
        if (gameRunning()) { message("The game is still open", "Quit it first, then remove it."); return; }
        copying = true;
        update();
        status.setText(Say.it(this, "Removing the game…"));
        new Thread(() -> {
            Exception failed = null;
            try {
                DeviceBuild.removeGame(this, importDestination(this));
            } catch (Exception e) {
                failed = e;
            }
            Exception result = failed;
            runOnUiThread(() -> {
                copying = false;
                update();
                if (current != null && current != this) current.update();
                if (result != null) message("Could not remove the game", explain(result));
            });
        }, "game-remove").start();
    }
    private void buildGame() {
        if (building || copying) return;
        building = true;
        begin("Preparing the build…", DeviceBuild.BUILD, () -> {
            Exception failed = null;
            try {
                DeviceBuild.build(this, this::say);
            } catch (Exception e) {
                failed = e;
            }
            Exception result = failed;
            runOnUiThread(() -> finished("Could not build the game", "The game is built: ready to play.", result));
        }, "game-build");
    }

    private Runnable waiting;  // for the last game's end

    // The game just left takes some seconds to end (its save is written last), and one started in its process
    // meanwhile ended with it: that end is waited for, eight seconds at most.
    // Play is off from here: a second tap before the game's screen came up started a second game activity,
    // which SDL refuses by ending the process, the first game with it.
    private void startGame(int looks) {
        waiting = null;
        if (copying || building) return;
        play.setEnabled(false);
        if (looks > 0 && gameRunning()) {
            status.setText(Say.it(this, "The last game is still ending…"));
            waiting = () -> startGame(looks - 1);
            play.postDelayed(waiting, 100);
            return;
        }
        startActivity(new Intent(this, GameActivity.class));
    }

    // The game writes its high scores as it ends: put back under it, they would be lost again.
    private boolean gameRunning() {
        android.app.ActivityManager manager = getSystemService(android.app.ActivityManager.class);
        java.util.List<android.app.ActivityManager.RunningAppProcessInfo> all = manager.getRunningAppProcesses();
        return all != null && all.stream().anyMatch(p -> p.processName.endsWith(":game"));
    }
    private void message(String title, String text) {
        // (A build or copy that ends after the player left this screen: there's no window to show
        // it in, and show() would throw and end the whole app. The next screen says it.)
        if (isFinishing() || isDestroyed()) {
            if (current != null && current != this && !current.isFinishing()) { current.update(); current.message(title, text); }
            else unseen = new String[] { title, text };
            return;
        }
        new AlertDialog.Builder(this).setTitle(Say.it(this, title)).setMessage(Say.it(this, text)).setPositiveButton("OK", null).show();
    }
    private long copyTree(Uri tree, String id, File into, long copied) throws IOException {
        // An APB ROM set is under 2 MB; every revision side by side, well under 64.
        return DocumentTree.copy(getContentResolver(), tree, id, into, copied, true, 64L << 20, COPY_LIMIT,
            total -> say("Preparing your game… " + (total >> 20) + " MB copied"));
    }
    @Override protected void onActivityResult(int request, int result, Intent data) {
        super.onActivityResult(request, result, data);
        if (result != RESULT_OK || data == null || data.getData() == null) return;
        if (copying) return;
        Uri uri = data.getData();
        if (request == RESTORE && gameRunning()) { message("The game is running", "Leave the game first, then restore your saves."); return; }
        copying = true;
        if (request == IMPORT) {
            begin("Copying the game…", DeviceBuild.COPY, () -> {
                Exception failed = null;
                try {
                    DeviceBuild.importImage(this, importDestination(this), "disc.importing", temporary -> {
                        copyTree(uri, DocumentsContract.getTreeDocumentId(uri), temporary, 0);
                        if (!complete(temporary))
                            throw new IOException("Choose the folder containing all 36 extracted APB ROM files.");
                        DeviceBuild.checkDisc(this, temporary);
                    });
                } catch (Exception e) {
                    failed = e;
                }
                Exception outcome = failed;
                runOnUiThread(() -> finished("Could not copy the ROM folder", "The ROM set is copied: ready to build.", outcome));
            }, "disc-copy");
            return;
        }
        update();
        status.setText(Say.it(this, request == EXPORT_LOG ? "Exporting log…"
            : request == BACK_UP ? "Backing up your saves…" : "Restoring your saves…"));
        new Thread(() -> {
            try {
                if (request == EXPORT_LOG) {
                    try (InputStream in = new FileInputStream(logFile());
                         OutputStream out = getContentResolver().openOutputStream(uri)) {
                        if (out == null) throw new IOException("Cannot write the log.");
                        byte[] buffer = new byte[65536]; int n;
                        while ((n = in.read(buffer)) != -1) out.write(buffer, 0, n);
                    }
                } else if (request == BACK_UP) {
                    // Made whole first: a save that can't be read mustn't empty the file chosen, often the last backup.
                    java.io.ByteArrayOutputStream made = new java.io.ByteArrayOutputStream();
                    SaveBackup.write(getFilesDir(), made);
                    try (OutputStream out = getContentResolver().openOutputStream(uri, "wt")) {
                        if (out == null) throw new IOException("Cannot write the backup.");
                        made.writeTo(out);
                    }
                } else if (request == RESTORE) {
                    try (InputStream in = getContentResolver().openInputStream(uri)) {
                        if (in == null) throw new IOException("Cannot read the file.");
                        SaveBackup.restore(getFilesDir(), SaveBackup.read(in));
                    }
                }
                runOnUiThread(() -> {
                    copying = false; update();
                    if (request == BACK_UP) message("Saves backed up", "Keep a copy of the file somewhere other than this device.");
                    if (request == RESTORE) message("Saves restored", "The next start of the game has them.");
                });
            } catch (Exception e) {
                String title = request == EXPORT_LOG ? "Could not save the log"
                    : request == BACK_UP ? "Could not back up the saves" : "Could not restore the saves";
                runOnUiThread(() -> { copying = false; update(); message(title, explain(e)); });
            }
        }, "files").start();
    }
}
