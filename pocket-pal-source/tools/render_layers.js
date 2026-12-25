// Draws every layer of every picture in characters/ as its own transparent PNG.
// usage: node render_layers.js <characters dir> <out dir>   (needs playwright-core and Chromium)
const fs = require('fs'), path = require('path');
const { chromium } = require(process.env.PLAYWRIGHT || 'playwright-core');
(async () => {
  const [src, out] = process.argv.slice(2);
  const b = await chromium.launch({ executablePath: process.env.CHROMIUM || undefined });
  const p = await b.newPage({ viewport: { width: 400, height: 400 } });
  for (const f of fs.readdirSync(src).filter(f => f.endsWith('.svg'))) {
    const set = path.basename(f, '.svg');
    await p.setContent('<style>body{margin:0}svg{display:block;width:400px;height:400px}</style>' + fs.readFileSync(path.join(src, f), 'utf8'));
    const ids = await p.evaluate(() => [...document.querySelectorAll('svg > *:not(clipPath)')].map(e => e.id));
    const wide = await p.evaluate(() => (document.getElementById('belly')?.dataset.wide || '1 1.2 1.4 1.6').split(' ').map(Number));
    for (const id of ids) {
      // The belly is drawn four times, a little wider each time, for a well fed animal.
      for (const [n, w] of id === 'belly' ? wide.map((w, i) => ['belly' + i, w]) : [[id, 0]]) {
        await p.evaluate(([id, w]) => {
          for (const e of document.querySelectorAll('svg > *:not(clipPath)')) e.style.display = e.id === id ? '' : 'none';
          if (w) document.getElementById(id).setAttribute('transform', `scale(${w} 1)`);
        }, [id, w]);
        // Chromium can still be drawing the previous layer: go on until two pictures in a row are the same.
        await p.evaluate(() => new Promise(r => requestAnimationFrame(() => requestAnimationFrame(r))));
        let a, b = await p.screenshot({ omitBackground: true });
        do { a = b; b = await p.screenshot({ omitBackground: true }); } while (!a.equals(b));
        fs.writeFileSync(path.join(out, set + '__' + n + '.png'), b);
      }
    }
  }
  await b.close();
})().catch(e => { console.error(String(e)); process.exit(1); });
