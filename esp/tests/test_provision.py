import json
from unittest import TestCase
from unittest.mock import Mock, patch

import provision


class Provision(TestCase):
    def test_device_check(self):
        port = Mock()
        with patch.object(provision, "response", return_value={"type": "status"}):
            with self.assertRaises(SystemExit):
                provision.provision(port, "hybrid")
        self.assertTrue(all(call.args[0] == b'{"v":1,"type":"status"}\n'
                            for call in port.write.call_args_list))

    def test_settings(self):
        with patch.object(provision, "prompt") as prompt:
            with self.assertRaises(ValueError):
                provision.settings("local")
            prompt.assert_not_called()
        pin = "A1" * 32
        with patch.object(provision, "prompt", side_effect=["1234abcd", pin, "demo", ""]):
            self.assertEqual(json.loads(provision.settings("hybrid")), dict(
                v=1, type="provision", mode="hybrid", appId="1234abcd",
                sha256=pin, ssid="demo", password=""))
        with patch.object(provision, "prompt", side_effect=["1234abcd", "UNVERIFIED", "demo", ""]):
            self.assertTrue(json.loads(provision.settings("hybrid"))["unverified"])
        with patch.object(provision, "prompt", side_effect=["1234abcd", "", "demo", ""]):
            with self.assertRaises(ValueError):
                provision.settings("hybrid")

    def test_two_tvs(self):
        pin = "A1" * 32
        other = "B2" * 32
        with patch.object(provision, "prompt", side_effect=["1234abcd", pin, other, "demo", ""]):
            line = provision.settings("hybrid", two_tvs=True)
            self.assertLessEqual(len(line), 512)
            self.assertEqual(json.loads(line)["secondSha256"], other)
        for inputs in [[pin, pin.lower()], [pin, ""], ["UNVERIFIED"]]:
            with patch.object(provision, "prompt", side_effect=["1234abcd", *inputs]):
                with self.assertRaises(ValueError):
                    provision.settings("hybrid", two_tvs=True)
