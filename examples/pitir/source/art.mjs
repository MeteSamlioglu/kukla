// Draws Pıtır, Kukla's own mascot, as SVG and saves each part as a PNG with headless Chrome.
//   node art.mjs [chrome binary]
import { execFileSync } from 'node:child_process';
import { mkdirSync, writeFileSync, mkdtempSync, rmSync } from 'node:fs';
import { tmpdir } from 'node:os';
import { join } from 'node:path';
import { fileURLToPath } from 'node:url';
import { RECT, EYE, MOUTH } from './shapes.mjs';

const SCALE = 3;
const chrome = process.argv[2] ?? '/Applications/Google Chrome.app/Contents/MacOS/Google Chrome';
const out = fileURLToPath(new URL('../images/', import.meta.url));

const LINE = '#0b5a6b', SKIN = '#35cbc0', DEEP = '#1596a8', LIGHT = '#8cf0dc', INK = '#17324a';
const grad = (id, x1, y1, x2, y2, ...stops) =>
  `<linearGradient id="${id}" gradientUnits="userSpaceOnUse" x1="${x1}" y1="${y1}" x2="${x2}" y2="${y2}">` +
  stops.map(([o, c, a = 1]) => `<stop offset="${o}" stop-color="${c}" stop-opacity="${a}"/>`).join('') + '</linearGradient>';
const radial = (id, x, y, r, ...stops) =>
  `<radialGradient id="${id}" gradientUnits="userSpaceOnUse" cx="${x}" cy="${y}" r="${r}">` +
  stops.map(([o, c, a = 1]) => `<stop offset="${o}" stop-color="${c}" stop-opacity="${a}"/>`).join('') + '</radialGradient>';
const blur = (id, s) => `<filter id="${id}" x="-60%" y="-60%" width="220%" height="220%"><feGaussianBlur stdDeviation="${s}"/></filter>`;
const clip = (id, d) => `<clipPath id="${id}"><path d="${d}"/></clipPath>`;
// A filled shape with an outline, a soft dark rim below right and a light one above left.
const solid = (d, fill, inside = '', line = LINE, width = 5) => `<defs>${clip('c', d)}${blur('b5', 6)}${blur('b3', 3)}</defs>
  <path d="${d}" fill="${fill}"/>
  <g clip-path="url(#c)">${inside}
    <path d="${d}" fill="none" stroke="#063f63" stroke-opacity=".34" stroke-width="20" filter="url(#b5)" transform="translate(4,-3)"/>
    <path d="${d}" fill="none" stroke="#fff" stroke-opacity=".5" stroke-width="6" filter="url(#b3)" transform="translate(5,-7)"/></g>
  <path d="${d}" fill="none" stroke="${line}" stroke-width="${width}" stroke-linejoin="round"/>`;

const BODY = 'M0,322 C62,322 104,286 106,234 C108,190 134,152 134,96 C134,40 92,12 0,12 C-92,12 -134,40 -134,96 C-134,152 -108,190 -106,234 C-104,286 -62,322 0,322 Z';
const EAR = 'M60,304 C88,338 150,340 180,292 C206,248 210,178 186,150 C168,132 144,152 138,194 C132,232 118,250 90,260 C68,268 48,288 60,304 Z';
const ellipse = (rx, ry) => `M${-rx},0 A${rx},${ry} 0 0 0 ${rx},0 A${rx},${ry} 0 0 0 ${-rx},0 Z`;
const leaf = (x, y, a, d, vein) => `<defs>${grad('g', x, y, a, y + 40, [0, '#58b53a'], [1, '#c6f25c'])}</defs>` +
  solid(d, 'url(#g)', `<path d="${vein}" fill="none" stroke="#3f8f2e" stroke-opacity=".55" stroke-width="3" stroke-linecap="round"/>`, '#2f7031', 4.5);

