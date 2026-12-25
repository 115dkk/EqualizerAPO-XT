#!/usr/bin/env python3
"""Build the runtime that lets the Android app host Linux and Windows VST plug-ins.

Python 3.11+, standard library only. Examples (from the repository, on Ubuntu
24.04 ARM64):
  bash android/scripts/build-vst-runtime.sh fetch
  bash android/scripts/build-vst-runtime.sh all --offline
  bash android/scripts/build-vst-runtime.sh materialize runtime.zip test-tree --native native

`all` runs fetch through assemble. It writes runtime.zip (an asset of the APK),
runtime.sha256 (the name the app knows that build by), runtime.size (the bytes
the unpacked files take) and native/libvst_rtld.so, the GNU loader for the
APK's native library folder. The two launchers that sit
beside the loader are built by android/engine/CMakeLists.txt with the NDK.
runtime.lock.json pins every downloaded archive by SHA-256 and lists the
members that ship. The worker's crates are the ones its own Cargo.lock
names, fetched from crates.io and checked against that file. Only fetch uses
the network (it also has rustup install the Rust release that source names);
Cargo builds from a private vendor directory. Every build step
starts from a fresh component directory. Output and cache locations must be
under this checkout's build-vst-runtime directory; the cache is <id>/<file>.

`materialize` unpacks runtime.zip the way the app does (links from links.tsv,
the CPU registry key from the launcher in --native) and needs an Android ARM64
machine.
"""

import argparse
import gzip
import hashlib
import json
import os
from pathlib import Path, PurePosixPath
import platform
import posixpath
import re
import shutil
import stat
import subprocess
import sys
import tarfile
import time
import tomllib
import zipfile
import zlib

ROOT = Path(__file__).resolve().parents[2]
BASE = ROOT / 'build-vst-runtime'
LOCK_PATH = ROOT / 'android/runtime/runtime.lock.json'
WINE_PATCH = 'android/runtime/wine-app-layout.patch'
# Sources of this checkout that end up in the runtime.
LOCAL_SOURCES = ('android/winehost/relay.c', 'vst/winehost/Wire.h', WINE_PATCH)
CRATES_INDEX = 'registry+https://github.com/rust-lang/crates.io-index'
EPOCH = 946684800  # 2000-01-01, the timestamp of everything built here.
STEPS = ('linux', 'wine', 'mesa', 'worker', 'windows', 'licenses')
DIRECTORIES = ('wine-prefix/dosdevices', 'wine-prefix/drive_c/app',
               'wine-prefix/drive_c/config', 'wine-prefix/drive_c/windows/system32',
               'wine-prefix/drive_c/windows/temp', 'wine-prefix/drive_c/windows/fonts')

# Registry text the unpacking app adds to the files it generates: the phone's CPU
# values go in front of the machine part, the user part is the whole user.reg.
# Wine draws windows into memory with the driver named null (there is no display).
# The app links PHONE_FONTS from /system/fonts into C:\\windows\\fonts, because Wine
# has no drive that reaches /system and DWrite opens fonts by drive path. DWrite
# sees only fonts the registry lists; both text engines take the names Windows
# programs ask for from the replacements.
PHONE_FONTS = {'Roboto-Regular.ttf': 'Roboto', 'DroidSansMono.ttf': 'Droid Sans Mono',
               'NotoSansCJK-Regular.ttc': 'Noto Sans CJK'}
FONT_REPLACEMENTS = {
    'Roboto': ('Arial', 'Calibri', 'Helvetica', 'Segoe UI', 'Times New Roman', 'Verdana'),
    'Droid Sans Mono': ('Consolas', 'Courier New', 'Lucida Console'),
    'Noto Sans CJK KR': ('Malgun Gothic',)}


def registry_key(path, values):
    return '\n[' + path.replace('\\', '\\\\') + ']\n' + ''.join(f'"{name}"={value}\n' for name, value in values)


MACHINE_REGISTRY = (
    registry_key(r'Software\Microsoft\Windows NT\CurrentVersion\Fonts',
                 ((f'{family} (TrueType)', f'"{file}"') for file, family in PHONE_FONTS.items()))
    + registry_key(r'Software\Microsoft\Windows NT\CurrentVersion\FontLink\SystemLink',
                   ((name, 'str(7):"NotoSansCJK-Regular.ttc,Noto Sans CJK KR\\0"')
                    for name in ('Arial', 'Microsoft Sans Serif', 'Roboto', 'Segoe UI', 'Tahoma'))))
USER_REGISTRY = (
    'WINE REGISTRY Version 2\n;; All keys relative to REGISTRY\\\\User\\\\S-1-5-21-0-0-0-1000\n\n#arch=win64\n'
    + registry_key(r'Software\Wine\Drivers', (('Graphics', '"null"'),))
    + registry_key(r'Software\Wine\Fonts\Replacements',
                   ((name, f'"{font}"') for font, names in FONT_REPLACEMENTS.items() for name in names)))
# No folders: scanning every font of the phone took longer than the links above.
FONT_CONFIG = '<?xml version="1.0"?>\n<!DOCTYPE fontconfig SYSTEM "fonts.dtd">\n<fontconfig></fontconfig>\n'


# audit #669 TD-133: H.exe comes from a release, not from the checkout
# that supplies relay.c. Read only the constants and assertions on each side.
# not checked: member order, widths and offsets with no paired assertion in
# Format, Lane, Header or Open (including the two string lengths in Open and
# StreamFormat's outputPcmBits in Format's tail padding).
# not checked: sizeof(Header); the relay omits the reserved tail and uses the
# full wire header size in the mapping size and the two slot offsets instead.
# not checked: editChunkBytes is a local transfer buffer size, not a wire limit.
RING_BYTES = r'\bringHeaderBytes\s*=\s*([^;]+);'
MAPPING_BASE = r'\bDWORD bytes\s*=\s*(\w+)\s*\+\s*2\s*\*\s*slotbytes\s*;'


