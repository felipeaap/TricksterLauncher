"""python -B -m unittest discover -s server/packed"""
import hashlib
import json
import os
import tempfile
import unittest
from pathlib import Path

from compression import zstd

import pack_files


class Pack(unittest.TestCase):
    def setUp(self):
        folder = tempfile.TemporaryDirectory()
        self.addCleanup(folder.cleanup)
        self.root = Path(folder.name)
        self.files = {'data/a.dat': b'trickster ' * 9000, 'b/same.dat': b'trickster ' * 9000, 'movie.mp4': os.urandom(5000)}
        for name, raw in self.files.items():
            (self.root / name).parent.mkdir(exist_ok=True)
            (self.root / name).write_bytes(raw)
        self.listed = self.root / 'hashes.json'
        self.listed.write_text(json.dumps({'files': [{'p': n, 's': len(r), 'h': hashlib.sha256(r).hexdigest()} for n, r in self.files.items()]}), encoding='utf-8-sig')

    def run_it(self):
        pack_files.main(self.root, self.listed)
        return json.loads((self.root / 'packed/index.json').read_bytes())

    def test_a_copy_for_each_content_that_shrinks(self):
        index = self.run_it()
        raw = self.files['data/a.dat']
        size, digest = index[hashlib.sha256(raw).hexdigest()]
        copy = (self.root / f'packed/{hashlib.sha256(raw).hexdigest()}.zst').read_bytes()
        self.assertEqual((len(copy), hashlib.sha256(copy).hexdigest(), zstd.decompress(copy)), (size, digest, raw))
        self.assertEqual(index[hashlib.sha256(self.files['movie.mp4']).hexdigest()], [0, ''])
        self.assertEqual(len(list((self.root / 'packed').iterdir())), 2)

    def test_only_what_is_missing_is_made(self):
        self.run_it()
        copy = next((self.root / 'packed').glob('*.zst'))
        before = copy.stat().st_mtime_ns
        self.run_it()
        self.assertEqual(copy.stat().st_mtime_ns, before)
        copy.unlink()
        self.run_it()
        self.assertTrue(copy.is_file())

    def test_a_file_changed_since_the_list_stops_it(self):
        (self.root / 'movie.mp4').write_bytes(b'other')
        with self.assertRaises(SystemExit):
            self.run_it()


if __name__ == '__main__':
    unittest.main()
