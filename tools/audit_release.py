"""Check the files of a release and write SHA256SUMS.txt: audit_release.py FOLDER"""
import hashlib
from pathlib import Path, PurePosixPath
import io
import struct
import sys
import tarfile
import zipfile

BAD = {'.nes', '.bin', '.exe', '.dll', '.obj', '.pdb', '.sav', '.state', '.srm', '.png', '.wav', '.so', '.dylib'}
EXPECTED = {'RCRness-Setup.exe', 'RCRness-Setup-Linux-x86_64.tar.gz', 'RCRness-Setup-macOS-arm64.zip',
            'RCRness-Setup-macOS-x86_64.zip', 'RCRness-source.zip'}


def check_kit(data):
    names = zipfile.ZipFile(io.BytesIO(data)).namelist()
    for name in names:
        item = PurePosixPath(name)
        assert not item.is_absolute() and '..' not in item.parts, name
        assert item.suffix.lower() not in BAD and 'generated' not in item.parts and 'archive' not in item.parts, name
    for need in ('build.cmake', 'build.ps1', 'build.sh', 'NOTICE.md', 'src/rcr_scene.c'):
        assert 'RCRness-source/' + need in names, need


root = Path(sys.argv[1]).resolve()
files = {path.name: path for path in root.iterdir() if path.name != 'SHA256SUMS.txt'}
assert set(files) == EXPECTED, sorted(set(files) ^ EXPECTED)
kit = files['RCRness-source.zip'].read_bytes()
check_kit(kit)
for name, path in files.items():
    data = path.read_bytes()
    if name.endswith('.exe'):
        offset = struct.unpack_from('<I', data, 0x3C)[0]
        assert data[:2] == b'MZ' and data[offset:offset + 4] == b'PE\0\0' and struct.unpack_from('<H', data, offset + 4)[0] == 0x8664
        assert kit in data, 'another source kit inside'
    elif name.endswith('.tar.gz'):
        with tarfile.open(path) as archive:
            (member,) = archive.getmembers()
            assert member.name == 'RCRness-Setup' and member.mode & 0o111
            head = archive.extractfile(member).read(20)
            assert head[:5] == b'\x7fELF\x02' and struct.unpack_from('<H', head, 18)[0] == 62
    elif 'macOS' in name:
        with zipfile.ZipFile(path) as archive:
            binary = archive.getinfo('RCRness-Setup.app/Contents/MacOS/RCRness-Setup')
            assert (binary.external_attr >> 16) & 0o111
            head = archive.read(binary)[:8]
            assert head[:4] == bytes.fromhex('cffaedfe')
            assert struct.unpack_from('<I', head, 4)[0] == (0x100000C if 'arm64' in name else 0x1000007)
            kits = [n for n in archive.namelist() if n.endswith('source-kit.zip') and not n.startswith('__MACOSX')
                    and not (archive.getinfo(n).external_attr >> 16) & 0o170000 == 0o120000]
            assert kits and all(archive.read(n) == kit for n in kits), 'another source kit inside'
    print('PASS', name)
(root / 'SHA256SUMS.txt').write_text(''.join(f'{hashlib.sha256(files[n].read_bytes()).hexdigest()}  {n}\n' for n in sorted(files)), newline='\n')
