"""Offline regression tests. No serial enumeration or hardware required."""

import configparser
import hashlib
import json
from pathlib import Path
import tempfile
import unittest
from unittest.mock import MagicMock, call, patch

import flash


def image(target, app):
    data = bytearray(80)
    data[0:4] = bytes([0xE9, 1, 2, (target.mb.bit_length() - 1) << 4])
    data[12] = target.chip_id
    data[23] = 1
    if app:
        data[32:36] = bytes.fromhex("3254cdab")
    return bytes(data) + hashlib.sha256(data).digest()


class BundleTests(unittest.TestCase):
    def setUp(self):
        tmp = tempfile.TemporaryDirectory()
        self.addCleanup(tmp.cleanup)
        self.root = Path(tmp.name)
        self.out = self.root / "dist"
        core = self.root / "packages/framework-arduinoespressif32/tools/partitions"
        core.mkdir(parents=True)
        (core / "boot_app0.bin").write_bytes(b"ota")
        for p in (patch.object(flash, "ROOT", self.root),
                  patch.dict("os.environ", PLATFORMIO_CORE_DIR=str(self.root)),
                  patch.dict(flash.FIXED, {"partitions.bin": flash.digest(b"table"),
                                           "boot_app0.bin": flash.digest(b"ota")}),
                  patch("builtins.print")):
            p.start()
            self.addCleanup(p.stop)

    def build(self, profile="s3-n8"):
        src = self.root / "esp/.pio/build" / profile
        src.mkdir(parents=True)
        (src / "bootloader.bin").write_bytes(image(flash.TARGETS[profile], False))
        (src / "firmware.bin").write_bytes(image(flash.TARGETS[profile], True))
        (src / "partitions.bin").write_bytes(b"table")
        self.out = self.root / profile
        flash.pack(profile, self.out)
        self.manifest = self.out / "manifest.json"
        return flash.digest(self.manifest.read_bytes())

    def test_roundtrip_all_profiles(self):
        for profile in flash.TARGETS:
            with self.subTest(profile=profile):
                sha = self.build(profile)
                images = flash.check(profile, self.out, sha)
                boot = 0x1000 if profile in ("wroom", "flipper-s2") else 0
                self.assertEqual([offset for offset, _ in images],
                                 [boot, 0x8000, 0xE000, 0x10000])
                self.assertEqual(images[-1][1], image(flash.TARGETS[profile], True))
                with self.assertRaises(FileExistsError):
                    flash.pack(profile, self.out)

    def test_wrong_digest_and_same_chip_wrong_profile(self):
        sha = self.build()
        with self.assertRaisesRegex(ValueError, "SHA-256"):
            flash.check("s3-n8", self.out, "0" * 64)
        with self.assertRaisesRegex(ValueError, "Profile"):
            flash.check("atoms3", self.out, sha)

    def test_even_rehashed_manifest_cannot_set_paths_or_offsets(self):
        self.build()
        for key, value in (("offset", "0x9000"), ("name", "../evil.bin")):
            manifest = json.loads(self.manifest.read_bytes())
            manifest["files"][0][key] = value
            self.manifest.write_text(json.dumps(manifest, indent=2, sort_keys=True) + "\n")
            with self.assertRaisesRegex(ValueError, "layout"):
                flash.check("s3-n8", self.out, flash.digest(self.manifest.read_bytes()))

    def test_reject_bad_images(self):
        sha = self.build()
        for name, data in [
            ("bootloader.bin", image(flash.TARGETS["xiao-c3"], False)),
            ("bootloader.bin", image(flash.TARGETS["s3-n16r8"], False)),
            ("bootloader.bin", image(flash.TARGETS["s3-n8"], True)),
            ("firmware.bin", image(flash.TARGETS["s3-n8"], True)[:-1]),
            ("firmware.bin", b"x" * 0x300001),
            ("partitions.bin", b"altered table"),
            ("boot_app0.bin", b"altered ota"),
        ]:
            with self.subTest(name=name, length=len(data)):
                path = self.out / name
                original = path.read_bytes()
                path.write_bytes(data)
                with self.assertRaises(ValueError):
                    flash.check("s3-n8", self.out, sha)
                path.write_bytes(original)


class DeviceTests(unittest.TestCase):
    def setUp(self):
        self.tool = MagicMock()
        self.rom = self.tool.detect_chip.return_value.__enter__.return_value
        self.rom.CHIP_NAME = "ESP32-S2"
        self.rom.IMAGE_CHIP_ID = 2
        self.rom.secure_download_mode = False
        self.rom.get_secure_boot_enabled.return_value = False
        self.rom.get_flash_encryption_enabled.return_value = False
        self.tool.detect_flash_size.return_value = "4MB"
        self.data = [(0x1000, b"test")]

    def run_install(self, answer="FLASH flipper-s2 COM4"):
        with patch("builtins.input", return_value=answer), patch("builtins.print"):
            flash.install(self.tool, ["COM4"], "flipper-s2", "COM4", self.data)

    def test_no_port_fallback(self):
        for ports in ([], ["COM5"], ["COM4", "COM4"]):
            with self.assertRaises(ValueError):
                flash.install(self.tool, ports, "flipper-s2", "COM4", self.data)
        self.tool.detect_chip.assert_not_called()

    def test_wrong_hardware_or_confirmation(self):
        for answer in ("", "yes", "FLASH wroom COM4", "FLASH flipper-s2 COM5"):
            with self.assertRaisesRegex(ValueError, "Confirmation"):
                self.run_install(answer)
        for size in (None, "8MB"):
            self.tool.detect_flash_size.return_value = size
            with self.assertRaisesRegex(ValueError, "flash"):
                self.run_install()
        self.rom.get_flash_encryption_enabled.return_value = True
        with self.assertRaisesRegex(ValueError, "Protected"):
            self.run_install()
        self.rom.CHIP_NAME = "ESP32"
        with self.assertRaisesRegex(ValueError, "expected ESP32-S2"):
            self.run_install()
        self.tool.write_flash.assert_not_called()

    def test_verify_before_reset_on_same_connection(self):
        self.run_install()
        self.tool.detect_chip.assert_called_once_with(port="COM4", baud=115200)
        esp = self.tool.run_stub.return_value
        self.tool.assert_has_calls([call.write_flash(esp, self.data),
                                    call.verify_flash(esp, self.data), call.reset_chip(esp)])

    def test_failed_verification_never_reports_success(self):
        self.tool.verify_flash.side_effect = OSError("readback")
        with self.assertRaisesRegex(OSError, "readback"):
            self.run_install()
        self.tool.reset_chip.assert_not_called()
        self.tool.detect_chip.return_value.__exit__.assert_called_once()


class ConfigTests(unittest.TestCase):
    def test_profile_list_matches_platformio(self):
        config = configparser.ConfigParser(interpolation=None)
        config.read(flash.ROOT / "esp/platformio.ini")
        self.assertEqual(set(flash.TARGETS), {s[4:] for s in config if s.startswith("env:")})
        self.assertEqual(config["env"]["board_build.partitions"], "huge_app.csv")
