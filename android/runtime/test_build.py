#!/usr/bin/env python3
"""Offline regression tests. Run with python3 -I android/runtime/test_build.py.

Temporary fixtures stay under build-vst-runtime; no downloads or compilation.
"""

import importlib.util
import io
import json
from pathlib import Path
import shutil
import subprocess
import sys
import tarfile
import tempfile
from types import SimpleNamespace
import unittest
import zipfile

sys.dont_write_bytecode = True
SPEC = importlib.util.spec_from_file_location('runtime_build', Path(__file__).with_name('build.py'))
build = importlib.util.module_from_spec(SPEC)
SPEC.loader.exec_module(build)


# The runtime job checks out only the tip. Keep the wire declarations from
# v2.96.0 here so the negative cases also run without Git or any release tags.
HEADERS = {
    'asio/StreamProcessor.h': b'static_assert(sizeof(StreamFormat) == 240, "format");',
    'asio/StreamRing.h': b'''
        constexpr uint32_t ringMagic = 0x52504145u;
        constexpr uint32_t ringLayoutVersion = 2;
        constexpr size_t ringHeaderBytes = 512;
        static_assert(sizeof(RingLane) == 20, "lane");
        static_assert(sizeof(RingHeader) == ringHeaderBytes, "header");
        static_assert(offsetof(RingHeader, format) == 16, "format");
        static_assert(offsetof(RingHeader, lanes) == 16 + sizeof(eapo::asio::StreamFormat) + 16, "lanes");
        static_assert(offsetof(RingHeader, engineLatency) == 16 + sizeof(eapo::asio::StreamFormat) + 16
            + 2 * sizeof(RingLane) + 48 + 4, "latency");''',
    'asio/HostProtocol.h': b'''
        constexpr uint32_t hostProtocolVersion = 1;
        static_assert(sizeof(HostOpenRequest) == 16 + 256 + 520, "request");''',
    'vst/winehost/EditWire.h': b'''
        inline constexpr uint32_t maxEditPayload = 64u << 20;
        inline constexpr size_t frameHeaderBytes = 8;
        enum class RequestKind : uint32_t { Hello = 1, Open = 2, List = 3, Set = 4, Read = 5, Close = 6 };''',
}
RELAY = build.ROOT / 'android/winehost/relay.c'


