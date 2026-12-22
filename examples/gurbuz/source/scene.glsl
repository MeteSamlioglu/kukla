#version 300 es
// Kral Gürbüz, an original character made for Kukla, modelled as signed distance shapes.
// Y points up, Z towards the viewer; he is about 3.8 units tall.
precision highp float;
uniform vec2 uSize;      // Whole image, in pixels.
uniform vec4 uView;      // Center x, center y, height in units, 1 for a transparent background.
out vec4 color;

const float SKIN = 1., HAIR = 2., CLOTH = 3., NAVY = 4., GOLD = 5., FUR = 6., LEATHER = 7., EYE = 8., MOUTH = 9., TEETH = 10., LIP = 11., GEM = 12., FLOOR = 13., BROW = 14., STACHE = 15.;

float hash(vec3 p) { p = fract(p * .3183099 + .1); p *= 17.; return fract(p.x * p.y * p.z * (p.x + p.y + p.z)); }
float noise(vec3 x) {
  vec3 i = floor(x), f = fract(x); f = f * f * (3. - 2. * f);
  return mix(mix(mix(hash(i), hash(i + vec3(1,0,0)), f.x), mix(hash(i + vec3(0,1,0)), hash(i + vec3(1,1,0)), f.x), f.y),
             mix(mix(hash(i + vec3(0,0,1)), hash(i + vec3(1,0,1)), f.x), mix(hash(i + vec3(0,1,1)), hash(i + vec3(1,1,1)), f.x), f.y), f.z);
}
float smin(float a, float b, float k) { float h = max(k - abs(a - b), 0.) / k; return min(a, b) - h * h * k * .25; }
float smax(float a, float b, float k) { return -smin(-a, -b, k); }
mat2 rot(float a) { float c = cos(a), s = sin(a); return mat2(c, s, -s, c); }
float ell(vec3 p, vec3 r) { float k0 = length(p / r), k1 = length(p / (r * r)); return k0 < 1e-4 ? -min(r.x, min(r.y, r.z)) : k0 * (k0 - 1.) / k1; }
float cap(vec3 p, vec3 a, vec3 b, float ra, float rb) { vec3 pa = p - a, ba = b - a; float h = clamp(dot(pa, ba) / dot(ba, ba), 0., 1.); return length(pa - ba * h) - mix(ra, rb, h); }
float ring(vec3 p, vec2 r, float t) { float k = length(p.xz / r); return length(vec2((k - 1.) * min(r.x, r.y), p.y)) - t; }
void add(inout vec2 m, float d, float id) { if (d < m.x) m = vec2(d, id); }

vec3 headSpace(vec3 p) { p -= vec3(0, 2.4, 0); p.xy *= rot(.07); p.xz *= rot(-.1); return p + vec3(0, 2.4, 0); }
float strands(vec3 p, float k) { float s = p.x * k + sin(p.y * 6. + p.x * 3.) * 1.9 + p.z * k * .35; return sin(s) * .5 + sin(s * 2.17 + 1.3 + sin(p.y * 4.)) * .3 + sin(s * 5.3 + p.y * 5.) * .2; }
float furry(vec3 p) { p += .035 * vec3(noise(p * 9.), 0., noise(p * 9. + 5.)); return noise(p * vec3(13, 8, 13)) * .42 + noise(p * vec3(44, 15, 44)) * .36 + noise(p * vec3(95, 32, 95)) * .22; }

