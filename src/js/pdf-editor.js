'use strict';

pdfjsLib.GlobalWorkerOptions.workerSrc = 'vendor/pdf.worker.min.js';

const host = window.desktop || null;                    // set when running as the Windows app
const params = new URLSearchParams(location.search);
const prefix = params.get('win') ? params.get('win') + '/' : '';   // each desktop window keeps its own document
const sk = key => prefix + key;

const $ = id => document.getElementById(id);
const newId = () => Date.now().toString(36) + Math.random().toString(36).slice(2, 8);
const clamp = (v, lo, hi) => Math.min(hi, Math.max(lo, v));

const LINE = 1.2;
// css family for the screen, matching pdf-lib standard fonts; baseline = offset of the first baseline, in em
const FONTS = {
    helvetica: { css: 'Arial, Helvetica, sans-serif', baseline: 0.947, regular: 'Helvetica', bold: 'HelveticaBold' },
    times:     { css: '"Times New Roman", Times, serif', baseline: 0.937, regular: 'TimesRoman', bold: 'TimesRomanBold' },
    courier:   { css: '"Courier New", Courier, monospace', baseline: 0.866, regular: 'Courier', bold: 'CourierBold' },
};
const SWATCHES = ['#111111', '#1d3fbf', '#d62828', '#15803d', '#ffd60a'];

/* ================= Storage ================= */
const db = (() => {
    const open = new Promise((resolve, reject) => {
        const req = indexedDB.open('pdf-editor', 3);
        req.onupgradeneeded = () => {
            const conn = req.result;
            const create = (name, options) => conn.objectStoreNames.contains(name) || conn.createObjectStore(name, options);
            create('signatures', { keyPath: 'id' });
            create('session');                          // editor: 'doc', 'edits', 'asset:<id>'
            create('merge');                            // merger: 'list', 'file:<id>'
            create('bookmarks');                        // document fingerprint -> [{ page, label }]
        };
        req.onblocked = () => reject(new Error('Close other tabs of this app, then reload'));
        req.onsuccess = () => {
            req.result.onversionchange = () => req.result.close();
            resolve(req.result);
        };
        req.onerror = () => reject(req.error);
    });
    async function run(store, mode, fn) {
        const conn = await open;
        return new Promise((resolve, reject) => {
            const tx = conn.transaction(store, mode);
            const req = fn(tx.objectStore(store));
            tx.oncomplete = () => resolve(req && req.result);
            tx.onerror = tx.onabort = () => reject(tx.error);
        });
    }
    return {
        get: (s, k) => run(s, 'readonly', o => o.get(k)),
        all: s => run(s, 'readonly', o => o.getAll()),
        put: (s, v, k) => run(s, 'readwrite', o => o.put(v, k)),
        del: (s, k) => run(s, 'readwrite', o => o.delete(k)),
        clear: s => run(s, 'readwrite', o => o.clear()),
        // removes this window's document, edits and images
        clearSession: () => run('session', 'readwrite', o => prefix
            ? o.delete(IDBKeyRange.bound(prefix, prefix + '\uffff'))
            : o.clear()),
    };
})();

const view = {
    read() { try { return JSON.parse(sessionStorage.getItem('pdf-editor-view')) || {}; } catch (_) { return {}; } },
    write() {
        if (!state.ready) return;
        state.scroll[state.mode] = [window.scrollX, window.scrollY];
        try {
            sessionStorage.setItem('pdf-editor-view', JSON.stringify({
                mode: state.mode, scroll: state.scroll,
                tool: state.tool, zoom: state.zoom, fit: state.fit, style: state.style,
                saved: state.saved, ...reader.saved(),
            }));
        } catch (_) {}
    },
};

/* ================= State ================= */
const state = {
    doc: null,            // { name, bytes }
    pdf: null,            // pdf.js document
    pages: [],            // { page, w, h, el, canvas, layer, visible, renderedAt, task }
    objects: [],          // in view points (pdf.js viewport at scale 1); array order = stacking order
    assets: {},           // id -> image data URL
    selected: null,
    editing: null,
    tool: 'select',
    zoom: 1,
    fit: true,
    ready: false,
    saved: '[]',          // the edits as of the last save, to warn before losing newer ones
    mode: 'edit',         // 'edit' | 'merge'
    scroll: { edit: [0, 0], merge: [0, 0] },
    style: {
        text:      { color: '#111111', font: 'helvetica', size: 16, bold: false },
        draw:      { color: '#1d3fbf', width: 2 },
        highlight: { color: '#ffd60a', width: 14 },
    },
};
let undoStack = [], redoStack = [], committed = '[]';

const byId = id => state.objects.find(o => o.id === id);

function saveEdits() {
    if (!state.doc) return;
    reportStatus();
    db.put('session', state.objects, sk('edits')).catch(() => toast('Could not save your changes in this browser', true));
}

function commit() {
    const now = JSON.stringify(state.objects);
    if (now === committed) return;
    undoStack.push(committed);
    if (undoStack.length > 100) undoStack.shift();
    redoStack = [];
    committed = now;
    saveEdits();
    syncUI();
}

function timeTravel(from, to) {
    finishEditing();
    if (!from.length) return;
    to.push(committed);
    committed = from.pop();
    state.objects = JSON.parse(committed);
    if (!byId(state.selected)) state.selected = null;
    renderAllObjects();
    saveEdits();
    syncUI();
}
const undo = () => timeTravel(undoStack, redoStack);
const redo = () => timeTravel(redoStack, undoStack);

function reportStatus() {
    host?.status({ hasDoc: !!state.doc, dirty: !!state.doc && JSON.stringify(state.objects) !== state.saved });
}

/* ================= Open / close ================= */
function loadPdf(bytes) {
    // isEvalSupported off: a hostile PDF must not be able to run script through its fonts
    const task = pdfjsLib.getDocument({
        data: bytes.slice(), isEvalSupported: false,
        cMapUrl: 'vendor/cmaps/', cMapPacked: true, standardFontDataUrl: 'vendor/standard_fonts/',
    });
    task.onPassword = (answer, reason) => askPassword(reason === 2).then(pw => pw === null ? task.destroy() : answer(pw));
    return task.promise;
}

function askPassword(wrong) {
    return new Promise(resolve => {
        const form = $('pass-form'), input = $('pass-input');
        $('pass-msg').textContent = wrong ? 'Wrong password, try again.' : 'This PDF is password protected.';
        input.value = '';
        $('pass-modal').hidden = false;
        input.focus();
        const done = value => { $('pass-modal').hidden = true; form.onsubmit = $('pass-cancel').onclick = null; resolve(value); };
        form.onsubmit = e => { e.preventDefault(); done(input.value); };
        $('pass-cancel').onclick = () => done(null);
    });
}

