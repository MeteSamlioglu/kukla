// Builds poyraz.kukla.json: bones, meshes, face shapes and animations, all as Kukla commands.
//   node rig.mjs [kukla-cli binary]
// Rebuilding overwrites edits made to the file in the editor.
import { execFileSync } from 'node:child_process';
import { rmSync } from 'node:fs';
import { fileURLToPath } from 'node:url';
import { RECT, EYE, EYE_X, EYE_Y, MOUTH, MOUTH_Y, BROW_Y, CHEEK } from './shapes.mjs';

const cli = process.argv[2] ?? fileURLToPath(new URL('../../../build/kukla-cli', import.meta.url));
const file = fileURLToPath(new URL('../poyraz.kukla.json', import.meta.url));
const commands = [];
const mouthY = (m, middle, s) => {
  const q = Math.max(0, 1 - Math.min(1, s * s));
  return m.c + (middle - m.c) * ((1 - (m.round ?? 0)) * q + (m.round ?? 0) * Math.sqrt(q));
};
const round = (v, digits = 3) => +v.toFixed(digits) + 0;
const clamp = (v, a, b) => Math.min(b, Math.max(a, v));
const lerp = (a, b, t) => a + (b - a) * t;
const smooth = (a, b, v) => { const t = clamp((v - a) / (b - a), 0, 1); return t * t * (3 - 2 * t); };
const RAD = Math.PI / 180;

// ---- Bones, given by their place and angle in the world ----
const bones = [], boneAt = {};
function bone(name, parent, x, y, angle = 0, length = 0) {
  const p = parent && boneAt[parent];
  let local = { x, y, rotation: angle };
  if (p) {
    const dx = x - p.wx, dy = y - p.wy, c = Math.cos(p.wa * RAD), s = Math.sin(p.wa * RAD);
    local = { x: dx * c + dy * s, y: -dx * s + dy * c, rotation: angle - p.wa };
  }
  const b = { name, parent, length, ...local, wx: x, wy: y, wa: angle };
  bones.push(b); boneAt[name] = b;
  commands.push({ op: 'create_bone', name, ...(parent ? { parent } : {}), length: round(length), x: round(local.x), y: round(local.y), rotation: round(local.rotation) });
}
const chain = (names, parent, points) => names.forEach((name, i) => {
  const [x, y] = points[i], [u, v] = points[i + 1];
  bone(name, i ? names[i - 1] : parent, x, y, Math.atan2(v - y, u - x) / RAD, Math.hypot(u - x, v - y));
});
const SIDES = [['left', -1], ['right', 1]];

bone('root', null, 0, 0);
bone('pelvis', 'root', 0, 88, 90, 16);
bone('torso', 'pelvis', 0, 104, 90, 96);
bone('head', 'torso', 0, 204, 90, 130);
bone('face', 'head', 0, 250);
bone('skirt', 'pelvis', 0, 112, -90, 50);
chain(['cape_1', 'cape_2'], 'torso', [[0, 192], [0, 112], [0, 26]]);
chain(['lock_1', 'lock_2'], 'head', [[82, 400], [136, 418], [176, 372]]);
chain(['lock_small'], 'head', [[-88, 350], [-136, 312]]);
bone('crown', 'head', 0, 392, 90, 60);
for (const [side, k] of SIDES) {
  const flip = (points) => points.map(([x, y]) => [x * k, y]);
  chain([`cape_${side}_1`, `cape_${side}_2`], 'torso', flip([[34, 190], [82, 112], [122, 34]]));
  chain([`arm_${side}`, `forearm_${side}`, `hand_${side}`], 'torso', flip([[76, 186], [104, 144], [121, 106], [134, 68]]));
  chain([`thigh_${side}`, `shin_${side}`], 'pelvis', flip([[33, 92], [37, 58], [34, 24]]));
  bone(`foot_${side}`, 'root', 36 * k, 6);
  bone(`ankle_${side}`, `foot_${side}`, 34 * k, 24);
  bone(`eye_${side}`, 'face', EYE_X * k, EYE_Y);
  bone(`pupil_${side}`, `eye_${side}`, (EYE_X - 2) * k, EYE_Y - 1);
  bone(`brow_${side}`, 'face', EYE_X * k, BROW_Y);
  bone(`cheek_${side}`, 'face', CHEEK[0] * k, CHEEK[1]);
}
bone('nose', 'face', 0, 251);
bone('mouth', 'face', 0, MOUTH_Y);
bone('tear', 'face', EYE_X + 14, 244);
for (const i of [1, 2, 3, 4]) bone(`star_${i}`, 'root', 0, 230);
for (const i of [1, 2, 3]) bone(`zed_${i}`, 'root', 140, 405);
bone('mark', 'head', 0, 520);
for (const [side, k] of SIDES) commands.push({ op: 'create_ik', name: `leg_${side}`, bone: `shin_${side}`, target: `ankle_${side}`, chain: 2, bendUp: k > 0, mix: 1 });

// ---- Slots and images, back to front ----
const slots = {};
// at: where the scene's (or the part's own) origin lies; flip mirrors the image.
function slot(name, boneName, image, { at = [0, 0], flip = false, hidden = false } = {}) {
  const b = boneAt[boneName], [l, bo, r, t] = RECT[image];
  const cx = (l + r) / 2 * (flip ? -1 : 1) + at[0], cy = (bo + t) / 2 + at[1];
  const dx = cx - b.wx, dy = cy - b.wy, c = Math.cos(b.wa * RAD), s = Math.sin(b.wa * RAD);
  slots[name] = { image, rect: RECT[image], flip, at };
  commands.push({ op: 'create_slot', name, bone: boneName },
    { op: 'set_attachment', slot: name, name: image, image: `images/${image}.png`, width: r - l, height: t - bo,
      x: round(dx * c + dy * s), y: round(-dx * s + dy * c), rotation: round(-b.wa), scaleX: flip ? -1 : 1 },
    { op: 'set_slot', name, attachment: hidden ? '' : image });
}
// A grid over the image; weigh(x, y) takes scene points and returns {bone: weight}.
function grid(name, columns, rows, weigh) {
  const { image, rect: [l, b, r, t], flip } = slots[name];
  const points = [], weights = [], triangles = [];
  for (let j = 0; j <= rows; ++j) for (let i = 0; i <= columns; ++i) {
    const x = lerp(l, r, i / columns), y = lerp(b, t, j / rows);
    points.push([round(x - (l + r) / 2), round(y - (b + t) / 2)]);
    weights.push(weigh(flip ? -x : x, y));
    if (i < columns && j < rows) { const a = j * (columns + 1) + i, u = a + columns + 1; triangles.push([a, a + 1, u + 1], [a, u + 1, u]); }
  }
  commands.push({ op: 'set_mesh', slot: name, name: image, points, triangles, weights });
}
// Follows a chain smoothly: weights slide from bone to bone along its length.
const along = (names, soft) => (x, y) => {
  let best = [Infinity, 0], start = 0;
  const joints = [];
  names.forEach((n, i) => {
    const b = boneAt[n], ux = Math.cos(b.wa * RAD), uy = Math.sin(b.wa * RAD);
    const q = clamp((x - b.wx) * ux + (y - b.wy) * uy, i ? 0 : -60, b.length + (i === names.length - 1 ? 60 : 0));
    const d = Math.hypot(b.wx + ux * q - x, b.wy + uy * q - y);
    if (d < best[0]) best = [d, start + q];
    start += b.length; joints.push(start);
  });
  const w = {}; let left = 1;
  names.forEach((n, i) => {
    const pass = i === names.length - 1 ? 0 : smooth(joints[i] - soft, joints[i] + soft, best[1]);
    w[n] = round(left * (1 - pass), 4); left *= pass;
  });
  return w;
};