// One hand: palm at the origin, fingers along +Y, thumb towards -X. curl 0 is open.
float hand(vec3 p, float curl) {
  p /= 1.16;
  float d = ell(p - vec3(0, .02, 0), vec3(.205, .21, .13));
  for (int i = 0; i < 4; ++i) {
    float f = float(i) - 1.5, len = .27 - abs(f + .3) * .03;
    vec3 a = vec3(f * .105, .16 - abs(f) * .018, 0), way = normalize(vec3(f * .16 * (1. - curl), 1. - curl * .75, curl * 1.1));
    vec3 b = a + way * len * .62, tip = b + normalize(vec3(f * .1 * (1. - curl), 1. - curl * 1.9, curl * .5 + .12)) * len * .75;
    d = smin(d, smin(cap(p, a, b, .072, .068), cap(p, b, tip, .068, .058), .02), .035);
  }
  return smin(d, smin(cap(p, vec3(-.12, -.06, .04), vec3(-.27, .06, .08 + curl * .1), .085, .072), cap(p, vec3(-.27, .06, .08 + curl * .1), vec3(-.32 + curl * .16, .22 - curl * .04, .1 + curl * .14), .072, .058), .03), .07) * 1.16;
}

float bodyShape(vec3 p) {
  float d = ell(p - vec3(0, 1.5, .02), vec3(1.0, .98, .86));
  float r = mix(1.06, .86, smoothstep(.4, 1.5, p.y)) + .022 * sin(atan(p.x, p.z) * 14.) * smoothstep(1.15, .45, p.y);
  float skirt = max((length(p.xz * vec2(1, 1.16)) - r) * .8, abs(p.y - .86) - .46) - .03;
  return smin(d, skirt, .22);
}

