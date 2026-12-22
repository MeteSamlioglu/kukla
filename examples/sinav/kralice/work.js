// Runs in the browser. OX, W, H: the picture is placed on a larger canvas, to make room for what it cuts off.
(image, print) => {
  const OX = 120, W = 1420, H = 1380, N = W * H;
  const make = (w = W, h = H) => { const c = document.createElement('canvas'); c.width = w; c.height = h; return c.getContext('2d', { willReadFrequently: true }); };
  const g0 = make(); g0.drawImage(image, OX, 0); const src = g0.getImageData(0, 0, W, H).data;
  const P = {
    crown: '391,191 394,172 425,148 450,86 492,94 549,26 604,98 632,94 646,140 620,137 590,145 553,155 530,140 500,131 470,135 440,155 415,172',
    front: '438,120 408,133 380,161 356,200 334,213 327,227 319,253 327,282 345,298 370,302 390,305 402,326 406,310 411,293 427,253 457,220 479,202 512,192 541,192 561,198 581,191 603,194 629,216 649,249 651,290 651,314 670,312 688,290 698,268 699,246 681,220 675,191 661,162 641,146 600,112 540,98 484,102',
    lockL: '340,298 318,309 295,318 276,329 252,350 243,378 246,397 262,406 303,412 347,415 361,428 380,437 393,428 396,407 391,367 385,361 365,350 355,325 356,300',
    lockR: '651,314 666,315 671,322 674,338 688,363 716,384 729,405 724,433 702,441 677,444 647,436 660,411 671,381 671,352 660,330',
    face: '358,302 354,320 358,340 368,353 383,360 391,360 390,385 394,410 405,435 425,458 455,480 500,493 540,497 580,492 620,475 645,440 660,411 670,381 669,352 659,331 651,314 649,249 629,216 603,194 581,191 561,198 541,192 512,192 479,202 457,220 427,253 411,293 402,322 392,304',
    eyeL: '448,283 452,274 462,276 475,266 495,261 512,265 524,278 529,300 528,318 512,323 490,320 470,314 460,303 455,292',
    eyeR: '576,300 579,288 592,275 612,270 628,276 641,284 646,293 640,302 636,312 630,327 602,329 584,323 577,310',
    browL: '455,249 466,234 484,223 504,220 528,223 532,230 529,238 504,236 480,238 464,244', browR: '588,237 591,230 604,229 622,234 636,246 642,262 632,252 618,245 600,243 591,243',
    mouth: '483,364 500,370 530,374 560,375 585,376 606,377 600,396 587,420 565,435 540,435 515,422 499,396',
    torso: '380,438 396,420 420,455 455,480 540,497 620,475 645,445 664,499 716,572 749,556 767,598 786,631 795,666 794,704 775,750 761,776 760,798 763,816 780,849 723,919 614,996 540,960 471,929 400,902 334,877 225,834 225,700 295,648 302,613 312,567 310,523 350,547 400,573 450,583 467,537 433,507 400,470',
    bat: '448,592 470,560 512,538 545,560 585,548 625,560 660,536 705,555 724,582 690,600 684,622 650,625 634,650 600,652 565,640 555,618 520,625 500,600',
    pipeL: '418,574 436,613 459,663 469,713 473,800 473,895 519,914 519,800 509,713 505,680 488,633 466,588 452,572', pipeR: '696,585 720,580 744,631 751,673 742,728 720,781 714,880 693,890 686,794 699,750 719,699 719,662 710,622',
    ribbon: '412,692 450,691 508,714 573,761 622,815 676,859 725,879 771,877 840,849 937,804 948,856 853,898 771,924 717,923 650,899 594,857 540,811 500,790 462,775 468,735', ribbon2: '236,832 296,858 304,916 330,1026 258,1026 245,957 235,889',
    skirt: '225,838 334,879 491,950 614,998 723,919 780,849 830,900 868,960 890,1000 900,1022 896,1023 80,1023 66,1022 78,1000 113,960 163,890 203,850', stripL: '455,925 512,945 482,1026 410,1026', stripR: '682,945 720,922 784,1026 706,1026',
    belt: '225,832 334,840 491,893 614,945 700,890 763,816 781,849 723,922 614,1001 491,954 334,884 222,842',
    collar: '138,462 143,443 161,424 200,414 217,411 253,407 283,413 303,419 330,416 353,418 377,440 400,470 433,507 462,533 474,548 450,583 400,573 350,547 300,510 250,468 200,438 173,435 150,450|716,572 749,550 780,508 790,479 789,462 781,454 749,447 718,443 694,445 677,447 650,455 656,473 664,499 670,522 692,566',
    armL: '197,443 147,459 100,494 51,521 29,551 19,583 28,647 14,700 18,733 41,769 83,797 133,806 173,804 203,809 217,807 240,833 283,860 320,865 347,850 343,840 373,838 387,813 383,805 403,802 413,777 405,757 443,765 463,753 465,740 447,720 420,700 430,693 438,673 430,660 400,662 377,653 333,648 300,652 293,640 302,613 312,567 310,523 260,483 230,458',
    handL: '252,667 213,680 197,703 185,740 187,777 200,803 217,809 240,835 283,862 320,867 347,852 345,842 375,840 390,814 386,806 406,804 416,777 409,760 443,768 466,754 468,740 449,717 424,700 433,693 441,673 431,657 400,659 377,650 333,645 300,648',
    puffL: '147,459 100,494 51,521 29,551 19,583 28,647 43,607 73,588 110,581 143,583 177,597 203,617 220,647 250,663 293,647 302,613 312,567 310,523 260,483 230,458 197,443',
    armR: '789,484 813,500 850,529 885,553 904,571 915,593 917,618 913,649 922,673 950,700 977,729 991,745 978,763 943,792 934,816 926,828 905,829 874,842 848,831 817,807 797,785 782,776 774,757 775,750 794,704 795,666 786,631 767,598 749,556 771,523 784,495',
    puffR: '789,484 813,500 850,529 885,553 904,571 915,593 917,618 913,649 892,641 870,643 848,651 826,666 800,691 795,666 786,631 767,598 749,556 771,523 784,495',
  };
  const trace = (g, text) => { g.beginPath(); for (const part of text.split('|')) { const q = part.split(' ').map((p) => { const [x, y] = p.split(',').map(Number); return [x + OX, y]; }), n = q.length;
    // A smooth closed curve through the traced points.
    g.moveTo(...q[0]); for (let i = 0; i < n; ++i) { const [a, b, c, d] = [q[(i + n - 1) % n], q[i], q[(i + 1) % n], q[(i + 2) % n]]; g.bezierCurveTo(b[0] + (c[0] - a[0]) / 7, b[1] + (c[1] - a[1]) / 7, c[0] - (d[0] - b[0]) / 7, c[1] - (d[1] - b[1]) / 7, ...c); } g.closePath(); } };
  const alphaOf = (g) => { const a = g.getImageData(0, 0, W, H).data, m = new Float32Array(N); for (let i = 0; i < N; ++i) m[i] = a[i * 4 + 3] / 255; return m; };
  const mask = (text, blur = .7, grow = 0) => { const g = make(); if (text) { g.filter = `blur(${blur}px)`; trace(g, text); if (grow < 0) { g.fill(); g.globalCompositeOperation = 'destination-out'; g.lineWidth = -grow * 2; g.stroke(); } else { g.fill(); if (grow) { g.lineWidth = grow * 2; g.lineJoin = 'round'; g.stroke(); } } } return alphaOf(g); };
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
  const hsl = (r, g, b) => { r /= 255; g /= 255; b /= 255; const x = Math.max(r, g, b), n = Math.min(r, g, b), l = (x + n) / 2, d = x - n; if (!d) return [0, 0, l]; return [60 * (x === r ? ((g - b) / d + 6) % 6 : x === g ? (b - r) / d + 2 : (r - g) / d + 4), d / (1 - Math.abs(2 * l - 1)), l]; };
  const rgbOf = (h, s, l) => { const a = s * Math.min(l, 1 - l), f = (n) => { const k = (n + h / 30) % 12; return 255 * (l - a * Math.max(-1, Math.min(k - 3, 9 - k, 1))); }; return [f(0), f(8), f(4)]; };
  const mix = (a, b, t) => a + (b - a) * t, step = (a, b, x) => { const t = Math.min(1, Math.max(0, (x - a) / (b - a))); return t * t * (3 - 2 * t); };
  // Sea blue bodice, navy skirt and collar, pearl trims.
  const dye = (rgb, keep, navy) => { for (let i = 0; i < N; ++i) { if (keep && keep[i] > .99) continue; const c = [rgb[i * 3], rgb[i * 3 + 1], rgb[i * 3 + 2]], [h, s, l] = hsl(...c); let o;
    const cream = rgbOf(38, .42 * Math.min(1, s), Math.min(.95, .30 + l * .92)), sea = rgbOf(180, Math.min(.72, s * 1.15), Math.min(.92, l * .92)), blue = rgbOf(218, Math.min(.55, s * .62), Math.min(.9, l * .82));
    if (h < 75) o = cream; else if (h > 350 || h < 200) o = navy ? blue : cream; else { const t = navy ? 1 : 0; o = sea.map((v, k) => mix(v, blue[k], t)); }
    const k = keep ? keep[i] : 0; for (let q = 0; q < 3; ++q) rgb[i * 3 + q] = mix(o[q], c[q], k); } };
  const crop = (name, rgb, alpha) => { let x0 = W, y0 = H, x1 = 0, y1 = 0; for (let i = 0; i < N; ++i) if (alpha[i] > .01) { const y = (i / W) | 0, x = i - y * W; x0 = Math.min(x0, x); x1 = Math.max(x1, x); y0 = Math.min(y0, y); y1 = Math.max(y1, y); }
    x0 = Math.max(0, x0 - 3); y0 = Math.max(0, y0 - 3); x1 = Math.min(W - 1, x1 + 3); y1 = Math.min(H - 1, y1 + 3); const w = x1 - x0 + 1, h = y1 - y0 + 1, g = make(w, h), im = g.createImageData(w, h);
    for (let y = 0; y < h; ++y) for (let x = 0; x < w; ++x) { const i = (y + y0) * W + x + x0, j = (y * w + x) * 4; for (let q = 0; q < 3; ++q) im.data[j + q] = rgb[i * 3 + q]; im.data[j + 3] = alpha[i] * 255; } g.putImageData(im, 0, 0); print(name, x0, y0, w, h, g.canvas.toDataURL('image/png').split(',')[1]); };
  // The part as one picture: what is visible, completed over `full` where something lay on top.
  const part = (own, over, full) => { const v = mask(P[own], .7, -1), f = mask(full, 1), rgb = new Float32Array(N * 3), k = new Float32Array(N), alpha = new Float32Array(N), c = over.map((o) => mask(P[o], .8, 4)), solid = mask(P[own]);
    for (let i = 0; i < N; ++i) { let a = v[i]; for (const m of c) a *= 1 - m[i]; k[i] = a > .98 ? 1 : 0; alpha[i] = Math.max(full && c.length ? Math.min(1, Math.max(a, solid[i] * (a < v[i] ? 1 : 0), 0)) : v[i], f[i]); for (let q = 0; q < 3; ++q) rgb[i * 3 + q] = src[i * 4 + q]; }
    complete(rgb, k, W, H); return [rgb, alpha]; };
  const layer = (rgb, alpha, draw) => { const g = make(), im = g.createImageData(W, H); for (let i = 0; i < N; ++i) { for (let q = 0; q < 3; ++q) im.data[i * 4 + q] = rgb[i * 3 + q]; im.data[i * 4 + 3] = alpha ? alpha[i] * 255 : 255; } g.putImageData(im, 0, 0); draw(g); const a = g.getImageData(0, 0, W, H).data; for (let i = 0; i < N; ++i) { for (let q = 0; q < 3; ++q) rgb[i * 3 + q] = a[i * 4 + q]; if (alpha) alpha[i] = a[i * 4 + 3] / 255; } };

  { const [c, a] = part('lockL', [], '345,292 400,290 412,330 408,415 393,429 380,400'); crop('hair_left', c, a); }
  { const [c, a] = part('lockR', [], '655,300 667,318 670,380 655,436 630,430 625,330'); crop('hair_right', c, a); }
  {  // The skirt goes on below the edge of the picture: its last rows are pulled down and flared.
    const [c, a] = part('skirt', ['belt', 'ribbon', 'ribbon2', 'stripL', 'stripR', 'armL'], '225,838 300,800 700,800 780,849 830,900 868,960 890,1000 900,1022 896,1023 80,1023 66,1022 78,1000 113,960 163,890'); dye(c, null, true);
    const cx = 590 + OX, hem = (x) => 1338 - ((x - cx) / 620) ** 2 * 80, base = 1000, c0 = c.slice(), a0 = a.slice();
    for (let y = base; y < H; ++y) for (let x = 0; x < W; ++x) { const i = y * W + x, f = 1 + .26 * (1 - Math.exp(-(y - base) / 150)) + (y - base) * .00012, sx = cx + (x - cx) / f, x0 = Math.max(0, Math.min(W - 2, sx | 0)), t = sx - x0, j = base * W + x0, d = hem(x) - y, shade = 1 - .22 * step(1060, 1330, y);
      a[i] = (a0[j] * (1 - t) + a0[j + 1] * t) * Math.min(1, Math.max(0, d)); const edge = d < 30 ? Math.min(1, 30 - d) : 0, fold = .82 + .18 * Math.sin((sx - cx) * .035), pearl = [236, 226, 208]; for (let q = 0; q < 3; ++q) c[i * 3 + q] = mix((c0[j * 3 + q] * (1 - t) + c0[(j + 1) * 3 + q] * t) * shade, pearl[q] * fold * (.72 + .28 * Math.sin(Math.min(1, d / 30) * Math.PI)), edge); }
    crop('skirt', c, a); }
  {  const [c, a] = part('torso', ['collar', 'bat', 'armL', 'ribbon', 'pipeL', 'pipeR', 'armR', 'face', 'lockL', 'lockR'], '420,400 640,400 690,455 730,490 762,560 790,640 796,690 776,750 760,795 780,849 723,919 614,996 540,960 471,929 400,902 334,877 230,838 262,780 300,700 296,640 308,560 310,500 385,430');
    dye(c, null); const chest = mask('384,380 650,380 672,460 700,520 716,566 650,598 585,607 520,599 446,574 420,520 396,466', 1), seen = mask('396,425 425,462 455,484 540,500 620,479 645,450 656,476 658,500 630,520 600,528 540,530 508,528 478,530 440,500 410,466', 1, -3), k = new Float32Array(N), skin = new Float32Array(N * 3), f = mask(P.face, .8, 3), body = new Float32Array(N);
    const over = ['belt', 'collar', 'bat', 'armL', 'ribbon', 'pipeL', 'pipeR', 'armR'].map((o) => mask(P[o], .8, 5)), own = mask(P.torso, .7, -2), wide = mask('384,380 650,380 672,460 700,520 716,566 650,598 585,607 520,599 446,574 420,520 396,466', 1, 5);
    for (let i = 0; i < N; ++i) { k[i] = seen[i] * (1 - f[i]) > .98 ? 1 : 0; let b = own[i] * (1 - wide[i]); for (const m of over) b *= 1 - m[i]; body[i] = b > .98 ? 1 : 0; for (let q = 0; q < 3; ++q) skin[i * 3 + q] = src[i * 4 + q]; }
    const cloth = new Float32Array(N * 3); for (let i = 0; i < N * 3; ++i) cloth[i] = src[((i / 3) | 0) * 4 + i % 3]; dye(cloth, null); complete(cloth, body, W, H); complete(skin, k, W, H);
    for (let i = 0; i < N; ++i) for (let q = 0; q < 3; ++q) c[i * 3 + q] = mix(cloth[i * 3 + q], skin[i * 3 + q] * (1 - .12 * step(560, 600, i / W)), chest[i]);
    layer(c, null, (g) => { g.lineJoin = 'miter'; for (const [color, w, dy] of [['#8a7c68', 40, 0], ['#dfd3bd', 36, 0], ['#f8f1e2', 7, -9]]) { g.strokeStyle = color; g.lineWidth = w; g.beginPath(); [[205, 806], [334, 857], [614, 967], [723, 899], [800, 805]].forEach(([x, y], i) => g[i ? 'lineTo' : 'moveTo'](x + OX, y + dy)); g.stroke(); } });
    crop('torso', c, a); }
  const puff = (c, a, shape, x, y, r, tilt) => layer(c, null, (g) => { trace(g, shape); g.save(); g.clip(); const s = g.createRadialGradient(x + OX - r * .25, y - r * .35, r * .1, x + OX, y, r * 1.15); s.addColorStop(0, '#fbf8f0'); s.addColorStop(.45, '#dfe6e6'); s.addColorStop(.8, '#a9bcc6'); s.addColorStop(1, '#6d86a0'); g.fillStyle = s; g.fillRect(0, 0, W, H);
    g.filter = 'blur(7px)'; g.lineCap = 'round'; for (const k of [-.55, -.1, .4]) { g.strokeStyle = '#7e97ac88'; g.lineWidth = 9; g.beginPath(); g.moveTo(x + OX + tilt * r * .5 + k * r * .4, y - r * .8); g.quadraticCurveTo(x + OX + k * r * 1.5, y, x + OX + k * r * 1.1 - tilt * r * .1, y + r * .75); g.stroke(); } g.restore(); });
  {  const [c, a] = part('armL', [], '232,456 270,470 335,520 338,600 298,650 285,640'); dye(c, mask(P.handL, .8, 1)); puff(c, a, P.puffL.replace('302,613 312,567 310,523 260,483 230,458', '320,630 340,600 336,520 275,468 232,452'), 165, 545, 150, 1); crop('arm_left', c, a);
    // The other hand is cut off by the picture's edge, so this one is used again.
    const m = mask(P.handL, .7, -3), h = make(), im = h.createImageData(W, H); for (let i = 0; i < N; ++i) { for (let q = 0; q < 3; ++q) im.data[i * 4 + q] = src[i * 4 + q]; im.data[i * 4 + 3] = m[i] * 255; } h.putImageData(im, 0, 0);
    const o = make(); o.imageSmoothingQuality = 'high'; o.translate(960 + OX, 785); o.rotate(.30); o.scale(.84, .84); o.translate(-(205 + OX), -742); o.drawImage(h.canvas, 0, 0); const d = o.getImageData(0, 0, W, H).data, r = new Float32Array(N * 3), al = new Float32Array(N); for (let i = 0; i < N; ++i) { for (let q = 0; q < 3; ++q) r[i * 3 + q] = d[i * 4 + q]; al[i] = d[i * 4 + 3] / 255; } crop('hand_right', r, al); }
  {  const [c, a] = part('armR', ['ribbon'], '700,505 789,484 800,560 790,640 740,600 715,560'); const skin = mask('943,792 960,776 978,763 1010,740 1010,850 926,830 934,816', 1); dye(c, null);
    for (let i = 0; i < N; ++i) a[i] *= 1 - skin[i]; puff(c, a, P.puffR.replace('795,666 786,631 767,598 749,556 771,523 784,495', '790,668 760,630 725,580 700,520 740,490 784,484'), 850, 580, 125, -1); crop('arm_right', c, a); }
  {  const [c, a] = part('collar', ['bat'], ''); dye(c, null); layer(c, a, (g) => { for (const [color, w] of [['#8e7f6a', 24], ['#e9dfcc', 20], ['#fffaf0', 6]]) { g.strokeStyle = color; g.lineWidth = w; g.beginPath(); g.moveTo(446 + OX, 575); g.quadraticCurveTo(585 + OX, 650, 714 + OX, 562); g.stroke(); } }); crop('collar', c, a); }
  const blank = () => [new Float32Array(N * 3), new Float32Array(N)];
  const jewel = (g, x, y, rx, ry) => { const s = g.createRadialGradient(x - rx * .3, y - ry * .4, 1, x, y, rx * 1.2); s.addColorStop(0, '#d6fff6'); s.addColorStop(.4, '#25b7ad'); s.addColorStop(1, '#06514f'); g.fillStyle = s; g.beginPath(); g.ellipse(x, y, rx, ry, 0, 0, 7); g.fill(); g.fillStyle = '#ffffffd0'; g.beginPath(); g.ellipse(x - rx * .3, y - ry * .42, rx * .28, ry * .16, -.4, 0, 7); g.fill(); };
  const metal = (g, x0, y0, x1, y1) => { const s = g.createLinearGradient(x0, y0, x1, y1); s.addColorStop(0, '#ffffff'); s.addColorStop(.35, '#e6e3da'); s.addColorStop(.55, '#b7b9bc'); s.addColorStop(.75, '#ebe5d8'); s.addColorStop(1, '#8a8f99'); return s; };
  {  const [c, a] = blank(); layer(c, a, (g) => { const x = 585 + OX, y = 612;  // A daisy brooch.
      for (let k = 0; k < 8; ++k) { g.save(); g.translate(x, y); g.rotate(k * Math.PI / 4 + .2); g.fillStyle = metal(g, -14, -44, 14, -10); g.strokeStyle = '#70757f'; g.lineWidth = 1.6; g.beginPath(); g.ellipse(0, -28, 13.5, 20, 0, 0, 7); g.fill(); g.stroke(); g.restore(); } g.fillStyle = metal(g, x - 20, y - 20, x + 20, y + 20); g.beginPath(); g.arc(x, y, 22, 0, 7); g.fill(); g.stroke(); jewel(g, x, y, 16, 16); }); crop('brooch', c, a); }
  {  const [c, a] = part('face', ['eyeL', 'eyeR', 'browL', 'browR', 'mouth'], '392,304 398,250 440,195 560,170 640,190 655,250 652,316 640,360 420,360'); crop('face', c, a);
    for (const [name, eye, tilt] of [['lid_left', 'eyeL', 0], ['lid_right', 'eyeR', 0]]) { const m = mask(P[eye], 1.2, 3), r = c.slice(), al = m.slice(), low = name === 'lid_left' ? [458, 300, 494, 326, 529, 305] : [578, 306, 606, 334, 640, 303]; layer(r, al, (g) => { g.strokeStyle = '#3a1712'; g.lineCap = 'round'; g.lineWidth = 4.2; g.beginPath(); g.moveTo(low[0] + OX, low[1]); g.quadraticCurveTo(low[2] + OX, low[3], low[4] + OX, low[5]); g.stroke(); }); crop(name, r, al); } }
  for (const [name, own] of [['eye_left', 'eyeL'], ['eye_right', 'eyeR'], ['brow_left', 'browL'], ['brow_right', 'browR']]) { const [c, a] = part(own, [], ''), m = mask(P[own], .9, 1); crop(name, c, m); }
  {  const c = new Float32Array(N * 3); for (let i = 0; i < N; ++i) for (let q = 0; q < 3; ++q) c[i * 3 + q] = src[i * 4 + q]; crop('mouth', c, mask(P.mouth, 2.2, 4)); }
  {  const [c, a] = part('front', ['crown'], P.front); crop('hair_front', c, a); }
  {  const [c, a] = blank(); layer(c, a, (g) => {  // A low tiara: a scallop shell between pearls.
      const at = (t) => { const p = [[404, 172], [446, 96], [590, 66], [652, 142]], u = 1 - t, b = [u * u * u, 3 * u * u * t, 3 * u * t * t, t * t * t]; return [OX + b.reduce((s, v, i) => s + v * p[i][0], 0), b.reduce((s, v, i) => s + v * p[i][1], 0)]; };
      for (const [color, w] of [['#6f747e', 17], ['#dcdad3', 14], ['#ffffff', 4]]) { g.strokeStyle = color; g.lineWidth = w; g.lineCap = 'round'; g.beginPath(); for (let t = 0; t <= 1.001; t += .04) g.lineTo(...at(t)); g.stroke(); }
      for (const t of [.12, .24, .36, .68, .8, .91]) { const [x, y] = at(t), r = 9 + 7 * (1 - Math.abs(t - .52) * 2), s = g.createRadialGradient(x - r * .3, y - 8 - r * .35, 1, x, y - 8, r); s.addColorStop(0, '#fff'); s.addColorStop(.6, '#ece6de'); s.addColorStop(1, '#a3a0a6'); g.fillStyle = s; g.beginPath(); g.arc(x, y - 8, r, 0, 7); g.fill(); }
      const [x, y] = at(.52); g.save(); g.translate(x, y + 6); g.rotate(-.06); for (const k of [-2, 2, -1, 1, 0]) { g.save(); g.rotate(k * .36); g.fillStyle = metal(g, -14, -66, 14, -6); g.strokeStyle = '#70757f'; g.lineWidth = 1.8; g.beginPath(); g.moveTo(-3, 0); g.bezierCurveTo(-13, -26, -17, -66, 0, -66 + Math.abs(k) * 4); g.bezierCurveTo(17, -66, 13, -26, 3, 0); g.closePath(); g.fill(); g.stroke(); g.restore(); } jewel(g, 0, -10, 12, 11); g.restore(); }); crop('crown', c, a); }
}
