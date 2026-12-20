"""Package a tested Windows x64 Release build. Run with python -I and a build directory."""
import argparse
import hashlib
from pathlib import Path
import re
import struct
import subprocess
import tempfile
from zipfile import ZIP_DEFLATED, ZipFile


ROOT = Path(__file__).resolve().parents[1]
NOTICES = (
    'LICENSE', 'THIRD_PARTY.md', 'assets/fonts/LICENSE-Geist.txt',
    'assets/fonts/LICENSE-Inter.txt', 'assets/fonts/LICENSE-Lucide.txt',
    'third_party/LICENSE-Unicode.txt',
)


def version_at(folder):
    output = subprocess.check_output([str(folder / 'editcraft-cli.exe'), '--version'],
                                     cwd=folder, timeout=15, text=True).strip()
    match = re.fullmatch(r'EditCraft (\d+\.\d+\.\d+-beta\.\d+)', output)
    if not match:
        raise ValueError(f'Unexpected version: {output}')
    return match[1]


def package(build):
    release = build / 'Release'
    cache = (build / 'CMakeCache.txt').read_text(encoding='utf-8')
    if not re.search(r'^CMAKE_MSVC_RUNTIME_LIBRARY:\w+=MultiThreaded$', cache, re.M):
        raise ValueError('Configure with -DCMAKE_MSVC_RUNTIME_LIBRARY=MultiThreaded')
    files = {}
    for exe in ('editcraft.exe', 'editcraft-cli.exe'):
        data = (release / exe).read_bytes()
        offset = struct.unpack_from('<I', data, 0x3c)[0]
        if data[offset:offset+6] != b'PE\0\0\x64\x86':
            raise ValueError(f'Expected an x64 executable: {exe}')
        files[exe] = data
    version = version_at(release)
    for exe, data in files.items():
        if version.encode('utf-16le') not in data:
            raise ValueError(f'Version resource mismatch: {exe}')
    name = f'EditCraft-{version}-windows-x64-portable'
    archive = build / (name + '.zip')
    checksum = build / (archive.name + '.sha256')
    if archive.exists() or checksum.exists():
        raise FileExistsError('Use a fresh build directory or move the existing package first.')

    # Never include test programs, local configuration or leftover build assets.
    assets = subprocess.check_output(['git', 'ls-files', '-z', '--', 'assets'], cwd=ROOT)
    if not assets:
        raise ValueError('No tracked assets found')
    for rel in assets.decode('utf-8').rstrip('\0').split('\0'):
        files[rel] = (ROOT / rel).read_bytes()
        if files[rel] != (release / rel).read_bytes():
            raise ValueError(f'Rebuild with current assets: {rel}')
    for rel in NOTICES:
        files['licenses/cui/' + rel] = (ROOT / 'third_party/cui' / rel).read_bytes()
    files['README.txt'] = f'''EditCraft {version}   Windows x64 便携测试版

解压整个目录至可写位置，保留 assets 和 config，双击 editcraft.exe。
请先用文件副本试用。config 保存设置、历史和恢复数据，分享前请移除个人数据。
可用 editcraft-cli.exe --version 查看版本。第三方许可见 licenses/cui/。

FTP 远端保存依赖 curl。请先用测试账户和临时文件验证，避免覆盖重要文件。
上传期间文档保留修改标记。待状态栏确认成功后再关闭，期间新增的编辑需要再次保存。
失败时可重试或用 File > Save As 另存到本地。FTP > Disconnect 可以取消传输。
取消不会回滚服务器已收到的内容。远端连接不会随工作区恢复。

本包未经签名。请仅回放可信的 EditCraft 录制，暂不支持原版 EditPlus .mac。
'''.replace('\n', '\r\n').encode('utf-8-sig')

    with tempfile.TemporaryDirectory(dir=build) as temp:
        staged = Path(temp) / archive.name
        with ZipFile(staged, 'x', ZIP_DEFLATED, compresslevel=9) as z:
            z.writestr(name + '/config/', b'')
            for rel, data in sorted(files.items()):
                z.writestr(name + '/' + rel, data)
        with ZipFile(staged) as z:
            if z.testzip() or len(z.infolist()) != len(files) + 1:
                raise ValueError('Invalid archive')
            z.extractall(temp)
        unpacked = Path(temp) / name
        if any((unpacked / 'config').iterdir()) or version_at(unpacked) != version:
            raise ValueError('Unexpected portable configuration or version')
        for rel, data in files.items():
            if (unpacked / rel).read_bytes() != data:
                raise ValueError(f'Archive mismatch: {rel}')
        probe = Path(temp) / 'snapshot.json'
        probe.write_bytes(b'{"version":1,"status":"closed"}')
        result = subprocess.check_output([str(unpacked / 'editcraft-cli.exe'), 'inspect', str(probe)],
                                         cwd=temp, timeout=15)
        if result != probe.read_bytes():
            raise ValueError('CLI inspect failed')
        digest = hashlib.sha256(staged.read_bytes()).hexdigest()
        staged.rename(archive)
    checksum.write_bytes(f'{digest}  {archive.name}\n'.encode('ascii'))
    print(archive, archive.stat().st_size, 'bytes,', len(files), 'files')
    print('SHA-256', digest)


if __name__ == '__main__':
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('build', type=Path)
    package(parser.parse_args().build.resolve())
