import { size, t, translate } from './text.js';
import { touchPad } from './touch.js';
import { unzip, zip } from './zip.js';

const DATA = '/opfs/nuworld';
const STAMP = 'disc/.nuworld-disc';
const DISC_BYTES = 450 << 20;
const NOT_DATA = ['disc', 'disc.partial', 'disc.old', 'import']; // what an export leaves out
const RESTORES = /^(saves|profiles)\/|^settings\.toml$/;

const $ = (id) => document.getElementById(id);
const test = new URLSearchParams(location.search); // ?args=--level hub, for the tests

let game = null; // the running instance: { module, exited }

// --- files

const files = (() => {
  let worker, last = 0;
  const waiting = new Map();
  return (op, args = {}) => new Promise((resolve, reject) => {
    if (!worker) {
      worker = new Worker('files.js');
      worker.onmessage = ({ data }) => {
        const { resolve: done, reject: fail } = waiting.get(data.id);
        waiting.delete(data.id);
        data.ok ? done(data.value) : fail(new Error(data.error));
      };
    }
    waiting.set(++last, { resolve, reject });
    worker.postMessage({ id: last, op, ...args });
  });
})();

const pick = (input) => new Promise((resolve) => {
  input.value = '';
  input.onchange = () => resolve([...input.files]);
  input.oncancel = () => resolve([]);
  input.click();
});

// --- the program

// Runs NuWorld with a command line. Resolves with { code, error } when it ends.
async function run(args, { canvas, onprogress, onstate, picked } = {}) {
  // Its main thread is not made without a canvas to take, even for work that draws nothing. Each run needs a new one.
  document.getElementById('canvas')?.remove();
  if (!canvas) {
    canvas = document.createElement('canvas');
    canvas.hidden = true;
    document.body.append(canvas);
  } else {
    stage.prepend(canvas);
  }
  canvas.id = 'canvas';
  const { default: createNuWorld } = await import('./NuWorld.js').catch(() => { throw new Error(t.loadFailed); });
  const errors = [];
  let done;
  const exited = new Promise((resolve) => { done = resolve; });
  const end = (code, why) => done({ code, error: why || errors.at(-1) || '' });
  const instance = { module: null, exited };
  const promise = createNuWorld({
    canvas,
    arguments: args,
    nuworld: { files: picked || [], onprogress, onstate },
    print: (line) => console.log(line),
    printErr: (line) => {
      console.warn(line);
      const own = /^(?:CrashWOC: NuWorld|\[[\d:.]+\] .*? ERROR): (.*)/s.exec(line);
      if (own) {
        errors.push(own[1]);
      }
    },
    onExit: (code) => end(code),
    onAbort: (why) => end(-1, /memory|OOM/i.test(String(why)) ? t.memory : errors.at(-1) || String(why)),
  });
  promise.then((module) => { instance.module = module; }, (e) => end(-1, String(e)));
  instance.ready = promise.catch(() => null);
  return instance;
}

// --- the home screen

function say(text, good = false) {
  $('message').hidden = !text;
  $('message').textContent = text || '';
  $('message').classList.toggle('good', good);
}

async function refresh() {
  const disc = await files('exists', { path: STAMP });
  $('setup').hidden = disc;
  $('play').disabled = !disc;
  $('import').disabled = false;
  $('import').textContent = disc ? t.replaceDisc : t.importDisc;
  $('remove').disabled = !disc;
  const { usage = 0, quota = 0 } = await navigator.storage.estimate?.() ?? {};
  $('usage').textContent = quota ? t.usage(size(usage), size(quota), await navigator.storage.persisted?.()) : '';
  return disc;
}

function busy(on) {
  for (const button of document.querySelectorAll('#actions button, #data button')) {
    button.disabled = on;
  }
}

// One thing at a time over the storage, in this tab and the others.
async function exclusive(work) {
  const body = async (lock) => {
    if (!lock) {
      say(t.inUse);
      return;
    }
    busy(true);
    try {
      await work();
    } catch (e) {
      console.error(e);
      say(`${t.failed}\n${e.message}`);
    } finally {
      busy(false);
      await refresh();
    }
  };
  return navigator.locks ? navigator.locks.request('nuworld-data', { ifAvailable: true }, body) : body(true);
}

async function importDisc(picked) {
  const cue = picked.find((f) => /\.cue$/i.test(f.name));
  const image = cue || picked.find((f) => /\.(iso|bin|img)$/i.test(f.name)) || picked[0];
  if (cue && picked.length < 2) {
    throw new Error(t.noCue);
  }
  navigator.storage.persist?.().then(refresh); // Firefox asks the player: no reason to wait
  const { usage = 0, quota = Infinity } = await navigator.storage.estimate?.() ?? {};
  if (quota - usage < DISC_BYTES && !await files('exists', { path: STAMP })) {
    throw new Error(t.noSpace(size(DISC_BYTES), size(quota - usage)));
  }
  let cancelled = false;
  $('progress').hidden = false;
  $('setup').hidden = true;
  $('bar').value = 0;
  $('amount').textContent = '';
  $('cancel').onclick = () => { cancelled = true; };
  try {
    const { exited } = await run(['--import', `/picked/${image.name}`, '--data-dir', DATA], {
      picked,
      onprogress: (done, total) => {
        $('bar').value = total ? done / total : 0;
        $('amount').textContent = `${size(done)} / ${size(total)}`;
        return !cancelled;
      },
    });
    const { code, error } = await exited;
    if (cancelled) {
      say(t.cancelled);
    } else if (code !== 0) {
      throw new Error(error);
    } else {
      say(t.imported, true);
    }
  } finally {
    $('progress').hidden = true;
  }
}

