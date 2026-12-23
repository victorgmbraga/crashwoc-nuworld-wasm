// The pad drawn over the picture: a floating stick on the left half, buttons on the right.
const BIT = { L2: 1, R2: 2, L1: 4, R1: 8, T: 0x10, O: 0x20, X: 0x40, S: 0x80, SELECT: 0x100, START: 0x800 };
// name, label, right or left edge, distance from it, from the bottom, size: in units of the short side.
const BUTTONS = [
  ['X', '✕', 'right', .20, .06, .17], ['O', '○', 'right', .04, .21, .17], ['S', '□', 'right', .36, .21, .17],
  ['T', '△', 'right', .20, .36, .17], ['R1', 'R1', 'right', .04, .60, .15], ['L1', 'L1', 'left', .04, .60, .15],
  ['START', 'START', 'right', .24, .82, .13], ['SELECT', 'SELECT', 'left', .24, .82, .13],
];
const STICK = .36;

export function touchPad(root, send) {
  const held = new Map(); // pointer -> bits
  let stick = 0;
  root.replaceChildren();
  const update = () => send([...held.values()].reduce((a, b) => a | b, 0), stick);
  const unit = (v) => `calc(${v} * min(100vw, 100vh))`;
  const place = (el, side, x, y, size) => {
    el.style[side] = `calc(${unit(x)} + env(safe-area-inset-${side}))`;
    el.style.bottom = unit(y);
    el.style.width = el.style.height = unit(size);
  };

  for (const [name, label, side, x, y, size] of BUTTONS) {
    const el = document.createElement('div');
    el.textContent = label;
    el.dataset.button = name;
    el.style.fontSize = label.length > 2 ? unit(.024) : unit(.06);
    place(el, side, x, y, size);
    el.classList.toggle('flat', label.length > 2);
    if (label.length > 2) {
      el.style.height = unit(size * .5);
    }
    el.addEventListener('pointerdown', (e) => {
      e.preventDefault();
      el.setPointerCapture(e.pointerId);
      el.classList.add('on');
      held.set(e.pointerId, BIT[name]);
      update();
    });
    for (const type of ['pointerup', 'pointercancel', 'lostpointercapture']) {
      el.addEventListener(type, (e) => {
        el.classList.remove('on');
        if (held.delete(e.pointerId)) {
          update();
        }
      });
    }
    root.append(el);
  }

  const base = document.createElement('div'), knob = document.createElement('div');
  base.dataset.button = 'STICK';
  knob.className = 'knob';
  base.append(knob);
  place(base, 'left', .06, .08, STICK);
  const move = (e) => {
    const box = base.getBoundingClientRect(), r = box.width / 2;
    let x = (e.clientX - box.left - r) / r, y = (e.clientY - box.top - r) / r;
    const far = Math.max(1, Math.hypot(x, y));
    x /= far;
    y /= far;
    knob.style.transform = `translate(${x * r * .6}px, ${y * r * .6}px)`;
    const byte = (v) => Math.round(127.5 + v * 127.5);
    stick = 0x10000 | byte(y) << 8 | byte(x);
    update();
  };
  base.addEventListener('pointerdown', (e) => {
    e.preventDefault();
    base.setPointerCapture(e.pointerId);
    move(e);
  });
  base.addEventListener('pointermove', (e) => base.hasPointerCapture(e.pointerId) && move(e));
  for (const type of ['pointerup', 'pointercancel']) {
    base.addEventListener(type, () => {
      stick = 0;
      knob.style.transform = '';
      update();
    });
  }
  root.append(base);
}
