package io.github.qilin1066.apb;

import android.app.ActivityManager;
import android.content.Context;
import android.os.storage.StorageManager;
import android.util.Log;
import java.io.BufferedInputStream;
import java.io.File;
import java.io.IOException;
import java.nio.channels.FileChannel;
import java.nio.channels.FileLock;
import java.nio.channels.OverlappingFileLockException;
import java.nio.charset.StandardCharsets;
import java.nio.file.Files;
import java.nio.file.FileVisitResult;
import java.nio.file.LinkOption;
import java.nio.file.NoSuchFileException;
import java.nio.file.SimpleFileVisitor;
import java.nio.file.Path;
import java.nio.file.StandardCopyOption;
import java.nio.file.StandardOpenOption;
import java.nio.file.attribute.BasicFileAttributes;
import java.util.ArrayList;
import java.util.Comparator;
import java.util.List;
import java.util.UUID;
import java.util.concurrent.ExecutionException;
import java.util.concurrent.ExecutorCompletionService;
import java.util.concurrent.ExecutorService;
import java.util.concurrent.Executors;
import java.util.concurrent.TimeUnit;
import java.util.function.Consumer;
import java.util.stream.Collectors;
import java.util.stream.Stream;
import java.util.zip.ZipEntry;
import java.util.zip.ZipInputStream;

final class DeviceBuild {
    // The CPU the app's libraries were installed for: ARM64 on a phone, x86_64 in CI's emulator
    // (the self-test APK). Everything the build compiles and links is for that CPU.
    private static final boolean X86_64 = System.getProperty("os.arch", "").contains("x86_64");
    private static final String TRIPLE = X86_64 ? "x86_64-linux-android" : "aarch64-linux-android";
    private static final String PLATFORM = TRIPLE + "33";

    private static final long BUILD_SPACE = 1024L << 20;      // the compiler's files and the build's (build_space_mb)

    // Android ends a program when memory runs out: 128 + SIGKILL's 9.
    static final class KilledException extends IOException {
        private static final long serialVersionUID = 1L;
        KilledException() {
            super("Android stopped the compiler because this device ran short of memory. Close your other apps, then tap Build game again: it goes on where it stopped.");
        }
    }

    private DeviceBuild() {}

    // Said before the work is begun, not when the device is full. What Android can free from other apps' caches counts.
    static void needSpace(Context context, File folder, long bytes, String what) throws IOException {
        long free = folder.getUsableSpace();
        StorageManager storage = context.getSystemService(StorageManager.class);
        UUID volume = null;
        try {
            volume = storage.getUuidForPath(folder);
            free = Math.max(free, storage.getAllocatableBytes(volume));
        } catch (IOException | RuntimeException e) {
            Log.w("QilinBuild", "Android doesn't say how much room it can make", e);
        }
        String text = shortfall(free, bytes, what);
        if (text != null) throw new IOException(text);
        try {
            if (volume != null) storage.allocateBytes(volume, bytes);
        } catch (IOException | RuntimeException e) {
            Log.w("QilinBuild", "Android didn't make room", e);   // the work itself says if the device fills
        }
    }

    // What is said when `free` (0: not known) isn't enough, or null.
    static String shortfall(long free, long bytes, String what) {
        if (free <= 0 || bytes <= free) return null;
        return what + " " + (bytes >> 20) + " MB of free space on this device, and " + (free >> 20) + " MB are free. Free some, then try again.";
    }

    static File tool(Context context, String name) {
        return new File(context.getApplicationInfo().nativeLibraryDir, "lib" + name + ".so");
    }

    static boolean installed(Context context) { return context.getPackageName().endsWith(".device"); }

    static File log(Context context) { return new File(context.getFilesDir(), "device-build.log"); }

    private static Path work(Context context) {
        return context.getDir("recompile", Context.MODE_PRIVATE).toPath();
    }

    static File library(Context context) { return work(context).resolve("libmain.so").toFile(); }

    private static String kitId(Context context) {
        File apk = new File(context.getApplicationInfo().sourceDir);
        return apk.getPath() + ":" + apk.length() + ":" + apk.lastModified();
    }

