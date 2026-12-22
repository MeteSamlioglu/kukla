// Draws Kral Poyraz, an original character made for Kukla, and saves each part as a PNG with
// headless Chrome.
//   node art.mjs [--preview file.png] [--chrome binary]
import { execFileSync } from 'node:child_process';
import { mkdirSync, writeFileSync, mkdtempSync, rmSync } from 'node:fs';
import { tmpdir } from 'node:os';
import { join } from 'node:path';
import { fileURLToPath } from 'node:url';
import { RECT, EYE, EYE_X, EYE_Y, BROW_Y, CHEEK, MOUTH, MOUTH_Y } from './shapes.mjs';

const option = (name) => { const i = process.argv.indexOf(name); return i < 0 ? undefined : process.argv[i + 1]; };
const SCALE = 5;
const chrome = option('--chrome') ?? '/Applications/Google Chrome.app/Contents/MacOS/Google Chrome';
const out = fileURLToPath(new URL('../images/', import.meta.url));

// ---- Drawing helpers ----
let ids = 0;
const stops = (list) => list.map(([o, c, a = 1]) => `<stop offset="${o}" stop-color="${c}" stop-opacity="${a}"/>`).join('');
// Each returns [definition, reference].
const linear = (x1, y1, x2, y2, ...list) => { const id = `i${++ids}`; return [`<linearGradient id="${id}" gradientUnits="userSpaceOnUse" x1="${x1}" y1="${y1}" x2="${x2}" y2="${y2}">${stops(list)}</linearGradient>`, `url(#${id})`]; };
const radial = (x, y, r, ...list) => { const id = `i${++ids}`; return [`<radialGradient id="${id}" gradientUnits="userSpaceOnUse" cx="${x}" cy="${y}" r="${r}">${stops(list)}</radialGradient>`, `url(#${id})`]; };
const soft = (content, by) => { const id = `i${++ids}`; return `<filter id="${id}" filterUnits="userSpaceOnUse" x="-300" y="-300" width="900" height="900"><feGaussianBlur stdDeviation="${by}"/></filter><g filter="url(#${id})">${content}</g>`; };
const clipped = (d, content) => { const id = `i${++ids}`; return `<clipPath id="${id}"><path d="${d}"/></clipPath><g clip-path="url(#${id})">${content}</g>`; };
const area = (d, fill, a = 1) => Array.isArray(fill) ? `${fill[0]}<path d="${d}" fill="${fill[1]}" fill-opacity="${a}"/>` : `<path d="${d}" fill="${fill}" fill-opacity="${a}"/>`;
const line = (d, color, width, a = 1) => `<path d="${d}" fill="none" stroke="${color}" stroke-width="${width}" stroke-opacity="${a}" stroke-linecap="round" stroke-linejoin="round"/>`;
const at = (x, y, content, more = '') => `<g transform="translate(${x},${y}) ${more}">${content}</g>`;
// One solid piece: colour, details, core shadow at the lower right, light at the upper left, outline.
const piece = (d, { fill, inside = '', shade, light, line: color, width = 3.2, depth = 16, shadeBy = 0.6, lightBy = 0.8, over = '' }) =>
  area(d, fill) + clipped(d, inside +
    soft(line(d, shade, depth), depth * 0.32) .replace('<g filter', `<g opacity="${shadeBy}" transform="translate(${-depth * 0.22},${depth * 0.26})" filter`) +
    soft(line(d, light, depth * 0.36), 1.3).replace('<g filter', `<g opacity="${lightBy}" transform="translate(${depth * 0.17},${-depth * 0.2})" filter`) + over) +
  line(d, color, width);
const ellipse = (rx, ry, x = 0, y = 0) => `M${x - rx},${y} A${rx},${ry} 0 0 0 ${x + rx},${y} A${rx},${ry} 0 0 0 ${x - rx},${y} Z`;

