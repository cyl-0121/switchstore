// tools/check-text.js
// Verifies that every CJK character used in UI strings has a glyph in the
// generated 16x16 font.  Run after editing source/ or server data.
//
//   node tools/check-text.js
const fs = require('fs');
const path = require('path');

const root = path.join(__dirname, '..');
const cjkHeader = fs.readFileSync(path.join(root, 'source', 'font_cjk.h'), 'utf8');

// Collect codepoints present in the font table.
const uniBlock = cjkHeader.slice(
  cjkHeader.indexOf('FontCjkUnicode[FONT_CJK_COUNT] = {') + 36,
  cjkHeader.indexOf('};', cjkHeader.indexOf('FontCjkUnicode'))
);
const glyphSet = new Set(
  uniBlock
    .split(',')
    .map((t) => t.trim())
    .filter((t) => /^0x[0-9A-Fa-f]+$/.test(t))
    .map((t) => parseInt(t, 16))
);

const files = [];
function walk(dir) {
  for (const e of fs.readdirSync(dir, { withFileTypes: true })) {
    const p = path.join(dir, e.name);
    if (e.isDirectory()) {
      if (e.name === '.cache' || e.name === 'node_modules' || e.name === '.git') continue;
      walk(p);
    } else if (/\.(cpp|hpp|json)$/.test(e.name) && !e.name.startsWith('font_')) {
      files.push(p);
    }
  }
}
walk(root);
// Only the catalogue JSON feeds strings into the UI; skip the rest.
for (let i = files.length - 1; i >= 0; i--) {
  if (files[i].endsWith('.json') && !files[i].includes(`${path.sep}server${path.sep}data${path.sep}`)) {
    files.splice(i, 1);
  }
}

const missing = new Map(); // codepoint -> [file list]
for (const f of files) {
  let text;
  try { text = fs.readFileSync(f, 'utf8'); } catch { continue; }
  for (const ch of text) {
    const cp = ch.codePointAt(0);
    // CJK ranges + fullwidth punctuation we care about.
    const isCjk =
      (cp >= 0x2e80 && cp <= 0x9fff) ||
      (cp >= 0xf900 && cp <= 0xfaff) ||
      (cp >= 0xfe30 && cp <= 0xfe4f) ||
      (cp >= 0xff00 && cp <= 0xffef) ||
      (cp >= 0x3000 && cp <= 0x303f);
    if (!isCjk) continue;
    if (!glyphSet.has(cp)) {
      const rel = path.relative(root, f);
      if (!missing.has(cp)) missing.set(cp, new Set());
      missing.get(cp).add(rel);
    }
  }
}

if (missing.size === 0) {
  console.log(`OK - all CJK characters are covered (font has ${glyphSet.size} glyphs, scanned ${files.length} files)`);
  process.exit(0);
}

console.log(`MISSING ${missing.size} character(s):`);
for (const [cp, where] of [...missing.entries()].sort((a, b) => a[0] - b[0])) {
  console.log(`  U+${cp.toString(16).toUpperCase().padStart(4, '0')} '${String.fromCodePoint(cp)}'  <- ${[...where].join(', ')}`);
}
process.exit(1);
