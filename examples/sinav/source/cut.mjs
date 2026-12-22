// Cuts one flat picture into parts and paints in what was hidden behind them. The picture is
// treated as found: only its pixels are used. Outlines were traced by hand, in half-size pixels.
//   node cut.mjs            writes ../images/*.png and parts.json
import { execFileSync } from 'node:child_process';
import { readFileSync, writeFileSync, mkdtempSync, rmSync } from 'node:fs';
import { tmpdir } from 'node:os';
import { join } from 'node:path';
import { fileURLToPath } from 'node:url';

const P = {
  crown: '270,85 690,85 690,150 663,190 661,210 640,213 612,212 604,212 590,195 573,190 550,200 535,212 500,213 470,214 450,212 440,202 413,202 397,214 305,216 297,205 299,190 270,150',
  browL: '362,253 377,230 397,213 413,202 440,202 450,212 480,222 485,233 480,245 460,247 430,242 390,253 373,263 363,262',
  browR: '519,227 525,217 550,200 573,190 590,195 603,212 627,228 633,243 620,246 597,235 570,233 543,240 525,243',
  eyeL: '392,303 407,288 437,279 458,282 470,297 471,313 465,326 437,327 413,326 399,315',
  eyeR: '538,288 547,277 572,271 597,277 612,289 607,297 602,313 583,319 547,319 540,302',
  beard: '343,322 354,325 353,338 347,350 360,362 385,371 420,375 455,369 485,366 500,371 518,374 540,369 556,361 585,361 620,354 645,343 662,330 656,312 656,302 664,303 677,316 692,328 689,342 680,355 682,400 682,440 675,470 665,487 640,490 628,505 615,530 607,550 590,562 572,590 554,592 448,600 440,560 420,520 403,500 390,490 360,487 333,487 325,460 316,420 315,380 322,360 320,350 335,335',
  braid: '446,552 464,538 480,542 512,576 544,574 554,590 548,608 520,636 544,646 550,660 520,696 508,708 514,724 532,728 532,740 522,748 531,772 526,792 509,823 480,804 470,780 476,748 467,740 468,726 476,722 456,708 454,692 470,678 490,670 450,644 448,624 456,612 480,606 456,592 444,572',
  sash: '320,772 338,750 364,740 382,750 398,768 405,796 400,812 408,880 415,936 400,962 376,958 362,944 354,940 350,972 328,986 302,968 308,896 324,844 338,822 324,800',
  armL: '0,240 210,240 215,470 251,494 255,504 256,552 286,584 264,632 250,672 235,695 0,740',
  armR: '745,512 758,508 1000,600 1000,780 835,775 834,766 820,778 784,792 760,786 736,772 726,754 660,761 610,754 596,740 598,726 625,716 590,708 583,692 592,675 620,672 590,657 582,642 590,627 626,627 609,610 606,596 618,585 650,587 657,575 675,570 700,576 725,578 738,590 742,568',
  bootL: '313,985 314,1044 310,1058 320,1078 348,1088 392,1090 440,1082 460,1066 450,1048 454,1028 442,985',
  bootR: '560,985 547,1024 549,1048 539,1064 552,1080 584,1090 632,1088 680,1074 690,1056 686,1044 687,985',
  hem: '205,440 800,440 800,945 781,974 750,985 660,1000 585,1003 420,1003 400,1003 340,992 230,981 200,940',
  head: '285,205 690,205 700,420 640,500 340,500 285,420',
};
// name, what is visible, what lies on top of it, and the outline it has once completed.
const PARTS = [
  ['boot_left', 'bootL', ['hem'], '316,950 440,950 442,1005 313,1005'], ['boot_right', 'bootR', ['hem'], '558,950 686,950 687,1005 552,1005'],
  ['arm_left', 'armL', [], '236,492 262,488 312,520 318,590 280,650 250,674 230,640'],
  ['body', 'hem', ['armL', 'armR', 'beard', 'braid', 'sash'], '300,470 420,440 580,440 700,470 748,512 748,570 752,640 753,700 757,742 768,768 768,806 752,822 770,900 640,960 300,960 300,740 246,700 262,632 284,592 256,552 256,504'],
  ['sash', 'sash', [], ''],
  ['head', 'head', ['crown', 'browL', 'browR', 'beard', 'eyeL', 'eyeR'], '312,215 340,170 420,150 560,150 630,170 668,225 684,300 680,400 640,470 560,500 440,500 360,470 318,400 300,330 330,300'],
  ['eye_left', 'eyeL', [], ''], ['eye_right', 'eyeR', [], ''], ['brow_left', 'browL', [], ''], ['brow_right', 'browR', [], ''],
  ['crown', 'crown', ['browL', 'browR'], '400,190 610,185 612,211 400,215'],
  ['beard', 'beard', ['braid'], '448,540 556,540 572,590 510,640 448,600'], ['braid', 'braid', [], ''],
  ['arm_right', 'armR', [], '700,520 748,508 748,600 700,590'],
];
const root = new URL('../', import.meta.url), picture = readFileSync(new URL('../gurbuz/gurbuz.png', root)).toString('base64');
const work = (P, PARTS, image, print) => {
  const W = image.naturalWidth, H = image.naturalHeight, make = (w = W, h = H) => { const c = document.createElement('canvas'); c.width = w; c.height = h; return c; };
  const draw = make(), d2 = draw.getContext('2d', { willReadFrequently: true }); d2.drawImage(image, 0, 0);
  const src = d2.getImageData(0, 0, W, H).data;
  const mask = (text, blur = 1.2, grow = 0) => {
    const c = make(), g = c.getContext('2d', { willReadFrequently: true }), pts = text ? text.split(' ').map((p) => p.split(',').map((v) => v * 2)) : [];
    if (pts.length) {
      g.filter = `blur(${blur}px)`; g.beginPath();
      // Corners are rounded a little: the outline was traced point by point.
      pts.forEach((p, i) => { const q = pts[(i + 1) % pts.length], m = [(p[0] + q[0]) / 2, (p[1] + q[1]) / 2]; const o = pts[(i + pts.length - 1) % pts.length]; if (!i) g.moveTo((o[0] + p[0]) / 2, (o[1] + p[1]) / 2); g.quadraticCurveTo(p[0] * .5 + (o[0] + q[0]) * .25 + (p[0] - (o[0] + q[0]) / 2) * .4, p[1] * .5 + (o[1] + q[1]) * .25 + (p[1] - (o[1] + q[1]) / 2) * .4, m[0], m[1]); });
      g.closePath(); g.fill(); if (grow) { g.lineWidth = grow * 2; g.lineJoin = 'round'; g.stroke(); }
    }
    const a = g.getImageData(0, 0, W, H).data, m = new Float32Array(W * H); for (let i = 0; i < m.length; ++i) m[i] = a[i * 4 + 3] / 255; return m;
  };
  // Backdrop: a smooth gradient, so compare with the row's colour at both edges and flood from outside.
  const outside = new Uint8Array(W * H), stack = [];
  const isBack = (i) => { const y = (i / W) | 0, x = i - y * W, l = (y * W + 3) * 4, r = (y * W + W - 4) * 4, t = x / W; let e = 0; for (let k = 0; k < 3; ++k) e = Math.max(e, Math.abs(src[i * 4 + k] - (src[l + k] * (1 - t) + src[r + k] * t))); const s = Math.max(src[i * 4], src[i * 4 + 1], src[i * 4 + 2]) - Math.min(src[i * 4], src[i * 4 + 1], src[i * 4 + 2]); return e < 26 && s < 52; };
  for (let x = 0; x < W; ++x) stack.push(x); for (let y = 0; y < H; ++y) stack.push(y * W, y * W + W - 1);
  while (stack.length) { const i = stack.pop(); if (outside[i] || !isBack(i)) continue; outside[i] = 1; const x = i % W; if (x) stack.push(i - 1); if (x < W - 1) stack.push(i + 1); if (i >= W) stack.push(i - W); if (i < W * (H - 1)) stack.push(i + W); }
  const inside = new Float32Array(W * H); for (let i = 0; i < inside.length; ++i) inside[i] = outside[i] ? 0 : 1;
  { const c = make(), g = c.getContext('2d', { willReadFrequently: true }), im = g.createImageData(W, H); for (let i = 0; i < inside.length; ++i) im.data[i * 4 + 3] = inside[i] * 255; g.putImageData(im, 0, 0); const b = make(), h = b.getContext('2d', { willReadFrequently: true }); h.filter = 'blur(1.6px)'; h.drawImage(c, 0, 0); const a = h.getImageData(0, 0, W, H).data; for (let i = 0; i < inside.length; ++i) inside[i] = Math.min(1, Math.max(0, (a[i * 4 + 3] / 255 - .55) / .35)); }
  // Push-pull: known pixels are averaged into ever coarser images, which then fill the holes.
  const complete = (rgb, known, w, h) => {
    const levels = [[rgb, known, w, h]];
    while (w > 1 || h > 1) { const [c, k, pw, ph] = levels.at(-1), nw = Math.max(1, (pw + 1) >> 1), nh = Math.max(1, (ph + 1) >> 1), nc = new Float32Array(nw * nh * 3), nk = new Float32Array(nw * nh);
      for (let y = 0; y < ph; ++y) for (let x = 0; x < pw; ++x) { const i = y * pw + x, j = (y >> 1) * nw + (x >> 1); nk[j] += k[i]; for (let q = 0; q < 3; ++q) nc[j * 3 + q] += c[i * 3 + q] * k[i]; }
      for (let j = 0; j < nk.length; ++j) if (nk[j] > 0) { for (let q = 0; q < 3; ++q) nc[j * 3 + q] /= nk[j]; nk[j] = Math.min(1, nk[j]); }
      levels.push([nc, nk, nw, nh]); w = nw; h = nh; }
    for (let l = levels.length - 2; l >= 0; --l) { const [c, k, cw, ch] = levels[l], [uc, , uw, uh] = levels[l + 1];
      for (let y = 0; y < ch; ++y) for (let x = 0; x < cw; ++x) { const i = y * cw + x; if (k[i] >= 1) continue; const fx = Math.max(0, Math.min(uw - 1, x / 2 - .25)), fy = Math.max(0, Math.min(uh - 1, y / 2 - .25)), x0 = fx | 0, y0 = fy | 0, x1 = Math.min(uw - 1, x0 + 1), y1 = Math.min(uh - 1, y0 + 1), tx = fx - x0, ty = fy - y0;
        for (let q = 0; q < 3; ++q) { const v = (uc[(y0 * uw + x0) * 3 + q] * (1 - tx) + uc[(y0 * uw + x1) * 3 + q] * tx) * (1 - ty) + (uc[(y1 * uw + x0) * 3 + q] * (1 - tx) + uc[(y1 * uw + x1) * 3 + q] * tx) * ty; c[i * 3 + q] = c[i * 3 + q] * k[i] + v * (1 - k[i]); } } }
    return rgb;
  };
  const save = (name, rgb, alpha, x0, y0, w, h) => { const c = make(w, h), g = c.getContext('2d'), im = g.createImageData(w, h); for (let i = 0; i < w * h; ++i) { for (let q = 0; q < 3; ++q) im.data[i * 4 + q] = rgb[i * 3 + q]; im.data[i * 4 + 3] = alpha[i] * 255; } g.putImageData(im, 0, 0); print(name, x0, y0, w, h, c.toDataURL('image/png').split(',')[1]); };
  for (const [name, own, over, full] of PARTS) {
    const free = ['bootL', 'bootR', 'eyeL', 'eyeR', 'braid', 'browL', 'browR', 'sash'].includes(own), visible = mask(P[own]), cover = over.map((o) => mask(P[o], 1, 5)), whole = mask(full), alpha = new Float32Array(W * H), known = new Float32Array(W * H);
    let x0 = W, y0 = H, x1 = 0, y1 = 0;
    for (let i = 0; i < alpha.length; ++i) { let v = visible[i] * (free ? 1 : inside[i]); for (const c of cover) v *= 1 - c[i]; known[i] = v > .97 ? 1 : 0; alpha[i] = Math.max(v, whole[i]); if (name === 'head' && visible[i] > .5 && inside[i] > .5 && !outside[i]) for (let k = 4; k < 6; ++k) alpha[i] = Math.max(alpha[i], cover[k][i]); if (alpha[i] > .01) { const y = (i / W) | 0, x = i - y * W; x0 = Math.min(x0, x); x1 = Math.max(x1, x); y0 = Math.min(y0, y); y1 = Math.max(y1, y); } }
    x0 = Math.max(0, x0 - 4); y0 = Math.max(0, y0 - 4); x1 = Math.min(W - 1, x1 + 4); y1 = Math.min(H - 1, y1 + 4);
    const w = x1 - x0 + 1, h = y1 - y0 + 1, rgb = new Float32Array(w * h * 3), k = new Float32Array(w * h), a = new Float32Array(w * h);
    for (let y = 0; y < h; ++y) for (let x = 0; x < w; ++x) { const i = (y + y0) * W + x + x0, j = y * w + x; k[j] = known[i]; a[j] = alpha[i]; for (let q = 0; q < 3; ++q) rgb[j * 3 + q] = src[i * 4 + q]; }
    complete(rgb, k, w, h); save(name, rgb, a, x0, y0, w, h);
    // Closed eyelids: the skin that was painted in behind each eye.
    if (name === 'head') for (const [lid, eye] of [['lid_left', 'eyeL'], ['lid_right', 'eyeR']]) {
      const m = mask(P[eye], 1.5, 5); let a0 = W, b0 = H, a1 = 0, b1 = 0; for (let i = 0; i < m.length; ++i) if (m[i] > .01) { const y = (i / W) | 0, x = i - y * W; a0 = Math.min(a0, x); a1 = Math.max(a1, x); b0 = Math.min(b0, y); b1 = Math.max(b1, y); }
      const lw = a1 - a0 + 1, lh = b1 - b0 + 1, lr = new Float32Array(lw * lh * 3), la = new Float32Array(lw * lh);
      for (let y = 0; y < lh; ++y) for (let x = 0; x < lw; ++x) { const i = (y + b0) * W + x + a0, j = (y + b0 - y0) * w + x + a0 - x0, o = y * lw + x, below = m[Math.min(H - 1, y + b0 + 7) * W + x + a0], line = Math.max(0, m[i] - below); la[o] = m[i]; for (let q = 0; q < 3; ++q) lr[o * 3 + q] = rgb[j * 3 + q] * (1 - .72 * line) * (1 - .1 * (1 - y / lh)); }
      save(lid, lr, la, a0, b0, lw, lh);
    }
  }
};
const temp = mkdtempSync(join(tmpdir(), 'cut-'));
try {
  const page = join(temp, 'page.html');
  writeFileSync(page, `<!doctype html><body><img id="picture" src="data:image/png;base64,${picture}"><script>const print = (...a) => { const p = document.createElement('pre'); p.textContent = a.join(' '); document.body.append(p); };
    addEventListener('load', () => { const picture = document.getElementById('picture'); picture.remove();
      try { (${work})(${JSON.stringify(P)}, ${JSON.stringify(PARTS)}, picture, print); print('DONE'); } catch (e) { print('ERROR', e.stack); } });</script>`);
  const dom = execFileSync('/Applications/Google Chrome.app/Contents/MacOS/Google Chrome', ['--headless=new', '--disable-gpu', '--no-first-run', `--user-data-dir=${join(temp, 'p')}`, '--dump-dom', `file://${page}`], { maxBuffer: 1 << 29, stdio: ['ignore', 'pipe', 'ignore'], timeout: 110000 }).toString();
  if (!dom.includes('<pre>DONE')) throw new Error(dom.match(/<pre>ERROR[^<]*/)?.[0] ?? 'did not finish');
  const parts = {};
  for (const [, name, x, y, w, h, data] of dom.matchAll(/<pre>(\w+) (\d+) (\d+) (\d+) (\d+) ([A-Za-z0-9+/=]+)</g)) { parts[name] = { x: +x, y: +y, width: +w, height: +h }; writeFileSync(fileURLToPath(new URL(`images/${name}.png`, root)), Buffer.from(data, 'base64')); }
  writeFileSync(new URL('parts.json', import.meta.url), JSON.stringify(parts, null, 1) + '\n');
  console.log(Object.keys(parts).join(' '));
} finally { rmSync(temp, { recursive: true, force: true }); }