def host_assert(expression):
    return r'\bstatic_assert\(\s*' + re.escape(expression) + r'\s*==\s*([^,;]+),'


def relay_assert(expression):
    return r'(?:_Static_assert\(|&&)\s*' + re.escape(expression) + r'\s*==\s*(\w+)\s*(?:&&|,)'


# (fact, pinned declaration, relay copy). Sizes precede the offsets that use them.
RELAY_FACTS = {
    ('product-stream-processor', 'asio/StreamProcessor.h'): (
        ('sizeof(StreamFormat)', host_assert('sizeof(StreamFormat)'), relay_assert('sizeof(Format)')),
    ),
    ('product-stream-ring', 'asio/StreamRing.h'): (
        ('ringMagic', r'\bringMagic\s*=\s*([^;]+);', r'header->magic\s*=\s*([^;]+);'),
        ('ringLayoutVersion', r'\bringLayoutVersion\s*=\s*([^;]+);', r'header->version\s*=\s*([^;]+);'),
        ('ringHeaderBytes', RING_BYTES, MAPPING_BASE),
        ('ringHeaderBytes (slot 0)', RING_BYTES, r'header->lanes\[0\]\.offset\[0\]\s*=\s*([^;]+);'),
        ('ringHeaderBytes (slot 1)', RING_BYTES, r'header->lanes\[0\]\.offset\[1\]\s*=\s*(\w+)\s*\+\s*slotbytes\s*;'),
        ('sizeof(RingHeader)', host_assert('sizeof(RingHeader)'), MAPPING_BASE),
        ('sizeof(RingLane)', host_assert('sizeof(RingLane)'), relay_assert('sizeof(Lane)')),
        ('format', host_assert('offsetof(RingHeader, format)'), relay_assert('offsetof(Header, format)')),
        ('lanes', host_assert('offsetof(RingHeader, lanes)'), relay_assert('offsetof(Header, lanes)')),
        ('engineLatency', host_assert('offsetof(RingHeader, engineLatency)'), relay_assert('offsetof(Header, latency)')),
    ),
    ('product-host-protocol', 'asio/HostProtocol.h'): (
        ('hostProtocolVersion', r'\bhostProtocolVersion\s*=\s*([^;]+);', r'Open request\s*=\s*\{\s*\.version\s*=\s*([^,]+),'),
        ('sizeof(HostOpenRequest)', host_assert('sizeof(HostOpenRequest)'), relay_assert('sizeof(Open)')),
    ),
    ('product-edit-wire', 'vst/winehost/EditWire.h'): (
        ('frameHeaderBytes', r'\bframeHeaderBytes\s*=\s*([^;]+);', r'\beditFrameHeaderBytes\s*=\s*([^,]+),'),
        ('maxEditPayload', r'\bmaxEditPayload\s*=\s*([^;]+);', r'\bmaxEditPayload\s*=\s*([^;]+);'),
        ('RequestKind::Close', r'\bRequestKind\s*:[^{]+\{[^}]*\bClose\s*=\s*([^,}]+)', r'\bcloseEditRequest\s*=\s*([^;]+);'),
    ),
}


def wire_source(path):
    return re.sub(r'//[^\n]*|/\*.*?\*/', ' ', path.read_text(encoding='utf-8'), flags=re.DOTALL)


def wire_value(source, pattern, facts):
    matches = re.findall(pattern, source)
    if len(matches) != 1:
        return 'missing' if not matches else 'ambiguous'
    expression = matches[0].strip()
    if expression == 'ringHeaderBytes' and expression in facts:
        return facts[expression]
    if shift := re.fullmatch(r'([1-9][0-9]*)[uU]?\s*<<\s*([0-9]{1,2})', expression):
        return int(shift[1]) << int(shift[2])
    # Only sums of literals and the two explicitly asserted sizes, optionally
    # multiplied by a count. Never evaluate arbitrary text from a downloaded file.
    total = 0
    for term in expression.split('+'):
        term = term.strip()
        if number := re.fullmatch(r'(0[xX][0-9a-fA-F]+|[1-9][0-9]*|0)[uU]?', term):
            total += int(number[1], 0)
        elif size := re.fullmatch(r'(?:([1-9][0-9]*)\s*\*\s*)?sizeof\((?:eapo::asio::)?(StreamFormat|RingLane)\)', term):
            key = f'sizeof({size[2]})'
            if key not in facts:
                return f'unknown {key}'
            total += int(size[1] or 1) * facts[key]
        else:
            return f'unsupported expression: {expression}'
    return total


def digest(path):
    with path.open('rb') as stream:
        return hashlib.file_digest(stream, 'sha256').hexdigest()


def verified(data, expected, name):
    if hashlib.sha256(data).hexdigest() != expected:
        raise ValueError(f'SHA-256 mismatch: {name}')
    return data


def relative(name):
    path = PurePosixPath(name)
    if (not name or path.is_absolute() or '..' in path.parts or '\\' in name
            or any(c in name for c in '\t\r\n\0') or path.as_posix() != name):
        raise ValueError(f'unsafe relative path: {name!r}')
    return path


def owned(path):
    path = path.absolute()
    if path.is_symlink() or not path.resolve().is_relative_to(BASE.resolve()) or path.resolve() == BASE.resolve():
        raise ValueError(f'output must be inside {BASE}: {path}')
    return path


def fresh(path):
    owned(path)
    if path.exists():
        shutil.rmtree(path)
    path.mkdir(parents=True)
    return path


def write(path, data, mode=0o644):
    path.parent.mkdir(parents=True, exist_ok=True)
    if path.is_symlink():
        raise ValueError(f'refusing output symlink: {path}')
    path.write_bytes(data)
    path.chmod(mode)


def json_bytes(value):
    return (json.dumps(value, indent=2, sort_keys=True) + '\n').encode()


