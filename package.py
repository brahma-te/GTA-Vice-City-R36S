#!/usr/bin/env python3
"""Build a single self-checking Ports launcher. No Steam game data in the build."""
import argparse, base64
from pathlib import Path
import hashlib, io, json, os, re, subprocess, zipfile

ROOT = Path(__file__).resolve().parent
SETUP = ROOT / 'setup'
V = '1.2.0'
PORT_REV = '6b01f95ab00cda379192cef71230ad75a044d3c5'
EMBED = ('i18n.py', 'installer.py', 'menu.py', 'pad_exit.py', 'start.py')
STAMP = (2026, 12, 1, 0, 0, 0)

def digest(data):
    return hashlib.sha256(data).hexdigest()

def modules(base, game):
    paths = {
        'libs/libgta-davos.so': base/game/'libgta-davos.so',
        'libs/libgta-davos-vulkan.so': base/'vulkan/libgta-davos.so',
        'r36s/try-vulkan': base/'try-vulkan'
    }
    data = {k: p.read_bytes() for k, p in paths.items()}
    for name, raw in data.items():
        if not (raw[:6] == b'\x7fELF\x02\x01' and raw[18:20] == b'\xb7\0' and len(raw) < 3_000_000):
            raise ValueError('Expected a release ARM64 file ' + name)
    if any(name in data['libs/libgta-davos.so'] for name in (b'libvulkan.so', b'libshaderc.so')):
        raise ValueError('Unexpected Vulkan dependency')
    return data

def hooks(game):
    flags = json.loads((SETUP/'flags.json').read_bytes())[game]
    template = (SETUP/'run.sh.in').read_text(encoding='utf-8')
    engine = 're3' if game == 'gta3' else 'reVC'
    data = {}
    for mode, lib in (('opengl','libgta-davos.so'),('vulkan','libgta-davos-vulkan.so')):
        if not re.fullmatch(r'VKT_[A-Z_0-9]+=[0-9]+(?: VKT_[A-Z_0-9]+=[0-9]+)*',flags[mode]):
            raise ValueError('Renderer profile')
        script = template.replace('@ENGINE@',engine).replace('@VAR@',engine.upper())
        script = script.replace('@LIB@',lib).replace('@FLAGS@',flags[mode])
        if re.search(r'@[A-Z_]+@',script) or script.count('LD_PRELOAD=') != 1:
            raise ValueError('Launch template')
        if os.name == 'posix':
            subprocess.run(['bash','-n'],input=script.encode(),check=True)
        data['r36s/'+mode+'.run'] = script.encode()
    return data

def port_members(cfg, archive=None):
    """The builder and the browser use the same pinned content and ordering."""
    url, size, sig = cfg['archive']
    expected = ('https://github.com/PortsMaster-MV/PortMaster-MV-New/releases/download/'
                '2025-10-07_1242/' + cfg['game'] + '.zip')
    if url != expected or not 0 < size < 16000000:
        raise ValueError('Unexpected PortMaster source')
    if archive is not None:
        raw = archive.read_bytes()
    else:
        import urllib.request
        with urllib.request.urlopen(url, timeout=60) as request:
            if not request.geturl().startswith('https://'):
                raise ValueError('HTTPS required')
            raw = request.read(size + 1)
    if len(raw) != size or digest(raw) != sig:
        raise ValueError('Wrong PortMaster archive')
    payload = []
    seen = set()
    with zipfile.ZipFile(io.BytesIO(raw)) as z:
        if len(z.namelist()) != len(set(z.namelist())):
            raise ValueError('Duplicate archive member')
        for rel, (path, count, checksum) in sorted(cfg['port'].items()):
            if (not path.startswith(cfg['game'] + '/') or not safe_path(path)
                    or not safe_path(rel) or path in seen):
                raise ValueError('Unsafe or duplicate member')
            seen.add(path)
            if not 0 < count < 24000000 or z.getinfo(path).file_size != count:
                raise ValueError('Unexpected size for ' + path)
            data = z.read(path)
            if digest(data) != checksum:
                raise ValueError('Bad component ' + path)
            payload.append(data)
    if not payload:
        raise ValueError('Empty runtime')
    return payload

def safe_path(path):
    return bool(re.fullmatch(r'[a-zA-Z0-9_.-]+(?:/[a-zA-Z0-9_.-]+)*', path)
                and all(part not in ('.', '..') for part in path.split('/')))

