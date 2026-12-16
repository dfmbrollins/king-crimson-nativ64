"""The vkx benchmark's pure parts: the rolling history merged across reads, window statistics,
the PNG check without Qt, the log facts, and comparing reports. No title runs here."""
import json
import os
import struct
import sys
import tempfile
import time
import unittest
import zipfile
import zlib
from pathlib import Path
from unittest import mock

from nativ64_launcher import bench
from nativ64_launcher.performance import MAGIC, RING


def ring_bytes(frames, slots=8):
    body = bytearray(slots * RING.size)
    for i, f in enumerate(frames):
        RING.pack_into(body, (i % slots) * RING.size, *f)
    return MAGIC + bytes(body)


def png(width, height, rows, kind=2, filt=0):
    """A PNG whose every row uses filter `filt` (rows are unfiltered pixel bytes)."""
    bpp = 3 if kind == 2 else 4
    raw, prev = bytearray(), bytes(width * bpp)
    for line in rows:
        if filt == 0:
            enc = line
        elif filt == 1:
            enc = bytes((line[i] - (line[i - bpp] if i >= bpp else 0)) & 255 for i in range(len(line)))
        elif filt == 2:
            enc = bytes((a - b) & 255 for a, b in zip(line, prev))
        elif filt == 4:
            out = []
            for i in range(len(line)):
                a = line[i - bpp] if i >= bpp else 0
                b, c = prev[i], prev[i - bpp] if i >= bpp else 0
                p = a + b - c
                pa, pb, pc = abs(p - a), abs(p - b), abs(p - c)
                out.append((line[i] - (a if pa <= pb and pa <= pc else b if pb <= pc else c)) & 255)
            enc = bytes(out)
        raw += bytes([filt]) + enc
        prev = line

    def chunk(kind_, data):
        return struct.pack(">I", len(data)) + kind_ + data + struct.pack(">I", zlib.crc32(kind_ + data))

    return (b"\x89PNG\r\n\x1a\n" + chunk(b"IHDR", struct.pack(">IIBBBBB", width, height, 8, kind, 0, 0, 0))
            + chunk(b"IDAT", zlib.compress(bytes(raw))) + chunk(b"IEND", b""))


class PresentsTest(unittest.TestCase):
    def test_reads_are_merged_across_the_rings_turnover(self):
        with tempfile.TemporaryDirectory() as tmp:
            folder = Path(tmp)
            path = folder / "vkx-1-42.ring"
            p = bench.Presents(folder, lambda: 42)
            first = [(i * 10_000 + 1, i, 1920, 1080, 0, 0) for i in range(8)]
            path.write_bytes(ring_bytes(first))
            self.assertEqual(p.read(), 8)
            later = [(i * 10_000 + 1, i, 1920, 1080, 0, 0) for i in range(8, 14)]
            path.write_bytes(ring_bytes(first + later))  # slots 0-5 overwritten
            self.assertEqual(p.read(), 6)
            self.assertEqual([f[1] for f in p.ordered()], list(range(14)))
            self.assertIsNotNone(p.origin)

    def test_the_ring_of_the_title_pid_is_chosen(self):
        with tempfile.TemporaryDirectory() as tmp:
            folder = Path(tmp)
            (folder / "vkx-5-41.ring").write_bytes(ring_bytes([]))
            (folder / "vkx-4-42.ring").write_bytes(ring_bytes([]))
            self.assertEqual(bench.Presents(folder, lambda: 42).locate().name, "vkx-4-42.ring")