async function openPdfFile(file, path = host?.pathOf(file) || '') {
    try {
        const bytes = new Uint8Array(await file.arrayBuffer());
        const pdf = await loadPdf(bytes);
        finishEditing();
        await db.clearSession();
        Object.assign(state, { doc: { name: file.name, path, bytes }, objects: [], assets: {}, selected: null, fit: true, saved: '[]' });
        undoStack = []; redoStack = []; committed = '[]';
        await db.put('session', state.doc, sk('doc'));
        await buildPages(pdf);
        window.scrollTo(0, 0);
        view.write();
    } catch (err) {
        if (err?.message === 'Worker was destroyed' || err?.message === 'Loading aborted') return reportStatus();
        toast('Could not open that PDF: ' + (err && err.message || err), true);
        reportStatus();
    }
}

// a file handed over by Windows (Open with, double click, drop)
async function openFromDesktop() {
    const file = await host.takeFile();
    if (!file) return;
    if (file.error) { toast(file.error, true); return reportStatus(); }
    setMode('edit');
    await openPdfFile(new File([file.bytes], file.name, { type: 'application/pdf' }), file.path);
}

async function closeDoc() {
    finishEditing();
    if (state.objects.length && !armed($('close-btn'), 'Discard edits?')) return;
    state.pdf?.destroy();
    Object.assign(state, { doc: null, pdf: null, pages: [], objects: [], assets: {}, selected: null });
    undoStack = []; redoStack = []; committed = '[]';
    observer.disconnect();
    $('pages').innerHTML = '';
    state.saved = '[]';
    reader.closed();
    await db.clearSession();
    syncUI();
    window.scrollTo(0, 0);
}

// two-click confirmation on the same button
function armed(btn, label) {
    if (btn.dataset.armed) { disarm(btn); return true; }
    btn.dataset.armed = btn.textContent;
    btn.textContent = label;
    btn.timer = setTimeout(() => disarm(btn), 3000);
    return false;
}
function disarm(btn) {
    clearTimeout(btn.timer);
    if (btn.dataset.armed) btn.textContent = btn.dataset.armed;
    delete btn.dataset.armed;
}

/* ================= Pages ================= */
const observer = new IntersectionObserver(entries => {
    for (const e of entries) {
        const p = state.pages[+e.target.dataset.index];
        if (!p) continue;
        p.visible = e.isIntersecting;
        if (p.visible) { renderPage(p); reader.decorate(p, +e.target.dataset.index); }
        else if (p.canvas.width) { p.task?.cancel(); p.canvas.width = p.canvas.height = 0; p.renderedAt = null; }
    }
}, { rootMargin: '600px 0px' });

async function buildPages(pdf) {
    state.pdf?.destroy();
    state.pdf = pdf;
    observer.disconnect();
    const pages = [];
    for (let i = 1; i <= pdf.numPages; i++) {
        const page = await pdf.getPage(i);
        const vp = page.getViewport({ scale: 1 });
        const el = document.createElement('div');
        el.className = 'page';
        el.dataset.index = i - 1;
        const canvas = document.createElement('canvas');
        canvas.width = canvas.height = 0;
        const layer = document.createElement('div');
        layer.className = 'layer';
        layer.style.width = vp.width + 'px';
        layer.style.height = vp.height + 'px';
        const text = document.createElement('div');
        text.className = 'textLayer';
        const links = document.createElement('div');
        links.className = 'links-layer';
        const ribbon = document.createElement('button');
        ribbon.className = 'ribbon';
        ribbon.onclick = () => reader.toggleMark(i - 1);
        el.append(canvas, text, links, layer, ribbon);
        pages.push({ page, w: vp.width, h: vp.height, el, canvas, text, links, ribbon, layer, visible: false, renderedAt: null, task: null });
    }
    state.pages = pages;
    $('pages').replaceChildren(...pages.map(p => p.el));
    syncUI();                       // toolbar must be visible before measuring for fit
    if (state.fit) state.zoom = fitZoom();
    applyZoom();
    renderAllObjects();
    pages.forEach(p => observer.observe(p.el));
    await reader.opened();
}

async function renderPage(p) {
    const scale = state.zoom * Math.min(window.devicePixelRatio || 1, 2);
    if (p.renderedAt === scale) return;
    p.renderedAt = scale;
    p.task?.cancel();
    const vp = p.page.getViewport({ scale });
    const buffer = document.createElement('canvas');
    buffer.width = Math.round(vp.width);
    buffer.height = Math.round(vp.height);
    const task = p.task = p.page.render({ canvasContext: buffer.getContext('2d'), viewport: vp });
    try {
        await task.promise;
        if (p.task !== task) return;
        p.canvas.width = buffer.width;
        p.canvas.height = buffer.height;
        p.canvas.getContext('2d').drawImage(buffer, 0, 0);
    } catch (err) {
        if (err?.name !== 'RenderingCancelledException') { p.renderedAt = null; console.error(err); }
    }
}

function fitZoom() {
    const widest = Math.max(...state.pages.map(p => p.w));
    return clamp((($('edit-view').clientWidth || document.documentElement.clientWidth) - 32) / widest, 0.25, 1.6);
}

function applyZoom() {
    for (const p of state.pages) {
        p.el.style.width = p.w * state.zoom + 'px';
        p.el.style.height = p.h * state.zoom + 'px';
        p.layer.style.transform = `scale(${state.zoom})`;
        p.layer.style.setProperty('--inv', 1 / state.zoom);
        p.el.style.setProperty('--scale-factor', state.zoom);
    }
    $('zoom-fit').textContent = Math.round(state.zoom * 100) + '%';
}

let zoomTimer;
function setZoom(zoom, fit = false) {
    if (!state.pdf) return;
    const i = currentPageIndex();
    const before = state.pages[i].el.getBoundingClientRect();
    const anchor = (window.innerHeight / 2 - before.top) / before.height;
    state.fit = fit;
    state.zoom = fit ? fitZoom() : clamp(zoom, 0.25, 4);
    applyZoom();
    const after = state.pages[i].el.getBoundingClientRect();
    window.scrollBy(0, after.top + anchor * after.height - window.innerHeight / 2);
    clearTimeout(zoomTimer);
    zoomTimer = setTimeout(() => state.pages.forEach(p => p.visible && renderPage(p)), 150);
    view.write();
}

// the page covering the most of the window
function currentPageIndex() {
    const top = $('topbar').offsetHeight;
    let best = 0, most = -1;
    state.pages.forEach((p, i) => {
        const r = p.el.getBoundingClientRect();
        const shown = Math.min(r.bottom, window.innerHeight) - Math.max(r.top, top);
        if (shown > most) { most = shown; best = i; }
    });
    return best;
}

function updatePageIndicator() {
    if (!state.pages.length) return;
    if (document.activeElement !== $('page-input')) $('page-input').value = currentPageIndex() + 1;
    $('page-count').textContent = '/ ' + state.pages.length;
    reader.onPage();
}

