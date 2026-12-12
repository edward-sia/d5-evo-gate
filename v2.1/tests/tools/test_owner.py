import importlib.util
import json
import os
from pathlib import Path
import sys
import tempfile
import unittest
from unittest.mock import MagicMock, patch

ROOT = Path(__file__).resolve().parents[2]
VECTOR = json.loads((ROOT / "protocol/fixtures/wire.json").read_text())
SPEC = importlib.util.spec_from_file_location("owner", ROOT / "tools/owner.py")
owner = importlib.util.module_from_spec(SPEC)
with patch.dict(sys.modules, {"serial": MagicMock()}):
    SPEC.loader.exec_module(owner)


class OwnerSetup(unittest.TestCase):
    def setUp(self):
        work = tempfile.TemporaryDirectory()
        self.addCleanup(work.cleanup)
        self.work = Path(work.name)
        self.root = self.work / "repo/v2.1"
        public = self.root / ".gate-local/v2/public"
        public.mkdir(parents=True)
        (public / "pin.hex").write_text(VECTOR["gateId"])
        self.phone = self.work / "phone.cer"
        self.phone.write_bytes(bytes.fromhex(VECTOR["phoneDer"]))
        self.recovery = self.work / "new"
        self.port = MagicMock()
        owner.serial.Serial.return_value.__enter__.return_value = self.port
        self.addCleanup(os.umask, os.umask(0o077))

    def select(self, state, previous=None):
        args = ["owner.py", "--port", "fake", "--phone", str(self.phone),
                "--phone-id", VECTOR["phoneId"], "--save-recovery", str(self.recovery)]
        if previous:
            args += ["--previous", str(previous)]
        self.port.readline.side_effect = [
            f"GATE {VECTOR['gateId']} {state}".encode(), b"LOCAL OK", b"LOCAL OK", b"OWNER COMMITTED"
        ]
        with patch.object(owner, "__file__", str(self.root / "tools/owner.py")), \
             patch.object(sys, "argv", args), patch.object(owner.time, "sleep"), patch("builtins.print"):
            owner.main()

    def test_setup_and_recovery(self):
        for action, state in [("SETUP", "blank"), ("RECOVER", "configured")]:
            with self.subTest(action=action):
                self.port.reset_mock()
                previous = self.work / "old" if action == "RECOVER" else None
                if previous:
                    self.recovery.rename(previous)
                self.select(state, previous)
                fields = [action, VECTOR["gateId"]]
                if previous:
                    fields.append(previous.read_text().strip())
                fields.extend([self.recovery.read_text().strip(), VECTOR["phoneDer"]])
                self.assertEqual([call.args[0] for call in self.port.write.call_args_list],
                                 [b"INFO\n", (" ".join(fields) + "\n").encode()])
                self.assertEqual(self.recovery.stat().st_mode & 0o077, 0)

    def test_wrong_state_writes_no_recovery_or_selection(self):
        with self.assertRaisesRegex(ValueError, "Unexpected gate"):
            self.select("locked")
        self.assertFalse(self.recovery.exists())
        self.port.write.assert_called_once_with(b"INFO\n")

    def test_checkout_is_never_a_recovery_destination(self):
        self.recovery = self.root.parent / "backup"
        with self.assertRaisesRegex(ValueError, "outside"):
            self.select("blank")
        self.port.write.assert_not_called()
