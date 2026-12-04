'use strict';

// The Merge tab. Shares db, toast, armed, openPdfFile, setMode and $ with pdf-editor.js.
const merger = (() => {
    let files = [];            // { id, name, size, pageCount, rotation, bytes }
    let busy = false;
    const list = $('merge-list');

    const fmtSize = b => b < 1024 ? b + ' B'
        : b < 1024 ** 2 ? (b / 1024).toFixed(1) + ' KB'
        : (b / 1024 ** 2).toFixed(1) + ' MB';

    // the order, names and rotations; each file's bytes are stored once under their own key
    function saveList() {
        return db.put('merge', files.map(({ bytes, ...meta }) => meta), 'list')
            .catch(() => toast('Could not save the merge list in this browser', true));
    }

    async function add(newFiles) {
        const pdfs = newFiles.filter(isPdf);
        if (pdfs.length < newFiles.length) toast('Only PDF files can be merged', true);
        for (const file of pdfs) {
            try {
                const bytes = new Uint8Array(await file.arrayBuffer());
                let pageCount = '?';
                try {
                    pageCount = (await PDFLib.PDFDocument.load(bytes, { ignoreEncryption: true })).getPageCount();
                } catch (_) {}
                const entry = { id: newId(), name: file.name, size: file.size, pageCount, rotation: 0, bytes };
                files.push(entry);
                append(entry);
                sync();
                await db.put('merge', bytes, 'file:' + entry.id)
                    .catch(() => toast(file.name + ' is too large to keep after a refresh', true));
                await saveList();
            } catch (err) {
                toast('Could not read ' + file.name + ': ' + err.message, true);
            }
        }
    }

    function append(entry) {
        const card = document.createElement('div');
        card.className = 'pdf-card';
        card.dataset.id = entry.id;
        card.innerHTML = `
            <div class="drag-handle" title="Drag to reorder">⠿</div>
            <div class="thumb"><span>…</span></div>
            <div class="pdf-info">
                <div class="pdf-name"></div>
                <div class="pdf-meta"></div>
            </div>
            <div class="rotate-ctrl">
                <button class="rot-btn rot-left" title="Rotate 90° left">↺</button>
                <span class="rot-label"></span>
                <button class="rot-btn rot-right" title="Rotate 90° right">↻</button>
            </div>
            <div class="order-badge"></div>
            <button class="remove-btn" title="Remove">✕</button>`;
        const name = card.querySelector('.pdf-name');
        name.textContent = name.title = entry.name;
        card.querySelector('.pdf-meta').textContent =
            `${fmtSize(entry.size)}  ·  ${entry.pageCount} page${entry.pageCount === 1 ? '' : 's'}`;
        card.querySelector('.rot-label').textContent = entry.rotation + '°';
        card.querySelector('.remove-btn').onclick = () => remove(entry.id);
        card.querySelector('.rot-left').onclick = () => rotate(entry, card, -90);
        card.querySelector('.rot-right').onclick = () => rotate(entry, card, 90);
        list.append(card);
        renderThumb(entry, card);
    }

    async function renderThumb(entry, card) {
        const box = card.querySelector('.thumb');
        try {
            const pdf = await pdfjsLib.getDocument({ data: entry.bytes.slice(), isEvalSupported: false }).promise;
            const page = await pdf.getPage(1);
            const base = page.getViewport({ scale: 1 });
            const vp = page.getViewport({ scale: Math.min(50 / base.width, 66 / base.height) });
            const canvas = document.createElement('canvas');
            canvas.width = Math.round(vp.width);
            canvas.height = Math.round(vp.height);
            await page.render({ canvasContext: canvas.getContext('2d'), viewport: vp }).promise;
            pdf.destroy();
            box.replaceChildren(canvas);
            turnThumb(entry, card);
        } catch (_) {
            box.innerHTML = '<span>PDF</span>';
        }
    }

    function turnThumb(entry, card) {
        const canvas = card.querySelector('.thumb canvas');
        if (!canvas) return;
        // on its side the thumbnail has to shrink to stay inside the 50×66 box
        const scale = entry.rotation % 180 ? Math.min(50 / canvas.height, 66 / canvas.width) : 1;
        canvas.style.transform = `rotate(${entry.rotation}deg) scale(${scale})`;
    }

    function rotate(entry, card, delta) {
        entry.rotation = (entry.rotation + delta + 360) % 360;
        card.querySelector('.rot-label').textContent = entry.rotation + '°';
        turnThumb(entry, card);
        setStatus('');
        saveList();
    }

    function remove(id) {
        files = files.filter(f => f.id !== id);
        list.querySelector(`[data-id="${id}"]`)?.remove();
        sync();
        saveList();
        db.del('merge', 'file:' + id);
    }

    function clear() {
        files = [];
        list.replaceChildren();
        sync();
        db.clear('merge');
    }

    function sync() {
        setStatus('');
        list.querySelectorAll('.order-badge').forEach((b, i) => b.textContent = i + 1);
        $('merge-actions').hidden = !files.length;
        $('merge-btn').disabled = $('merge-edit-btn').disabled = busy || files.length < 2;
    }

    function setStatus(msg, type) {
        const el = $('merge-status');
        el.textContent = msg;
        el.className = 'status-msg' + (type ? ' ' + type : '');
    }

    async function merge() {
        const merged = await PDFLib.PDFDocument.create();
        for (const entry of files) {
            const src = await PDFLib.PDFDocument.load(entry.bytes.slice(), { ignoreEncryption: true });
            for (const page of await merged.copyPages(src, src.getPageIndices())) {
                if (entry.rotation) page.setRotation(PDFLib.degrees((page.getRotation().angle + entry.rotation) % 360));
                merged.addPage(page);
            }
        }
        return merged.save();
    }

    async function run(then) {
        busy = true;
        sync();
        setStatus('Merging…', 'working');
        try {
            const count = files.length;
            const bytes = await merge();
            busy = false;
            sync();
            await then(bytes);
            setStatus(`✓ Merged ${count} files (${fmtSize(bytes.length)})`, 'ok');
        } catch (err) {
            busy = false;
            sync();
            setStatus('Error: ' + err.message, 'err');
        }
    }

    async function restore() {
        for (const meta of await db.get('merge', 'list') || []) {
            const bytes = await db.get('merge', 'file:' + meta.id);
            if (!bytes) continue;
            const entry = { ...meta, bytes };
            files.push(entry);
            append(entry);
        }
        sync();
    }

    new Sortable(list, {
        animation: 150,
        handle: '.drag-handle',
        ghostClass: 'sortable-ghost',
        chosenClass: 'sortable-chosen',
        onEnd(evt) {
            files.splice(evt.newIndex, 0, files.splice(evt.oldIndex, 1)[0]);
            sync();
            saveList();
        },
    });

    $('merge-drop').onclick = () => $('merge-input').click();
    $('merge-input').onchange = e => { const chosen = [...e.target.files]; e.target.value = ''; add(chosen); };
    $('merge-clear-btn').onclick = clear;
    $('merge-btn').onclick = () => run(bytes => download(bytes, 'merged.pdf'));
    $('merge-edit-btn').onclick = () => {
        if (state.objects.length && !armed($('merge-edit-btn'), 'Discard current edits?')) return;
        run(async bytes => {
            setMode('edit');
            await openPdfFile(new File([bytes], 'merged.pdf', { type: 'application/pdf' }));
        });
    };

    return { add, restore };
})();