float browLines(vec3 s) { float k = s.y + (s.x - .29) * (s.x - .29) * 2.6; return sin(k * 120. + s.x * 26.) * .65 + sin(k * 210. + s.x * 40.) * .35; }
float stacheLines(vec3 s) { float k = s.y - (s.x - .22) * (s.x - .22) * 1.05; return sin(k * 84.) * .65 + sin(k * 190. + 1.) * .35; }
vec2 headMap(vec3 q) {
  vec3 p = headSpace(q), s = vec3(abs(p.x), p.yz);
  vec2 m = vec2(1e3, 0);
  float skin = ell(p - vec3(0, 2.9, .08), vec3(.64, .64, .58));
  skin = smin(skin, ell(p - vec3(0, 2.68, .16), vec3(.66, .4, .5)), .2);
  skin = smin(skin, ell(s - vec3(.38, 2.785, .5), vec3(.24, .185, .2)), .1);         // Cheeks
  skin = smin(skin, ell(s - vec3(.24, 3.18, .47), vec3(.2, .08, .14)), .16);          // Brow ridge
  skin = smax(skin, -length(s - vec3(.255, 2.985, .64)) + .135, .09);                 // Eye sockets
  skin = smin(skin, cap(p, vec3(0, 3.03, .6), vec3(0, 2.86, .74), .07, .12), .1);    // Nose
  skin = smin(skin, ell(p - vec3(0, 2.81, .8), vec3(.17, .145, .16)), .05);
  skin = smin(skin, ell(s - vec3(.135, 2.785, .72), vec3(.09, .08, .1)), .04);
  float ear = ell(s - vec3(.69, 2.86, .06), vec3(.1, .18, .12));
  skin = smin(skin, smax(ear, -ell(s - vec3(.75, 2.87, .13), vec3(.06, .11, .06)), .04), .04);
  float lid = length(s - vec3(.25, 2.985, .5)) - .176;
  vec3 e = s - vec3(.25, 2.985, .5);
  float upper = max(lid, -(e.y - .112 + e.x * e.x * 1.9)), lower = max(lid, e.y + .068 - e.x * e.x * .9);
  skin = smin(skin, min(upper, lower), .025);
  add(m, skin, SKIN);
  add(m, length(e) - .16, EYE);

  float st = strands(p, 34.);
  // Beard: a broad mass that gathers into one thick braid.
  float beard = ell(p - vec3(0, 2.4, .42), vec3(.6, .46, .4));
  beard = smin(beard, ell(s - vec3(.55, 2.62, .16), vec3(.17, .4, .3)), .16);
  beard = smin(beard, ell(p - vec3(-.02, 2.09, .7), vec3(.36, .3, .27)), .2);
  beard = smax(beard, -ell(vec3(p.x, p.y - s.x * s.x * 1.5, p.z) - vec3(0, 2.51, .88), vec3(.29, .14, .26)), .05);
  beard += st * .016;
  float hair = smin(ell(s - vec3(.56, 3.0, -.12), vec3(.2, .4, .42)), ell(p - vec3(0, 2.86, -.26), vec3(.64, .56, .42)), .1) + strands(p.yxz * vec3(.7, 1, 1), 26.) * .014;
  float brow = smin(cap(s, vec3(.12, 3.262, .665), vec3(.29, 3.325, .635), .052, .068), cap(s, vec3(.29, 3.325, .635), vec3(.5, 3.215, .5), .068, .026), .06);
  brow += browLines(s) * .0065;
  // Moustache, swept out and curled up.
  float mus = smin(cap(s, vec3(.05, 2.685, .84), vec3(.27, 2.63, .81), .08, .098), cap(s, vec3(.27, 2.63, .81), vec3(.5, 2.68, .67), .098, .066), .07);
  mus = smin(mus, cap(s, vec3(.5, 2.68, .67), vec3(.67, 2.83, .56), .066, .04), .06);
  mus = smin(mus, cap(s, vec3(.67, 2.83, .56), vec3(.6, 2.94, .6), .04, .02), .03);
  mus += stacheLines(s) * .0075;
  add(m, min(beard, hair) * .8, HAIR); add(m, brow * .8, BROW); add(m, mus * .8, STACHE);
  add(m, ell(vec3(p.x, p.y - s.x * s.x * 1.5, p.z) - vec3(0, 2.5, .66), vec3(.3, .16, .15)), MOUTH);
  add(m, ell(vec3(p.x, p.y - s.x * s.x * 1.2, p.z) - vec3(0, 2.575, .745), vec3(.235, .06, .1)), TEETH);
  add(m, ell(p - vec3(0, 2.425, .75), vec3(.15, .06, .1)), LIP + .5);
  add(m, cap(vec3(s.x, p.y - s.x * s.x * 1.6, p.z), vec3(0, 2.385, .81), vec3(.19, 2.385, .775), .042, .026), LIP);

  // Crown: a wide low band of eight rounded shields.
  vec3 c = p - vec3(0, 3.6, .0); c.yz *= rot(.1); c.xy *= rot(-.05);
  float a = atan(c.x, c.z), seg = 6.2831853 / 8., ar = mod(a + seg * .5, seg) - seg * .5;
  float rad = length(c.xz * vec2(1, 1.08)), wide = .66 + (c.y + .15) * .28;
  float top = .06 + .115 * sqrt(max(0., 1. - pow(ar / (seg * .5), 2.)));
  float band = smax(abs(rad - wide) - .028, max(c.y - top, -c.y - .17), .03);
  float rope = ring(c + vec3(0, .15, 0), vec2(.665, .665 / 1.08), .046 + .009 * sin(a * 56. + c.y * 60.));
  float rim = length(vec2(rad - wide, c.y - top)) - .03;
  vec3 g = vec3(ar * wide, c.y - .02, rad - wide - .028);
  float boss = length(vec2(length(g.xy) - .092, g.z)) - .02;
  add(m, min(min(band, rope), min(rim, boss)) * .7, GOLD);
  add(m, ell(g, vec3(.088, .088, .05)) * .8, GEM);
  float puff = ell(c - vec3(0, .02, 0), vec3(.6, .25, .56)) + .02 * sin(a * 12.) * smoothstep(.1, .4, rad);
  add(m, puff * .8, NAVY);
  return m;
}

