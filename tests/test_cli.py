"""Black-box CLI tests: python -I tests/test_cli.py <editcraft-cli>"""

import codecs
import json
import os
from pathlib import Path
import stat
import subprocess
import sys
import tempfile
import unittest


def span(start, end):
    return "--start", str(start), "--end", str(end)


class CliTest(unittest.TestCase):
    def setUp(self):
        tmp = tempfile.TemporaryDirectory(prefix="editcraft cli ")
        self.addCleanup(tmp.cleanup)
        self.root = Path(tmp.name)
        self.path = self.root / "中文 文件.txt"

    def invoke(self, *args, data=b"", code=0):
        # Binary pipes keep CRLF, invalid UTF-8 and output encoding observable.
        proc = subprocess.run([EXE, *args], cwd=self.root, input=data,
                              capture_output=True, timeout=15)
        self.assertEqual(proc.returncode, code, repr(proc))
        return proc.stdout

    def cli(self, command, *args, data=b"", code=0):
        raw = self.invoke(command, self.path, *args, data=data, code=code)
        try:
            result = json.loads(raw.decode("utf-8"))
        except ValueError as exc:
            self.fail(f"{command} {args!r}: invalid UTF-8 JSON: {exc}; {raw!r}")
        self.assertIsInstance(result, dict)
        self.assertIs(result.get("ok"), code == 0, result)
        if code:
            self.assertTrue(result.get("error"), result)
        return result

    def check_read(self, text):
        result = self.cli("read")
        self.assertEqual(result["text"], text)
        self.assertEqual(result["bytes"], len(text.encode()))
        self.assertTrue(result["revision"])
        return result["revision"]

    def check_write(self, result, text, bom=b""):
        self.assertIs(result["written"], True)
        self.assertEqual(self.path.read_bytes(), bom + text.encode())
        self.assertEqual(result["revision"], self.check_read(text))
        return result["revision"]

    def test_legacy_commands(self):
        self.assertRegex(self.invoke("--version"), rb"^EditCraft \d+\.\d+\.\d+")
        snapshot = self.root / "检查 快照.json"
        payload = '{"title":"中文"}\n'.encode()
        snapshot.write_bytes(payload)
        self.assertEqual(self.invoke("inspect", snapshot), payload)
        self.assertEqual(snapshot.read_bytes(), payload)

    def test_create_empty_insert_delete(self):
        rev = self.check_write(self.cli("create", "--text", ""), "")
        self.cli("create", "--text", "overwrite", code=3)
        self.assertEqual(self.path.read_bytes(), b"")
        text = '引号 "a"\t\\end'
        inserted = self.cli("edit", *span(0, 0), "--text", text, "--if-revision", rev)
        self.assertNotEqual(self.check_write(inserted, text), rev)
        deleted = self.cli("edit", *span(0, len(text.encode())), "--text", "")
        self.check_write(deleted, "")

    def test_bom_ranges_and_find(self):
        # A supplementary code point occupies four UTF-8 bytes but one column.
        prefix, needle, middle = "甲\U00020000", "目标", "\r\n乙"
        text = prefix + needle + middle + needle + "\n"
        raw = text.encode()
        self.path.write_bytes(codecs.BOM_UTF8 + raw)
        rev = self.check_read(text)
        first, last = raw.index(needle.encode()), raw.rindex(needle.encode())
        size = len(needle.encode())
        part = self.cli("read", *span(first, first + size))
        self.assertEqual(part["text"], needle)
        self.assertEqual(part["revision"], rev)
        found = self.cli("find", "--text", needle)
        self.assertEqual(found["revision"], rev)
        self.assertEqual([(m["start"], m["end"], m["line"], m["column"])
                          for m in found["matches"]],
                         [(first, first + size, 1, len(prefix) + 1),
                          (last, last + size, 2, len("乙") + 1)])
        self.assertEqual(self.cli("find", "--text", "missing")["matches"], [])
        self.assertEqual(self.path.read_bytes(), codecs.BOM_UTF8 + raw)
        replacement = "新\r\n行\n"
        result = self.cli("edit", *span(first, first + size), "--stdin",
                          data=replacement.encode())
        self.check_write(result, text.replace(needle, replacement, 1), codecs.BOM_UTF8)

    def test_multiline_replace_and_conflicts(self):
        text = "甲 x\r\n乙 x\n"
        rev = self.check_write(self.cli("create", "--stdin", data=text.encode()), text)
        for old in ("missing", "x"):
            with self.subTest(old=old):
                self.cli("replace", "--old", old, "--new", "y", code=3)
                self.assertEqual(self.path.read_bytes(), text.encode())
        new = "一\n二\r\n"
        result = self.cli("replace", "--old", "x", "--stdin", "--all",
                          "--if-revision", rev, data=new.encode())
        changed = text.replace("x", new)
        self.assertNotEqual(self.check_write(result, changed), rev)
        for args in (("edit", *span(0, 0), "--text", "!"),
                     ("replace", "--old", "甲", "--new", "X")):
            with self.subTest(command=args[0]):
                self.cli(*args, "--if-revision", rev, code=3)
                self.assertEqual(self.path.read_bytes(), changed.encode())
        result = self.cli("replace", "--old", "甲", "--new", "X")
        self.check_write(result, changed.replace("甲", "X"))

    def test_preview_does_not_write(self):
        text = "原文\r\n末行"
        self.path.write_bytes(text.encode())
        rev = self.check_read(text)
        for args in (("edit", *span(0, len("原文".encode())), "--text", "新"),
                     ("replace", "--old", "原文", "--new", "新")):
            with self.subTest(command=args[0]):
                result = self.cli(*args, "--dry-run", "--if-revision", rev)
                self.assertIs(result["written"], False)
                self.assertEqual(result["text"], "新\r\n末行")
                self.assertEqual(self.path.read_bytes(), text.encode())
                self.assertEqual(self.check_read(text), rev)

    def test_invalid_ranges(self):
        raw = "甲\r\nb".encode()
        self.path.write_bytes(raw)
        for split in (1, raw.index(b"\n")):
            for start, end in ((0, split), (split, len(raw)), (0, len(raw) + 1),
                               (len(raw), 0)):
                with self.subTest(start=start, end=end):
                    self.cli("read", *span(start, end), code=4)
                    self.cli("edit", *span(start, end), "--text", "!", code=4)
                    self.assertEqual(self.path.read_bytes(), raw)

    def test_io_arguments_and_invalid_utf8(self):
        self.cli("read", code=1)
        self.cli("create", "--stdin", data=b"bad\xff", code=4)
        self.assertFalse(self.path.exists())
        self.path.write_bytes(b"original")
        for args in (("find", "--text"), ("read", "--unknown"),
                     ("edit", *span(0, 0), "--text", "a", "--stdin"),
                     ("replace", "--old", "original")):
            with self.subTest(args=args):
                self.cli(*args, code=2)
                self.assertEqual(self.path.read_bytes(), b"original")
        self.cli("edit", *span(0, 0), "--stdin", data=b"\xc3", code=4)
        self.assertEqual(self.path.read_bytes(), b"original")
        self.path.write_bytes(b"bad\xff")
        self.cli("read", code=4)
        self.assertEqual(self.path.read_bytes(), b"bad\xff")

    def test_staging_collision_and_preview(self):
        self.path.write_bytes(b"start")
        rev = self.check_read("start")
        stage = self.path.with_name(self.path.name + ".editcraft.tmp")
        stage.write_bytes(b"other writer")
        args = ("replace", "--old", "start", "--new", "finish", "--if-revision", rev)
        self.cli(*args, code=3)
        self.assertEqual(stage.read_bytes(), b"other writer")
        self.assertEqual(self.path.read_bytes(), b"start")
        stage.unlink()
        preview = self.cli(*args, "--dry-run")
        self.assertEqual(preview["revision"], rev)
        self.assertEqual(self.check_write(self.cli(*args), "finish"), preview["result_revision"])
        self.assertFalse(stage.exists())
        self.assertFalse(self.cli("replace", "--old", "finish", "--new", "finish")["written"])

    def test_limits_and_binary_input(self):
        self.cli("create", "--stdin", data=b"x\0y", code=4)
        self.assertFalse(self.path.exists())
        self.path.write_bytes(b"x" * 1001)
        found = self.cli("find", "--text", "x")
        self.assertEqual((found["count"], len(found["matches"]), found["truncated"]), (1001, 1000, True))
        self.cli("replace", "--old", "x", "--all", "--stdin", data=b"y" * 17000, code=4)
        self.assertEqual(self.path.read_bytes(), b"x" * 1001)

    def test_permissions(self):
        self.path.write_bytes(b"abc")
        if os.name == "nt":
            self.path.chmod(stat.S_IREAD)
            self.addCleanup(self.path.chmod, stat.S_IWRITE)
            self.check_read("abc")
            self.cli("edit", *span(0, 0), "--text", "!", code=1)
            self.assertEqual(self.path.read_bytes(), b"abc")
        else:
            self.path.chmod(0o640)
            self.check_write(self.cli("edit", *span(0, 0), "--text", "!"), "!abc")
            self.assertEqual(stat.S_IMODE(self.path.stat().st_mode), 0o640)


if __name__ == "__main__":
    if len(sys.argv) != 2:
        sys.exit("usage: python -I tests/test_cli.py <editcraft-cli>")
    EXE = str(Path(sys.argv.pop()).resolve(strict=True))
    unittest.main()
