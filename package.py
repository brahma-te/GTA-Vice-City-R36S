#!/usr/bin/env python3
"""Build a single self-checking Ports launcher. No Steam game data in the build."""
import argparse
from pathlib import Path
import hashlib, io, json, os, re, subprocess, zipfile

ROOT = Path(__file__).resolve().parent
SETUP = ROOT / 'setup'
V = '1.1.0'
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

def create(game, base, version=V):
    cfg = json.loads((SETUP/(game+'.json')).read_bytes())
    if cfg['game'] != game or cfg['slug'] != 'r36s_'+game:
        raise ValueError('Wrong game metadata')
    files = modules(base,game)
    files.update(hooks(game))
    core = {k:(SETUP/k).read_bytes() for k in EMBED}
    for k, raw in core.items():
        compile(raw, k, 'exec')
    payload = {**core, **files, 'manifest.json':json.dumps(
        dict(cfg=cfg, version=version, files={k:digest(v) for k,v in files.items()}),
        separators=(',',':'),sort_keys=True).encode()}
    storage = io.BytesIO()
    with zipfile.ZipFile(storage,'w') as z:
        for k in sorted(payload):
            item = zipfile.ZipInfo(k,STAMP)
            item.create_system = 3
            item.external_attr = 0o100644 << 16
            z.writestr(item,payload[k],compress_type=zipfile.ZIP_DEFLATED,compresslevel=9)
    data = storage.getvalue()
    with zipfile.ZipFile(io.BytesIO(data)) as z:
        if z.testzip() or {k:z.read(k) for k in z.namelist()} != payload:
            raise ValueError('Bad installer archive')
    shell = (SETUP/'bootstrap.sh.in').read_bytes().replace(b'@BUNDLE_SHA256@',digest(data).encode())
    if not shell.endswith(b'\n# R36S_BUNDLE\n') or shell.count(b'\n# R36S_BUNDLE\n') != 1:
        raise ValueError('Invalid bootstrap')
    return cfg['title']+' - R36S.sh', shell + data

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
    choices=sorted(p.stem for p in SETUP.glob('*.json') if p.stem in ('gta3','gtavc'))
    a=argparse.ArgumentParser()
    a.add_argument('--game',choices=choices,default=choices[0] if len(choices)==1 else None)
    a.add_argument('--base',type=Path,default=ROOT/'payload')
    a.add_argument('--output',type=Path,default=ROOT/'dist')
    x=a.parse_args()
    x.output.mkdir(parents=True,exist_ok=True)
    for game in ([x.game] if x.game else choices):
        name, blob=create(game,x.base)
        save(x.output/name,blob)
if __name__=='__main__':
    main()
