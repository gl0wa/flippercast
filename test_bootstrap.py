import hashlib
import io
from pathlib import Path
import tempfile
import unittest
from unittest.mock import patch

import bootstrap


class KitTest(unittest.TestCase):
    def test_digest_failure_leaves_no_kit(self):
        with tempfile.TemporaryDirectory() as tmp:
            out = Path(tmp) / 'kit'
            with patch('sys.argv', ['bootstrap.py', '--output', str(out)]), \
                 patch.object(bootstrap, 'urlopen', return_value=io.BytesIO(b'truncated')):
                with self.assertRaisesRegex(ValueError, 'Checksum mismatch'):
                    bootstrap.main()
            self.assertEqual(list(Path(tmp).iterdir()), [])

    def test_no_overwrite(self):
        with tempfile.TemporaryDirectory() as tmp:
            with patch('sys.argv', ['bootstrap.py', '--output', tmp]), \
                 patch.object(bootstrap, 'urlopen') as get, patch('sys.stderr', io.StringIO()):
                with self.assertRaises(SystemExit):
                    bootstrap.main()
                get.assert_not_called()

    def test_matching_release_sources(self):
        for name, repo in [("flippercast-tv-debug.apk", "flippercast-receiver"),
                           ("esp-flipper-s2.zip", "flippercast"),
                           ("flipper-f7-stock.zip", "flippercast")]:
            with self.subTest(name=name), tempfile.TemporaryDirectory() as tmp, \
                 patch.object(bootstrap, 'urlopen', return_value=io.BytesIO(b'')) as get:
                bootstrap.fetch(name, hashlib.sha256(b'').hexdigest(), Path(tmp))
                expected = f"https://github.com/gl0wa/{repo}/releases/download/{bootstrap.RELEASES[repo]}/{name}"
                get.assert_called_once_with(expected, timeout=60)

    def test_valid_asset(self):
        with tempfile.TemporaryDirectory() as tmp:
            data = b'demo'
            with patch.object(bootstrap, 'urlopen', return_value=io.BytesIO(data)):
                bootstrap.fetch('demo.zip', hashlib.sha256(data).hexdigest(), Path(tmp))
            self.assertEqual((Path(tmp) / 'demo.zip').read_bytes(), data)
