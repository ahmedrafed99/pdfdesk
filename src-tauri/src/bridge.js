// The only bridge between the page and Windows: provides the window.desktop object the page uses.
(() => {
    'use strict';
    const invoke = (cmd, args, options) => window.__TAURI_INTERNALS__.invoke(cmd, args, options);
    const sendBytes = (cmd, bytes, headers) => invoke(cmd, bytes, {
        headers: Object.fromEntries(Object.entries(headers).map(([k, v]) => [k, encodeURIComponent(v || '')])),
    });

    window.desktop = {
        async takeFile() {
            const file = await invoke('take_file');
            if (!file || file.error) return file;
            return { ...file, bytes: new Uint8Array(await invoke('take_bytes')) };
        },
        onFileWaiting: fn => { window.__fileWaiting = fn; },
        pickFiles: () => invoke('pick_files'),
        // WebView2 does not reveal the path of a dropped file, so its contents are handed over
        openDropped: async file => sendBytes('open_dropped', new Uint8Array(await file.arrayBuffer()), { name: file.name }),
        pathOf: () => '',
        savePdf: ({ bytes, name, source }) => sendBytes('save_pdf', bytes, { name, source }),
        status: ({ hasDoc, dirty }) => invoke('status', { hasDoc, dirty }),
        theme: dark => invoke('theme', { dark }),
    };

    const external = url => /^(https?|mailto):/i.test(url) && !url.startsWith(location.origin);
    window.open = url => { if (external(String(url))) invoke('open_external', { url: String(url) }); return null; };
    window.addEventListener('click', e => {
        const link = e.target.closest?.('a[href]');
        if (!link || !external(link.href)) return;
        e.preventDefault();
        window.open(link.href);
    }, true);

    window.addEventListener('keydown', e => {
        const key = e.key.toLowerCase();
        const action = key === 'f11' ? 'fullscreen' : e.ctrlKey && key === 'w' ? 'close' : e.ctrlKey && key === 'n' ? 'new' : null;
        if (!action) return;
        e.preventDefault();
        invoke('window_action', { action });
    }, true);
})();