// ---- Materials ----
const SKIN = { base: '#e39a62', light: '#ffc892', shade: '#a8452c', line: '#6d2a2a' };
const HAIR = { shade: '#1d0b45', light: '#a06bff', line: '#1c0a38' };
const IVORY = { shade: '#a9835f', light: '#ffffff', line: '#5b3b3a' };
const GREEN = { shade: '#003c3c', light: '#6dffc0', line: '#05302f' };
const COPPER_LINE = '#6a2316';
const INK = '#2a1030';
// Polished metal: hard steps between bright and dark, as in a reflection.
const metal = (x1, y1, x2, y2) => linear(x1, y1, x2, y2, [0, '#8f3420'], [0.18, '#d9693a'], [0.36, '#ffb27a'], [0.46, '#fff1d8'], [0.54, '#ffc08a'], [0.56, '#e07a45'], [0.78, '#b84a2a'], [0.9, '#f0935a'], [1, '#ffd3a4']);
const trim = (d, w = 7) => line(d, COPPER_LINE, w) + line(d, '#e07a45', w - 2.6) + at(-0.4, 0.7, line(d, '#ffd9ad', (w - 2.6) * 0.32));
const gem = (x, y, rx, ry = rx) => at(x, y, piece(ellipse(rx + 3.6, ry + 3.6), { fill: metal(-rx, ry + 3, rx, -ry - 3), shade: '#7a2a18', light: '#fff1d8', line: COPPER_LINE, width: 2, depth: 4 }) +
  area(ellipse(rx, ry), radial(rx * 0.3, -ry * 0.45, rx * 1.5, [0, '#8ffff0'], [0.45, '#13c6d6'], [1, '#04507e'])) + line(ellipse(rx, ry), '#063a5e', 1.4) +
  area(`M${-rx * 0.65},${ry * 0.1} C${-rx * 0.6},${ry * 0.6} ${-rx * 0.1},${ry * 0.85} ${rx * 0.35},${ry * 0.7} C${-rx * 0.05},${ry * 0.55} ${-rx * 0.35},${ry * 0.35} ${-rx * 0.65},${ry * 0.1} Z`, '#ffffff', 0.95) +
  area(ellipse(rx * 0.13, ry * 0.13, rx * 0.45, -ry * 0.35), '#ffffff', 0.9));
// The wind sign of the kingdom, used as embroidery.
const wind = (x, y, s = 1, flip = 1) => at(x, y, line('M-14,-4 C-4,-10 10,-8 12,2 C13,9 4,11 3,5 M-10,3 C-5,0 -2,0 1,1', '#c9683a', 2.6) + line('M-14,-3.6 C-4,-9.6 10,-7.6 12,2.4', '#ffcf9e', 0.8), `scale(${s * flip},${s})`);

// ---- Shapes ----
const FACE = 'M0,376 C56,376 89,340 89,292 C89,260 82,238 62,221 C45,207 22,199 0,199 C-22,199 -45,207 -62,221 C-82,238 -89,260 -89,292 C-89,340 -56,376 0,376 Z';
const HAIR_D = 'M-91,278 C-106,304 -114,338 -99,368 C-84,400 -44,419 2,419 C50,420 94,404 112,372 C122,350 112,308 91,278 C91,296 87,312 78,325 C71,337 62,345 52,350 C44,343 32,336 16,331 C18,335 19,338 19,341 C4,334 -16,328 -36,327 C-33,331 -31,335 -31,338 C-48,333 -66,322 -76,308 C-84,300 -89,290 -91,278 Z';
const LOCK = 'M58,398 C86,436 142,440 172,412 C190,394 192,372 178,354 C180,374 170,388 152,391 C126,395 108,380 98,352 Z';
const LOCK_SMALL = 'M-82,366 C-110,366 -132,346 -138,308 C-126,324 -112,328 -100,322 C-96,320 -92,314 -90,304 Z';
const HAIR_BACK = 'M0,392 C70,392 112,350 112,296 C112,262 104,240 92,226 C74,220 40,230 0,230 C-40,230 -74,220 -92,226 C-104,240 -112,262 -112,296 C-112,350 -70,392 0,392 Z';
const CAPE = 'M-58,206 C-84,176 -112,110 -140,36 C-124,24 -108,30 -96,38 C-82,24 -62,22 -48,32 C-32,20 -14,20 0,30 C14,20 32,20 48,32 C62,22 82,24 96,38 C108,30 124,24 140,36 C112,110 84,176 58,206 Z';
const COAT = 'M-58,204 C-30,210 30,210 58,204 C67,176 64,148 60,130 C74,110 90,92 97,72 C64,56 30,58 4,62 L0,74 L-4,62 C-30,58 -64,56 -97,72 C-90,92 -74,110 -60,130 C-64,148 -67,176 -58,204 Z';
const MANTLE = 'M-50,212 C-20,217 20,217 50,212 C82,204 104,186 110,160 C96,146 78,148 64,156 C48,142 26,140 0,152 C-26,140 -48,142 -64,156 C-78,148 -96,146 -110,160 C-104,186 -82,204 -50,212 Z';
const SLEEVE = 'M62,196 C84,206 104,194 116,170 C128,148 134,126 138,108 L102,96 C98,114 92,130 80,146 C70,160 58,176 62,196 Z';
const BOOT = 'M16,46 C16,52 58,52 58,46 L57,27 C72,24 78,14 76,2 C74,-5 20,-5 13,0 C10,12 15,28 16,46 Z';
const strands = (list, color, width, a) => list.map((d) => line(d, color, width, a)).join('');

