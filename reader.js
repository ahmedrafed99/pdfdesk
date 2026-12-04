'use strict';

// Reading features: selectable text, links, find, sidebar (pages, contents, bookmarks), page jump, print.
// Shares $, state, db, view, toast and friends with pdf-editor.js.
const reader = (() => {
    const side = { open: false, tab: 'pages' };
    const find = { open: false, query: '', hits: [], at: -1, run: 0 };
    let marks = [];            // bookmarks of the open document: { page, label }
    let markKey = null;
    let texts = [];            // per page: promise of the pdf.js text content

    /* ---------- Text layer and links ---------- */
    const textOf = i => texts[i] ||= state.pages[i].page.getTextContent();

    async function decorate(p, i) {
        if (p.decorated) return;
        p.decorated = true;
        try {
            const content = await textOf(i);
            const divs = [], strings = [];
            p.el.style.setProperty('--scale-factor', state.zoom);
            await pdfjsLib.renderTextLayer({
                textContentSource: content, container: p.text,
                viewport: p.page.getViewport({ scale: state.zoom }),
                textDivs: divs, textContentItemsStr: strings,
            }).promise;
            p.divs = divs;
            paintHits();
            await addLinks(p);
        } catch (err) {
            p.decorated = false;
            console.error(err);
        }
    }

    async function addLinks(p) {
        const vp = p.page.getViewport({ scale: 1 });
        for (const note of await p.page.getAnnotations()) {
            if (note.subtype !== 'Link' || !(note.url || note.dest)) continue;
            const [x1, y1, x2, y2] = vp.convertToViewportRectangle(note.rect);
            const a = document.createElement('a');
            Object.assign(a.style, {
                left: Math.min(x1, x2) / p.w * 100 + '%', top: Math.min(y1, y2) / p.h * 100 + '%',
                width: Math.abs(x2 - x1) / p.w * 100 + '%', height: Math.abs(y2 - y1) / p.h * 100 + '%',
            });
            if (note.url) { a.href = note.url; a.target = '_blank'; a.rel = 'noopener noreferrer'; a.title = note.url; }
            else { a.href = '#edit'; a.onclick = e => { e.preventDefault(); goToDest(note.dest); }; }
            p.links.append(a);
        }
    }

    /* ---------- Moving around ---------- */
    function goToPage(i) {
        const p = state.pages[clamp(i, 0, state.pages.length - 1)];
        if (!p) return;
        window.scrollTo(window.scrollX, p.el.getBoundingClientRect().top + window.scrollY - $('topbar').offsetHeight - 10);
        updatePageIndicator();
    }

    async function goToDest(dest) {
        try {
            const target = typeof dest === 'string' ? await state.pdf.getDestination(dest) : dest;
            const ref = target[0];
            goToPage(typeof ref === 'object' ? await state.pdf.getPageIndex(ref) : ref);
        } catch (err) {
            console.error(err);
        }
    }

    /* ---------- Bookmarks (kept per document, across restarts) ---------- */
    // the file's own content identifies it, so renaming or moving it keeps the bookmarks
    const keyOf = async bytes => Array.from(new Uint8Array(await crypto.subtle.digest('SHA-256', bytes)),
        b => b.toString(16).padStart(2, '0')).join('');
    // a saved copy is a new file: give it the same bookmarks
    const copyMarks = async bytes => marks.length && db.put('bookmarks', marks, await keyOf(bytes));

    const saveMarks = () => db.put('bookmarks', marks, markKey)
        .catch(() => toast('Could not save the bookmark', true));

    function toggleMark(page = currentPageIndex()) {
        if (!state.pdf) return;
        const i = marks.findIndex(m => m.page === page);
        if (i >= 0) marks.splice(i, 1);
        else {
            marks.push({ page, label: 'Page ' + (page + 1) });
            marks.sort((a, b) => a.page - b.page);
        }
        saveMarks();
        showMarks();
        toast(i >= 0 ? `Bookmark removed from page ${page + 1}` : `Page ${page + 1} bookmarked`);
    }

    function showMarks() {
        const box = $('mark-list');
        box.replaceChildren();
        if (!marks.length) box.innerHTML = '<p class="none">No bookmarks yet. Press Ctrl+B to bookmark the page you are reading.</p>';
        for (const m of marks) {
            const row = document.createElement('div');
            row.className = 'mark';
            row.innerHTML = '<button class="mark-go"></button><input maxlength="80" aria-label="Bookmark name"><button class="mark-del" title="Remove bookmark">✕</button>';
            const go = row.querySelector('.mark-go');
            go.textContent = m.page + 1;
            go.title = 'Go to page ' + (m.page + 1);
            go.onclick = () => goToPage(m.page);
            const name = row.querySelector('input');
            name.value = m.label;
            name.onchange = () => { m.label = name.value.trim() || 'Page ' + (m.page + 1); name.value = m.label; saveMarks(); };
            name.onkeydown = e => { if (e.key === 'Enter') { name.blur(); goToPage(m.page); } };
            row.querySelector('.mark-del').onclick = () => toggleMark(m.page);
            box.append(row);
        }
        state.pages.forEach((p, i) => {
            const on = marks.some(m => m.page === i);
            p.ribbon.classList.toggle('on', on);
            p.ribbon.title = on ? 'Remove bookmark' : 'Bookmark this page';
        });
        syncMarkButton();
    }

    function syncMarkButton() {
        const on = !!state.pdf && marks.some(m => m.page === currentPageIndex());
        $('mark-btn').classList.toggle('on', on);
        $('mark-btn').textContent = on ? '★ Bookmarked' : '☆ Bookmark';
    }

    /* ---------- Sidebar ---------- */
    const thumbs = new IntersectionObserver(entries => {
        for (const e of entries) if (e.isIntersecting) {
            thumbs.unobserve(e.target);
            drawThumb(+e.target.dataset.index, e.target.querySelector('canvas'));
        }
    }, { root: $('thumb-list'), rootMargin: '300px 0px' });

    async function drawThumb(i, canvas) {
        const p = state.pages[i];
        if (!p) return;
        const vp = p.page.getViewport({ scale: 120 / p.w * Math.min(window.devicePixelRatio || 1, 2) });
        canvas.width = Math.round(vp.width);
        canvas.height = Math.round(vp.height);
        try { await p.page.render({ canvasContext: canvas.getContext('2d'), viewport: vp }).promise; }
        catch (err) { if (err?.name !== 'RenderingCancelledException') console.error(err); }
    }

    function buildThumbs() {
        thumbs.disconnect();
        $('thumb-list').replaceChildren(...state.pages.map((p, i) => {
            const b = document.createElement('button');
            b.className = 'thumb-page';
            b.dataset.index = i;
            const canvas = document.createElement('canvas');
            canvas.style.aspectRatio = `${p.w} / ${p.h}`;
            b.append(canvas, i + 1);
            b.onclick = () => goToPage(i);
            return b;
        }));
        [...$('thumb-list').children].forEach(b => thumbs.observe(b));
    }

    async function buildOutline(pdf) {
        const box = $('outline-list');
        box.replaceChildren();
        const outline = await pdf.getOutline().catch(() => null);
        if (pdf !== state.pdf) return;
        if (!outline?.length) { box.innerHTML = '<p class="none">This PDF has no table of contents.</p>'; return; }
        const add = (items, depth) => items.forEach(item => {
            const b = document.createElement('button');
            b.className = 'outline-item';
            b.style.paddingLeft = 8 + depth * 14 + 'px';
            b.textContent = b.title = item.title;
            b.onclick = () => item.url ? window.open(item.url, '_blank', 'noopener') : item.dest && goToDest(item.dest);
            box.append(b);
            add(item.items || [], depth + 1);
        });
        add(outline, 0);
    }

    function showSide() {
        document.body.classList.toggle('side-open', side.open);
        $('side-btn').classList.toggle('on', side.open);
        document.querySelectorAll('.side-tab').forEach(t => t.classList.toggle('active', t.dataset.side === side.tab));
        document.querySelectorAll('.side-panel').forEach(p => p.hidden = p.dataset.side !== side.tab);
        document.documentElement.style.setProperty('--top', $('topbar').offsetHeight + 'px');
    }

    function setSide(open, tab = side.tab) {
        const resized = open !== side.open;
        Object.assign(side, { open, tab });
        showSide();
        if (resized && state.pdf && state.fit) setZoom(0, true);
        markCurrent();
        view.write();
    }

    function markCurrent() {
        if (!state.pages.length) return;
        const i = currentPageIndex();
        [...$('thumb-list').children].forEach((b, n) => b.classList.toggle('current', n === i));
        if (side.open && side.tab === 'pages') $('thumb-list').children[i]?.scrollIntoView({ block: 'nearest' });
    }

    // called whenever the page being read may have changed
    function onPage() {
        syncMarkButton();
        markCurrent();
    }

    /* ---------- Find ---------- */
    // the page's text as one string, and where each text item starts in it
    async function pageText(i) {
        const starts = [];
        let all = '';
        for (const item of (await textOf(i)).items) {
            if (item.str === undefined) continue;
            starts.push(all.length);
            all += item.str + (item.hasEOL ? ' ' : '');
        }
        return { all: all.toLowerCase(), starts };
    }

    async function search(keepPlace) {
        const run = ++find.run;
        const query = find.query.toLowerCase();
        find.hits = [];
        find.at = -1;
        paintHits();
        if (!query || !state.pdf) { $('find-count').textContent = ''; return; }
        $('find-count').textContent = '…';
        for (let i = 0; i < state.pages.length; i++) {
            const { all, starts } = await pageText(i);
            if (run !== find.run) return;
            for (let at = all.indexOf(query); at >= 0; at = all.indexOf(query, at + query.length)) {
                find.hits.push({ page: i, from: at, to: at + query.length, starts });
            }
        }
        if (!find.hits.length) { $('find-count').textContent = 'No results'; return; }
        const here = currentPageIndex();
        find.at = Math.max(0, find.hits.findIndex(h => h.page >= here));
        showHit(!keepPlace);
    }

    function rangeOf(hit) {
        const divs = state.pages[hit.page]?.divs;
        if (!divs) return null;
        const point = offset => {
            let n = hit.starts.length - 1;
            while (n > 0 && hit.starts[n] > offset) n--;
            const node = divs[n]?.firstChild;
            return node && [node, Math.min(offset - hit.starts[n], node.length)];
        };
        const a = point(hit.from), b = point(hit.to - 1);
        if (!a || !b) return null;
        const range = new Range();
        range.setStart(...a);
        range.setEnd(b[0], Math.min(b[1] + 1, b[0].length));
        return range;
    }

    function paintHits() {
        CSS.highlights?.delete('find');
        CSS.highlights?.delete('find-current');
        if (!find.open || !find.hits.length || !CSS.highlights) return;
        const others = find.hits.filter((_, n) => n !== find.at).map(rangeOf).filter(Boolean);
        CSS.highlights.set('find', new Highlight(...others));
        const current = find.hits[find.at] && rangeOf(find.hits[find.at]);
        if (current) CSS.highlights.set('find-current', new Highlight(current));
    }

    async function showHit(scroll = true) {
        const hit = find.hits[find.at];
        if (!hit) return;
        $('find-count').textContent = `${find.at + 1} / ${find.hits.length}`;
        const p = state.pages[hit.page];
        if (scroll) {
            if (!p.divs) goToPage(hit.page);
            p.decorated ? null : await decorate(p, hit.page);
            for (let n = 0; n < 40 && !p.divs; n++) await new Promise(r => setTimeout(r, 25));
            const range = rangeOf(hit);
            if (range) {
                const r = range.getBoundingClientRect();
                window.scrollBy(0, r.top - window.innerHeight / 2);
            }
        }
        paintHits();
    }

    function step(by) {
        if (!find.hits.length) return;
        find.at = (find.at + by + find.hits.length) % find.hits.length;
        showHit();
    }

    function openFind() {
        if (!state.pdf) return;
        find.open = true;
        $('find-bar').hidden = false;
        $('find-input').select();
        $('find-input').focus();
        if (find.query) search(true);
        view.write();
    }

    function closeFind() {
        find.open = false;
        find.run++;
        $('find-bar').hidden = true;
        paintHits();
        view.write();
    }

    /* ---------- Print ---------- */
    let printing = false;
    async function print() {
        if (!state.pdf || printing) return;
        finishEditing();
        printing = true;
        toast('Preparing to print…');
        const root = $('print-root');
        let copy = null;
        try {
            if (state.objects.length) copy = await loadPdf(await buildPdf());
            const pdf = copy || state.pdf;
            root.replaceChildren();
            for (let i = 1; i <= pdf.numPages; i++) {
                const page = await pdf.getPage(i);
                const vp = page.getViewport({ scale: 150 / 72 });
                const canvas = document.createElement('canvas');
                canvas.width = Math.round(vp.width);
                canvas.height = Math.round(vp.height);
                await page.render({ canvasContext: canvas.getContext('2d'), viewport: vp, intent: 'print' }).promise;
                const img = new Image();
                img.src = canvas.toDataURL('image/jpeg', 0.92);
                await img.decode();
                root.append(img);
            }
            $('toast').hidden = true;
            window.print();
        } catch (err) {
            console.error(err);
            toast('Could not print: ' + err.message, true);
        }
        copy?.destroy();
        printing = false;
    }
    window.addEventListener('afterprint', () => $('print-root').replaceChildren());

    /* ---------- Lifecycle ---------- */
    async function opened() {
        const pdf = state.pdf;
        texts = [];
        marks = [];
        find.hits = [];
        buildThumbs();
        buildOutline(pdf);
        try {
            markKey = await keyOf(state.doc.bytes);
            marks = await db.get('bookmarks', markKey) || [];
        }
        catch (err) { console.error(err); }
        marks = marks.filter(m => m.page < state.pages.length);
        showMarks();
        showSide();
        if (find.open) { $('find-bar').hidden = false; search(true); }
    }

    function closed() {
        marks = []; texts = []; markKey = null;
        thumbs.disconnect();
        $('thumb-list').replaceChildren();
        $('outline-list').replaceChildren();
        find.query = $('find-input').value = '';
        closeFind();
    }

    const saved = () => ({ side: { ...side }, find: { open: find.open, query: find.query } });
    function restore(v) {
        Object.assign(side, v.side);
        Object.assign(find, v.find);
        $('find-input').value = find.query;
        showSide();
    }

    /* ---------- Controls ---------- */
    $('side-btn').onclick = () => setSide(!side.open);
    document.querySelectorAll('.side-tab').forEach(t => t.onclick = () => setSide(true, t.dataset.side));
    $('mark-btn').onclick = () => toggleMark();
    $('mark-add').onclick = () => toggleMark();
    $('find-btn').onclick = openFind;
    $('print-btn').onclick = print;
    $('find-close').onclick = closeFind;
    $('find-next').onclick = () => step(1);
    $('find-prev').onclick = () => step(-1);
    let findTimer;
    $('find-input').oninput = e => {
        find.query = e.target.value;
        clearTimeout(findTimer);
        findTimer = setTimeout(() => { search(); view.write(); }, 200);
    };
    $('find-input').onkeydown = e => {
        if (e.key === 'Enter') { e.preventDefault(); step(e.shiftKey ? -1 : 1); }
        else if (e.key === 'Escape') { e.preventDefault(); e.stopPropagation(); closeFind(); }
    };
    $('page-input').onchange = e => { goToPage((parseInt(e.target.value, 10) || 1) - 1); e.target.blur(); };
    $('page-input').onfocus = e => e.target.select();

    window.addEventListener('keydown', e => {
        if (state.mode !== 'edit' || !$('sign-modal').hidden || !$('pass-modal').hidden) return;
        const mod = e.ctrlKey || e.metaKey, key = e.key.toLowerCase();
        const take = fn => { e.preventDefault(); e.stopImmediatePropagation(); fn(); };
        if (mod && key === 'o') return take(() => $('open-btn').click());
        if (!state.pdf) return;
        if (mod && key === 'f') return take(openFind);
        if (mod && key === 'p') return take(print);
        if (mod && key === 'b') return take(() => toggleMark());
        if (mod && (key === '=' || key === '+')) return take(() => setZoom(state.zoom * 1.2));
        if (mod && key === '-') return take(() => setZoom(state.zoom / 1.2));
        if (mod && key === '0') return take(() => setZoom(0, true));
        if (key === 'f3') return take(() => find.open ? step(e.shiftKey ? -1 : 1) : openFind());
        if (state.editing || mod || e.target.closest?.('input, select')) return;
        if (key === 'escape' && find.open) return take(closeFind);
        if (state.selected) return;
        if (key === 'arrowleft') take(() => goToPage(currentPageIndex() - 1));
        else if (key === 'arrowright') take(() => goToPage(currentPageIndex() + 1));
        else if (key === 'home') take(() => goToPage(0));
        else if (key === 'end') take(() => goToPage(state.pages.length - 1));
    }, true);

    // Ctrl + mouse wheel (and trackpad pinch) zooms the document instead of the window
    let wheelZoom = 0, wheelFrame = 0;
    window.addEventListener('wheel', e => {
        if (!e.ctrlKey || state.mode !== 'edit' || !state.pdf) return;
        e.preventDefault();
        wheelZoom = (wheelZoom || state.zoom) * Math.exp(-clamp(e.deltaY, -100, 100) / 500);
        wheelFrame ||= requestAnimationFrame(() => { setZoom(wheelZoom); wheelZoom = wheelFrame = 0; });
    }, { passive: false });

    new ResizeObserver(() => document.documentElement.style.setProperty('--top', $('topbar').offsetHeight + 'px'))
        .observe($('topbar'));

    return { decorate, opened, closed, onPage, saved, restore, toggleMark, copyMarks };
})();
