#!/usr/bin/env python3
"""Encrypt files directly onto a mounted Casio SD card, using its existing Vault."""
import argparse
import ctypes as C
import getpass
import hashlib
import os
from pathlib import Path
import secrets
import shutil
import struct
import subprocess
import sys
import tempfile

ROOT = Path(__file__).resolve().parent.parent
MAX_FILES = 6000
CHUNK = 1024 * 1024  # a multiple of the cipher's 64-byte block


class Crypto:
    def __init__(self):
        sources = [ROOT / 'tools/vault_crypto.c', ROOT / 'tools/vault_images.c', ROOT / 'components/monocypher/monocypher.c']
        header = ROOT / 'components/monocypher/monocypher.h'
        dependencies = [ROOT / p for p in ('components/app_imgview/jpeg_fast.c',
            'components/app_imgview/include/jpeg_fast.h', 'components/stb_image/include/stb_image.h',
            'tools/vault_host/esp_heap_caps.h', 'tools/vault_host/esp_timer.h')]
        digest = hashlib.sha256(b''.join(p.read_bytes() for p in [*sources, header, *dependencies])).hexdigest()[:16]
        cache = Path.home() / 'Library/Caches/CasioVault' if sys.platform == 'darwin' else Path.home() / '.cache/casio-vault'
        cache.mkdir(parents=True, exist_ok=True, mode=0o700)
        lib = cache / f'crypto-{digest}.so'
        if not lib.exists():
            fd, tmp = tempfile.mkstemp(dir=cache, suffix='.so')
            os.close(fd)
            try:
                subprocess.run(['cc', '-O2', '-shared', '-fPIC', '-I', str(header.parent),
                                '-I', str(ROOT / 'tools/vault_host'),
                                '-I', str(ROOT / 'components/app_imgview/include'),
                                '-I', str(ROOT / 'components/stb_image/include'),
                                *(str(p) for p in sources), '-o', tmp], check=True)
                os.replace(tmp, lib)
            finally:
                Path(tmp).unlink(missing_ok=True)
        self.lib = C.CDLL(str(lib))
        ptr = C.c_void_p
        self.lib.desktop_vault_keys.argtypes = [ptr, ptr, C.c_uint, ptr, C.c_uint, C.c_uint]
        self.lib.desktop_vault_keys.restype = C.c_int
        self.lib.crypto_blake2b_keyed.argtypes = [ptr, C.c_size_t, ptr, C.c_size_t, ptr, C.c_size_t]
        self.lib.crypto_aead_lock.argtypes = [ptr, ptr, ptr, ptr, ptr, C.c_size_t, ptr, C.c_size_t]
        self.lib.crypto_aead_unlock.argtypes = [ptr, ptr, ptr, ptr, ptr, C.c_size_t, ptr, C.c_size_t]
        self.lib.crypto_aead_unlock.restype = C.c_int
        self.lib.crypto_chacha20_x.argtypes = [ptr, ptr, C.c_size_t, ptr, ptr, C.c_uint64]
        self.lib.crypto_chacha20_x.restype = C.c_uint64
        self.lib.desktop_vault_caches.argtypes = [ptr, C.c_size_t, C.c_uint32,
            C.POINTER(ptr), C.POINTER(C.c_size_t), C.POINTER(ptr), C.POINTER(C.c_size_t),
            C.POINTER(ptr), C.POINTER(C.c_size_t)]
        self.lib.desktop_vault_caches.restype = C.c_int
        self.lib.desktop_vault_free.argtypes = [ptr]

    def keys(self, password, header):
        if len(header) != 44 or header[:4] != b'SV1\0':
            raise ValueError('Vault header is damaged or has an unsupported format.')
        memory, passes = struct.unpack_from('<II', header, 4)
        out = C.create_string_buffer(64)
        password = password.encode('utf-8')
        if self.lib.desktop_vault_keys(out, password, len(password), header[12:28], memory, passes):
            raise ValueError('Cannot derive Vault keys: invalid header or insufficient memory.')
        kf, ki = out.raw[:32], out.raw[32:]
        check = C.create_string_buffer(16)
        self.lib.crypto_blake2b_keyed(check, 16, ki, 32, b'check', 5)
        if not secrets.compare_digest(check.raw, header[28:44]):
            raise ValueError('Incorrect Vault password. Nothing was changed.')
        return kf, ki

    def unseal(self, data, key):
        if len(data) < 44:
            raise ValueError('Vault file list is damaged. Nothing was changed.')
        out = C.create_string_buffer(len(data) - 40)
        if self.lib.crypto_aead_unlock(out, data[24:40], key, data[:24], None, 0, data[40:], len(data) - 40):
            raise ValueError('Vault file list could not be verified. Nothing was changed.')
        return out.raw

    def seal(self, data, key):
        nonce = secrets.token_bytes(24)
        out, tag = C.create_string_buffer(len(data)), C.create_string_buffer(16)
        self.lib.crypto_aead_lock(out, tag, key, nonce, None, 0, data, len(data))
        return nonce + tag.raw + out.raw

    def encrypt(self, data, key, nonce, offset):
        out = C.create_string_buffer(len(data))
        self.lib.crypto_chacha20_x(out, data, len(data), key, nonce, offset // 64)
        return out.raw

    def image_caches(self, data, key):
        pointers = [C.c_void_p() for _ in range(3)]
        sizes = [C.c_size_t() for _ in range(3)]
        args = [arg for p, n in zip(pointers, sizes) for arg in (C.byref(p), C.byref(n))]
        try:
            if self.lib.desktop_vault_caches(data, len(data), key, *args):
                raise ValueError('Image could not be decoded for its caches.')
            return {kind: C.string_at(p, n.value) for kind, p, n in zip('bqr', pointers, sizes) if p.value}
        finally:
            for p in pointers:
                if p.value:
                    self.lib.desktop_vault_free(p)


def image_key(name, size):
    key = 2166136261
    for c in b'/sdcard/.vault/' + name:
        key = ((key ^ c) * 16777619) & 0xffffffff
    key = ((key ^ (size & 0xffffffff)) * 16777619) & 0xffffffff
    return (key * 16777619) & 0xffffffff  # Vault stat's modification time is zero.


def cache_names(name):
    folder, _, base = name.rpartition(b'/')
    prefix = (folder + b'/' if folder else b'') + b'.cache/' + base + b'.'
    ext = base.rsplit(b'.', 1)[-1].lower()
    kinds = 'bqr' if ext in (b'jpg', b'jpeg') else 'b' if ext in (b'png', b'bmp', b'gif') else ''
    return {kind: prefix + kind.encode() for kind in kinds}


def decode_index(data):
    count, = struct.unpack_from('<I', data)
    if count > MAX_FILES:
        raise ValueError('Invalid Vault file count.')
    records, pos = {}, 4
    for _ in range(count):
        ident, size, length = struct.unpack_from('<8sQH', data, pos)
        pos += 18
        name = data[pos:pos + length]
        if not 0 < length < 120 or len(name) != length or b'\0' in name or name in records:
            raise ValueError('Invalid Vault file list.')
        records[name] = (ident, size)
        pos += length
    if pos != len(data):
        raise ValueError('Unexpected data in Vault file list.')
    return records


def encode_index(records):
    return struct.pack('<I', len(records)) + b''.join(
        struct.pack('<8sQH', ident, size, len(name)) + name
        for name, (ident, size) in records.items())


def collect(source, into=''):
    source = source.resolve(strict=True)
    prefix = Path(into) if into else Path()
    if prefix.is_absolute() or any(p in ('.', '..') or p.startswith('.') for p in prefix.parts):
        raise ValueError('Destination must be a relative folder inside Vault.')
    if source.is_file():
        paths = [(source, prefix / source.name)]
    elif source.is_dir():
        paths = []
        for folder, dirs, files in os.walk(source, followlinks=False):
            dirs[:] = sorted(d for d in dirs if not d.startswith('.'))
            for d in dirs:
                if (Path(folder) / d).is_symlink():
                    raise ValueError('Symbolic links are not supported: ' + str(Path(folder) / d))
            for name in sorted(files):
                if not name.startswith('.'):
                    p = Path(folder) / name
                    paths.append((p, prefix / source.name / p.relative_to(source)))
    else:
        raise ValueError('Choose a regular file or folder.')
    result = []
    for path, name in paths:
        if path.is_symlink() or not path.is_file():
            raise ValueError('Not a regular file: ' + str(path))
        encoded = name.as_posix().encode('utf-8')
        if len(encoded) >= 120 or b'..' in encoded or b'\\' in encoded or any(
                len(p.encode('utf-8')) >= 64 or p.startswith('.') for p in name.parts):
            raise ValueError('Name is too long or unsupported by the handheld: ' + str(name))
        if path.stat().st_size > 0x7fffffff - 24:
            raise ValueError('File exceeds the handheld 2 GB limit: ' + str(path))
        result.append((path, encoded))
    return result


def durable_write(path, data):
    with path.open('xb') as f:
        f.write(data)
        f.flush()
        os.fsync(f.fileno())


def import_files(card, source, password, into='', replace=False, progress=print):
    card = Path(card).resolve(strict=True)
    vault = card / '.system'
    if not (vault / 'h').is_file():
        raise ValueError('No existing Vault on this card. Create one on the handheld first.')
    source = Path(source).resolve(strict=True)
    if source == vault or vault in source.parents or source == card or source in vault.parents:
        raise ValueError('Choose a source folder outside the encrypted Vault and card root.')
    files = collect(source, into)
    if not files:
        raise ValueError('No files to import (hidden files are skipped).')
    lock = vault / '.desktop-import.lock'
    try:
        lock.mkdir()
    except FileExistsError:
        raise ValueError(f'Another import is active, or was interrupted. If none is running, remove {lock} and retry.')
    created, obsolete, committed, stage = [], [], False, None
    try:
        crypto = Crypto()
        kf, ki = crypto.keys(password, (vault / 'h').read_bytes())
        index = vault / 'i'
        original = index.read_bytes() if index.exists() else None
        records = decode_index(crypto.unseal(original, ki)) if original is not None else {}
        selected = [(p, n) for p, n in files if replace or n not in records]
        skipped = len(files) - len(selected)
        images = [(p, n, cache_names(n)) for p, n in files if cache_names(n)]
        images = [(p, n, caches) for p, n, caches in images
                  if replace or any(c not in records for c in caches.values())]
        for _, _, caches in images:
            if any(len(c) >= 120 for c in caches.values()):
                raise ValueError('An image path is too long for its cache names. Use shorter folder/file names.')
        names = set(records) | {n for _, n in selected}
        if any(b'/'.join(parts[:i]) in names for name in names
               for parts in [name.split(b'/')] for i in range(1, len(parts))):
            raise ValueError('A destination name would be both a file and a folder. Choose a different --into folder.')
        if len(names | {c for _, _, caches in images for c in caches.values()}) > MAX_FILES:
            raise ValueError('This import would exceed the Vault limit of 6000 files, including image caches.')
        if not selected and not images:
            progress(f'Nothing added; {skipped} existing files skipped.')
            return 0, skipped
        needed = sum(p.stat().st_size + 24 for p, _ in selected) + 2 * 1024 * 1024
        if shutil.disk_usage(card).free < needed:
            raise ValueError('Not enough free space on the SD card for this import.')
        stage = Path(tempfile.mkdtemp(prefix='.import-', dir=vault))
        for number, (path, name) in enumerate(selected, 1):
            progress(f'[{number}/{len(selected)}] {name.decode("utf-8")}')
            while True:
                ident = secrets.token_bytes(8)
                target = vault / ('f' + ident.hex())
                if not target.exists():
                    break
            nonce, size = secrets.token_bytes(24), 0
            tmp = stage / target.name
            with path.open('rb') as src, tmp.open('xb') as dst:
                dst.write(nonce)
                while True:
                    data = src.read(CHUNK)
                    if not data:
                        break
                    dst.write(crypto.encrypt(data, kf, nonce, size))
                    size += len(data)
                dst.flush()
                os.fsync(dst.fileno())
            if name in records:
                obsolete.append(vault / ('f' + records[name][0].hex()))
                folder, _, base = name.rpartition(b'/')
                cache_prefix = (folder + b'/' if folder else b'') + b'.cache/' + base + b'.'
                for cached in list(records):
                    if cached.startswith(cache_prefix) and len(cached) == len(cache_prefix) + 1:
                        obsolete.append(vault / ('f' + records.pop(cached)[0].hex()))
            os.replace(tmp, target)
            created.append(target)
            records[name] = (ident, size)
        generated = 0
        for number, (_, name, caches) in enumerate(images, 1):
            progress(f'[Cache {number}/{len(images)}] {name.decode("utf-8")}')
            ident, size = records[name]
            encrypted = (vault / ('f' + ident.hex())).read_bytes()
            if len(encrypted) != size + 24:
                raise ValueError('An encrypted source image is incomplete: ' + name.decode('utf-8'))
            # Read the stored original, including on reruns: a changed local source
            # must never create a cache for the wrong version of an image.
            data = crypto.encrypt(encrypted[24:], kf, encrypted[:24], 0)
            try:
                blobs = crypto.image_caches(data, image_key(name, size))
            except ValueError as e:
                progress(f'Cache skipped for {name.decode("utf-8")}: {e}')
                continue
            for kind, blob in blobs.items():
                cached_name = caches[kind]
                if cached_name in records:
                    continue
                if shutil.disk_usage(card).free < len(blob) + 1024 * 1024:
                    raise ValueError('Not enough free space for image caches.')
                while True:
                    cached_id = secrets.token_bytes(8)
                    target = vault / ('f' + cached_id.hex())
                    if not target.exists():
                        break
                nonce = secrets.token_bytes(24)
                tmp = stage / target.name
                durable_write(tmp, nonce + crypto.encrypt(blob, kf, nonce, 0))
                os.replace(tmp, target)
                created.append(target)
                records[cached_name] = (cached_id, len(blob))
                generated += 1
        # Commit the file list only after every new encrypted file is complete.
        durable_write(stage / 'i', crypto.seal(encode_index(records), ki))
        current = index.read_bytes() if index.exists() else None
        if current != original:
            raise ValueError('Vault changed during the import. Retry with no other importer running.')
        os.replace(stage / 'i', index)
        committed = True
        for path in obsolete:
            try:
                path.unlink(missing_ok=True)
            except OSError:
                progress('An old encrypted copy could not be removed: ' + path.name)
        progress(f'Done: {len(selected)} files imported; {skipped} existing originals skipped; {generated} image caches added. Eject the SD card before removing it.')
        return len(selected), skipped
    finally:
        if not committed:
            for path in created:
                path.unlink(missing_ok=True)
        if stage:
            shutil.rmtree(stage, ignore_errors=True)
        lock.rmdir()


def choose_folder(prompt):
    # Arguments are passed as data, never interpolated into AppleScript source.
    script = 'on run argv\nPOSIX path of (choose folder with prompt (item 1 of argv))\nend run'
    result = subprocess.run(['osascript', '-e', script, prompt], text=True, capture_output=True)
    if result.returncode:
        raise ValueError('Folder selection cancelled.')
    return Path(result.stdout.strip())


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('source', nargs='?', type=Path, help='File or folder to import; folders keep their name')
    parser.add_argument('--card', type=Path, help='Mounted SD card, e.g. /Volumes/CASSIOPEIA')
    parser.add_argument('--into', default='', help='Optional destination folder inside Vault')
    parser.add_argument('--replace', action='store_true', help='Replace matching names; default skips existing files')
    args = parser.parse_args()
    try:
        if args.card is None:
            args.card = choose_folder('Choose the Casio SD card (the whole card, not its modes folder)')
        if args.source is None:
            args.source = choose_folder('Choose the folder to add to Vault')
        print(f'SD card: {args.card}\nSource: {args.source}\nExisting files: {"replace matching names" if args.replace else "skip matching names"}')
        print('Original source files stay where they are. Enter your existing Vault password below.')
        password = getpass.getpass('Vault password (hidden): ')
        import_files(args.card, args.source, password, args.into, args.replace)
        return 0
    except (ValueError, OSError, struct.error, subprocess.CalledProcessError) as e:
        print(f'Import stopped: {e}', file=sys.stderr)
        return 1
    except KeyboardInterrupt:
        print('\nImport cancelled.', file=sys.stderr)
        return 130


if __name__ == '__main__':
    sys.exit(main())