vec2 armMap(vec3 p) {
  vec2 m = vec2(1e3, 0);
  // Raised arm on the viewer's left.
  vec3 sh = vec3(-.78, 2.0, 0), el = vec3(-1.42, 1.72, .18), wr = vec3(-1.5, 2.24, .42);
  float folds = .022 * sin(p.y * 19. + p.x * 15. + 2. * noise(p * 5.)) * smoothstep(.62, .1, length(p - el));
  float sleeve = smin(cap(p, sh, el, .33, .29), cap(p, el, wr, .29, .27), .1) + folds;
  // Other hand rests on the hip.
  vec3 sh2 = vec3(.78, 2.0, 0), el2 = vec3(1.46, 1.5, .22), wr2 = vec3(1.08, 1.5, .8);
  sleeve = min(sleeve, smin(cap(p, sh2, el2, .33, .29), cap(p, el2, wr2, .29, .25), .1) + .022 * sin(p.y * 19. - p.x * 15. + 2. * noise(p * 5.)) * smoothstep(.62, .1, length(p - el2)));
  add(m, sleeve * .9, CLOTH);
  vec3 q = p - wr; vec3 up = normalize(wr - el); q.xy *= rot(.14); q.yz *= rot(-.3);
  float f = ring(q - vec3(0, .03, 0), vec2(.225), .125) - furry(p) * .05 + .02;
  vec3 r = p - wr2; r.xz *= rot(-.62); r.xy *= rot(1.42);
  f = min(f, ring(r - vec3(0, .02, 0), vec2(.215), .12) - furry(p) * .05 + .02);
  add(m, f * .7, FUR);
  vec3 h = q - vec3(0, .33, .02); h.x = -h.x;
  float hands = smin(hand(h * vec3(1, 1, 1), .08), cap(q, vec3(0), vec3(0, .25, 0), .15, .14), .06);
  vec3 h2 = r - vec3(0, .27, .03); h2.x = -h2.x; h2.z = -h2.z;
  hands = min(hands, smin(hand(h2, .16), cap(r, vec3(0), vec3(0, .2, 0), .15, .14), .06));
  add(m, hands, SKIN);
  // A signet ring on the raised hand.
  add(m, ring((h - vec3(.062, .285, .0)), vec2(.084), .024), GOLD);
  return m;
}

