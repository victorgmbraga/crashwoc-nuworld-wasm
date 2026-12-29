package com.crashwoc.nuworld;

import android.content.pm.ApplicationInfo;
import android.database.Cursor;
import android.database.MatrixCursor;
import android.net.Uri;
import android.os.CancellationSignal;
import android.os.ParcelFileDescriptor;
import android.provider.DocumentsContract;
import android.provider.DocumentsContract.Document;
import android.provider.DocumentsContract.Root;
import android.provider.DocumentsProvider;
import android.webkit.MimeTypeMap;

import java.io.File;
import java.io.FileNotFoundException;
import java.io.IOException;
import java.util.Arrays;
import java.util.List;
import java.util.Locale;
import java.util.regex.Matcher;
import java.util.regex.Pattern;

public class NuWorldDocuments extends DocumentsProvider {
    private static final String ROOT = "nuworld";
    private static final String SAVES = "saves";
    private static final int SLOTS = 100;
    private static final List<String> SHOWN =
            Arrays.asList(SAVES, "settings.toml", "nuworld.log", "nuworld.previous.log", "crashes");
    private static final Pattern SAVE = Pattern.compile("((?:auto)?save)(\\d{3})\\.toml");
    private static final String[] ROOTS = { Root.COLUMN_ROOT_ID, Root.COLUMN_DOCUMENT_ID, Root.COLUMN_TITLE,
        Root.COLUMN_ICON, Root.COLUMN_FLAGS, Root.COLUMN_AVAILABLE_BYTES };
    private static final String[] DOCUMENTS = { Document.COLUMN_DOCUMENT_ID, Document.COLUMN_DISPLAY_NAME,
        Document.COLUMN_MIME_TYPE, Document.COLUMN_FLAGS, Document.COLUMN_SIZE, Document.COLUMN_LAST_MODIFIED };

    private File base() {
        return getContext().getFilesDir();
    }

    private String label() {
        return getContext().getApplicationInfo().loadLabel(getContext().getPackageManager()).toString();
    }

    private static boolean shown(String name) {
        return !name.isEmpty() && !name.equals(".") && !name.equals("..") && name.indexOf('/') < 0;
    }

    private static String child(String parent, String name) {
        return parent.equals(ROOT) ? name : parent + "/" + name;
    }

    private static String parent(String id) {
        int slash = id.lastIndexOf('/');
        return slash < 0 ? ROOT : id.substring(0, slash);
    }

    private File file(String id) throws FileNotFoundException {
        File file = base();
        if (id.equals(ROOT)) {
            return file;
        }
        String[] names = id.split("/", -1);
        if (!SHOWN.contains(names[0])) {
            throw new FileNotFoundException(id);
        }
        for (String name : names) {
            if (!shown(name)) {
                throw new FileNotFoundException(id);
            }
            file = new File(file, name);
        }
        return file;
    }

    private File existing(String id) throws FileNotFoundException {
        File file = file(id);
        if (!file.exists()) {
            throw new FileNotFoundException(id);
        }
        return file;
    }

    private static String type(File file) {
        if (file.isDirectory()) {
            return Document.MIME_TYPE_DIR;
        }
        String name = file.getName();
        String ending = name.substring(name.lastIndexOf('.') + 1).toLowerCase(Locale.ROOT);
        String type = MimeTypeMap.getSingleton().getMimeTypeFromExtension(ending);
        return type != null ? type : "application/octet-stream";
    }

    private void add(MatrixCursor rows, String id, File file) {
        boolean folder = file.isDirectory(), top = parent(id).equals(ROOT);
        int flags = folder ? Document.FLAG_DIR_SUPPORTS_CREATE : Document.FLAG_SUPPORTS_WRITE;
        if (!folder || !top) {
            flags |= Document.FLAG_SUPPORTS_DELETE;
        }
        if (!top) {
            flags |= Document.FLAG_SUPPORTS_RENAME;
        }
        rows.newRow()
                .add(Document.COLUMN_DOCUMENT_ID, id)
                .add(Document.COLUMN_DISPLAY_NAME, id.equals(ROOT) ? label() : file.getName())
                .add(Document.COLUMN_MIME_TYPE, type(file))
                .add(Document.COLUMN_FLAGS, flags)
                .add(Document.COLUMN_SIZE, folder ? null : file.length())
                .add(Document.COLUMN_LAST_MODIFIED, file.lastModified());
    }

    private Uri children(String id) {
        return DocumentsContract.buildChildDocumentsUri(getContext().getPackageName() + ".documents", id);
    }

    private void changed(String parent) {
        getContext().getContentResolver().notifyChange(children(parent), null);
    }

    @Override
    public boolean onCreate() {
        return true;
    }