const blend = (a, b, t) => Object.fromEntries([...new Set([...Object.keys(a), ...Object.keys(b)])].map((n) => [n, round(lerp(a[n] ?? 0, b[n] ?? 0, t), 4)]));
slot('cape', 'torso', 'cape');
const capeMiddle = along(['cape_1', 'cape_2'], 40), capeSides = SIDES.map(([side]) => along([`cape_${side}_1`, `cape_${side}_2`], 40));
grid('cape', 16, 12, (x, y) => blend({ torso: 1 }, blend(capeMiddle(x, y), capeSides[x < 0 ? 0 : 1](x, y), smooth(8, 85, Math.abs(x))), smooth(205, 165, y)));
slot('hair_back', 'head', 'hair_back');
slot('lock', 'lock_1', 'lock'); grid('lock', 12, 9, along(['lock_1', 'lock_2'], 26));
slot('lock_small', 'lock_small', 'lock_small');
for (const [side, k] of SIDES) { slot(`leg_${side}`, `thigh_${side}`, 'leg', { flip: k < 0 }); grid(`leg_${side}`, 4, 12, along([`thigh_${side}`, `shin_${side}`], 14)); }
for (const [side, k] of SIDES) slot(`boot_${side}`, `foot_${side}`, 'boot', { flip: k < 0 });
slot('coat', 'torso', 'coat');
grid('coat', 12, 14, (_, y) => blend(blend({ torso: 1 }, { pelvis: 1 }, smooth(150, 112, y)), { skirt: 1 }, smooth(116, 72, y)));
for (const [side, k] of SIDES) {
  slot(`hand_${side}`, `hand_${side}`, 'hand', { flip: k < 0 });
  const b = boneAt[`hand_${side}`], [l, bo, r, t] = RECT.hand_open, dx = (l + r) / 2 * k - b.wx, dy = (bo + t) / 2 - b.wy, c = Math.cos(b.wa * RAD), s = Math.sin(b.wa * RAD);
  commands.push({ op: 'set_attachment', slot: `hand_${side}`, name: 'hand_open', image: 'images/hand_open.png', width: r - l, height: t - bo,
    x: round(dx * c + dy * s), y: round(-dx * s + dy * c), rotation: round(-b.wa), scaleX: k });
}
for (const [side, k] of SIDES) { slot(`sleeve_${side}`, `arm_${side}`, 'sleeve', { flip: k < 0 }); grid(`sleeve_${side}`, 14, 16, along([`arm_${side}`, `forearm_${side}`], 20)); }
slot('mantle', 'torso', 'mantle');  // Lifts a little with the arms.
grid('mantle', 14, 6, (x) => blend({ torso: 1 }, { [`arm_${x < 0 ? 'left' : 'right'}`]: 1 }, 0.32 * smooth(45, 112, Math.abs(x))));
slot('head', 'head', 'head');
const EYES = SIDES.map(([side]) => side);
for (const [side, k] of SIDES) {
  const at = [EYE_X * k, EYE_Y], flip = k < 0;
  slot(`cheek_${side}`, `cheek_${side}`, 'cheek', { at: [CHEEK[0] * k, CHEEK[1]] });
  slot(`eye_${side}`, `eye_${side}`, 'eye', { at });
  slot(`pupil_${side}`, `pupil_${side}`, 'pupil', { at: [(EYE_X - 2) * k, EYE_Y - 1] });
  for (const part of ['lower_lid', 'lid', 'lower_lash', 'lash']) slot(`${part}_${side}`, `eye_${side}`, part, { at, flip });
}
slot('nose', 'nose', 'nose', { at: [0, 251] });
slot('mouth', 'mouth', 'mouth', { at: [0, MOUTH_Y] });
slot('hair', 'head', 'hair');
for (const [side, k] of SIDES) slot(`brow_${side}`, `brow_${side}`, 'brow', { at: [EYE_X * k, BROW_Y], flip: k < 0 });
slot('tear', 'tear', 'tear', { at: [EYE_X + 14, 244], hidden: true });
slot('crown', 'crown', 'crown');
for (const i of [1, 2, 3, 4]) slot(`star_${i}`, `star_${i}`, 'star', { at: [0, 230], hidden: true });
for (const i of [1, 2, 3]) slot(`zed_${i}`, `zed_${i}`, 'zed', { at: [140, 405], hidden: true });
slot('mark', 'mark', 'mark', { at: [0, 520], hidden: true });