/* ================= Objects ================= */
function renderAllObjects() {
    state.pages.forEach(p => p.layer.replaceChildren());
    state.objects.forEach(o => state.pages[o.page]?.layer.append(buildElement(o)));
    refreshSelection();
}

function elementOf(id) { return document.querySelector(`.obj[data-id="${id}"]`); }

function buildElement(o) {
    const el = document.createElement('div');
    el.className = 'obj ' + o.type + (o.highlight ? ' highlight' : '');
    el.dataset.id = o.id;
    if (o.type === 'text') {
        const content = document.createElement('div');
        content.className = 'content';
        content.dir = 'auto';
        content.textContent = o.text;
        el.append(content);
    } else if (o.type === 'image') {
        const img = new Image();
        img.src = state.assets[o.asset] || '';
        img.alt = '';
        el.append(img);
    } else {
        const svgNS = 'http://www.w3.org/2000/svg';
        const svg = document.createElementNS(svgNS, 'svg');
        svg.setAttribute('viewBox', `0 0 ${o.bw} ${o.bh}`);
        svg.setAttribute('preserveAspectRatio', 'none');
        const d = pathData(o.points);
        const hit = document.createElementNS(svgNS, 'path');
        hit.setAttribute('d', d);
        hit.setAttribute('stroke', 'transparent');
        hit.setAttribute('stroke-width', Math.max(o.width, 12));
        const ink = document.createElementNS(svgNS, 'path');
        ink.setAttribute('d', d);
        ink.setAttribute('class', 'ink');
        svg.append(ink, hit);
        el.append(svg);
    }
    styleElement(o, el);
    return el;
}

function styleElement(o, el = elementOf(o.id)) {
    if (!el) return;
    el.style.left = o.x + 'px';
    el.style.top = o.y + 'px';
    if (o.type === 'text') {
        const c = el.firstChild;
        c.style.fontFamily = FONTS[o.font].css;
        c.style.fontSize = o.size + 'px';
        c.style.fontWeight = o.bold ? 700 : 400;
        c.style.color = o.color;
    } else {
        el.style.width = o.w + 'px';
        el.style.height = o.h + 'px';
    }
    if (o.type === 'draw') {
        const ink = el.querySelector('.ink');
        ink.setAttribute('stroke', o.color);
        ink.setAttribute('stroke-width', o.width);
        ink.setAttribute('stroke-opacity', o.highlight ? 0.45 : 1);
    }
}

function boxOf(o) {
    if (o.type !== 'text') return { w: o.w, h: o.h };
    const el = elementOf(o.id);
    return el ? { w: el.offsetWidth, h: el.offsetHeight } : { w: 0, h: 0 };
}

function pathData(pts) {
    const f = n => +n.toFixed(2);
    if (pts.length < 3) {
        const a = pts[0], b = pts[pts.length - 1];
        return `M ${f(a[0])} ${f(a[1])} L ${f(b[0] + 0.01)} ${f(b[1])}`;
    }
    let d = `M ${f(pts[0][0])} ${f(pts[0][1])}`;
    for (let i = 1; i < pts.length - 1; i++) {
        const [x, y] = pts[i], [nx, ny] = pts[i + 1];
        d += ` Q ${f(x)} ${f(y)} ${f((x + nx) / 2)} ${f((y + ny) / 2)}`;
    }
    const last = pts[pts.length - 1];
    return d + ` L ${f(last[0])} ${f(last[1])}`;
}

function select(id) {
    state.selected = id;
    refreshSelection();
    syncUI();
}

function refreshSelection() {
    document.querySelectorAll('.obj.selected').forEach(e => e.classList.remove('selected'));
    document.querySelectorAll('.handle').forEach(e => e.remove());
    const el = state.selected && elementOf(state.selected);
    if (!el) return;
    el.classList.add('selected');
    const handle = document.createElement('div');
    handle.className = 'handle';
    el.append(handle);
}

function addObject(o) {
    state.objects.push(o);
    state.pages[o.page].layer.append(buildElement(o));
}

function removeObject(id) {
    elementOf(id)?.remove();
    state.objects = state.objects.filter(o => o.id !== id);
    if (state.selected === id) state.selected = null;
}

function deleteSelected() {
    if (!state.selected) return;
    finishEditing();
    removeObject(state.selected);
    commit();
    syncUI();
}

function duplicateSelected() {
    finishEditing();
    const o = byId(state.selected);
    if (!o) return;
    const copy = { ...structuredClone(o), id: newId(), x: o.x + 14, y: o.y + 14 };
    addObject(copy);
    select(copy.id);
    commit();
}

/* ================= Text editing ================= */
let typingTimer;
function startEditing(id) {
    if (state.editing === id) return;
    finishEditing();
    select(id);
    state.editing = id;
    const c = elementOf(id).querySelector('.content');
    c.setAttribute('contenteditable', 'plaintext-only');
    c.focus();
    const range = document.createRange();
    range.selectNodeContents(c);
    range.collapse(false);
    getSelection().removeAllRanges();
    getSelection().addRange(range);
    c.oninput = () => {
        byId(id).text = readText(c);
        clearTimeout(typingTimer);
        typingTimer = setTimeout(saveEdits, 300);
    };
    c.onblur = () => {
        // focus moving to the formatting controls keeps the text box open
        setTimeout(() => {
            if (state.editing === id && !document.activeElement?.closest('.sub-row, .content')) finishEditing();
        }, 0);
    };
}

const readText = c => c.innerText.replace(/\r/g, '').replace(/\n$/, '');

function finishEditing() {
    const id = state.editing;
    if (!id) return;
    state.editing = null;
    clearTimeout(typingTimer);
    const o = byId(id);
    const c = elementOf(id)?.querySelector('.content');
    if (!o || !c) return;
    c.oninput = c.onblur = null;
    o.text = readText(c);
    c.removeAttribute('contenteditable');
    c.blur();
    getSelection().removeAllRanges();
    if (!o.text.trim()) removeObject(id);
    commit();
    syncUI();
}

/* ================= Pointer interaction ================= */
function pointIn(p, e) {
    const r = p.layer.getBoundingClientRect();
    return [(e.clientX - r.left) / state.zoom, (e.clientY - r.top) / state.zoom];
}

function track(e, move, up) {
    const id = e.pointerId;
    const onMove = ev => ev.pointerId === id && move(ev);
    const onUp = ev => {
        if (ev.pointerId !== id) return;
        window.removeEventListener('pointermove', onMove);
        window.removeEventListener('pointerup', onUp);
        window.removeEventListener('pointercancel', onUp);
        up(ev);
    };
    window.addEventListener('pointermove', onMove);
    window.addEventListener('pointerup', onUp);
    window.addEventListener('pointercancel', onUp);
}

