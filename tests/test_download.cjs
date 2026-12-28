// No third-party dependencies. Node 22+ with the standard Web Crypto and Fetch APIs.
'use strict';
const assert = require('node:assert/strict');
const test = require('node:test');
const { readFileSync } = require('node:fs');
const path = require('node:path');
const builder = require('../docs/builder.js');
const folder = path.join(__dirname, '..', 'docs');
const source = readFileSync(path.join(folder, 'v1.2.0.json'));
const site = readFileSync(path.join(folder, 'index.html'), 'utf8');
const spec = JSON.parse(source);
const input = JSON.parse(readFileSync(path.join(__dirname, '..','setup',spec.game + '.json')));

async function fixture() {
  const samples = new Map();
  const parts = [];
  const prefix = Buffer.from('#!/bin/bash\n');
  for (let i = 0; i < 8; i++) {
    const name = 'gta3/test-' + i;
    const bytes = Buffer.alloc(i+1, 65+i);
    samples.set(name,bytes);
    parts.push([name,bytes.length,await builder.sha(bytes)]);
  }
  const full = Buffer.concat([prefix,...samples.values()]);
  const m = {game:'gta3', filename:'GTA-III-R36S.sh', revision:'a'.repeat(40),
    prefix:prefix.toString('base64'), parts, size:full.length, sha256:await builder.sha(full)};
  const get = async (url, options) => {
    assert.equal(options.credentials,'omit');
    assert.equal(options.redirect,'error');
    assert.equal(options.referrerPolicy,'no-referrer');
    const base = 'https://raw.githubusercontent.com/PortsMaster-MV/PortMaster-MV-New/'+m.revision+'/ports/gta3/';
    assert.ok(url.startsWith(base));
    const name = url.slice(base.length);
    assert.ok(samples.has(name));
    const bytes = samples.get(name);
    await new Promise(resolve => setTimeout(resolve, 10 - bytes.length));
    return new Response(bytes);
  };
  return {full,m,get};
}

test('The page, manifest, build inputs and final digest agree',async () => {
  assert.ok(site.includes('data-manifest="'+await builder.sha(source)+'"'));
  assert.ok(site.includes('data-size="'+spec.size+'"'));
  assert.ok(site.includes('data-filename="'+spec.filename+'"'));
  assert.ok(site.includes('id="sum">'+spec.sha256+'</code>'));
  assert.ok(site.includes(spec.steam+'/'));
  assert.equal(spec.steam,input.steam);
  assert.deepEqual(spec.parts,Object.keys(input.port).sort().map(k=>input.port[k]));
  assert.ok(builder.validate(spec).length < 1000000);
  assert.ok(!site.includes('@@'));
});
test('Out-of-order arrivals still produce the identical file',async () => {
  const {full,m,get} = await fixture();
  const points = [];
  const stored = await builder.assemble(m,(bytes,n)=>points.push([bytes,n]),get);
  assert.deepEqual(Buffer.from(stored),full);
  assert.equal(points.length,m.parts.length+1);
  assert.deepEqual(points.at(-1),[full.length,m.parts.length]);
  points.slice(1).forEach(([bytes,n],i)=>{
    assert.ok(bytes>points[i][0]); assert.equal(n,i+1);
  });
});
test('Invalid path, wrong game, extra bytes or duplicate file are rejected',async () => {
  const {m} = await fixture();
  for (const p of ['gta3/../bad','gtavc/bad','gta3/','gta3//x','gta3/x?url=1','gta3/test-1']) {
    const copy = structuredClone(m);
    copy.parts[0][0] = p;
    assert.throws(()=>builder.validate(copy));
  }
  assert.throws(()=>builder.validate({...m,filename:'bad.sh'}));
  assert.throws(()=>builder.validate({...m,size:m.size+1}));
});
test('A damaged part or wrong final digest never produces a download',async () => {
  const {m,get} = await fixture();
  await assert.rejects(builder.assemble(m,()=>{},async()=>new Response('!')),/integrity/);
  await assert.rejects(builder.assemble({...m,sha256:'0'.repeat(64)},()=>{},get),/integrity/);
});
test('A temporary failure retries only the failed part',async () => {
  const {full,m,get} = await fixture();
  let calls=0;
  const bytes = await builder.assemble(m,()=>{},async (...args) => {
    if (++calls===1) return new Response('',{status:503});
    return get(...args);
  });
  assert.equal(calls, m.parts.length+1);
  assert.deepEqual(Buffer.from(bytes),full);
});
if (process.env.R36S_COMPARE_SCRIPT) {
  test('Every live source matches the same locally tested script',async () => {
    const local = readFileSync(process.env.R36S_COMPARE_SCRIPT);
    const bytes = await builder.assemble(spec,()=>{});
    assert.equal(bytes.length,local.length);
    assert.ok(local.equals(bytes));
    assert.equal(await builder.sha(bytes),spec.sha256);
  });
}