const { w, c, t, b } = MOUTH;
const mouthPath = `M${-w},${c} Q0,${2 * t - c} ${w},${c} Q0,${2 * b - c} ${-w},${c} Z`;
const lidArt = (low, high) => area(ellipse(EYE.rx + 1, EYE.ry + 6), linear(0, EYE.ry, 0, -EYE.ry, [0, high], [1, low]));
// Fingers, drawn as strokes so that the outline runs around the whole hand.
const handArt = (palm, fingers) => {
  const all = fingers.map(([d, width]) => [d, width]);
  return all.map(([d, width]) => line(d, SKIN.line, width + 6)).join('') + line(palm, SKIN.line, 6) + area(palm, SKIN.line) +
    all.map(([d, width]) => line(d, '#dd8f58', width)).join('') + area(palm, '#e39a62') +
    all.map(([d, width]) => at(-1.2, 1.4, line(d, '#ffc08a', width * 0.42, 0.85))).join('');
};

const PARTS = {
  cape: () => piece(CAPE, { fill: linear(0, 206, 0, 24, [0, '#03544f'], [0.5, '#079070'], [1, '#12bd87']), ...GREEN, depth: 18,
    inside: soft(['M-40,190 C-62,130 -84,80 -96,30', 'M-14,190 C-28,120 -42,70 -48,24', 'M14,190 C28,120 42,70 48,24', 'M40,190 C62,130 84,80 96,30'].map((d) => line(d, '#00363a', 13, 0.75)).join(''), 4) +
      soft(['M-54,170 C-84,110 -102,70 -118,34', 'M-28,150 C-50,100 -64,64 -72,30', 'M-6,120 C-14,84 -20,56 -24,28', 'M20,120 C22,84 24,56 26,28', 'M36,150 C54,100 66,64 72,30', 'M60,170 C88,110 106,70 120,34'].map((d) => line(d, '#5dffc0', 6, 0.7)).join(''), 2.2),
    over: at(0, 4, trim('M-140,36 C-124,24 -108,30 -96,38 C-82,24 -62,22 -48,32 C-32,20 -14,20 0,30 C14,20 32,20 48,32 C62,22 82,24 96,38 C108,30 124,24 140,36', 8)) }),
  hair_back: () => piece(HAIR_BACK, { fill: linear(0, 392, 0, 226, [0, '#3d1f86'], [1, '#26105a']), ...HAIR, lightBy: 0.35 }),
  lock: () => piece(LOCK, { fill: linear(80, 420, 180, 360, [0, '#4a24a6'], [0.6, '#6a35d6'], [1, '#8b54f0']), ...HAIR, depth: 12,
    inside: strands(['M80,392 C110,416 150,414 172,386', 'M88,376 C112,402 146,402 166,390'], HAIR.shade, 2.6, 0.55) + strands(['M88,411 C114,427 144,425 164,407'], '#c9a6ff', 4.5, 0.95) }),
  lock_small: () => piece(LOCK_SMALL, { fill: linear(-84, 360, -138, 312, [0, '#4a24a6'], [1, '#7a43e0']), ...HAIR, depth: 9, inside: strands(['M-90,352 C-112,350 -126,336 -132,320'], '#c9a6ff', 3, 0.8) }),
  leg: () => piece('M17,98 C16,70 20,44 20,22 L52,22 C52,44 50,70 48,98 Z', { fill: linear(16, 0, 52, 0, [0, '#5a2f86'], [0.4, '#6f3da0'], [1, '#371a5c']), shade: '#1d0b36', light: '#b98af0', line: '#23103c', depth: 12 }),
  boot: () => piece(BOOT, { fill: linear(20, 46, 60, -4, [0, '#8a3d2c'], [0.55, '#6b2a26'], [1, '#451a22']), shade: '#260a14', light: '#ff9d6e', line: '#2c0d16', depth: 12,
    inside: line('M13,3 C30,-1 60,-1 78,4', '#2b0c14', 8, 0.9), over: line('M56,20 C64,18 69,13 70,9', '#ffe3cd', 3.6, 0.95) + line('M23,33 C22,25 21,18 21,13', '#ffbf98', 3, 0.7) }) +
    piece('M12,48 C24,55 50,55 62,48 L61,34 C48,40 26,40 13,34 Z', { fill: metal(14, 54, 60, 34), shade: '#7a2a18', light: '#fff1d8', line: COPPER_LINE, width: 2.6, depth: 5 }),
  coat: () => piece(COAT, { fill: linear(-60, 200, 70, 60, [0, '#fffaf0'], [0.55, '#fbead0'], [1, '#e2bd92']), ...IVORY, depth: 18, shadeBy: 0.55,
    inside: soft(line('M-30,122 C-44,100 -52,82 -56,62 M30,122 C44,100 52,82 56,62 M-54,122 C-70,104 -80,90 -86,74 M56,122 C70,104 80,90 86,74', '#a77f5e', 7, 0.55), 2.6) +
      line('M0,206 L0,74', '#8a6248', 2.4, 0.9) + line('M2.4,204 L2.4,78', '#ffffff', 1.4, 0.8) + wind(-26, 172, 1.05) + wind(26, 172, 1.05, -1) + wind(-60, 84, 0.95) + wind(60, 84, 0.95, -1) + wind(-28, 78, 0.8) + wind(28, 78, 0.8, -1),
    over: at(0, 4, trim('M-97,72 C-64,56 -30,58 -4,62 L0,74 L4,62 C30,58 64,56 97,72', 8)) }) +
    [166, 148].map((y) => gem(0, y, 2.6)).join('') +
    piece('M-61,137 C-30,127 30,127 61,137 L65,117 C32,105 -32,105 -65,117 Z', { fill: linear(-60, 130, 62, 112, [0, '#0a7f70'], [0.35, '#12b98a'], [1, '#045650']), ...GREEN, depth: 9, inside: strands(['M-62,128 C-30,118 -10,117 0,117', 'M62,127 C30,117 10,117 0,117'], '#00403f', 2, 0.7) }) +
    piece('M-14,133 L14,133 L17,121 L14,109 L-14,109 L-17,121 Z', { fill: metal(-14, 134, 14, 108), shade: '#7a2a18', light: '#fff1d8', line: COPPER_LINE, width: 2.6, depth: 5 }) + gem(0, 121, 5.5),
  sleeve: () => piece(SLEEVE, { fill: linear(70, 180, 132, 130, [0, '#fff8ec'], [0.55, '#faE7cb'], [1, '#ddb488']), ...IVORY, depth: 13, shadeBy: 0.55,
    inside: soft(line('M94,150 C102,152 110,158 114,164 M92,138 C102,138 112,142 120,148', '#a77f5e', 4.5, 0.6), 1.6) }) +
    piece('M97,118 C108,128 126,134 141,131 L144,103 C130,102 112,97 100,90 Z', { fill: linear(98, 112, 144, 116, [0, '#0a7f70'], [0.4, '#16c492'], [1, '#045650']), ...GREEN, depth: 8 }) + trim('M99,93 C112,100 130,105 143,106', 7),
  hand: () => handArt('M108,110 C104,96 106,86 114,80 C124,76 138,80 139,92 C140,102 137,110 134,114 Z', [['M116,84 L117,71', 11.5], ['M125,82 L126,67', 11.5], ['M134,86 L135,73', 10.5], ['M110,102 C103,96 101,89 104,81', 10.5]]),
  hand_open: () => handArt('M108,112 C100,98 104,82 116,76 C128,72 142,80 143,94 C143,104 138,112 134,116 Z', [['M112,82 L103,56', 11], ['M121,79 L119,48', 11.5], ['M131,80 L136,51', 11.5], ['M139,87 L152,64', 10.5], ['M110,102 C102,100 96,95 92,88', 11]]),
  mantle: () => piece(MANTLE, { fill: linear(-80, 206, 90, 150, [0, '#17c48f'], [0.45, '#0b9d78'], [1, '#04625a']), ...GREEN, depth: 15,
    inside: soft(line('M-50,206 C-60,190 -64,172 -64,158 M50,206 C60,190 64,172 64,158 M-14,206 C-10,190 -4,170 0,154', '#003f3f', 8, 0.65), 2.6) + line('M-92,184 C-84,194 -74,200 -64,203', '#d8ffee', 5, 0.85),
    over: at(0, 3.4, trim('M-110,160 C-96,146 -78,148 -64,156 C-48,142 -26,140 0,152 C26,140 48,142 64,156 C78,148 96,146 110,160', 8)) }) + gem(0, 178, 11, 12.5),
  head: () => [-1, 1].map((k) => at(0, 0, piece(ellipse(17, 22, 91, 276), { fill: linear(80, 296, 106, 256, [0, '#f3ab74'], [1, '#c9713f']), ...SKIN, depth: 9, inside: soft(area(ellipse(8, 12, 92, 275), '#a43c2c', 0.75), 2) }), `scale(${k},1)`)).join('') +
    piece(FACE, { fill: radial(-18, 296, 128, [0, '#f8b983'], [0.55, SKIN.base], [1, '#cf7a46']), ...SKIN, depth: 20, shadeBy: 0.55, lightBy: 0.6,
      inside: soft(area('M-92,300 C-70,330 -40,346 0,340 C40,344 72,336 92,300 L92,390 L-92,390 Z', '#8f3426', 0.55), 5) + soft(area(ellipse(20, 6, 0, 210), '#ffd2a4', 0.75), 3.5) }),
  hair: () => piece(HAIR_D, { fill: linear(-70, 412, 80, 300, [0, '#6b38dc'], [0.4, '#5227b4'], [1, '#30146f']), ...HAIR, depth: 15,
    inside: strands(['M54,350 C30,372 -20,384 -70,366', 'M56,352 C40,392 -10,404 -62,392', 'M-30,340 C-56,346 -84,336 -94,312', 'M62,346 C84,356 98,352 108,336', 'M20,338 C-10,352 -50,356 -88,344', 'M66,342 C82,336 94,318 98,300'], HAIR.shade, 3, 0.6) +
      strands(['M36,357 C10,367 -32,370 -66,356', 'M74,354 C88,356 98,350 104,341'], '#c9a6ff', 6, 0.95) + strands(['M24,348 C2,355 -26,357 -50,351', '-'].filter((d) => d[0] === 'M'), '#a478ff', 3, 0.9) }),
  crown: () => {
    const curl = 'M-19,-2 C-25,24 -12,46 14,55 C29,60 39,48 32,39 C27,33 19,37 21,43 C11,38 9,22 19,-2 Z';
    const point = (x, y, s, r) => at(x, y, piece(curl, { fill: metal(-20, 52, 24, 0), shade: '#7a2a18', light: '#fff1d8', line: COPPER_LINE, width: 3 / s, depth: 8, over: line('M-13,8 C-14,26 -6,38 8,46', '#fff6e4', 3.4, 0.95) }), `rotate(${r}) scale(${s})`);
    return piece(ellipse(66, 16, 0, 418), { fill: '#7c2c1c', shade: '#3a0f10', light: '#c65a34', line: COPPER_LINE, depth: 10 }) + point(-46, 417, 0.76, 12) + point(46, 417, 0.76, -8) + point(0, 407, 1.08, 2) +
      piece('M-68,420 C-40,400 40,400 68,420 L63,392 C38,374 -38,374 -63,392 Z', { fill: metal(-66, 402, 66, 396), shade: '#7a2a18', light: '#fff1d8', line: COPPER_LINE, depth: 9,
        inside: soft(line('M-64,395 C-38,377 38,377 64,395', '#6f2114', 6, 0.7), 1.6), over: line('M-60,411 C-38,396 -16,394 -14,394', '#fffaf0', 3, 0.95) }) + gem(0, 392, 10, 10.5) + gem(-38, 397, 4.6) + gem(38, 397, 4.6);
  },
  eye: () => area(ellipse(EYE.rx - 1.3, EYE.ry - 1.3), linear(0, 28, 0, -28, [0, '#b9a8d6'], [0.32, '#ffffff'], [1, '#ffffff'])) + line(ellipse(EYE.rx - 1.6, EYE.ry - 1.6), '#8a3f35', 1.2),
  pupil: () => area(ellipse(18, 21.8), '#0d2b2c') + area(ellipse(15.8, 19.4), linear(0, 18, 0, -18, [0, '#045a55'], [0.5, '#0ea583'], [1, '#8dffb4'])) +
    strands(['M-10,-6 L-6,-3', 'M-6,-12 L-3,-7', 'M0,-14 L0,-9', 'M6,-12 L3,-7', 'M10,-6 L6,-3'], '#e2ffd9', 1.6, 0.8) + area(ellipse(8.4, 11, 0, 1), '#06191d') +
    area(ellipse(6, 7.4, -5.4, 8.6), '#ffffff') + area(ellipse(3, 3.2, 7, -7), '#ffffff'),
  lid: () => lidArt('#dd8f58', '#f0ac76'), lower_lid: () => lidArt('#e9a068', '#f0ab75'),
  lash: () => `<rect x="-40" y="-3" width="80" height="6" fill="${INK}"/>`,
  lower_lash: () => '<rect x="-40" y="-1.3" width="80" height="2.6" fill="#8a3f35"/>',
  brow: () => piece('M-19,2 C-10,11 8,10 20,-4 C21,-8 18,-9 15,-7 C6,0 -6,1 -15,-4 C-19,-5 -21,-1 -19,2 Z', { fill: linear(-18, 6, 18, -6, [0, '#4a249c'], [1, '#2c125f']), ...HAIR, width: 1.8, depth: 4 }),
  cheek: () => { const g = radial(0, 0, 1, [0, '#ff5f57', 0.62], [0.5, '#ff6a58', 0.42], [1, '#ff7a5c', 0]); return `${g[0]}<circle r="1" fill="${g[1]}" transform="scale(22,15)"/>`; },
  nose: () => soft(area(ellipse(12, 5, 1, -4), '#a8452c', 0.6), 2) + area('M-11,-1 C-11,8 -5,12 0,12 C6,12 12,7 12,-1 C12,-7 6,-8 0,-8 C-6,-8 -11,-7 -11,-1 Z', radial(-3, 5, 15, [0, '#ffc592'], [0.6, '#eda066'], [1, '#cc6f42'])) + line('M-9,-5 C-5,-9 5,-9 10,-5', '#8f3a2b', 2.4, 0.9) + area(ellipse(3.4, 2.5, -3, 6.5), '#fff6ea', 0.95),
  mouth: () => area(mouthPath, linear(0, 6, 0, -30, [0, '#4d0a22'], [1, '#a11c38'])) + clipped(mouthPath, area(ellipse(18, 12, 0, -28), '#ff7f80') + area(ellipse(8, 3.2, -4, -20), '#ffb1a8', 0.8) + area('M-28,12 L28,12 L23,-3 C10,-9 -10,-9 -23,-3 Z', '#ffffff') + soft(line('M-26,5 C-8,0 8,0 26,5', '#b9a0c0', 4, 0.6), 1.4)) + line(mouthPath, INK, 4.4),
  tear: () => area('M0,13 C5,4 8,0 8,-4 A8,8 0 0 0 -8,-4 C-8,0 -5,4 0,13 Z', linear(0, 12, 0, -12, [0, '#d8f6ff'], [1, '#49b8ff'])) + line('M0,13 C5,4 8,0 8,-4 A8,8 0 0 0 -8,-4 C-8,0 -5,4 0,13 Z', '#1f79c4', 2) + area(ellipse(2, 3, -3, -4), '#ffffff'),
  star: () => piece('M0,17 Q3,4 17,0 Q3,-4 0,-17 Q-3,-4 -17,0 Q-3,4 0,17 Z', { fill: linear(-10, 12, 10, -12, [0, '#fffbd0'], [1, '#ffc23d']), shade: '#e2761b', light: '#ffffff', line: '#a8481a', width: 2.4, depth: 6 }),
  zed: () => line('M-8,9 H8 L-8,-9 H8', '#3c2580', 9.5) + line('M-8,9 H8 L-8,-9 H8', '#e6dcff', 5),
  mark: () => piece('M-7,21 C-3,24 3,24 7,21 L3.4,-6 C2,-8 -2,-8 -3.4,-6 Z', { fill: linear(-6, 20, 6, -6, [0, '#ffd27a'], [1, '#ff7a3d']), shade: '#c23c1c', light: '#fff', line: '#7a2214', width: 2.8, depth: 6 }) + piece(ellipse(5, 5, 0, -17), { fill: '#ff8a48', shade: '#c23c1c', light: '#fff', line: '#7a2214', width: 2.8, depth: 5 }),
};

