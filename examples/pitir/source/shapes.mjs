// Shared by the drawing and the rig, so meshes fit the artwork exactly. Y points up.
export const EYE = { rx: 28, ry: 34 };
export const EYE_X = 41, EYE_Y = 238, MOUTH_Y = 190;
export const MOUTH = { w: 30, c: 6, t: 2, b: -30, round: 0 };
export const mouthY = (m, mid, s) => {
  const q = Math.max(0, 1 - Math.min(1, s * s));
  return m.c + (mid - m.c) * ((1 - (m.round ?? 0)) * q + (m.round ?? 0) * Math.sqrt(q));
};
// Every image: the rectangle of the scene it covers, [left, bottom, right, top].
export const RECT = {
  tail: [70, 10, 236, 172], ear: [44, 128, 214, 346], foot: [4, -12, 110, 52],
  body: [-146, 0, 146, 334], arm: [74, 62, 178, 196], stem: [-14, 304, 22, 362],
  leaf_big: [-4, 338, 78, 402], leaf_small: [-58, 338, 12, 392],
  eye: [-34, -40, 34, 40], pupil: [-24, -28, 24, 28], lid: [-34, -42, 34, 42], lower_lid: [-34, -42, 34, 42],
  lash: [-34, -6, 34, 6],
  brow: [-22, -10, 22, 12], cheek: [-24, -17, 24, 17], mouth: [-40, -40, 40, 20],
  tear: [-10, -14, 10, 16], star: [-20, -20, 20, 20], zed: [-14, -14, 14, 14], mark: [-14, -26, 14, 26],
};
