"""King Crimson's folder, first settings, shader pack, theme and release check."""

import json
import os
import tempfile
import unittest
from pathlib import Path
from unittest import mock

from nativ64_launcher import king_crimson as kc, theme, updates
from nativ64_launcher.settings import load_table, read_own


class KingCrimson(unittest.TestCase):
    def setUp(self):
        d = tempfile.TemporaryDirectory()
        self.addCleanup(d.cleanup)
        self.root = Path(d.name)
        self.own = self.root / "config" / "settings.json"
        self.enterContext(mock.patch.dict(os.environ, {kc.HOME: str(self.root)}))

    def test_first_start_on_an_rtx_50_card_gets_our_settings_as_custom(self):
        self.assertTrue(kc.first_settings(self.own, ["GeForce RTX 5070"]))
        own = read_own(self.own)
        self.assertEqual(own.values, kc.DEFAULTS)
        self.assertIs(own.ui["auto_setup"], False)

    def test_other_cards_and_existing_settings_are_left_alone(self):
        for models in ([], ["GeForce RTX 4090"], ["RTX 5000 Ada Generation"], ["Radeon RX 9070 XT"]):
            self.assertFalse(kc.first_settings(self.own, models))
        self.own.parent.mkdir()
        self.own.write_text(json.dumps({"values": {"NATIV64_VKX_FRAME_RATE": "30"}}))
        self.assertFalse(kc.first_settings(self.own, ["GeForce RTX 5070"]))
        self.assertEqual(read_own(self.own).values, {"NATIV64_VKX_FRAME_RATE": "30"})

    def test_a_launcher_outside_the_release_folder_writes_nothing(self):
        with mock.patch.dict(os.environ, {kc.HOME: ""}):
            self.assertFalse(kc.first_settings(self.own, ["GeForce RTX 5070"]))
        self.assertFalse(self.own.exists())

    def test_every_default_is_a_switch_and_a_value_the_launcher_knows(self):
        table = load_table()
        for sid, value in kc.DEFAULTS.items():
            sw = table.by_id(sid)
            self.assertTrue(sw.free or sw.choice_for(value), (sid, value))

    def test_the_pack_follows_the_folder_and_falls_back_to_translated(self):
        repo = self.root / "nativ64"
        self.assertEqual(kc.pack_folder(repo), "off")
        (self.root / "lib" / "vkx-shaders").mkdir(parents=True)
        self.assertEqual(kc.pack_folder(repo), str(self.root / "lib" / "vkx-shaders"))

    def test_the_theme_is_first_and_complete(self):
        self.assertEqual(theme.THEME_ORDER[0], theme.FIRST)
        self.assertEqual(set(theme.THEMES["crimson"]), set(theme.THEMES["default"]))

    def test_a_beta_is_older_than_its_final_version(self):
        with mock.patch.object(updates, "__version__", "3.0.0-beta.1"):
            for tag, newer in (("v3.0.0", True), ("v3.0.0-beta.2", True), ("v3.0.0-beta.1", False), ("v2.1.0", False)):
                self.assertEqual(bool(updates.newer_release(tag)), newer, tag)

    def test_the_release_check_asks_githubs_api_host(self):
        answer = mock.MagicMock(status=200, length=0)
        answer.read.return_value = b'[{"tag_name": "v2.1.0", "draft": false, "prerelease": false}]'
        answer.getheader.return_value = ""
        answer.__enter__.return_value = answer
        with mock.patch.object(updates.client, "HTTPSConnection") as conn:
            conn.return_value.getresponse.return_value = answer
            self.assertEqual(updates.latest_release("https://github.com/a/b", False), "v2.1.0")
            # A beta looks at betas and is offered the final version; anyone else is offered neither beta.
            answer.read.return_value = (b'[{"tag_name": "v3.0.0-beta.2", "draft": false, "prerelease": true},'
                                        b' {"tag_name": "v2.1.0", "draft": false, "prerelease": false}]')
            self.assertEqual(updates.latest_release("https://github.com/a/b", True), "v3.0.0-beta.2")
            self.assertEqual(updates.latest_release("https://github.com/a/b", False), "v2.1.0")
        self.assertEqual(conn.call_args.args[0], "api.github.com")
        self.assertEqual(conn.return_value.request.call_args.args[1], "/repos/a/b/releases?per_page=50&page=1")


if __name__ == "__main__":
    unittest.main()
