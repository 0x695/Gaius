// SPDX-License-Identifier: GPL-3.0-or-later
// Gaius -- scripts/play_web.mjs
//
// The browser half of scripts/play_driver.py: serves the web build (build-web) and a zip of the game, runs Firefox
// with its own remote protocol (WebDriver BiDi; no packages, Node's own WebSocket), imports the zip, presses Play
// with a real click, and starts the game with `--control /session/ctl`. Then it answers on 127.0.0.1:PORT:
//   GET  /ready           "yes" once the game reads its control file
//   POST /do  {text, ack, timeout}   appends the steps to /session/ctl/cmd.txt and waits for the ack
//   GET  /file?path=P     a file of the page's file system (a picture, a state, a save)
//   POST /put?path=P      writes a file there (a save to load)
//   GET  /quit            ends Firefox and this program
// Firefox's profile is SESSION/firefox (thrown away with the session).
import { spawn } from 'node:child_process';
import { createServer } from 'node:http';
import { readFileSync, existsSync, mkdirSync, statSync } from 'node:fs';
import { join, extname, basename } from 'node:path';

const opt = {};
for (let i = 2; i < process.argv.length; ++i) {
  const a = process.argv[i];
  if (a === '--visible' || a === '--headless') opt.visible = a === '--visible';
  else opt[a.replace(/^--/, '')] = process.argv[++i];
}
const port = Number(opt.port), sitePort = port + 1, ffPort = port + 2;
const sleep = (ms) => new Promise((r) => setTimeout(r, ms));
const log = (...a) => console.log(new Date().toISOString().slice(11, 19), ...a);

// ---- the site ----
const types = { '.html': 'text/html', '.js': 'text/javascript', '.wasm': 'application/wasm', '.css': 'text/css',
  '.svg': 'image/svg+xml', '.txt': 'text/plain', '.zip': 'application/zip', '.data': 'application/octet-stream' };
createServer((req, res) => {
  const url = new URL(req.url, 'http://x');
  let file = url.pathname === '/game.zip' ? opt.zip : join(opt.build, decodeURIComponent(url.pathname));
  if (url.pathname === '/') file = join(opt.build, 'index.html');
  if (!file || !existsSync(file) || statSync(file).isDirectory()) { res.writeHead(404); res.end(); return; }
  res.writeHead(200, { 'Content-Type': types[extname(file)] || 'application/octet-stream', 'Cache-Control': 'no-store' });
  res.end(readFileSync(file));
}).listen(sitePort, '127.0.0.1');

// ---- Firefox ----
const profile = join(opt.session, 'firefox');
mkdirSync(profile, { recursive: true });
const firefox = process.env.FIREFOX || 'C:\\Program Files\\Mozilla Firefox\\firefox.exe';
const ffArgs = ['-no-remote', '-profile', profile, '--remote-debugging-port', String(ffPort), 'about:blank'];
if (!opt.visible) ffArgs.splice(3, 0, '-headless');
const ff = spawn(firefox, ffArgs, { stdio: 'ignore' });

let ws;
for (let i = 0; i < 120 && !ws; ++i) {
  await sleep(500);
  try {
    const w = new WebSocket(`ws://127.0.0.1:${ffPort}/session`);
    await new Promise((ok, bad) => { w.onopen = ok; w.onerror = bad; });
    ws = w;
  } catch { /* not up yet */ }
}
if (!ws) { log('Firefox did not answer'); process.exit(2); }
let nextId = 1;
const pending = new Map();
const consoleLines = [];
ws.onmessage = (m) => {
  const msg = JSON.parse(m.data);
  if (msg.id && pending.has(msg.id)) {
    const { ok, bad } = pending.get(msg.id); pending.delete(msg.id);
    msg.type === 'error' ? bad(new Error(msg.error + ': ' + msg.message)) : ok(msg.result);
  } else if (msg.method === 'log.entryAdded') {
    const e = msg.params; consoleLines.push(`[${e.level}] ${e.text}`);
    if (e.level !== 'debug') log('console', e.level, String(e.text).slice(0, 200));
  } else if (msg.method === 'browsingContext.userPromptOpened') {
    send('browsingContext.handleUserPrompt', { context, accept: true }).catch(() => {});
  }
};
const send = (method, params = {}) => new Promise((ok, bad) => {
  const id = nextId++; pending.set(id, { ok, bad });
  ws.send(JSON.stringify({ id, method, params }));
});
await send('session.new', { capabilities: {} });
await send('session.subscribe', { events: ['log.entryAdded', 'browsingContext.userPromptOpened'] });
const context = (await send('browsingContext.getTree', {})).contexts[0].context;
await send('browsingContext.setViewport', { context, viewport: { width: 1280, height: 860 } });
const evaluate = async (expr) => {
  const r = await send('script.evaluate', { expression: expr, target: { context }, awaitPromise: true });
  if (r.type === 'exception') throw new Error(r.exceptionDetails.text);
  return r.result.value;
};
const center = async (sel) => JSON.parse(await evaluate(
  `(() => { const r = document.querySelector(${JSON.stringify(sel)}).getBoundingClientRect(); return JSON.stringify([r.x + r.width / 2, r.y + r.height / 2]); })()`));