$('pages').addEventListener('pointerdown', e => {
    if (e.button !== 0) return;
    const layer = e.target.closest('.layer');
    if (!layer) { finishEditing(); select(null); return; }
    const pageIndex = +layer.parentElement.dataset.index;
    const p = state.pages[pageIndex];
    const objEl = e.target.closest('.obj');
    const o = objEl && byId(objEl.dataset.id);

    if (o && state.editing === o.id && !e.target.closest('.handle')) return;   // let the caret move

    if (e.target.closest('.handle')) { e.preventDefault(); finishEditing(); return startResize(e, p, byId(state.selected)); }

    if (state.tool === 'draw' || state.tool === 'highlight') { e.preventDefault(); finishEditing(); return startStroke(e, p, pageIndex); }
    if (state.tool === 'erase') { e.preventDefault(); return startErase(e); }

    if (state.tool === 'text') {
        e.preventDefault();
        if (o?.type === 'text') return startEditing(o.id);
        if (state.editing) return finishEditing();
        const s = state.style.text;
        const [x, y] = pointIn(p, e);
        const text = { id: newId(), type: 'text', page: pageIndex, x, y: y - s.size * LINE / 2, text: '', ...s };
        addObject(text);
        return startEditing(text.id);
    }

    // select tool
    e.preventDefault();
    finishEditing();
    if (!o || !byId(o.id)) return select(null);
    select(o.id);
    startMove(e, p, o);
});

$('pages').addEventListener('dblclick', e => {
    const el = e.target.closest('.obj.text');
    if (el && state.tool === 'select') startEditing(el.dataset.id);
});

function startMove(e, p, o) {
    const [sx, sy] = pointIn(p, e);
    const { x, y } = o;
    const box = boxOf(o);
    let moved = false;
    track(e, ev => {
        const [cx, cy] = pointIn(p, ev);
        if (!moved && Math.hypot(cx - sx, cy - sy) * state.zoom < 3) return;
        moved = true;
        o.x = clamp(x + cx - sx, 8 - box.w, p.w - 8);
        o.y = clamp(y + cy - sy, 8 - box.h, p.h - 8);
        styleElement(o);
    }, () => moved && commit());
}

function startResize(e, p, o) {
    if (!o) return;
    const [sx, sy] = pointIn(p, e);
    const box = boxOf(o);
    const { w, h, size } = o;
    track(e, ev => {
        const [cx, cy] = pointIn(p, ev);
        // project the drag onto the box diagonal so the aspect ratio is kept
        let k = 1 + ((cx - sx) * box.w + (cy - sy) * box.h) / (box.w ** 2 + box.h ** 2 || 1);
        k = Math.max(k, 10 / Math.max(box.w, box.h, 10));
        if (o.type === 'text') o.size = Math.round(clamp(size * k, 6, 144) * 10) / 10;
        else { o.w = w * k; o.h = h * k; }
        styleElement(o);
    }, () => { commit(); syncUI(); });
}

function startStroke(e, p, pageIndex) {
    select(null);
    const highlight = state.tool === 'highlight';
    const s = state.style[state.tool];
    const points = [pointIn(p, e)];
    const svgNS = 'http://www.w3.org/2000/svg';
    const live = document.createElement('div');
    live.className = 'obj draw' + (highlight ? ' highlight' : '');
    Object.assign(live.style, { left: 0, top: 0, width: p.w + 'px', height: p.h + 'px' });
    const svg = document.createElementNS(svgNS, 'svg');
    svg.setAttribute('viewBox', `0 0 ${p.w} ${p.h}`);
    const path = document.createElementNS(svgNS, 'path');
    path.setAttribute('stroke', s.color);
    path.setAttribute('stroke-width', s.width);
    path.setAttribute('stroke-opacity', highlight ? 0.45 : 1);
    path.setAttribute('d', pathData(points));
    svg.append(path);
    live.append(svg);
    p.layer.append(live);

    track(e, ev => {
        for (const c of (ev.getCoalescedEvents?.().length ? ev.getCoalescedEvents() : [ev])) {
            const pt = pointIn(p, c), last = points[points.length - 1];
            if (Math.hypot(pt[0] - last[0], pt[1] - last[1]) * state.zoom >= 1.5) points.push(pt);
        }
        path.setAttribute('d', pathData(points));
    }, () => {
        live.remove();
        const pad = s.width / 2;
        const xs = points.map(q => q[0]), ys = points.map(q => q[1]);
        const x = Math.min(...xs) - pad, y = Math.min(...ys) - pad;
        const bw = Math.max(...xs) + pad - x, bh = Math.max(...ys) + pad - y;
        addObject({
            id: newId(), type: 'draw', page: pageIndex, x, y, w: bw, h: bh, bw, bh, highlight,
            color: s.color, width: s.width,
            points: points.map(q => [+(q[0] - x).toFixed(2), +(q[1] - y).toFixed(2)]),
        });
        commit();
    });
}

function startErase(e) {
    finishEditing();
    select(null);
    const eraseAt = ev => {
        const el = document.elementFromPoint(ev.clientX, ev.clientY)?.closest('.obj.draw');
        if (el) removeObject(el.dataset.id);
    };
    eraseAt(e);
    track(e, eraseAt, commit);
}

/* ================= Images ================= */
const loadImage = src => new Promise((resolve, reject) => {
    const img = new Image();
    img.onload = () => resolve(img);
    img.onerror = () => reject(new Error('This image format is not supported'));
    img.src = src;
});

async function fileToCanvas(file, maxSide = 2400) {
    const url = URL.createObjectURL(file);
    try {
        const img = await loadImage(url);
        const w = img.naturalWidth || 600, h = img.naturalHeight || 600;
        const k = Math.min(1, maxSide / Math.max(w, h));
        const c = document.createElement('canvas');
        c.width = Math.max(1, Math.round(w * k));
        c.height = Math.max(1, Math.round(h * k));
        c.getContext('2d').drawImage(img, 0, 0, c.width, c.height);
        return c;
    } finally {
        URL.revokeObjectURL(url);
    }
}

async function addImageFile(file, at) {
    if (!state.pdf) return;
    try {
        const canvas = await fileToCanvas(file);
        const url = file.type === 'image/jpeg' ? canvas.toDataURL('image/jpeg', 0.92) : canvas.toDataURL('image/png');
        await placeImage(url, canvas.width, canvas.height, 0.5, at);
    } catch (err) {
        toast(err.message, true);
    }
}

