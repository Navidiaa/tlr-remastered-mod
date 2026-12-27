"""Input guards use synthetic headers and a one-byte dummy resource."""
from pathlib import Path
import struct
import sys
import tempfile
import unittest

sys.path.insert(0, str(Path(__file__).resolve().parents[1] / "tools"))
from build import IDS, MARKER, TITLE, check_icon, local_icon, stage_icon, validate_game


def fake_image(marker=MARKER):
    parts = [b""] + [p.encode() for p in marker.split("/")]
    names = bytearray()
    index = bytearray()
    for pos, name in enumerate(parts):
        leaf = pos + 1 == len(parts)
        index += struct.pack("<QQIHBB", 32 if leaf else pos + 1, 1, len(names), len(name), int(leaf), 0)
        names += name
    return struct.pack("<8sQQQ", b"DMROMFS1", 33, len(index) + len(names), len(parts)) + b"x" + index + names


class InputChecks(unittest.TestCase):
    def setUp(self):
        temp = tempfile.TemporaryDirectory()
        self.addCleanup(temp.cleanup)
        self.root = Path(temp.name) / "测试 game"
        self.exe = self.root / "ExeFS"
        self.exe.mkdir(parents=True)
        self.meta = self.exe / "main.npdm"
        self.meta.write_bytes(b"META" + bytes(108) + struct.pack("<II", 120, 24) +
                              b"ACI0" + bytes(12) + struct.pack("<Q", int(TITLE, 16)))
        for name, build_id in IDS.items():
            (self.exe / name).write_bytes(b"NSO0" + bytes(60) + bytes.fromhex(build_id))
        self.image = self.root / "RomFS.img"
        self.image.write_bytes(fake_image())

    def test_image_and_tree(self):
        self.assertEqual(validate_game(self.root)[1], self.image)
        marker = self.root / "romfs" / MARKER
        marker.parent.mkdir(parents=True)
        marker.write_bytes(b"x")
        with self.assertRaisesRegex(ValueError, "其中之一"):
            validate_game(self.root)
        self.image.unlink()
        self.assertEqual(validate_game(self.root)[2], self.root / "romfs")
        marker.unlink()
        with self.assertRaisesRegex(ValueError, "TLR-Switch.pak"):
            validate_game(self.root)

    def test_wrong_module(self):
        for name in IDS:
            file = self.exe / name
            orig = file.read_bytes()
            file.write_bytes(orig[:64] + bytes(16))
            with self.assertRaisesRegex(ValueError, "版本不符"):
                validate_game(self.root)
            file.write_bytes(orig)

    def test_wrong_title(self):
        self.meta.write_bytes(self.meta.read_bytes()[:-8] + bytes(8))
        with self.assertRaisesRegex(ValueError, "游戏标识不匹配"):
            validate_game(self.root)

    def test_bad_index(self):
        for image in (b"", b"x" * 32, fake_image()[:-1], fake_image("Other/content.pak")):
            self.image.write_bytes(image)
            with self.assertRaisesRegex(ValueError, "RomFS.img"):
                validate_game(self.root)

    def test_local_icon_precedence(self):
        control = self.root / "Control"
        control.mkdir()
        japanese = control / "icon_Japanese.dat"
        english = control / "icon_AmericanEnglish.dat"
        jpg = self.root / "icon.jpg"
        for path in (japanese, english, jpg):
            path.write_bytes(b"synthetic")
            self.assertTrue(local_icon(self.root).samefile(path))
        jpg.write_bytes(b"")
        self.assertTrue(local_icon(self.root).samefile(english))

    def test_icon_switch_and_clear(self):
        source = self.root / "icon.jpg"
        cached = self.root.parent / "build" / "extract" / "icon.jpg"
        for payload in (b"first", b"second"):
            source.write_bytes(payload)
            stage_icon(local_icon(self.root), cached)
            self.assertEqual(cached.read_bytes(), payload)
            self.assertEqual(source.read_bytes(), payload)
            self.assertFalse(cached.samefile(source))
        source.unlink()
        stage_icon(local_icon(self.root), cached)
        self.assertFalse(cached.exists())

    def test_no_icon_is_optional(self):
        self.assertIsNone(local_icon(self.root))
        cached = self.root.parent / "build" / "icon.jpg"
        stage_icon(None, cached)
        self.assertFalse(cached.exists())

    def test_bad_local_icon(self):
        (self.root / "icon.jpg").write_bytes(b"not an image")
        with self.assertRaisesRegex(ValueError, "icon.jpg"):
            check_icon(self.root)


if __name__ == "__main__":
    unittest.main()