class WindowTest(unittest.TestCase):
    def test_steady_frames_with_one_hitch(self):
        frames, t = [], 0
        for i in range(601):
            frames.append((t, i, 2560, 1440, 0, 0))
            t += 100_000 if i == 300 else 16_667
        w = bench.window_stats(frames, 0, t + 1, shots_us=[frames[301][0]])
        self.assertEqual(w["rendered"], 601)
        self.assertAlmostEqual(w["frame_ms"]["p50"], 16.667, places=2)
        self.assertEqual(w["hitches"], 1)
        self.assertEqual(w["hitches_over_50ms"], 1)
        self.assertEqual(w["hitches_near_screenshots"], 1)
        self.assertEqual(w["sizes"], ["2560x1440"])
        self.assertLess(w["low_1pct_fps"], w["fps_rendered"])

    def test_generated_frames_count_as_presents_only(self):
        frames = [(i * 8_333, i, 1920, 1080, i % 2, 0) for i in range(200)]
        w = bench.window_stats(frames, 0, 10**9)
        self.assertEqual(w["generated"], 100)
        self.assertAlmostEqual(w["fps_presented"], 120, delta=1)
        self.assertAlmostEqual(w["fps_rendered"], 60, delta=1)

    def test_too_few_frames_give_no_rates(self):
        self.assertNotIn("frame_ms", bench.window_stats([(0, 0, 1, 1, 0, 0)], 0, 10))


class ShotTest(unittest.TestCase):
    def check(self, data, verdict):
        with tempfile.TemporaryDirectory() as tmp:
            path = Path(tmp) / "s.png"
            path.write_bytes(data)
            with mock.patch.dict(sys.modules, {"PySide6": None, "PySide6.QtGui": None}):
                self.assertEqual(bench.shot_stats(path)["verdict"], verdict)

    def test_black_and_lit_pictures_without_qt(self):
        w, h = 32, 18
        self.check(png(w, h, [bytes(w * 3)] * h), "black")
        rows = [bytes((x * 8 + y * 5) & 255 for x in range(w) for _ in range(3)) for y in range(h)]
        for filt in (0, 1, 2, 4):
            self.check(png(w, h, rows, filt=filt), "ok")
        self.check(png(w, h, [bytes([128] * w * 4)] * h, kind=6, filt=2), "flat")

    def test_each_filter_decodes_the_same_pixels(self):
        w, h = 16, 9
        rows = [bytes((x * 37 + y * 11 + c * 3) & 255 for x in range(w) for c in range(3)) for y in range(h)]
        with tempfile.TemporaryDirectory() as tmp, \
                mock.patch.dict(sys.modules, {"PySide6": None, "PySide6.QtGui": None}):
            got = []
            for filt in (0, 1, 2, 4):
                path = Path(tmp) / f"{filt}.png"
                path.write_bytes(png(w, h, rows, filt=filt))
                got.append(bench.png_pixels(path, (w, h)))
            self.assertTrue(all(g == got[0] for g in got))
            self.assertEqual(got[0][0], tuple(rows[0][:3]))


LOG = """nativ64: renderer vkx (vkx-native 1.7.0 (NGX))
vkx: [translator] provider registered: host/gfx/translator, version 86 (8a51307e9142b315), xlat-86
I +0000.012526 f-      nativ64-run/1         gpu.device             name="NVIDIA GeForce RTX 3060" vendor=0x10de device=0x2504 driver="nvidia 620.85.02" api=1.4.3 vram_mib=12288 bar_mib=16384 src=x.cpp:1
I +0000.084614 f-      nativ64-run/1         gpu.swapchain          extent=1920x1080 surface_extent=any format=37 colour_space=0 mode=mailbox images=4 src=x:1
W +0001.503656 f-      gfx-hitch-rep/2       gfx.hitch              frame=2 gap_ms=235.5 src=x:1
W +0009.503656 f-      gfx-hitch-rep/2       gfx.hitch              n=16 frame=9 gap_ms=35.5 src=x:1
I +0002.595318 f60     gfx_present/3         metrics.frames         fps=54.15 cpu_ms=18.468 gpu_ms=18.469 interval_frames=56 src=x:1
E +0040.120554 f1288   grcGpuSubmit/129      gpu.shader.fault       n=8 prog=de74 src=range_table.cpp:530
I +0037.300335 f1804   gfx_present/3         gpu.present_picture    n=2 frame=1801 became=black lit=0/64 src=x:1
nativ64-run: built without larp: no XMA decoder
vkx: recording frame times, Shift+F7 to stop
exit 0
"""


