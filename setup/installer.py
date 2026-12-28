"""Install only user-owned Steam files plus a verified PortMaster runtime."""
from pathlib import Path, PurePosixPath
from i18n import language, tr
import hashlib, io, json, os, re, shutil, ssl, stat, time, urllib.parse, urllib.request, zipfile

class SetupError(Exception):
    pass

def require(value, message):
    if not value:
        raise SetupError(message)

def sha(raw):
    return hashlib.sha256(raw).hexdigest()

def path_key(name):
    p = PurePosixPath(name)
    require(p.parts and p.as_posix() == name and not p.is_absolute() and '..' not in p.parts
            and not any(ch in name for ch in ('\\', ':', '\0', '\n', '\r')), tr('bad_path'))
    return name

def plain(file, directory=False):
    try:
        mode = file.lstat().st_mode
        return (stat.S_ISDIR(mode) if directory else stat.S_ISREG(mode)) and file.resolve() == file
    except (OSError, RuntimeError):
        return False

def stream_hash(path, output=None, progress=None):
    total = 0
    h = hashlib.sha256()
    require(plain(path), tr('regular', path.name))
    with path.open('rb') as f:
        for part in iter(lambda: f.read(524288), b''):
            h.update(part)
            total += len(part)
            if output is not None:
                require(output.write(part) == len(part), tr('write_card'))
            if progress:
                progress(len(part))
    return [total, h.hexdigest()]

def sync_dir(path):
    fd = os.open(path, os.O_RDONLY | os.O_DIRECTORY)
    try:
        os.fsync(fd)
    finally:
        os.close(fd)

def put(path, raw, mode=0o644):
    require(not os.path.lexists(path) and path.resolve() == path, tr('exists', path.name))
    path.parent.mkdir(parents=True, exist_ok=True)
    with path.open('xb') as w:
        require(w.write(raw) == len(raw), tr('short_write'))
        w.flush()
        os.fsync(w.fileno())
    if mode & 0o111 and not os.access(path, os.X_OK):
        path.chmod(mode)
    require(stream_hash(path) == [len(raw), sha(raw)], tr('bad_write', path.name))

def encoded(obj):
    return (json.dumps(obj, ensure_ascii=False, sort_keys=True, indent=2) + '\n').encode()

QUALITY = {
    'VideoMode': dict(Width='640', Height='480', Depth='32', Windowed='0'),
    'Display': dict(DrawDistance='1.800000', PedDensity='3.400000', CarDensity='3.400000'),
    'Graphics': dict(VSync='1', FrameLimiter='0', MultiSampling='0', MotionBlur='0',
                     ColourFilter='2', VehiclePipeline='1', NeoRimLight='1',
                     NeoLightMaps='1', NeoRoadGloss='1'),
    'Rendering': dict(NewRenderer='1')
}

def max_quality(template):
    # Do not normalize user settings on subsequent launches.
    src = template.decode('utf-8-sig')
    newline = '\r\n' if '\r\n' in src else '\n'
    lines = src.splitlines()
    for section, values in QUALITY.items():
        label = '[' + section + ']'
        require(lines.count(label) == 1, tr('section', label))
        first = lines.index(label) + 1
        last = next((i for i in range(first, len(lines)) if lines[i].strip().startswith('[')), len(lines))
        add = []
        for k, v in values.items():
            hits = [i for i in range(first, last) if lines[i].split('=', 1)[0].strip() == k]
            require(len(hits) <= 1, tr('duplicate', k))
            if hits:
                lines[hits[0]] = k + '=' + v
            else:
                add.append(k + '=' + v)
        lines[first:first] = add
    return (newline.join(lines) + newline).encode('utf-8')

# Native re3/reVC joystick button numbers for the R36S, not SDL raw IDs.
# Only the new installation receives these. Keep the PC keyboard bindings.
PAD = {
    'PED_CYCLE_WEAPON_RIGHT': 6,
    'PED_CYCLE_WEAPON_LEFT': 5,
    'GO_FORWARD': 13,
    'GO_BACK': 15,
    'GO_LEFT': 16,
    'GO_RIGHT': 14,
    'PED_SNIPER_ZOOM_IN': 3,
    'PED_SNIPER_ZOOM_OUT': 2,
    'VEHICLE_ENTER_EXIT': 4,
    'CAMERA_CHANGE_VIEW_ALL_SITUATIONS': 9,
    'PED_JUMPING': 3,
    'PED_SPRINT': 2,
    'PED_LOOKBEHIND': 11,
    'VEHICLE_FIREWEAPON': 1,
    'VEHICLE_ACCELERATE': 2,
    'VEHICLE_BRAKE': 3,
    'VEHICLE_CHANGE_RADIO_STATION': 7,
    'VEHICLE_HORN': 10,
    'TOGGLE_SUBMISSIONS': 11,
    'VEHICLE_HANDBRAKE': 8,
    'VEHICLE_LOOKLEFT': 5,
    'VEHICLE_LOOKRIGHT': 6,
}

