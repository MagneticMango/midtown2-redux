"""Level 4, soak: 30 minutes of unattended free roam (only on request, with a reason).

Four such runs showed no crash (docs/research.md); this exists to repeat one deliberately,
not to be part of routine testing. MM2_SOAK_MINUTES changes the length."""
import os
import unittest

from common import OWNER_INI, drive, fixlog, need_free_machine


class Soak(unittest.TestCase):
    def test_long_drive(self):
        need_free_machine()
        minutes = float(os.environ.get("MM2_SOAK_MINUTES", "30"))
        line = drive("test-soak", OWNER_INI, minutes, soak_args=("90",))   # in-race menu every 90 s
        log = fixlog("test-soak")
        self.assertIn("survived", line, line)
        self.assertNotIn("EXCEPTION #", log)
        self.assertNotIn("biffed", log)


if __name__ == "__main__":
    unittest.main()