class LogTest(unittest.TestCase):
    def test_facts_and_counts(self):
        with tempfile.TemporaryDirectory() as tmp:
            path = Path(tmp) / "title.log"
            path.write_text(LOG[:400])
            r = bench.LogReader(path)
            r.poll()
            with open(path, "a") as f:
                f.write(LOG[400:])
            r.poll()
            f = r.facts
        self.assertEqual(f.facts["gpu"]["name"], "NVIDIA GeForce RTX 3060")
        self.assertEqual(f.facts["swapchain"]["extent"], "1920x1080")
        self.assertIn("version 86", f.facts["translator"])
        self.assertEqual(f.events["W gfx.hitch"], 16)
        self.assertEqual(f.events["E gpu.shader.fault"], 8)
        self.assertEqual(f.fps_series[0]["fps"], 54.15)
        self.assertEqual(f.black, [37.300335])
        self.assertEqual(f.facts["picture"], {"samples": 1, "lit_samples": 0, "last": {"lit": "0/64"}})
        self.assertTrue(f.recording_started)
        self.assertFalse(f.fatal_event)
        self.assertEqual(f.fatal, [])  # "built without larp" is not a stop line
        self.assertEqual(f.exit, "0")


class FallbackTest(unittest.TestCase):
    def test_a_window_that_failed_is_seen(self):
        r = bench.LogReader(Path("/nonexistent"))
        r.line("E +0000.000000 f-      nativ64-run/3360           gpu.init_failed        type=window "
               "fallback=offscreen src=vk_device_create.cpp:246")
        self.assertTrue(r.facts.window_failed)

    def test_the_log_window_uses_whole_seconds_inside_it(self):
        series = [{"t": float(t), "fps": 30.0 + t, "gpu_ms": 10.0 + t} for t in range(10)]
        w = bench.log_window(series, 2.0, 5.0)
        self.assertEqual(w["samples"], 3)
        self.assertEqual(w["fps_worst_second"], 32.0)
        self.assertEqual(w["gpu_ms_worst_second"], 14.0)


class ScriptedTest(unittest.TestCase):
    def test_the_save_copy_holds_the_title_folders_and_links_the_rest(self):
        with tempfile.TemporaryDirectory() as tmp:
            base, dest = Path(tmp) / "nativ64", Path(tmp) / "copy"
            (base / "game.gamesave" / "u").mkdir(parents=True)
            (base / "game.gamesave" / "u" / "^s^a^r^c0000.sav").write_bytes(b"x")
            (base / "game" / "PersistentLocalStorage").mkdir(parents=True)
            (base / "backups").mkdir()
            (base / "game.photos").mkdir()
            (base / "dlss-nr").mkdir()
            copied = bench.save_copy(base, dest)
            self.assertEqual(sorted(copied), ["game", "game.gamesave"])
            self.assertFalse((dest / "game").is_symlink())
            self.assertTrue((dest / "dlss-nr").is_symlink())
            self.assertFalse((dest / "backups").exists())
            self.assertFalse((dest / "game.photos").exists())
            (dest / "game.gamesave" / "u" / "^s^a^r^c0000.sav").write_bytes(b"autosave")
            self.assertEqual((base / "game.gamesave" / "u" / "^s^a^r^c0000.sav").read_bytes(), b"x")
            self.assertTrue(bench.has_game_save(base))

    def test_settings_alone_are_not_a_save_of_play(self):
        with tempfile.TemporaryDirectory() as tmp:
            base = Path(tmp)
            (base / "game.gamesave" / "u").mkdir(parents=True)
            (base / "game.gamesave" / "u" / "^settings^profile^settings.sav").write_bytes(b"x")
            self.assertFalse(bench.has_game_save(base))

    def test_nav_steps_parse_and_refuse_unknown_ones(self):
        steps = bench.parse_nav("lit:60,wait:2.5,press:a:0.5,log:loading done:30,log:in game,steady:20:600,watch:60")
        self.assertEqual([s.kind for s in steps], ["lit", "wait", "press", "log", "log", "steady", "watch"])
        self.assertEqual((steps[5].limit, steps[5].arg), (20.0, "600"))
        self.assertEqual((steps[2].arg, steps[2].limit), ("A", 0.5))
        self.assertEqual((steps[3].arg, steps[3].limit), ("loading done", 30.0))
        self.assertEqual((steps[4].arg, steps[4].limit), ("in game", 120.0))
        self.assertTrue(bench.parse_nav(bench.DEFAULT_NAV))
        for bad in ("press:Z", "jump:1", "wait:x"):
            with self.assertRaises(ValueError):
                bench.parse_nav(bad)

    def test_the_driver_speaks_the_runners_socket_bytes(self):
        import socket
        with tempfile.TemporaryDirectory() as tmp:
            d = bench.InputDriver(Path(tmp) / "s")
            self.assertFalse(d.press("A"))  # nothing connected yet
            c = socket.socket(socket.AF_UNIX, socket.SOCK_STREAM)
            c.connect(str(d.path))
            for _ in range(50):
                if d.conn:
                    break
                time.sleep(0.05)
            self.assertTrue(d.press("A", 0))
            self.assertTrue(d.stick("RX", 0.3))
            self.assertTrue(d.stick("RX", -1))
            c.settimeout(2)
            data = b""
            while len(data) < 6:
                data += c.recv(16)
            self.assertEqual(data, bytes([0x82, 0x02, 0x42, 38, 0x42, 0x81]))
            d.close()
            c.close()
            self.assertFalse(d.path.exists())