// puts an image at `at` ({page, x, y}), or in the middle of what is on screen
async function placeImage(url, pxW, pxH, widthShare, at) {
    finishEditing();
    const pageIndex = at ? at.page : currentPageIndex();
    const p = state.pages[pageIndex];
    let w = Math.min(p.w * widthShare, pxW);
    w = Math.max(w, Math.min(80, p.w));
    let h = w * pxH / pxW;
    if (h > p.h * 0.6) { h = p.h * 0.6; w = h * pxW / pxH; }
    let cx, cy;
    if (at) { cx = at.x; cy = at.y; }
    else {
        const r = p.el.getBoundingClientRect();
        const top = Math.max(r.top, $('topbar').offsetHeight), bottom = Math.min(r.bottom, window.innerHeight);
        cx = p.w / 2;
        cy = ((top + bottom) / 2 - r.top) / state.zoom;
    }
    let asset = Object.keys(state.assets).find(k => state.assets[k] === url);
    if (!asset) {
        asset = newId();
        state.assets[asset] = url;
        await db.put('session', url, sk('asset:' + asset));
    }
    const o = {
        id: newId(), type: 'image', page: pageIndex, asset,
        x: clamp(cx - w / 2, 0, Math.max(0, p.w - w)),
        y: clamp(cy - h / 2, 0, Math.max(0, p.h - h)), w, h,
    };
    addObject(o);
    setTool('select');
    select(o.id);
    commit();
}

/* ================= Signatures ================= */
const sign = { tab: 'upload', source: null, result: null, padDirty: false };

async function renderSignatures() {
    const list = (await db.all('signatures')).sort((a, b) => b.created - a.created);
    const box = $('sign-list');
    box.replaceChildren();
    if (!list.length) {
        box.innerHTML = '<p class="none">No saved signatures yet. Add one below and it will be here next time.</p>';
        return;
    }
    for (const s of list) {
        const card = document.createElement('div');
        card.className = 'sign-card';
        card.innerHTML = '<button class="sign-use"><img alt=""></button><div class="sign-foot"><span></span><button class="sign-del">Delete</button></div>';
        card.querySelector('img').src = s.data;
        card.querySelector('span').textContent = s.name;
        const use = card.querySelector('.sign-use');
        use.disabled = !state.pdf;
        use.title = state.pdf ? 'Add to the current page' : 'Open a PDF to place it';
        use.onclick = async () => { closeSignatures(); await placeImage(s.data, s.w, s.h, 0.3); };
        const del = card.querySelector('.sign-del');
        del.onclick = async () => {
            if (!armed(del, 'Really delete?')) return;
            await db.del('signatures', s.id);
            renderSignatures();
        };
        box.append(card);
    }
}

function openSignatures() {
    finishEditing();
    $('sign-modal').hidden = false;
    renderSignatures().catch(() => toast('Saved signatures could not be read', true));
}
function closeSignatures() { $('sign-modal').hidden = true; }

function setSignTab(tab) {
    sign.tab = tab;
    document.querySelectorAll('.tab').forEach(t => t.classList.toggle('active', t.dataset.tab === tab));
    document.querySelectorAll('.tab-panel').forEach(p => p.hidden = p.dataset.panel !== tab);
    syncSignSave();
}

function syncSignSave() {
    $('sign-save').disabled = sign.tab === 'upload' ? !sign.result : !sign.padDirty;
}

// turns light paper transparent, judged against the brightness of the paper itself
function removeBackground(canvas, strength) {
    const ctx = canvas.getContext('2d');
    const data = ctx.getImageData(0, 0, canvas.width, canvas.height);
    const px = data.data;
    const lum = i => 0.299 * px[i] + 0.587 * px[i + 1] + 0.114 * px[i + 2];
    const histogram = new Array(256).fill(0);
    let opaque = 0;
    for (let i = 0; i < px.length; i += 4) {
        if (px[i + 3] < 128) continue;
        histogram[Math.round(lum(i))]++;
        opaque++;
    }
    let paper = 255, seen = 0;
    while (paper > 0 && (seen += histogram[paper]) < opaque * 0.3) paper--;
    const cut = paper * (0.96 - 0.4 * strength);   // above: transparent
    const solid = cut * 0.75;                      // below: fully kept
    for (let i = 0; i < px.length; i += 4) {
        const a = clamp((cut - lum(i)) / (cut - solid || 1), 0, 1);
        px[i + 3] = Math.round(px[i + 3] * a);
    }
    ctx.putImageData(data, 0, 0);
}

// crops away fully transparent margins; null if nothing is left
function trim(canvas) {
    const { width: W, height: H } = canvas;
    const px = canvas.getContext('2d').getImageData(0, 0, W, H).data;
    let x0 = W, y0 = H, x1 = -1, y1 = -1;
    for (let y = 0; y < H; y++) for (let x = 0; x < W; x++) {
        if (px[(y * W + x) * 4 + 3] > 12) {
            if (x < x0) x0 = x; if (x > x1) x1 = x;
            if (y < y0) y0 = y; if (y > y1) y1 = y;
        }
    }
    if (x1 < 0) return null;
    const pad = 6;
    x0 = Math.max(0, x0 - pad); y0 = Math.max(0, y0 - pad);
    x1 = Math.min(W - 1, x1 + pad); y1 = Math.min(H - 1, y1 + pad);
    const out = document.createElement('canvas');
    out.width = x1 - x0 + 1; out.height = y1 - y0 + 1;
    out.getContext('2d').drawImage(canvas, x0, y0, out.width, out.height, 0, 0, out.width, out.height);
    return out;
}

function processUpload() {
    $('sign-strength-wrap').hidden = !$('sign-clean').checked;
    if (!sign.source) return;
    const c = document.createElement('canvas');
    c.width = sign.source.width; c.height = sign.source.height;
    c.getContext('2d').drawImage(sign.source, 0, 0);
    if ($('sign-clean').checked) removeBackground(c, $('sign-strength').value / 100);
    sign.result = trim(c);
    const preview = $('sign-preview');
    if (sign.result) {
        const img = new Image();
        img.src = sign.result.toDataURL('image/png');
        img.alt = 'Signature preview';
        preview.replaceChildren(img);
    } else {
        preview.innerHTML = '<span>Nothing left. Lower the strength or turn background removal off.</span>';
    }
    syncSignSave();
}

async function chooseSignatureImage(file) {
    try {
        sign.source = await fileToCanvas(file, 1400);
        if (!$('sign-name').value) $('sign-name').value = file.name.replace(/\.[^.]+$/, '').slice(0, 60);
        processUpload();
    } catch (err) {
        toast(err.message, true);
    }
}