vec2 map(vec3 p) {
  vec2 m = vec2(p.y, FLOOR);
  float bh = length(p - vec3(0, 2.75, .1)) - 1.35;
  if (bh < .2) { vec2 h = headMap(p); if (h.x < m.x) m = h; } else add(m, bh, HAIR);
  float ba = min(length(p - vec3(-1.3, 2.05, .25)) - 1.1, length(p - vec3(1.05, 1.65, .4)) - 1.05);
  if (ba < .2) { vec2 h = armMap(p); if (h.x < m.x) m = h; } else add(m, ba, CLOTH);

  float body = bodyShape(p);
  float around = atan(p.x, p.z);
  // The front opens over a navy robe; gold braid follows both edges and the hem.
  float half_ = .2 + .1 * smoothstep(1.9, .4, p.y) + .06 * smoothstep(1.5, 2.2, p.y);
  float edge = abs(p.x) - half_;
  float front = step(0., p.z);
  if (front > .5 && edge < 0.) add(m, body + .02, NAVY); else add(m, body, CLOTH);
  if (front > .5) add(m, max(length(vec2(edge, body)) - .042 - .006 * sin(p.y * 90.), max(-(p.y - .4), .17 - abs(p.y - 1.2 + .06 * p.z))) * .8, GOLD);
  add(m, (length(vec2(body, p.y - .47)) - .05 - .007 * sin(around * 90.)) * .7, GOLD);
  // Sash with a round knot and two hanging ends.
  float sash = max(body - .05, abs(p.y - 1.2 + .06 * p.z) - .15) + .012 * sin((p.y + .05 * sin(around * 3.)) * 62.);
  add(m, smax(sash, body - .055, .03) * .8, NAVY);
  add(m, (length(vec2(body - .035, abs(p.y - 1.2 + .06 * p.z) - .145)) - .026) * .8, GOLD);
  vec3 k = p - vec3(-.5, 1.17, .82);
  add(m, (ell(k, vec3(.17, .16, .12)) + .012 * sin(k.x * 50. + k.y * 30.)) * .8, NAVY);
  float ends = min(cap(p, vec3(-.52, 1.1, .84), vec3(-.62, .72, .94), .06, .1), cap(p, vec3(-.46, 1.1, .86), vec3(-.42, .8, .98), .06, .095));
  add(m, (ends + .01 * sin(p.x * 70.)) * .8, NAVY);
  float tassel = min(cap(p, vec3(-.625, .7, .94), vec3(-.64, .55, .95), .07, .095), cap(p, vec3(-.42, .78, .98), vec3(-.415, .63, .99), .065, .09));
  add(m, (tassel + .01 * sin(atan(p.x + .53, p.z - .95) * 40.)) * .7, GOLD);
  // Round toggles on the robe.
  for (int i = 0; i < 2; ++i) { if (front > .5) add(m, (length(vec3(p.x, p.y - .9 + float(i) * .22, body * 1.3)) - .062) * .8, GOLD); }

  // Broad fur shawl.
  float sh = ring(p - vec3(0, 2.16 - .22 * p.z, .02), vec2(.76, .6), .2);
  sh = smin(sh, cap(vec3(abs(p.x), p.yz), vec3(.5, 2.06, .55), vec3(.37, 1.72, .83), .2, .13), .15);
  if (sh < .2) sh -= furry(p) * .085 - .035;
  add(m, sh * .7, FUR);

  // Braid of the beard, over the robe.
  vec3 b = p;
  float bb = length((b - vec3(0, 1.66, .98)) * vec3(1.5, 1, 1.4)) - .55;
  if (bb < .15) {
    float braid = 1e3;
    for (int i = 0; i < 5; ++i) {
      float t = float(i), side = mod(t, 2.) < .5 ? -1. : 1.;
      vec3 c = b - vec3(side * .06, 1.96 - t * .125, .9 + .03 * t - .012 * t * t); c.xy *= rot(side * .75);
      braid = smin(braid, ell(c, vec3(.175 - t * .012, .098, .13)) + .009 * sin(c.y * 95. + c.x * 12.), .025);
    }
    add(m, braid * .8, HAIR);
    vec3 c = b - vec3(0, 1.375, .93);
    add(m, ring(c, vec2(.085), .038) * .9, GOLD);
    float tuft = cap(b, vec3(0, 1.34, .93), vec3(0, 1.2, .95), .075, .1); tuft = smin(tuft, cap(b, vec3(0, 1.2, .95), vec3(.02, 1.07, .97), .1, .02), .05);
    add(m, (tuft + strands(b, 60.) * .012) * .8, HAIR);
  } else add(m, bb, HAIR);

  // Legs and boots.
  vec3 s = vec3(abs(p.x), p.yz);
  add(m, cap(s, vec3(.42, .55, .02), vec3(.46, .3, .04), .25, .23), NAVY);
  vec3 f = s - vec3(.5, 0, .1); f.xz *= rot(.28);
  float boot = smin(cap(f, vec3(0, .42, -.02), vec3(0, .2, 0), .24, .22), ell(f - vec3(0, .17, .2), vec3(.25, .19, .4)), .12);
  boot = smin(boot, ell(f - vec3(0, .24, .52), vec3(.13, .13, .14)), .1);
  add(m, smax(boot, -p.y + .05, .03), LEATHER);
  add(m, max(ell(f - vec3(0, .05, .18), vec3(.28, .09, .46)), -p.y), GOLD + 100.);  // Sole
  add(m, ring(f - vec3(0, .4, -.02), vec2(.25), .05), GOLD);
  return m;
}

