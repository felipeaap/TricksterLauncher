"""Makes the compressed copy of each file that the launcher can download instead of the whole one.

    python pack_files.py <root> <hashes.json>

<root>: the folder the launchers read (C:\\www\\version\\v2). <hashes.json>: {"files": [{"p": path, "s": size, "h": sha256}, ...]}.
Copies go to <root>/packed/<sha256 of the file>.zst. packed/index.json says {sha256 of the file: [size, sha256] of the copy},
with [0, ""] for a file that does not shrink. What is already there is not made again, and nothing is ever deleted:
an older manifest can still be asking for it. Run it on the server, before the manifest is signed and published.
"""
import hashlib
import json
import os
import sys
import time
from pathlib import Path

from compression import zstd   # Python 3.14

LEVEL = 9            # 19 gains a little more and takes far longer on the server of the game
WORTH = 0.95         # a copy that saves less than 5% is not kept
LARGEST_WINDOW = 27  # what the decoder of the launcher accepts (128 MB)


def pack(source, digest, folder):
    """[size, sha256] of the copy; [0, ''] when it is not worth it."""
    raw = source.read_bytes()
    if hashlib.sha256(raw).hexdigest() != digest:
        raise SystemExit(f'{source} is not the file of the list; nothing was published')
    small = zstd.compress(raw, LEVEL)
    if len(small) > len(raw) * WORTH:
        return [0, '']
    assert zstd.get_frame_info(small).decompressed_size == len(raw) and zstd.decompress(small, options={zstd.DecompressionParameter.window_log_max: LARGEST_WINDOW}) == raw
    # In place only when it is whole: a copy cut short would stay there for ever.
    part = folder / f'{digest}.part'
    part.write_bytes(small)
    os.replace(part, folder / f'{digest}.zst')
    return [len(small), hashlib.sha256(small).hexdigest()]


def main(root, listed):
    folder = root / 'packed'
    folder.mkdir(exist_ok=True)
    index = folder / 'index.json'
    known = json.loads(index.read_bytes()) if index.is_file() else {}
    files = {f['h']: f for f in json.loads(listed.read_text(encoding='utf-8-sig'))['files']}
    there = {entry.name for entry in os.scandir(folder)}

    def save():
        part = folder / 'index.part'
        part.write_text(json.dumps(known, separators=(',', ':')), encoding='utf-8')
        os.replace(part, index)

    made, told = 0, time.monotonic()
    for digest, file in files.items():
        if digest in known and (not known[digest][0] or f'{digest}.zst' in there):
            continue
        known[digest] = pack(root / file['p'], digest, folder)
        made += 1
        if time.monotonic() - told > 20:
            save()   # stopped half way, it goes on from here
            print(f'{made} made', flush=True)
            told = time.monotonic()
    save()
    whole = sum(f['s'] for f in files.values())
    sent = sum(known[digest][0] or f['s'] for digest, f in files.items())
    print(f'{made} made, {len(files)} in all: {whole / 1e6:.0f} MB -> {sent / 1e6:.0f} MB')


if __name__ == '__main__':
    main(Path(sys.argv[1]), Path(sys.argv[2]))
