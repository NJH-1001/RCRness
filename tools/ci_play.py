"""Start the build made from the test cartridge: ci_play.py BUILD-PUBLIC TEST.nes BUILD-WORK"""
import os
from pathlib import Path
import subprocess
import sys
import time

folder, rom, work = (Path(a).resolve() for a in sys.argv[1:4])
suffix = '.exe' if os.name == 'nt' else ''
game = folder / ('RCRness' + suffix)
state = folder / 'mods/state.toml'                                 # the mods belong to the real game
state.write_text(state.read_text().replace('enabled = true', 'enabled = false'))

out = subprocess.run([game, rom, '--frames', '600', '--present-out', folder / 'ci', '--present-every', '500'], cwd=folder, timeout=300)
assert out.returncode == 0, out.returncode
assert (folder / 'ci_00500.png').stat().st_size > 100
print('PASS: 600 pictures without a window')

env = dict(os.environ, NESRECOMP_NO_LAUNCHER='1', SDL_AUDIODRIVER='dummy')
window = subprocess.Popen([game, rom], cwd=folder, env=env)
time.sleep(20)
running = window.poll() is None
window.kill()
window.wait()
log = max((folder / 'diagnostics').glob('*.log'), key=lambda p: p.stat().st_mtime).read_text(errors='replace')
print('\n'.join(line for line in log.splitlines() if any(k in line for k in ('window ready', 'controllers:', 'heartbeat', 'rror', 'display lock'))))
if not running:
    print('exit code', window.returncode, log[-4000:])
assert running, 'the window closed by itself'
assert 'game window ready' in log and 'heartbeat frame=300' in log, log[-3000:]
assert 'SDL3 gamepad API' in log
print('PASS: a window with the game running in it')

env.pop('NESRECOMP_NO_LAUNCHER')
window = subprocess.Popen([game, rom], cwd=folder, env=env)
time.sleep(12)
running = window.poll() is None
window.kill()
window.wait()
if not running:
    newest = max((folder / 'diagnostics').glob('*.log'), key=lambda p: p.stat().st_mtime)
    print('exit code', window.returncode, newest.read_text(errors='replace')[-3000:])
assert running, 'the launcher closed by itself'
print('PASS: the launcher')

crt = work / 'game' / ('crt_test' + suffix)
libraries = dict(os.environ)
for key in ('LD_LIBRARY_PATH', 'DYLD_LIBRARY_PATH', 'PATH'):
    libraries[key] = str(folder) + os.pathsep + libraries.get(key, '')
subprocess.run([crt, folder / 'mods/packages/rcr.crt/1.0.0'], env=libraries, check=True, timeout=120)
hd = work / 'game' / ('hd_test' + suffix)
subprocess.run([hd, folder / 'mods/packages/rcr.hd2d/1.0.0'], env=libraries, check=True, timeout=600)