// ---- Face meshes: columns across, rows between an upper and a lower edge ----
function strip(slotName, image, columns, rows) {  // rows are listed from the top down.
  const [l, b, r, t] = RECT[image], n = columns.length, triangles = [];
  for (let j = 0; j + 1 < rows.length; ++j) for (let i = 0; i + 1 < n; ++i) {
    const a = j * n + i, d = a + n; triangles.push([d, d + 1, a + 1], [d, a + 1, a]);
  }
  const points = rows.flatMap((row) => columns.map((s) => row(s))).map(([x, y]) => [round(x - (l + r) / 2), round(y - (b + t) / 2)]);
  commands.push({ op: 'set_mesh', slot: slotName, name: image, points, triangles });
}
const LID_COLUMNS = Array.from({ length: 25 }, (_, i) => round(Math.sin((i / 12 - 1) * Math.PI / 2), 4));
const MOUTH_COLUMNS = [-1.1, ...Array.from({ length: 21 }, (_, i) => round(Math.sin((i / 10 - 1) * Math.PI / 2), 4)), 1.1];
const arc = (s) => EYE.ry * Math.sqrt(1 - s * s);
const mid = (a, b) => [(a[0] + b[0]) / 2, (a[1] + b[1]) / 2];
const outside = (s, side) => [s * (EYE.rx + 5.5), side * Math.sqrt(1 - s * s) * (EYE.ry + 7.5)];
// The eye's edge moved sideways by `by`, so the lash line is equally thick all along it.
const lash = (edge, half) => (s) => {
  const angle = clamp(Math.asin(s), -1.5, 1.5), at = (a) => [Math.sin(a) * EYE.rx, edge(Math.sin(a))];
  const [x0, y0] = at(angle - 0.02), [x1, y1] = at(angle + 0.02), l = Math.hypot(x1 - x0, y1 - y0) || 1;
  const by = half * (1 - 0.7 * Math.abs(s) ** 7);  // Lashes end in a point.
  const ux = (x1 - x0) / l, uy = (y1 - y0) / l, more = Math.abs(s) === 1 ? s * 1.5 : 0;  // The two lashes overlap at the corners.
  return [s * EYE.rx + ux * more - uy * by, edge(s) + uy * more + ux * by];
};
// close 0..1; tilt > 0 lowers the outer end (sad), < 0 the inner end (stern).
const upperEdge = (close, tilt) => (s) => clamp(arc(s) - close * 2 * arc(s) - tilt * s * 10 * smooth(0, 0.25, close), -arc(s), arc(s));
const lowerEdge = (close) => (s) => -arc(s) + close * 2 * arc(s);
const lidRows = (edge, side) => {
  const line = (s) => [s * EYE.rx, edge(s)];
  return [(s) => outside(s, side), (s) => mid(outside(s, side), line(s)), line];
};
const lashRows = (edge) => [lash(edge, 3.6), lash(edge, -3.6)];
const LASH = [(s) => [s * EYE.rx, 3.6], (s) => [s * EYE.rx, -3.6]];
const mouthRows = (m) => {
  const x = (s) => s * m.w, top = (s) => mouthY(m, m.t, s), low = (s) => Math.min(mouthY(m, m.b, s), top(s));
  const beside = (curve, by) => (s) => {
    const e = clamp(s, -0.98, 0.98), dx = 0.02 * m.w, dy = curve(e + 0.01) - curve(e - 0.01), l = Math.hypot(dx, dy);
    return [x(s) - dy / l * by, curve(s) + dx / l * by];
  };
  return [beside(top, 3.6), ...[0, 0.25, 0.5, 0.75, 1].map((q) => (s) => [x(s), lerp(top(s), low(s), q)]), beside(low, -3.6)];
};
for (const side of EYES) {
  strip(`lid_${side}`, 'lid', LID_COLUMNS, lidRows(upperEdge(1, 0), 1));
  strip(`lower_lid_${side}`, 'lower_lid', LID_COLUMNS, lidRows(lowerEdge(1), -1));
  strip(`lash_${side}`, 'lash', LID_COLUMNS, LASH);
  strip(`lower_lash_${side}`, 'lower_lash', LID_COLUMNS, LASH);
}
strip('mouth', 'mouth', MOUTH_COLUMNS, mouthRows(MOUTH));
const offsets = (columns, from, to) => from.flatMap((row, j) => columns.map((s) => {
  const [a, b] = row(s), [c, d] = to[j](s); return [round(c - a, 2), round(d - b, 2)];
}));
const LIDS = {  // [upper, tilt, lower]
  open: [0.06, 0, 0], soft: [0.16, 0.15, 0.04], wide: [0, 0, 0], shut: [0.96, 0, 0.04], happy: [0.2, 0, 0.8], squint: [0.12, 0, 0.3],
  sad: [0.3, 0.9, 0.05], weep: [0.62, 0.9, 0.1], think: [0.3, -0.3, 0.12], sleepy: [0.58, 0.2, 0.05],
};
const MOUTHS = {
  smile: { w: 22, c: 5, t: -7, b: -7 }, grin: { w: 25, c: 6, t: -1, b: -15 }, laugh: { w: 27, c: 7, t: 2, b: -26 },
  sad: { w: 16, c: -7, t: 2, b: 2 }, wail: { w: 19, c: -11, t: 4, b: -7 }, oh: { w: 10, c: -4, t: 7, b: -16, round: 1 },
  hm: { w: 14, c: -1, t: -2, b: -2 }, small: { w: 13, c: 2, t: -4, b: -4 }, yawn: { w: 18, c: -2, t: 15, b: -28, round: 1 },
  snore: { w: 8, c: -2, t: 5, b: -8, round: 1 }, press: { w: 22, c: 0, t: -1, b: -1 },
};

// ---- Animation helpers ----
const EASE = { io: [0.42, 0, 0.58, 1], out: [0.16, 0.8, 0.3, 1], in: [0.6, 0, 0.9, 0.5], back: [0.3, 1.5, 0.6, 1], rise: [0.33, 0.67, 0.67, 1], fall: [0.33, 0, 0.67, 0.33], lin: 'linear', hold: 'stepped' };
function bezier([x1, y1, x2, y2], t) {
  let a = 0, b = 1;
  const f = (p, q, s) => 3 * (1 - s) ** 2 * s * p + 3 * (1 - s) * s * s * q + s ** 3;
  for (let i = 0; i < 30; ++i) { const m = (a + b) / 2; if (f(x1, x2, m) < t) a = m; else b = m; }
  return f(y1, y2, (a + b) / 2);
}
function sample(keys, time) {
  if (time <= keys[0][0]) return keys[0][1];
  for (let i = 1; i < keys.length; ++i) if (time < keys[i][0]) {
    const [t0, v0, ease = 'io'] = keys[i - 1], [t1, v1] = keys[i], t = (time - t0) / (t1 - t0), c = EASE[ease];
    return v0 + (v1 - v0) * (c === 'linear' ? t : c === 'stepped' ? 0 : bezier(c, t));
  }
  return keys.at(-1)[1];
}
const FACTORS = new Set(['scaleX', 'scaleY']);

