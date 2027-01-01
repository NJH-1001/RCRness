"""The Linux and macOS setup app: builds RCRness from your own cartridge image.

Packaged on each system with PyInstaller. It contains the source kit and no game.
"""
import hashlib
import json
import os
from pathlib import Path
import queue
import shutil
import subprocess
import sys
import tarfile
import threading
import urllib.request
import zipfile

VERSION = '0.2.1'
# Of the game data alone: the 16 bytes in front of it differ between good copies.
GAME_HASH = '54cdc8b6fab804339c44601663585c8e7a8b01ef35b49754eb13a767b57c7d07'
MAC_TOOLS = {
    'cmake-4.4.2-macos-universal.tar.gz': ('https://github.com/Kitware/CMake/releases/download/v4.4.2/',
        '800fc86838e913fff969b499886c80baeb4ccfd00f0e39906b34aa334f39ab6c', 'cmake-4.4.2-macos-universal/CMake.app/Contents/bin'),
    'ninja-mac.zip': ('https://github.com/ninja-build/ninja/releases/download/v1.13.2/',
        'c99048673aa765960a99cf10c6ddb9f1fad506099ff0a0e137ad8960a88f321b', ''),
}
APT = ['build-essential', 'git', 'cmake', 'ninja-build', 'python3', 'pkg-config', 'libgl1-mesa-dev', 'libegl1-mesa-dev',
       'libx11-dev', 'libxext-dev', 'libxrandr-dev', 'libxcursor-dev', 'libxfixes-dev', 'libxi-dev', 'libxss-dev', 'libxtst-dev',
       'libxkbcommon-dev', 'libwayland-dev', 'wayland-protocols', 'libdecor-0-dev', 'libasound2-dev', 'libpulse-dev',
       'libudev-dev', 'libdbus-1-dev']
PAYLOAD = Path(getattr(sys, '_MEIPASS', Path(__file__).resolve().parent)) / 'source-kit.zip'


def audit_payload():
    with zipfile.ZipFile(PAYLOAD) as archive:
        names = archive.namelist()
        assert 'RCRness-source/build.sh' in names
        assert 'RCRness-source/build.cmake' in names
        for name in names:
            path = Path(name)
            assert not path.is_absolute() and '..' not in path.parts
            assert path.suffix.lower() not in {'.nes', '.bin', '.exe', '.dll', '.sav', '.srm', '.state', '.obj', '.pdb'}
            assert not set(path.parts) & {'generated', 'captures', 'private', 'ghidra'}


def data_root():
    if sys.platform == 'darwin':
        return Path.home() / 'Library/Application Support/RCRness'
    return Path(os.environ.get('XDG_DATA_HOME', Path.home() / '.local/share')) / 'RCRness'


def source_root():
    digest = hashlib.sha256(PAYLOAD.read_bytes()).hexdigest()[:12]
    return data_root() / ('source-v' + VERSION + '-' + digest) / 'RCRness-source'


def previous_build():
    candidates = list(data_root().glob('source-v*/RCRness-source/build-public/RCRness'))
    return max(candidates, key=lambda path: path.stat().st_mtime) if candidates else None


def clean_environment():
    """Without the library path PyInstaller sets for itself: compilers and the game need the system's."""
    env = dict(os.environ)
    for name in ('LD_LIBRARY_PATH', 'DYLD_LIBRARY_PATH'):
        original = env.pop(name + '_ORIG', None)
        env.pop(name, None)
        if original:
            env[name] = original
    return env


def run(command, log, cwd=None):
    log('$ ' + ' '.join(map(str, command)) + '\n')
    with subprocess.Popen(list(map(str, command)), cwd=cwd, stdout=subprocess.PIPE, env=clean_environment(),
                          stderr=subprocess.STDOUT, text=True, errors='replace') as proc:
        for line in proc.stdout:
            log(line)
        if proc.wait():
            raise RuntimeError('Command failed. See the build log above.')


def fetch_tool(name, log):
    """A tool from its own project's release, checked by SHA-256, into our folder."""
    url, digest, inside = MAC_TOOLS[name]
    folder = data_root() / 'toolchains' / name.split('.tar')[0].split('.zip')[0]
    if not (folder / '.complete').exists():
        log('Downloading ' + name + '\n')
        with urllib.request.urlopen(url + name) as answer:
            data = answer.read()
        if hashlib.sha256(data).hexdigest() != digest:
            raise RuntimeError(name + ' failed its SHA-256 check.')
        shutil.rmtree(folder, ignore_errors=True)
        folder.mkdir(parents=True)
        archive = folder / name
        archive.write_bytes(data)
        if name.endswith('.zip'):
            with zipfile.ZipFile(archive) as z:
                z.extractall(folder)
            for file in folder.iterdir():
                file.chmod(0o755)
        else:
            with tarfile.open(archive) as t:
                t.extractall(folder, filter='tar')
        archive.unlink()
        (folder / '.complete').touch()
    os.environ['PATH'] = str(folder / inside) + ':' + os.environ['PATH']


