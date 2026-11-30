# Add files to Vault from your computer

Put the SD card in your Mac and double-click **vault-import.command** in this
project's `tools` folder.

1. Select the SD card itself, such as `/Volumes/CASSIOPEIA`.
2. Select the folder you want to add.
3. Enter your existing Vault password in the Terminal window. It stays hidden as you type.
4. Wait for `Done`, then eject the SD card in Finder and put it back in the handheld.
5. Unlock Vault normally. The files are ready; no device import or encryption pass is needed.

A folder named `Pictures` appears as `Pictures` inside Vault, with its subfolders.
The tool merges into your existing Vault. Matching originals are skipped, and source files
stay untouched. Images also get the same encrypted caches as normal folders: a 116 by 102
thumbnail, plus an eighth-size overview with JPEG zoom checkpoints and a quarter-size copy
for baseline JPEGs. PNG, BMP, GIF and progressive JPEG get thumbnails, as in the viewer.
Rerun the same folder to fill missing caches from an earlier import; existing originals
and complete caches are kept. Cache generation reads the encrypted original already in
Vault, so a changed local source cannot produce previews for the wrong image. Hidden files and folders (including Mac metadata) are skipped.
It requires an existing Vault created on the handheld and never resets its password.
Use firmware 0.5.150 or later to use quarter-size Vault caches. Earlier versions can use
the thumbnails and eighth-size caches.

The computer uses the same Monocypher code as the handheld. It encrypts each file onto
the SD card, then commits the encrypted file list after all files finish. A failed
import before that commit leaves the existing file list and its files intact.
The password is read interactively, never passed in command arguments or saved.
Python 3 and a C compiler are required; the small crypto library builds automatically
on the first run and is cached on the computer. Both are available on this Mac.

For a single file, a different destination, or deliberate replacement, use Terminal:

```sh
python3 tools/vault_import.py --card /Volumes/CASSIOPEIA ~/Pictures/Trip
python3 tools/vault_import.py --card /Volumes/CASSIOPEIA --into Documents ~/Desktop/notes.txt
python3 tools/vault_import.py --card /Volumes/CASSIOPEIA --replace ~/Pictures/Trip
```

`--replace` replaces only matching names, removes their old picture cache entries,
and keeps unrelated Vault files. Without it, existing files are skipped.
Firmware 0.5.151 removes the fixed 6000-entry limit. Vault metadata grows as needed
and stores names compactly; available handheld RAM and SD space remain practical
limits. The importer no longer rejects large folders by entry count. Install 0.5.151
or later before importing more than 6000 entries (originals and caches combined).
Paths must be shorter than 120 UTF-8 bytes, individual names shorter than 64 UTF-8
bytes in the file manager, and hidden cache paths must fit within 119 bytes.
The importer checks these filename limits.
Files larger than the handheld's approximately 2 GB file offset limit are refused.

If an import is forcibly stopped or the computer loses power, some new encrypted files
may remain unused. The lock folder `.system/.desktop-import.lock` may also remain;
remove that empty folder only after confirming no importer is running, then retry.
Keep the card inserted until the import finishes and always eject it before removal.

Tests run desktop imports through the actual firmware Vault reader, including random
access across encryption blocks, files larger than an import chunk, empty files,
Unicode paths, replacement, wrong passwords, damaged indexes, and failed imports:

```sh
python3 -m unittest discover -s tools -p test_vault_import.py -v
```

Slideshow in Vault: open a picture and press 1–9 for that many seconds per slide.
Space pauses/resumes in Vault; 0 stops. T then a number then S or M sets a custom
interval in seconds or minutes. S restarts with the saved interval. Pictures loop
within the current folder. Leaving the picture stops the slideshow.