async function exportData() {
  const list = await files('list', { skip: NOT_DATA });
  if (!list.length) {
    say(t.nothing);
    return;
  }
  const link = document.createElement('a');
  link.href = URL.createObjectURL(zip(list));
  link.download = `nuworld-data-${new Date().toISOString().slice(0, 10)}.zip`;
  link.click();
  setTimeout(() => URL.revokeObjectURL(link.href), 60000);
}

async function restoreData([file]) {
  let count = 0;
  for (const { path, data } of await unzip(file)) {
    if (RESTORES.test(path)) {
      await files('write', { path, data });
      count++;
    }
  }
  say(count ? t.restored(count) : t.badZip, count > 0);
}

async function importCard([file]) {
  const path = `import/${file.name.replace(/[\\/]/g, '_')}`;
  await files('write', { path, data: await file.arrayBuffer() });
  try {
    const { exited } = await run(['--import-save', `${DATA}/${path}`, '--data-dir', DATA]);
    const { code, error } = await exited;
    if (code !== 0) {
      throw new Error(error);
    }
    say(t.cardDone, true);
  } finally {
    await files('remove', { path: 'import' });
  }
}

// --- the game

const GAME_KEYS = /^(Arrow|Key|Digit|Space|Tab|Enter|Escape|Shift|Control|Alt|Backspace|F([1-46-9]|10)$|Slash|Quote)/;

function keyGuard(e) {
  // The browser's own keys (F5, F11, F12, Ctrl+...) stay its own. A key that types is stopped at its keypress: SDL's text
  // comes from there, and stopping the keydown would leave none.
  if (e.type === 'keydown' && e.key.length === 1) {
    return;
  }
  if (game && !e.ctrlKey && !e.metaKey && !e.altKey && GAME_KEYS.test(e.code) && !$('bar-top').contains(e.target)) {
    e.preventDefault();
  }
}

const stage = $('stage');
let idle = 0;

function wake() {
  stage.classList.remove('idle');
  clearTimeout(idle);
  idle = setTimeout(() => stage.classList.add('idle'), 2500);
}

function suspend(on) {
  const module = game?.module;
  if (!module) {
    return;
  }
  module._nw_web_suspend(on ? 1 : 0);
  silence(on);
}

function silence(on) {
  const audio = game?.module?.SDL3?.audioContext;
  on ? audio?.suspend() : audio?.resume();
}

function showTouch(on) {
  $('touch').hidden = !on;
  localStorage.setItem('touch', on ? '1' : '0');
  if (on && !$('touch').childElementCount) {
    touchPad($('touch'), (buttons, stick) => game?.module?._nw_web_set_touch(buttons, stick));
  }
}

async function fullscreen() {
  if (document.fullscreenElement) {
    await document.exitFullscreen();
    return;
  }
  await stage.requestFullscreen?.({ navigationUI: 'hide' });
  navigator.keyboard?.lock?.(['Escape']).catch(() => {});
  screen.orientation?.lock?.('landscape').catch(() => {});
}

async function play() {
  const canvas = document.createElement('canvas');
  canvas.tabIndex = 0;
  canvas.addEventListener('contextmenu', (e) => e.preventDefault());
  $('home').hidden = true;
  $('loading').hidden = false;
  stage.hidden = false;
  say('');
  wake();
  let wakeLock = null;
  try {
    game = await run(['--data-dir', DATA, ...(test.get('args') || '').split(' ').filter(Boolean)], {
      canvas,
      onstate: (state, value) => {
        if (state === 'running') {
          $('loading').hidden = true;
          document.documentElement.dataset.game = 'running';
        } else if (state === 'volume') {
          $('volume').value = value;
        } else if (state === 'lost') {
          $('lost').hidden = !value;
          silence(value || document.hidden);
        } else if (state === 'memory') {
          console.warn(t.noStorage);
        }
      },
    });
    globalThis.nuworld = game; // for the tests and the console
    canvas.focus();
    await game.ready;
    if (document.hidden) {
      suspend(true);
    }
    wakeLock = await navigator.wakeLock?.request('screen').catch(() => null);
    const { code, error } = await game.exited;
    if (code === 0) {
      // SDL leaves nameless listeners on the page, and each holds the whole memory of the run: a new page has none.
      game = null;
      location.reload();
      await new Promise(() => {});
    }
    say(`${t.stopped}\n${error}`);
  } finally {
    game = globalThis.nuworld = null;
    delete document.documentElement.dataset.game;
    wakeLock?.release();
    if (document.fullscreenElement) {
      await document.exitFullscreen();
    }
    $('lost').hidden = true;
    stage.hidden = true;
    $('home').hidden = false;
  }
}

