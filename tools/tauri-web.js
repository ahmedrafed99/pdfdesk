// Copies the web app into .tauri-web/ for the Tauri build, and lets the page reach Tauri's
// IPC through its Content-Security-Policy. Run automatically by: npm start / npm run dist
'use strict';
const fs = require('fs');
const path = require('path');

const root = path.join(__dirname, '..');
const out = path.join(root, '.tauri-web');
fs.rmSync(out, { recursive: true, force: true });
fs.mkdirSync(out);

for (const name of fs.readdirSync(root)) {
    if (/\.(html|js|css)$/.test(name)) fs.copyFileSync(path.join(root, name), path.join(out, name));
}
fs.cpSync(path.join(root, 'vendor'), path.join(out, 'vendor'), { recursive: true });

const page = path.join(out, 'pdf-editor.html');
const html = fs.readFileSync(page, 'utf8');
const patched = html.replace("connect-src 'self'", "connect-src 'self' ipc: http://ipc.localhost");
if (patched === html) throw new Error('pdf-editor.html: connect-src not found in the Content-Security-Policy');
fs.writeFileSync(page, patched);
console.log('.tauri-web/ updated');
