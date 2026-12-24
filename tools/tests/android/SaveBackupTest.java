package io.github.qilin1066.apb;

import java.io.ByteArrayInputStream;
import java.io.ByteArrayOutputStream;
import java.io.File;
import java.io.IOException;
import java.nio.file.Files;
import java.nio.file.Path;
import java.util.Arrays;
import java.util.zip.ZipEntry;
import java.util.zip.ZipOutputStream;

// The Android app's save backup, on a PC with no Android (tools/tests/android/run.sh).
final class SaveBackupTest {
    private static void check(String what, boolean ok) {
        if (!ok) throw new AssertionError(what);
    }
    private static boolean refused(byte[] file) {
        try { SaveBackup.read(new ByteArrayInputStream(file)); return false; } catch (IOException e) { return true; }
    }
    private static byte[] zip(String name, byte[] contents) throws IOException {
        ByteArrayOutputStream bytes = new ByteArrayOutputStream();
        try (ZipOutputStream zip = new ZipOutputStream(bytes)) {
            zip.putNextEntry(new ZipEntry("notes.txt"));
            zip.closeEntry();
            zip.putNextEntry(new ZipEntry(name));
            zip.write(contents);
            zip.closeEntry();
        }
        return bytes.toByteArray();
    }

    public static void main(String[] arguments) throws Exception {
        File files = new File(arguments[0]);
        Path folder = SaveBackup.data(files).toPath();
        byte[] first = new byte[SaveBackup.SIZE], second = new byte[SaveBackup.SIZE];
        Arrays.fill(first, (byte) 0x11);
        Arrays.fill(second, (byte) 0x22);

        check("nothing saved yet", SaveBackup.saved(files) == null);
        Files.createDirectories(folder);
        Files.write(folder.resolve("eeprom.bin.bak"), first);
        Files.write(folder.resolve("eeprom.bin"), new byte[3]);
        check("a damaged save's backup", SaveBackup.saved(files).getName().equals("eeprom.bin.bak"));
        Files.write(folder.resolve("eeprom.bin"), first);

        ByteArrayOutputStream backup = new ByteArrayOutputStream();
        SaveBackup.write(files, backup);
        Files.write(folder.resolve("eeprom.bin"), second);
        Files.write(folder.resolve("restore-save.txt"), new byte[1]);
        SaveBackup.restore(files, SaveBackup.read(new ByteArrayInputStream(backup.toByteArray())));
        check("restored", Arrays.equals(Files.readAllBytes(folder.resolve("eeprom.bin")), first));
        check("the one before kept", Arrays.equals(Files.readAllBytes(folder.resolve("eeprom.bin.before-restore")), second));
        check("nothing left over", !Files.exists(folder.resolve("eeprom.bin.restoring")) && !Files.exists(folder.resolve("restore-save.txt")));

        check("a PC's folder", Arrays.equals(SaveBackup.read(new ByteArrayInputStream(zip("qilin\\apb\\eeprom.bin", second))), second));
        check("the bare file", Arrays.equals(SaveBackup.read(new ByteArrayInputStream(second)), second));
        check("another zip", refused(zip("else.bin", second)));
        check("a save too short", refused(zip("eeprom.bin", new byte[511])));
        check("a save too long", refused(zip("eeprom.bin", new byte[513])));
        check("no file at all", refused(new byte[0]));
        check("a zip cut short", refused(Arrays.copyOf(backup.toByteArray(), 45)));
        System.out.println("save backup: as expected");
    }
}