// --- start

async function isolate() {
  if (!('serviceWorker' in navigator) || !isSecureContext) {
    return;
  }
  const registration = await navigator.serviceWorker.register('sw.js').catch((e) => console.warn(`offline: ${e}`));
  if (registration?.waiting && navigator.serviceWorker.controller) {
    // A newer version is stored: switch before anything of the old one runs.
    const switched = new Promise((resolve) => navigator.serviceWorker.addEventListener('controllerchange', resolve, { once: true }));
    registration.waiting.postMessage('switch');
    await switched;
    location.reload();
    await new Promise(() => {});
  }
  if (registration && !crossOriginIsolated && !sessionStorage.getItem('isolating')) {
    // The host sends no COOP and COEP: the service worker adds them to the next load.
    sessionStorage.setItem('isolating', '1');
    await navigator.serviceWorker.ready;
    location.reload();
    await new Promise(() => {});
  }
}

async function missing() {
  if (!crossOriginIsolated || typeof SharedArrayBuffer === 'undefined') {
    return t.noIsolation;
  }
  // A shared memory, a SIMD instruction and an exception tag in one empty module each.
  const simd = [0, 97, 115, 109, 1, 0, 0, 0, 1, 5, 1, 96, 0, 1, 123, 3, 2, 1, 0, 10, 10, 1, 8, 0, 65, 0, 253, 15, 253, 98, 11];
  const tag = [0, 97, 115, 109, 1, 0, 0, 0, 1, 4, 1, 96, 0, 0, 13, 3, 1, 0, 0];
  if (![simd, tag].every((m) => WebAssembly.validate(new Uint8Array(m))) || typeof OffscreenCanvas === 'undefined') {
    return t.noWasm;
  }
  if (!document.createElement('canvas').getContext('webgl2')) {
    return t.noWebgl;
  }
  // The game draws from a worker, which some browsers with WebGL 2 do not allow (WebKitGTK).
  const probe = new Worker('probe.js');
  const drawn = await new Promise((resolve) => {
    probe.onmessage = ({ data }) => resolve(data);
    probe.onerror = () => resolve(false);
  });
  probe.terminate();
  return drawn ? null : t.noWorkerWebgl;
}

async function start() {
  translate(document);
  $('keys').replaceChildren(...t.keys.map((row) => {
    const tr = document.createElement('tr');
    tr.append(...row.map((text) => Object.assign(document.createElement('td'), { textContent: text })));
    return tr;
  }));
  $('version').textContent = await fetch('version.txt').then((r) => (r.ok ? r.text() : ''), () => '');
  await isolate();
  const problem = await missing();
  if (problem) {
    say(problem);
    return;
  }
  try {
    await refresh();
  } catch (e) {
    console.error(e);
    say(t.noStorage);
    return;
  }

  $('play').onclick = () => exclusive(play);
  $('import').onclick = async () => {
    const picked = await pick($('disc-file'));
    if (picked.length) {
      say('');
      await exclusive(() => importDisc(picked));
    }
  };
  $('export').onclick = () => exclusive(exportData);
  $('restore').onclick = async () => {
    const picked = await pick($('data-file'));
    if (picked.length) {
      await exclusive(() => restoreData(picked));
    }
  };
  $('card').onclick = async () => {
    const picked = await pick($('card-file'));
    if (picked.length) {
      await exclusive(() => importCard(picked));
    }
  };
  $('remove').onclick = () => confirm(t.removeSure) && exclusive(() => files('remove', { path: 'disc' }));

  $('volume').oninput = (e) => game?.module?._nw_web_set_volume(Number(e.target.value));
  $('volume').onchange = () => stage.querySelector('canvas')?.focus();
  $('fullscreen').onclick = () => fullscreen().then(() => stage.querySelector('canvas')?.focus(), (e) => console.warn(e));
  $('quit').onclick = () => ($('lost').hidden ? game?.module?._nw_web_quit() : location.reload());
  $('touch-toggle').onclick = () => showTouch($('touch').hidden);
  showTouch((localStorage.getItem('touch') ?? (matchMedia('(pointer: coarse)').matches ? '1' : '0')) === '1');

  addEventListener('keydown', keyGuard);
  addEventListener('keypress', keyGuard);
  stage.addEventListener('pointermove', wake);
  stage.addEventListener('pointerdown', wake);
  document.addEventListener('visibilitychange', () => suspend(document.hidden));
  addEventListener('beforeunload', (e) => {
    if (game) {
      e.preventDefault();
    }
  });
  document.documentElement.dataset.ready = '1';
}

start();
