"""First-run setup, verified shortcuts and per-launch renderer selection."""
import argparse, contextlib, fcntl, json, os, shlex, subprocess, sys, time
from pathlib import Path
from installer import (SetupError, exact, fresh_install, path_key, plain, put,
                       require, scan_steam, sha, sync_dir, validate)
from menu import Display
from i18n import LANGUAGES, system_language, tr, use
from pad_exit import watch

LABELS = {'opengl': 'OpenGL ES', 'vulkan': 'Vulkan'}

def arguments(args):
    # Resolve language before constructing the main help and arguments.
    lang_parser = argparse.ArgumentParser(add_help=False, allow_abbrev=False)
    lang_parser.add_argument('--lang', choices=LANGUAGES)
    use(lang_parser.parse_known_args(args)[0].lang or system_language())
    p = argparse.ArgumentParser(description=tr('help'), allow_abbrev=False)
    p.add_argument('--lang', choices=LANGUAGES, help=tr('lang_help'))
    actions = p.add_mutually_exclusive_group()
    for option in ('install', 'verify', 'detect', 'check'):
        actions.add_argument('--' + option, action='store_true', help=tr(option + '_help'))
    p.add_argument('--layout', choices=('auto','both'), help=tr('layout_help'))
    p.add_argument('--backend', choices=('auto','opengl','vulkan'), default='auto', help=tr('backend_help'))
    return p.parse_args(args)

@contextlib.contextmanager
def exclusive(root):
    fd = os.open(root, os.O_RDONLY | os.O_DIRECTORY)
    try:
        try:
            fcntl.flock(fd, fcntl.LOCK_EX | fcntl.LOCK_NB)
        except BlockingIOError as exc:
            raise SetupError(tr('busy')) from exc
        yield
    finally:
        os.close(fd)

def shortcuts(root, cfg):
    result = {}
    for mode, label in LABELS.items():
        rel = cfg['slug'] + '/r36s/launcher.bin'
        text = ('#!/bin/bash\n'
                'root=$(cd -- "$(dirname -- "$0")" && pwd -P) || exit 22\n'
                'exec /bin/bash "$root/' + rel + '" --backend ' + mode + ' "$@"\n')
        result[root / (cfg['title'] + ' - ' + label + '.sh')] = text.encode()
    return result

def check_links(root, cfg, origin):
    for path, content in shortcuts(root, cfg).items():
        require(path != origin, tr('filename'))
        if os.path.lexists(path):
            exact(path, [len(content), sha(content)])

def ensure(path, content, mode):
    if not os.path.lexists(path):
        put(path, content, mode)
    exact(path, [len(content), sha(content)])

def publish(root, target, cfg, origin):
    # Both shortcuts execute the identical verified installer. On interruption
    # the original .sh remains usable until both links and its backup are safe.
    check_links(root, cfg, origin)
    saved = target / 'r36s' / 'launcher.bin'
    content = origin.read_bytes()
    ensure(saved, content, 0o644)
    sync_dir(saved.parent)
    for path, raw in shortcuts(root, cfg).items():
        ensure(path, raw, 0o755)
    sync_dir(root)
    if saved != origin:
        exact(origin, [len(content), sha(content)])
        exact(saved, [len(content), sha(content)])
        origin.unlink()
        sync_dir(root)

def detect(target):
    app = target / 'r36s' / 'try-vulkan'
    library = target / 'libs' / 'libgta-davos-vulkan.so'
    try:
        check = subprocess.run([str(app), str(library)], cwd=target, stdin=subprocess.DEVNULL,
                               capture_output=True, timeout=8, env=environment())
    except (OSError, subprocess.TimeoutExpired) as exc:
        return False, str(exc)[:140]
    ok = check.returncode == 0 and b'R36S Vulkan 1.3 ready' in check.stdout
    status = (check.stdout + b' ' + check.stderr).decode(errors='replace').strip()
    return ok, 'probe=' + str(check.returncode) + ' ' + ' '.join(status.split())[:140]

def environment():
    return {k:v for k,v in os.environ.items() if k != 'LD_PRELOAD' and not k.startswith('VKT_')}

def choose(target, requested, files):
    if requested == 'opengl':
        return 'opengl', tr('manual')
    try:
        for k in ('libs/libgta-davos-vulkan.so', 'r36s/vulkan.run', 'r36s/try-vulkan'):
            exact(target/k, [len(files[k]), sha(files[k])])
    except (SetupError, OSError) as exc:
        if requested == 'auto':
            return 'opengl', tr('opt_incomplete')
        raise SetupError(tr('vulkan_files')) from exc
    ok, why = detect(target)
    require(ok or requested == 'auto', tr('vulkan_unavailable'))
    return ('vulkan' if ok else 'opengl'), why

