// tools/convert-repo.js
// 把 HB App Store 的社区索引 (repo.json) 转换成 SwitchShop 的 catalog.json。
//
//   node tools/convert-repo.js [输入] [输出]
//
// 默认：
//   输入 server/data/repo.json
//   输出 server/data/catalog.json
//
// 下载地址规则（经实测）：https://switch.cdn.fortheusers.org/packages/<name>/<binary>
const fs = require('fs');
const path = require('path');

const root = path.join(__dirname, '..');
const inFile = process.argv[2] || path.join(root, 'server', 'data', 'repo.json');
const outFile = process.argv[3] || path.join(root, 'server', 'data', 'catalog.json');

const CDN = 'https://switch.cdn.fortheusers.org/packages/';

// 社区分类 -> 本商店分类
const CATEGORY_MAP = {
  game: 'game',
  tool: 'tool',
  emu: 'emulator',
  theme: 'theme',
  // 其余统一归到 other，避免出现“进不去的分类”
  _misc: 'other',
  misc: 'other',
  advanced: 'other',
  legacy: 'other',
  demo: 'other',
  concept: 'other',
  'n/a': 'other',
};

function sanitizeId(name) {
  return String(name)
    .toLowerCase()
    .replace(/[^a-z0-9._-]+/g, '-')
    .replace(/-+/g, '-')
    .replace(/^-|-$/g, '')
    .slice(0, 48) || 'app';
}

function baseName(binary) {
  const p = String(binary).split('/');
  return p[p.length - 1] || 'app.nro';
}

// 把 /switch/A B/C D.nro 这类路径逐段百分号编码，空格等字符不能裸奔在 URL 里
function encodePath(binary) {
  return String(binary)
    .replace(/^\/+/, '')
    .split('/')
    .filter((s) => s.length > 0)
    .map((s) => encodeURIComponent(s))
    .join('/');
}

const raw = JSON.parse(fs.readFileSync(inFile, 'utf8'));
if (!raw.packages || !Array.isArray(raw.packages)) {
  console.error('输入文件缺少 packages 数组');
  process.exit(1);
}

const usedIds = new Map();
const apps = [];

for (const p of raw.packages) {
  if (!p || !p.name || !p.binary) continue;
  if (!/\.nro$/i.test(p.binary)) continue; // 只收 nro
  if (!p.filesize || p.filesize <= 0) continue;

  let id = sanitizeId(p.name);
  if (usedIds.has(id)) {
    let n = 2;
    while (usedIds.has(`${id}-${n}`)) n++;
    id = `${id}-${n}`;
  }
  usedIds.set(id, true);

  const category = CATEGORY_MAP[p.category] || 'other';
  const desc = String(p.description || '').replace(/\s+/g, ' ').trim();

  apps.push({
    id,
    name: String(p.title || p.name).trim(),
    author: String(p.author || '未知').trim(),
    version: String(p.version || '1.0').replace(/\s+/g, ' ').slice(0, 40).trim(),
    category,
    desc: desc.slice(0, 220),
    size: Math.trunc(Number(p.filesize) || 0),
    url: CDN + encodeURIComponent(String(p.name)) + '/' + encodePath(p.binary),
    filename: baseName(p.binary),
    homepage: String(p.url || '').trim(),
  });
}

// 按名称排序，让列表在“全部”分类下也好看
apps.sort((a, b) => a.name.localeCompare(b.name, 'en'));

const catalog = {
  shop: 'SwitchShop 社区商店',
  version: 1,
  updated: new Date().toISOString().slice(0, 10),
  apps,
};

const json = JSON.stringify(catalog, null, 2);
fs.writeFileSync(outFile, json, 'utf8');

const stat = fs.statSync(outFile);
const byCat = {};
apps.forEach((a) => (byCat[a.category] = (byCat[a.category] || 0) + 1));

console.log(`输入: ${raw.packages.length} 个包`);
console.log(`输出: ${apps.length} 个应用 -> ${path.relative(root, outFile)}`);
console.log(`大小: ${(stat.size / 1024).toFixed(1)} KB`);
console.log('分类:', JSON.stringify(byCat));
console.log('示例:');
apps.slice(0, 3).forEach((a) => {
  console.log(`  ${a.id} | ${a.name} | ${a.category} | v${a.version} | ${a.size} B`);
  console.log(`    ${a.url}`);
});
