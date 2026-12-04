'use strict';

// Dark mode: the interface, and optionally the PDF pages themselves. Remembered across restarts.
// Loaded first so the window never flashes light.
(() => {
    const system = matchMedia('(prefers-color-scheme: dark)').matches;
    const theme = { dark: system, pages: true };
    try { Object.assign(theme, JSON.parse(localStorage.getItem('pdf-tools-theme'))); } catch (_) {}

    function show() {
        const root = document.documentElement;
        root.classList.toggle('dark', theme.dark);
        root.classList.toggle('dark-pages', theme.dark && theme.pages);
        window.desktop?.theme(theme.dark);
        const button = document.getElementById('theme-btn');
        if (!button) return;
        button.textContent = theme.dark ? '☀ Light' : '🌙 Dark';
        const pages = document.getElementById('pages-btn');
        pages.hidden = !theme.dark;
        pages.classList.toggle('on', theme.pages);
    }

    function flip(key) {
        theme[key] = !theme[key];
        try { localStorage.setItem('pdf-tools-theme', JSON.stringify(theme)); } catch (_) {}
        show();
    }

    show();
    document.addEventListener('DOMContentLoaded', () => {
        document.getElementById('theme-btn').onclick = () => flip('dark');
        document.getElementById('pages-btn').onclick = () => flip('pages');
        show();
    });
})();
