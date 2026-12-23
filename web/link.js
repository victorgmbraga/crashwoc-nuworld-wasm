// The disc image the player plays from without a copy: which file it is, and where the browser allows it (Chrome, Edge), the
// file's handle, so that the player only has to agree again. Kept in this browser; never the file's content.
const KEY = 'disc-link';

export const supported = typeof showOpenFilePicker === 'function';

const stamp = (file) => ({ name: file.name, size: file.size, time: file.lastModified });

function store(mode, work) {
  return new Promise((resolve, reject) => {
    const opening = indexedDB.open('nuworld', 1);
    opening.onupgradeneeded = () => opening.result.createObjectStore('handles');
    opening.onerror = () => reject(opening.error);
    opening.onsuccess = () => {
      const db = opening.result;
      const request = work(db.transaction('handles', mode).objectStore('handles'));
      request.transaction.oncomplete = () => { db.close(); resolve(request.result); };
      request.transaction.onabort = () => { db.close(); reject(request.error || request.transaction.error); };
    };
  });
}

// { name, files, same(picked) } or null.
export async function linked() {
  const link = JSON.parse(localStorage.getItem(KEY) || 'null');
  return link && {
    ...link,
    same: (picked) => link.files.every((f) => picked.some((p) => p.name === f.name && p.size === f.size && p.lastModified === f.time)),
  };
}

// handles: null when the files came without, undefined when they came through the ones that are kept.
export async function remember(name, picked, handles) {
  if (handles !== undefined) {
    await store('readwrite', (s) => (handles ? s.put(handles, KEY) : s.delete(KEY))).catch((e) => console.warn(e));
  }
  localStorage.setItem(KEY, JSON.stringify({ name, files: picked.map(stamp) }));
}

export async function forget() {
  localStorage.removeItem(KEY);
  await store('readwrite', (s) => s.delete(KEY)).catch((e) => console.warn(e));
}

// The linked files through their handles; null when they have to be picked again.
export async function open() {
  try {
    const handles = supported && await store('readonly', (s) => s.get(KEY));
    if (!handles) {
      return null;
    }
    const granted = [];
    for (const handle of handles) {
      granted.push(await handle.queryPermission({ mode: 'read' }) === 'granted' || await handle.requestPermission({ mode: 'read' }) === 'granted');
    }
    return granted.every(Boolean) ? await Promise.all(handles.map((h) => h.getFile())) : null;
  } catch (e) {
    console.warn(`linked disc: ${e}`); // moved, deleted, or on a drive that is not there
    return null;
  }
}
