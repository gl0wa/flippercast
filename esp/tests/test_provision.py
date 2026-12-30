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
        with patch.object(provision, "prompt", side_effect=["", "demo", ""]):
            self.assertEqual(json.loads(provision.settings("local"))["host"], "auto")
        with patch.object(provision, "prompt", side_effect=["192.168.1.2", "demo", ""]):
            self.assertEqual(json.loads(provision.settings("local"))["host"], "192.168.1.2")
        with patch.object(provision, "prompt", side_effect=["8.8.8.8"]):
            with self.assertRaises(ValueError):
                provision.settings("local")
        with patch.object(provision, "prompt", side_effect=["1234abcd", "UNVERIFIED", "demo", ""]):
            self.assertTrue(json.loads(provision.settings("hybrid"))["unverified"])
        with patch.object(provision, "prompt", side_effect=["1234abcd", "", "demo", ""]):
            with self.assertRaises(ValueError):
                provision.settings("hybrid")