    private static String inputId(Context context) throws IOException {
        String selection = imageSelection(context);
        String apk = kitId(context);
        if (!selection.isEmpty()) apk += ":" + selection;
        File disc = DeviceRecipe.identityFile(context);
        File[] files = disc.listFiles(File::isFile);
        StringBuilder id = new StringBuilder(apk);
        if (files != null) {
            java.util.Arrays.sort(files);
            for (File file : files) id.append('\n').append(file.getName()).append(':')
                .append(file.length()).append(':').append(file.lastModified());
        }
        return id.toString();
    }

    private static String readText(Path file) throws IOException {
        return new String(Files.readAllBytes(file), StandardCharsets.UTF_8);
    }

    private static void writeText(Path file, String contents) throws IOException {
        Files.write(file, contents.getBytes(StandardCharsets.UTF_8));
    }

    // On the storage itself, not only in memory: a phone whose battery ends then still has it.
    private static void toStorage(Path file) throws IOException {
        try (FileChannel written = FileChannel.open(file, StandardOpenOption.WRITE)) {
            written.force(true);
        }
    }

    // Everything in a copy of the game.
    private static void allToStorage(Path root) throws IOException {
        List<Path> files;
        try (Stream<Path> all = Files.walk(root)) {
            files = all.filter(Files::isRegularFile).collect(Collectors.toList());
        }
        for (Path file : files) toStorage(file);
    }

    // What `complete` says: what the library was made from, and its size. One cut short (the battery ended just after
    // the build) counted as built, and the game ended as it started.
    private static String receipt(String input, File library) { return input + ":" + library.length(); }

    static final String COPY = "copy", BUILD = "build";
    private static boolean going;  // the work under way is this process's, not one that was cut off

    // What is under way (COPY, BUILD), null once it is over. Found again at the app's next start, the app was ended in it.
    static synchronized void underWay(Context context, String what) {
        Path marker = work(context).resolve("under-way");
        going = what != null;
        try {
            Files.deleteIfExists(marker);
            if (what == null) return;
            writeText(marker, what);
            toStorage(marker);
        } catch (IOException e) {
            Log.w("QilinBuild", "Cannot note what is under way", e);  // (the work itself goes on)
        }
    }

    // What the app was ended in the middle of, said once: null for nothing.
    static synchronized String cutOff(Context context) {
        Path marker = work(context).resolve("under-way");
        try {
            if (going || Files.notExists(marker)) return null;
            String what = readText(marker);
            Files.delete(marker);
            return what.equals(COPY) || what.equals(BUILD) && !ready(context) ? what : null;
        } catch (IOException e) {
            Log.w("QilinBuild", "Cannot read what was under way", e);
            return null;
        }
    }

    static boolean ready(Context context) {
        if (!installed(context)) return true;
        try {
            File built = library(context);
            return DeviceRecipe.identityFile(context).exists() && built.isFile() && built.length() > 0 &&
                   readText(work(context).resolve("complete")).equals(receipt(inputId(context), built));
        } catch (IOException e) {
            return false;
        }
    }

    private static boolean kitComplete(Path kit) {
        return presentFile(kit.resolve("runtime.a")) && presentFile(kit.resolve("builtins.a")) &&
               presentFile(kit.resolve("sysroot/usr/lib").resolve(TRIPLE).resolve("33/crtbegin_so.o")) &&
               Files.isDirectory(kit.resolve("sysroot/usr/include/c++/v1")) &&
               Files.isDirectory(kit.resolve("clang/include")) && Files.isDirectory(kit.resolve("include"));
    }

    private static boolean presentFile(Path path) {
        File file = path.toFile();
        return file.isFile() && file.length() > 0;
    }

