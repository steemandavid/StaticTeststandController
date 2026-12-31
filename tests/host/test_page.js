/* The calculating part of the page, in Node. A small C program makes the same file, to compare both sides */
const fs = require('fs'), assert = require('assert'), zlib = require('zlib');
const html = fs.readFileSync(__dirname + '/../../main/web/index.html', 'utf8');
const m = { exports: {} }; new Function('module', html.match(/<script id="core">([\s\S]*?)<\/script>/)[1])(m); const c = m.exports;
assert.equal(c.crc32(Buffer.from('123456789')), 0xCBF43926);
const [bin, csv, json] = process.argv.slice(2).map(f => fs.readFileSync(f)), j = JSON.parse(json);
const r = c.blocksToFrames(new Uint8Array(bin));
assert(r.ok); assert.equal(r.count, 1000); assert.equal(r.head, '{"a":1}');
const A = c.toCsv(r.frames, j).split('\n').slice(4), B = csv.toString().split('\n');
A.forEach((l, i) => assert(l === B[i], `CSV of page and firmware differ: ${l} | ${B[i]}`));
assert.deepEqual(Buffer.from(c.framesToBlocks(r.frames, r.head)), bin, 'data.bin of page and firmware differ');
const bad = new Uint8Array(bin); bad[9000] ^= 1; assert(!c.blocksToFrames(bad).ok); assert.equal(c.blocksToFrames(bad).count, 255);
assert.deepEqual(c.gaps([{ from: 0, count: 10 }, { from: 15, count: 5 }, { from: 18, count: 7 }], 30), [[10, 15], [25, 30]]);
assert.deepEqual(c.gaps([{ from: 0, count: 40 }], 30), []); assert.deepEqual(c.gaps([], 3), [[0, 3]]);
const P = [[0, 400], [400, 350], [750, 250]].map(([from, count]) => ({ from, count, data: r.frames.slice(from * 16, (from + count) * 16) }));
assert.equal(c.crc32(c.joinPieces(P, 1000)), c.crc32(r.frames));
const f = c.fit([[1000, 0], [2000, 10], [3000, 20]]); assert(Math.abs(f.zero - 1000) < 1e-6 && Math.abs(f.scale - .01) < 1e-9);
console.log('page: ok');