const { w, c, t, b } = MOUTH;
const mouthPath = `M${-w},${c} Q0,${2 * t - c} ${w},${c} Q0,${2 * b - c} ${-w},${c} Z`;
const lidArt = (sign) => {
  const { rx, ry } = EYE;
  return `<defs>${grad('g', 0, ry, 0, -ry, [0, '#45d6c7'], [1, sign < 0 ? '#36c4ba' : '#3fd1c4'])}</defs>
    <ellipse rx="${rx + 1}" ry="${ry + 6}" fill="url(#g)"/>
    <path d="M${-rx},0 A${rx},${ry} 0 0 ${sign < 0 ? 1 : 0} ${rx},0" fill="none" stroke="${INK}" stroke-width="5.5" stroke-linecap="round"/>`;
};

const PARTS = {
  tail: `<defs>${grad('g', 80, 40, 190, 110, [0, DEEP], [1, SKIN])}${grad('l', 170, 90, 214, 160, [0, '#58b53a'], [1, '#c6f25c'])}</defs>
    <path d="M92,52 C136,28 180,48 178,92" fill="none" stroke="${LINE}" stroke-width="42" stroke-linecap="round"/>
    <path d="M92,52 C136,28 180,48 178,92" fill="none" stroke="url(#g)" stroke-width="32" stroke-linecap="round"/>
    <path d="M168,56 C176,68 178,80 176,96" fill="none" stroke="#fff" stroke-opacity=".28" stroke-width="6" stroke-linecap="round" transform="translate(-9,6)"/>
    <path d="M178,86 C146,104 154,146 194,162 C226,140 224,100 178,86 Z" fill="url(#l)" stroke="#2f7031" stroke-width="5" stroke-linejoin="round"/>
    <path d="M181,98 C184,116 188,130 193,146" fill="none" stroke="#3f8f2e" stroke-opacity=".6" stroke-width="3.5" stroke-linecap="round"/>`,
  ear: `<defs>${grad('g', 90, 310, 180, 150, [0, DEEP], [0.35, SKIN], [0.62, '#5fd9cf'], [1, '#ff9a86'])}${blur('s', 3)}</defs>` +
    solid(EAR, 'url(#g)', `<path d="M150,268 C170,240 180,200 174,168 C160,176 156,214 140,246 Z" fill="#ff7a6b" fill-opacity=".55" filter="url(#s)"/>`),
  foot: `<defs>${grad('g', 0, 46, 0, -8, [0, '#2fc0ba'], [1, '#128799'])}</defs>` +
    solid('M12,16 C12,-2 32,-6 58,-6 C88,-6 104,0 104,16 C104,36 82,46 58,46 C32,46 12,34 12,16 Z', 'url(#g)',
      '<path d="M44,-6 C42,4 43,8 45,12 M72,-6 C74,4 73,8 71,12" fill="none" stroke="#0b5a6b" stroke-width="4" stroke-linecap="round"/>'),
  body: `<defs>${grad('g', 0, 322, 0, 12, [0, '#4ddccb'], [0.5, SKIN], [1, '#1ba5b0'])}${radial('h', -40, 292, 90, [0, '#d8fff2', 0.85], [1, LIGHT, 0])}
      ${radial('y', -12, 104, 96, [0, '#fffbe6'], [0.75, '#ffeeba'], [1, '#f6d58e'])}${blur('s', 2.2)}${blur('m', 9)}</defs>` +
    solid(BODY, 'url(#g)', `<ellipse cx="-34" cy="284" rx="74" ry="46" fill="url(#h)"/>
      <path d="M0,152 C54,152 86,122 86,82 C86,38 52,22 0,22 C-52,22 -86,38 -86,82 C-86,122 -54,152 0,152 Z" fill="#0a7186" fill-opacity=".35" filter="url(#m)" transform="translate(0,-5)"/>
      <path d="M0,152 C54,152 86,122 86,82 C86,38 52,22 0,22 C-52,22 -86,38 -86,82 C-86,122 -54,152 0,152 Z" fill="url(#y)"/>
      <g fill="#eec071" fill-opacity=".8"><path d="M0,112 q7,-9 0,-18 q-7,9 0,18Z"/><path d="M-30,92 q7,-9 0,-18 q-7,9 0,18Z"/><path d="M30,92 q7,-9 0,-18 q-7,9 0,18Z"/><path d="M0,72 q7,-9 0,-18 q-7,9 0,18Z"/></g>
      <g fill="#1596a8" fill-opacity=".5"><ellipse cx="112" cy="128" rx="6" ry="9"/><ellipse cx="117" cy="100" rx="4.5" ry="7"/><ellipse cx="-112" cy="128" rx="6" ry="9"/><ellipse cx="-117" cy="100" rx="4.5" ry="7"/></g>`),
  arm: `<defs>${grad('g', 96, 172, 146, 86, [0, '#30c2bb'], [0.6, SKIN], [1, '#58dccf'])}${grad('o', 102, 166, 116, 142, [0, LINE, 0], [1, LINE])}
      ${grad('f', 98, 172, 112, 150, [0, '#30c2bb', 0], [1, '#fff'])}<mask id="k" maskUnits="userSpaceOnUse" x="60" y="50" width="130" height="160"><rect x="60" y="50" width="130" height="160" fill="url(#f)"/></mask>${blur('s', 2.5)}</defs>
    <path d="M104,158 C122,146 134,122 143,98" fill="none" stroke="url(#o)" stroke-width="47" stroke-linecap="round"/>
    <circle cx="144" cy="95" r="25.5" fill="${LINE}"/>
    <g mask="url(#k)"><path d="M104,158 C122,146 134,122 143,98" fill="none" stroke="url(#g)" stroke-width="37" stroke-linecap="round"/></g>
    <circle cx="144" cy="95" r="20.5" fill="#58dccf"/>
    <path d="M128,78 C140,72 158,76 163,90" fill="none" stroke="#0a7186" stroke-opacity=".35" stroke-width="7" stroke-linecap="round" filter="url(#s)"/>
    <path d="M118,130 C124,122 128,112 131,104" fill="none" stroke="#fff" stroke-opacity=".5" stroke-width="6" stroke-linecap="round" filter="url(#s)"/>`,
  stem: `<path d="M0,310 C-3,326 0,340 5,352" fill="none" stroke="#2f7031" stroke-width="14" stroke-linecap="round"/>
    <path d="M0,310 C-3,326 0,340 5,352" fill="none" stroke="#7fcb43" stroke-width="6.5" stroke-linecap="round"/>`,
  leaf_big: leaf(4, 346, 72, 'M4,348 C10,382 40,400 74,392 C72,358 40,338 4,348 Z', 'M14,354 C30,362 44,372 58,382'),
  leaf_small: leaf(4, 346, -52, 'M5,348 C-2,376 -26,388 -52,380 C-48,354 -24,340 5,348 Z', 'M-6,353 C-18,358 -28,364 -39,372'),
  eye: `<defs>${grad('g', 0, 34, 0, -34, [0, '#cfe6f2'], [0.35, '#fff'], [1, '#fff'])}</defs><ellipse rx="${EYE.rx}" ry="${EYE.ry}" fill="url(#g)"/>`,
  pupil: `<defs>${grad('g', 0, 24, 0, -24, [0, '#1b1440'], [0.5, '#33226e'], [1, '#8a55d8'])}</defs>
    <ellipse rx="19" ry="24" fill="url(#g)"/><ellipse cx="-6" cy="10" rx="7" ry="8.5" fill="#fff"/><ellipse cx="8" cy="-10" rx="3.6" ry="4.2" fill="#fff" fill-opacity=".85"/>`,
  lid: lidArt(-1), lower_lid: lidArt(1),
  brow: `<path d="M-15,-2 Q0,9 15,0" fill="none" stroke="#0d6175" stroke-width="9" stroke-linecap="round"/>`,
  cheek: `<defs>${radial('g', 0, 0, 22, [0, '#ff7f86', 0.85], [0.55, '#ff8a86', 0.5], [1, '#ff8a86', 0])}</defs><ellipse rx="22" ry="15" fill="url(#g)"/>`,
  mouth: `<defs>${clip('c', mouthPath)}${grad('g', 0, 6, 0, -30, [0, '#4a1238'], [1, '#8c2348'])}</defs><path d="${mouthPath}" fill="url(#g)"/>
    <g clip-path="url(#c)"><ellipse cx="0" cy="-29" rx="19" ry="13" fill="#ff7d84"/><rect x="-15" y="-7" width="13" height="16" rx="4" fill="#fff"/></g>
    <path d="${mouthPath}" fill="none" stroke="${INK}" stroke-width="5" stroke-linejoin="round"/>`,
  tear: `<path d="M0,13 C5,4 8,0 8,-4 A8,8 0 0 0 -8,-4 C-8,0 -5,4 0,13 Z" fill="#8fdcff" stroke="#3a9bd8" stroke-width="2.5"/><ellipse cx="-3" cy="-4" rx="2" ry="3" fill="#fff"/>`,
  star: `<path d="M0,17 Q3,4 17,0 Q3,-4 0,-17 Q-3,-4 -17,0 Q-3,4 0,17 Z" fill="#ffe36b" stroke="#ff9d3c" stroke-width="3" stroke-linejoin="round"/>`,
  zed: `<path d="M-8,9 H8 L-8,-9 H8" fill="none" stroke="#5b4bb0" stroke-width="10" stroke-linecap="round" stroke-linejoin="round"/><path d="M-8,9 H8 L-8,-9 H8" fill="none" stroke="#d9d0ff" stroke-width="5" stroke-linecap="round" stroke-linejoin="round"/>`,
  mark: `<path d="M-6,20 H6 L3,-6 H-3 Z" fill="#ff7a6b" stroke="#a32f45" stroke-width="4" stroke-linejoin="round"/><circle cy="-17" r="5" fill="#ff7a6b" stroke="#a32f45" stroke-width="4"/>`,
};

