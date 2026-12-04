import importlib.util
import unittest
from unittest import mock
import tempfile
from pathlib import Path

spec = importlib.util.spec_from_file_location("shortcut", Path("tools/shortcut.py"))
shortcut = importlib.util.module_from_spec(spec)
spec.loader.exec_module(shortcut)


class ShortcutTests(unittest.TestCase):
    def test_unused_preference(self):
        self.assertEqual(shortcut.choose([]), shortcut.CANDIDATES[0])
        self.assertEqual(shortcut.choose([], shortcut.CANDIDATES[1]), shortcut.CANDIDATES[1])

    def test_keycode_and_other_submap_conflict(self):
        bindings = [{"modmask": 76, "keycode": 45, "submap": "other"}]
        self.assertEqual(shortcut.choose(bindings), shortcut.CANDIDATES[1])

    def test_case_and_catch_all(self):
        bindings = [{"modmask": 76, "key": "K"}, {"modmask": 69, "catch_all": True}]
        self.assertEqual(shortcut.choose(bindings), shortcut.CANDIDATES[2])

    def test_refuses_overrides(self):
        bindings = [{"modmask": candidate[1], "keycode": candidate[3]}
                    for candidate in shortcut.CANDIDATES]
        with self.assertRaises(ValueError):
            shortcut.choose(bindings)

    def test_owned_binding_and_external_duplicate(self):
        own = shortcut.CANDIDATES[0]
        bindings = [{"modmask": own[1], "key": "k", "description": shortcut.DESCRIPTION}]
        self.assertEqual(shortcut.choose(bindings, own), own)
        bindings.append({"modmask": own[1], "key": "k", "description": "Other application"})
        self.assertNotEqual(shortcut.choose(bindings, own), own)
        bindings[1]["description"] = shortcut.DESCRIPTION
        self.assertNotEqual(shortcut.choose(bindings, own), own)

    def test_reversible_owned_block(self):
        text = '-- User settings\no.bind("SUPER + B", "Browser", "browser")\n'
        result = shortcut.updated(text, shortcut.CANDIDATES[0])
        self.assertTrue(result.startswith(text))
        self.assertEqual(shortcut.updated(result, shortcut.CANDIDATES[0]), result)
        self.assertEqual(shortcut.updated(result, None), text + "\n")
        with self.assertRaises(ValueError):
            shortcut.updated(result.replace("toggleSounds", "somethingElse"), None)

    def test_failed_reload_restores_user_file(self):
        with tempfile.TemporaryDirectory() as directory:
            path = Path(directory) / "hypr" / "bindings.lua"
            path.parent.mkdir()
            original = '-- Keep this exact user setting\no.bind("SUPER + B", "Browser", "browser")\n'
            path.write_text(original)
            reloads = 0

            def hypr(*args):
                nonlocal reloads
                if args == ("reload",):
                    reloads += 1
                    return "ok"
                if args == ("configerrors",):
                    return "" if reloads == 0 else "simulated validation failure"
                if args == ("-j", "binds"):
                    return "[]"
                raise AssertionError(args)

            with mock.patch.dict("os.environ", {"XDG_CONFIG_HOME": directory}), \
                 mock.patch.object(shortcut, "hypr", side_effect=hypr):
                with self.assertRaises(ValueError):
                    shortcut.main("install")
            self.assertEqual(path.read_text(), original)
            self.assertEqual(reloads, 2)
            self.assertTrue(list(path.parent.glob("*.bak")))


unittest.main()
