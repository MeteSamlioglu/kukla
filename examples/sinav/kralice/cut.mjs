// Cuts kaynak.png, a picture that Mete supplied, into parts for the test character.
//   node cut.mjs        writes images/*.png and parts.json. The work is in work.js.
import { execFileSync } from 'node:child_process';
import { readFileSync, writeFileSync, mkdtempSync, rmSync } from 'node:fs';
import { tmpdir } from 'node:os';
import { join } from 'node:path';
const here = (name) => new URL(name, import.meta.url), temp = mkdtempSync(join(tmpdir(), 'cut-'));
try {
  const page = join(temp, 'page.html');
  writeFileSync(page, `<!doctype html><body><img id="picture" src="data:image/png;base64,${readFileSync(here('kaynak.png')).toString('base64')}"><script>
    const print = (...a) => { const p = document.createElement('pre'); p.textContent = a.join(' '); document.body.append(p); };
    addEventListener('load', () => { const picture = document.getElementById('picture'); picture.remove(); try { (${readFileSync(here('work.js'), 'utf8').replace(/^(\/\/.*\n)+/, '')})(picture, print); print('DONE'); } catch (e) { print('ERROR', e.stack); } });</script>`);
  const dom = execFileSync('/Applications/Google Chrome.app/Contents/MacOS/Google Chrome', ['--headless=new', '--disable-gpu', '--no-first-run', `--user-data-dir=${join(temp, 'p')}`, '--dump-dom', `file://${page}`], { maxBuffer: 1 << 29, stdio: ['ignore', 'pipe', 'ignore'], timeout: 110000 }).toString();
  if (!dom.includes('<pre>DONE')) throw new Error(dom.match(/<pre>ERROR[^<]*/)?.[0] ?? 'did not finish');
  const parts = {};
  for (const [, name, x, y, w, h, data] of dom.matchAll(/<pre>(\w+) (\d+) (\d+) (\d+) (\d+) ([A-Za-z0-9+/=]+)</g)) { parts[name] = { x: +x, y: +y, width: +w, height: +h }; writeFileSync(here(`images/${name}.png`), Buffer.from(data, 'base64')); }
  writeFileSync(here('parts.json'), JSON.stringify(parts, null, 1) + '\n'); console.log(Object.keys(parts).join(' '));
} finally { rmSync(temp, { recursive: true, force: true }); }
