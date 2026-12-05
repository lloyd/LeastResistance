import re
import unittest

from lr import langs
from lr.tasks import HIDDEN_MAX, HIDDEN_MIN, PUBLIC_CASES, load_all


class TaskTests(unittest.TestCase):
    def test_every_task_is_complete(self):
        for t in load_all():
            with self.subTest(task=t.id):
                for lang in langs.LANGS.values():
                    self.assertTrue(t.reference(lang).is_file(), f"{t.id} has no {lang.name} reference")
                self.assertEqual(len(t.examples()), 3)
                start = t.dir / "start"
                if start.exists():
                    for lang in langs.LANGS.values():
                        self.assertTrue((start / lang.name / lang.source).is_file(),
                                        f"{t.id} has no {lang.name} starting program")

    def test_spec_examples_match_the_oracle(self):
        for t in load_all():
            with self.subTest(task=t.id):
                for inp, out in t.examples():
                    if t.libs:
                        got = t.gen.solve({"stdin": inp, "fixtures": t.default_fixtures()})["stdout"]
                    else:
                        got = t.gen.solve(inp)
                    self.assertEqual(got, out, inp[:30])

    def test_case_counts_and_newlines(self):
        for t in load_all():
            with self.subTest(task=t.id):
                pub, hid = t.public(), t.hidden("unit")
                self.assertEqual(len(pub), PUBLIC_CASES)
                self.assertTrue(HIDDEN_MIN <= len(hid) <= HIDDEN_MAX)
                for c in pub + hid:
                    self.assertTrue(c.input.endswith(b"\n") and c.expected.endswith(b"\n"))

    def test_hidden_tests_follow_the_seed(self):
        t = load_all()[1]
        self.assertEqual(t.hidden("s1"), t.hidden("s1"))
        self.assertNotEqual(t.hidden("s1"), t.hidden("s2"))

    def test_prompt_carries_spec_and_public_cases(self):
        t = load_all()[2]
        p = t.prompt()
        self.assertTrue(p.startswith(t.spec.rstrip()))
        self.assertEqual(p.count("### Public case"), PUBLIC_CASES)



class LibraryTests(unittest.TestCase):
    def test_every_marker_names_a_library_function(self):
        from lr.libs import LIBS_DIR, all_names
        names = all_names()
        files = [p for p in LIBS_DIR.rglob("*") if p.is_file() and p.suffix != ".json"]
        files += [p for t in load_all() if t.libs for p in t.dir.rglob("*") if p.is_file() and p.suffix not in (".py", ".pyc")]
        for p in files:
            for m in re.findall(r"@@([a-z0-9_]+)", p.read_text()):
                self.assertIn(m, names, f"{p}: @@{m}")

    def test_seeds_rename_and_reorder(self):
        from lr.libs import all_names, lib_names, render
        if not lib_names():
            self.skipTest("no libraries")
        idx = all_names()
        a = render("@@put(t, «a, b, c»)", idx, "go", "s1")
        b = render("@@put(t, «a, b, c»)", idx, "go", "s2")
        self.assertNotIn("@@", a)
        self.assertEqual(render("@@put(t, «a, b, c»)", idx, "go", None), "Put(t, a, b, c)")
        many = {render("@@put(t, «a, b, c»)", idx, "python", f"s{i}") for i in range(20)}
        self.assertGreater(len(many), 3, many)
        self.assertTrue(a != b or len(many) > 1)

    def test_every_port_has_every_function(self):
        from lr.libs import LIBS_DIR, lib_names
        for lib in lib_names():
            want = set(__import__("json").loads((LIBS_DIR / lib / "names.json").read_text()))
            for lang in langs.LANGS.values():
                with self.subTest(lib=lib, lang=lang.name):
                    text = "".join(p.read_text() for p in (LIBS_DIR / lib / lang.name).iterdir())
                    self.assertEqual(set(re.findall(r"@@([a-z0-9_]+)", text)), want)


if __name__ == "__main__":
    unittest.main()