const click = async ([x, y]) => send('input.performActions', { context, actions: [{ type: 'pointer', id: 'mouse', actions: [
  { type: 'pointerMove', x: Math.round(x), y: Math.round(y) }, { type: 'pointerDown', button: 0 }, { type: 'pause', duration: 60 },
  { type: 'pointerUp', button: 0 }] }] });

const extra = ('--control /session/ctl ' + (opt.args || '')).trim();
const page = `http://127.0.0.1:${sitePort}/index.html?data=/game.zip&args=${encodeURIComponent(extra)}`;
log('page', page);
await send('browsingContext.navigate', { context, url: page, wait: 'complete' });
for (let i = 0; i < 600; ++i) {
  if (await evaluate(`!document.getElementById('ready').hidden`)) break;
  await sleep(250);
}
await evaluate(`(() => { for (const d of ['/session/ctl', '/session/shots', '/session/states', '/session/saves']) Module.FS.mkdirTree(d);
  Module.FS.writeFile('/session/ctl/cmd.txt', ''); Module.FS.writeFile('/session/ctl/ack.txt', ''); return true; })()`);
await click(await center('#play'));
log('Play pressed');
let ready = false;
const fsText = (p) => `(() => { try { return new TextDecoder().decode(Module.FS.readFile(${JSON.stringify(p)})); } catch (e) { return ''; } })()`;

// ---- the control port ----
createServer(async (req, res) => {
  const url = new URL(req.url, 'http://x');
  try {
    if (url.pathname === '/ready') { res.end(ready ? 'yes' : 'no'); return; }
    if (url.pathname === '/quit') {
      res.end('bye');
      await send('session.end').catch(() => {});
      ff.kill(); setTimeout(() => process.exit(0), 500);
      return;
    }
    if (url.pathname === '/file') {
      const b64 = await evaluate(`(() => { const d = Module.FS.readFile(${JSON.stringify(url.searchParams.get('path'))});
        let s = ''; for (let i = 0; i < d.length; i += 0x8000) s += String.fromCharCode.apply(null, d.subarray(i, i + 0x8000));
        return btoa(s); })()`);
      res.writeHead(200, { 'Content-Type': 'application/octet-stream' });
      res.end(Buffer.from(b64, 'base64'));
      return;
    }
    if (url.pathname === '/put') {
      const parts = [];
      for await (const c of req) parts.push(c);
      await evaluate(`(() => { const b = atob(${JSON.stringify(Buffer.concat(parts).toString('base64'))});
        Module.FS.writeFile(${JSON.stringify(url.searchParams.get('path'))}, Uint8Array.from(b, (c) => c.charCodeAt(0)));
        return true; })()`);
      res.end(JSON.stringify({ ok: true }));
      return;
    }
    if (url.pathname === '/do') {
      let body = '';
      for await (const c of req) body += c;
      const { text, ack, timeout } = JSON.parse(body);
      await evaluate(`(() => { const p = '/session/ctl/cmd.txt'; let old = new Uint8Array(0);
        try { old = Module.FS.readFile(p); } catch (e) {}
        const add = new TextEncoder().encode(${JSON.stringify(text)}); const all = new Uint8Array(old.length + add.length);
        all.set(old); all.set(add, old.length); Module.FS.writeFile(p, all); return true; })()`);
      const t0 = Date.now();
      while (Date.now() - t0 < (timeout || 600) * 1000) {
        if ((await evaluate(fsText('/session/ctl/ack.txt'))).split(/\s+/).includes(ack)) {
          res.end(JSON.stringify({ ok: true }));
          return;
        }
        await sleep(100);
      }
      res.end(JSON.stringify({ ok: false, error: 'no ack', console: consoleLines.slice(-20) }));
      return;
    }
    res.writeHead(404); res.end();
  } catch (e) {
    res.end(JSON.stringify({ ok: false, error: String(e), console: consoleLines.slice(-20) }));
  }
}).listen(port, '127.0.0.1');

// ready once the game has started reading its control file (it answers an ack)
await evaluate(`Module.FS.writeFile('/session/ctl/cmd.txt', 'ack hello\\n')`);
for (let i = 0; i < 1200 && !ready; ++i) {
  await sleep(250);
  if ((await evaluate(fsText('/session/ctl/ack.txt'))).includes('hello')) ready = true;
}
log(ready ? 'game ready' : 'the game never answered');
