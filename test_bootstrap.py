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

    def test_removed_option_fails_before_download(self):
        with tempfile.TemporaryDirectory() as tmp:
            out = Path(tmp) / 'kit'
            with patch('sys.argv', ['bootstrap.py', '--with-android', '--output', str(out)]), \
                 patch.object(bootstrap, 'urlopen') as get, patch('sys.stderr', io.StringIO()) as err:
                with self.assertRaises(SystemExit) as exc:
                    bootstrap.main()
                self.assertEqual(exc.exception.code, 2)
                self.assertIn('--with-android', err.getvalue())
                get.assert_not_called()
                self.assertEqual(list(Path(tmp).iterdir()), [])

    def test_fetch_rejects_apk_before_download(self):
        with tempfile.TemporaryDirectory() as tmp, patch.object(bootstrap, 'urlopen') as get:
            with self.assertRaisesRegex(ValueError, 'Invalid release asset'):
                bootstrap.fetch('flippercast-tv-debug.apk', 'a' * 64, Path(tmp))
            get.assert_not_called()

    def test_core_release_downloads(self):
        data = b'demo'
        for name in ('esp-flipper-s2.zip', 'flipper-f7-stock.zip'):
            with self.subTest(name=name), tempfile.TemporaryDirectory() as tmp, \
                 patch.object(bootstrap, 'urlopen', return_value=io.BytesIO(data)) as get:
                bootstrap.fetch(name, hashlib.sha256(data).hexdigest(), Path(tmp))
                expected = f"https://github.com/gl0wa/flippercast/releases/download/{bootstrap.RELEASE}/{name}"
                get.assert_called_once_with(expected, timeout=60)
                self.assertEqual((Path(tmp) / name).read_bytes(), data)