function worldAt(tracks, extra, time) {
  const world = {};
  for (const b of bones) {
    const v = (c) => (tracks[`${b.name}.${c}`] ? sample(tracks[`${b.name}.${c}`], time) : FACTORS.has(c) ? 1 : 0);
    const r = (b.rotation + v('rotation') + (extra[b.name] ?? 0)) * RAD, sx = v('scaleX'), sy = v('scaleY');
    const l = [Math.cos(r) * sx, -Math.sin(r) * sy, Math.sin(r) * sx, Math.cos(r) * sy, b.x + v('x'), b.y + v('y')];
    const p = b.parent && world[b.parent];
    world[b.name] = p ? [p[0] * l[0] + p[1] * l[2], p[0] * l[1] + p[1] * l[3], p[2] * l[0] + p[3] * l[2], p[2] * l[1] + p[3] * l[3],
      p[0] * l[4] + p[1] * l[5] + p[4], p[2] * l[4] + p[3] * l[5] + p[5]] : l;
  }
  return world;
}
// Soft parts: each bone is a damped spring that is thrown around by whatever carries it.
const SOFT = [  // name, stiffness, damping, follow-through, largest angle
  ['lock_1', 170, 10, 0.55, 22], ['lock_2', 120, 8, 0.75, 38], ['lock_small', 190, 9, 0.6, 28], ['crown', 320, 14, 0.22, 7],
  ['skirt', 210, 13, 0.3, 12], ['cape_1', 120, 10, 0.5, 20], ['cape_2', 85, 8, 0.7, 34],
];
for (const [side] of SIDES) SOFT.push([`cape_${side}_1`, 115, 10, 0.55, 24], [`cape_${side}_2`, 80, 7.5, 0.75, 38]);

function simulate(tracks, duration, loop) {
  const STEP = 1 / 120, count = Math.round(duration / STEP), passes = loop ? 4 : 1;
  const state = Object.fromEntries(SOFT.map(([n]) => [n, { a: 0, v: 0, past: [] }]));
  const result = Object.fromEntries(SOFT.map(([n]) => [n, []]));
  for (let pass = 0; pass < passes; ++pass) for (let i = 0; i <= count; ++i) {
    if (loop && i === count && pass < passes - 1) break;
    const extra = Object.fromEntries(SOFT.map(([n]) => [n, state[n].a]));
    const world = worldAt(tracks, extra, i * STEP);
    for (const [name, k, c, follow, limit] of SOFT) {
      const s = state[name], b = boneAt[name], p = world[b.parent], w = world[name];
      s.past.push([w[4], w[5], Math.atan2(p[2], p[0])]);
      if (s.past.length > 9) s.past.shift();
      let push = 0;
      if (s.past.length === 9) {  // Second differences over a few steps, so key corners do not kick.
        const [o, m, n] = [s.past[0], s.past[4], s.past[8]], h = (4 * STEP) ** 2;
        const turn = (d) => Math.atan2(Math.sin(d), Math.cos(d));
        const ax = (n[0] - 2 * m[0] + o[0]) / h, ay = (n[1] - 2 * m[1] + o[1]) / h;
        const spin = (turn(n[2] - m[2]) - turn(m[2] - o[2])) / h, len = Math.max(b.length, 40), dir = Math.atan2(w[2], w[0]);
        push = -(Math.cos(dir) * ay - Math.sin(dir) * ax) / len - spin * 0.6;
      }
      s.v += (clamp(push * follow, -90, 90) / RAD - k * s.a - c * s.v) * STEP;
      s.a += s.v * STEP;
      if (Math.abs(s.a) > limit) { s.a = Math.sign(s.a) * limit; s.v *= 0.4; }
      if (pass === passes - 1) result[name].push(s.a);
    }
  }
  for (const [name] of SOFT) {
    const r = result[name];
    if (!loop) for (let i = 0; i < r.length; ++i) r[i] *= 1 - smooth(duration - 0.35, duration, i * STEP);
    else r[r.length - 1] = r[0];
  }
  return { result, STEP };
}
// Keeps only the samples that a straight line between keys would miss.
function thin(values, step, tolerance) {
  const keep = new Set([0, values.length - 1]);
  (function split(a, b) {
    let worst = 0, at = -1;
    for (let i = a + 1; i < b; ++i) { const e = Math.abs(values[i] - lerp(values[a], values[b], (i - a) / (b - a))); if (e > worst) [worst, at] = [e, i]; }
    if (worst > tolerance) { keep.add(at); split(a, at); split(at, b); }
  })(0, values.length - 1);
  return [...keep].sort((a, b) => a - b).map((i) => [i * step, values[i], 'lin']);
}

