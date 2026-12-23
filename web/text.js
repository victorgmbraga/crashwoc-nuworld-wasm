// The page's words, in English as the original project. The game has its own languages.
export const t = {
  setupTitle: 'Your disc', play: 'Play', importDisc: 'Import disc…', replaceDisc: 'Import another disc…', linkDisc: 'Play without copying…',
  setupText: 'NuWorld needs your own copy of the PS2 game (USA v1.00 or v1.01, or PAL): an .iso, or a .bin with its .cue. ' +
    'The file is read on this device and never uploaded. Import makes a packed copy in the browser (340 to 390 MB): the file is not needed again. ' +
    'Play without copying takes no space, but the file has to stay on this device.',
  checking: 'Checking the disc', linked: (name) => `The game is read from ${name}, without a copy.`,
  linkedNow: 'The disc is ready. Keep the file where it is.',
  linkedAsk: 'The disc is ready. This browser cannot remember files: it asks for this one again each time you open the page.',
  pickAgain: (name) => `Pick ${name} again to play.`,
  dropCopy: 'Play from the file and remove the copy of the disc from this browser? Your saves stay.',
  unreadable: 'The disc file can no longer be read: it was moved or changed, or its drive is gone. Close the game and pick the file again.',
  importing: 'Importing the disc', cancel: 'Cancel', cancelled: 'Cancelled.', imported: 'The disc is ready.',
  data: 'Saves and data', dataText: 'Saves, settings and profiles are kept in this browser. Export them to keep a copy: ' +
    'the .zip has the same files as the desktop version\'s data folder.',
  usage: (used, quota, kept) => `${used} used of ${quota}. ${kept ? 'The browser keeps it until you remove it.' : 'The browser may clear it when space runs out: export your saves.'}`,
  exportData: 'Export data', importData: 'Import data…', importCard: 'Import PS2 save…', removeDisc: 'Remove the disc',
  removeSure: 'Remove the disc from this browser? Your file and your saves stay.', nothing: 'There is nothing to export yet.',
  restored: (n) => `${n} files restored.`, badZip: 'This .zip holds no NuWorld data.', cardDone: 'The save was imported.',
  controls: 'Controls', controlsText: 'Gamepads work too: press a button after connecting one. Everything can be changed in the game: Options, Controls.',
  keys: [['Move', 'W A S D / arrows'], ['Jump (✕)', 'Space'], ['Crouch (○)', 'C / K'], ['Spin (□)', 'E / J'], ['Mask, status (△)', 'F / I'], ['L1 / R1', 'Q / Left Shift'], ['Pause', 'Enter / Esc'], ['Select', 'Tab']],
  loading: 'Loading…', fullscreen: 'Full screen', quit: 'Close game', touch: 'Touch controls',
  lost: 'The browser took the graphics away. Waiting for them to come back…',
  source: 'source code', notices: 'third-party licences', original: 'original project',
  legal: 'An unofficial browser version of NuWorld. Not affiliated with or endorsed by the owners of Crash Bandicoot. No game data is included.',
  noWebgl: 'This browser has no WebGL 2. Turn on hardware acceleration or use a current Chrome, Edge, Firefox or Safari.',
  noWorkerWebgl: 'This browser does not allow WebGL 2 in a worker, which the game draws from. Use a current Chrome, Edge, Firefox, or Safari 17 or later.',
  noWasm: 'This browser is too old: it lacks WebAssembly threads, SIMD or exceptions.',
  noIsolation: 'The page is not cross-origin isolated, so the browser refuses threads. It must be served over HTTPS (or localhost) with the headers COOP: same-origin and COEP: require-corp.',
  noStorage: 'This browser window has no private file storage (a private window?). The disc could not be kept.',
  inUse: 'NuWorld is already open in another tab. Close it first.',
  noSpace: (need, have) => `Not enough browser storage: ${need} are needed and ${have} are free.`,
  noCue: 'Pick the .bin together with its .cue, or the .bin alone.',
  failed: 'Something went wrong:', stopped: 'The game stopped because of an error:', loadFailed: 'The program could not be loaded. Check the connection and reload the page.',
  memory: 'The device ran out of memory.',
  damaged: (n) => n === 1 ? 'One file of this disc image is damaged or was modified:' : `${n} files of this disc image are damaged or were modified:`,
  damagedHelp: 'The version of the game is right, but this copy is not. Copy the image again from where it came, or dump your disc again.',
  damagedAsk: 'You can play it all the same. Levels that need these files may stop the game, look wrong or lack sounds; what was not saved is lost then. ' +
    'It is better to copy the image again from where it came, or to dump your disc again.',
  damagedUse: 'Use it anyway',
  damagedNote: (names) => `This copy of the disc has damaged files, so some levels may stop the game: ${names.join(', ')}.`,
  damagedStop: 'This copy of the disc has damaged files, which may be the reason. Other levels may still work.',
};

export function translate(root) {
  for (const el of root.querySelectorAll('[data-t]')) {
    el.textContent = t[el.dataset.t];
  }
  document.getElementById('volume').setAttribute('aria-label', 'Volume');
}

export function size(bytes) {
  const mb = bytes / 1048576;
  return mb >= 1024 ? `${(mb / 1024).toFixed(1)} GB` : `${mb.toFixed(mb < 10 ? 1 : 0)} MB`;
}