vec3 normalAt(vec3 p, float e) {
  vec2 k = vec2(1, -1);
  return normalize(k.xyy * map(p + k.xyy * e).x + k.yyx * map(p + k.yyx * e).x + k.yxy * map(p + k.yxy * e).x + k.xxx * map(p + k.xxx * e).x);
}
float shadow(vec3 p, vec3 l, float soft) {
  float r = 1., t = .03;
  for (int i = 0; i < 44; ++i) { float h = map(p + l * t).x; r = min(r, .5 + .5 * h / (soft * t)); if (r < 0. || t > 5.) break; t += clamp(h, .02, .2); }
  r = max(r, 0.); return r * r * (3. - 2. * r);
}
float occlusion(vec3 p, vec3 n) {
  float o = 0., w = 1.;
  for (int i = 1; i <= 6; ++i) { float h = .02 + .075 * float(i); o += max(0., h - map(p + n * h).x) * w; w *= .72; }
  return clamp(1. - 1.15 * o, 0., 1.);
}
// A studio with two soft boxes, for the reflections of metal, gems and eyes.
vec3 studio(vec3 d) {
  vec3 c = mix(vec3(.16, .11, .12), vec3(.62, .68, .85), smoothstep(-.5, .9, d.y));
  c += vec3(2.6, 2.35, 2.0) * smoothstep(.12, .0, abs(d.x + .55) - .22) * smoothstep(.1, 0., abs(d.y - .45) - .36) * step(-.2, d.z);
  c += vec3(.9, 1.2, 1.9) * smoothstep(.1, 0., abs(d.x - .85) - .08) * smoothstep(.2, 0., abs(d.y - .1) - .6);
  c += vec3(.95, .80, .62) * smoothstep(.35, 1., d.z) * (.65 + .35 * sin(d.x * 9. + d.y * 5.));  // Light from the viewer's side.
  return c + vec3(.5, .25, .12) * smoothstep(0., -.8, d.y);
}
float ggx(vec3 n, vec3 v, vec3 l, float rough) {
  vec3 h = normalize(v + l); float a = rough * rough, d = dot(n, h); d = d * d * (a * a - 1.) + 1.;
  return a * a / (3.14159 * d * d) * .25 / max(.1, pow(max(dot(l, h), 0.), 2.));
}