const pad = $('sign-pad'), padCtx = pad.getContext('2d');
function clearPad() {
    padCtx.clearRect(0, 0, pad.width, pad.height);
    sign.padDirty = false;
    syncSignSave();
}
pad.addEventListener('pointerdown', e => {
    e.preventDefault();
    const at = ev => {
        const r = pad.getBoundingClientRect();
        return [(ev.clientX - r.left) * pad.width / r.width, (ev.clientY - r.top) * pad.height / r.height];
    };
    padCtx.strokeStyle = padCtx.fillStyle = document.querySelector('input[name=ink]:checked').value;
    padCtx.lineWidth = 6;
    padCtx.lineCap = padCtx.lineJoin = 'round';
    let prev = at(e), mid = prev;
    padCtx.beginPath();
    padCtx.arc(prev[0], prev[1], 3, 0, Math.PI * 2);
    padCtx.fill();
    sign.padDirty = true;
    syncSignSave();
    track(e, ev => {
        const cur = at(ev);
        const next = [(prev[0] + cur[0]) / 2, (prev[1] + cur[1]) / 2];
        padCtx.beginPath();
        padCtx.moveTo(...mid);
        padCtx.quadraticCurveTo(prev[0], prev[1], next[0], next[1]);
        padCtx.stroke();
        prev = cur; mid = next;
    }, () => {
        padCtx.beginPath();
        padCtx.moveTo(...mid);
        padCtx.lineTo(...prev);
        padCtx.stroke();
    });
});

async function saveSignature() {
    const canvas = sign.tab === 'upload' ? sign.result : trim(pad);
    if (!canvas) return;
    const count = (await db.all('signatures')).length;
    try {
        await db.put('signatures', {
            id: newId(), created: Date.now(),
            name: $('sign-name').value.trim() || 'Signature ' + (count + 1),
            data: canvas.toDataURL('image/png'), w: canvas.width, h: canvas.height,
        });
    } catch (_) {
        return toast('The signature could not be saved in this browser', true);
    }
    navigator.storage?.persist?.();
    sign.source = sign.result = null;
    $('sign-name').value = '';
    $('sign-preview').innerHTML = '<span>No image chosen yet</span>';
    clearPad();
    renderSignatures();
    toast('Signature saved. Click it to place it.');
}

/* ================= Export ================= */
function hexRgb(hex) {
    const n = parseInt(hex.slice(1), 16);
    return PDFLib.rgb((n >> 16) / 255, ((n >> 8) & 255) / 255, (n & 255) / 255);
}

// for text the standard PDF fonts cannot encode (Arabic, CJK, emoji...), draw it as a picture
function textToPng(o, w, h) {
    const k = 4;
    const c = document.createElement('canvas');
    c.width = Math.ceil(w * k); c.height = Math.ceil(h * k);
    const ctx = c.getContext('2d');
    ctx.scale(k, k);
    ctx.font = `${o.bold ? 700 : 400} ${o.size}px ${FONTS[o.font].css}`;
    ctx.fillStyle = o.color;
    o.text.split('\n').forEach((line, i) => {
        const rtl = /^[^A-Za-zÀ-ɏ]*[֐-ࣿיִ-ﻼ]/.test(line);
        ctx.direction = rtl ? 'rtl' : 'ltr';
        ctx.textAlign = 'left';
        ctx.fillText(line, 0, (FONTS[o.font].baseline + i * LINE) * o.size);
    });
    return c.toDataURL('image/png');
}

async function buildPdf() {
    const { PDFDocument, StandardFonts, BlendMode, LineCapStyle } = PDFLib;
    const out = await PDFDocument.load(state.doc.bytes.slice());
    const outPages = out.getPages();
    const fonts = {}, images = {};
    const font = async name => fonts[name] ||= await out.embedFont(StandardFonts[name]);
    const image = async url => images[url] ||= url.startsWith('data:image/jpeg') ? await out.embedJpg(url) : await out.embedPng(url);

    for (let i = 0; i < state.pages.length; i++) {
        const objects = state.objects.filter(o => o.page === i);
        if (!objects.length) continue;
        const { page, h: H } = state.pages[i];
        const target = outPages[i];
        // matrix from "view space, y up" to PDF user space; covers page rotation and crop offsets
        const vp = page.getViewport({ scale: 1 });
        const origin = vp.convertToPdfPoint(0, H);
        const ux = vp.convertToPdfPoint(1, H);
        const uy = vp.convertToPdfPoint(0, H - 1);

        for (const o of objects) {
            target.pushOperators(
                PDFLib.pushGraphicsState(),
                PDFLib.concatTransformationMatrix(
                    ux[0] - origin[0], ux[1] - origin[1], uy[0] - origin[0], uy[1] - origin[1], origin[0], origin[1]),
            );
            if (o.type === 'image') {
                target.drawImage(await image(state.assets[o.asset]), { x: o.x, y: H - o.y - o.h, width: o.w, height: o.h });
            } else if (o.type === 'draw') {
                const kx = o.w / o.bw, ky = o.h / o.bh;
                target.pushOperators(PDFLib.setLineJoin(PDFLib.LineJoinStyle.Round));
                target.drawSvgPath(pathData(o.points.map(q => [o.x + q[0] * kx, o.y + q[1] * ky])), {
                    x: 0, y: H,
                    borderColor: hexRgb(o.color),
                    borderWidth: o.width * Math.sqrt(kx * ky),
                    borderOpacity: o.highlight ? 0.45 : 1,
                    borderLineCap: LineCapStyle.Round,
                    blendMode: o.highlight ? BlendMode.Multiply : BlendMode.Normal,
                });
            } else {
                const spec = FONTS[o.font];
                const f = await font(o.bold ? spec.bold : spec.regular);
                const text = o.text.replace(/\t/g, '    ').replace(/ /g, ' ');
                const lines = text.split('\n');
                let encodable = true;
                try { lines.forEach(l => f.encodeText(l)); } catch (_) { encodable = false; }
                if (encodable) {
                    lines.forEach((line, n) => line && target.drawText(line, {
                        x: o.x, y: H - o.y - (spec.baseline + n * LINE) * o.size,
                        size: o.size, font: f, color: hexRgb(o.color),
                    }));
                } else {
                    const { w, h } = boxOf(o);
                    target.drawImage(await image(textToPng(o, w, h)), { x: o.x, y: H - o.y - h, width: w, height: h });
                }
            }
            target.pushOperators(PDFLib.popGraphicsState());
        }
    }
    return out.save();
}

async function saveEdited() {
    finishEditing();
    const btn = $('save-btn');
    btn.disabled = true;
    try {
        const snapshot = JSON.stringify(state.objects);
        const bytes = await buildPdf();
        if (await download(bytes, state.doc.name.replace(/\.pdf$/i, '') + ' (edited).pdf', state.doc.path)) {
            await reader.copyMarks(bytes);
            state.saved = snapshot;
            view.write();
            reportStatus();
        }
    } catch (err) {
        console.error(err);
        toast(/encrypt/i.test(err.message)
            ? 'This PDF is encrypted, so changes cannot be saved into it. Print it to a new PDF first, then edit that copy.'
            : 'Could not save the PDF: ' + err.message, true);
    }
    btn.disabled = false;
}

