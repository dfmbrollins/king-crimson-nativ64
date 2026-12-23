"""King Crimson's own parts of the launcher: its folder, its shader pack and the settings a first start gets.

`KING_CRIMSON_HOME` (the `King Crimson` start script sets it) is the unpacked release folder. The launcher keeps its
settings in config/ and its state in state/ there, apart from a regular Nativ64. The game's saves stay shared.
"""

from __future__ import annotations

import os
import re
from collections.abc import Iterable
from pathlib import Path

from .settings import AUTO_SETUP, OwnSettings, write_own

HOME = "KING_CRIMSON_HOME"
# NATIV64_VKX_SHADERS' value for the pack in the release's lib/vkx-shaders, wherever the folder is.
PACK = "king-crimson"

RTX50 = re.compile(r"RTX 50[5-9]0")

# What King Crimson is tuned with: a GeForce RTX 5070 at 1920x1080. The pack runs the compute shaders only; the
# renderer translates every graphics stage.
DEFAULTS = {
    "card": "nvidia",
    "NATIV64_VKX_SHADERS": PACK,
    "NATIV64_VKX_CUSTOM_SCOPE": "compute",
    "NATIV64_VKX_SPLIT_GEOMETRY": "on",
    "NATIV64_VKX_RT_POOL_UNALIAS": "on",
    "NATIV64_VKX_RESOLUTION": "1920x1080",
    "NATIV64_VKX_UPSCALER": "dlss",
    "NATIV64_VKX_UPSCALER_SCALE": "0.6666667",
    "NATIV64_VKX_DLSS_RR": "on",
    "NATIV64_VKX_DLSS_FG": "2x",
    "NATIV64_VKX_FG_PACING": "on",
    "NATIV64_VKX_REFLEX": "boost",
    "NATIV64_VKX_FRAME_RATE": "60",
    "NATIV64_XAPU_WORKER": "1",
}


def home(env: dict | None = None) -> Path | None:
    named = (os.environ if env is None else env).get(HOME, "").strip()
    return Path(named) if named else None


def pack_folder(repo: Path) -> str:
    """The release's shader pack, or "off" (Translated) when the folder has none."""
    pack = repo.parent / "lib" / "vkx-shaders"
    return str(pack) if pack.is_dir() else "off"


def first_settings(own_file: Path, models: Iterable[str]) -> bool:
    """On the first start on a GeForce RTX 50-series card: King Crimson's settings, as Custom. Other cards keep
    Settings: Auto, since the pack is for the RTX 50 series. Never touches a settings file that exists."""
    if home() is None or own_file.exists() or not any(RTX50.search(m) for m in models):
        return False
    write_own(own_file, OwnSettings(dict(DEFAULTS), ui={AUTO_SETUP: False}))
    return True
