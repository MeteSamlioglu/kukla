// Rigs the cut picture and animates it, as Kukla commands. Meshes and weights use only what the
// editor's own buttons produce, a regular grid and automatic weights, to show how far they go.
//   node rig.mjs
import { execFileSync } from 'node:child_process';
import { readFileSync, rmSync } from 'node:fs';
import { fileURLToPath } from 'node:url';
const here = (name) => fileURLToPath(new URL(name, import.meta.url)), cli = here('../../../build/kukla-cli'), file = here('kralice.kukla.json');
const parts = JSON.parse(readFileSync(here('parts.json')));
const commands = [];
const round = (v, digits = 3) => +v.toFixed(digits) + 0;
const clamp = (v, a, b) => Math.min(b, Math.max(a, v));
const lerp = (a, b, t) => a + (b - a) * t;
const smooth = (a, b, v) => { const t = clamp((v - a) / (b - a), 0, 1); return t * t * (3 - 2 * t); };
const RAD = Math.PI / 180;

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


// Places are given in pixels of the cut canvas; the world has its origin under the skirt.
const X = (x) => x - 705, Y = (y) => 1335 - y, at = ([x, y]) => [X(x), Y(y)];
const line = (names, parent, ...points) => chain(names, parent, points.map(at));
bone('root', null, 0, 0);
line(['pelvis', 'torso'], 'root', [735, 950], [735, 850], [715, 560]);
line(['head'], 'torso', [700, 485], [690, 120]);
line(['jaw'], 'head', [690, 400], [690, 495]);
line(['crown'], 'head', [648, 110], [648, 40]);
line(['hair_left_1', 'hair_left_2'], 'head', [480, 305], [420, 365], [395, 425]);
line(['hair_right_1', 'hair_right_2'], 'head', [785, 312], [812, 375], [830, 432]);
line(['skirt', 'skirt_mid', 'skirt_hem'], 'pelvis', [715, 900], [710, 1040], [708, 1180], [706, 1330]);
line(['skirt_left_1', 'skirt_left_2'], 'skirt', [430, 930], [260, 1110], [130, 1260]);
line(['skirt_right_1', 'skirt_right_2'], 'skirt', [940, 930], [1030, 1110], [1060, 1290]);
line(['arm_left', 'forearm_left', 'hand_left'], 'torso', [395, 520], [215, 705], [315, 735], [570, 745]);
line(['arm_right', 'forearm_right', 'hand_right'], 'torso', [870, 525], [985, 690], [1080, 785], [1270, 850]);
bone('mouth', 'head', ...at([666, 398]));
for (const [side, x, y] of [['left', 609, 256], ['right', 731, 264]]) {
  bone(`lid_${side}`, 'head', ...at([x, y])); commands.push({ op: 'set_bone', name: `lid_${side}`, scaleY: 0.02 });  // Open eyes in the setup pose.
}
bone('brow_left', 'head', ...at([613, 234])); bone('brow_right', 'head', ...at([735, 244]));

const slots = {};
function slot(name, on, grid, weights) {
  const p = parts[name], b = boneAt[on], dx = X(p.x + p.width / 2) - b.wx, dy = Y(p.y + p.height / 2) - b.wy, c = Math.cos(b.wa * RAD), s = Math.sin(b.wa * RAD);
  slots[name] = p;
  commands.push({ op: 'create_slot', name, bone: on }, { op: 'set_attachment', slot: name, name, image: `images/${name}.png`, width: p.width, height: p.height,
    x: round(dx * c + dy * s), y: round(-dx * s + dy * c), rotation: round(-b.wa) }, { op: 'set_slot', name, attachment: name });
  if (grid) commands.push({ op: 'grid_mesh', slot: name, name, columns: grid[0], rows: grid[1] });
  if (weights) commands.push({ op: 'auto_weights', slot: name, name, bones: weights });
}
slot('skirt', 'skirt', [12, 12], ['pelvis', 'skirt', 'skirt_mid', 'skirt_hem', 'skirt_left_1', 'skirt_left_2', 'skirt_right_1', 'skirt_right_2']);
slot('torso', 'torso', [12, 12], ['pelvis', 'torso']);
slot('hand_right', 'hand_right');
slot('arm_right', 'arm_right', [12, 12], ['torso', 'arm_right', 'forearm_right']);
slot('arm_left', 'arm_left', [12, 12], ['torso', 'arm_left', 'forearm_left', 'hand_left']);
slot('hair_left', 'hair_left_1', [8, 8], ['head', 'hair_left_1', 'hair_left_2']);
slot('hair_right', 'hair_right_1', [6, 10], ['head', 'hair_right_1', 'hair_right_2']);
slot('collar', 'torso'); slot('brooch', 'torso');
slot('face', 'head', [10, 10], ['head', 'jaw']);
slot('mouth', 'mouth', [8, 6]);
for (const side of ['left', 'right']) { slot(`eye_${side}`, 'head'); slot(`lid_${side}`, `lid_${side}`); slot(`brow_${side}`, `brow_${side}`); }
// The lid hangs from the top of the eye: its image has to be placed on a bone that is squashed in the setup pose.
for (const side of ['left', 'right']) { const p = parts[`lid_${side}`], b = boneAt[`lid_${side}`]; commands.push({ op: 'set_attachment', slot: `lid_${side}`, name: `lid_${side}`, x: round(X(p.x + p.width / 2) - b.wx), y: round(Y(p.y + p.height / 2) - b.wy) }); }
slot('hair_front', 'head'); slot('crown', 'crown');