class RuntimeBuildTests(unittest.TestCase):
    def setUp(self):
        build.BASE.mkdir(exist_ok=True)
        self.temporary = tempfile.TemporaryDirectory(prefix='unit-', dir=build.BASE)
        self.addCleanup(self.temporary.cleanup)
        self.root = Path(self.temporary.name)

    def builder(self):
        result = build.Builder.__new__(build.Builder)
        result.cache = self.root / 'cache'
        result.cache.mkdir(exist_ok=True)
        result.out = self.root / 'out'
        result.out.mkdir(exist_ok=True)
        result.options = SimpleNamespace(offline=True)
        result.inputs = {}
        result.crate_inputs = {}
        return result

    def archive(self, builder, ident, members):
        path = builder.cache / ident / 'source.tar'
        path.parent.mkdir()
        with tarfile.open(path, 'w') as archive:
            for name, data, kind in members:
                info = tarfile.TarInfo(name)
                info.type = kind
                if kind == tarfile.REGTYPE:
                    info.size = len(data)
                    archive.addfile(info, io.BytesIO(data))
                else:
                    info.linkname = data.decode()
                    archive.addfile(info)
        builder.inputs[ident] = {'id': ident, 'file': path.name, 'sha256': build.digest(path), 'kind': 'source'}
        return path

    def test_relative_paths(self):
        for name in ('/absolute', '../escape', 'a/../b', 'a\\b', 'a\tb', 'a//b', './a'):
            with self.subTest(name=name), self.assertRaises(ValueError):
                build.relative(name)
        self.assertEqual(str(build.relative('wine-prefix/dosdevices/c:')), 'wine-prefix/dosdevices/c:')

    def test_output_must_stay_in_build_directory(self):
        with self.assertRaises(ValueError):
            build.owned(build.ROOT / 'android')
        with self.assertRaises(ValueError):
            build.owned(build.BASE)
        self.assertEqual(build.owned(self.root), self.root)

    def test_cache_mismatch_is_not_replaced(self):
        builder = self.builder()
        path = self.archive(builder, 'source', [('src/file', b'good', tarfile.REGTYPE)])
        path.write_bytes(b'bad')
        with self.assertRaises(ValueError):
            builder.fetch()
        self.assertEqual(path.read_bytes(), b'bad')

    def test_offline_missing_input_is_refused(self):
        builder = self.builder()
        builder.inputs['missing'] = {'id': 'missing', 'file': 'missing.tar', 'sha256': '0' * 64}
        with self.assertRaisesRegex(ValueError, 'offline input missing'):
            builder.fetch()

    def test_changed_source_archive_is_refused(self):
        builder = self.builder()
        path = self.archive(builder, 'source', [('src/file', b'good', tarfile.REGTYPE)])
        path.write_bytes(path.read_bytes() + b'\0' * 512)
        with self.assertRaisesRegex(ValueError, 'missing or mismatching cached input'):
            builder.extract_source('source', self.root / 'extract')
        self.assertFalse((self.root / 'extract').exists())

    def test_source_extraction_reports_file_hashes(self):
        builder = self.builder()
        self.archive(builder, 'source', [('src/a/file', b'good', tarfile.REGTYPE), ('src/top', b'x', tarfile.REGTYPE)])
        hashes = builder.extract_source('source', self.root / 'extract')
        self.assertEqual(hashes, {'a/file': build.hashlib.sha256(b'good').hexdigest(),
                                  'top': build.hashlib.sha256(b'x').hexdigest()})
        self.assertEqual((self.root / 'extract/a/file').read_bytes(), b'good')

    def test_source_rejects_second_root(self):
        builder = self.builder()
        self.archive(builder, 'source', [('src/file', b'good', tarfile.REGTYPE), ('other/file', b'x', tarfile.REGTYPE)])
        with self.assertRaisesRegex(ValueError, 'multiple roots'):
            builder.extract_source('source', self.root / 'extract')

    def test_crates_come_from_the_worker_lock(self):
        builder = self.builder()
        builder.crate_inputs = None
        good = ('[[package]]\nname = "vst-audio-worker"\nversion = "1.0.0"\n\n[[package]]\nname = "left-pad"\n'
                'version = "1.2.3"\nsource = "registry+https://github.com/rust-lang/crates.io-index"\n'
                'checksum = "' + 'a' * 64 + '"\n')
        self.archive(builder, 'worker-source', [('src/Cargo.lock', good.encode(), tarfile.REGTYPE)])
        crates = builder.crates()
        self.assertEqual(list(crates), ['crate-left-pad-1.2.3'])
        self.assertEqual(crates['crate-left-pad-1.2.3']['sha256'], 'a' * 64)
        self.assertEqual(crates['crate-left-pad-1.2.3']['urls'],
                         ['https://static.crates.io/crates/left-pad/left-pad-1.2.3.crate'])

    def test_toolchain_must_be_an_exact_release(self):
        for text, expected in (('[toolchain]\nchannel = "1.99.0"\n', '1.99.0'), ('[toolchain]\nchannel = "stable"\n', None)):
            with self.subTest(text=text):
                builder = self.builder()
                self.archive(builder, 'worker-source', [('src/rust-toolchain.toml', text.encode(), tarfile.REGTYPE)])
                if expected:
                    self.assertEqual(builder.toolchain(), expected)
                else:
                    with self.assertRaisesRegex(ValueError, 'exact Rust release'):
                        builder.toolchain()
                build.shutil.rmtree(builder.cache / 'worker-source')

    def test_crates_from_other_sources_are_refused(self):
        for source, checksum in (('git+https://example.invalid/x', 'a' * 64),
                                 ('registry+https://github.com/rust-lang/crates.io-index', '')):
            with self.subTest(source=source):
                builder = self.builder()
                builder.crate_inputs = None
                text = f'[[package]]\nname = "x"\nversion = "1.0.0"\nsource = "{source}"\nchecksum = "{checksum}"\n'
                self.archive(builder, 'worker-source', [('src/Cargo.lock', text.encode(), tarfile.REGTYPE)])
                with self.assertRaisesRegex(ValueError, 'unsupported Cargo.lock package'):
                    builder.crates()
                build.shutil.rmtree(builder.cache / 'worker-source')

    def test_source_rejects_links(self):
        builder = self.builder()
        self.archive(builder, 'source', [('src/link', b'../../outside', tarfile.SYMTYPE)])
        with self.assertRaises(ValueError):
            builder.extract_source('source', self.root / 'extract')

    def test_source_rejects_traversal(self):
        builder = self.builder()
        self.archive(builder, 'source', [('src/../../escape', b'bad', tarfile.REGTYPE)])
        with self.assertRaises(ValueError):
            builder.extract_source('source', self.root / 'extract')
        self.assertFalse((self.root / 'escape').exists())

    def test_source_rejects_duplicate_members(self):
        builder = self.builder()
        self.archive(builder, 'source', [('src/file', b'good', tarfile.REGTYPE)] * 2)
        with self.assertRaises(ValueError):
            builder.extract_source('source', self.root / 'extract')

    def test_nested_fetch_verifies_and_extracts_only_pinned_member(self):
        builder = self.builder()
        data = b'child archive bytes'
        self.archive(builder, 'parent', [('child.deb', data, tarfile.REGTYPE)])
        builder.inputs['parent']['kind'] = 'tar'
        builder.inputs['child'] = {'id': 'child', 'file': 'child.deb', 'parent': 'parent',
                                   'parent_member': 'child.deb', 'sha256': build.hashlib.sha256(data).hexdigest()}
        builder.fetch()
        self.assertEqual(builder.archive('child').read_bytes(), data)

    def test_nested_fetch_refuses_a_different_member(self):
        builder = self.builder()
        self.archive(builder, 'parent', [('child.deb', b'other bytes', tarfile.REGTYPE)])
        builder.inputs['parent']['kind'] = 'tar'
        builder.inputs['child'] = {'id': 'child', 'file': 'child.deb', 'parent': 'parent',
                                   'parent_member': 'child.deb', 'sha256': '0' * 64}
        with self.assertRaisesRegex(ValueError, 'SHA-256 mismatch'):
            builder.fetch()
        self.assertFalse((builder.cache / 'child/child.deb').exists())

    def test_missing_selected_member_is_refused(self):
        builder = self.builder()
        self.archive(builder, 'source', [('src/file', b'good', tarfile.REGTYPE)])
        self.assertEqual(builder.members('source', [{'path': 'src/file'}]), {'src/file': b'good'})
        with self.assertRaisesRegex(ValueError, 'missing members'):
            builder.members('source', [{'path': 'src/absent'}])

    def test_links_allow_only_c_drive_and_internal_targets(self):
        (self.root / 'wine-prefix/drive_c').mkdir(parents=True)
        links = {'wine-prefix/dosdevices/c:': '../drive_c'}
        build.validate_links(links, self.root)
        for target in ('/outside', '../../../../outside', 'missing'):
            with self.subTest(target=target), self.assertRaises(ValueError):
                build.validate_links({'wine-prefix/dosdevices/c:': target}, self.root)
        with self.assertRaises(ValueError):
            build.validate_links(dict(links, **{'wine-prefix/dosdevices/z:': '../drive_c'}), self.root)

    def test_inventory_rejects_links(self):
        (self.root / 'link').symlink_to('missing')
        with self.assertRaises(ValueError):
            build.inventory(self.root)

    def test_changed_component_receipt_is_refused(self):
        builder = self.builder()
        builder.lock_hash = '0' * 64
        part = builder.out / 'parts/linux'
        build.write(part / 'files/lib', b'good')
        build.write(part / 'receipt.json', build.json_bytes({'lock_sha256': builder.lock_hash,
                    'files': build.inventory(part / 'files'), 'tools': {}}))
        builder.receipt('linux')
        build.write(part / 'files/lib', b'changed')
        with self.assertRaisesRegex(ValueError, 'stale or changed'):
            builder.receipt('linux')

    def test_materialize_rejects_zip_traversal(self):
        builder = self.builder()
        path = self.root / 'bad.zip'
        with zipfile.ZipFile(path, 'w') as archive:
            archive.writestr('../escape', b'bad')
        builder.options.paths = [str(path), str(self.root / 'extract')]
        with self.assertRaises(ValueError):
            builder.materialize()
        self.assertFalse((self.root / 'escape').exists())

    def relay_builder(self, headers):
        builder = build.Builder(SimpleNamespace(output=self.root / 'out', cache=self.root / 'cache', offline=True))
        if headers is None:
            tag = builder.inputs['product']['source']['revision']
            git = ['git', '-C', str(build.ROOT)]
            if not shutil.which('git') or subprocess.run(git + ['rev-parse', '--verify', '--quiet', f'refs/tags/{tag}'],
                                                         capture_output=True).returncode:
                self.skipTest(f'local checkout has no accessible release tag {tag}')
        # The cached file is named by release; the URL ends in the header's path.
        records = {name: record for record in builder.inputs.values() for name in HEADERS
                   if record.get('urls', [''])[0].endswith('/' + name)}
        for name in HEADERS:
            record = records.get(name)
            self.assertIsNotNone(record, f'missing pinned header: {name}')
            path = builder.cache / record['id'] / record['file']
            if headers is None:
                build.write(path, subprocess.check_output(git + ['show', f'{tag}:{name}']))
            else:
                build.write(path, headers[name])
                record['sha256'] = build.digest(path)
        return builder

    def test_relay_matches_pinned_wire_declarations(self):
        self.relay_builder(HEADERS).check_relay(RELAY)

    def test_relay_matches_real_release_headers_when_tag_is_available(self):
        self.relay_builder(None).check_relay(RELAY)

    def test_changed_relay_values_identify_the_mismatching_fact(self):
        builder = self.relay_builder(HEADERS)
        text = RELAY.read_text(encoding='utf-8')
        relay = self.root / 'relay.c'
        for original, changed, fact in (
                ('header->magic = 0x52504145', 'header->magic = 0x52504146', 'ringMagic'),
                ('header->version = 2', 'header->version = 3', 'ringLayoutVersion'),
                ('bytes = 512 +', 'bytes = 513 +', 'ringHeaderBytes'),
                ('offset[0] = 512;', 'offset[0] = 513;', 'ringHeaderBytes'),
                ('offset[1] = 512 +', 'offset[1] = 513 +', 'ringHeaderBytes'),
                ('sizeof(Format) == 240', 'sizeof(Format) == 244', 'StreamFormat'),
                ('sizeof(Lane) == 20', 'sizeof(Lane) == 24', 'RingLane'),
                ('format) == 16', 'format) == 20', 'format'),
                ('lanes) == 272', 'lanes) == 276', 'lanes'),
                ('latency) == 364', 'latency) == 368', 'engineLatency'),
                ('.version = 1,', '.version = 2,', 'hostProtocolVersion'),
                ('sizeof(Open) == 792', 'sizeof(Open) == 796', 'HostOpenRequest'),
                ('editFrameHeaderBytes = 8', 'editFrameHeaderBytes = 9', 'frameHeaderBytes'),
                ('64u << 20', '64u << 19', 'maxEditPayload'),
                ('closeEditRequest = 6', 'closeEditRequest = 7', 'Close')):
            with self.subTest(fact=fact, changed=changed):
                self.assertIn(original, text)
                relay.write_text(text.replace(original, changed, 1), encoding='utf-8')
                with self.assertRaisesRegex(ValueError, fact) as error:
                    builder.check_relay(relay)
                for word in ('relay.c', builder.inputs['product']['source']['revision'], 'not HEAD'):
                    self.assertIn(word, str(error.exception))

    def test_a_commented_out_relay_fact_is_missing(self):
        builder = self.relay_builder(HEADERS)
        relay = self.root / 'relay.c'
        text = RELAY.read_text(encoding='utf-8')
        relay.write_text(text.replace('header->version = 2;', '/* header->version = 2; */'), encoding='utf-8')
        with self.assertRaisesRegex(ValueError, 'ringLayoutVersion') as error:
            builder.check_relay(relay)
        self.assertIn('missing', str(error.exception))

    def test_windows_rejects_a_missing_header_fact_before_staging_the_host(self):
        name = 'asio/StreamRing.h'
        builder = self.relay_builder({**HEADERS, name: HEADERS[name].replace(b'constexpr size_t', b'// constexpr size_t')})
        with self.assertRaisesRegex(ValueError, 'ringHeaderBytes') as error:
            builder.windows()
        for word in ('StreamRing.h', 'missing', 'relay.c', '512'):
            self.assertIn(word, str(error.exception))

    def test_changed_host_offset_expression_reports_both_values(self):
        name = 'asio/StreamRing.h'
        builder = self.relay_builder({**HEADERS, name: HEADERS[name].replace(b'2 * sizeof', b'3 * sizeof')})
        with self.assertRaisesRegex(ValueError, 'engineLatency') as error:
            builder.check_relay(RELAY)
        for word in ('StreamRing.h', '384', 'relay.c', '364'):
            self.assertIn(word, str(error.exception))

    def test_header_pins_must_follow_the_host_release(self):
        builder = self.relay_builder(HEADERS)
        record = next(item for item in builder.inputs.values() if item['id'] == 'product-edit-wire')
        record['urls'] = ['https://raw.githubusercontent.com/115dkk/EqualizerAPO-XT/main/vst/winehost/EditWire.h']
        with self.assertRaisesRegex(ValueError, 'EditWire.h'):
            builder.check_relay(RELAY)

    def test_repository_lock(self):
        options = SimpleNamespace(output=self.root / 'out', cache=self.root / 'cache')
        builder = build.Builder(options)
        destinations = set()
        for record in builder.inputs.values():
            if 'package' in record:
                self.assertTrue(record['urls'][1].startswith('https://launchpad.net/ubuntu/+archive/primary/+files/'))
            self.assertTrue('urls' in record or 'parent' in record, record['id'])
            for member in record.get('members', ()):
                self.assertIn(member['step'], build.STEPS)
                self.assertNotIn(member['destination'], destinations)
                destinations.add(member['destination'])
        self.assertIn('@native/libvst_rtld.so', destinations)
        for name in build.LOCAL_SOURCES:
            self.assertTrue((build.ROOT / name).is_file(), name)


if __name__ == '__main__':
    unittest.main(verbosity=2)