def inventory(folder):
    result = {}
    for path in sorted(folder.rglob('*')):
        if path.is_symlink():
            raise ValueError(f'symlink in staged tree: {path}')
        if path.is_file():
            result[path.relative_to(folder).as_posix()] = {'size': path.stat().st_size, 'sha256': digest(path)}
        elif not path.is_dir():
            raise ValueError(f'special file in staged tree: {path}')
    return result


def run(args, cwd=ROOT, env=None):
    print('+ ' + ' '.join(map(str, args)), flush=True)
    subprocess.run(list(map(str, args)), cwd=cwd, env=env, check=True)


def version(command):
    return subprocess.check_output(command, text=True, stderr=subprocess.STDOUT).strip().splitlines()[0]


class Builder:
    def __init__(self, options):
        self.options = options
        self.lock = json.loads(LOCK_PATH.read_text())
        self.lock_hash = digest(LOCK_PATH)
        self.inputs = {entry['id']: entry for entry in self.lock['inputs']}
        if len(self.inputs) != len(self.lock['inputs']) or self.lock['schema'] != 1:
            raise ValueError('invalid runtime lock')
        self.out = owned(options.output)
        self.cache = owned(options.cache)
        if self.out == self.cache or self.cache.is_relative_to(self.out / 'parts'):
            raise ValueError('cache overlaps component output')
        self.out.mkdir(parents=True, exist_ok=True)
        self.cache.mkdir(parents=True, exist_ok=True)
        for record in self.inputs.values():
            relative(record['id'])
            relative(record['file'])
            if '/' in record['id'] or '/' in record['file'] or not re.fullmatch('[0-9a-f]{64}', record['sha256']):
                raise ValueError('invalid input pin')
        self.crate_inputs = None
        # Do not let the two source pins drift independently.
        text = (ROOT / 'android/vst-audio.lock').read_text()
        worker = self.inputs['worker-source']
        if (f"VST_AUDIO_COMMIT='{worker['source']['revision']}'" not in text
                or f"VST_AUDIO_SHA256='{worker['sha256']}'" not in text
                or f"VST_AUDIO_URL='{worker['urls'][0]}'" not in text):
            raise ValueError('worker pin differs from android/vst-audio.lock')

    def record(self, ident):
        return self.inputs[ident] if ident in self.inputs else self.crates()[ident]

    def archive(self, ident):
        record = self.record(ident)
        path = self.cache / ident / record['file']
        if path.is_symlink() or not path.is_file() or digest(path) != record['sha256']:
            raise ValueError(f'missing or mismatching cached input: {path}; run fetch')
        return path

    def crates(self):
        """The registry crates named by the pinned worker source's own Cargo.lock."""
        if self.crate_inputs is None:
            packages = tomllib.loads(self.source_files('worker-source', ('Cargo.lock',))['Cargo.lock'].decode())['package']
            result = {}
            for package in packages:
                if 'source' not in package:
                    continue  # A member of the worker's workspace.
                name, number = package['name'], package['version']
                if (package['source'] != CRATES_INDEX or not re.fullmatch('[0-9a-f]{64}', package.get('checksum', ''))
                        or not re.fullmatch('[A-Za-z0-9_-]+', name) or not re.fullmatch('[0-9A-Za-z.+-]+', number)):
                    raise ValueError(f'unsupported Cargo.lock package: {name}')
                result[f'crate-{name}-{number}'] = {
                    'id': f'crate-{name}-{number}', 'file': f'{name}-{number}.crate', 'kind': 'crate',
                    'sha256': package['checksum'], 'version': number,
                    'urls': [f'https://static.crates.io/crates/{name}/{name}-{number}.crate'],
                    'source': {'url': f'https://crates.io/crates/{name}/{number}', 'revision': number}}
            self.crate_inputs = result
        return self.crate_inputs

    def toolchain(self):
        """The exact Rust release the pinned worker source names for itself."""
        text = self.source_files('worker-source', ('rust-toolchain.toml',))['rust-toolchain.toml'].decode()
        channel = tomllib.loads(text)['toolchain']['channel']
        if not re.fullmatch(r'[0-9]+\.[0-9]+\.[0-9]+', channel):
            raise ValueError('the worker source must name an exact Rust release')
        return channel

    def fetch(self):
        self.fetch_inputs(self.inputs)
        self.fetch_inputs(self.crates())
        print(f'FETCH verified {len(self.inputs)} archives and {len(self.crates())} crates', flush=True)
        if not self.options.offline and shutil.which('rustup'):
            run(['rustup', 'toolchain', 'install', self.toolchain(), '--profile', 'minimal', '--no-self-update'])

    def fetch_inputs(self, inputs):
        for ident, record in inputs.items():
            path = self.cache / ident / record['file']
            if path.exists() or path.is_symlink():
                self.archive(ident)  # A mismatch is never silently replaced.
                continue
            path.parent.mkdir(parents=True, exist_ok=True)
            if 'parent' in record:
                name = record['parent_member']
                write(path, verified(self.members(record['parent'], [{'path': name}])[name], record['sha256'], ident))
                continue
            if self.options.offline:
                raise ValueError(f'offline input missing: {path}')
            temporary = path.with_name(path.name + '.part')
            for url in record['urls']:
                if not url.startswith('https://'):
                    raise ValueError('only pinned HTTPS input URLs are permitted')
                print(f'DOWNLOAD {ident} {url}', flush=True)
                result = subprocess.run(['curl', '-q', '--fail', '--location', '--retry', '3',
                                         '--max-time', '300', '--user-agent', 'runtime-builder',
                                         '--proto', '=https', '--proto-redir', '=https',
                                         '--output', str(temporary), url], cwd=ROOT)
                if result.returncode == 0:
                    if digest(temporary) != record['sha256']:
                        raise ValueError(f'download SHA-256 mismatch: {ident}')
                    temporary.replace(path)
                    break
                temporary.unlink(missing_ok=True)
            else:
                raise RuntimeError(f'all pinned URLs failed: {ident}')

    def members(self, ident, selected):
        """The selected regular members of a verified archive, by path."""
        record = self.record(ident)
        wanted = {m['path'] for m in selected}
        found = {}
        path = self.archive(ident)

        def consume(archive):
            for entry in archive:
                name = entry.name.removeprefix('./')
                if name not in wanted:
                    continue
                relative(name)
                if not entry.isfile() or name in found:
                    raise ValueError(f'not a unique regular member: {name}')
                found[name] = archive.extractfile(entry).read()

        if record['kind'] == 'deb':
            with path.open('rb') as stream:
                with subprocess.Popen(['dpkg-deb', '--fsys-tarfile', '-'], stdin=stream, stdout=subprocess.PIPE) as process:
                    with tarfile.open(fileobj=process.stdout, mode='r|') as archive:
                        consume(archive)
                    process.stdout.read()
                    if process.wait():
                        raise RuntimeError(f'dpkg-deb failed: {ident}')
        elif record['kind'] == 'zip':
            with zipfile.ZipFile(path) as archive:
                for entry in archive.infolist():
                    if entry.filename in wanted:
                        name = entry.filename
                        relative(name)
                        mode = entry.external_attr >> 16
                        if entry.is_dir() or stat.S_ISLNK(mode) or name in found:
                            raise ValueError(f'not a unique regular member: {name}')
                        found[name] = archive.read(entry)
        else:
            with tarfile.open(path) as archive:
                consume(archive)
        if found.keys() != wanted:
            raise ValueError(f'missing members in {ident}: {wanted - found.keys()}')
        return found

    def source_entries(self, ident):
        """Yield (path below the single top folder, entry, archive) for each regular file."""
        seen = set()
        top = None
        skip_links = self.record(ident).get('links') == 'skip'
        with tarfile.open(self.archive(ident)) as archive:
            for entry in archive:
                path = relative(entry.name)
                if top is None:
                    top = path.parts[0]
                if path.parts[0] != top:
                    raise ValueError('source archive has multiple roots')
                if entry.isdir() or skip_links and entry.issym():
                    continue
                if not entry.isfile() or len(path.parts) < 2 or entry.name in seen:
                    raise ValueError(f'unsupported source member: {entry.name}')
                seen.add(entry.name)
                yield PurePosixPath(*path.parts[1:]), entry, archive

    def source_files(self, ident, names):
        """Files of a source archive, by path below its top folder; every one must be there."""
        found = {path.as_posix(): archive.extractfile(entry).read()
                 for path, entry, archive in self.source_entries(ident) if path.as_posix() in names}
        if found.keys() != set(names):
            raise ValueError(f'missing files in {ident}: {set(names) - found.keys()}')
        return found

    def extract_source(self, ident, destination):
        """Unpack a verified source archive; returns the SHA-256 of each file."""
        hashes = {}
        for path, entry, archive in self.source_entries(ident):
            data = archive.extractfile(entry).read()
            hashes[path.as_posix()] = hashlib.sha256(data).hexdigest()
            write(destination / path, data, 0o755 if entry.mode & 0o111 else 0o644)
        return hashes

    def start(self, step):
        part = fresh(self.out / 'parts' / step)
        (part / 'files').mkdir()
        (part / 'work/tmp').mkdir(parents=True)
        return part

    def environment(self, part):
        env = dict(os.environ)
        for name in ('CFLAGS', 'CPPFLAGS', 'CXXFLAGS', 'LDFLAGS', 'RUSTFLAGS', 'CARGO_ENCODED_RUSTFLAGS',
                     'MAKEFLAGS', 'LD_PRELOAD', 'LD_LIBRARY_PATH'):
            env.pop(name, None)
        env.update(SOURCE_DATE_EPOCH=str(EPOCH), TZ='UTC', LC_ALL='C',
                   TMPDIR=str(part / 'work/tmp'), CARGO_INCREMENTAL='0')
        return env

    def stage_members(self, part, step):
        for ident, record in self.inputs.items():
            selected = [m for m in record.get('members', ()) if m['step'] == step]
            if not selected:
                continue
            contents = self.members(ident, selected)
            for entry in selected:
                data = contents[entry['path']]
                if entry.get('decompress') == 'gzip':
                    data = gzip.decompress(data)
                if 'edit' in entry:
                    edit = entry['edit']
                    offset = edit['offset']
                    before, after = bytes.fromhex(edit['before']), bytes.fromhex(edit['after'])
                    if len(before) != 4 or len(after) != 4 or data[offset:offset + 4] != before:
                        raise ValueError(f'unexpected instruction in {entry["path"]}')
                    data = verified(data[:offset] + after + data[offset + 4:], edit['sha256'], entry['path'])
                destination = entry['destination']
                base = part / 'files'
                if destination.startswith('@native/'):
                    base = part / 'native'
                    destination = destination.removeprefix('@native/')
                path = base / relative(destination)
                if path.exists():
                    raise ValueError(f'duplicate staged destination: {destination}')
                write(path, data)

    def finish(self, step, part, tools):
        receipt = {'lock_sha256': self.lock_hash, 'files': inventory(part / 'files'), 'tools': tools}
        if (part / 'native').exists():
            receipt['native'] = inventory(part / 'native')
        write(part / 'receipt.json', json_bytes(receipt))
        print(f'{step.upper()} staged {len(receipt["files"])} files', flush=True)

    def linux(self):
        part = self.start('linux')
        self.stage_members(part, 'linux')
        self.finish('linux', part, {'dpkg-deb': version(['dpkg-deb', '--version'])})

    def wine(self):
        part = self.start('wine')
        self.stage_members(part, 'wine')
        source = part / 'work/source'
        self.extract_source('wine-source', source)
        run(['patch', '--batch', '--fuzz=0', '-p1', '-i', ROOT / WINE_PATCH], cwd=source)
        build = part / 'work/build'
        build.mkdir()
        env = self.environment(part)
        # Map diagnostics too, not only DWARF, so build-directory names do not
        # become part of stripped Wine's assertion/source strings.
        env['CFLAGS'] = f'-O2 -ffile-prefix-map={source}=/usr/src/wine -ffile-prefix-map={build}=/usr/src/wine-build'
        # win32u loads these three by the names configure finds; without one of
        # them the build succeeds and plug-in editors have no text or no OpenGL.
        run([source / 'configure', '--enable-win64', '--disable-tests', '--without-x',
             '--disable-win16', '--with-freetype', '--with-fontconfig', '--with-opengl'], cwd=build, env=env)
        config = (build / 'include/config.h').read_text()
        for name in ('SONAME_LIBFREETYPE "libfreetype.so.6"', 'SONAME_LIBFONTCONFIG "libfontconfig.so.1"',
                     'SONAME_LIBEGL "libEGL.so.1"'):
            if f'#define {name}' not in config:
                raise ValueError(f'Wine was configured without {name}')
        run(['make', f'-j{self.options.jobs}', 'server/wineserver', 'dlls/ntdll/ntdll.so', 'dlls/win32u/win32u.so',
             'loader/wine'], cwd=build, env=env)
        for name, target in [('server/wineserver', 'wineserver-image'),
                             ('dlls/ntdll/ntdll.so', 'lib/wine/aarch64-unix/ntdll.so'),
                             ('dlls/win32u/win32u.so', 'lib/wine/aarch64-unix/win32u.so'),
                             ('loader/wine', 'lib/wine/aarch64-unix/wine-image')]:
            dest = part / 'files/runtime-win/files' / target
            dest.parent.mkdir(parents=True, exist_ok=True)
            run(['strip', '-o', dest, build / name], env=env)
            dest.chmod(0o644)
        tools = {name: version([name, '--version']) for name in ('gcc', 'ld', 'make', 'bison', 'flex', 'strip', 'patch')}
        self.finish('wine', part, tools)

    def mesa(self):
        """Software OpenGL for plug-in editors: EGL without a display, drawn by llvmpipe."""
        part = self.start('mesa')
        source = part / 'work/source'
        self.extract_source('mesa-source', source)
        for script in source.rglob('*.py'):
            script.chmod(0o755)
        build, install = part / 'work/build', part / 'work/install'
        env = self.environment(part)
        flags = f'-ffile-prefix-map={source}=/usr/src/mesa -ffile-prefix-map={build}=/usr/src/mesa-build'
        env.update(CFLAGS=flags, CXXFLAGS=flags, LLVM_CONFIG=self.options.llvm_config)
        # Mesa needs a newer Meson than the build machine packages.
        tool = part / 'work/meson'
        with zipfile.ZipFile(self.archive('meson')) as wheel:
            wheel.extractall(tool)
        env['PYTHONPATH'] = str(tool)
        meson = [sys.executable, '-m', 'mesonbuild.mesonmain']
        native = part / 'work/native.ini'
        write(native, f"[binaries]\nllvm-config = '{self.options.llvm_config}'\n".encode())
        run([*meson, 'setup', build, source, '--native-file', native, '--prefix', '/usr', '--libdir', 'lib',
             '--buildtype', 'release', '--wrap-mode', 'nodownload', '-Dplatforms=', '-Degl-native-platform=surfaceless',
             '-Dgallium-drivers=llvmpipe', '-Dvulkan-drivers=', '-Dllvm=enabled', '-Dshared-llvm=disabled',
             '-Dglx=disabled', '-Degl=enabled', '-Dgbm=disabled', '-Dglvnd=disabled', '-Dgles1=disabled', '-Dgles2=disabled',
             '-Dopengl=true', '-Dshader-cache=disabled', '-Dzstd=disabled', '-Dexpat=disabled', '-Dxmlconfig=disabled',
             '-Dvalgrind=disabled', '-Dlibunwind=disabled', '-Dlmsensors=disabled', '-Dvideo-codecs='], cwd=source, env=env)
        run([*meson, 'compile', '-C', build, f'-j{self.options.jobs}'], cwd=source, env=env)
        env['DESTDIR'] = str(install)
        run([*meson, 'install', '-C', build, '--no-rebuild'], cwd=source, env=env)
        library = install / 'usr/lib'
        for name in ('libEGL.so.1', 'libgallium-25.2.8.so'):
            destination = part / 'files/runtime/files/lib' / name
            destination.parent.mkdir(parents=True, exist_ok=True)
            run(['strip', '-s', '-o', destination, (library / name).resolve()], env=env)
            destination.chmod(0o644)
        # LLVM is linked in from the build machine's package; its terms ship with it.
        prefix = subprocess.check_output([self.options.llvm_config, '--prefix'], text=True).strip()
        terms = Path('/usr/share/doc') / (Path(prefix).name + '-dev') / 'copyright'
        write(part / 'files/licenses/llvm/copyright', terms.read_bytes())
        self.finish('mesa', part, {name: version([name, '--version']) for name in ('gcc', 'ninja', 'strip')}
                    | {'meson': self.inputs['meson']['version'], 'llvm': version([self.options.llvm_config, '--version'])})

    def worker(self):
        part = self.start('worker')
        source = part / 'work/source'
        self.extract_source('worker-source', source)
        # The layout `cargo vendor` writes, made from the checked crate archives.
        vendor = part / 'work/vendor'
        for ident, record in self.crates().items():
            dest = vendor / ident.removeprefix('crate-')
            files = self.extract_source(ident, dest)
            write(dest / '.cargo-checksum.json', json_bytes({'files': files, 'package': record['sha256']}))
        channel = self.toolchain()
        env = self.environment(part)
        env.update(CARGO_HOME=str(part / 'work/cargo-home'), CARGO_TARGET_DIR=str(part / 'work/target'),
                   RUSTUP_TOOLCHAIN=channel)
        env['RUSTFLAGS'] = f'--remap-path-prefix={part / "work"}=/usr/src/vst-runtime'
        rustc = subprocess.check_output(['rustc', '--version'], env=env, text=True).strip()
        if not rustc.startswith(f'rustc {channel} '):
            raise ValueError(f'the worker needs Rust {channel}, found: {rustc}')
        run(['cargo', '--config', 'source.crates-io.replace-with="runtime-vendor"', '--config',
             'source.runtime-vendor.directory=' + json.dumps(str(vendor)), 'build', '--offline', '--locked',
             '--release', '--target', 'aarch64-unknown-linux-gnu', f'-j{self.options.jobs}',
             '-p', 'vst-audio-worker'], cwd=source, env=env)
        destination = part / 'files/runtime/files/worker'
        destination.parent.mkdir(parents=True, exist_ok=True)
        run(['strip', '-s', '-o', destination, part / 'work/target/aarch64-unknown-linux-gnu/release/vst-audio-worker'], env=env)
        destination.chmod(0o644)
        tools = {'rustc': rustc, 'cargo': subprocess.check_output(['cargo', '--version'], env=env, text=True).strip(),
                 'gcc': version(['gcc', '--version']), 'strip': version(['strip', '--version'])}
        self.finish('worker', part, tools)

    def check_relay(self, relay):
        product = self.inputs['product']
        tag = product['source']['revision']
        if not all(f'/releases/download/{tag}/' in url for url in product['urls']):
            raise ValueError(f'product download does not match pinned tag {tag}')
        local = wire_source(relay)
        facts = {}
        for (ident, name), rows in RELAY_FACTS.items():
            record = self.inputs.get(ident)
            url = f'https://raw.githubusercontent.com/115dkk/EqualizerAPO-XT/{tag}/{name}'
            if not record or record.get('version') != tag or record.get('urls') != [url]:
                raise ValueError(f'{name} must be pinned to the product release {tag}')
            header = wire_source(self.archive(ident))
            for fact, declaration, copy in rows:
                expected = wire_value(header, declaration, facts)
                actual = wire_value(local, copy, {})
                if not isinstance(expected, int) or expected != actual:
                    raise ValueError(f'{fact}: {name} = {expected}, {relay} = {actual}; '
                                     f'relay.c must match the pinned tag {tag}, not HEAD')
                facts[fact] = expected

    def windows(self):
        relay = ROOT / 'android/winehost/relay.c'
        self.check_relay(relay)
        part = self.start('windows')
        self.stage_members(part, 'windows')
        destination = part / 'files/wine-prefix/drive_c/relay2.exe'
        run(['x86_64-w64-mingw32-gcc', '-static', '-O2', '-std=c11', '-Wall', '-Wextra',
             '-Wl,--no-insert-timestamp', '-ffile-prefix-map=' + str(ROOT) + '=/usr/src/product',
             relay, '-o', destination], env=self.environment(part))
        destination.chmod(0o644)
        for name in DIRECTORIES:
            (part / 'files' / name).mkdir(parents=True, exist_ok=True)
        write(part / 'files/wine-prefix/machine-registry.txt', MACHINE_REGISTRY.encode())
        write(part / 'files/wine-prefix/user-registry.txt', USER_REGISTRY.encode())
        write(part / 'files/wine-prefix/phone-fonts.txt', ''.join(f'{name}\n' for name in PHONE_FONTS).encode())
        write(part / 'files/runtime-win/files/fonts.conf', FONT_CONFIG.encode())
        self.finish('windows', part, {'mingw-gcc': version(['x86_64-w64-mingw32-gcc', '--version']),
                                     'mingw-ld': version(['x86_64-w64-mingw32-ld', '--version'])})

    def licenses(self):
        part = self.start('licenses')
        self.stage_members(part, 'licenses')
        for ident, names in (('wine-source', ('COPYING.LIB', 'LICENSE')),
                             ('mesa-source', ('docs/license.rst',)),
                             ('worker-source', ('LICENSE-MIT', 'LICENSE-APACHE', 'LICENSE-ISC-DPF', 'NOTICE'))):
            for name, data in self.source_files(ident, names).items():
                write(part / 'files/licenses' / ident / name, data)
        for record in self.inputs.values():
            if 'copyright_from' in record:
                data = (part / 'files/licenses/ubuntu' / record['copyright_from'] / 'copyright').read_bytes()
                write(part / 'files/licenses/ubuntu' / record['package'] / 'copyright', data)
        # Preserve crate licence texts as well as the workspace's own notices.
        crate_terms = {}
        for ident in self.crates():
            folder = ident.removeprefix('crate-')
            for path, entry, archive in self.source_entries(ident):
                if path.as_posix() == 'Cargo.toml':
                    package = tomllib.loads(archive.extractfile(entry).read().decode())['package']
                    crate_terms[ident] = package.get('license') or 'See ' + package.get('license-file', 'bundled notices')
                elif re.match(r'(?i)(license|licence|copying|copyright|notice)([._-]|$)', path.name):
                    write(part / 'files/licenses/crates' / folder / path, archive.extractfile(entry).read())
        lines = ['# Runtime component notices', '',
                 'This inventory records origins and modifications; it is not a legal opinion.',
                 'The lock beside the build recipe pins every downloaded archive.', '',
                 '| Component | Version | Licence / notice | Source and revision |',
                 '| --- | --- | --- | --- |']
        for record in (*self.inputs.values(), *self.crates().values()):
            source = record.get('source', {})
            lines.append('| ' + ' | '.join([record['id'], record['version'],
                                           record.get('license') or crate_terms.get(record['id'], 'See bundled notices'),
                                           source.get('url', record.get('urls', [''])[0]) + ' @ ' + source.get('revision', record['version'])]) + ' |')
        lines += ['', '## Changes', '',
                  'Binary package members are copied without modification except for the instructions listed below.',
                  'Ubuntu libraries are installed under their SONAMEs. H.exe is the unchanged product host under a shorter name.',
                  'libgcc-s1 and libstdc++6 point to gcc-14-base notices in the packages; those notices are copied for each package here.',
                  'Wine Unix core and win32u are rebuilt with wine-app-layout.patch; other Wine and FEX binaries are repacked.',
                  'The worker is a stripped release build of the pinned vst-audio source. The relay is built from this product checkout.',
                  'No test plug-ins, generated registry, user profile, or optional ALSA/Pulse/Wayland Unix drivers are shipped.', '']
        for entry in (m for r in self.inputs.values() for m in r.get('members', ()) if 'edit' in m):
            edit = entry['edit']
            lines.append(f'- {PurePosixPath(entry["path"]).name}: offset 0x{edit["offset"]:x}, bytes {edit["before"]} -> {edit["after"]}. {edit["purpose"]}')
        lines += ['', 'Termux packaging recipe: ' + self.inputs['glibc']['recipe'], '',
                  'Wine patch files: ' + ', '.join(sorted(set(re.findall(r'(?m)^\+\+\+ b/(\S+)', (ROOT / WINE_PATCH).read_text())))) + '.', '',
                  'Local source provenance and hashes are recorded in manifest.json. The relay is GPL-2.0-or-later.', '']
        write(part / 'files/licenses/README.md', '\n'.join(lines).encode())
        write(part / 'files/licenses/wine-source/wine-app-layout.patch', (ROOT / WINE_PATCH).read_bytes())
        self.finish('licenses', part, {})

    def check_libraries(self, folder):
        """Everything a packaged Linux library needs is packaged beside it."""
        present = {path.name for path in folder.iterdir()} | {'ld-linux-aarch64.so.1'}
        for path in sorted(folder.iterdir()):
            with path.open('rb') as stream:
                if stream.read(4) != b'\x7fELF':
                    continue
            text = subprocess.check_output(['readelf', '-dW', str(path)], text=True)
            missing = set(re.findall(r'\(NEEDED\)[^\[]*\[([^\]]+)\]', text)) - present
            if missing:
                raise ValueError(f'{path.name} needs {sorted(missing)}, which the runtime does not carry')

    def receipt(self, step):
        part = self.out / 'parts' / step
        receipt = json.loads((part / 'receipt.json').read_text())
        if receipt['lock_sha256'] != self.lock_hash or receipt['files'] != inventory(part / 'files'):
            raise ValueError(f'stale or changed {step} output; rerun the step')
        if 'native' in receipt and receipt['native'] != inventory(part / 'native'):
            raise ValueError(f'changed {step} native output')
        return part, receipt

    def assemble(self):
        receipts = {step: self.receipt(step) for step in STEPS}
        tree = fresh(self.out / 'tree')
        tools = {'python': platform.python_version(), 'zlib': zlib.ZLIB_RUNTIME_VERSION}
        for step, (part, receipt) in receipts.items():
            tools[step] = receipt['tools']
            for name in receipt['files']:
                destination = tree / relative(name)
                if destination.exists():
                    raise ValueError(f'component output collision: {name}')
                write(destination, (part / 'files' / name).read_bytes())
        for name in DIRECTORIES:
            (tree / name).mkdir(parents=True, exist_ok=True)
        self.check_libraries(tree / 'runtime/files/lib')
        links = {'wine-prefix/dosdevices/c:': '../drive_c'}
        system = 'wine-prefix/drive_c/windows/system32'
        for path in sorted((tree / 'runtime-win/files/lib/wine/aarch64-windows').iterdir()):
            links[system + '/' + path.name] = posixpath.relpath(path.relative_to(tree).as_posix(), system)
        validate_links(links, tree)
        write(tree / 'links.tsv', ''.join(f'{name}\t{target}\n' for name, target in sorted(links.items())).encode())
        manifest = {'schema': 1, 'lock_sha256': self.lock_hash, 'tools': tools,
                    'files': inventory(tree), 'directories': sorted(p.relative_to(tree).as_posix() for p in tree.rglob('*') if p.is_dir()),
                    'local_sources': {name: digest(ROOT / name) for name in LOCAL_SOURCES},
                    'recipe_sha256': {p: digest(ROOT / p) for p in ('android/runtime/build.py', 'android/scripts/build-vst-runtime.sh')},
                    'note': 'File inventory excludes manifest.json itself; the ZIP SHA-256 covers it.'}
        write(tree / 'manifest.json', json_bytes(manifest))
        archive = self.out / 'runtime.zip'
        with zipfile.ZipFile(archive.with_suffix('.zip.part'), 'w', compression=zipfile.ZIP_DEFLATED, compresslevel=9) as output:
            for path in sorted(tree.rglob('*')):
                name = path.relative_to(tree).as_posix() + ('/' if path.is_dir() else '')
                entry = zipfile.ZipInfo(name, (2000, 1, 1, 0, 0, 0))
                entry.create_system = 3
                entry.external_attr = ((stat.S_IFDIR if path.is_dir() else stat.S_IFREG) | 0o644) << 16
                if path.is_dir():
                    entry.external_attr |= 0x10
                entry.compress_type = zipfile.ZIP_DEFLATED
                output.writestr(entry, b'' if path.is_dir() else path.read_bytes(), compresslevel=9)
        archive.with_suffix('.zip.part').replace(archive)
        write(self.out / 'runtime.sha256', (digest(archive) + '\n').encode())
        # What unpacking writes, so the app can ask before it takes the storage.
        size = sum(path.stat().st_size for path in tree.rglob('*') if path.is_file())
        write(self.out / 'runtime.size', f'{size}\n'.encode())
        # The loader is executed, so it ships in the APK's native library folder.
        linux, receipt = receipts['linux']
        if list(receipt.get('native', ())) != ['libvst_rtld.so']:
            raise ValueError('the linux step must stage exactly the GNU loader as a native program')
        native = fresh(self.out / 'native')
        write(native / 'libvst_rtld.so', (linux / 'native/libvst_rtld.so').read_bytes(), 0o755)
        print(f'ZIP {digest(archive)} {archive} ({archive.stat().st_size} bytes)', flush=True)

    def materialize(self):
        archive, destination = self.options.paths
        destination = owned(Path(destination))
        if destination.exists() and any(destination.iterdir()):
            raise ValueError('materialize requires a new or empty directory')
        destination.mkdir(parents=True, exist_ok=True, mode=0o700)
        with zipfile.ZipFile(archive) as source:
            seen = set()
            for entry in source.infolist():
                name = entry.filename.rstrip('/') if entry.is_dir() else entry.filename
                relative(name)
                mode = entry.external_attr >> 16
                if name in seen or stat.S_ISLNK(mode) or mode & 0o111:
                    raise ValueError(f'invalid zip entry: {name}')
                seen.add(name)
                target = destination / name
                if entry.is_dir():
                    target.mkdir(parents=True, exist_ok=True, mode=0o700)
                else:
                    write(target, source.read(entry), 0o600)
        manifest = json.loads((destination / 'manifest.json').read_text())
        actual = inventory(destination)
        actual.pop('manifest.json')
        directories = sorted(p.relative_to(destination).as_posix() for p in destination.rglob('*') if p.is_dir())
        if (manifest['lock_sha256'] != self.lock_hash or actual != manifest['files']
                or directories != manifest['directories']):
            raise ValueError('materialized manifest mismatch')
        links = {}
        for line in (destination / 'links.tsv').read_text().splitlines():
            name, target = line.split('\t')
            if name in links:
                raise ValueError('duplicate link')
            links[name] = target
        validate_links(links, destination)
        for name, target in links.items():
            path = destination / name
            path.parent.mkdir(parents=True, exist_ok=True)
            path.symlink_to(target)
        for name in (destination / 'wine-prefix/phone-fonts.txt').read_text().splitlines():
            (destination / 'wine-prefix/drive_c/windows/fonts' / name).symlink_to('/system/fonts/' + name)
        for name in ('home', 'tmp'):
            (destination / name).mkdir(mode=0o700)
        registers = subprocess.check_output([self.options.native.resolve() / 'libvst_wine.so', '--cpu-registry'],
                                            env={}, text=True)
        expected = {'4020', '4021', '4024', '4030', '4031', '4032', '4038', '4039', '403A', '5801'}
        names = set()
        for line in registers.splitlines():
            match = re.fullmatch(r'"CP ([0-9A-F]{4})"=hex\(b\):[0-9a-f]{2}(?:,[0-9a-f]{2}){7}', line)
            if not match or match[1] in names:
                raise ValueError('invalid CPU registry output')
            names.add(match[1])
        if names != expected:
            raise ValueError('incomplete CPU registry output')
        registry = ('WINE REGISTRY Version 2\n;; All keys relative to REGISTRY\\Machine\n\n#arch=win64\n\n'
                    '[Hardware\\\\Description\\\\System\\\\CentralProcessor\\\\0]\n'
                    '"ProcessorNameString"="ARM64"\n' + registers
                    + (destination / 'wine-prefix/machine-registry.txt').read_text())
        write(destination / 'wine-prefix/system.reg', registry.encode(), 0o600)
        write(destination / 'wine-prefix/user.reg', (destination / 'wine-prefix/user-registry.txt').read_bytes(), 0o600)
        print(f'MATERIALIZED {destination}; {len(links)} links; device CPU key only', flush=True)