    private static void unpack(Context context, Path kit) throws IOException {
        Path marker = kit.resolve("apk-version");
        String version = kitId(context);
        if (presentFile(marker) && readText(marker).equals(version) && kitComplete(kit)) return;
        // An interrupted extraction or an APK update can leave files the new kit no longer supplies.
        clearTree(kit);
        try (ZipInputStream zip = new ZipInputStream(new BufferedInputStream(
                context.getAssets().open("device-kit.zip")))) {
            for (ZipEntry entry = zip.getNextEntry(); entry != null; entry = zip.getNextEntry()) {
                Path output = kit.resolve(entry.getName()).normalize();
                if (!output.startsWith(kit) || output.equals(marker) || output.equals(kit))
                    throw new IOException("Invalid path in the compiler kit");
                if (entry.isDirectory()) Files.createDirectories(output);
                else {
                    Files.createDirectories(output.getParent());
                    Files.copy(zip, output, StandardCopyOption.REPLACE_EXISTING);
                }
            }
        }
        if (!kitComplete(kit)) throw new IOException("The compiler kit is incomplete. Reinstall the app.");
        ObjectKeys.writeId(tool(context, "qilin_clang").toPath(), kit);
        writeText(marker, version);
    }

    static void run(Context context, Path directory, String stage, List<String> args)
            throws IOException, InterruptedException {
        // The self-test APK runs each program under its tracer (selftest-trace.c): a call the system
        // call filter refuses is named in the log.
        File tracer = tool(context, "qilin_trace");
        if (BuildConfig.DEBUG && tracer.exists()) {
            List<String> traced = new ArrayList<>(args);
            traced.add(0, tracer.getPath());
            args = traced;
        }
        ProcessBuilder process = new ProcessBuilder(args);
        process.directory(directory.toFile());
        process.environment().put("TMPDIR", directory.toString());
        // An app has no home folder; zig's compiler wants one, and its caches, somewhere it can write.
        String home = context.getFilesDir().getPath();
        process.environment().put("HOME", home);
        process.environment().put("ZIG_GLOBAL_CACHE_DIR", home + "/zig-cache");
        process.environment().put("ZIG_LOCAL_CACHE_DIR", home + "/zig-cache");
        process.redirectErrorStream(true);
        process.redirectOutput(ProcessBuilder.Redirect.appendTo(log(context)));
        Files.write(log(context).toPath(), ("\n" + stage + "\n").getBytes(StandardCharsets.UTF_8),
            StandardOpenOption.CREATE, StandardOpenOption.APPEND);
        Process child;
        try {
            child = process.start();
        } catch (IOException e) {
            throw new IOException(stage + " could not start: " + e.getMessage(), e);
        }
        try {
            int code = child.waitFor();
            if (code == 128 + 9) throw new KilledException();
            if (code != 0) throw new IOException(stage + " failed (" + code + "). See the build log.");
        } catch (InterruptedException e) {
            child.destroyForcibly();
            // Keep the job directory and lock until the native process has actually stopped.
            for (;;) {
                try {
                    child.waitFor();
                    break;
                } catch (InterruptedException repeated) {
                    e.addSuppressed(repeated);
                }
            }
            Thread.currentThread().interrupt();
            throw e;
        }
    }

    interface Before { void run() throws IOException; }

    private static final int PAUSE = Integer.getInteger("qilin.pause", 5000);  // (shorter in tools/tests/android)

    // `run` for a step a build can't do without: one Android ended is started again a little later, twice at most.
    // `before` clears what the one before had begun to write.
    static void runAgain(Context context, Path directory, String stage, List<String> args, Before before)
            throws IOException, InterruptedException {
        for (int left = 2;; --left) {
            before.run();
            try {
                run(context, directory, stage, args);
                return;
            } catch (KilledException e) {
                if (left == 0) throw e;
                Files.write(log(context).toPath(), (stage + ": ended by Android; again\n").getBytes(StandardCharsets.UTF_8), StandardOpenOption.APPEND);
                Thread.sleep(PAUSE);
            }
        }
    }

    // An empty folder for a program to write to.
    static void emptyFolder(Path folder) throws IOException {
        clearTree(folder);
        Files.createDirectories(folder);
    }

    // The "message" of the last JSON answer `qilin identify --json` wrote to the build log, or null.
    static String lastIdentifyMessage(Context context) {
        try {
            return identifyMessage(readText(log(context).toPath()));
        } catch (IOException e) {
            return null;
        }
    }

