package io.github.qilin1066.apb;

import android.content.ContentResolver;
import android.database.Cursor;
import android.net.Uri;
import android.os.Bundle;
import android.os.SystemClock;
import android.provider.DocumentsContract;
import android.provider.DocumentsContract.Document;

import java.io.File;
import java.io.IOException;
import java.io.InputStream;
import java.io.InterruptedIOException;
import java.io.OutputStream;
import java.nio.file.Files;
import java.nio.file.StandardOpenOption;
import java.util.ArrayList;
import java.util.HashSet;
import java.util.List;
import java.util.Set;
import java.util.function.LongConsumer;

final class DocumentTree {
    static final class Entry {
        final String id, name;
        final boolean folder;
        final long size;   // as the provider gives it; -1 when it doesn't say

        Entry(String id, String name, boolean folder, long size) {
            this.id = id;
            this.name = name;
            this.folder = folder;
            this.size = size;
        }
    }

    private static final long LISTING = 60_000;  // how long a folder may take to be listed, in milliseconds

    private DocumentTree() {}

    static List<Entry> children(ContentResolver resolver, Uri tree, String parent, boolean ignoreHidden) throws IOException {
        Uri children = DocumentsContract.buildChildDocumentsUriUsingTree(tree, parent);
        String[] columns = { Document.COLUMN_DOCUMENT_ID, Document.COLUMN_DISPLAY_NAME, Document.COLUMN_MIME_TYPE, Document.COLUMN_SIZE };
        // A folder kept online may be given in part, with a mark that the rest is still being fetched: taken as it
        // was, the ROM set was copied without those files.
        for (long end = SystemClock.elapsedRealtime() + LISTING;;) {
            try (Cursor cursor = resolver.query(children, columns, null, null, null)) {
                if (cursor == null) throw new IOException("Cannot read the chosen folder.");
                Bundle about = cursor.getExtras();
                String error = about == null ? null : about.getString(DocumentsContract.EXTRA_ERROR);
                if (error != null) throw new IOException("The chosen folder can't be read whole: " + error);
                if (about == null || !about.getBoolean(DocumentsContract.EXTRA_LOADING)) return entries(cursor, ignoreHidden);
            }
            if (SystemClock.elapsedRealtime() > end)
                throw new IOException("The app this folder is in is still fetching its list of files. Check your connection, or copy the folder to this device first, then try again.");
            try {
                Thread.sleep(500);
            } catch (InterruptedException e) {
                Thread.currentThread().interrupt();
                throw new InterruptedIOException("Stopped.");
            }
        }
    }

    // By the columns' names: some apps give their own columns in their own order, whatever is asked for.
    private static List<Entry> entries(Cursor cursor, boolean ignoreHidden) throws IOException {
        List<Entry> entries = new ArrayList<>();
        Set<String> names = new HashSet<>();
        int idAt = cursor.getColumnIndex(Document.COLUMN_DOCUMENT_ID), nameAt = cursor.getColumnIndex(Document.COLUMN_DISPLAY_NAME),
            mimeAt = cursor.getColumnIndex(Document.COLUMN_MIME_TYPE), sizeAt = cursor.getColumnIndex(Document.COLUMN_SIZE);
        if (idAt < 0 || nameAt < 0 || mimeAt < 0) throw new IOException("The app this folder is in doesn't list its files. Copy the folder to this device first, then choose it there.");
        while (cursor.moveToNext()) {
            String id = cursor.getString(idAt), name = cursor.getString(nameAt), mime = cursor.getString(mimeAt);
            if (ignoreHidden && name != null && name.startsWith(".") && !name.equals(".") && !name.equals("..")) continue;
            if (id == null || id.isEmpty() || mime == null || mime.isEmpty() || name == null || name.isEmpty() ||
                name.equals(".") || name.equals("..") || name.contains("/") || name.contains("\\"))
                throw new IOException("The chosen folder contains an invalid file or directory entry.");
            if (!names.add(name)) throw new IOException("The chosen folder contains duplicate entries named " + name + ".");
            long size = sizeAt < 0 || cursor.isNull(sizeAt) ? -1 : cursor.getLong(sizeAt);
            entries.add(new Entry(id, name, Document.MIME_TYPE_DIR.equals(mime), size));
        }
        return entries;
    }

    static long copy(ContentResolver resolver, Uri tree, String parent, File target, long copied, boolean ignoreHidden,
                     long interval, LongConsumer progress) throws IOException {
        return copy(resolver, tree, parent, target, copied, ignoreHidden, interval, Long.MAX_VALUE, progress);
    }

    // As copy, stopping with an IOException once more than `limit` bytes have come: a folder far
    // bigger than what is wanted (Downloads, a whole MAME collection) chosen by mistake no longer
    // fills the device's storage before anything says so.
    static long copy(ContentResolver resolver, Uri tree, String parent, File target, long copied, boolean ignoreHidden,
                     long interval, long limit, LongConsumer progress) throws IOException {
        return copy(resolver, tree, parent, target, copied, ignoreHidden, interval, limit, progress, new HashSet<>(), new byte[1024 * 1024]);
    }

    static final class TooLarge extends IOException {
        private static final long serialVersionUID = 1L;
        TooLarge(String message) { super(message); }
    }

    private static long copy(ContentResolver resolver, Uri tree, String parent, File target, long copied, boolean ignoreHidden,
                             long interval, long limit, LongConsumer progress, Set<String> ancestors, byte[] buffer) throws IOException {
        if (!ancestors.add(parent)) throw new IOException("The chosen folder contains a directory loop.");
        try {
            Files.createDirectory(target.toPath());
            for (Entry entry : children(resolver, tree, parent, ignoreHidden)) {
                File output = new File(target, entry.name);
                if (!entry.folder && entry.size > 0 && copied + entry.size > limit)
                    throw new TooLarge("The chosen folder holds more than " + (limit >> 20) + " MB.");
                if (entry.folder) {
                    copied = copy(resolver, tree, entry.id, output, copied, ignoreHidden, interval, limit, progress, ancestors, buffer);
                    continue;
                }
                Uri document = DocumentsContract.buildDocumentUriUsingTree(tree, entry.id);
                try (InputStream input = resolver.openInputStream(document)) {
                    if (input == null) throw new IOException("Cannot open " + entry.name + ".");
                    long written = 0;
                    try (OutputStream stream = Files.newOutputStream(output.toPath(), StandardOpenOption.CREATE_NEW, StandardOpenOption.WRITE)) {
                        for (int size; (size = input.read(buffer)) != -1;) {
                            if (Thread.currentThread().isInterrupted()) throw new InterruptedIOException("Stopped.");
                            stream.write(buffer, 0, size);
                            long before = copied / interval;
                            copied += size;
                            written += size;
                            if (copied > limit) throw new TooLarge("The chosen folder holds more than " + (limit >> 20) + " MB.");
                            if (copied / interval != before) progress.accept(copied);
                        }
                    }
                    // A cloud provider (Drive, OneDrive) that ends the stream early gave a short file, found
                    // only later as a damaged ROM: the size it listed is the size that must come.
                    // (A size of 0 with bytes behind it is a provider that doesn't know it.)
                    if (entry.size > 0 && written != entry.size)
                        throw new IOException(entry.name + " came through incomplete (" + written + " of " + entry.size
                            + " bytes): if the folder is in cloud storage, download it to the device first, then choose it again.");
                }
            }
            return copied;
        } finally {
            ancestors.remove(parent);
        }
    }
}