def controller_profile(template):
    raw = template.decode('utf-8')
    lines = raw.splitlines()
    newline = '\r\n' if '\r\n' in raw else '\n'
    bindings = dict(PAD)
    if any(line.startswith('PED_DUCK=') for line in lines):
        bindings.update(PED_FIREWEAPON=1, PED_DUCK=10, PED_ANSWER_PHONE=7, PED_LOCK_TARGET=8)
    else:
        bindings.update(PED_FIREWEAPON=8, PED_CENTER_CAMERA_BEHIND_PLAYER=7, PED_LOCK_TARGET=7)
    require(lines.count('PadButtonsInited=0') == 1 and 'joy:' not in raw, tr('pad_profile'))
    lines[lines.index('PadButtonsInited=0')] = 'PadButtonsInited=16'
    for key, value in bindings.items():
        ids = [i for i,s in enumerate(lines) if s.startswith(key+'=')]
        require(len(ids) == 1, tr('pad_key', key))
        i = ids[0]
        lines[i] += ('' if lines[i].endswith('=') else ',') + 'joy:' + str(value)
    return (newline.join(lines) + newline).encode()

def scan_steam(root, cfg):
    folder = root / cfg['steam']
    note = tr('classic', cfg['title'], cfg['appid'])
    require(plain(folder, True), note + ' ' + tr('beside', cfg['steam']))
    # The remaster has a different engine and package layout. Reject it
    # even if the directory was renamed to the original Steam name.
    if any(p.name.casefold() in ('gameface', 'engine') and p.is_dir() for p in folder.iterdir()):
        raise SetupError(note)
    found = {}
    expected = {name.casefold(): name for name in cfg['data']}
    require(len(expected) == len(cfg['data']), tr('ambiguous'))
    for d, folders, files in os.walk(folder, followlinks=False):
        for name in files:
            p = Path(d) / name
            rel = p.relative_to(folder).as_posix().casefold()
            if rel not in expected:
                continue
            key = expected[rel]
            require(key not in found and plain(p), tr('check_file', key))
            require(p.stat().st_size == cfg['data'][key][0], note + ' ' + tr('wrong_size', key))
            found[key] = p
    missing = set(cfg['data']) - found.keys()
    if missing:
        raise SetupError(note + ' ' + tr('missing', len(missing), min(missing)))
    return found

def exact(path, attrs):
    require(plain(path) and path.stat().st_size == attrs[0] and stream_hash(path) == attrs,
            tr('hash', path.name))

def port_files(root, cfg, sources, progress):
    # No launchers or DLLs from the PC are executed. Only the exact pinned
    # member names and checksums are accepted. Never extract an entire ZIP.
    url, n, signature = cfg['archive']
    local = root / (cfg['game'] + '.zip')
    if 'port.zip' in sources:
        raw = sources['port.zip']
        origin = 'bundle'
    elif os.path.lexists(local):
        exact(local, [n, signature])
        raw = local.read_bytes()
        origin = 'local ZIP'
    else:
        progress(4, tr('download'))
        require(url.startswith('https://github.com/PortsMaster-MV/PortMaster-MV-New/releases/download/'),
                tr('port_url'))
        try:
            req = urllib.request.Request(url, headers={'User-Agent': 'R36S-Steam-Setup/1.0'})
            with urllib.request.urlopen(req, timeout=40, context=ssl.create_default_context()) as r:
                require(urllib.parse.urlsplit(r.geturl()).scheme == 'https', tr('https'))
                raw = r.read(n + 1)
        except (OSError, ValueError) as exc:
            raise SetupError(tr('connect', cfg['game'])) from exc
        origin = 'PortMaster'
    require(len(raw) == n and sha(raw) == signature, tr('port_version'))
    files = {}
    with zipfile.ZipFile(io.BytesIO(raw)) as z:
        require(len(z.namelist()) == len(set(z.namelist())), tr('port_names'))
        for rel, (member, size, key) in cfg['port'].items():
            path_key(rel)
            entry = z.getinfo(member)
            require(entry.file_size == size and size < 24000000, tr('port_size', rel))
            data = z.read(entry)
            require(sha(data) == key, tr('broken', member))
            files[rel] = data
    return files, origin

