#!/usr/bin/env python3
"""Finds the pictures hearted on the handheld. Each folder with favorites has a hearts.txt that lists their names, one a line.
Usage: hearts.py CARD_OR_FOLDER            lists the favorites
       hearts.py CARD_OR_FOLDER --copy DEST  copies them into DEST, one folder of the card per sub folder
       hearts.py CARD_OR_FOLDER --icloud     copies them into the iCloud Drive folder Hearts, to share with a phone
       hearts.py --setup                     makes the iCloud Drive folder Hearts and says how to share it
Add --size full, half or quarter. Full is the untouched original. Half and quarter make a smaller JPEG with the Mac tool sips, at high quality."""
import os, shutil, subprocess, sys

ICLOUD = os.path.expanduser('~/Library/Mobile Documents/com~apple~CloudDocs/Hearts')

def put(src, out, size):
    if size == 'full':
        shutil.copy2(src, out); return
    w = subprocess.run(['sips', '-g', 'pixelWidth', '-g', 'pixelHeight', src], capture_output=True, text=True).stdout.split()
    longest = max(int(w[w.index('pixelWidth:') + 1]), int(w[w.index('pixelHeight:') + 1]))
    subprocess.run(['sips', '-Z', str(longest // (2 if size == 'half' else 4)), '-s', 'formatOptions', '92', src, '--out', out], capture_output=True, check=True)

def main():
    args = sys.argv[1:]
    if not args:
        print(__doc__); return 1
    if args[0] == '--setup':
        os.makedirs(ICLOUD, exist_ok=True)
        print('Made', ICLOUD)
        print('Now in Finder open iCloud Drive, right click Hearts, Share, Add People, and pick your wife.')
        print('Then run: python3 hearts.py /Volumes/YOURCARD --icloud --size full')
        return 0
    root = args[0]
    dest = args[args.index('--copy') + 1] if '--copy' in args else ICLOUD if '--icloud' in args else None
    size = args[args.index('--size') + 1] if '--size' in args else 'full'
    if size not in ('full', 'half', 'quarter'):
        print('size is full, half or quarter'); return 1
    total = 0
    for folder, _dirs, files in os.walk(root):
        if 'hearts.txt' not in files:
            continue
        with open(os.path.join(folder, 'hearts.txt'), encoding='utf-8', errors='replace') as f:
            names = [l.strip() for l in f if l.strip()]
        rel = os.path.relpath(folder, root)
        for n in names:
            src = os.path.join(folder, n)
            if not os.path.exists(src):
                print(f'missing  {os.path.join(rel, n)}')
                continue
            total += 1
            if dest:
                out = os.path.join(dest, rel if rel != '.' else '')
                os.makedirs(out, exist_ok=True)
                put(src, os.path.join(out, n), size)
                print(f'copied   {os.path.join(rel, n)}')
            else:
                print(os.path.join(rel, n))
    print(f'{total} favorite picture(s)')
    return 0

if __name__ == '__main__':
    sys.exit(main())