def validate_links(links, tree):
    for name, target in links.items():
        relative(name)
        if not target or target.startswith('/') or '\\' in target or any(c in target for c in '\t\r\n\0'):
            raise ValueError(f'invalid link target: {target!r}')
        resolved = posixpath.normpath(posixpath.join(posixpath.dirname(name), target))
        relative(resolved)
        path = tree / name
        if path.exists() or path.is_symlink() or not (tree / resolved).exists():
            raise ValueError(f'link collision or missing target: {name}')
        if not (tree / resolved).resolve().is_relative_to(tree.resolve()):
            raise ValueError(f'link outside tree: {name}')
        for parent in PurePosixPath(name).parents:
            if parent.as_posix() in links:
                raise ValueError('link nested under another link')
    drives = {name: target for name, target in links.items() if name.startswith('wine-prefix/dosdevices/')}
    if drives != {'wine-prefix/dosdevices/c:': '../drive_c'}:
        raise ValueError('prefix must map only C:')


def main():
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument('step', choices=('fetch', *STEPS, 'assemble', 'all', 'materialize'))
    parser.add_argument('paths', nargs='*')
    parser.add_argument('--output', type=Path, default=BASE / 'run')
    parser.add_argument('--cache', type=Path, default=BASE / 'cache')
    parser.add_argument('--offline', action='store_true')
    parser.add_argument('--jobs', type=int, choices=range(1, 9), metavar='1..8',
                        default=int(os.environ.get('EAPO_BUILD_JOBS', '3')))
    parser.add_argument('--llvm-config', default='llvm-config-20', help='mesa: the llvm-config of a static LLVM')
    parser.add_argument('--native', type=Path, help='materialize: the folder that holds libvst_wine.so')
    options = parser.parse_args()
    if (options.step == 'materialize') != (len(options.paths) == 2 and options.native is not None):
        parser.error('materialize, and only it, takes <zip> <folder> --native <folder>')
    builder = Builder(options)
    steps = ('fetch', *STEPS, 'assemble') if options.step == 'all' else (options.step,)
    for step in steps:
        started = time.monotonic()
        getattr(builder, step)()
        print(f'TIME {step} {time.monotonic() - started:.3f}s', flush=True)


if __name__ == '__main__':
    main()