    @Override
    public Cursor queryRoots(String[] projection) {
        ApplicationInfo app = getContext().getApplicationInfo();
        MatrixCursor rows = new MatrixCursor(projection != null ? projection : ROOTS);
        rows.newRow()
                .add(Root.COLUMN_ROOT_ID, ROOT)
                .add(Root.COLUMN_DOCUMENT_ID, ROOT)
                .add(Root.COLUMN_TITLE, label())
                .add(Root.COLUMN_ICON, app.icon)
                .add(Root.COLUMN_FLAGS,
                     Root.FLAG_LOCAL_ONLY | Root.FLAG_SUPPORTS_CREATE | Root.FLAG_SUPPORTS_IS_CHILD)
                .add(Root.COLUMN_AVAILABLE_BYTES, base().getUsableSpace());
        return rows;
    }

    @Override
    public Cursor queryDocument(String id, String[] projection) throws FileNotFoundException {
        MatrixCursor rows = new MatrixCursor(projection != null ? projection : DOCUMENTS);
        add(rows, id, existing(id));
        return rows;
    }

    @Override
    public Cursor queryChildDocuments(String id, String[] projection, String order) throws FileNotFoundException {
        MatrixCursor rows = new MatrixCursor(projection != null ? projection : DOCUMENTS);
        File folder = existing(id);
        if (id.equals(ROOT)) {
            new File(folder, SAVES).mkdirs();
        }
        String[] names = id.equals(ROOT) ? SHOWN.toArray(new String[0]) : folder.list();
        for (String name : names != null ? names : new String[0]) {
            File file = new File(folder, name);
            if (file.exists()) {
                add(rows, child(id, name), file);
            }
        }
        rows.setNotificationUri(getContext().getContentResolver(), children(id));
        return rows;
    }

    @Override
    public boolean isChildDocument(String parent, String id) {
        return parent.equals(ROOT) || id.startsWith(parent + "/");
    }

    @Override
    public String getDocumentType(String id) throws FileNotFoundException {
        return type(existing(id));
    }

    @Override
    public ParcelFileDescriptor openDocument(String id, String mode, CancellationSignal signal)
            throws FileNotFoundException {
        return ParcelFileDescriptor.open(existing(id), ParcelFileDescriptor.parseMode(mode.equals("w") ? "wt" : mode));
    }

    private static File beside(File file, String ending) {
        return new File(file.getPath() + ending);
    }

    private static File free(File folder, String name) {
        File file = new File(folder, name);
        if (!file.exists()) {
            return file;
        }
        Matcher save = SAVE.matcher(name);
        for (int n = save.matches() ? Integer.parseInt(save.group(2)) + 1 : SLOTS + 1; n <= SLOTS; n++) {
            file = new File(folder, String.format(Locale.ROOT, "%s%03d.toml", save.group(1), n));
            if (!file.exists() && (!beside(file, ".bak").exists() || beside(file, ".deleted").exists())) {
                return file;
            }
        }
        int dot = name.lastIndexOf('.') > 0 ? name.lastIndexOf('.') : name.length();
        for (int n = 1; file.exists(); n++) {
            file = new File(folder, name.substring(0, dot) + " (" + n + ")" + name.substring(dot));
        }
        return file;
    }

    @Override
    public String createDocument(String parent, String type, String name) throws FileNotFoundException {
        boolean folder = type.equals(Document.MIME_TYPE_DIR);
        File into = existing(parent), made = file(child(parent, name));
        if (!shown(name)) {
            throw new FileNotFoundException(name);
        }
        if (made.exists() && made.isDirectory() == folder && (folder || parent.equals(ROOT))) {
            return child(parent, name);
        }
        if (!parent.equals(ROOT)) {
            made = free(into, name);
        }
        try {
            if (!(folder ? made.mkdir() : made.createNewFile())) {
                throw new FileNotFoundException(name);
            }
        } catch (IOException e) {
            throw new FileNotFoundException(name + ": " + e.getMessage());
        }
        beside(made, ".deleted").delete();
        changed(parent);
        return child(parent, made.getName());
    }

    @Override
    public String renameDocument(String id, String name) throws FileNotFoundException {
        String parent = parent(id), renamed = child(parent, name);
        File from = existing(id), to = file(renamed);
        if (parent.equals(ROOT) || !shown(name) || to.exists() || !from.renameTo(to)) {
            throw new FileNotFoundException(name);
        }
        beside(to, ".deleted").delete();
        changed(parent);
        return renamed;
    }

    private static boolean delete(File file) {
        File[] files = file.listFiles();
        for (File f : files != null ? files : new File[0]) {
            delete(f);
        }
        return file.delete();
    }

    @Override
    public void deleteDocument(String id) throws FileNotFoundException {
        File file = existing(id);
        String parent = parent(id);
        if ((parent.equals(ROOT) && file.isDirectory()) || !delete(file)) {
            throw new FileNotFoundException(id);
        }
        revokeDocumentPermission(id);
        changed(parent);
    }
}