vec3 shade(vec3 ro, vec3 rd, float t, float id) {
  vec3 p = ro + rd * t, n = normalAt(p, id == FUR ? .012 : .0016), v = -rd;
  vec3 base = vec3(.5); float rough = .6, spec = .04, metal = 0., wrap = .15, sheen = 0.; vec3 bleed = vec3(0);
  vec3 q = headSpace(p);
  if (id == SKIN) {
    base = vec3(.70, .335, .20); rough = .42; spec = .05; wrap = .42; bleed = vec3(.55, .1, .05); sheen = .12;
    float red = smoothstep(.3, .05, length(vec3(abs(q.x), q.yz) - vec3(.4, 2.77, .62))) + smoothstep(.24, .08, length(q - vec3(0, 2.8, .88))) * .9;
    base = mix(base, vec3(.74, .13, .09), clamp(red, 0., 1.) * .6);
    vec3 w = vec3(abs(q.x), q.yz) - vec3(.47, 2.97, .5); float an = atan(w.y, w.x);
    base *= 1. - .22 * smoothstep(.55, 1., cos(an * 9.)) * smoothstep(.13, .07, length(w.xy)) * step(0., w.x) * step(abs(an), .8);
    base *= .97 + .06 * noise(p * 60.);
  } else if (id == HAIR || id == BROW || id == STACHE) {
    vec3 a = vec3(abs(q.x), q.yz);
    float s = id == BROW ? browLines(a) : id == STACHE ? stacheLines(a) : strands(q, 34.);
    base = mix(vec3(.20, .026, .008), vec3(.56, .125, .024), .55 + .45 * s); rough = .46; spec = .055; wrap = .3; bleed = vec3(.3, .06, .01);
    float grey = id == BROW ? .3 : id == STACHE ? .12 : clamp(smoothstep(.44, .62, abs(q.x)) * smoothstep(2.5, 2.8, q.y) * smoothstep(.5, .3, q.z) * .5 + .4 * smoothstep(.62, .8, noise(vec3(q.x * 17., q.y * 1.6, 2.))) * step(q.y, 2.6), 0., .8);
    base = mix(base, vec3(.34, .27, .25) * (.6 + .5 * s), grey); sheen = .3;
  } else if (id == CLOTH) {
    base = vec3(.215, .007, .026); rough = .62; sheen = 1.1; wrap = .22; bleed = vec3(.12, 0., .01);
    // Woven sprigs, tone on tone, laid around the body.
    vec2 u = vec2(atan(p.x, p.z) * 2.9, p.y * 2.9); u.x += .5 * mod(floor(u.y), 2.); vec2 g = fract(u) - .5; float an = atan(g.x, g.y);
    float sprig = smoothstep(.03, -.01, length(g) - .17 - .1 * cos(an * 5.)) - smoothstep(.02, -.01, length(g) - .06);
    if (abs(p.x) < 1.02) { base = mix(base, vec3(.46, .055, .05), sprig * .7); rough = mix(rough, .38, sprig); }
    n = normalize(n + .05 * vec3(sin(p.y * 420.), sin(p.x * 420.), 0.));
  } else if (id == NAVY) {
    base = vec3(.012, .026, .12); rough = .45; sheen = .65; wrap = .2; spec = .06;
  } else if (id == GOLD) {
    base = vec3(1., .66, .25); rough = .27; metal = 1.;
    vec3 w = p * 17.; n = normalize(n + .16 * (vec3(noise(w), noise(w + 31.), noise(w + 67.)) * 2. - 1.));
  } else if (id == FUR) {
    float f = furry(p); base = mix(vec3(.30, .19, .12), vec3(.80, .68, .54), smoothstep(.28, .62, f)); rough = .9; wrap = .65; sheen = .5; bleed = vec3(.12, .09, .06);
  } else if (id == LEATHER) {
    base = vec3(.17, .065, .03) * (.85 + .3 * noise(p * 22.)); rough = .3; spec = .06; sheen = .1;
  } else if (id == EYE) {
    vec3 e = vec3(abs(q.x), q.yz) - vec3(.25, 2.985, .5); vec3 d = normalize(vec3(q.x > 0. ? e.x : -e.x, e.yz));
    float r = length(d.xy - vec2(-.02, .0)); base = vec3(.93, .91, .89) * mix(vec3(1.), vec3(1., .8, .76), smoothstep(.55, .95, r));
    float sp = noise(vec3(atan(d.x, d.y) * 7., r * 9., 1.));
    vec3 iris = mix(vec3(.10, .32, .30), vec3(.40, .78, .60), smoothstep(.1, -.45, d.y) * .8 + .3 * sp);
    iris *= mix(.35, 1., smoothstep(.625, .52, r)); base = mix(base, iris, smoothstep(.64, .61, r)); base = mix(base, vec3(.008), smoothstep(.33, .30, r)); rough = .06; spec = .05;
  } else if (id == MOUTH) { base = vec3(.16, .015, .02); rough = .4;
  } else if (id == TEETH) { base = vec3(.95, .91, .84); rough = .2; spec = .05; wrap = .3;
  } else if (id == LIP + .5) { base = vec3(.80, .22, .22); rough = .25; wrap = .4; bleed = vec3(.4, .05, .05);
  } else if (id == LIP) { base = vec3(.72, .2, .18); rough = .3; wrap = .4; bleed = vec3(.4, .05, .05);
  } else if (id == GEM) { base = vec3(.02, .22, .55); rough = .08; spec = .08;
  } else if (id == FLOOR) { base = vec3(.62, .52, .50); rough = .9;
  } else { base = vec3(.07, .03, .02); rough = .6; }

  float ao = occlusion(p, n), fres = pow(1. - max(dot(n, v), 0.), 5.);
  vec3 key = normalize(vec3(-.55, .75, .72)), fill = normalize(vec3(.8, .25, .6)), back = normalize(vec3(.75, .5, -.75)), back2 = normalize(vec3(-.85, .3, -.6));
  float sh = shadow(p + n * .01, key, .13);
  float nl = dot(n, key), lit = clamp((nl + wrap) / (1. + wrap), 0., 1.) * mix(sh, 1., wrap * .25);
  vec3 F0 = mix(vec3(spec), base, metal), kd = base * (1. - metal);
  vec3 c = kd * vec3(3.0, 2.72, 2.4) * lit;
  c += bleed * lit * (1. - lit) * 1.6 * (.4 + .6 * sh);
  c += kd * vec3(.42, .52, .85) * clamp(dot(n, fill) * .6 + .4, 0., 1.) * ao;
  c += kd * mix(vec3(.34, .20, .17), vec3(.55, .60, .74), n.y * .5 + .5) * ao * ao;
  float rim = clamp(dot(n, back), 0., 1.), rim2 = clamp(dot(n, back2), 0., 1.), edge = pow(1. - max(dot(n, v), 0.), 2.);
  c += (kd + .1) * (vec3(1.5, 1.7, 2.6) * rim + vec3(2.0, 1.4, .9) * rim2) * edge * 1.7 * ao * (1. - metal);
  c += (F0 + (1. - F0) * fres * (1. - rough)) * ggx(n, v, key, rough) * vec3(3., 2.75, 2.4) * max(nl, 0.) * sh;
  vec3 R = reflect(rd, n);
  c += (F0 + (1. - F0) * fres) * studio(R) * mix(1., .25, rough) * (metal > .5 ? 1.15 : (1. - rough) * 1.) * mix(ao, 1., .25);
  c += sheen * base * pow(1. - max(dot(n, v), 0.), 2.5) * vec3(1.6, 1.5, 1.6) * ao * (.35 + .65 * lit);
  if (id == GEM) c += vec3(.05, .55, 1.) * pow(clamp(dot(n, -key) * .5 + .6, 0., 1.), 3.) * .9;
  if (id == EYE) {  // Shadow of the lid, then crisp catch lights.
    vec3 e = vec3(abs(q.x), q.yz) - vec3(.25, 2.985, .5); c *= mix(.45, 1., smoothstep(.075, -.01, e.y));
    vec3 d = normalize(vec3(q.x > 0. ? e.x : -e.x, e.yz));
    c += vec3(1.5) * smoothstep(.15, .12, length(d.xy - vec2(-.22, .2))) + vec3(.6) * smoothstep(.075, .05, length(d.xy - vec2(.2, -.22)));
  }
  return c;
}