// true once the file has been handed over (false if the save dialog was cancelled)
async function download(bytes, name, source) {
    if (host) {
        const saved = await host.savePdf({ bytes, name, source });
        if (saved) toast('Saved ' + saved);
        return !!saved;
    }
    const url = URL.createObjectURL(new Blob([bytes], { type: 'application/pdf' }));
    Object.assign(document.createElement('a'), { href: url, download: name }).click();
    setTimeout(() => URL.revokeObjectURL(url), 5000);
    toast('Downloaded ' + name);
    return true;
}

/* ================= Modes ================= */
function showMode(mode) {
    state.mode = mode;
    document.body.dataset.mode = mode;
    document.querySelectorAll('.mode').forEach(b => b.classList.toggle('active', b.dataset.mode === mode));
    if (location.hash !== '#' + mode) history.replaceState(null, '', '#' + mode);
}

function setMode(mode) {
    if (mode === state.mode) return showMode(mode);
    finishEditing();
    view.write();                       // remembers where we were in the mode being left
    showMode(mode);
    if (mode === 'edit' && state.pdf) {
        if (state.fit) state.zoom = fitZoom();
        applyZoom();
    }
    window.scrollTo(...state.scroll[mode]);
    syncUI();
    view.write();
}

/* ================= UI ================= */
let toastTimer;
function toast(msg, isError) {
    const t = $('toast');
    t.textContent = msg;
    t.className = 'toast' + (isError ? ' err' : '');
    t.hidden = false;
    clearTimeout(toastTimer);
    toastTimer = setTimeout(() => t.hidden = true, isError ? 7000 : 3000);
}

function setTool(tool) {
    finishEditing();
    state.tool = tool;
    if (tool !== 'select') state.selected = null;
    refreshSelection();
    syncUI();
    view.write();
}

// what the option bar edits: the selected object, otherwise the defaults of the active tool
function styleTarget() {
    const o = byId(state.selected);
    if (o) return { obj: o, kind: o.type === 'draw' ? (o.highlight ? 'highlight' : 'draw') : o.type, values: o };
    return { obj: null, kind: state.tool, values: state.style[state.tool] };
}

function syncUI() {
    const has = !!state.pdf;
    document.body.classList.toggle('has-doc', has);
    document.body.dataset.tool = state.tool;
    $('empty').hidden = has || !state.ready;
    document.title = state.doc ? state.doc.name + ' - PDF Tools' : 'PDF Tools';
    reportStatus();
    $('doc-name').textContent = state.doc?.name || '';
    $('doc-name').title = state.doc?.name || '';
    document.querySelectorAll('.tool').forEach(b => b.classList.toggle('active', b.dataset.tool === state.tool));
    $('undo-btn').disabled = !undoStack.length;
    $('redo-btn').disabled = !redoStack.length;

    const { obj, kind, values } = styleTarget();
    const shows = {
        text: ['color', 'font', 'size', 'bold'],
        draw: ['color', 'stroke'],
        highlight: ['color', 'stroke'],
    }[kind] || [];
    if (obj) shows.push('object');
    document.querySelectorAll('.opt').forEach(el => el.hidden = !shows.includes(el.dataset.for));
    $('tip').textContent = obj ? '' : {
        select: 'Click an item to move or resize it. Double-click text to edit it.',
        erase: 'Drag across drawings to erase them.',
    }[state.tool] || '';

    if (values) {
        if (values.color) {
            $('color-input').value = values.color;
            document.querySelectorAll('.swatch').forEach(s => s.classList.toggle('active', s.dataset.color === values.color));
        }
        if (values.font) $('font-select').value = values.font;
        if (values.size && document.activeElement !== $('size-input')) $('size-input').value = values.size;
        $('bold-btn').classList.toggle('on', !!values.bold);
        if (values.width) { $('stroke-input').value = values.width; $('stroke-out').textContent = values.width; }
    }
    updatePageIndicator();
}

function setStyle(key, value, final = true) {
    const { obj, kind } = styleTarget();
    const defaults = state.style[kind];
    if (defaults) defaults[key] = value;
    if (obj) {
        obj[key] = value;
        styleElement(obj);
        if (final && !state.editing) commit();
        else saveEdits();
    }
    syncUI();
    view.write();
}

SWATCHES.forEach(color => {
    const s = document.createElement('button');
    s.type = 'button';
    s.className = 'swatch';
    s.dataset.color = color;
    s.style.background = color;
    s.title = color;
    s.onclick = e => { e.preventDefault(); setStyle('color', color); };
    $('swatches').append(s);
});
// buttons in the option bar must not steal focus from a text box being typed in
document.querySelector('.options').addEventListener('mousedown', e => {
    if (e.target.closest('button')) e.preventDefault();
});
$('color-input').oninput = e => setStyle('color', e.target.value, false);
$('color-input').onchange = e => setStyle('color', e.target.value);
$('font-select').onchange = e => setStyle('font', e.target.value);
$('size-input').onchange = e => setStyle('size', clamp(+e.target.value || 16, 6, 144));
$('stroke-input').oninput = e => setStyle('width', +e.target.value, false);
$('stroke-input').onchange = e => setStyle('width', +e.target.value);
$('bold-btn').onclick = () => setStyle('bold', !styleTarget().values.bold);
$('dup-btn').onclick = duplicateSelected;
$('del-btn').onclick = deleteSelected;

document.querySelectorAll('.tool').forEach(b => b.onclick = () => setTool(b.dataset.tool));
document.querySelectorAll('.mode').forEach(b => b.onclick = () => setMode(b.dataset.mode));
window.addEventListener('hashchange', () => {
    const mode = location.hash.slice(1);
    if (state.ready && mode in state.scroll) setMode(mode);
});
$('open-btn').onclick = $('drop-zone').onclick = () => {
    if (host) return host.pickFiles();            // opens here if empty, otherwise in a new window
    // opening another file replaces this one
    if (state.objects.length && !armed($('open-btn'), 'Discard edits and open?')) return;
    $('pdf-input').click();
};
$('pdf-input').onchange = e => { const f = e.target.files[0]; e.target.value = ''; if (f) openPdfFile(f); };
$('image-btn').onclick = () => $('image-input').click();
$('image-input').onchange = e => { const f = e.target.files[0]; e.target.value = ''; if (f) addImageFile(f); };
$('sign-btn').onclick = $('manage-sign-btn').onclick = openSignatures;
$('sign-close').onclick = closeSignatures;
$('sign-modal').addEventListener('pointerdown', e => { if (e.target === $('sign-modal')) closeSignatures(); });
document.querySelectorAll('.tab').forEach(t => t.onclick = () => setSignTab(t.dataset.tab));
$('sign-file-btn').onclick = () => $('sign-input').click();
$('sign-input').onchange = e => { const f = e.target.files[0]; e.target.value = ''; if (f) chooseSignatureImage(f); };
$('sign-clean').onchange = processUpload;
$('sign-strength').oninput = processUpload;
$('pad-clear').onclick = clearPad;
$('sign-save').onclick = saveSignature;
$('undo-btn').onclick = undo;
$('redo-btn').onclick = redo;
$('save-btn').onclick = saveEdited;
$('close-btn').onclick = closeDoc;
$('zoom-in').onclick = () => setZoom(state.zoom * 1.2);
$('zoom-out').onclick = () => setZoom(state.zoom / 1.2);
$('zoom-fit').onclick = () => setZoom(0, true);

