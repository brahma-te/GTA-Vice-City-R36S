"""Handle held Select + Start in this game's launcher without root or uinput."""
from pathlib import Path
import os, select, signal, struct, sys, time
from i18n import tr

class Combo:
    def __init__(self):
        self.down = set()
        self.since = None
        self.sent = False

    def feed(self, row, now):
        _, value, kind, n = struct.unpack('<IhBB', row)
        # Ignore initial reports so a chord held on entry cannot exit the game.
        if kind != 1 or n not in (12,13):
            return
        if value == 1:
            self.down.add(n)
            if len(self.down) == 2 and self.since is None:
                self.since = now
        elif not value:
            self.down.discard(n)
            self.since = None
            self.sent = False

    def ready(self, now):
        if self.sent or self.since is None or now - self.since < 0.8:
            return False
        self.sent = True
        return True

def children(pid):
    path = Path('/proc') / str(pid) / 'task' / str(pid) / 'children'
    try:
        return [int(k) for k in path.read_text().split()]
    except (OSError, ValueError):
        # CONFIG_CHECKPOINT_RESTORE may be absent in older vendor kernels.
        result = []
        for stat in Path('/proc').glob('[0-9]*/stat'):
            try:
                if int(stat.read_text().rsplit(')',1)[1].split()[1]) == pid:
                    result.append(int(stat.parent.name))
            except (OSError, ValueError, IndexError, UnicodeError):
                continue
        return result

def game_pids(process, target, exe):
    if process.poll() is not None:
        return []
    todo = [process.pid]
    result = []
    seen = set()
    while todo and len(seen) < 32:
        pid = todo.pop()
        if pid in seen:
            continue
        seen.add(pid)
        try:
            path = Path('/proc') / str(pid)
            if path.stat().st_uid != os.getuid():
                continue
            cwd = (path/'cwd').resolve(strict=True)
            if (path/'exe').resolve(strict=True) == target/exe and (cwd == target or target in cwd.parents):
                result.append(pid)
            else:
                todo.extend(children(pid))
        except OSError:
            continue
    return result

def quit_game(process, target, exe):
    # SIGTERM is handled by SDL as a quit request. Never signal a process
    # group, the menu, or another session running a game with the same name.
    found = game_pids(process, target, exe)
    if len(found) != 1:
        return False
    pid = found[0]
    fd = None
    if hasattr(os, 'pidfd_open') and hasattr(signal, 'pidfd_send_signal'):
        try:
            fd = os.pidfd_open(pid)
        except OSError:
            pass
    try:
        if process.poll() is not None or game_pids(process, target, exe) != [pid]:
            return False
        if fd is not None:
            signal.pidfd_send_signal(fd, signal.SIGTERM)
        else:
            os.kill(pid, signal.SIGTERM)
        return True
    finally:
        if fd is not None:
            os.close(fd)

def watch(process, target, exe):
    pad = ended = None
    try:
        if Path('/sys/class/input/js0/device/name').read_text().strip() != 'GO-Super Gamepad':
            return process.wait()
        pad = os.open('/dev/input/js0', os.O_RDONLY | os.O_NONBLOCK | os.O_CLOEXEC)
        if hasattr(os,'pidfd_open'):
            try:
                ended = os.pidfd_open(process.pid)
            except OSError:
                pass
        combo = Combo()
        poll = select.poll()
        poll.register(pad, select.POLLIN)
        if ended is not None:
            poll.register(ended, select.POLLIN)
        while process.poll() is None:
            wait = 75 if combo.since is not None else (2000 if ended is not None else 350)
            for fd, events in poll.poll(wait):
                if fd == ended or events & (select.POLLHUP | select.POLLERR | select.POLLNVAL):
                    return process.wait()
                try:
                    data = os.read(pad, 512)
                except BlockingIOError:
                    continue
                if not data or len(data) % 8:
                    return process.wait()
                now = time.monotonic()
                for offset in range(0, len(data), 8):
                    combo.feed(data[offset:offset+8], now)
            if combo.ready(time.monotonic()) and quit_game(process, target, exe):
                print('Select + Start', flush=True)
        return process.returncode
    except OSError as exc:
        print(tr('exit_unavailable'), exc, file=sys.stderr, flush=True)
        return process.wait()
    finally:
        if pad is not None:
            os.close(pad)
        if ended is not None:
            os.close(ended)