def setup_section(cfg, files):
    core = {k:(SETUP/k).read_bytes() for k in EMBED}
    for k, raw in core.items():
        compile(raw, k, 'exec')
    # Only the build machine needs the reference to the source archive.
    target = {k:v for k,v in cfg.items() if k != 'archive'}
    meta = dict(cfg=target, version=V, files={k:digest(v) for k,v in files.items()})
    payload = {**core, **files, 'manifest.json':json.dumps(
        meta, separators=(',',':'), sort_keys=True).encode()}
    storage = io.BytesIO()
    with zipfile.ZipFile(storage,'w') as z:
        for k in sorted(payload):
            item = zipfile.ZipInfo(k, STAMP)
            item.create_system = 3
            item.external_attr = 0o100644 << 16
            z.writestr(item,payload[k],compress_type=zipfile.ZIP_DEFLATED,compresslevel=9)
    data = storage.getvalue()
    with zipfile.ZipFile(io.BytesIO(data)) as z:
        if z.testzip() or {k:z.read(k) for k in z.namelist()} != payload:
            raise ValueError('Bad installer archive')
    template = (SETUP/'bootstrap.sh.in').read_bytes().replace(b'@BUNDLE_SHA256@',digest(data).encode())
    parts = (b'@HEADER_BYTES@', b'@BUNDLE_BYTES@', b'@TOTAL_BYTES@')
    for key in parts:
        if template.count(key) != 1:
            raise ValueError('Malformed size placeholder')
    start = len(template)
    total = start + len(data) + sum(v[1] for v in cfg['port'].values())
    for key,n in zip(parts, (start,len(data),total)):
        template = template.replace(key, str(n).encode().rjust(len(key)))
    if len(template) != start or not template.endswith(b'\n# R36S_BUNDLE\n'):
        raise ValueError('Invalid bootstrap')
    return template + data

def create(game, base, archive=None):
    cfg = json.loads((SETUP/(game+'.json')).read_bytes())
    if cfg['game'] != game or cfg['slug'] != 'r36s_'+game:
        raise ValueError('Wrong game metadata')
    files = {**modules(base, game), **hooks(game)}
    prefix = setup_section(cfg,files)
    pieces = port_members(cfg,archive)
    data = b''.join([prefix,*pieces])
    name = cfg['title'].replace(' ','-') + '-R36S.sh'
    # The public recipe includes only our own installer and the source manifest.
    recipe = dict(version=V, filename=name, title=cfg['title'], steam=cfg['steam'],
                  game=game, size=len(data), sha256=digest(data),
                  revision=PORT_REV, prefix=base64.b64encode(prefix).decode('ascii'),
                  parts=[e for _,e in sorted(cfg['port'].items())])
    return name, data, recipe

def save(path, data):
    if path.exists():
        if path.read_bytes() != data:
            raise ValueError('Use an empty output folder for a different build ' + str(path))
    else:
        with path.open('xb') as f:
            f.write(data)
    if path.suffix=='.sh' and os.name=='posix':
        path.chmod(0o755)
    if path.read_bytes()!=data:
        raise ValueError(str(path))
    print(digest(data), path.name)

def main():
    choices = sorted(p.stem for p in SETUP.glob('*.json') if p.stem in ('gta3','gtavc'))
    a = argparse.ArgumentParser()
    a.add_argument('--game', choices=choices, default=choices[0] if len(choices)==1 else None)
    a.add_argument('--base', type=Path, default=ROOT/'payload')
    a.add_argument('--output', type=Path, default=ROOT/'dist')
    a.add_argument('--archive', type=Path, help='Use a locally cached, pinned build input')
    a.add_argument('--site', type=Path, help='Write the browser download recipe here')
    x = a.parse_args()
    if not x.game:
        a.error('Choose a game')
    name, blob, recipe = create(x.game,x.base,x.archive)
    x.output.mkdir(parents=True,exist_ok=True)
    save(x.output/name,blob)
    save(x.output/'SHA256SUMS.txt',(digest(blob)+'  '+name+'\n').encode())
    if x.site:
        x.site.mkdir(parents=True,exist_ok=True)
        save(x.site/('v'+V+'.json'),(json.dumps(recipe,sort_keys=True,separators=(',',':'))+'\n').encode())

if __name__ == '__main__':
    main()