/* ---------- Drag and drop, paste ---------- */
const isPdf = f => f.type === 'application/pdf' || /\.pdf$/i.test(f.name);
window.addEventListener('dragover', e => { e.preventDefault(); document.body.classList.add('dragging'); });
window.addEventListener('dragleave', e => { if (!e.relatedTarget) document.body.classList.remove('dragging'); });
window.addEventListener('drop', e => {
    e.preventDefault();
    document.body.classList.remove('dragging');
    const file = e.dataTransfer.files[0];
    if (!file) return;
    if (state.mode === 'merge') return merger.add([...e.dataTransfer.files]);
    if (!$('sign-modal').hidden) {
        if (file.type.startsWith('image/')) { setSignTab('upload'); chooseSignatureImage(file); }
        return;
    }
    if (isPdf(file)) {
        if (host) return [...e.dataTransfer.files].filter(isPdf).forEach(f => host.openDropped(f));
        if (state.objects.length) return toast('Close the current document first, so your edits are not lost.', true);
        openPdfFile(file);
    } else if (file.type.startsWith('image/')) {
        const layer = e.target.closest?.('.page')?.querySelector('.layer');
        const index = layer && +layer.parentElement.dataset.index;
        const pt = layer && pointIn(state.pages[index], e);
        addImageFile(file, layer ? { page: index, x: pt[0], y: pt[1] } : null);
    }
});

window.addEventListener('paste', e => {
    if (state.mode !== 'edit' || state.editing || e.target.closest?.('input')) return;
    const file = [...e.clipboardData.files].find(f => f.type.startsWith('image/'));
    if (!file) return;
    e.preventDefault();
    if (!$('sign-modal').hidden) { setSignTab('upload'); chooseSignatureImage(file); }
    else addImageFile(file);
});

/* ---------- Keyboard ---------- */
window.addEventListener('keydown', e => {
    if (!$('sign-modal').hidden) { if (e.key === 'Escape') closeSignatures(); return; }
    if (state.mode !== 'edit' || !state.pdf) return;
    if (state.editing) { if (e.key === 'Escape') { e.preventDefault(); finishEditing(); } return; }
    const typing = e.target.closest?.('input, select');
    const mod = e.ctrlKey || e.metaKey, key = e.key.toLowerCase();
    if (mod) {
        if (key === 'z') { e.preventDefault(); e.shiftKey ? redo() : undo(); }
        else if (key === 'y') { e.preventDefault(); redo(); }
        else if (key === 'd') { e.preventDefault(); duplicateSelected(); }
        else if (key === 's') { e.preventDefault(); saveEdited(); }
        return;
    }
    if (typing || e.altKey) return;
    const tools = { v: 'select', t: 'text', d: 'draw', h: 'highlight', e: 'erase' };
    if (tools[key]) { e.preventDefault(); return setTool(tools[key]); }
    const o = byId(state.selected);
    if (!o) return;
    if (e.key === 'Delete' || e.key === 'Backspace') { e.preventDefault(); deleteSelected(); }
    else if (e.key === 'Escape') select(null);
    else if (e.key === 'Enter' && o.type === 'text') { e.preventDefault(); startEditing(o.id); }
    else if (e.key.startsWith('Arrow')) {
        e.preventDefault();
        const step = e.shiftKey ? 10 : 1;
        o.x += e.key === 'ArrowLeft' ? -step : e.key === 'ArrowRight' ? step : 0;
        o.y += e.key === 'ArrowUp' ? -step : e.key === 'ArrowDown' ? step : 0;
        styleElement(o);
        commit();
    }
});

/* ---------- Scroll, resize, leaving ---------- */
let scrollTimer = null, resizeTimer;
window.addEventListener('scroll', () => {
    if (!state.ready || scrollTimer) return;
    scrollTimer = setTimeout(() => { scrollTimer = null; view.write(); updatePageIndicator(); }, 150);
}, { passive: true });
window.addEventListener('resize', () => {
    clearTimeout(resizeTimer);
    resizeTimer = setTimeout(() => { if (state.mode === 'edit' && state.pdf && state.fit) setZoom(0, true); }, 150);
});
window.addEventListener('pagehide', () => {
    if (!state.ready) return;
    if (state.editing) saveEdits();
    view.write();
});

/* ================= Start ================= */
async function start() {
    history.scrollRestoration = 'manual';
    const saved = view.read();           // read before anything renders and overwrites it
    if (saved.style) for (const k in state.style) Object.assign(state.style[k], saved.style[k]);
    state.tool = saved.tool || 'select';
    state.zoom = saved.zoom || 1;
    state.fit = saved.fit !== false;
    Object.assign(state.scroll, saved.scroll);
    state.saved = saved.saved || '[]';
    reader.restore(saved);
    const asked = location.hash.slice(1);
    showMode(asked in state.scroll ? asked : saved.mode || 'edit');
    syncUI();
    try {
        await merger.restore();
    } catch (err) {
        console.error(err);
        toast('Your merge list could not be restored: ' + (err?.message || err), true);
    }
    try {
        if (params.has('fresh') && !sessionStorage.getItem('pdf-editor-started')) {
            await db.clear('session');                  // leftovers of the previous run
        }
        sessionStorage.setItem('pdf-editor-started', '1');
        const doc = await db.get('session', sk('doc'));
        if (doc) {
            const objects = (await db.get('session', sk('edits')) || []).filter(o => o.type !== 'text' || o.text.trim());
            for (const o of objects) {
                if (o.asset && !state.assets[o.asset]) state.assets[o.asset] = await db.get('session', sk('asset:' + o.asset));
            }
            const pdf = await loadPdf(doc.bytes);
            Object.assign(state, { doc, objects });
            committed = JSON.stringify(objects);
            await buildPages(pdf);
        }
    } catch (err) {
        console.error(err);
        toast('Your last document could not be restored', true);
    }
    syncUI();
    window.scrollTo(...state.scroll[state.mode]);
    state.ready = true;
    updatePageIndicator();
    if (host) {
        host.onFileWaiting(openFromDesktop);
        await openFromDesktop();
    }
}
// merge.js loads after this file, so wait for it
window.addEventListener('DOMContentLoaded', start);
