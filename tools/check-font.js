// Quick sanity check for the generated bitmap font headers.
// Parses source/font_cjk.h + source/font_ascii.h and prints sample glyphs.
//   node tools/check-font.js
const fs = require('fs');
const path = require('path');

const dir = path.join(__dirname, '..', 'source');
const cjk = fs.readFileSync(path.join(dir, 'font_cjk.h'), 'utf8');
const ascii = fs.readFileSync(path.join(dir, 'font_ascii.h'), 'utf8');

const nums = (s) =>
  s
    .split(',')
    .map((t) => t.trim())
    .filter(Boolean)
    .map((t) => {
      if (!/^0x[0-9A-Fa-f]+$/.test(t)) throw new Error('bad token: ' + t);
      return parseInt(t, 16);
    });

// --- CJK --------------------------------------------------------------------
const uniStart = cjk.indexOf('FontCjkUnicode[FONT_CJK_COUNT] = {') + 36;
const unicode = nums(cjk.slice(uniStart, cjk.indexOf('};', uniStart)));

const glyphStart = cjk.indexOf('FontCjkGlyphs[FONT_CJK_COUNT][32] = {') + 42;
const glyphBlock = cjk.slice(glyphStart, cjk.indexOf('};', glyphStart));
const glyphs = glyphBlock
  .split('},')
  .map((r) => r.replace(/[{]/g, ''))
  .filter((r) => r.trim())
  .map((r) => nums(r));

console.log('CJK: unicode=' + unicode.length + ' glyphs=' + glyphs.length);
console.log('sorted?', unicode.every((v, i) => i === 0 || unicode[i - 1] < v));
console.log('range: U+' + unicode[0].toString(16) + ' .. U+' + unicode[unicode.length - 1].toString(16));

function show(code, label) {
  const idx = unicode.indexOf(code);
  if (idx < 0) {
    console.log('--- ' + label + ' U+' + code.toString(16) + ' -> NOT IN FONT');
    return;
  }
  const g = glyphs[idx];
  if (!g || g.length !== 32) {
    console.log('--- ' + label + ' bad glyph length ' + (g && g.length));
    return;
  }
  const rows = [];
  for (let y = 0; y < 16; y++) {
    const hi = g[y * 2], lo = g[y * 2 + 1];
    let line = '';
    for (let x = 0; x < 16; x++) {
      const bits = x < 8 ? hi : lo;
      const bit = x < 8 ? x : x - 8;
      line += (bits >> (7 - bit)) & 1 ? '#' : '.';
    }
    rows.push(line);
  }
  console.log('--- ' + label + ' U+' + code.toString(16) + ' (idx ' + idx + ') ---');
  console.log(rows.join('\n'));
}

['商', '店', '下', '载', '已', '安', '装', '，', '。'].forEach((ch) => show(ch.codePointAt(0), ch));

// --- ASCII ------------------------------------------------------------------
const aStart = ascii.indexOf('FontAsciiGlyphs[FONT_ASCII_COUNT][16] = {') + 42;
const aBlock = ascii.slice(aStart, ascii.indexOf('};', aStart));
const aGlyphs = aBlock
  .split(/},\s*\/\*/)
  .map((r) => r.replace(/[{}\/\*].*$/s, ''))
  .map((r) => r.trim())
  .filter((r) => r.length > 0)
  .map((r) => nums(r.replace(/^[^{]*\{/, '')));

console.log('ASCII rows=' + aGlyphs.length + ' (expected 95)');
['A', 'g', '0', '/'].forEach((ch) => {
  const g = aGlyphs[ch.charCodeAt(0) - 32];
  if (!g || g.length !== 16) {
    console.log('ascii "' + ch + '" missing or malformed');
    return;
  }
  console.log('--- ascii "' + ch + '" ---');
  const rows = [];
  for (let y = 0; y < 16; y++) {
    let line = '';
    for (let x = 0; x < 8; x++) line += ((g[y] >> (7 - x)) & 1) ? '#' : '.';
    rows.push(line);
  }
  console.log(rows.join('\n'));
});
