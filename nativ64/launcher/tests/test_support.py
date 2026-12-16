"""Offline release checks and browser handoffs. No real network, clipboard or browser."""

import io
import json
import os
import ssl
import threading
from http import client
from unittest.mock import Mock, patch

os.environ["QT_QPA_PLATFORM"] = "offscreen"

from helpers import TempHome, close_window, wait_for
from PySide6 import QtCore, QtGui, QtWidgets
from nativ64_launcher import gui, issue_report, updates
from nativ64_launcher.cards import Device

APP = QtWidgets.QApplication.instance() or QtWidgets.QApplication([])
PROJECT = "https://forge.example/owner/tool"


def release(tag, prerelease=False, draft=False):
    return dict(tag_name=tag, prerelease=prerelease, draft=draft,
                html_url="https://other.invalid/file", assets=[{"browser_download_url": "file:///wrong"}])


def response(payload, status=200, headers=""):
    body = payload if isinstance(payload, bytes) else json.dumps(payload).encode()
    wire = f"HTTP/1.1 {status} Status\r\n{headers}\r\n".encode() + body
    sock = Mock()
    sock.makefile.return_value = io.BytesIO(wire)
    reply = client.HTTPResponse(sock)
    reply.begin()
    return reply


class Support(TempHome):
    def setUp(self):
        super().setUp()
        self.with_xdg()
        self.enterContext(patch("socket.create_connection", side_effect=AssertionError("Unexpected connection")))
        self.https = self.enterContext(patch.object(client, "HTTPSConnection"))
        self.conn = self.https.return_value
        self.browser = self.enterContext(patch.object(QtGui.QDesktopServices, "openUrl", return_value=True))
        self.clipboard = self.enterContext(patch.object(QtWidgets.QApplication, "clipboard"))
        self.enterContext(patch.object(gui, "PROJECT_URL", PROJECT))
        self.enterContext(patch.object(updates, "__version__", "2.5.0-rc2"))

    def test_numeric_channels_ignore_drafts_malformed_metadata_and_untrusted_urls(self):
        rows = [release("v2.5.0-rc10", True), release("v2.4.10"), release("v2.4.9"),
                release("v8.0.0", draft=True), release("v2.5.0-alpha1"), release("v2.4.11", True),
                release("v9.0.0?token=test"), release("../../v9.0.0"), release(None),
                {"tag_name": "v9.0.0"}, release("v9.0.0", "false"), None]
        self.conn.getresponse.side_effect = [response(rows), response(rows), response([release("v2.5.0-rc3")])]
        self.assertEqual(updates.latest_release(PROJECT, False), "v2.4.10")
        self.assertEqual(updates.latest_release(PROJECT, True), "v2.5.0-rc10")
        self.assertIsNone(updates.latest_release(PROJECT, False))
        self.assertGreater(updates.version_key("2.5.0"), updates.version_key("v2.5.0-rc10"))

    def test_only_direct_verified_https_even_for_pagination(self):
        self.conn.getresponse.side_effect = [
            response([release("v1.2.0")], headers='Link: <https://other.invalid/?token=test>; rel="next"\r\n'),
            response([release("v1.3.0")])]
        with patch.dict(os.environ, {"HTTPS_PROXY": "http://other.invalid"}):
            self.assertEqual(updates.latest_release(PROJECT, False), "v1.3.0")
        self.assertEqual(self.https.call_count, 2)
        for call in self.https.call_args_list:
            self.assertEqual(call.args, ("forge.example",))
            self.assertGreater(call.kwargs["timeout"], 0)
            self.assertTrue(call.kwargs["context"].check_hostname)
            self.assertEqual(call.kwargs["context"].verify_mode, ssl.CERT_REQUIRED)
        for i, call in enumerate(self.conn.request.call_args_list, 1):
            self.assertEqual(call.args, ("GET", f"/api/v1/repos/owner/tool/releases?limit=50&page={i}"))
            self.assertEqual(call.kwargs, {"headers": {"Accept": "application/json"}})
        self.assertEqual(self.conn.close.call_count, 2)

    def test_bad_pins_redirects_bad_or_incomplete_responses_fail_closed(self):
        for url in (PROJECT.replace("https:", "http:"), PROJECT.replace("forge", "user@forge"),
                    PROJECT + "?q=x", PROJECT + "#test", PROJECT + "\n", PROJECT + "/..",
                    PROJECT.replace("owner", ".."), PROJECT.replace(".example", ".example:8443")):
            with self.subTest(url=url), self.assertRaises(ValueError):
                updates.latest_release(url, False)
        self.https.assert_not_called()
        for reply in (response([], 302, "Location: https://other.invalid\r\n"), response([], 404),
                      response({}), response(b"["), response(b"[]", headers="Content-Length: 42\r\n"),
                      response(b" " * updates.MAX_BYTES + b"[]")):
            self.conn.getresponse.return_value = reply
            self.conn.reset_mock()
            with self.assertRaises(ValueError):
                updates.latest_release(PROJECT, False)
            self.conn.request.assert_called_once()
            self.conn.close.assert_called_once()
        self.browser.assert_not_called()

    def test_help_checks_only_on_click_then_requires_manual_download_click(self):
        threads = []
        def answer():
            threads.append(threading.get_ident())
            return response([release("v2.4.0"), release("v2.5.0-rc10", True)])

        self.conn.getresponse.side_effect = answer
        page = gui.HelpPage()
        self.addCleanup(close_window, page)
        page.show()
        APP.processEvents()
        card = page.findChild(updates.UpdateCard)
        self.assertFalse(card.prereleases.isChecked())
        self.assertFalse(card.download.isEnabled())
        self.https.assert_not_called()

        def check():
            card.check.click()
            self.assertFalse(card.check.isEnabled())
            self.assertFalse(card.prereleases.isEnabled())
            self.assertTrue(wait_for(lambda: (APP.processEvents(), card.check.isEnabled())[1]))

        check()
        self.assertIn("No newer", card.status.text())
        self.assertFalse(card.download.isEnabled())
        card.prereleases.click()
        self.assertEqual(self.https.call_count, 1)
        check()
        self.assertNotIn(threading.get_ident(), threads)
        self.assertIn("v2.5.0-rc10", card.status.text())
        self.browser.assert_not_called()
        card.download.click()
        self.browser.assert_called_once_with(QtCore.QUrl(PROJECT + "/releases/tag/v2.5.0-rc10"))
        card.prereleases.click()
        self.assertFalse(card.download.isEnabled())
        self.conn.getresponse.side_effect = TimeoutError("private error")
        check()
        self.assertNotIn("private error", card.status.text())
        self.assertIn("Could not check", card.status.text())
        self.assertFalse(card.download.isEnabled())

    def test_play_preview_preserves_inventory_and_only_opens_empty_form_after_consent(self):
        core, _ = self.core()
        core.store.set("NATIV64_WINDOW", "windowed")  # a settings.json to list
        window = gui.MainWindow(core)
        self.addCleanup(close_window, window)
        self.assertTrue(wait_for(lambda: (APP.processEvents(), not window.history.loading)[1]))
        run = self.paths.state / "nativ64-run-test"
        run.mkdir(parents=True)
        for name in ("title.log", "run.env", "stacks-1.txt", "events.jsonl", "timings.tsv", "pic.png"):
            (run / name).write_text("synthetic run contents")
        (run / "link.log").symlink_to(run / "title.log")
        self.paths.detected.devices.append(Device("amd", "01:00.0", True, "", "Model", False, 8 << 30))
        self.enterContext(patch.dict(os.environ, {"USER": "tester", "LOGNAME": "alias"}))
        window.run_page.report_btn.click()
        APP.processEvents()
        dialog = window.findChild(issue_report.ReportDialog)
        self.assertTrue(dialog.isVisible())
        dialog.description.setPlainText(f"Tester, ALIAS: {self.home}/tmp /media/tester-drive/a C:\\alias\\b\n"
                                        "<b>raw text</b> ?token=synthetic")
        text = dialog.preview.toPlainText()
        for item in ("~/tmp", "/media/user-drive/a", "<b>raw text</b>", "Engine: vkx", "8192 MiB",
                     "title.log", "run.env", "stacks-1.txt", "events.jsonl", "timings.tsv", "settings.json"):
            self.assertIn(item, text)
        for item in ("tester", "alias", str(self.home), "pic.png", "link.log", "synthetic run contents"):
            self.assertNotIn(item, text.lower())
        self.assertFalse(list(self.paths.state.glob("*.zip")))
        self.clipboard.assert_not_called()
        dialog.browser.click()
        dialog.copy.click()
        self.clipboard.return_value.setText.assert_called_once_with(text)
        dialog.consent.click()
        self.browser.assert_not_called()
        dialog.browser.click()
        self.browser.assert_called_once_with(QtCore.QUrl(PROJECT + "/issues/new"))
        self.assertFalse(dialog.browser.isEnabled())
        self.https.assert_not_called()
        dialog.reject()

    def test_no_run_or_invalid_pin_still_allows_local_preview(self):
        parent = QtWidgets.QWidget()
        self.addCleanup(close_window, parent)
        dialog = issue_report.ReportDialog(PROJECT + "?test", self.paths, parent)
        self.assertIn("No run logs", dialog.preview.toPlainText())
        self.assertFalse(dialog.consent.isEnabled())
        dialog.open_form()
        self.browser.assert_not_called()
        self.clipboard.assert_not_called()
        self.https.assert_not_called()
