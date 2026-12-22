// Draws Pıtır, Kukla's own mascot, as SVG and saves each part as a PNG with headless Chrome.
//   node art.mjs [chrome binary]
import { execFileSync } from 'node:child_process';
import { mkdirSync, writeFileSync, mkdtempSync, rmSync } from 'node:fs';
import { tmpdir } from 'node:os';
import { join } from 'node:path';
import { fileURLToPath } from 'node:url';
import { RECT, EYE, MOUTH } from './shapes.mjs';

const SCALE = 4;
const chrome = process.argv[2] ?? '/Applications/Google Chrome.app/Contents/MacOS/Google Chrome';
const out = fileURLToPath(new URL('../images/', import.meta.url));

const LINE = '#063a63', SKIN = '#12d6c8', DEEP = '#0494c8', INK = '#10204a';
const grad = (id, x1, y1, x2, y2, ...stops) =>
  `<linearGradient id="${id}" gradientUnits="userSpaceOnUse" x1="${x1}" y1="${y1}" x2="${x2}" y2="${y2}">` +
  stops.map(([o, c, a = 1]) => `<stop offset="${o}" stop-color="${c}" stop-opacity="${a}"/>`).join('') + '</linearGradient>';
const radial = (id, x, y, r, ...stops) =>
  `<radialGradient id="${id}" gradientUnits="userSpaceOnUse" cx="${x}" cy="${y}" r="${r}">` +
  stops.map(([o, c, a = 1]) => `<stop offset="${o}" stop-color="${c}" stop-opacity="${a}"/>`).join('') + '</radialGradient>';
const blur = (id, s) => `<filter id="${id}" x="-60%" y="-60%" width="220%" height="220%"><feGaussianBlur stdDeviation="${s}"/></filter>`;
const clip = (id, d) => `<clipPath id="${id}"><path d="${d}"/></clipPath>`;
// A crisp, glossy reflection.
const shine = (d, a = 0.9, w = 7) => `<path d="${d}" fill="none" stroke="#fff" stroke-opacity="${a}" stroke-width="${w}" stroke-linecap="round"/>`;
// A filled shape with an outline, a soft dark rim below right and a coloured light above left.
const solid = (d, fill, inside = '', { gloss = '', line = LINE, width = 5, shade = '#0060b8', glow = '#7dffe9' } = {}) => `<defs>${clip('c', d)}${blur('b5', 6)}${blur('b3', 3)}</defs>
  <path d="${d}" fill="${fill}"/>
  <g clip-path="url(#c)">${inside}
    <path d="${d}" fill="none" stroke="${shade}" stroke-opacity=".55" stroke-width="20" filter="url(#b5)" transform="translate(-4,5)"/>
    <path d="${d}" fill="none" stroke="${glow}" stroke-opacity=".9" stroke-width="7" filter="url(#b3)" transform="translate(4,-6)"/>${gloss}</g>
  <path d="${d}" fill="none" stroke="${line}" stroke-width="${width}" stroke-linejoin="round"/>`;

const BODY = 'M0,322 C62,322 104,286 106,234 C108,190 134,152 134,96 C134,40 92,12 0,12 C-92,12 -134,40 -134,96 C-134,152 -108,190 -106,234 C-104,286 -62,322 0,322 Z';
const EAR = 'M60,304 C88,338 150,340 180,292 C206,248 210,178 186,150 C168,132 144,152 138,194 C132,232 118,250 90,260 C68,268 48,288 60,304 Z';
const ellipse = (rx, ry) => `M${-rx},0 A${rx},${ry} 0 0 0 ${rx},0 A${rx},${ry} 0 0 0 ${-rx},0 Z`;
const leaf = (x, y, a, d, vein) => `<defs>${grad('g', x, y, a, y + 40, [0, '#35c02f'], [1, '#c8ff3d'])}</defs>` +
  solid(d, 'url(#g)', `<path d="${vein}" fill="none" stroke="#3f8f2e" stroke-opacity=".55" stroke-width="3" stroke-linecap="round"/>`, { line: '#1d6a2c', width: 4.5, shade: '#0a8a3c', glow: '#f0ff8a' });

const { w, c, t, b } = MOUTH;
const mouthPath = `M${-w},${c} Q0,${2 * t - c} ${w},${c} Q0,${2 * b - c} ${-w},${c} Z`;
// Skin that slides over the eye. Its lash line is a part of its own, bent along the edge.
const lidArt = (low) => `<defs>${grad('g', 0, EYE.ry, 0, -EYE.ry, [0, '#22dccd'], [1, low])}</defs><ellipse rx="${EYE.rx + 1}" ry="${EYE.ry + 6}" fill="url(#g)"/>`;

