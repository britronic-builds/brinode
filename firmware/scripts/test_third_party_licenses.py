"""Tests for the license file of a release: python -m unittest discover scripts"""

import tempfile
import unittest
from pathlib import Path

import third_party_licenses


class ThirdPartyLicensesTest(unittest.TestCase):
    def setUp(self):
        folder = tempfile.TemporaryDirectory()
        self.addCleanup(folder.cleanup)
        self.firmware = Path(folder.name) / "firmware"
        self.write("../LICENSE", "GPL")
        self.write("../NOTICE", "Notice")
        self.write("lib/ui/src/ui/fonts/LICENSE-Font.txt", "OFL")
        self.write("licenses/lwIP.txt", "BSD")
        self.write(".pio/libdeps/core2/integrity.dat", "")

    def write(self, name, text):
        path = self.firmware / name
        path.parent.mkdir(parents=True, exist_ok=True)
        path.write_text(text, encoding="utf-8")

    def headings(self, *environments):
        return [heading for heading, _ in
                third_party_licenses.collect(self.firmware, environments)]

    def test_all_sources_are_collected_once(self):
        for board in ("core2", "cores3"):
            self.write(f".pio/libdeps/{board}/lvgl/LICENCE.txt", "MIT")
            self.write(f".pio/libdeps/{board}/lvgl/src/libs/gif/LICENSE", "Apache")
            self.write(f".pio/libdeps/{board}/lvgl/src/license.c", "code")
        self.assertEqual(self.headings("core2", "cores3"), [
            "BriNode: NOTICE", "BriNode: LICENSE", "Fonts: LICENSE-Font.txt",
            "lvgl: LICENCE.txt", "lvgl: src/libs/gif/LICENSE", "ESP32 platform: lwIP"])

    def test_package_without_license_is_an_error(self):
        self.write(".pio/libdeps/core2/Unknown/src/code.c", "code")
        with self.assertRaises(SystemExit):
            self.headings("core2")

    def test_repeated_text_is_only_referred_to(self):
        text = third_party_licenses.render([("A", "LGPL text"), ("B", "LGPL text")])
        self.assertEqual(text.count("LGPL text"), 1)
        self.assertIn('The same text as under "A".', text)


if __name__ == "__main__":
    unittest.main()
