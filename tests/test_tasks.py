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

    def test_spec_examples_match_the_oracle(self):
        for t in load_all():
            for inp, out in t.examples():
                with self.subTest(task=t.id, input=inp[:30]):
                    self.assertEqual(t.gen.solve(inp), out)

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


if __name__ == "__main__":
    unittest.main()