const report = [];
function animation(name, duration, { loop = false, move, lids, mouth, show = [], hands = [], front = [], events = [], blinks = [] }) {
  commands.push({ op: 'create_animation', name, duration });
  const tracks = {};
  for (const [key, keys] of Object.entries(move)) {
    // "arms.rotation" and the like drive both sides, mirrored.
    const [target, channel] = key.split('.');
    const pair = { arms: 'arm', forearms: 'forearm', hands: 'hand', feet: 'foot', pupils: 'pupil', brows: 'brow', cheeks: 'cheek', eyes: 'eye' }[target];
    if (!pair) { tracks[key] = keys; continue; }
    for (const [side, k] of SIDES) {
      const mirrored = channel === 'rotation' || (channel === 'x' && target !== 'pupils') || (channel === 'y' && target === 'arms');
      tracks[`${pair}_${side}.${channel}`] = keys.map(([t, v, e]) => [t, mirrored ? v * k : v, e]);
    }
  }
  // Effects are hidden by the end, so they can return to their start unseen.
  for (const [key, keys] of Object.entries(tracks))
    if (/^(star|zed|tear|mark)/.test(key) && keys.at(-1)[1] !== keys[0][1])
      tracks[key] = [...keys.slice(0, -1), [keys.at(-1)[0], keys.at(-1)[1], 'hold'], [duration, keys[0][1]]];
  const FACE_SCALE = { 'face.x': 0.7, 'face.y': 0.8, 'pupil_left.x': 0.65, 'pupil_right.x': 0.65, 'pupil_left.y': 0.6, 'pupil_right.y': 0.6, 'brow_left.y': 0.7, 'brow_right.y': 0.7 };
  for (const [key, by] of Object.entries(FACE_SCALE)) if (tracks[key]) tracks[key] = tracks[key].map(([t, v, e]) => [t, v * by, e]);
  const { result, STEP } = simulate(tracks, duration, loop);
  for (const [bone] of SOFT) {
    const own = tracks[`${bone}.rotation`];
    tracks[`${bone}.rotation`] = thin(result[bone].map((v, i) => v + (own ? sample(own, i * STEP) : 0)), STEP, 0.25);
  }
  let count = 0;
  for (const [key, keys] of Object.entries(tracks)) {
    const [target, channel] = key.split('.');
    const where = channel === 'alpha' ? { slot: target } : { bone: target };
    for (const [time, value, ease = 'io'] of keys) { commands.push({ op: 'set_key', animation: name, ...where, channel, time: round(time, 4), value: round(value), curve: EASE[ease] }); ++count; }
  }
  // Blinks are laid over the lid shape that is current at the time.
  const face = lids.map(([t, shape, e]) => [t, LIDS[shape], e]);
  const lidAt = (t) => [0, 1, 2].map((i) => sample(face.map(([a, v, e]) => [a, v[i], e]), t));
  const keys = [...face];
  for (const t of blinks) keys.push([t, lidAt(t), 'in'], [t + 0.07, LIDS.shut, 'lin'], [t + 0.11, LIDS.shut, 'out'], [t + 0.26, lidAt(t + 0.26), 'io']);
  keys.sort((a, b) => a[0] - b[0]);
  for (const side of EYES) for (const [time, [up, tilt, low], ease = 'io'] of keys) {
    const curve = EASE[ease === 'back' ? 'out' : ease];
    const upper = upperEdge(up, tilt), lower = lowerEdge(low);
    for (const [slotName, attachment, from, to] of [
      [`lid_${side}`, 'lid', lidRows(upperEdge(1, 0), 1), lidRows(upper, 1)], [`lash_${side}`, 'lash', LASH, lashRows(upper)],
      [`lower_lid_${side}`, 'lower_lid', lidRows(lowerEdge(1), -1), lidRows(lower, -1)], [`lower_lash_${side}`, 'lower_lash', LASH, lashRows(lower)],
    ]) commands.push({ op: 'set_deform_key', animation: name, slot: slotName, attachment, time: round(time, 4), curve, offsets: offsets(LID_COLUMNS, from, to) });
  }
  for (const [time, shape, ease = 'io'] of mouth)
    commands.push({ op: 'set_deform_key', animation: name, slot: 'mouth', attachment: 'mouth', time, curve: EASE[ease], offsets: offsets(MOUTH_COLUMNS, mouthRows(MOUTH), mouthRows(MOUTHS[shape])) });
  for (const [slotName, from, to] of show) {
    commands.push({ op: 'set_attachment_key', animation: name, slot: slotName, time: from, attachment: slots[slotName].image });
    if (to < duration) commands.push({ op: 'set_attachment_key', animation: name, slot: slotName, time: to, attachment: '' });
  }
  for (const [side, from, to] of hands)  // Open hands for a while.
    commands.push({ op: 'set_attachment_key', animation: name, slot: `hand_${side}`, time: from, attachment: 'hand_open' }, { op: 'set_attachment_key', animation: name, slot: `hand_${side}`, time: to, attachment: 'hand' });
  for (const [slotName, from, to] of front) {  // Draws a slot in front of the face for a while.
    const order = Object.keys(slots), moved = order.filter((n) => n !== slotName);
    moved.splice(moved.indexOf('mouth') + 1, 0, slotName);
    commands.push({ op: 'set_draw_order_key', animation: name, time: from, order: moved }, { op: 'set_draw_order_key', animation: name, time: to, order });
  }
  for (const [time, event] of events) commands.push({ op: 'set_event', animation: name, time, name: event, number: 0, text: '' });
  report.push(`${name} ${duration}s, ${count} keys`);
}
// Squash and stretch: v > 1 is tall and thin. The hips sink into the knees, which IK bends,
// and the upper body gives a little.
const squash = (keys) => ({
  'pelvis.y': keys.map(([t, v, e]) => [t, (v - 1) * (v < 1 ? 85 : 12), e]),
  'torso.scaleX': keys.map(([t, v, e]) => [t, 1 + (v - 1) * 0.42, e]), 'torso.scaleY': keys.map(([t, v, e]) => [t, 1 + (1 - v) * 0.36, e]),
});
const burst = (star, at, x, y, size = 1) => ({
  [`star_${star}.x`]: [[at, x * 0.35, 'out'], [at + 0.7, x]], [`star_${star}.y`]: [[at, y * 0.3, 'out'], [at + 0.7, y]],
  [`star_${star}.rotation`]: [[at, -40, 'out'], [at + 0.7, 60]],
  [`star_${star}.scaleX`]: [[at, 0.1, 'back'], [at + 0.25, size, 'io'], [at + 0.7, 0.05]], [`star_${star}.scaleY`]: [[at, 0.1, 'back'], [at + 0.25, size, 'io'], [at + 0.7, 0.05]],
});

