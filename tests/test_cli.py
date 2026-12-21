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

    def test_diff_snapshots_and_ranges(self):
        right = self.root / "另 一侧.txt"
        old = "同\r\n甲𠀀\r\n中间\n秘密末行".encode()
        new = "同\r\n乙\n中间\n".encode()
        self.path.write_bytes(codecs.BOM_UTF8 + old)
        right.write_bytes(new)
        result = self.cli("diff", right)
        self.assertEqual(self.cli("diff", right, "--json"), result)
        self.assertEqual(result["version"], 1)
        self.assertIs(result["equal"], False)
        self.assertIs(result["approximate"], False)
        for side, path in (("left", self.path), ("right", right)):
            read = json.loads(self.invoke("read", path))
            self.assertEqual(result[side], {k: read[k] for k in ("revision", "bytes", "bom")})
        self.assertEqual(result["stats"], {"left_lines": 4, "right_lines": 3,
                                           "added": 1, "removed": 2, "hunks": 2})
        self.assertEqual(result["hunks"], [
            {"left": {"start": old.index("甲".encode()), "end": old.index("中间".encode())},
             "right": {"start": new.index("乙".encode()), "end": new.index("中间".encode())}},
            {"left": {"start": old.index("秘密".encode()), "end": len(old)},
             "right": {"start": len(new), "end": len(new)}}])
        self.assertNotIn("秘密", json.dumps(result, ensure_ascii=False))
        self.assertEqual(self.path.read_bytes(), codecs.BOM_UTF8 + old)
        self.assertEqual(right.read_bytes(), new)
        self.assertEqual(set(self.root.iterdir()), {self.path, right})

    def test_diff_filters(self):
        right = self.root / "right.txt"
        cases = [("a \tb", "ab", ("--ignore-space",)),
                 ("甲ABC", "甲abc", ("--ignore-case",)),
                 ("a\n \t\nb", "a\nb", ("--ignore-blank-lines",)),
                 ("a\r\nb\n", "a\nb\r\n", ("--ignore-eol",)),
                 ("id=13 x=24", "id=5 x=6", ("--ignore-regex", "[0-9]+")),
                 ("TAG42\r\nA \tB\r\n", "ab\n", ("--ignore-regex", "tag[0-9]+", "--ignore-space",
                                               "--ignore-case", "--ignore-blank-lines", "--ignore-eol"))]
        for left_text, right_text, args in cases:
            with self.subTest(args=args):
                self.path.write_bytes(left_text.encode())
                right.write_bytes(right_text.encode())
                self.assertIs(self.cli("diff", right)["equal"], False)
                result = self.cli("diff", right, *args)
                self.assertIs(result["equal"], True)
                self.assertNotEqual(result["left"]["revision"], result["right"]["revision"])
                self.assertEqual(result["hunks"], [])
                self.assertEqual(result["stats"]["hunks"], 0)
                self.assertEqual(result["stats"]["left_lines"], len(right_text.splitlines()))

    def test_diff_filtered_original_offsets(self):
        right = self.root / "right.txt"
        old = "首\r\n\r\nEND\n".encode()
        new = "首\n\n前\r\n \t\n后\r\n\nend\n".encode()
        self.path.write_bytes(old)
        right.write_bytes(codecs.BOM_UTF8 + new)
        result = self.cli("diff", right, "--ignore-blank-lines", "--ignore-eol", "--ignore-case")
        at = old.index(b"END")
        self.assertEqual(result["hunks"], [
            {"left": {"start": at, "end": at},
             "right": {"start": new.index("前".encode()), "end": new.index(b"\nend")}}])
        self.assertEqual(result["stats"], {"left_lines": 2, "right_lines": 4,
                                           "added": 2, "removed": 0, "hunks": 1})

    def test_diff_empty_and_approximate(self):
        right = self.root / "right.txt"
        self.path.write_bytes(codecs.BOM_UTF8)
        right.write_bytes(b"")
        result = self.cli("diff", right)
        self.assertIs(result["equal"], True)
        self.assertNotEqual(result["left"]["revision"], result["right"]["revision"])
        self.assertEqual(result["hunks"], [])
        # Reversing shared lines exceeds CUI's exact search budget. Entirely
        # disjoint files would instead be handled by its exact fast path.
        lines = [f"{i}\n".encode() for i in range(600)]
        self.path.write_bytes(b"".join(lines))
        right.write_bytes(b"".join(reversed(lines)))
        result = self.cli("diff", right)
        self.assertIs(result["equal"], False)
        self.assertIs(result["approximate"], True)
        self.assertTrue(result["hunks"])
        self.assertEqual(len(result["hunks"]), result["stats"]["hunks"])

    def test_diff_errors_and_limits(self):
        right = self.root / "right.txt"
        for args in ((), ("--json",), (right, "--unknown"), (right, "--json", "--json"),
                     (right, "--ignore-regex"), (right, "--ignore-regex", ""),
                     (right, "--ignore-case", "--ignore-case")):
            with self.subTest(args=args):
                self.assertEqual(self.cli("diff", *args, code=2)["code"], 2)
        self.assertEqual(self.cli("diff", right, code=1)["code"], 1)
        self.path.write_bytes(b"original")
        self.assertEqual(self.cli("diff", right, code=1)["code"], 1)
        right.write_bytes("中".encode())
        for pattern in ("(", "a*", "中" * 86, r"\xE4"):
            with self.subTest(pattern=pattern):
                self.assertEqual(self.cli("diff", right, "--ignore-regex", pattern, code=4)["code"], 4)
        help_text = self.invoke("--help")
        for limit in (b"diff LEFT RIGHT", b"1 MiB", b"10,000 lines", b"1,024 bytes", b"255 UTF-8 bytes"):
            self.assertIn(limit, help_text)
        mib = (b"x" * 1023 + b"\n") * 1024
        for raw in (b"bad\xff", b"bad\0", b" " * 1025, b"\n" * 10001, mib + b"z"):
            with self.subTest(size=len(raw)):
                right.write_bytes(raw)
                result = self.cli("diff", right, "--ignore-space", "--ignore-blank-lines", code=4)
                self.assertEqual(result["code"], 4)
                self.assertNotIn("hunks", result)
                self.assertEqual(right.read_bytes(), raw)
        self.assertEqual(self.path.read_bytes(), b"original")
        for raw in (b"x" * 1024 + b"\r\n", b"\n" * 10000, mib):
            with self.subTest(size=len(raw)):
                self.path.write_bytes(codecs.BOM_UTF8 + raw)
                self.assertIs(self.cli("diff", self.path)["equal"], True)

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