const wrap = ([l, bo, r, to], content, s = SCALE) => `<svg xmlns="http://www.w3.org/2000/svg" width="${(r - l) * s}" height="${(to - bo) * s}" viewBox="${l} ${-to} ${r - l} ${to - bo}"><g transform="scale(1,-1)">${content}</g></svg>`;
const jobs = Object.entries(PARTS).map(([name, draw]) => [name, wrap(RECT[name], draw())]);
const preview = option('--preview');
if (preview) {  // Everything in place with open eyes, to judge the drawing before it is rigged.
  const both = (part, x = 0, y = 0) => at(x, y, PARTS[part]()) + at(-x, y, PARTS[part](), 'scale(-1,1)');
  const eye = (k) => at(EYE_X * k, EYE_Y, at(0, 0, PARTS.eye()) + at(-2 * k, -1, PARTS.pupil()) + line(ellipse(EYE.rx, EYE.ry), '#8a3f35', 2.6) + line(`M${-EYE.rx},2 A${EYE.rx},${EYE.ry} 0 0 0 ${EYE.rx},2`, INK, 6));
  const scene = area('M-240,-30 H240 V500 H-240 Z', linear(0, 500, 0, -30, [0, '#4f7fe8'], [1, '#c9e4ff'])) + PARTS.cape() + PARTS.hair_back() + PARTS.lock() + PARTS.lock_small() + both('leg') + both('boot') + PARTS.coat() + both('hand') + both('sleeve') + PARTS.mantle() +
    PARTS.head() + both('cheek', ...CHEEK) + eye(-1) + eye(1) + at(0, 251, PARTS.nose()) + at(0, MOUTH_Y, PARTS.mouth(), 'scale(0.8,0.62)') + PARTS.hair() + both('brow', EYE_X, BROW_Y) + PARTS.crown();
  jobs.push(['preview', wrap([-240, -30, 240, 500], scene, 4)]);
}
const temp = mkdtempSync(join(tmpdir(), 'poyraz-'));
try {
  const page = join(temp, 'page.html');
  writeFileSync(page, `<!doctype html><meta charset="utf-8"><body><script>
    for (const [name, svg] of ${JSON.stringify(jobs).replaceAll('</', '<\\/')}) {
      const image = new Image();
      image.onload = () => {
        const canvas = Object.assign(document.createElement('canvas'), { width: image.width, height: image.height });
        canvas.getContext('2d').drawImage(image, 0, 0);
        const pre = document.createElement('pre');
        pre.textContent = name + ' ' + canvas.toDataURL('image/png').split(',')[1];
        document.body.append(pre);
      };
      image.src = 'data:image/svg+xml;charset=utf-8,' + encodeURIComponent(svg);
    }</script>`);
  const dom = execFileSync(chrome, ['--headless=new', '--disable-gpu', '--no-first-run', `--user-data-dir=${join(temp, 'profile')}`,
    '--virtual-time-budget=30000', '--dump-dom', `file://${page}`], { maxBuffer: 1 << 29, stdio: ['ignore', 'pipe', 'ignore'], timeout: 90000 }).toString();
  const found = [...dom.matchAll(/<pre>(\w+) ([A-Za-z0-9+/=]+)<\/pre>/g)];
  if (found.length !== jobs.length) throw new Error(`only ${found.length} of ${jobs.length} images were drawn`);
  mkdirSync(out, { recursive: true });
  for (const [, name, data] of found) writeFileSync(name === 'preview' ? preview : join(out, `${name}.png`), Buffer.from(data, 'base64'));
  console.log(`${found.length} images drawn`);
} finally {
  rmSync(temp, { recursive: true, force: true });
}
