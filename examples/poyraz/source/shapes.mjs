// Shared by the drawing and the rig, so meshes fit the artwork exactly. Y points up.
export const EYE = { rx: 23, ry: 28 };
export const EYE_X = 36, EYE_Y = 280, MOUTH_Y = 229, BROW_Y = 319, CHEEK = [60, 243];
export const MOUTH = { w: 30, c: 6, t: 2, b: -30, round: 0 };
// Every image: the rectangle of the scene it covers, [left, bottom, right, top]. Face parts,
// effects and open hands are drawn around their own origin.
export const RECT = {
  cape: [-150, 14, 150, 214], hair_back: [-122, 214, 122, 400], lock: [44, 340, 200, 446], lock_small: [-146, 296, -76, 376],
  leg: [8, 14, 62, 104], boot: [4, -8, 82, 58], coat: [-106, 50, 106, 210], sleeve: [52, 84, 146, 208],
  hand: [94, 54, 150, 118], hand_open: [84, 36, 164, 118], mantle: [-118, 134, 118, 220],
  head: [-114, 192, 114, 386], hair: [-122, 272, 124, 426], crown: [-86, 372, 92, 482],
  eye: [-29, -34, 29, 34], pupil: [-21, -24, 21, 24], lid: [-30, -38, 30, 38], lower_lid: [-30, -38, 30, 38], lash: [-30, -6, 30, 6], lower_lash: [-30, -6, 30, 6],
  brow: [-26, -14, 26, 16], cheek: [-24, -17, 24, 17], nose: [-18, -14, 18, 16], mouth: [-40, -40, 40, 20],
  tear: [-10, -14, 10, 16], star: [-20, -20, 20, 20], zed: [-14, -14, 14, 14], mark: [-14, -26, 14, 26],
};