const PARTS = {
  tail: `<defs>${grad('g', 80, 40, 190, 110, [0, DEEP], [1, SKIN])}${grad('l', 170, 90, 214, 160, [0, '#35c02f'], [1, '#c8ff3d'])}</defs>
    <path d="M92,52 C136,28 180,48 178,92" fill="none" stroke="${LINE}" stroke-width="42" stroke-linecap="round"/>
    <path d="M92,52 C136,28 180,48 178,92" fill="none" stroke="url(#g)" stroke-width="32" stroke-linecap="round"/>
    <path d="M168,56 C176,68 178,80 176,96" fill="none" stroke="#fff" stroke-opacity=".75" stroke-width="5" stroke-linecap="round" transform="translate(-9,6)"/>
    <path d="M178,86 C146,104 154,146 194,162 C226,140 224,100 178,86 Z" fill="url(#l)" stroke="#2f7031" stroke-width="5" stroke-linejoin="round"/>
    <path d="M181,98 C184,116 188,130 193,146" fill="none" stroke="#3f8f2e" stroke-opacity=".6" stroke-width="3.5" stroke-linecap="round"/>`,
  ear: `<defs>${grad('g', 90, 310, 180, 150, [0, '#05a9cf'], [0.4, SKIN], [1, '#2ce8d2'])}${blur('s', 3)}${grad('p', 150, 266, 172, 164, [0, '#ff8fa3'], [1, '#ff5277'])}</defs>` +
    solid(EAR, 'url(#g)', `<path d="M152,266 C174,238 184,204 178,172 C172,156 158,168 154,196 C151,222 140,238 138,248 C138,262 146,270 152,266 Z" fill="url(#p)"/>`, { gloss: shine('M92,306 C108,316 128,316 142,306') + shine('M156,293 L157,292', 0.9, 7) }),
  foot: `<defs>${grad('g', 0, 46, 0, -8, [0, '#14cfc8'], [1, '#0384bd'])}</defs>` +
    solid('M12,16 C12,-2 32,-6 58,-6 C88,-6 104,0 104,16 C104,36 82,46 58,46 C32,46 12,34 12,16 Z', 'url(#g)',
      '<path d="M44,-6 C42,4 43,8 45,12 M72,-6 C74,4 73,8 71,12" fill="none" stroke="#063a63" stroke-width="4" stroke-linecap="round"/>', { gloss: shine('M34,33 C42,38 50,39 58,39', 0.85, 5) }),
  body: `<defs>${grad('g', 0, 322, 0, 12, [0, '#2ce8d2'], [0.5, SKIN], [1, '#02a3d0'])}${radial('h', 0, 0, 1, [0, '#b4fff0', 0.95], [1, '#4bf5df', 0])}
      ${radial('y', -12, 104, 96, [0, '#fffdf0'], [0.7, '#fff0b0'], [1, '#ffcf6b'])}${blur('s', 2.2)}${blur('m', 9)}</defs>` +
    solid(BODY, 'url(#g)', `<circle r="1" fill="url(#h)" transform="translate(-30,278) scale(88,58)"/>
      <path d="M0,152 C54,152 86,122 86,82 C86,38 52,22 0,22 C-52,22 -86,38 -86,82 C-86,122 -54,152 0,152 Z" fill="#0a7186" fill-opacity=".35" filter="url(#m)" transform="translate(0,-5)"/>
      <path d="M0,152 C54,152 86,122 86,82 C86,38 52,22 0,22 C-52,22 -86,38 -86,82 C-86,122 -54,152 0,152 Z" fill="url(#y)"/>
      <g fill="#eec071" fill-opacity=".8"><path d="M0,112 q7,-9 0,-18 q-7,9 0,18Z"/><path d="M-30,92 q7,-9 0,-18 q-7,9 0,18Z"/><path d="M30,92 q7,-9 0,-18 q-7,9 0,18Z"/><path d="M0,72 q7,-9 0,-18 q-7,9 0,18Z"/></g>
      <g fill="#1596a8" fill-opacity=".5"><ellipse cx="112" cy="128" rx="6" ry="9"/><ellipse cx="117" cy="100" rx="4.5" ry="7"/><ellipse cx="-112" cy="128" rx="6" ry="9"/><ellipse cx="-117" cy="100" rx="4.5" ry="7"/></g>`, { gloss: shine('M-84,268 C-76,290 -62,302 -44,309', 0.95, 9) + shine('M-88,252 L-88,251', 0.95, 9) + shine('M-116,92 C-117,78 -114,66 -108,56', 0.45, 7) }),
  arm: `<defs>${grad('g', 96, 172, 146, 86, [0, '#12d0c8'], [0.6, SKIN], [1, '#3cebd6'])}${grad('o', 102, 166, 116, 142, [0, LINE, 0], [1, LINE])}
      ${grad('f', 98, 172, 112, 150, [0, '#30c2bb', 0], [1, '#fff'])}<mask id="k" maskUnits="userSpaceOnUse" x="60" y="50" width="130" height="160"><rect x="60" y="50" width="130" height="160" fill="url(#f)"/></mask>${blur('s', 2.5)}</defs>
    <path d="M104,158 C122,146 134,122 143,98" fill="none" stroke="url(#o)" stroke-width="47" stroke-linecap="round"/>
    <circle cx="144" cy="95" r="25.5" fill="${LINE}"/>
    <g mask="url(#k)"><path d="M104,158 C122,146 134,122 143,98" fill="none" stroke="url(#g)" stroke-width="37" stroke-linecap="round"/></g>
    <circle cx="144" cy="95" r="20.5" fill="#3cebd6"/>
    <path d="M128,78 C140,72 158,76 163,90" fill="none" stroke="#0068b8" stroke-opacity=".5" stroke-width="7" stroke-linecap="round" filter="url(#s)"/>
    ${shine('M119,131 C125,122 129,113 131,106', 0.85, 5)}`,
  stem: `<path d="M0,310 C-3,326 0,340 5,352" fill="none" stroke="#2f7031" stroke-width="14" stroke-linecap="round"/>
    <path d="M0,310 C-3,326 0,340 5,352" fill="none" stroke="#7fcb43" stroke-width="6.5" stroke-linecap="round"/>`,
  leaf_big: leaf(4, 346, 72, 'M4,348 C10,382 40,400 74,392 C72,358 40,338 4,348 Z', 'M14,354 C30,362 44,372 58,382'),
  leaf_small: leaf(4, 346, -52, 'M5,348 C-2,376 -26,388 -52,380 C-48,354 -24,340 5,348 Z', 'M-6,353 C-18,358 -28,364 -39,372'),
  eye: `<defs>${grad('g', 0, 34, 0, -34, [0, '#9cc4ee'], [0.3, '#fff'], [1, '#fff'])}</defs><ellipse rx="${EYE.rx - 1.3}" ry="${EYE.ry - 1.3}" fill="url(#g)"/><ellipse rx="${EYE.rx - 2.2}" ry="${EYE.ry - 2.2}" fill="none" stroke="${INK}" stroke-width="1.8"/>`,
  pupil: `<defs>${grad('g', 0, 24, 0, -24, [0, '#2a0f7a'], [0.5, '#5a21c9'], [1, '#c76bff'])}</defs>
    <ellipse rx="20" ry="25" fill="#1a0b4d"/><ellipse rx="17" ry="22" fill="url(#g)"/><ellipse cy="1" rx="10.5" ry="14" fill="#140838"/>
    <path d="M-10,-12 Q0,-22 10,-12" fill="none" stroke="#f0b8ff" stroke-opacity=".85" stroke-width="3.5" stroke-linecap="round"/><ellipse cx="-6.5" cy="11" rx="7.5" ry="9" fill="#fff"/><circle cx="8.5" cy="-7" r="3.8" fill="#fff"/>`,
  lid: lidArt('#0cc4c0'), lower_lid: lidArt('#14d5c8'),
  lash: `<rect x="-40" y="-2.75" width="80" height="5.5" fill="${INK}"/>`,
  brow: `<path d="M-15,-2 Q0,9 15,0" fill="none" stroke="#06496f" stroke-width="9" stroke-linecap="round"/>`,
  cheek: `<defs>${radial('g', 0, 0, 1, [0, '#ff6f91', 0.95], [0.5, '#ff7f98', 0.75], [1, '#ff8fa0', 0])}</defs><circle r="1" fill="url(#g)" transform="scale(22,15)"/><path d="M-9,5 L-6,6" stroke="#fff" stroke-opacity=".9" stroke-width="4" stroke-linecap="round"/>`,
  mouth: `<defs>${clip('c', mouthPath)}${grad('g', 0, 6, 0, -30, [0, '#5a0a3c'], [1, '#b01d4e'])}</defs><path d="${mouthPath}" fill="url(#g)"/>
    <g clip-path="url(#c)"><ellipse cx="0" cy="-29" rx="19" ry="13" fill="#ff6f8c"/><rect x="-15" y="-7" width="13" height="16" rx="4" fill="#fff"/></g>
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
