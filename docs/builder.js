/* Build in the user's browser. The handheld never has to fetch a component. */
'use strict';
const R36SBuilder = (() => {
  const base = 'https://raw.githubusercontent.com/PortsMaster-MV/PortMaster-MV-New/';
  const shaPattern = /^[a-f0-9]{64}$/;
  async function sha(bytes) {
    const digest = await crypto.subtle.digest('SHA-256', bytes);
    return Array.from(new Uint8Array(digest), n => n.toString(16).padStart(2, '0')).join('');
  }
  function validate(m) {
    const good = {gta3:'GTA-III-R36S.sh', gtavc:'GTA-Vice-City-R36S.sh'};
    if (!['gta3', 'gtavc'].includes(m.game) || m.filename !== good[m.game] ||
        !/^[0-9a-f]{40}$/.test(m.revision) || !shaPattern.test(m.sha256) ||
        !Array.isArray(m.parts) || m.parts.length < 1 || m.parts.length > 64 ||
        !Number.isSafeInteger(m.size) || m.size <= 0 || m.size > 64000000)
      throw Error('manifest');
    const paths = new Set();
    for (const [path, n, hash] of m.parts) {
      const segments = path.split('/');
      if (paths.has(path) || segments.shift() !== m.game || !segments.length ||
          segments.some(s => !/^[A-Za-z0-9._-]+$/.test(s) || s === '.' || s === '..') ||
          !Number.isSafeInteger(n) || n <= 0 || n >= 24000000 || !shaPattern.test(hash))
        throw Error('manifest');
      paths.add(path);
    }
    const prefix = Uint8Array.from(atob(m.prefix), c => c.charCodeAt(0));
    if (m.parts.reduce((n,p) => n + p[1],prefix.length) !== m.size)
      throw Error('length');
    return prefix;
  }
  async function read(url, expected, hash, get = fetch) {
    const controller = new AbortController();
    const timer = setTimeout(() => controller.abort(), 45000);
    try {
      const res = await get(url, {signal:controller.signal, credentials:'omit',
        referrerPolicy:'no-referrer', redirect:'error'});
      if (!res.ok) throw Error('network');
      const bytes = new Uint8Array(await res.arrayBuffer());
      if ((expected && bytes.length !== expected) || (await sha(bytes)) !== hash)
        throw Error('integrity');
      return bytes;
    } finally {
      clearTimeout(timer);
    }
  }
  async function assemble(m, notify, get = fetch) {
    const prefix = validate(m);
    const bytes = new Uint8Array(m.size);
    bytes.set(prefix);
    let pos = prefix.length, cursor = 0, count = 0, done = prefix.length, failure;
    const items = m.parts.map(([path,n,hash]) => {
      const start = pos;
      pos += n;
      return {url:base + m.revision + '/ports/' + m.game + '/' + path, n, hash, start};
    });
    notify(done,count);
    async function worker() {
      while (!failure && cursor < items.length) {
        const item = items[cursor++];
        for (let attempt=0; attempt < 3 && !failure; attempt++) {
          try {
            const buf = await read(item.url, item.n, item.hash, get);
            if (failure) return;
            bytes.set(buf, item.start);
            done += item.n;
            notify(done, ++count);
            break;
          } catch (error) {
            if (attempt === 2 || error.message === 'integrity') {
              failure = error;
              return;
            }
            await new Promise(resolve => setTimeout(resolve, 450 * (attempt + 1)));
          }
        }
      }
    }
    await Promise.all(Array.from({length:5}, worker));
    if (failure) throw failure;
    if (done !== m.size || count !== items.length || (await sha(bytes)) !== m.sha256)
      throw Error('integrity');
    return bytes;
  }
  return {read, assemble, validate, sha};
})();
if (typeof module !== 'undefined') module.exports = R36SBuilder;