    // The "message" string of the last identify answer in a log's text, unescaped as JSON; null if none.
    static String identifyMessage(String text) {
        final String key = "\"message\": \"";
        int at = text.lastIndexOf(key);
        if (at < 0) return null;
        StringBuilder out = new StringBuilder();
        for (int i = at + key.length(); i < text.length(); ++i) {
            char c = text.charAt(i);
            if (c == '"') return out.toString();
            if (c != '\\' || i + 1 >= text.length()) { out.append(c); continue; }
            char e = text.charAt(++i);
            if (e == 'n') out.append('\n');
            else if (e == 't') out.append('\t');
            else if (e == 'u' && i + 4 < text.length()) {
                try { out.append((char) Integer.parseInt(text.substring(i + 1, i + 5), 16)); } catch (NumberFormatException x) { return null; }
                i += 4;
            } else out.append(e);
        }
        return null;
    }

    static void checkDisc(Context context, File disc) throws IOException, InterruptedException {
        DeviceRecipe.checkDisc(context, work(context), disc);
    }

    interface LockedOperation {
        void run() throws IOException, InterruptedException;
    }

    private static void withBuildLock(Path root, LockedOperation operation) throws IOException, InterruptedException {
        try (FileChannel channel = FileChannel.open(root.resolve("build.lock"),
                StandardOpenOption.CREATE, StandardOpenOption.WRITE);
             FileLock lock = channel.tryLock()) {
            if (lock == null) throw new IOException("A build or game import is already running.");
            operation.run();
        } catch (OverlappingFileLockException e) {
            throw new IOException("A build or game import is already running.", e);
        }
    }

    private static String imageSelection(Context context) throws IOException {
        try {
            String selection = readText(work(context).resolve("image-selection"));
            if (!selection.matches("[01]:[0-9a-f-]{36}")) throw new IOException("Invalid imported game selection.");
            return selection;
        } catch (NoSuchFileException e) {
            return "";  // An image installed before imports used two destinations.
        }
    }

    private static Path imagePath(File original, String selection) {
        Path primary = original.toPath();
        return selection.startsWith("1:") ? primary.resolveSibling(".qilin-alternate").resolve(primary.getFileName()) : primary;
    }

    static File importedImage(Context context, File original) {
        try {
            return imagePath(original, imageSelection(context)).toFile();
        } catch (IOException e) {
            Log.w("QilinImport", "Cannot read the imported game selection", e);
            return work(context).resolve("unavailable-image").toFile();
        }
    }

    interface ImportCopy {
        void copy(File temporary) throws IOException, InterruptedException;
    }

    static void importImage(Context context, File original, String stagingName, ImportCopy copy)
            throws IOException, InterruptedException {
        Path root = work(context);
        withBuildLock(root, () -> {
            String selection = imageSelection(context);
            Path active = imagePath(original, selection);
            String nextSelection = (selection.startsWith("1:") ? "0:" : "1:") + UUID.randomUUID();
            Path next = imagePath(original, nextSelection);
            Path staged = next.resolveSibling(stagingName);
            Path receipt = root.resolve("image-selection.pending");
            Files.createDirectories(next.getParent());
            clearTree(staged);
            clearTree(next);

            boolean copied = false;
            try {
                copy.copy(staged.toFile());
                if (!Files.isDirectory(staged) && !presentFile(staged))
                    throw new IOException("The game copy is empty or missing.");
                allToStorage(staged);  // before the copy in use now is removed
                Files.move(staged, next, StandardCopyOption.ATOMIC_MOVE);
                copied = true;
                writeText(receipt, nextSelection);
                toStorage(receipt);
                Files.move(receipt, root.resolve("image-selection"), StandardCopyOption.ATOMIC_MOVE, StandardCopyOption.REPLACE_EXISTING);
            } catch (IOException | InterruptedException | RuntimeException error) {
                discardFailedImport(staged, error);
                discardFailedImport(receipt, error);
                if (copied) discardFailedImport(next, error);
                throw error;
            }
            try {
                clearTree(active);
            } catch (IOException e) {
                Log.w("QilinImport", "Cannot remove the previous game copy", e);
            }
        });
    }

