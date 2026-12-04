// Copies the browser libraries from node_modules into src/vendor/ so the app works offline.
// Run from the repo root after changing a library version:  node tools/vendor.js
'use strict';
const fs = require('fs');
const path = require('path');

const root = path.join(__dirname, '..');
const copy = (from, to) => fs.cpSync(path.join(root, 'node_modules', from), path.join(root, 'src', 'vendor', to), { recursive: true });

copy('pdfjs-dist/build/pdf.min.js', 'pdf.min.js');
copy('pdfjs-dist/build/pdf.worker.min.js', 'pdf.worker.min.js');
copy('pdfjs-dist/cmaps', 'cmaps');
copy('pdfjs-dist/standard_fonts', 'standard_fonts');
copy('pdf-lib/dist/pdf-lib.min.js', 'pdf-lib.min.js');
copy('sortablejs/Sortable.min.js', 'Sortable.min.js');
console.log('src/vendor/ updated');
