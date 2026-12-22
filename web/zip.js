// Just enough of .zip for the data folder: written stored, read stored or deflated.
const table = new Uint32Array(256).map((_, n) => {
  for (let k = 0; k < 8; k++) {
    n = n & 1 ? 0xedb88320 ^ (n >>> 1) : n >>> 1;
  }
  return n;
});

export function crc32(bytes) {
  let c = ~0;
  for (const b of bytes) {
    c = table[(c ^ b) & 0xff] ^ (c >>> 8);
  }
  return ~c >>> 0;
}

function dosTime(ms) {
  const d = new Date(ms);
  return [d.getHours() << 11 | d.getMinutes() << 5 | d.getSeconds() >> 1,
    Math.max(0, d.getFullYear() - 1980) << 9 | (d.getMonth() + 1) << 5 | d.getDate()];
}

// files: [{ path, time, data }]
export function zip(files) {
  const parts = [], central = [];
  let at = 0;
  for (const { path, time, data } of files) {
    const name = new TextEncoder().encode(path), bytes = new Uint8Array(data), [clock, day] = dosTime(time);
    const head = new DataView(new ArrayBuffer(30)), entry = new DataView(new ArrayBuffer(46)), crc = crc32(bytes);
    head.setUint32(0, 0x04034b50, true);
    entry.setUint32(0, 0x02014b50, true);
    entry.setUint16(4, 20, true);
    for (const [view, base] of [[head, 4], [entry, 6]]) {
      view.setUint16(base, 20, true);
      view.setUint16(base + 2, 0x800, true); // UTF-8 names
      view.setUint16(base + 6, clock, true);
      view.setUint16(base + 8, day, true);
      view.setUint32(base + 10, crc, true);
      view.setUint32(base + 14, bytes.length, true);
      view.setUint32(base + 18, bytes.length, true);
      view.setUint16(base + 22, name.length, true);
    }
    entry.setUint32(42, at, true);
    parts.push(head.buffer, name, bytes);
    central.push(entry.buffer, name);
    at += 30 + name.length + bytes.length;
  }
  const end = new DataView(new ArrayBuffer(22));
  const length = central.reduce((n, p) => n + p.byteLength, 0);
  end.setUint32(0, 0x06054b50, true);
  end.setUint16(8, files.length, true);
  end.setUint16(10, files.length, true);
  end.setUint32(12, length, true);
  end.setUint32(16, at, true);
  return new Blob([...parts, ...central, end.buffer], { type: 'application/zip' });
}

const inflate = async (bytes) => new Uint8Array(
  await new Response(new Blob([bytes]).stream().pipeThrough(new DecompressionStream('deflate-raw'))).arrayBuffer());

export async function unzip(blob) {
  const bytes = new Uint8Array(await blob.arrayBuffer()), view = new DataView(bytes.buffer), out = [];
  let end = bytes.length - 22;
  while (end >= 0 && view.getUint32(end, true) !== 0x06054b50) {
    end--;
  }
  if (end < 0) {
    throw new Error('not a .zip');
  }
  let at = view.getUint32(end + 16, true);
  for (let i = view.getUint16(end + 10, true); i > 0; i--) {
    if (view.getUint32(at, true) !== 0x02014b50) {
      throw new Error('damaged .zip');
    }
    const method = view.getUint16(at + 10, true), crc = view.getUint32(at + 16, true);
    const packed = view.getUint32(at + 20, true), nameLength = view.getUint16(at + 28, true);
    const local = view.getUint32(at + 42, true);
    const path = new TextDecoder().decode(bytes.subarray(at + 46, at + 46 + nameLength)).replaceAll('\\', '/');
    at += 46 + nameLength + view.getUint16(at + 30, true) + view.getUint16(at + 32, true);
    if (path.endsWith('/')) {
      continue;
    }
    const start = local + 30 + view.getUint16(local + 26, true) + view.getUint16(local + 28, true);
    const raw = bytes.subarray(start, start + packed);
    if (method !== 0 && method !== 8) {
      throw new Error(`${path}: unknown compression`);
    }
    const data = method === 8 ? await inflate(raw) : raw.slice();
    if (crc32(data) !== crc) {
      throw new Error(`${path}: damaged`);
    }
    out.push({ path, data: data.buffer });
  }
  return out;
}
