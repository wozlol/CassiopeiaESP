"""Desktop imports must be readable by the actual firmware Vault implementation."""
import ctypes as C
from pathlib import Path
import subprocess
import tempfile
import unittest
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
        subprocess.run(['cc', '-O2', '-shared', '-fPIC', '-Wno-deprecated-declarations',
                        '-I', str(vi.ROOT / 'components/vault/include'),
                        '-I', str(vi.ROOT / 'components/monocypher'),
                        str(vi.ROOT / 'components/vault/vault_core.c'),
                        str(vi.ROOT / 'components/monocypher/monocypher.c'),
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

    @classmethod
    def tearDownClass(cls):
        cls.fw.vault_lock()
        cls.build.cleanup()

    def setUp(self):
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