const svgs = Object.entries(PARTS).map(([name, art]) => {
  const [l, bo, r, to] = RECT[name];
  return [name, (r - l) * SCALE, (to - bo) * SCALE,
    `<svg xmlns="http://www.w3.org/2000/svg" width="${(r - l) * SCALE}" height="${(to - bo) * SCALE}" viewBox="${l} ${-to} ${r - l} ${to - bo}"><g transform="scale(1,-1)">${art}</g></svg>`];
});
const temp = mkdtempSync(join(tmpdir(), 'pitir-'));
try {
  const page = join(temp, 'page.html');
  writeFileSync(page, `<!doctype html><meta charset="utf-8"><body><script>
    for (const [name, w, h, svg] of ${JSON.stringify(svgs).replaceAll('</', '<\\/')}) {
      const image = new Image();
      image.onload = () => {
        const canvas = Object.assign(document.createElement('canvas'), { width: w, height: h });
        canvas.getContext('2d').drawImage(image, 0, 0);
        const pre = document.createElement('pre');
        pre.textContent = name + ' ' + canvas.toDataURL('image/png').split(',')[1];
        document.body.append(pre);
      };
      image.src = 'data:image/svg+xml;charset=utf-8,' + encodeURIComponent(svg);
    }</script>`);
  const dom = execFileSync(chrome, ['--headless=new', '--disable-gpu', '--no-first-run', `--user-data-dir=${join(temp, 'profile')}`,
    '--virtual-time-budget=20000', '--dump-dom', `file://${page}`], { maxBuffer: 1 << 28, stdio: ['ignore', 'pipe', 'ignore'], timeout: 90000 }).toString();
  const found = [...dom.matchAll(/<pre>(\w+) ([A-Za-z0-9+/=]+)<\/pre>/g)];
  if (found.length !== svgs.length) throw new Error(`only ${found.length} of ${svgs.length} parts were drawn`);
  mkdirSync(out, { recursive: true });
  for (const [, name, data] of found) writeFileSync(join(out, `${name}.png`), Buffer.from(data, 'base64'));
  console.log(`${found.length} parts drawn`);
} finally {
  rmSync(temp, { recursive: true, force: true });
}
