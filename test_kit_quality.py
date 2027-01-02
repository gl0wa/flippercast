"""Release regression tests without hardware or network access."""
import hashlib
from io import BytesIO
from pathlib import Path
import stat
import tempfile
import unittest
from unittest.mock import patch
import warnings
from zipfile import ZipFile, ZipInfo

import bootstrap
import verify_kit


class QualityTests(unittest.TestCase):
    def setUp(self):
        temp = tempfile.TemporaryDirectory()
        self.addCleanup(temp.cleanup)
        self.directory = Path(temp.name)

    def test_partial_kit_is_never_published(self):
        names = ['esp-flipper-s2.zip', 'flipper-f7-stock.zip']
        hashes = {n: hashlib.sha256(n.encode()).hexdigest() for n in names}
        for failure, expected, message in [
            (BytesIO(b'corrupt'), ValueError, 'Checksum mismatch'),
            (ConnectionResetError('interrupted'), ConnectionResetError, 'interrupted'),
            (BytesIO(bytes(1025)), ValueError, 'Oversized download'),
        ]:
            with self.subTest(message=message), patch('sys.argv', ['bootstrap.py', '--output', str(self.directory / 'kit')]), \
                 patch.object(bootstrap, 'read_lock', return_value=hashes), \
                 patch.object(bootstrap, 'MAX_DOWNLOAD', 1024), \
                 patch.object(bootstrap, 'urlopen', side_effect=[BytesIO(names[0].encode()), failure]) as get:
                with self.assertRaisesRegex(expected, message):
                    bootstrap.main()
                self.assertEqual(get.call_count, 2)
                self.assertEqual(list(self.directory.iterdir()), [])

    def test_all_board_and_firmware_combinations(self):
        hashes = bootstrap.read_lock(verify_kit.ROOT / 'downloads.sha256')
        self.assertEqual(set(hashes), verify_kit.BUNDLES)
        for board in verify_kit.flash.TARGETS:
            for fw in verify_kit.APIS:
                target = self.directory / f'{board}-{fw}'
                expected = [f'esp-{board}.zip', f'flipper-f7-{fw}.zip']
                with self.subTest(board=board, fw=fw), patch.object(bootstrap, 'fetch') as get, \
                     patch('sys.argv', ['bootstrap.py', '--board', board, '--firmware', fw, '--output', str(target)]):
                    bootstrap.main()
                    self.assertEqual([call.args[:2] for call in get.call_args_list],
                                     [(name, hashes[name]) for name in expected])

    def test_invalid_lock_entries(self):
        path = self.directory / 'lock'
        valid = 'a' * 64 + '  esp-wroom.zip\n'
        for line in (valid + valid, valid.replace('wroom', '../outside'), valid[1:],
                     valid.replace('.zip', '.exe'), valid.replace('esp-wroom.zip', 'flippercast-tv-debug.apk')):
            path.write_text(line)
            with self.assertRaises(ValueError):
                bootstrap.read_lock(path)

    def test_unsafe_archive_members(self):
        symlink = ZipInfo('asset')
        symlink.external_attr = (stat.S_IFLNK | 0o777) << 16
        for items in (['../escape'], ['/absolute'], ['x\\y'], ['data', 'data'], [symlink]):
            data = BytesIO()
            with warnings.catch_warnings(), ZipFile(data, 'w') as archive:
                warnings.simplefilter('ignore', UserWarning)
                for member in items:
                    archive.writestr(member, 'unused')
            with ZipFile(data) as archive, self.assertRaises(ValueError):
                verify_kit.check_members(archive)

    def test_provenance_requires_exact_revision_and_hardware(self):
        for expected in [f"gl0wa/flippercast {verify_kit.CORE_BUILD} flipper-s2",
                         f"FlipperCast {verify_kit.FAP_BUILD} for Flipper Zero f7 stock API 88.2"]:
            verify_kit.check_provenance((expected + "\nother details").encode(), expected)
            for bad in ["", expected + "extra", expected.replace(expected.split()[1], "0" * 40),
                        expected.replace("flipper-s2", "atoms3").replace("stock", "mntm-011")]:
                with self.subTest(line=bad), self.assertRaisesRegex(ValueError, "provenance"):
                    verify_kit.check_provenance(bad.encode(), expected)

    def test_bad_elf(self):
        with self.assertRaisesRegex(ValueError, 'ARM FAP'):
            verify_kit.check_fap(bytes(100), 'FlipperCast', (88, 2))

    def test_archives_cannot_add_a_tv_installer_or_omit_notices(self):
        for name in ("esp-flipper-s2.zip", "esp-xiao-c3.zip", "flipper-f7-stock.zip"):
            expected = verify_kit.expected_members(name)
            for members in (expected | {"tv.apk"}, expected - {"LICENSE"}):
                with self.subTest(name=name, files=members):
                    path = self.directory / name
                    with ZipFile(path, "w") as archive:
                        for member in members:
                            archive.writestr(member, b"")
                    with self.assertRaisesRegex(ValueError, "Unexpected or missing kit files"):
                        verify_kit.check_bundle(path)

    def test_auditor_rejects_apk_before_opening(self):
        with self.assertRaisesRegex(ValueError, 'Unsupported kit bundle'):
            verify_kit.check_bundle(self.directory / 'flippercast-tv-debug.apk')