vec3 backdrop(vec2 u) { return mix(vec3(.30, .42, .60), vec3(.90, .72, .58), smoothstep(.75, -.6, u.y)) * (1.06 - .34 * dot(u, u)); }
void main() {
  vec2 u = (gl_FragCoord.xy - uSize * .5) / uSize.y;
  vec2 at = u * uView.z + uView.xy;
  // A long lens from slightly above the belly.
  vec3 ro = vec3(0, 2.15, 13.), target = vec3(at, 0.), rd = normalize(target - ro);
  float t = 10.8; vec2 h = vec2(0); bool hit = false;
  for (int i = 0; i < 170; ++i) { h = map(ro + rd * t); if (h.x < .0006 * t * .12) { hit = true; break; } t += h.x * .85; if (t > 19.) break; }
  vec3 c = backdrop(u);
  if (hit && h.y != FLOOR) c = shade(ro, rd, t, h.y);
  else if (hit) {
    vec3 p = ro + rd * t; float far = smoothstep(4.2, 1.2, length(p.xz * vec2(1., .8)));
    float s = shadow(p + vec3(0, .01, 0), normalize(vec3(-.55, .75, .72)), .22), o = occlusion(p, vec3(0, 1, 0));
    float contact = smoothstep(0., .5, map(p + vec3(0, .12, 0)).x);
    c *= mix(1., mix(.42, 1., s) * mix(.35, 1., o) , far);
  }
  c *= hit && h.y != FLOOR ? .46 : .62;
  c = c * (2.51 * c + .03) / (c * (2.43 * c + .59) + .14);  // Filmic curve.
  c = pow(clamp(c, 0., 1.), vec3(1. / 2.2));
  c = mix(vec3(dot(c, vec3(.3, .59, .11))), c, 1.1);
  color = vec4(clamp(c, 0., 1.), 1);
}