    // Takes the disc's copy and the build off this device, to free its storage. The saves (files/qilin) stay, and the
    // same disc chosen again finds them.
    static void removeGame(Context context, File original) throws IOException, InterruptedException {
        Path root = work(context);
        withBuildLock(root, () -> {
            // (The build's receipt first: cut off part way, what is left isn't taken for a game that is ready.)
            for (String built : List.of("complete", "libmain.so", "job", "objects")) clearTree(root.resolve(built));
            clearTree(imagePath(original, "0:"));
            clearTree(imagePath(original, "1:"));
            Files.deleteIfExists(root.resolve("image-selection"));
        });
    }

    private static void discardFailedImport(Path file, Exception failure) {
        try {
            clearTree(file);
        } catch (IOException error) {
            failure.addSuppressed(error);
        }
    }

    static void build(Context context, Consumer<String> progress) throws IOException, InterruptedException {
        Path root = work(context);
        withBuildLock(root, () -> {
            if (!ready(context)) buildLocked(context, root, progress);
        });
    }

    private static void clearTree(Path root) throws IOException {
        if (Files.notExists(root, LinkOption.NOFOLLOW_LINKS)) return;
        Files.walkFileTree(root, new SimpleFileVisitor<Path>() {
            @Override public FileVisitResult visitFile(Path file, BasicFileAttributes attributes) throws IOException {
                Files.delete(file);
                return FileVisitResult.CONTINUE;
            }

            @Override public FileVisitResult postVisitDirectory(Path directory, IOException error) throws IOException {
                if (error != null) throw error;
                Files.delete(directory);
                return FileVisitResult.CONTINUE;
            }
        });
    }

    private static final class BuildJob implements AutoCloseable {
        private final Path stage;

        BuildJob(Path stage) throws IOException {
            clearTree(stage);
            this.stage = Files.createDirectory(stage);
        }

        @Override public void close() throws IOException {
            clearTree(stage);
        }
    }

    // The sources compiled and linked with the runtime into libmain.so in the stage folder: the same
    // steps for the game's generated code and for the self-test (which keeps nothing: cache is null).
    private static Path compileAndLink(Context context, Path kit, Path stage, Path generated, List<Path> sources, ObjectCache cache,
            Consumer<String> progress) throws IOException, InterruptedException {
        String clang = tool(context, "qilin_clang").getPath();
        Path include = kit.resolve("sysroot/usr/include");
        List<String> flags = new ArrayList<>(List.of("clang", "--target=" + PLATFORM,
            "-std=c++23", "-O2", "-DNDEBUG", "-fPIC", "-ffp-contract=off", "-w", "-nostdinc",
            "-isystem", include.resolve("c++/v1").toString(),
            "-isystem", kit.resolve("clang/include").toString(),
            "-isystem", include.resolve(TRIPLE).toString(), "-isystem", include.toString(),
            "-I", kit.resolve("include").toString(), "-I", generated.toString()));
        flags.addAll(DeviceRecipe.compilerFlags());
        // Compiled files are kept, each known by all that went into it (ObjectKeys), so a build that was stopped goes on
        // where it was, and one after an update of the app compiles only what the update changed.
        ObjectKeys keys = cache == null ? null : new ObjectKeys(flags, kit, generated);
        String[] objects = new String[sources.size()];
        List<Compile> missing = new ArrayList<>();
        for (int i = 0; i < sources.size(); ++i) {
            String key = keys == null ? null : keys.key(sources.get(i));
            Path kept = key == null ? null : cache.find(key);
            Path object = kept != null ? kept : stage.resolve("chunk-" + i + ".o");
            objects[i] = object.toString();
            if (kept != null) continue;
            List<String> command = new ArrayList<>(List.of(clang));
            command.addAll(flags);
            command.addAll(List.of("-c", sources.get(i).toString(), "-o", object.toString()));
            missing.add(new Compile(i, command, object, key, Files.size(sources.get(i))));
        }
        compileAll(context, stage, missing, objects, cache, progress);
        progress.accept("Linking the game runtime…");
        Path abiLib = kit.resolve("sysroot/usr/lib").resolve(TRIPLE);
        Path apiLib = abiLib.resolve("33");
        Path output = stage.resolve("libmain.so");
        List<String> link = new ArrayList<>(List.of(clang, "ld.lld", "-m", X86_64 ? "elf_x86_64" : "aarch64linux",
            "-shared", "--no-undefined", "--eh-frame-hdr"));
        if (!X86_64) link.add("--fix-cortex-a53-843419");
        link.addAll(List.of("-z", "now", "-z", "relro", "-z", "max-page-size=16384", "-soname", "libmain.so",
            "-o", output.toString(), apiLib.resolve("crtbegin_so.o").toString()));
        link.addAll(List.of(objects));
        link.addAll(List.of("--whole-archive", kit.resolve("runtime.a").toString(),
            "--no-whole-archive", "-L" + apiLib, "-L" + abiLib,
            "-landroid", "-llog", "-lOpenSLES", "--start-group", "-l:libc++_static.a",
            "-l:libc++abi.a", "-l:libunwind.a", kit.resolve("builtins.a").toString(),
            "--end-group", "-ldl", "-lm", "-lc", apiLib.resolve("crtend_so.o").toString()));
        try {
            runAgain(context, stage, "Native linker", link, () -> Files.deleteIfExists(output));
        } catch (KilledException e) {
            throw e;
        } catch (IOException e) {
            // One of the kept files may be damaged: the next build makes them all again. (Not for want of room.)
            if (cache != null && stage.toFile().getUsableSpace() > 32L << 20) clearTree(work(context).resolve("objects"));
            throw e;
        }
        if (cache != null) cache.trim();  // (what an earlier version or another ROM set left)
        return output;
    }

