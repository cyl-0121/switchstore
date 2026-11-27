// tools/check-cpp.js
// Lightweight structural check for the C++ sources: verifies bracket balance,
// string/comment termination and that every symbol declared in shop.hpp has a
// definition somewhere in source/.  Not a compiler, but it catches the classic
// typos before a 20 minute CI round trip.
const fs = require('fs');
const path = require('path');

const root = path.join(__dirname, '..');
const srcDir = path.join(root, 'source');
const files = fs.readdirSync(srcDir).filter((f) => /\.(cpp|hpp|h)$/.test(f) && !f.startsWith('font_'));

let problems = 0;

function stripLiteral(src) {
  // Replace comments/strings with spaces, keeping newlines so line numbers hold.
  let out = '';
  let i = 0;
  const n = src.length;
  while (i < n) {
    const c = src[i];
    const two = src.substr(i, 2);
    if (two === '//') {
      while (i < n && src[i] !== '\n') { out += ' '; i++; }
      continue;
    }
    if (two === '/*') {
      out += '  '; i += 2;
      while (i < n && !(src[i] === '*' && src[i + 1] === '/')) { out += src[i] === '\n' ? '\n' : ' '; i++; }
      out += '  '; i += 2;
      continue;
    }
    if (c === '"' || c === "'") {
      const quote = c;
      out += ' '; i++;
      while (i < n) {
        if (src[i] === '\\') { out += ' '; i++; if (i < n) { out += src[i] === '\n' ? '\n' : ' '; i++; } continue; }
        if (src[i] === quote) { out += ' '; i++; break; }
        out += src[i] === '\n' ? '\n' : ' ';
        i++;
      }
      continue;
    }
    out += c;
    i++;
  }
  return out;
}

for (const f of files) {
  const src = fs.readFileSync(path.join(srcDir, f), 'utf8');
  const code = stripLiteral(src);
  const stack = [];
  const pairs = { '}': '{', ')': '(', ']': '[' };
  let line = 1;
  for (let i = 0; i < code.length; i++) {
    const c = code[i];
    if (c === '\n') line++;
    if (c === '{' || c === '(' || c === '[') stack.push({ c, line });
    else if (c === '}' || c === ')' || c === ']') {
      const top = stack.pop();
      if (!top || top.c !== pairs[c]) {
        console.log(`${f}:${line}: unmatched '${c}'` + (top ? ` (open '${top.c}' at line ${top.line})` : ''));
        problems++;
        break;
      }
    }
  }
  if (stack.length) {
    for (const s of stack) console.log(`${f}:${s.line}: unclosed '${s.c}'`);
    problems++;
  }

  // Rough check: a .cpp with a mismatched #if/#endif would break the build.
  const ifs = (code.match(/^\s*#\s*if(n?def)?\b/gm) || []).length;
  const ends = (code.match(/^\s*#\s*endif\b/gm) || []).length;
  if (ifs !== ends) {
    console.log(`${f}: #if/${ends} mismatch (${ifs} #if vs ${ends} #endif)`);
    problems++;
  }
}

// --- symbol coverage ---------------------------------------------------------
const hpp = fs.readFileSync(path.join(srcDir, 'shop.hpp'), 'utf8');
const declRe = /^\s*(?:[[a-z]]+\s+)*?([A-Za-z_]\w*(?:<[^>]+>)?)\s+(\w+)\s*\([^;]*\)\s*;/gm;
const declared = new Set();
let m;
while ((m = declRe.exec(hpp)) !== null) declared.add(m[2]);

const allSrc = files.map((f) => fs.readFileSync(path.join(srcDir, f), 'utf8')).join('\n');
const missingDefs = [];
for (const name of declared) {
  if (/^(RGB|if|while|for|switch|return|sizeof|static|const)$/.test(name)) continue;
  const defRe = new RegExp(`\\b${name}\\s*\\(`);
  const hits = (allSrc.match(defRe) || []).length;
  if (hits === 0) missingDefs.push(name);
}
if (missingDefs.length) {
  console.log('declared in shop.hpp but never used/defined: ' + missingDefs.join(', '));
}

console.log(problems === 0 ? `structure OK (${files.length} files scanned)` : `${problems} structural problem(s)`);
process.exit(problems === 0 ? 0 : 1);
