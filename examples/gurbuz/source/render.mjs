// Renders scene.glsl on the GPU through headless Chrome.
//   node render.mjs out.png [width height] [center x, center y, units high] [samples per side]
import { execFileSync } from 'node:child_process';
import { readFileSync, writeFileSync, mkdtempSync, rmSync } from 'node:fs';
import { tmpdir } from 'node:os';
import { join } from 'node:path';

const [out, w = 700, h = 860, x = 0, y = 1.98, high = 4.5, samples = 1] = process.argv.slice(2).map((v, i) => (i ? +v : v));
const chrome = '/Applications/Google Chrome.app/Contents/MacOS/Google Chrome';
const vertex = '#version 300 es\nvoid main() { vec2 p = vec2(gl_VertexID & 1, gl_VertexID >> 1) * 4. - 1.; gl_Position = vec4(p, 0, 1); }';
const temp = mkdtempSync(join(tmpdir(), 'gurbuz-'));
try {
  const page = join(temp, 'page.html');
  writeFileSync(page, `<!doctype html><meta charset="utf-8"><pre id="log"></pre><script>
    const log = (s) => { document.getElementById('log').textContent += s; };
    try {
      const [w, h, n] = [${w}, ${h}, ${samples}], TILE = 256;
      const canvas = Object.assign(document.createElement('canvas'), { width: TILE * n, height: TILE * n });
      const gl = canvas.getContext('webgl2', { preserveDrawingBuffer: true, antialias: false });
      const program = gl.createProgram();
      for (const [type, source] of ${JSON.stringify([['VERTEX_SHADER', vertex], ['FRAGMENT_SHADER', readFileSync(new URL('scene.glsl', import.meta.url), 'utf8').replace('out vec4 color;', 'uniform vec2 uTile;\nout vec4 color;').replace('gl_FragCoord.xy - uSize', 'gl_FragCoord.xy + uTile - uSize')]])}) {
        const shader = gl.createShader(gl[type]); gl.shaderSource(shader, source); gl.compileShader(shader);
        if (!gl.getShaderParameter(shader, gl.COMPILE_STATUS)) throw new Error(gl.getShaderInfoLog(shader));
        gl.attachShader(program, shader);
      }
      gl.linkProgram(program); if (!gl.getProgramParameter(program, gl.LINK_STATUS)) throw new Error(gl.getProgramInfoLog(program));
      gl.useProgram(program); gl.viewport(0, 0, TILE * n, TILE * n);
      const at = (name) => gl.getUniformLocation(program, name);
      gl.uniform2f(at('uSize'), w * n, h * n); gl.uniform4f(at('uView'), ${x}, ${y}, ${high}, 0);
      const image = Object.assign(document.createElement('canvas'), { width: w, height: h }), two = image.getContext('2d');
      two.imageSmoothingQuality = 'high';
      const pixel = new Uint8Array(4);
      for (let ty = 0; ty < h; ty += TILE) for (let tx = 0; tx < w; tx += TILE) {
        gl.uniform2f(at('uTile'), tx * n, (h - ty - TILE) * n); gl.drawArrays(gl.TRIANGLES, 0, 3);
        gl.readPixels(0, 0, 1, 1, gl.RGBA, gl.UNSIGNED_BYTE, pixel);
        two.drawImage(canvas, tx, ty, TILE, TILE);
      }
      log('PNG ' + image.toDataURL('image/png').split(',')[1]);
    } catch (e) { log('ERROR ' + e.message); }</script>`);
  const dom = execFileSync(chrome, ['--headless=new', '--use-angle=metal', '--no-first-run', `--user-data-dir=${join(temp, 'profile')}`, '--dump-dom', `file://${page}`],
    { maxBuffer: 1 << 29, stdio: ['ignore', 'pipe', 'ignore'], timeout: 110000 }).toString();
  const png = dom.match(/PNG ([A-Za-z0-9+/=]+)/);
  if (!png) throw new Error(dom.match(/ERROR [^<]*/)?.[0] ?? 'nothing was drawn');
  writeFileSync(out, Buffer.from(png[1], 'base64'));
} finally {
  rmSync(temp, { recursive: true, force: true });
}
