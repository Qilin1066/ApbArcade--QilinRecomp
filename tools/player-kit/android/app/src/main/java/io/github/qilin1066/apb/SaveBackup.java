package io.github.qilin1066.apb;

import java.io.BufferedInputStream;
import java.io.EOFException;
import java.io.File;
import java.io.IOException;
import java.io.InputStream;
import java.io.OutputStream;
import java.nio.file.Files;
import java.nio.file.Path;
import java.nio.file.StandardCopyOption;
import java.util.zip.ZipEntry;
import java.util.zip.ZipException;
import java.util.zip.ZipInputStream;
import java.util.zip.ZipOutputStream;

// The high scores and audits (the board's EEPROM) to and from a zip the player keeps: the data folder is inside the
// app, where no file manager reaches it, so a new phone or an uninstall lost them. The zip holds apb/eeprom.bin, as
// the desktops' qilin folder does, so they can be moved between a PC and a phone.
final class SaveBackup {
    static final int SIZE = 512;   // the EEPROM's, always
    private static final String NAME = "eeprom.bin";

    private SaveBackup() {}

    static File data(File files) { return new File(files, "qilin/apb"); }

    // The save, or its backup where that is damaged (as the game itself takes it); null: none yet.
    static File saved(File files) {
        for (String name : new String[] { NAME, NAME + ".bak" }) {
            File file = new File(data(files), name);
            if (file.isFile() && file.length() == SIZE) return file;
        }
        return null;
    }

    static void write(File files, OutputStream out) throws IOException {
        File save = saved(files);
        if (save == null) throw new IOException("No high scores have been saved on this device yet.");
        try (ZipOutputStream zip = new ZipOutputStream(out)) {
            zip.putNextEntry(new ZipEntry("apb/" + NAME));
            Files.copy(save.toPath(), zip);
            zip.closeEntry();
        }
    }

    // The EEPROM a zip holds, wherever in it (one folder of a PC's zipped, say), or the bare file.
    static byte[] read(InputStream in) throws IOException {
        BufferedInputStream bytes = new BufferedInputStream(in);
        bytes.mark(4);
        byte[] start = bytes.readNBytes(2);
        bytes.reset();
        if (start.length < 2 || start[0] != 'P' || start[1] != 'K') return whole(bytes);
        try (ZipInputStream zip = new ZipInputStream(bytes)) {
            for (ZipEntry entry = zip.getNextEntry(); entry != null; entry = zip.getNextEntry()) {
                String name = entry.getName().replace('\\', '/');
                if (!entry.isDirectory() && name.substring(name.lastIndexOf('/') + 1).equals(NAME)) return whole(zip);
            }
        } catch (ZipException | EOFException | IllegalArgumentException e) {   // (the last: a name in no encoding it knows)
            throw new IOException("This zip is damaged, or wasn't copied whole. Copy it to this device again, then choose it. ("
                + e.getMessage() + ")", e);
        }
        throw new IOException("There are no saves in this file. Choose a zip made with \"Back up saves\", or one holding eeprom.bin.");
    }

    private static byte[] whole(InputStream in) throws IOException {
        byte[] save = in.readNBytes(SIZE + 1);
        if (save.length != SIZE) throw new IOException("This file doesn't hold APB's high scores (eeprom.bin, 512 bytes).");
        return save;
    }

    // Written whole beside the present save, which is kept as eeprom.bin.before-restore, then put in its place.
    static void restore(File files, byte[] save) throws IOException {
        Path folder = data(files).toPath(), target = folder.resolve(NAME), staged = folder.resolve(NAME + ".restoring");
        Files.createDirectories(folder);
        try {
            Files.write(staged, save);
            File present = saved(files);
            if (present != null) Files.copy(present.toPath(), folder.resolve(NAME + ".before-restore"), StandardCopyOption.REPLACE_EXISTING);
            // (A copy asked for on the Game page would take its place at the next start.)
            Files.deleteIfExists(folder.resolve("restore-save.txt"));
            Files.move(staged, target, StandardCopyOption.ATOMIC_MOVE, StandardCopyOption.REPLACE_EXISTING);
        } finally {
            Files.deleteIfExists(staged);
        }
    }
}
