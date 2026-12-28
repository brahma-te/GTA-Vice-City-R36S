"""Linux and WSL tests for first-run setup. All fixture data is synthetic."""
from pathlib import Path
import contextlib
import io
import json
import os
import signal
import struct
import subprocess
import sys
import tempfile
import unittest
from unittest.mock import patch
import zipfile

TOP = Path(__file__).resolve().parents[1]
sys.path[:0] = [str(TOP / 'setup'), str(TOP)]
import i18n
import installer as inst
import menu
import package
import pad_exit
import start

def signature(raw):
    return [len(raw), inst.sha(raw)]

def stub_ini(vc=False):
    keys = list(inst.PAD) + ['PED_FIREWEAPON','PED_LOCK_TARGET']
    keys.extend(['PED_DUCK','PED_ANSWER_PHONE'] if vc else ['PED_CENTER_CAMERA_BEHIND_PLAYER'])
    lines = ['[Controls]', 'PadButtonsInited=0', 'Unrelated=on']
    lines += [k + '=KEY' for k in keys]
    for label, group in inst.QUALITY.items():
        lines.append('[' + label + ']')
        lines.extend(k + '=original' for k in list(group)[1:])
    return ('\r\n'.join(lines) + '\r\n').encode()

class Setup(unittest.TestCase):
    def setUp(self):
        self.tmp = tempfile.TemporaryDirectory()
        self.addCleanup(self.tmp.cleanup)
        self.root = Path(self.tmp.name).resolve() / 'Test Ports'
        self.root.mkdir()
        self.steam = self.root / 'Classic game'
        self.steam.mkdir()
        self.archive = self.root / 'gta3.zip'
        self.control = self.root / 'Game setup.sh'
        self.header = b'stub launcher'
        self.target = self.root / 'r36s_gta3'
        self.files = {k: k.encode() for k in (
            'libs/libgta-davos.so', 'libs/libgta-davos-vulkan.so', 'r36s/try-vulkan',
            'r36s/opengl.run', 'r36s/vulkan.run')}
        originals = {'audio/file.bin': b'small', 'data/test.txt': b'other', 'data/over.dat': b'abc'}
        for name, data in originals.items():
            p = self.steam / name.upper()
            p.parent.mkdir(exist_ok=True)
            p.write_bytes(data)
        (self.steam / 'game.exe').write_bytes(b'ignore')
        runtime = {'re3': b'stub', 're3.ini': stub_ini(), 'Data/over.dat': b'override'}
        self.runtime = runtime
        self.script = self.header + b''.join(runtime[k] for k in sorted(runtime))
        self.control.write_bytes(self.script)
        with zipfile.ZipFile(self.archive, 'w') as z:
            for k, data in runtime.items():
                z.writestr('gta3/' + k, data)
            z.writestr('../not-extracted', b'never')
        self.cfg = dict(game='gta3', steam='Classic game', appid='123', steam_build='testbuild',
                        slug='r36s_gta3', engine='re3', title='Game',
                        archive=['https://github.com/PortsMaster-MV/PortMaster-MV-New/releases/download/2025-10-07_1242/gta3.zip', *signature(self.archive.read_bytes())],
                        data={k: signature(data) for k, data in originals.items()},
                        port={k: ['gta3/' + k, *signature(data)] for k, data in runtime.items()})
        self.packet = {**self.files, 'manifest.json': inst.encoded(dict(
            cfg=self.cfg, version='0.test', files={k: inst.sha(v) for k,v in self.files.items()}))}
        self.screen = menu.Display('Game', False)

    def setup(self, *args, launcher=None):
        with contextlib.redirect_stdout(io.StringIO()):
            return start.stage(launcher or self.control, self.cfg, self.packet,
                               start.arguments(args), self.screen)

    def test_supported_editions(self):
        specs = {'gta3': ('12100','2743','Grand Theft Auto 3',379),
                 'gtavc': ('12110','2745','Grand Theft Auto Vice City',1410)}
        count = 0
        for g, (app, build, folder, number) in specs.items():
            file = TOP / 'setup' / (g + '.json')
            if not file.is_file():
                continue
            count += 1
            cfg = json.loads(file.read_bytes())
            self.assertEqual((cfg['appid'], cfg['steam_build'], cfg['steam'], len(cfg['data'])),
                             (app, build, folder, number))
            self.assertTrue(all('.exe' != Path(k).suffix.lower() for k in cfg['data']))
            self.assertTrue(all(inst.path_key(k) == k for k in cfg['data']))
            self.assertEqual(len(inst.resolve_names(cfg)),
                             len({k.casefold() for k in (*cfg['data'], *cfg['port'])}))
            self.assertIn('github.com/PortsMaster-MV/PortMaster-MV-New/', cfg['archive'][0])
            for raw in package.hooks(g).values():
                subprocess.run(['bash', '-n'], input=raw, check=True)
        self.assertGreater(count, 0)

    def test_check_and_auto(self):
        self.assertEqual(self.setup('--check'), 0)
        self.assertFalse(self.target.exists())
        self.assertEqual(self.setup('--install'), 0)
        self.assertEqual(self.setup('--verify'), 0)
        self.assertEqual(list(self.root.glob('*.sh')), [self.control])
        self.assertEqual((self.target / 'data/over.dat').read_bytes(), b'override')
        self.assertEqual((self.steam / 'DATA/OVER.DAT').read_bytes(), b'abc')
        self.assertFalse((self.target / 'game.exe').exists())
        self.assertFalse((self.root / 'not-extracted').exists())
        self.assertFalse((self.target / 'not-extracted').exists())
        self.assertTrue(os.access(self.target / 're3', os.X_OK))
        self.assertTrue(os.access(self.target / 'r36s/try-vulkan', os.X_OK))
        ini = self.target / 're3.ini'
        ini.write_bytes(ini.read_bytes().replace(b'Unrelated=on', b'Unrelated=changed'))
        save = self.target / 'userfiles/save'
        save.write_bytes(b'private')
        self.steam.rename(self.root / 'away')
        self.assertEqual(self.setup('--install'), 0)
        self.assertEqual(self.setup('--verify'), 0)
        self.assertIn(b'Unrelated=changed', ini.read_bytes())
        self.assertEqual(save.read_bytes(), b'private')
        with self.assertRaises(inst.SetupError):
            self.setup('--install','--layout','both')
        (self.target / 'audio/file.bin').write_bytes(b'other')
        with self.assertRaises(inst.SetupError):
            self.setup('--verify')

    def test_two_shortcuts(self):
        initial = self.control.read_bytes()
        self.setup('--install','--layout','both')
        hidden = self.target / 'r36s/launcher.bin'
        self.assertEqual(hidden.read_bytes(), initial)
        self.assertFalse(self.control.exists())
        self.assertEqual(set(self.root.glob('*.sh')), set(start.shortcuts(self.root, self.cfg)))
        for path, data in start.shortcuts(self.root, self.cfg).items():
            self.assertEqual(path.read_bytes(), data)
            self.assertTrue(os.access(path, os.X_OK))
            subprocess.run(['bash', '-n', str(path)], check=True)
        self.assertEqual(self.setup('--verify',launcher=hidden), 0)
        self.control.write_bytes(initial)
        self.assertEqual(self.setup('--install',launcher=self.control), 0)
        self.assertFalse(self.control.exists())
        self.assertEqual(self.setup('--verify',launcher=hidden), 0)

    def test_refuse_remaster(self):
        for name in ('Engine','Gameface','GaMeFaCe'):
            marker = self.steam / name
            marker.mkdir()
            for command in ('--check', '--install'):
                with self.assertRaisesRegex(inst.SetupError, 'The Definitive Edition'):
                    self.setup(command)
            marker.rmdir()
        self.steam.rename(self.root / 'Classic game - The Definitive Edition')
        with self.assertRaisesRegex(inst.SetupError, 'The Definitive Edition'):
            self.setup('--check')
        self.assertFalse(self.target.exists())

    def test_fail_closed(self):
        original = self.steam / 'AUDIO/FILE.BIN'
        self.archive.write_bytes(self.archive.read_bytes() + b'x')
        with self.assertRaises(ValueError):
            package.port_members(self.cfg, self.archive)
        self.control.write_bytes(self.script + b'x')
        with self.assertRaises(inst.SetupError):
            self.setup('--install')
        self.assertFalse(self.target.exists())
        original.unlink()
        with self.assertRaisesRegex(inst.SetupError, 'Steam'):
            self.setup('--check')
        original.symlink_to(self.steam / 'DATA/TEST.TXT')
        with self.assertRaises(inst.SetupError):
            self.setup('--check')
        original.unlink()
        original.write_bytes(b'small')
        (self.steam / 'AUDIO/file.bin').write_bytes(b'small')
        with self.assertRaises(inst.SetupError):
            self.setup('--check')
        for path in ('../outside','/abs','a/../../b','x//y', 'x\\y', 'D:test', 'a/./b', 'x\n'):
            with self.assertRaises(inst.SetupError):
                inst.path_key(path)

    def test_stream_checks_all_included_components(self):
        self.assertEqual(inst.port_files(self.control, self.cfg, lambda *_: None)[0], self.runtime)
        for v in self.runtime.values():
            raw = self.script
            i = raw.index(v, len(self.header))
            self.control.write_bytes(raw[:i]+bytes([raw[i] ^ 1])+raw[i+1:])
            with self.assertRaises(inst.SetupError):
                self.setup('--install')
            self.assertFalse(self.target.exists())
            self.assertFalse(list(self.root.glob('.*-setup-*')))
        for data in (self.script[:-1], self.script + b'x', self.header):
            self.control.write_bytes(data)
            with self.assertRaises(inst.SetupError):
                self.setup('--install')
            self.assertFalse(self.target.exists())

    def test_no_extra_input_or_network(self):
        self.archive.unlink()
        self.assertEqual(set(self.root.iterdir()), {self.steam,self.control})
        with patch('socket.socket', side_effect=AssertionError('Network access')):
            self.setup('--install')
            self.setup('--verify')
        info = json.loads((self.target/'r36s.json').read_bytes())
        self.assertEqual(info['origin'], 'embedded')
        self.assertEqual(info['port_sha256'], inst.sha(self.script[len(self.header):]))
        self.archive.write_bytes(b'not a zip')
        self.assertEqual(self.setup('--verify'),0)

    def test_existing_external_archive_cannot_override_installer(self):
        self.archive.write_bytes(b'invalid')
        self.assertEqual(self.setup('--install'),0)
        self.assertEqual((self.target/'re3').read_bytes(),self.runtime['re3'])
        self.assertEqual(self.archive.read_bytes(),b'invalid')

    def test_developer_archive_checks(self):
        raw = self.archive.read_bytes()
        self.assertEqual(b''.join(package.port_members(self.cfg, self.archive)),self.script[len(self.header):])
        self.assertFalse((self.root / 'not-extracted').exists())
        for data in (raw[:-1], raw+b'x'):
            self.archive.write_bytes(data)
            with self.assertRaises(ValueError):
                package.port_members(self.cfg,self.archive)
        self.archive.write_bytes(raw)
        for key, val in [('unsafe', ['../x', 2, 'a'*64]),
                         ('bad-size',['gta3/re3', 99, 'a'*64]),
                         ('bad-hash',['gta3/re3', 4, 'a'*64])]:
            wrong = dict(self.cfg, port={key:val})
            with self.assertRaises(ValueError):
                package.port_members(wrong,self.archive)
        with self.assertRaises(ValueError):
            package.port_members(dict(self.cfg,archive=['https://example.invalid/',*signature(raw)]),self.archive)

    def test_real_offline_wrapper(self):
        # Exercise the exact Bash/Python entry point on a self-contained fixture.
        self.archive.unlink()
        self.assertEqual(set(self.root.iterdir()),{self.steam,self.control})
        def call(*args):
            return subprocess.run(['bash',str(self.control),*args],cwd=self.root,
                                  capture_output=True,timeout=20)
        header = package.setup_section(self.cfg,self.files)
        whole = header + self.script[len(self.header):]
        for bad in (header, whole[:-1], whole+b'!', whole[:-1]+bytes([whole[-1]^1])):
            self.control.write_bytes(bad)
            self.assertNotEqual(call('--install').returncode,0)
            self.assertFalse(self.target.exists())
        self.control.write_bytes(whole)
        for action in ('--check','--install','--verify'):
            result = call(action)
            self.assertEqual(result.returncode,0,result.stderr+result.stdout)
        self.assertEqual((self.target/'re3').read_bytes(),self.runtime['re3'])
        self.assertEqual(self.control.read_bytes(),whole)
        self.assertEqual(set(self.root.iterdir()),{self.steam,self.control,self.target})

    def test_rollback(self):
        (self.steam / 'AUDIO/FILE.BIN').write_bytes(b'wrong')
        with self.assertRaisesRegex(inst.SetupError, 'testbuild'):
            self.setup('--install')
        self.assertFalse(self.target.exists())
        self.assertFalse(list(self.root.glob('.*-setup-*')))
        (self.steam / 'AUDIO/FILE.BIN').write_bytes(b'small')
        with patch.object(inst, 'sync_dir', side_effect=OSError('test I/O failure')):
            with self.assertRaises(OSError):
                self.setup('--install')
        self.assertFalse(self.target.exists())
        self.assertFalse(list(self.root.glob('.*-setup-*')))
        self.assertEqual(self.control.read_bytes(), self.script)

    def test_preserve_existing_data(self):
        path = self.root / 'Game - Vulkan.sh'
        path.write_bytes(b'other')
        with self.assertRaises(inst.SetupError):
            self.setup('--install','--layout','both')
        self.assertEqual(path.read_bytes(), b'other')
        self.assertFalse(self.target.exists())
        self.target.mkdir()
        original = self.target / 'saved'
        original.write_bytes(b'keep')
        with self.assertRaises(inst.SetupError):
            self.setup('--install')
        self.assertEqual(original.read_bytes(), b'keep')
        with start.exclusive(self.root):
            with self.assertRaises(inst.SetupError):
                self.setup('--check')

    def test_profile(self):
        for vc in (False, True):
            ini = inst.max_quality(stub_ini(vc))
            self.assertEqual(inst.max_quality(ini), ini)
            lines = inst.controller_profile(ini).decode().splitlines()
            self.assertEqual(sum('joy:' in line for line in lines), 26 if vc else 25)
            self.assertIn('Unrelated=on', lines)
            self.assertIn('PadButtonsInited=16', lines)
            self.assertIn('VEHICLE_ACCELERATE=KEY,joy:2', lines)
            for group in inst.QUALITY.values():
                for key, value in group.items():
                    self.assertEqual(lines.count(key + '=' + value), 1)
            with self.assertRaises(inst.SetupError):
                inst.max_quality(ini + b'[Graphics]\r\n')
            with self.assertRaises(inst.SetupError):
                inst.controller_profile(inst.controller_profile(ini))

    def test_renderer_selection(self):
        self.setup('--install')
        choose = lambda mode: start.choose(self.target, mode, self.files)[0]
        with patch.object(start, 'detect', return_value=(True,'GPU ready')) as probe:
            self.assertEqual(choose('opengl'), 'opengl')
            probe.assert_not_called()
            self.assertEqual(choose('auto'), 'vulkan')
            self.assertEqual(choose('vulkan'), 'vulkan')
        with patch.object(start, 'detect', return_value=(False,'no hardware')):
            self.assertEqual(choose('auto'), 'opengl')
            with self.assertRaises(inst.SetupError):
                choose('vulkan')
        (self.target / 'r36s/try-vulkan').unlink()
        with patch.object(start, 'detect') as probe:
            self.assertEqual(choose('auto'), 'opengl')
            self.assertEqual(choose('opengl'), 'opengl')
            probe.assert_not_called()
            with self.assertRaises(inst.SetupError):
                choose('vulkan')
        with self.assertRaises(inst.SetupError):
            self.setup('--verify')

    def test_fallback_before_first_frame_only(self):
        self.setup('--install')
        with patch.object(start, 'detect', return_value=(True, 'OK')), contextlib.redirect_stdout(io.StringIO()):
            log = self.target / 'log.txt'
            log.write_bytes(b'VKERR early failure\n')
            with patch.object(start, 'execute', side_effect=[86,0]) as game:
                self.assertEqual(start.launch(self.target,'auto',self.files),0)
                self.assertEqual([c.args[1] for c in game.call_args_list], ['vulkan','opengl'])
            log.write_bytes(b'VK module queue + clip enabled\nVKERR late\n')
            with patch.object(start, 'execute', return_value=86) as game:
                with self.assertRaises(inst.SetupError):
                    start.launch(self.target,'auto',self.files)
                self.assertEqual(game.call_count,1)
            with patch.object(start, 'execute', return_value=12) as game:
                with self.assertRaises(inst.SetupError):
                    start.launch(self.target,'auto',self.files)
                self.assertEqual(game.call_count,1)

    def test_pad_choices(self):
        self.assertEqual(menu.press(0,1),(0,'auto'))
        self.assertEqual(menu.press(1,1),(1,'both'))
        self.assertEqual(menu.press(0,9),(1,None))
        self.assertEqual(menu.press(1,13),(1,'both'))
        self.assertEqual(menu.press(1,0),(1,'back'))
        self.assertEqual(menu.press(0,0),(0,'back'))
        self.assertEqual(menu.press(0,6),(0,None))
        row = lambda k,v=1,event=1: struct.pack('<IhBB',0,v,event,k)
        with patch.object(menu.time,'monotonic',side_effect=[0.,0.,0.,0.,0.,0.,0.,26.]), \
             patch.object(menu.time,'sleep'), patch.object(self.screen, 'choice'):
            self.screen.live=True
            self.assertEqual(self.screen.choose(), 'auto')
        self.screen.live=False
        combo = pad_exit.Combo()
        combo.feed(row(12,event=129),0)
        combo.feed(row(13,event=129),0)
        self.assertFalse(combo.ready(20))
        combo.feed(row(12),30)
        combo.feed(row(13),31)
        self.assertFalse(combo.ready(31.79))
        combo.feed(row(12,0),31.79)
        self.assertFalse(combo.ready(32))
        combo.feed(row(12),33)
        self.assertTrue(combo.ready(33.81))
        self.assertFalse(combo.ready(40))

    def test_two_languages(self):
        initial = i18n.language()
        self.addCleanup(i18n.use, initial)
        self.assertEqual(i18n.system_language({}), 'en')
        self.assertEqual(i18n.system_language({'LANG':'uk_UA.UTF-8'}), 'uk')
        self.assertEqual(i18n.system_language({'LANGUAGE':'uk:en'}), 'uk')
        self.assertEqual(i18n.system_language({'LANG':'uk_UA','LC_ALL':'en_GB.UTF-8'}), 'en')
        with self.assertRaises(ValueError):
            i18n.use('bad')
        self.assertGreaterEqual(len(i18n.STRINGS), 80)
        for key, (en, uk) in i18n.STRINGS.items():
            self.assertTrue(en.strip() and uk.strip())
            self.assertNotRegex(en, '[А-Яа-яІіЇїЄєҐґ]')
            self.assertRegex(uk, '[А-Яа-яІіЇїЄєҐґ]')
            self.assertEqual(en.count('{}'), uk.count('{}'))
            values = ['file'] * en.count('{}')
            for lang, expected in [('en', en),('uk', uk)]:
                i18n.use(lang)
                self.assertEqual(i18n.tr(key,*values), expected.format(*values))
        (self.steam / 'Gameface').mkdir()
        for lang, term in [('uk','не підходить'),('en','not supported')]:
            with self.assertRaisesRegex(inst.SetupError,term):
                self.setup('--lang', lang, '--install')
            with self.assertRaisesRegex(inst.SetupError,term):
                self.setup('--lang', lang, '--check')
        self.assertFalse(self.target.exists())

    def test_language_saved_and_restored(self):
        original = i18n.language()
        self.addCleanup(i18n.use, original)
        with patch.dict(os.environ,{'LC_ALL':'en_US.UTF-8'}):
            self.setup('--lang','uk','--install','--layout','both')
            saved = self.target / 'r36s.json'
            saved_bytes = saved.read_bytes()
            self.assertEqual(json.loads(saved_bytes)['language'],'uk')
            hidden = self.target / 'r36s/launcher.bin'
            for lang, override in [('uk',[]),('en',['--lang','en']),('uk',[])]:
                self.setup('--verify',*override,launcher=hidden)
                self.assertEqual(i18n.language(), lang)
                self.assertEqual(saved.read_bytes(),saved_bytes)

    def test_language_buttons_and_timeout(self):
        original = i18n.language()
        self.addCleanup(i18n.use, original)
        i18n.use('en')
        self.assertEqual(menu.press(1,10),(1,None))
        self.assertEqual(i18n.language(),'uk')
        self.assertEqual(menu.press(1,11),(1,None))
        self.assertEqual(i18n.language(),'en')
        self.assertEqual(menu.press(1,8),(0,None))
        self.assertEqual(i18n.language(),'en')
        # Send genuine Linux joystick event records through a private pipe.
        # Ignore the initialization event. A language key must never apply a layout.
        rd,wr = os.pipe()
        self.addCleanup(os.close,rd)
        self.addCleanup(os.close,wr)
        self.screen.pad=rd
        self.screen.live=True
        for event,n in [(129,11),(1,9),(1,11),(1,1)]:
            os.write(wr,struct.pack('<IhBB',0,1,event,n))
        rendered=[]
        with patch.object(self.screen,'choice',side_effect=lambda item,t: rendered.append((item,i18n.language()))):
            self.assertEqual(self.screen.choose(),'both')
        self.assertIn((0,'en'),rendered)
        self.assertIn((1,'en'),rendered)
        self.assertIn((1,'uk'),rendered)
        self.assertEqual(i18n.language(),'uk')
        os.write(wr,struct.pack('<IhBB',0,1,1,0))
        with patch.object(self.screen,'choice'):
            self.assertEqual(self.screen.choose(),'back')
        self.screen.pad=-1
        self.screen.live=False

    def test_visible_indicator(self):
        initial = i18n.language()
        self.addCleanup(i18n.use, initial)
        for code,active in [('uk','УКР'),('en','EN')]:
            i18n.use(code)
            for interactive in (True,False):
                with patch.object(self.screen,'text') as text, patch.object(self.screen,'rect') as rect:
                    self.screen.language_badge(interactive)
                    labels = {c.args[0]:c.args[4] for c in text.call_args_list}
                    self.assertIn('EN',labels)
                    self.assertIn('УКР',labels)
                    self.assertEqual(labels[active],menu.ACCENT)
                    self.assertNotEqual(labels['УКР'],labels['EN'])
                    self.assertEqual('←' in labels and '→' in labels,interactive)
                    self.assertTrue(any(c.args[-1]==menu.ACCENT for c in rect.call_args_list))

    def test_fps_instructions(self):
        self.addCleanup(i18n.use,i18n.language())
        for code,word in [('uk','вимкненим'),('en','OFF')]:
            i18n.use(code)
            with patch.object(self.screen,'text') as draw:
                self.screen.fps_notice(323)
                hint,warning=[c.args[0] for c in draw.call_args_list]
                self.assertIn('Select + X',hint)
                self.assertIn('Select + Y',hint)
                self.assertIn('Лічильник' if code=='uk' else 'Live FPS',hint)
                self.assertIn('60 FPS → UNLIM → 30 FPS',hint)
                self.assertIn('Frame Limiter',warning)
                self.assertIn(word,warning)
            self.assertEqual(inst.QUALITY['Graphics']['FrameLimiter'],'0')
            for vc in (True, False):
                rows=inst.controller_profile(inst.max_quality(stub_ini(vc))).decode().splitlines()
                self.assertEqual([r for r in rows if r.startswith('FrameLimiter=')],['FrameLimiter=0'])

    def test_quit_only_own_child(self):
        # Use a private copy of the system sleep helper as a stand-in.
        exe = self.root / 'test-sleep'
        exe.write_bytes(Path('/bin/sleep').read_bytes())
        exe.chmod(0o700)
        with subprocess.Popen([str(exe),'15'],cwd=self.root) as child, \
             subprocess.Popen([str(exe),'15'],cwd=self.root) as other:
            try:
                self.assertFalse(pad_exit.quit_game(child, self.root, 'wrong-name'))
                self.assertTrue(pad_exit.quit_game(child, self.root, exe.name))
                self.assertEqual(child.wait(timeout=2),-signal.SIGTERM)
                self.assertIsNone(other.poll())
            finally:
                for p in (child,other):
                    if p.poll() is None:
                        p.terminate()
                        p.wait(timeout=2)

if __name__ == '__main__':
    unittest.main(verbosity=2)
