"""Desktop imports must be readable by the actual firmware Vault implementation."""
import ctypes as C
from pathlib import Path
import subprocess
import tempfile
import unittest
import zlib
from unittest.mock import patch

import vault_import as vi


class ImportTest(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        cls.build = tempfile.TemporaryDirectory()
        lib = Path(cls.build.name) / 'vault.so'
        bridge = Path(cls.build.name) / 'vfs_bridge.o'
        subprocess.run(['cc', '-O2', '-fPIC', '-c',
                        '-I', str(vi.ROOT / 'components/vault/test/stub'),
                        '-I', str(vi.ROOT / 'components/vault/include'),
                        str(vi.ROOT / 'components/vault/test/vfs_bridge.c'),
                        '-o', str(bridge)], check=True)
        subprocess.run(['cc', '-O2', '-shared', '-fPIC', '-Wno-deprecated-declarations', '-DVAULT_TEST_MEMORY',
                        '-I', str(vi.ROOT / 'components/vault/include'),
                        '-I', str(vi.ROOT / 'components/monocypher'),
                        '-I', str(vi.ROOT / 'components/app_imgview/include'),
                        str(vi.ROOT / 'components/vault/vault_core.c'),
                        str(vi.ROOT / 'components/vault/test/memory.c'),
                        str(vi.ROOT / 'components/monocypher/monocypher.c'),
                        str(vi.ROOT / 'components/app_imgview/jpeg_enc.c'),
                        str(bridge),
                        '-o', str(lib)], check=True)
        cls.fw = C.CDLL(str(lib))
        cls.fw.vault_set_dir.argtypes = [C.c_char_p]
        for name in ('vault_create', 'vault_unlock'):
            fn = getattr(cls.fw, name)
            fn.argtypes, fn.restype = [C.c_char_p], C.c_bool
        cls.fw.vault_find.argtypes, cls.fw.vault_find.restype = [C.c_char_p], C.c_int
        cls.fw.vault_open.argtypes, cls.fw.vault_open.restype = [C.c_int], C.c_void_p
        cls.fw.vault_close.argtypes = [C.c_void_p]
        cls.fw.vault_read.argtypes = [C.c_void_p, C.c_uint64, C.c_void_p, C.c_size_t]
        cls.fw.vault_read.restype = C.c_ssize_t
        cls.fw.vault_put_begin.argtypes, cls.fw.vault_put_begin.restype = [C.c_char_p], C.c_void_p
        cls.fw.vault_put_write.argtypes = [C.c_void_p, C.c_void_p, C.c_size_t]
        cls.fw.vault_put_write.restype = C.c_bool
        cls.fw.vault_put_end.argtypes, cls.fw.vault_put_end.restype = [C.c_void_p, C.c_bool], C.c_bool
        cls.fw.test_vault_list.argtypes = [C.c_char_p, C.c_void_p, C.c_void_p, C.c_int]
        cls.fw.test_vault_list.restype = C.c_int
        cls.fw.test_vault_memory_limit.argtypes = [C.c_size_t]
        cls.fw.test_vault_memory_used.restype = C.c_size_t
        cls.fw.test_vault_memory_peak.restype = C.c_size_t
        cls.fw.vault_remove.argtypes, cls.fw.vault_remove.restype = [C.c_int], C.c_bool

    @classmethod
    def tearDownClass(cls):
        cls.fw.vault_lock()
        cls.build.cleanup()

    def setUp(self):
        self.fw.test_vault_memory_limit(8 * 1024 * 1024)
        self.tmp = tempfile.TemporaryDirectory()
        self.root = Path(self.tmp.name)
        self.card = self.root / 'card'
        self.card.mkdir()
        self.vault = self.card / '.system'
        self.fw.vault_set_dir(str(self.vault).encode())
        self.assertTrue(self.fw.vault_create(b'test password'))
        f = self.fw.vault_put_begin(b'existing.txt')
        self.assertTrue(self.fw.vault_put_write(f, b'keep me', 7))
        self.assertTrue(self.fw.vault_put_end(f, True))
        self.fw.vault_lock()
        self.source = self.root / 'Pictures'
        self.source.mkdir()

    def tearDown(self):
        self.fw.vault_lock()
        self.assertEqual(self.fw.test_vault_memory_used(), 0)
        self.tmp.cleanup()

    def snapshot(self):
        return {p.name: p.read_bytes() for p in self.vault.iterdir() if p.is_file()}

    def run_import(self, **kwargs):
        return vi.import_files(self.card, self.source, 'test password', progress=lambda _: None, **kwargs)

    def read(self, name, offset=0, size=4 * 1024 * 1024):
        i = self.fw.vault_find(name.encode())
        self.assertGreaterEqual(i, 0)
        f = self.fw.vault_open(i)
        self.assertTrue(f)
        try:
            buf = C.create_string_buffer(size)
            n = self.fw.vault_read(f, offset, buf, size)
            self.assertGreaterEqual(n, 0)
            return buf.raw[:n]
        finally:
            self.fw.vault_close(f)

    def listing(self, path):
        names, types = C.create_string_buffer(256 * 6001), C.create_string_buffer(6001)
        n = self.fw.test_vault_list(path.encode(), names, types, 6001)
        self.assertGreaterEqual(n, 0, 'VFS failed to open ' + path)
        return {names.raw[i * 256:(i + 1) * 256].split(b'\0')[0].decode(): types.raw[i]
                for i in range(n)}

    def test_imported_subfolders_with_limited_internal_memory(self):
        for group in range(7):
            folder = self.source / f'group{group}' / 'nested'
            folder.mkdir(parents=True)
            for i in range(100):
                (folder / f'note{i}.txt').write_text(f'{group}:{i}')
        self.assertEqual(self.run_import(), (700, 0))
        self.assertTrue(self.fw.vault_unlock(b'test password'))
        self.assertEqual(self.listing('/'), {'existing.txt': 8, 'Pictures': 4})
        self.assertEqual(self.listing('/Pictures'), {f'group{i}': 4 for i in range(7)})
        self.assertEqual(self.listing('/Pictures/group3'), {'nested': 4})
        self.assertEqual(len(self.listing('/Pictures/group3/nested')), 100)
        self.assertEqual(self.read('Pictures/group3/nested/note42.txt'), b'3:42')

    def test_large_vault_under_eight_mb_and_safe_write_failure(self):
        crypto = vi.Crypto()
        _, ki = crypto.keys('test password', (self.vault / 'h').read_bytes())
        records = vi.decode_index(crypto.unseal((self.vault / 'i').read_bytes(), ki))
        for i in range(36000):
            records[f'bulk/group{i // 1000}/note{i}.txt'.encode()] = (i.to_bytes(8, 'little'), 10)
        (self.vault / 'i').write_bytes(crypto.seal(vi.encode_index(records), ki))
        self.assertTrue(self.fw.vault_unlock(b'test password'))
        self.assertEqual(self.fw.vault_count(), 36001)
        self.assertLess(self.fw.test_vault_memory_peak(), 6 * 1024 * 1024)
        self.assertEqual(len(self.listing('/bulk')), 36)
        self.assertEqual(len(self.listing('/bulk/group35')), 1000)
        self.assertEqual(self.read('existing.txt'), b'keep me')
        # A failed allocation during a save must preserve both the old index and original.
        before = self.snapshot()
        used = self.fw.test_vault_memory_used()
        self.fw.test_vault_memory_limit(used + 16)
        f = self.fw.vault_put_begin(b'existing.txt')
        self.assertTrue(f)
        self.assertTrue(self.fw.vault_put_write(f, b'new', 3))
        self.assertFalse(self.fw.vault_put_end(f, True))
        self.assertFalse(self.fw.vault_remove(self.fw.vault_find(b'existing.txt')))
        self.assertEqual(self.snapshot(), before)
        self.assertEqual(self.read('existing.txt'), b'keep me')
        self.fw.test_vault_memory_limit(8 * 1024 * 1024)
        f = self.fw.vault_put_begin(b'added.txt')
        self.assertTrue(f)
        self.assertTrue(self.fw.vault_put_write(f, b'new', 3))
        self.assertTrue(self.fw.vault_put_end(f, True))
        self.fw.vault_lock()
        self.assertTrue(self.fw.vault_unlock(b'test password'))
        self.assertEqual(self.read('added.txt'), b'new')
        self.assertEqual(self.fw.vault_count(), 36002)
        saved = vi.decode_index(crypto.unseal((self.vault / 'i').read_bytes(), ki))
        self.assertEqual(len(saved), 36002)
        for _ in range(3):
            self.fw.vault_lock()
            self.assertEqual(self.fw.test_vault_memory_used(), 0)
            self.assertTrue(self.fw.vault_unlock(b'test password'))
            self.assertEqual(self.read('existing.txt'), b'keep me')

    def test_interrupted_index_commit_recovery(self):
        (self.vault / 'i').rename(self.vault / 'i.prev')
        self.assertTrue(self.fw.vault_unlock(b'test password'))
        self.assertEqual(self.read('existing.txt'), b'keep me')
        self.fw.vault_lock()
        (self.source / 'note.txt').write_text('new')
        self.run_import()
        self.assertFalse((self.vault / 'i.prev').exists())
        self.assertTrue(self.fw.vault_unlock(b'test password'))
        self.assertEqual(self.read('existing.txt'), b'keep me')

    def test_import_more_than_six_thousand_entries(self):
        # Real desktop import across the former ceiling, with nested directories.
        for i in range(6100):
            folder = self.source / f'group{i // 200}'
            folder.mkdir(exist_ok=True)
            (folder / f'{i}.txt').write_text(str(i))
        self.assertEqual(self.run_import(), (6100, 0))
        self.assertTrue(self.fw.vault_unlock(b'test password'))
        self.assertEqual(self.fw.vault_count(), 6101)
        self.assertEqual(self.read('Pictures/group30/6099.txt'), b'6099')

    def jpeg(self):
        chunks = []
        sink_type = C.CFUNCTYPE(C.c_int, C.c_void_p, C.c_void_p, C.c_size_t)
        @sink_type
        def sink(ctx, p, n):
            chunks.append(C.string_at(p, n))
            return 0
        self.fw.jenc_new.argtypes = [C.c_int, C.c_int, C.c_int, sink_type, C.c_void_p, C.c_void_p, C.c_size_t]
        self.fw.jenc_new.restype = C.c_void_p
        self.fw.jenc_rows.argtypes = [C.c_void_p, C.c_void_p, C.c_int]
        self.fw.jenc_rows.restype = C.c_bool
        self.fw.jenc_finish.argtypes = [C.c_void_p]
        self.fw.jenc_finish.restype = C.c_bool
        w, h = 320, 240
        pixels = bytes(v for y in range(h) for x in range(w) for v in (x % 256, y % 256, (x + y) % 256))
        encoder = self.fw.jenc_new(w, h, 85, sink, None, None, 0)
        self.assertTrue(encoder)
        self.assertTrue(self.fw.jenc_rows(encoder, pixels, h))
        self.assertTrue(self.fw.jenc_finish(encoder))
        return b''.join(chunks)

    def test_image_caches_and_rerun_fill_missing_caches(self):
        original = self.jpeg()
        image = self.source / 'photo.jpg'
        image.write_bytes(original)
        self.assertEqual(self.run_import(), (1, 0))
        self.assertTrue(self.fw.vault_unlock(b'test password'))
        b = self.read('Pictures/.cache/photo.jpg.b')
        q = self.read('Pictures/.cache/photo.jpg.q')
        r = self.read('Pictures/.cache/photo.jpg.r')
        key = vi.image_key(b'Pictures/photo.jpg', len(original))
        self.assertEqual(vi.struct.unpack('<II', b[:8]), ((116 << 16) | 102, key))
        self.assertEqual(len(b), 8 + 116 * 102 * 2)
        crypto = vi.Crypto()
        check = crypto.lib.desktop_vault_check_cache
        check.argtypes = [C.c_void_p, C.c_size_t, C.c_uint32, C.c_void_p, C.c_size_t, C.c_void_p, C.c_size_t]
        check.restype = C.c_int
        self.assertEqual(check(original, len(original), key, q, len(q), r, len(r)), 1)
        self.fw.vault_lock()
        kf, ki = crypto.keys('test password', (self.vault / 'h').read_bytes())
        records = vi.decode_index(crypto.unseal((self.vault / 'i').read_bytes(), ki))
        original_record = records[b'Pictures/photo.jpg']
        # Simulate an earlier import which had only a thumbnail.
        for kind in ('q', 'r'):
            ident, _ = records.pop(f'Pictures/.cache/photo.jpg.{kind}'.encode())
            (self.vault / ('f' + ident.hex())).unlink()
        (self.vault / 'i').write_bytes(crypto.seal(vi.encode_index(records), ki))
        image.write_bytes(b'a changed local file must not affect caches for the stored original')
        self.assertEqual(self.run_import(), (0, 1))
        records = vi.decode_index(crypto.unseal((self.vault / 'i').read_bytes(), ki))
        self.assertEqual(records[b'Pictures/photo.jpg'], original_record)
        self.assertTrue(self.fw.vault_unlock(b'test password'))
        self.assertEqual(self.read('Pictures/photo.jpg'), original)
        self.assertEqual(self.read('Pictures/.cache/photo.jpg.b'), b)
        self.assertEqual(self.read('Pictures/.cache/photo.jpg.q'), q)
        self.assertEqual(self.read('Pictures/.cache/photo.jpg.r'), r)
        self.fw.vault_lock()
        before = self.snapshot()
        self.assertEqual(self.run_import(), (0, 1))
        self.assertEqual(self.snapshot(), before)

    def test_png_thumbnail_and_cache_failure_preserves_vault(self):
        def chunk(kind, data):
            return vi.struct.pack('>I', len(data)) + kind + data + vi.struct.pack('>I', zlib.crc32(kind + data))
        png = b'\x89PNG\r\n\x1a\n' + chunk(b'IHDR', vi.struct.pack('>IIBBBBB', 2, 2, 8, 2, 0, 0, 0))
        png += chunk(b'IDAT', zlib.compress((b'\0' + b'\xff\0\0' * 2) * 2)) + chunk(b'IEND', b'')
        (self.source / 'red.png').write_bytes(png)
        self.run_import()
        self.assertTrue(self.fw.vault_unlock(b'test password'))
        thumb = self.read('Pictures/.cache/red.png.b')
        self.assertEqual(thumb[8:], b'\xf8\0' * (116 * 102))
        self.assertEqual(self.fw.vault_find(b'Pictures/.cache/red.png.q'), -1)
        self.fw.vault_lock()
        crypto = vi.Crypto()
        _, ki = crypto.keys('test password', (self.vault / 'h').read_bytes())
        records = vi.decode_index(crypto.unseal((self.vault / 'i').read_bytes(), ki))
        ident, _ = records.pop(b'Pictures/.cache/red.png.b')
        (self.vault / ('f' + ident.hex())).unlink()
        (self.vault / 'i').write_bytes(crypto.seal(vi.encode_index(records), ki))
        before = self.snapshot()
        with patch.object(vi, 'durable_write', side_effect=OSError('card removed during cache write')):
            with self.assertRaises(OSError):
                self.run_import()
        self.assertEqual(self.snapshot(), before)

    def test_large_nested_empty_and_existing_files(self):
        (self.source / 'sub').mkdir()
        data = bytes(range(256)) * 10000 + b'tail'
        (self.source / 'sub/café.bin').write_bytes(data)
        (self.source / 'empty.txt').write_bytes(b'')
        (self.source / '.DS_Store').write_bytes(b'ignored')
        self.assertEqual(self.run_import(), (2, 0))
        self.assertTrue(self.fw.vault_unlock(b'test password'))
        self.assertEqual(self.read('Pictures/sub/café.bin'), data)
        self.assertEqual(self.read('Pictures/sub/café.bin', 63, 1031), data[63:1094])
        self.assertEqual(self.read('Pictures/empty.txt'), b'')
        self.assertEqual(self.read('existing.txt'), b'keep me')
        self.assertEqual((self.source / 'sub/café.bin').read_bytes(), data)

    def test_wrong_password_and_bad_index_change_nothing(self):
        (self.source / 'note.txt').write_text('test')
        before = self.snapshot()
        with self.assertRaisesRegex(ValueError, 'Incorrect Vault password'):
            vi.import_files(self.card, self.source, 'wrong', progress=lambda _: None)
        self.assertEqual(self.snapshot(), before)
        index = self.vault / 'i'
        index.write_bytes(index.read_bytes()[:-1] + b'X')
        before = self.snapshot()
        with self.assertRaises(ValueError):
            self.run_import()
        self.assertEqual(self.snapshot(), before)

    def test_skip_and_replace(self):
        p = self.source / 'note.txt'
        p.write_text('first')
        self.run_import()
        p.write_text('second')
        self.assertEqual(self.run_import(), (0, 1))
        self.assertTrue(self.fw.vault_unlock(b'test password'))
        self.assertEqual(self.read('Pictures/note.txt'), b'first')
        f = self.fw.vault_put_begin(b'Pictures/.cache/note.txt.t')
        self.assertTrue(self.fw.vault_put_write(f, b'old cache', 9))
        self.assertTrue(self.fw.vault_put_end(f, True))
        self.fw.vault_lock()
        self.assertEqual(self.run_import(replace=True), (1, 0))
        self.assertTrue(self.fw.vault_unlock(b'test password'))
        self.assertEqual(self.read('Pictures/note.txt'), b'second')
        self.assertEqual(self.read('existing.txt'), b'keep me')
        self.assertEqual(self.fw.vault_find(b'Pictures/.cache/note.txt.t'), -1)

    def test_space_and_file_folder_collisions_change_nothing(self):
        (self.source / 'note.txt').write_text('test')
        before = self.snapshot()
        with patch.object(vi.shutil, 'disk_usage', return_value=type('Usage', (), {'free': 0})()):
            with self.assertRaisesRegex(ValueError, 'free space'):
                self.run_import()
        self.assertEqual(self.snapshot(), before)
        with self.assertRaisesRegex(ValueError, 'both a file and a folder'):
            self.run_import(into='existing.txt')
        self.assertEqual(self.snapshot(), before)

    def test_failure_before_commit_preserves_old_vault(self):
        (self.source / 'note.txt').write_text('test')
        before = self.snapshot()
        with patch.object(vi.Crypto, 'seal', side_effect=OSError('simulated full card')):
            with self.assertRaises(OSError):
                self.run_import()
        self.assertEqual(self.snapshot(), before)
        self.assertEqual(sorted(p.name for p in self.vault.iterdir()), sorted(before))
        self.assertTrue(self.fw.vault_unlock(b'test password'))
        self.assertEqual(self.read('existing.txt'), b'keep me')

    def test_limits_links_and_incomplete_creation(self):
        (self.source / ('a' * 64)).write_text('too long')
        before = self.snapshot()
        with self.assertRaises(ValueError):
            self.run_import()
        self.assertEqual(self.snapshot(), before)
        (self.source / ('a' * 64)).unlink()
        (self.source / 'link').symlink_to(self.root / 'other')
        with self.assertRaises(ValueError):
            self.run_import()
        (self.source / 'link').unlink()
        # A header-only Vault can be left by old firmware creation failures.
        (self.vault / 'i').unlink()
        (self.source / 'note.txt').write_text('recovered')
        self.run_import()
        self.assertTrue(self.fw.vault_unlock(b'test password'))
        self.assertEqual(self.read('Pictures/note.txt'), b'recovered')


if __name__ == '__main__':
    unittest.main()
