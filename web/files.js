// A worker on the origin private file system: synchronous access handles are the way to write that every browser has.
// Messages: { id, op, ... } answered with { id, ok, value | error }.
const ROOT = 'nuworld';

async function folder(path, create) {
  let dir = await navigator.storage.getDirectory();
  for (const part of [ROOT, ...path.split('/').filter(Boolean)]) {
    dir = await dir.getDirectoryHandle(part, { create });
  }
  return dir;
}

function split(path) {
  const parts = path.split('/').filter(Boolean);
  if (!parts.length || parts.some((p) => p === '..' || p === '.')) {
    throw new Error(`bad path: ${path}`);
  }
  return [parts.slice(0, -1).join('/'), parts.at(-1)];
}

async function* walk(dir, prefix, skip) {
  for await (const [name, handle] of dir.entries()) {
    const path = prefix + name;
    if (skip.includes(path)) {
      continue;
    }
    if (handle.kind === 'directory') {
      yield* walk(handle, `${path}/`, skip);
    } else {
      yield [path, handle];
    }
  }
}

const missing = (e) => e.name === 'NotFoundError' || e.name === 'TypeMismatchError';

const ops = {
  async exists({ path }) {
    try {
      const [dir, name] = split(path);
      await (await folder(dir, false)).getFileHandle(name);
      return true;
    } catch (e) {
      if (missing(e)) {
        return false;
      }
      throw e;
    }
  },
  async list({ skip }) {
    const out = [];
    try {
      for await (const [path, handle] of walk(await folder('', false), '', skip)) {
        const file = await handle.getFile();
        out.push({ path, time: file.lastModified, data: await file.arrayBuffer() });
      }
    } catch (e) {
      if (!missing(e)) {
        throw e;
      }
    }
    return out;
  },
  async write({ path, data }) {
    const [dir, name] = split(path);
    const file = await (await folder(dir, true)).getFileHandle(name, { create: true });
    const out = await file.createSyncAccessHandle();
    try {
      out.truncate(0);
      const bytes = new Uint8Array(data);
      if (out.write(bytes, { at: 0 }) !== bytes.length) {
        throw new Error(`cannot write ${path}`);
      }
      out.flush();
    } finally {
      out.close();
    }
  },
  async remove({ path }) {
    try {
      const [dir, name] = split(path);
      await (await folder(dir, false)).removeEntry(name, { recursive: true });
    } catch (e) {
      if (!missing(e)) {
        throw e;
      }
    }
  },
};

onmessage = async ({ data }) => {
  try {
    postMessage({ id: data.id, ok: true, value: await ops[data.op](data) });
  } catch (e) {
    postMessage({ id: data.id, ok: false, error: `${e.name}: ${e.message}` });
  }
};
