// The Skate app in Chrome with phone-kit's own page SDK; the answers are the ones the real plugin gave in the offline rig.
const { chromium } = require('/opt/node-tools/node_modules/playwright');
const fs = require('fs'), path = require('path');
const [APP, KIT, PAGES, SHOTS] = process.argv.slice(2);
const pages = {};
for (const l of fs.readFileSync(PAGES, 'utf8').split('\n')) { const i = l.indexOf(' '); if (i > 0) pages[l.slice(0, i)] = JSON.parse(l.slice(i + 1)).v; }
let fails = 0; const check = (ok, w) => { console.log((ok ? 'ok   ' : 'FAIL ') + w); if (!ok) fails++; };
const sleep = (ms) => new Promise((r) => setTimeout(r, ms));
(async () => {
  fs.mkdirSync(SHOTS, { recursive: true });
  const b = await chromium.launch({ executablePath: '/usr/bin/google-chrome', args: ['--no-sandbox'] });
  const p = await (await b.newContext({ viewport: { width: 345, height: 603 }, deviceScaleFactor: 2 })).newPage();
  const logs = [], asks = []; let exited = false, mute = false, extra = {};
  p.on('pageerror', (e) => { if (!/sessionStorage/.test(e.message)) logs.push(e.message); }); // about:blank has none
  p.on('console', (m) => { if (m.type() === 'error') logs.push(m.text()); });
  await p.exposeFunction('__host', async (m) => {
    if (m.t === 'exit') exited = true;
    if (m.t === 'log' && !/sessionStorage/.test(m.m)) logs.push(m.m);
    if (m.t !== 'call' || mute) return null;
    asks.push(m.args[0]); await sleep(35);
    return { t: 'reply', id: m.id, ok: true, v: { ...pages[m.args[0].page + ',' + m.args[0].group], ...extra } };
  });
  await p.addInitScript(`(() => { const ls = []; window.chrome = window.chrome || {}; window.chrome.webview = { addEventListener: (t, f) => ls.push(f),
    postMessage: (m) => window.__host(m).then((r) => { if (r) ls.forEach((f) => f({ data: r })); }) }; window.__toPage = (m) => ls.forEach((f) => f({ data: m })); })();` + fs.readFileSync(KIT + '/sdk/phone-kit.js', 'utf8'));
  await p.route('**/*', (r) => { const u = new URL(r.request().url()); const f = u.pathname.startsWith('/sdk/') ? KIT + u.pathname : path.join(APP, path.basename(u.pathname));
    if (!fs.existsSync(f)) return r.fulfill({ status: 404, body: '' });
    r.fulfill({ body: fs.readFileSync(f), contentType: { '.html': 'text/html', '.js': 'text/javascript', '.css': 'text/css', '.png': 'image/png' }[path.extname(f)] }); });
  const pad = async (...x) => { for (const k of x) { await p.evaluate((k) => window.__toPage({ t: 'pad', b: k }), k); await sleep(130); } };
  const h1 = () => p.$eval('h1', (e) => e.textContent), foc = () => p.evaluate(() => { const e = document.querySelector('.pk-focus'); return e && (e.getAttribute('aria-label') || e.textContent); });
  const shot = (n) => p.screenshot({ path: `${SHOTS}/${n}.png` });
  const url = 'https://app.phone-kit/apps/skate/index.html';
  const open = async (hash) => { await p.goto('about:blank'); await p.goto(url); await sleep(300); if (hash) { await p.evaluate((h) => { location.hash = h; }, hash); await sleep(300); } };
  await open(); check(await h1() === 'Skate', 'home'); check((await foc() || '').startsWith('Take the board out'), 'first row in focus'); await shot('1-home');
  for (const [k, v] of Object.entries(pages)) { if (/^2,([3-9]|1.)|^(6|11),/.test(k)) continue; await open(k); check(await h1() === v.title, k + ' ' + v.title); const over = await p.evaluate(() => document.documentElement.scrollWidth > innerWidth); check(!over, '  fits'); await shot('p' + k.replace(',', '_'));
    // every row can be reached with the d-pad
    const want = await p.$$eval('[data-key]', (e) => e.length), seen = new Set(); for (const side of ['', 'left', 'right']) { await open('9,-1'); await open(k); for (let i = 0; i < 40; i++) { seen.add(await p.evaluate(() => document.querySelector('.pk-focus')?.dataset.key)); if (side && await p.evaluate(() => document.querySelector('.pk-focus')?.closest('.sk-body')?.firstChild !== document.querySelector('.pk-focus') && !!document.querySelector('.pk-focus')?.closest('.sk-body'))) { await pad2(p, side); seen.add(await p.evaluate(() => document.querySelector('.pk-focus')?.dataset.key)); } await pad2(p, 'down'); } }
    check(seen.size >= want, `  reached ${seen.size} of ${want}`); }
  await open(); await pad('down'); check((await foc()).startsWith('On the board'), 'down'); await pad('a'); await sleep(200); check(await h1() === 'On the board', 'A opens'); await pad('b'); await sleep(250); check(await h1() === 'Skate' && !exited, 'B goes back');
  await open('9,-1'); asks.length = 0; await pad('right'); await sleep(100); check(asks.length === 1 && asks[0].op === 'up' && asks[0].row === 0 && asks[0].id === 0, 'right: Gravity up'); await pad('left'); await sleep(100); check(asks[1] && asks[1].op === 'down', 'left: down'); await pad('a'); await sleep(100); check(asks[2] && asks[2].op === 'a', 'A: reset'); await pad('down', 'right'); await sleep(100); check(asks[3] && asks[3].row === 1 && await foc() === 'Flip speed', 'focus stays on the row');
  await open('5,-1'); asks.length = 0; await pad('down', 'right', 'a'); await sleep(150); check(asks[0] && ['walk', 'fall', 'skate'].includes(asks[0].op), 'collision part: ' + (asks[0] && asks[0].op));
  extra = { msg: 'Spot saved' }; await open('3,-1'); await pad('down', 'a'); await sleep(200); check((await p.textContent('body')).includes('Spot saved'), 'message shows'); await shot('toast'); extra = {};
  exited = false; await open(); extra = { leave: true }; await pad('a'); await sleep(200); check(exited, 'a pick that needs the screen closes the app'); extra = {};
  exited = false; await open(); await pad('b'); check(exited, 'B on the first page leaves the app');
  mute = true; await p.goto('about:blank'); await p.goto(url); await sleep(5400); check((await p.textContent('body')).includes('did not answer'), 'no mod: says so'); await shot('no-answer'); mute = false; await pad('a'); await sleep(300); check((await foc() || '').startsWith('Take'), 'try again');
  check(!logs.length, 'no page errors ' + logs.join(' | ')); console.log('failures', fails); await b.close();
})();
async function pad2(p, k) { await p.evaluate((k) => window.__toPage({ t: 'pad', b: k }), k); await sleep(8); }