const SOFT = [['crown', 330, 13, .22, 7], ['hair_left_1', 150, 9, .6, 24], ['hair_left_2', 110, 7, .8, 38], ['hair_right_1', 150, 9, .6, 24], ['hair_right_2', 110, 7, .8, 38],
  ['skirt_mid', 150, 9, .35, 9], ['skirt_hem', 100, 7, .5, 14], ['skirt_left_1', 140, 9, .4, 9], ['skirt_left_2', 90, 7, .55, 14], ['skirt_right_1', 140, 9, .4, 9], ['skirt_right_2', 90, 7, .55, 14]];
// Offsets for the points of a grid mesh, from a function of the point's place (-1 to 1).
const warp = (name, columns, rows, f) => { const out = [], p = slots[name]; for (let j = 0; j <= rows; ++j) for (let i = 0; i <= columns; ++i) out.push(f(2 * i / columns - 1, 2 * j / rows - 1, p.width / 2, p.height / 2).map((v) => round(v, 2))); return out; };
const bulge = (k) => warp('torso', 12, 12, (x, y) => { const w = Math.max(0, 1 - Math.hypot(x / .95, (y + .25) / .75)) ** 1.4; return [x * 60 * w * k, -26 * w * k]; });
const smile = (wide, open) => warp('mouth', 8, 6, (x, y, w, h) => { const inside = (1 - x ** 4) * (1 - y ** 4); return [x * w * wide * inside * 1.6, (y < 0 ? 1 : .25) * y * h * open * inside + Math.abs(x) * wide * 14 * inside]; });
function animation(name, duration, { loop = false, move, blinks = [], belly, mouth, events = [] }) {
  commands.push({ op: 'create_animation', name, duration });
  const tracks = { ...move }, open = 1, lids = [[0, open], ...blinks.flatMap(([t, hold]) => [[t, open, 'in'], [t + .07, 50, 'lin'], [t + .07 + hold, 50, 'out'], [t + .24 + hold, open, 'hold']]), [duration, open]];
  tracks['lid_left.scaleY'] = lids; tracks['lid_right.scaleY'] = lids;
  const { result, STEP } = simulate(tracks, duration, loop);
  for (const [b] of SOFT) tracks[`${b}.rotation`] = thin(result[b], STEP, .25);
  for (const [key, keys] of Object.entries(tracks)) { const [target, channel] = key.split('.'); for (const [time, value, ease = 'io'] of keys) commands.push({ op: 'set_key', animation: name, bone: target, channel, time: round(time, 4), value: round(value), curve: EASE[ease] }); }
  for (const [time, k, ease = 'io'] of belly) commands.push({ op: 'set_deform_key', animation: name, slot: 'torso', attachment: 'torso', time, curve: EASE[ease], offsets: bulge(k) });
  for (const [time, wide, opened, ease = 'io'] of mouth) commands.push({ op: 'set_deform_key', animation: name, slot: 'mouth', attachment: 'mouth', time, curve: EASE[ease], offsets: smile(wide, opened) });
  for (const [time, event] of events) commands.push({ op: 'set_event', animation: name, time, name: event, number: 0, text: '' });
}
animation('idle', 4, {
  loop: true, blinks: [[1.1, .03], [3.0, .03], [3.35, .03]],
  move: {
    'torso.scaleX': [[0, 1], [1, 1.018], [2, 1], [3, 1.018], [4, 1]], 'pelvis.rotation': [[0, 0], [1, 1.2], [3, -1.2], [4, 0]], 'pelvis.x': [[0, 0], [1, 7], [3, -7], [4, 0]],
    'head.rotation': [[0, 0], [1, -2], [1.8, 3], [2.7, 3.2], [3.4, -1.5], [4, 0]], 'jaw.scaleX': [[0, 1], [1, 1.03], [2, 1], [3, 1.03], [4, 1]],
    'arm_left.rotation': [[0, 0], [1.1, 4], [2.1, 0], [3.1, 4], [4, 0]], 'forearm_left.rotation': [[0, 0], [1.3, 5], [2.3, -1], [3.3, 5], [4, 0]], 'hand_left.rotation': [[0, 0], [1.4, -5], [2.4, 2], [3.4, -5], [4, 0]],
    'arm_right.rotation': [[0, 0], [1.1, -4], [2.1, 0], [3.1, -4], [4, 0]], 'forearm_right.rotation': [[0, 0], [1.3, -6], [2.3, 1], [3.3, -6], [4, 0]], 'hand_right.rotation': [[0, 0], [1.4, 6], [2.4, -2], [3.4, 6], [4, 0]],
    'brow_left.y': [[0, 0], [1.6, 0], [1.9, 5], [2.6, 5], [2.9, 0], [4, 0]], 'brow_right.y': [[0, 0], [1.6, 0], [1.9, 5], [2.6, 5], [2.9, 0], [4, 0]],
  },
  belly: [[0, 0], [1, .35], [2, 0], [3, .35], [4, 0]], mouth: [[0, 0, 0], [1.6, 0, 0], [2, -.08, -.35], [2.6, -.08, -.35], [3, 0, 0], [4, 0, 0]],
});
animation('joy', 2.8, {
  events: [[.3, 'jump'], [.82, 'land'], [1.06, 'jump'], [1.62, 'land']], blinks: [[.3, .42], [1.05, .5]],
  move: {
    'root.y': [[0, 0], [.3, 0, 'rise'], [.56, 95, 'fall'], [.82, 0], [1.06, 0, 'rise'], [1.34, 135, 'fall'], [1.62, 0], [2.8, 0]],
    'pelvis.x': [[0, 0], [.2, 0], [2.8, 0]], 'pelvis.y': [[0, 0], [.22, -42, 'in'], [.36, 14], [.8, 6], [.92, -46], [1.06, -34, 'in'], [1.16, 16], [1.6, 6], [1.74, -50], [2.0, 12], [2.25, -5], [2.5, 0], [2.8, 0]],
    'torso.scaleX': [[0, 1], [.22, .93, 'in'], [.36, 1.07], [.8, 1.03], [.92, .91], [1.16, 1.08], [1.6, 1.03], [1.74, .9], [2.0, 1.04], [2.3, .99], [2.8, 1]], 'torso.scaleY': [[0, 1], [.22, 1.05], [.36, .96], [.92, 1.07], [1.16, .95], [1.74, 1.08], [2.0, .98], [2.8, 1]],
    'pelvis.rotation': [[0, 0], [.3, 0], [.56, 4], [.82, 0], [1.34, -5], [1.62, 0], [2.8, 0]], 'head.rotation': [[0, 0], [.22, 4], [.56, -6], [.92, 3], [1.34, 7], [1.74, -3], [2.1, 2], [2.8, 0]], 'jaw.scaleX': [[0, 1], [.36, 1.08], [.92, .95], [1.2, 1.09], [1.74, .94], [2.1, 1.02], [2.8, 1]],
    'arm_left.rotation': [[0, 0], [.22, 18, 'out'], [.5, -78], [.85, -52], [1.02, -30, 'out'], [1.3, -92], [1.65, -60], [1.9, -66], [2.45, 6], [2.8, 0]], 'forearm_left.rotation': [[0, 0], [.24, 14], [.54, -108], [.9, -66], [1.3, -124], [1.7, -76], [1.95, -92], [2.5, 8], [2.8, 0]], 'hand_left.rotation': [[0, 0], [.6, -20], [.9, 8], [1.3, -26], [1.7, 8], [2.0, -14], [2.5, -4], [2.8, 0]],
    'arm_right.rotation': [[0, 0], [.22, -18, 'out'], [.5, 74], [.85, 50], [1.02, 30, 'out'], [1.3, 88], [1.65, 58], [1.9, 64], [2.45, -6], [2.8, 0]], 'forearm_right.rotation': [[0, 0], [.24, -12], [.54, 34], [.9, 10], [1.3, 42], [1.7, 14], [1.95, 28], [2.5, -6], [2.8, 0]], 'hand_right.rotation': [[0, 0], [.6, 26], [.9, -8], [1.3, 30], [1.7, -6], [2.0, 18], [2.5, -4], [2.8, 0]],
    'brow_left.y': [[0, 0], [.35, 11], [2.0, 11], [2.5, 0], [2.8, 0]], 'brow_right.y': [[0, 0], [.35, 11], [2.0, 11], [2.5, 0], [2.8, 0]],
  },
  belly: [[0, 0], [.22, 1], [.45, -.5], [.8, -.2], [.96, 1.3], [1.2, -.6], [1.6, -.2], [1.8, 1.4], [2.02, -.6], [2.25, .4], [2.5, 0], [2.8, 0]],
  mouth: [[0, 0, 0], [.22, -.05, -.3], [.4, .12, .35], [.9, .05, .1], [1.2, .15, .45], [2.0, .1, .25], [2.5, 0, 0], [2.8, 0, 0]],
});
rmSync(file, { force: true });
execFileSync(cli, ['new', file]);
execFileSync(cli, ['apply', file, '-'], { input: JSON.stringify(commands), stdio: ['pipe', 'inherit', 'inherit'], maxBuffer: 1 << 28 });
execFileSync(cli, ['lint', file], { stdio: 'inherit' });
const count = {}; for (const c of commands) count[c.op] = (count[c.op] ?? 0) + 1; console.log(JSON.stringify(count));
