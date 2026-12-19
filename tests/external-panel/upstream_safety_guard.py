#!/usr/bin/env python3
"""Source-level guard for upstream safety backports, not a GUI smoke test."""
from pathlib import Path
import re
import unittest

ROOT = Path(__file__).resolve().parents[2]


class UpstreamSafetyGuard(unittest.TestCase):
    def test_quit_menu_is_dispatched_to_ui_thread(self):
        source = (ROOT / "es-app/src/services/HttpServerThread.cpp").read_text(encoding="utf-8")
        match = re.search(r'if\s*\(req\.has_param\("confirm"\)\s*&&\s*req\.get_param_value\("confirm"\)\s*==\s*"menu"\)\s*\{(.*?)\n\s*\}', source, re.S)
        self.assertIsNotNone(match)
        self.assertRegex(match.group(1), r'postToUiThread\s*\(\[win\]\s*\(\)\s*\{\s*GuiMenu::openQuitMenu_static\(win\)')
        self.assertNotIn("openQuitMenu_static(mWindow)", match.group(1))

    def test_invalid_additional_config_does_not_abort_scan(self):
        source = (ROOT / "es-app/src/SystemData.cpp").read_text(encoding="utf-8")
        start = source.index("void SystemData::loadAdditionnalConfig(")
        end = source.index("bool SystemData::loadConfig(", start)
        method = source[start:end]
        for condition in ("res", "systemList"):
            match = re.search(r'if\s*\(!' + condition + r'\)\s*\{([^}]+)\}', method)
            self.assertIsNotNone(match)
            self.assertIn("continue;", match.group(1))
            self.assertNotIn("return;", match.group(1))


if __name__ == "__main__":
    unittest.main()
