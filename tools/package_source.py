"""Write the source kit, from the files Git tracks only: package_source.py OUT.zip"""
import pathlib
import subprocess
import sys
import zipfile

root = pathlib.Path(__file__).resolve().parents[1]
output = pathlib.Path(sys.argv[1]).resolve()
paths = subprocess.check_output(['git', '-C', str(root), 'ls-files', '-z']).decode().split('\0')
forbidden = {'.nes', '.bin', '.sav', '.srm', '.state', '.exe', '.dll', '.pdb', '.obj', '.zip', '.png', '.wav'}
output.parent.mkdir(parents=True, exist_ok=True)
with zipfile.ZipFile(output, 'w', zipfile.ZIP_DEFLATED) as archive:
    for name in paths:
        if not name or name.startswith(('archive/', '.github/')) or name == '.gitmodules':
            continue
        path = pathlib.PurePosixPath(name)
        if path.suffix.lower() in forbidden or any(
            part in {'generated', 'private', 'captures', 'savestates', 'ghidra'}
            or part.startswith(('build', 'dist-', 'sprite_trace_')) for part in path.parts[:-1]
        ):
            raise SystemExit(f'Forbidden public source: {name}')
        data = (root / name).read_bytes()
        if path.suffix != '.ico':
            data = data.replace(b'\r\n', b'\n')               # the same kit from every system
        info = zipfile.ZipInfo('RCRness-source/' + name, (2026, 1, 1, 0, 0, 0))
        info.compress_type = zipfile.ZIP_DEFLATED
        info.external_attr = (0o755 if path.suffix == '.sh' else 0o644) << 16
        archive.writestr(info, data)
print(output)