    private static final class Compile {
        final int index;
        final List<String> command;
        final Path made;   // where the compiler writes it
        final String key;  // what it is kept by; null: it isn't
        final long size;   // its source's

        Compile(int index, List<String> command, Path made, String key, long size) {
            this.index = index;
            this.command = command;
            this.made = made;
            this.key = key;
            this.size = size;
        }
    }

    // Runs every compile, the largest first, several at once: as many as the free memory holds (CompileRoom), and two
    // of the processor's cores stay free for the system. The first that fails stops the rest. Those Android ended for
    // want of memory run again, one at a time.
    private static void compileAll(Context context, Path stage, List<Compile> compiles, String[] objects, ObjectCache cache,
            Consumer<String> progress)
            throws IOException, InterruptedException {
        if (compiles.isEmpty()) return;
        ActivityManager.MemoryInfo memory = new ActivityManager.MemoryInfo();
        context.getSystemService(ActivityManager.class).getMemoryInfo(memory);
        CompileRoom room = new CompileRoom(memory.lowMemory ? 0 : memory.availMem - memory.threshold);
        compiles.sort(Comparator.comparingLong((Compile compile) -> -compile.size));
        int jobs = room.atOnce(compiles.get(compiles.size() / 2).size, Math.min(Runtime.getRuntime().availableProcessors() - 2, compiles.size()));
        List<Compile> killed = compilePass(context, stage, compiles, room, jobs, objects, cache, progress);
        if (!killed.isEmpty() && jobs > 1) killed = compilePass(context, stage, killed, room, 1, objects, cache, progress);
        if (!killed.isEmpty()) throw new KilledException();
    }

    // Returns the compiles Android ended.
    private static List<Compile> compilePass(Context context, Path stage, List<Compile> compiles, CompileRoom room, int jobs, String[] objects,
            ObjectCache cache, Consumer<String> progress) throws IOException, InterruptedException {
        List<Compile> killed = new ArrayList<>();
        ExecutorService pool = Executors.newFixedThreadPool(jobs);
        try {
            ExecutorCompletionService<Compile> finished = new ExecutorCompletionService<>(pool);
            for (Compile compile : compiles)
                finished.submit(() -> {
                    int taken = room.enter(compile.size);
                    boolean ended = false;
                    try {
                        run(context, stage, "Native compilation", compile.command);
                    } catch (KilledException e) {
                        ended = true;
                        Files.deleteIfExists(compile.made);
                        return compile;
                    } finally {
                        room.leave(taken, ended);
                    }
                    if (compile.key != null) objects[compile.index] = cache.keep(compile.key, compile.made).toString();
                    return null;
                });
            for (int left = compiles.size(); left > 0; --left) {
                progress.accept("Compiling the game… " + (objects.length - left - killed.size()) + " of " + objects.length + " files done");
                Compile ended = finished.take().get();
                if (ended != null) killed.add(ended);
            }
        } catch (ExecutionException e) {
            Throwable cause = e.getCause();
            if (cause instanceof IOException) throw (IOException) cause;
            if (cause instanceof InterruptedException) throw (InterruptedException) cause;
            throw new IOException(cause);
        } finally {
            // Stopped or failed: the compilers still running are ended, and waited for, before their folder is cleared.
            pool.shutdownNow();
            boolean interrupted = false;
            while (true) {
                try {
                    if (pool.awaitTermination(1, TimeUnit.MINUTES)) break;
                } catch (InterruptedException e) {
                    interrupted = true;
                }
            }
            if (interrupted) Thread.currentThread().interrupt();
        }
        return killed;
    }