def record(target, requested, mode, reason):
    path = target / 'r36s' / 'launch.log'
    require(not os.path.lexists(path) or plain(path), tr('invalid_log'))
    line = ' '.join((time.strftime('%Y-%m-%d %H:%M:%S'), requested, '->', LABELS[mode], reason))
    print(line, flush=True)
    fd = os.open(path, os.O_WRONLY | os.O_CREAT | os.O_TRUNC | os.O_NOFOLLOW, 0o644)
    with os.fdopen(fd, 'w', encoding='utf-8') as f:
        f.write(line + '\n')

def execute(target, mode):
    log = target / 'log.txt'
    require(not os.path.lexists(log) or plain(log), tr('game_log'))
    script = target / 'r36s' / (mode + '.run')
    exe = 're3' if target.name == 'r36s_gta3' else 'reVC'
    with subprocess.Popen(['/bin/bash', str(script)], cwd=target, env=environment()) as child:
        return watch(child, target, exe)

def launch(target, requested, files, detect_only=False):
    mode, reason = choose(target, requested, files)
    if detect_only:
        print(LABELS[mode], reason, flush=True)
        return 0
    record(target, requested, mode, reason)
    result = execute(target, mode)
    if result == 86 and requested == 'auto' and mode == 'vulkan':
        log = target / 'log.txt'
        if plain(log):
            with log.open('rb') as f:
                early = f.read(65537)
            if len(early) <= 65536 and b'VKERR' in early and b'VK module queue + clip enabled' not in early:
                record(target, requested, 'opengl', tr('init_failed'))
                result = execute(target, 'opengl')
    require(result == 0, tr('exit_code', result, target.name))
    return result

def stage(origin, cfg, payload, args, screen):
    bundle = json.loads(payload['manifest.json'])
    files = {path_key(k):payload[k] for k in bundle['files']}
    require(all(sha(raw) == bundle['files'][k] for k,raw in files.items()), tr('bad_module'))
    require(plain(origin), tr('launcher'))
    internal = origin.name == 'launcher.bin'
    root = origin.parents[2] if internal else origin.parent
    target = root / cfg['slug']
    require(origin == target / 'r36s' / 'launcher.bin' if internal else origin.suffix == '.sh',
            tr('ports'))
    with exclusive(root):
        path = target / 'r36s.json'
        if not args.lang and plain(path) and path.stat().st_size <= 16384:
            saved = json.loads(path.read_bytes())
            if isinstance(saved, dict) and saved.get('language') in LANGUAGES:
                use(saved['language'])
        if args.check:
            source = scan_steam(root, cfg)
            for k,p in source.items():
                exact(p, cfg['data'][k])
            print(tr('check_ok'), cfg['appid'], cfg['steam_build'], len(source))
            return 0
        if os.path.lexists(target) or args.verify or args.detect or internal:
            info = validate(target, cfg, files, args.verify, screen.progress, None if args.install else args.backend)
            require(not args.layout or info['layout'] == args.layout, tr('installed_mode', tr('separate' if info['layout']=='both' else 'automatic')))
        else:
            layout = args.layout or ('auto' if args.install else screen.choose())
            if layout == 'back':
                return 0
            if layout == 'both':
                check_links(root, cfg, origin)
            info = fresh_install(root, cfg, payload, files, layout, bundle['version'], screen.progress)
        if args.verify:
            if info['layout'] == 'both':
                for path, raw in shortcuts(root,cfg).items():
                    exact(path, [len(raw), sha(raw)])
                exact(target/'r36s'/'launcher.bin', [origin.stat().st_size, sha(origin.read_bytes())])
            print(tr('verified'), cfg['title'], info['version'], info['layout'])
            return 0
        if info['layout'] == 'both' and not internal and not args.detect:
            publish(root, target, cfg, origin)
        if args.install or screen.live:
            msg = tr('ready_both' if info['layout']=='both' else 'ready_auto')
            screen.progress(100, msg)
            if screen.live:
                time.sleep(3 if info['layout']=='both' else 2)
                if info['layout']=='both':
                    return 0
        if args.install:
            print(tr('installed'), cfg['title'], info['version'], info['layout'])
            return 0
        screen.close()
        return launch(target, args.backend, files, args.detect)

def main(origin, payload, argv):
    args = arguments(argv)
    cfg = json.loads(payload['manifest.json'])['cfg']
    console = not (args.install or args.verify or args.detect or args.check)
    origin = origin.parent.resolve() / origin.name
    screen = Display(cfg['title'], console and origin.suffix == '.sh' and
                     not os.path.lexists(origin.parent / cfg['slug']))
    try:
        return stage(origin, cfg, payload, args, screen)
    except (SetupError, OSError, ValueError, KeyError, TypeError) as exc:
        if console and not screen.live:
            screen = Display(cfg['title'])
        if isinstance(exc, SetupError):
            message = str(exc)
        elif isinstance(exc, OSError):
            message = tr('os_error', Path(exc.filename).name if exc.filename else 'ports')
        else:
            message = tr('file_error')
        screen.issue(message)
        return 2
    finally:
        screen.close()