def resolve_names(cfg):
    folder_names = {}
    merged = {}
    for rel in list(cfg['data']) + list(cfg['port']):
        path_key(rel)
        parts = rel.split('/')
        for i in range(len(parts) - 1):
            k = '/'.join(parts[:i+1]).casefold()
            parts[i] = folder_names.setdefault(k, parts[i])
        merged.setdefault(rel.casefold(), '/'.join(parts))
    return merged

def fingerprints(cfg, files):
    names = resolve_names(cfg)
    checks = {names[k.casefold()]: v for k, v in cfg['data'].items()}
    for name, (_, n, checksum) in cfg['port'].items():
        if name != cfg['engine'] + '.ini':
            checks[names[name.casefold()]] = [n, checksum]
    for name, data in files.items():
        checks[path_key(name)] = [len(data), sha(data)]
    return checks

def validate(root, cfg, files, deep=False, progress=lambda *_: None, mode=None):
    require(plain(root, True) and plain(root / 'r36s.json'), tr('missing_port', cfg['slug']))
    info = json.loads((root / 'r36s.json').read_bytes())
    require(info['engine'] == cfg['engine'] and info['source'] == cfg['steam'] and
            info['layout'] in ('auto', 'both'), tr('profile'))
    paths = fingerprints(cfg, files)
    keys = list(paths) if deep else [cfg['engine'], *files.keys()]
    if not deep and mode is not None:
        primary = 'opengl' if mode == 'auto' else mode
        keys = [cfg['engine'], 'r36s/' + primary + '.run',
                'libs/libgta-davos' + ('-vulkan' if primary == 'vulkan' else '') + '.so']
    total = sum(paths[k][0] for k in keys)
    done = 0
    for key in keys:
        exact(root / key, paths[key])
        done += paths[key][0]
        if deep:
            progress(62 + int(33 * done / total), tr('check_written'))
    require(plain(root / (cfg['engine'] + '.ini')) and plain(root / 'userfiles', True),
            tr('save_dir'))
    require(os.access(root / cfg['engine'], os.X_OK), tr('no_exec'))
    return info

def fresh_install(root, cfg, bundle, files, layout, version, progress):
    target = root / cfg['slug']
    require(not os.path.lexists(target), tr('dir_exists', cfg['slug']))
    progress(2, tr('checking'))
    source = scan_steam(root, cfg)
    total = sum(n for n, _ in cfg['data'].values())
    require(shutil.disk_usage(root).free > total + 128 * 1024 * 1024, tr('space'))
    runtime, origin = port_files(root, cfg, bundle, progress)
    names = resolve_names(cfg)
    replaced = {k.casefold() for k in runtime}
    stage = root / ('.' + cfg['slug'] + '-setup-' + os.urandom(6).hex())
    stage.mkdir(mode=0o700)
    try:
        done = 0
        def copied(n):
            nonlocal done
            done += n
            progress(7 + int(54 * done / total), tr('copy'))
        for rel, attrs in cfg['data'].items():
            if rel.casefold() in replaced:
                check = stream_hash(source[rel], progress=copied)
            else:
                path = stage / names[rel.casefold()]
                path.parent.mkdir(parents=True, exist_ok=True)
                with path.open('xb') as output:
                    check = stream_hash(source[rel], output, copied)
            require(check == attrs, tr('build', cfg['steam_build'], rel))
        for rel, data in runtime.items():
            if rel == cfg['engine'] + '.ini':
                data = controller_profile(max_quality(data))
            put(stage / names[rel.casefold()], data, 0o755 if rel == cfg['engine'] else 0o644)
        (stage / 'userfiles').mkdir()
        for key, data in files.items():
            put(stage / path_key(key), data, 0o755 if key.endswith(('.run', '/try-vulkan')) else 0o644)
        info = dict(layout=layout, language=language(), engine=cfg['engine'],
                    source=cfg['steam'], build=cfg['steam_build'],
                    version=version, origin=origin, copied=len(cfg['data']), port_sha256=cfg['archive'][2])
        put(stage / 'r36s.json', encoded(info))
        require(validate(stage, cfg, files, True, progress) == info, tr('verify_failed'))
        sync_dir(stage)
        require(not os.path.lexists(target), tr('race'))
        stage.rename(target)
        sync_dir(root)
    finally:
        # Only this invocation's never-published stage can be cleaned here.
        if plain(stage, True) and stage.parent == root:
            shutil.rmtree(stage)
    return info