    // The toolchain on this device, end to end, on a program that isn't the game: the recompiler and
    // the compiler started from this app's process (Android's system call filter applies to it, not
    // to a debugging shell's), then the kit's stand-in for the generated code (link_check.cpp, which
    // CI also links) compiled and linked with the runtime as a build does it. CI runs it in an
    // emulator (a debug APK, LauncherActivity's qilin.selftest extra); no game data is needed.
    static void selfTest(Context context, Consumer<String> progress) throws IOException, InterruptedException {
        Path root = work(context);
        withBuildLock(root, () -> {
            writeText(log(context).toPath(), "Self-test\n");
            Path kit = root.resolve("kit");
            unpack(context, kit);
            try (BuildJob job = new BuildJob(root.resolve("selftest"))) {
                run(context, job.stage, "Self-test compiler version", List.of(tool(context, "qilin_clang").getPath(), "version"));
                run(context, job.stage, "Self-test recompiler version", List.of(tool(context, "qilin_lift").getPath(), "--version"));
                Path generated = Files.createDirectory(job.stage.resolve("generated"));
                Path source = generated.resolve("link_check.cpp");
                Files.copy(kit.resolve("selftest/link_check.cpp"), source);
                Path output = compileAndLink(context, kit, job.stage, generated, List.of(source), null, progress);
                if (Files.size(output) == 0) throw new IOException("The self-test linked an empty library.");
            }
        });
    }

    private static void buildLocked(Context context, Path root, Consumer<String> progress)
            throws IOException, InterruptedException {
        Path kit = root.resolve("kit");
        Path done = root.resolve("complete");
        String input = inputId(context);
        writeText(log(context).toPath(), "Preparing the game on this device\n");
        File disc = DeviceRecipe.input(context);
        progress.accept("Checking your game image…");
        checkDisc(context, disc);
        progress.accept("Preparing compiler files…");
        if (!kitComplete(kit)) needSpace(context, root.toFile(), BUILD_SPACE, "Building the game needs");
        unpack(context, kit);
        try (BuildJob job = new BuildJob(root.resolve("job"))) {
            Path stage = job.stage;
            Path generated = Files.createDirectory(stage.resolve("generated"));
            progress.accept("Recompiling your game image…");
            DeviceRecipe.generate(context, disc, kit, stage, generated);
            List<Path> sources;
            try (Stream<Path> entries = Files.walk(generated)) {
                sources = entries.filter(file -> file.toString().endsWith(".cpp")).sorted()
                    .collect(Collectors.toList());
            }
            if (sources.size() < 2) throw new IOException("The recompiler did not generate game code.");
            Path output = compileAndLink(context, kit, stage, generated, sources, new ObjectCache(root.resolve("objects")), progress);
            if (!input.equals(inputId(context))) throw new IOException("The game image changed during compilation.");
            toStorage(output);  // (before it is read-only)
            if (Files.size(output) == 0 || !output.toFile().setReadOnly())
                throw new IOException("Could not make the game runtime read-only.");
            Path receipt = stage.resolve("complete");
            writeText(receipt, receipt(input, output.toFile()));
            toStorage(receipt);
            Files.deleteIfExists(done);
            Files.move(output, library(context).toPath(), StandardCopyOption.REPLACE_EXISTING,
                StandardCopyOption.ATOMIC_MOVE);
            Files.move(receipt, done, StandardCopyOption.ATOMIC_MOVE);
        }
    }
}
