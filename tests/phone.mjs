/* The page of docs/ in a real browser, as a phone: for rtc.mjs and page.mjs.
 * Needs playwright-core or playwright, found by NODE_PATH, and Chrome (CHROME=path) or its Chromium. */
import http from 'http'; import fs from 'fs'; import { createRequire } from 'module';
const need = createRequire(import.meta.url), { chromium } = (() => { try { return need('playwright-core'); } catch (e) { return need('playwright'); } })();
export const PORT = 7543, HASH = '#' + Buffer.from([127, 0, 0, 1]).toString('base64url'), errors = [];       /* PORT: as build.sh gives the host */
const web = http.createServer((q, r) => { r.setHeader('Content-Type', 'text/html'); r.end(fs.readFileSync('docs/index.html', 'utf8').replace('PORT = 7443', 'PORT = ' + PORT)); }).listen(0, '127.0.0.1'); await new Promise(r => web.on('listening', r));
const b = await chromium.launch(process.env.CHROME ? { executablePath: process.env.CHROME } : {});
export const phone = async (hash = HASH, before) => { const c = await b.newContext({ viewport: { width: 393, height: 740 }, isMobile: true, hasTouch: true }), p = await c.newPage(); p.on('pageerror', e => errors.push(String(e))); if (before) await p.addInitScript(before); await p.goto(`http://localhost:${web.address().port}/${hash}`); return p; };
export const hold = (p, beta, gamma, ms) => p.evaluate(([beta, gamma, ms]) => new Promise(r => { const t = Date.now(), i = setInterval(() => { dispatchEvent(new DeviceOrientationEvent('deviceorientation', { alpha: 0, beta, gamma })); if (Date.now() - t > ms) { clearInterval(i); r(); } }, 16); }), [beta, gamma, ms]), on = p => p.evaluate(() => connected());
let n = 0, bad = 0;
export const t = async (name, f) => { try { await f(); n++; console.log('ok  ', name); } catch (e) { bad++; console.log('FAIL', name, '|', e.message.split('\n').slice(0, 3).join(' ')); } };
export async function done() { await b.close(); web.close(); console.log(n, 'passed', bad, 'failed'); process.exit(bad ? 1 : 0); }