def dependencies(log):
    if sys.platform == 'darwin':
        if subprocess.run(['xcode-select', '-p'], capture_output=True).returncode:
            subprocess.run(['xcode-select', '--install'])
            raise RuntimeError("Apple's Command Line Tools are needed. Finish the installation that just opened, then press the button again.")
        if not shutil.which('cmake'):
            fetch_tool('cmake-4.4.2-macos-universal.tar.gz', log)
        if not shutil.which('ninja'):
            fetch_tool('ninja-mac.zip', log)
        return
    missing = [tool for tool in ('git', 'cmake', 'ninja', 'cc', 'c++', 'pkg-config') if not shutil.which(tool)]
    if shutil.which('apt-get'):
        absent = [package for package in APT if 'install ok installed' not in subprocess.run(
            ['dpkg-query', '-W', '-f=${Status}', package], capture_output=True, text=True).stdout]
        if missing or absent:
            if not shutil.which('pkexec'):
                raise RuntimeError('Install these in a terminal, then press the button again:\n\nsudo apt-get install ' + ' '.join(APT))
            log('Your system asks for your password to install: ' + ' '.join(absent) + '\n')
            run(['pkexec', 'sh', '-c', 'apt-get update && apt-get install -y ' + ' '.join(APT)], log)
    elif missing:
        raise RuntimeError('Missing: ' + ', '.join(missing) + '. Install a C and C++ compiler, Git, CMake, Ninja, pkg-config and the '
                           'X11, Wayland, OpenGL, ALSA, PulseAudio, udev and D-Bus development packages with your package manager.')


def build(rom, log, test=False):
    rom = Path(rom).expanduser().resolve()
    if not test and hashlib.sha256(rom.read_bytes()[16:]).hexdigest() != GAME_HASH:
        raise ValueError('This is not the supported game: River City Ransom (USA), an NES file (.nes) whose game data has CRC32 E9C387EC.')
    audit_payload()
    root = source_root()
    root.parent.mkdir(parents=True, exist_ok=True)
    with zipfile.ZipFile(PAYLOAD) as archive:
        archive.extractall(root.parent)
    dependencies(log)
    if test:
        os.environ['RCR_TEST_ROM'] = '1'
    run(['bash', root / 'build.sh', rom], log, cwd=root)
    (root / 'last-rom.json').write_text(json.dumps(str(rom)))
    return root / 'build-public/RCRness'


def play(executable):
    remembered = executable.parent.parent / 'last-rom.json'
    args = [str(executable)]
    if remembered.exists():
        args.append(json.loads(remembered.read_text()))
    subprocess.Popen(args, cwd=executable.parent, start_new_session=True, env=clean_environment(),
                     stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL)


def main():
    if '--self-test' in sys.argv:
        audit_payload()
        print('Source kit verified: no game in it; setup ' + VERSION)
        return
    if len(sys.argv) == 3 and sys.argv[1] in ('--build', '--test-build'):     # without a window; --test-build: see tools/make_test_rom.py
        print(build(sys.argv[2], lambda line: print(line, end='', flush=True), sys.argv[1] == '--test-build'))
        return
    if '--ui-self-test' in sys.argv:
        import tkinter as tk
        window = tk.Tk()
        window.withdraw()
        window.update()
        window.destroy()
        print('Packaged GUI runtime initialized successfully')
        return
    # An app opened from Finder does not get the terminal's PATH.
    os.environ['PATH'] = '/opt/homebrew/bin:/usr/local/bin:' + os.environ.get('PATH', '')
    import tkinter as tk
    from tkinter import filedialog, messagebox, scrolledtext
    window = tk.Tk()
    window.title('RCRness Setup ' + VERSION)
    window.geometry('740x470')
    tk.Label(window, text='Choose your own River City Ransom (USA) cartridge image (.nes).\n'
             'Setup builds the game on this computer and starts it. That takes about 10 minutes on a recent one.').pack(pady=12)
    buttons = tk.Frame(window)
    buttons.pack()
    events = queue.Queue()
    output = scrolledtext.ScrolledText(window, wrap=tk.WORD)
    output.pack(fill=tk.BOTH, expand=True, padx=12, pady=12)
    busy = False

    def worker(rom):
        try:
            events.put(('built', build(rom, lambda line: events.put(('log', line)))))
        except Exception as error:
            events.put(('error', str(error)))

    def rebuild():
        nonlocal busy
        if busy:
            return
        rom = filedialog.askopenfilename(title='Select River City Ransom (USA)', filetypes=[('NES ROM', '*.nes'), ('All files', '*')])
        if not rom:
            return
        busy = True
        rebuild_button.config(state=tk.DISABLED)
        play_button.config(state=tk.DISABLED)
        threading.Thread(target=worker, args=(rom,), daemon=True).start()

    def play_previous():
        executable = previous_build()
        if executable:
            play(executable)

    play_button = tk.Button(buttons, text='Play Previous Build', command=play_previous,
                            state=tk.NORMAL if previous_build() else tk.DISABLED)
    play_button.pack(side=tk.LEFT, padx=8)
    rebuild_button = tk.Button(buttons, text='Rebuild' if previous_build() else 'Choose ROM and Build', command=rebuild)
    rebuild_button.pack(side=tk.LEFT, padx=8)

    def poll():
        nonlocal busy
        while not events.empty():
            kind, value = events.get()
            if kind == 'log':
                output.insert(tk.END, value)
                output.see(tk.END)
            else:
                busy = False
                rebuild_button.config(state=tk.NORMAL, text='Rebuild')
                play_button.config(state=tk.NORMAL if previous_build() else tk.DISABLED)
                if kind == 'error':
                    messagebox.showerror('Build did not complete', value)
                else:
                    play(value)
        window.after(100, poll)

    def close():
        if busy:
            messagebox.showinfo('Build running', 'Wait for the build to finish before closing Setup.')
        else:
            window.destroy()

    window.protocol('WM_DELETE_WINDOW', close)
    poll()
    window.mainloop()


if __name__ == '__main__':
    main()