class VariablesTest(unittest.TestCase):
    def test_every_benchmark_shows_the_full_performance_overlay(self):
        once = bench.bench_variables(Path("/tmp/b"))
        self.assertEqual(once["NATIV64_VKX_HUD"], "full")
        self.assertEqual(once["NATIV64_BENCH_DIR"], "/tmp/b")
        self.assertEqual(once["NATIV64_VKX_PERFORMANCE_HISTORY"], "on")


class ApiTest(unittest.TestCase):
    def test_reports_are_listed_newest_first(self):
        with tempfile.TemporaryDirectory() as tmp:
            root = Path(tmp)
            for name, verdict in (("20261216-060000-a", "completed"), ("20261216-070000-b", "stalled")):
                (root / name).mkdir()
                (root / name / "report.json").write_text(json.dumps({"verdict": verdict}))
            (root / "20261216-080000-broken").mkdir()
            (root / "20261216-070000-b.zip").write_bytes(b"")
            got = bench.list_reports(root)
            self.assertEqual([p.name for p, _ in got], ["20261216-070000-b", "20261216-060000-a"])
            self.assertEqual(got[0][1]["verdict"], "stalled")

    def test_options_carry_their_own_cancel_event(self):
        a, b = bench.Options(), bench.Options()
        a.cancel.set()
        self.assertFalse(b.cancel.is_set())


class CompareTest(unittest.TestCase):
    def test_reports_from_folders_and_zips(self):
        report = {"verdict": "completed", "phases_s": {"first_present": 12.5},
                  "window": {"fps_rendered": 58.2, "low_1pct_fps": 40.1, "hitches": 3,
                             "frame_ms": {"p50": 16.7, "p99": 30.0},
                             "telemetry": {"nv0_util_pct": {"mean": 97.0}, "nv0_mem_util_pct": {"mean": 40.0}}},
                  "log": {"facts": {"gpu": {"name": "RTX 3060", "driver": "nvidia 620"},
                                    "swapchain": {"extent": "1920x1080"}}}}
        with tempfile.TemporaryDirectory() as tmp:
            a = Path(tmp) / "a"
            a.mkdir()
            (a / "report.json").write_text(json.dumps(report))
            b = Path(tmp) / "b.zip"
            with zipfile.ZipFile(b, "w") as z:
                z.writestr("b/report.json", json.dumps(report | {"verdict": "stalled"}))
            text = bench.compare([a, b])
        lines = text.splitlines()
        self.assertEqual(len(lines), 3)
        self.assertIn("58.20", lines[1])
        self.assertIn("97.0", lines[1])
        self.assertIn("stalled", lines[2])


class SystemTest(unittest.TestCase):
    def test_no_host_or_user_name(self):
        info = bench.system_info({"XDG_SESSION_TYPE": "wayland", "HOME": "/home/somebody"})
        text = json.dumps(info)
        self.assertNotIn(os.uname().nodename, text)
        self.assertNotIn(os.path.basename(os.path.expanduser("~")), text.replace("\"user\"", ""))
        self.assertEqual(info["session"]["XDG_SESSION_TYPE"], "wayland")


if __name__ == "__main__":
    unittest.main()