// ---- Animations. All reactions start and end in the pose that idle starts in. ----
animation('idle', 4, {
  loop: true, blinks: [1.15, 3.2, 3.5],
  move: {
    ...squash([[0, 1], [1, 0.965], [2, 1], [3, 0.965], [4, 1]]),
    'pelvis.rotation': [[0, 0], [1, 1.4], [3, -1.4], [4, 0]], 'head.rotation': [[0, 0], [0.9, -1.5], [1.5, 2.5], [2.5, 3], [3.2, -2], [4, 0]],
    'face.y': [[0, 0], [1.4, 0], [1.65, 7, 'io'], [2.5, 7], [2.8, 0], [4, 0]], 'face.x': [[0, 0], [1, 2], [2, 0], [3, 2], [4, 0]],
    'pupils.x': [[0, 0], [1.35, 0, 'out'], [1.5, -6], [2.45, -6, 'out'], [2.65, 0], [4, 0]], 'pupils.y': [[0, 0], [1.35, 0], [1.5, 2], [2.45, 2], [2.65, 0], [4, 0]],
    'crown.rotation': [[0, 0], [1.7, 1.5], [3.2, -1.5], [4, 0]],
    'arms.rotation': [[0, 0], [1.1, 6], [2, 0], [3.1, 6], [4, 0]], 'forearms.rotation': [[0, 0], [1.25, 8], [2.1, 0], [3.25, 8], [4, 0]],
    'brows.y': [[0, 0], [1.4, 0], [1.6, 4], [2.5, 4], [2.8, 0], [4, 0]],
  },
  lids: [[0, 'open'], [4, 'open']], mouth: [[0, 'smile'], [1.4, 'smile'], [1.7, 'small'], [2.5, 'small'], [2.8, 'smile'], [4, 'smile']],
});
animation('wave', 2.4, {
  blinks: [0.12], hands: [['right', 0.3, 2]],
  move: {
    ...squash([[0, 1], [0.18, 0.93, 'out'], [0.42, 1.06], [0.7, 1], [1.9, 1], [2.1, 0.97], [2.4, 1]]),
    'pelvis.rotation': [[0, 0], [0.4, 5], [1.8, 5], [2.3, 0], [2.4, 0]], 'head.rotation': [[0, 0], [0.2, -3], [0.55, 7], [1.1, 4], [1.6, 7], [2.3, 0], [2.4, 0]],
    'arm_right.rotation': [[0, 0], [0.16, -14, 'out'], [0.5, 92], [1.8, 90], [2.2, -4], [2.4, 0]],
    'forearm_right.rotation': [[0, 0], [0.4, -20], [0.65, 38], [0.88, -24], [1.11, 38], [1.34, -24], [1.57, 38], [1.8, 0], [2.15, 14], [2.4, 0]],
    'arm_left.rotation': [[0, 0], [0.5, -14], [1.8, -14], [2.4, 0]], 'brows.y': [[0, 0], [0.4, 7], [1.7, 7], [2.2, 0], [2.4, 0]],
    'face.x': [[0, 0], [0.5, 4], [1.8, 4], [2.3, 0], [2.4, 0]], 'cheeks.scaleX': [[0, 1], [0.5, 1.15], [1.8, 1.15], [2.4, 1]],
  },
  lids: [[0, 'open'], [0.5, 'open'], [0.75, 'squint'], [1.7, 'squint'], [2.1, 'open'], [2.4, 'open']],
  mouth: [[0, 'smile'], [0.2, 'small'], [0.45, 'laugh'], [1.1, 'grin'], [1.5, 'laugh'], [1.9, 'grin'], [2.25, 'smile'], [2.4, 'smile']],
});
animation('joy', 2.8, {
  hands: [['left', 0.3, 2.35], ['right', 0.3, 2.35]],
  events: [[0.3, 'jump'], [0.8, 'land'], [1.02, 'jump'], [1.6, 'land']],
  show: [['star_1', 0.35, 1.05], ['star_2', 0.42, 1.12], ['star_3', 1.15, 1.85], ['star_4', 1.22, 1.92]],
  move: {
    ...squash([[0, 1], [0.22, 0.76, 'in'], [0.32, 1.16, 'io'], [0.55, 1.02, 'io'], [0.78, 1.1, 'lin'], [0.88, 0.74, 'io'], [1.02, 0.8, 'in'], [1.1, 1.2, 'io'], [1.32, 1.02, 'io'], [1.58, 1.12, 'lin'], [1.7, 0.72, 'io'], [1.92, 1.1], [2.14, 0.96], [2.36, 1.015], [2.6, 1], [2.8, 1]]),
    'root.y': [[0, 0], [0.3, 0, 'rise'], [0.55, 74, 'fall'], [0.8, 0], [1.02, 0, 'rise'], [1.31, 112, 'fall'], [1.6, 0], [2.8, 0]],
    'pelvis.rotation': [[0, 0], [0.3, 0], [0.55, 6], [0.8, 0], [1.05, 0], [1.31, -8], [1.6, 0], [2.8, 0]],
    'head.rotation': [[0, 0], [0.22, 0], [0.55, 7], [0.85, 0], [1.31, -8], [1.65, 0], [1.95, 4], [2.4, 0], [2.8, 0]],
    'arms.rotation': [[0, 0], [0.22, -26, 'out'], [0.46, 88], [0.75, 76], [0.92, 34, 'out'], [1.22, 96], [1.55, 82], [1.75, 50], [2.0, 74], [2.45, -6], [2.65, 2], [2.8, 0]],
    'forearms.rotation': [[0, 0], [0.25, -20], [0.5, 16], [0.85, -20], [1.25, 18], [1.7, -20], [2.0, 14], [2.5, -6], [2.8, 0]],
    'feet.rotation': [[0, 0], [0.3, 0], [0.42, -28], [0.7, -10], [0.8, 0], [1.02, 0], [1.15, -34], [1.5, -10], [1.6, 0], [2.8, 0]],
    'feet.y': [[0, 0], [0.3, 0], [0.5, 10], [0.8, 0], [1.02, 0], [1.3, 18], [1.6, 0], [2.8, 0]],
    'face.x': [[0, 0], [0.22, -7], [0.5, 8], [0.88, -5], [1.3, 9], [1.7, -6], [2.0, 4], [2.5, 0], [2.8, 0]],
    'brows.y': [[0, 0], [0.22, -3], [0.45, 8], [2.0, 8], [2.6, 0], [2.8, 0]], 'cheeks.scaleX': [[0, 1], [0.4, 1.25], [2.1, 1.25], [2.7, 1], [2.8, 1]], 'cheeks.y': [[0, 0], [0.4, 5], [2.1, 5], [2.7, 0], [2.8, 0]],
    ...burst(1, 0.35, -190, 190, 1.9), ...burst(2, 0.42, 190, 150, 1.5), ...burst(3, 1.15, 175, 225, 2), ...burst(4, 1.22, -190, 215, 1.6),
  },
  lids: [[0, 'open'], [0.2, 'squint'], [0.36, 'happy'], [2.1, 'happy'], [2.4, 'open'], [2.8, 'open']],
  mouth: [[0, 'smile'], [0.2, 'press'], [0.38, 'laugh'], [0.85, 'grin'], [1.12, 'laugh'], [2.0, 'laugh'], [2.5, 'smile'], [2.8, 'smile']],
});
const CLAPS = [0.5, 0.8, 1.1, 1.4, 1.7];
animation('clap', 2.4, {
  events: CLAPS.map((t) => [t, 'clap']), hands: [['left', 0.25, 2.05], ['right', 0.25, 2.05]],
  move: {
    ...squash([[0, 1], [0.2, 0.95], ...CLAPS.flatMap((t) => [[t, 0.95, 'out'], [t + 0.15, 1.05]]), [2.05, 0.98], [2.4, 1]]),
    'arms.rotation': [[0, 0], [0.3, 4], ...CLAPS.flatMap((t) => [[t, -16, 'out'], [t + 0.15, 4, 'in']]), [2.1, 4], [2.4, 0]],
    'forearms.rotation': [[0, 0], [0.32, -58], ...CLAPS.flatMap((t) => [[t, -82, 'out'], [t + 0.15, -62, 'in']]), [2.15, 6], [2.4, 0]],
    'hands.rotation': [[0, 0], [0.35, -10], [1.85, -10], [2.2, 0], [2.4, 0]],
    'head.rotation': [[0, 0], [0.5, 5], [0.8, -5], [1.1, 5], [1.4, -5], [1.7, 5], [2.2, 0], [2.4, 0]],
    'face.x': [[0, 0], [0.4, 4], [1.8, 4], [2.3, 0], [2.4, 0]], 'brows.y': [[0, 0], [0.4, 6], [1.8, 6], [2.3, 0], [2.4, 0]], 'cheeks.scaleX': [[0, 1], [0.4, 1.2], [1.8, 1.2], [2.4, 1]],
  },
  lids: [[0, 'open'], [0.4, 'happy'], [1.8, 'happy'], [2.1, 'open'], [2.4, 'open']], mouth: [[0, 'smile'], [0.4, 'laugh'], [1.8, 'laugh'], [2.2, 'smile'], [2.4, 'smile']],
});
animation('sad', 4, {
  blinks: [1.5], show: [['tear', 1.9, 2.9]],
  move: {
    ...squash([[0, 1], [0.35, 1.04], [0.95, 0.89], [1.5, 0.915], [1.7, 0.93, 'out'], [1.85, 0.88], [2.4, 0.91], [3.1, 0.89], [3.6, 1.02], [4, 1]]),
    'pelvis.rotation': [[0, 0], [1, 3], [2, -2], [3, 2], [3.7, 0], [4, 0]], 'head.rotation': [[0, 0], [0.9, -7], [1.6, -5], [2.2, -9], [3.1, -7], [3.7, 0], [4, 0]], 'head.x': [[0, 0], [0.95, -12], [3.1, -12], [3.7, 0], [4, 0]],
    'arms.rotation': [[0, 0], [0.35, 8], [1, -15], [3.1, -15], [3.7, 3], [4, 0]], 'forearms.rotation': [[0, 0], [1.05, -12], [3.1, -12], [3.7, 4], [4, 0]],
    'face.x': [[0, 0], [0.95, -9], [3.1, -9], [3.7, 0], [4, 0]], 'pupils.y': [[0, 0], [0.8, -7], [2.6, -7], [3.0, -4], [3.6, 0], [4, 0]], 'pupils.x': [[0, 0], [0.9, 3], [2, -3], [3, 0], [4, 0]],
    'brows.rotation': [[0, 0], [0.7, -20], [3.1, -20], [3.6, 0], [4, 0]], 'brows.y': [[0, 0], [0.7, 3], [3.1, 3], [3.6, 0], [4, 0]], 'cheeks.scaleX': [[0, 1], [0.9, 0.85], [3.2, 0.85], [3.7, 1], [4, 1]],
    'tear.y': [[1.9, 0, 'hold'], [2.2, 0, 'fall'], [2.9, -96]], 'tear.x': [[1.9, 0], [2.2, 0], [2.9, 14]], 'tear.scaleX': [[1.9, 0.1, 'back'], [2.2, 1.5]], 'tear.scaleY': [[1.9, 0.1, 'back'], [2.2, 1.5]], 'tear.alpha': [[1.9, 1], [2.7, 1], [2.9, 0]],
  },
  lids: [[0, 'open'], [0.7, 'sad'], [1.7, 'sad'], [1.95, 'weep'], [2.7, 'sad'], [3.2, 'sad'], [3.6, 'open'], [4, 'open']],
  mouth: [[0, 'smile'], [0.6, 'sad'], [1.65, 'sad'], [1.85, 'wail'], [2.5, 'wail'], [2.8, 'sad'], [3.2, 'sad'], [3.7, 'smile'], [4, 'smile']],
});
animation('surprise', 1.8, {
  blinks: [1.0], show: [['mark', 0.14, 1.2]], events: [[0.12, 'gasp']], hands: [['left', 0.12, 1.45], ['right', 0.12, 1.45]],
  move: {
    ...squash([[0, 1], [0.1, 0.84, 'out'], [0.24, 1.17], [0.45, 1.05], [1.15, 1.05], [1.45, 0.97], [1.8, 1]]),
    'root.y': [[0, 0], [0.12, 0, 'rise'], [0.26, 26, 'fall'], [0.4, 0], [1.8, 0]], 'head.rotation': [[0, 0], [0.24, -4], [1.1, -3], [1.6, 0], [1.8, 0]],
    'arms.rotation': [[0, 0], [0.1, -10, 'out'], [0.28, 72], [1.1, 62], [1.55, -4], [1.8, 0]], 'forearms.rotation': [[0, 0], [0.3, 34], [1.1, 28], [1.6, 0], [1.8, 0]],
    'eyes.scaleX': [[0, 1], [0.1, 0.95, 'back'], [0.26, 1.14], [1.1, 1.08], [1.45, 1], [1.8, 1]], 'eyes.scaleY': [[0, 1], [0.1, 0.9, 'back'], [0.26, 1.2], [1.1, 1.1], [1.45, 1], [1.8, 1]],
    'pupils.scaleX': [[0, 1], [0.24, 0.72], [1.1, 0.8], [1.5, 1], [1.8, 1]], 'pupils.scaleY': [[0, 1], [0.24, 0.72], [1.1, 0.8], [1.5, 1], [1.8, 1]], 'brows.y': [[0, 0], [0.24, 15], [1.1, 12], [1.5, 0], [1.8, 0]], 'face.x': [[0, 0], [0.24, 7], [1.1, 5], [1.5, 0], [1.8, 0]],
    'mark.scaleX': [[0.14, 0.1, 'back'], [0.32, 1.15], [1.05, 1.1, 'in'], [1.2, 0.05]], 'mark.scaleY': [[0.14, 0.1, 'back'], [0.32, 1.15], [1.05, 1.1, 'in'], [1.2, 0.05]], 'mark.rotation': [[0.14, -18], [0.4, 8], [0.6, 0], [1.2, 0]],
  },
  lids: [[0, 'open'], [0.08, 'shut'], [0.2, 'wide'], [1.3, 'wide'], [1.6, 'open'], [1.8, 'open']], mouth: [[0, 'smile'], [0.1, 'press', 'out'], [0.24, 'oh'], [1.1, 'oh'], [1.5, 'smile'], [1.8, 'smile']],
});
animation('think', 3.4, {
  blinks: [0.2, 1.7], show: [['star_1', 2.45, 3.05]], events: [[2.45, 'idea']], hands: [['right', 2.4, 3.05]], front: [['hand_left', 0.35, 2.5]],
  move: {
    ...squash([[0, 1], [0.5, 0.97], [1.3, 0.985], [2.2, 0.95, 'in'], [2.45, 1.1], [2.75, 0.98], [3.1, 1], [3.4, 1]]),
    'pelvis.rotation': [[0, 0], [0.6, -3], [2.2, -4], [2.5, 1], [3, 0], [3.4, 0]], 'head.rotation': [[0, 0], [0.6, 9], [1.4, 7], [2.2, 10], [2.5, -3], [3, 0], [3.4, 0]],
    'arm_left.rotation': [[0, 0], [0.6, 2], [2.2, 2], [2.9, -3], [3.4, 0]], 'forearm_left.rotation': [[0, 0], [0.65, 132], [2.2, 132], [2.85, -4], [3.4, 0]],
    'hand_left.rotation': [[0, 0], [0.7, 24], [1.0, 34], [1.3, 22], [1.6, 34], [1.9, 22], [2.2, 28], [2.8, 0], [3.4, 0]],
    'arm_right.rotation': [[0, 0], [0.6, -20], [2.2, -20, 'out'], [2.5, 96], [2.85, 92], [3.2, -3], [3.4, 0]], 'forearm_right.rotation': [[0, 0], [0.6, -20], [2.2, -20, 'out'], [2.5, 20], [2.85, 14], [3.25, 0], [3.4, 0]],
    'pupils.x': [[0, 0], [0.5, 6], [1.3, 6], [1.6, -6], [2.2, -6], [2.45, 0], [3.4, 0]], 'pupils.y': [[0, 0], [0.5, 8], [2.2, 8], [2.45, 0], [3.4, 0]], 'face.x': [[0, 0], [0.6, 5], [2.2, 5], [2.45, 8], [3, 0], [3.4, 0]], 'face.y': [[0, 0], [0.6, -7], [1.3, -7], [1.7, 7], [2.2, 7], [2.5, 0], [3.4, 0]],
    'brow_left.y': [[0, 0], [0.6, -4], [2.2, -4], [2.45, 9], [3, 0], [3.4, 0]], 'brow_right.y': [[0, 0], [0.6, 9], [2.2, 9], [2.45, 9], [3, 0], [3.4, 0]], 'brow_left.rotation': [[0, 0], [0.6, -10], [2.2, -10], [2.5, 0], [3.4, 0]],
    'star_1.x': [[2.45, 158]], 'star_1.y': [[2.45, 200, 'out'], [3.05, 236]], 'star_1.scaleX': [[2.45, 0.1, 'back'], [2.65, 1.5], [3.05, 0.05]], 'star_1.scaleY': [[2.45, 0.1, 'back'], [2.65, 1.5], [3.05, 0.05]], 'star_1.rotation': [[2.45, -30, 'out'], [3.05, 45]],
  },
  lids: [[0, 'open'], [0.6, 'think'], [2.2, 'think'], [2.45, 'wide'], [2.7, 'squint'], [3.1, 'open'], [3.4, 'open']], mouth: [[0, 'smile'], [0.5, 'hm'], [2.2, 'hm'], [2.45, 'laugh'], [2.8, 'laugh'], [3.15, 'smile'], [3.4, 'smile']],
});
const zed = (i, at) => ({
  [`zed_${i}.x`]: [[at, 0], [at + 0.7, 22], [at + 1.5, 26]], [`zed_${i}.y`]: [[at, 0, 'lin'], [at + 1.5, 100]], [`zed_${i}.rotation`]: [[at, -14], [at + 0.75, 12], [at + 1.5, -8]],
  [`zed_${i}.scaleX`]: [[at, 0.3], [at + 1.5, 1.5]], [`zed_${i}.scaleY`]: [[at, 0.3], [at + 1.5, 1.5]], [`zed_${i}.alpha`]: [[at, 0], [at + 0.25, 1], [at + 1.1, 1], [at + 1.5, 0]],
});
animation('sleep', 4, {
  loop: true, show: [['zed_1', 0.2, 1.7], ['zed_2', 1.1, 2.6], ['zed_3', 2.2, 3.7]],
  move: {
    ...squash([[0, 0.9], [2, 0.97], [4, 0.9]]), 'pelvis.rotation': [[0, -2], [2, -4], [4, -2]], 'head.rotation': [[0, -9], [2, -5], [4, -9]], 'head.x': [[0, -10], [2, -4], [4, -10]],
    'arms.rotation': [[0, -12], [2.1, -6], [4, -12]],'face.x': [[0, -8], [2, -4], [4, -8]], 'face.y': [[0, -4], [4, -4]],
    'brows.y': [[0, -4], [2, -1], [4, -4]], 'brows.rotation': [[0, -8], [4, -8]],
    ...zed(1, 0.2), ...zed(2, 1.1), ...zed(3, 2.2),
  },
  lids: [[0, 'shut'], [4, 'shut']], mouth: [[0, 'small'], [1.8, 'snore'], [2.3, 'snore'], [4, 'small']],
});

rmSync(file, { force: true });
execFileSync(cli, ['new', file]);
execFileSync(cli, ['apply', file, '-'], { input: JSON.stringify(commands), stdio: ['pipe', 'inherit', 'inherit'], maxBuffer: 1 << 28 });
execFileSync(cli, ['lint', file], { stdio: 'inherit' });
console.log(report.join('\n'));
