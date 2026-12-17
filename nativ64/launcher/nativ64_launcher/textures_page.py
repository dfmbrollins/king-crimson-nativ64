"""Maintenance > Cached Textures: the runner's inflate store (inflate_store.py).

The switch and the size limit are NATIV64_STORAGE_INFLATE_STORE switches of the table (Settings > Developer shows
the same ones): this page writes the same stored values. The folder is chosen in Maintenance > Folders, like the
other caches. This page also shows the size on disk, the free space, the last run's counts, and deletes the cache.
"""

from __future__ import annotations

import os
from pathlib import Path

from PySide6 import QtWidgets
from PySide6.QtCore import Qt, Signal

from . import inflate_store, theme
from .gui import Label, human_size
from .paths import mask_user
from .prepare import PrepareError


class TexturesPage(QtWidgets.QWidget):
    changed = Signal()  # a stored value changed (Settings follows)

    ABOUT = ("The game unpacks most textures and world data each time it loads them. With cached textures on, "
             "each run keeps what it unpacked on disk, and later loads copy it instead. Nothing to prepare: the "
             "cache fills as you play.")

    def __init__(self, core):
        super().__init__()
        self.core = core
        about = Label(self.ABOUT)
        about.setWordWrap(True)
        self.mode = QtWidgets.QComboBox()
        self.mode.setAccessibleName("Cached textures")
        for value, label in (("", "Auto"), ("1", "On"), ("0", "Off")):
            self.mode.addItem(label, value)
        self.mode.activated.connect(self._mode_picked)
        self.state = Label("")
        self.folder = Label("")
        self.folder.setWordWrap(True)
        self.folder.setTextInteractionFlags(Qt.TextInteractionFlag.TextSelectableByMouse)
        self.limit = QtWidgets.QComboBox()
        self.limit.setAccessibleName("Cached textures size limit")
        self.limit.setEditable(True)
        self.limit.setInsertPolicy(QtWidgets.QComboBox.InsertPolicy.NoInsert)
        sw = core.table.by_id(inflate_store.MAX_VAR)
        for c in sw.choices:
            self.limit.addItem(c.label, c.value)
        self.limit.activated.connect(lambda _i: self.set_limit(self.limit.currentData() or ""))
        self.limit.lineEdit().editingFinished.connect(self._limit_typed)
        self.info = Label("")
        self.info.setWordWrap(True)
        self.info.setTextInteractionFlags(Qt.TextInteractionFlag.TextSelectableByMouse)
        self.last = Label("")
        self.last.setWordWrap(True)
        self.status = Label("")
        self.status.setWordWrap(True)
        self.delete_btn = QtWidgets.QPushButton("Delete cached textures…")
        self.delete_btn.clicked.connect(self.confirm_delete)

        mode_row = QtWidgets.QHBoxLayout()
        mode_row.addWidget(self.mode)
        mode_row.addWidget(self.state, 1)
        form = QtWidgets.QFormLayout()
        form.addRow("<b>Cached textures</b>", mode_row)
        form.addRow("<b>Folder</b>", self.folder)
        form.addRow("<b>Size limit</b>", self.limit)
        form.addRow("<b>On disk</b>", self.info)
        form.addRow("<b>Last run</b>", self.last)
        bar = QtWidgets.QHBoxLayout()
        bar.addWidget(self.status, 1)
        bar.addWidget(self.delete_btn)
        lay = QtWidgets.QVBoxLayout(self)
        lay.addWidget(about)
        lay.addLayout(form)
        lay.addStretch(1)
        lay.addLayout(bar)
        self.refresh()

    def _stored(self, var: str) -> str:
        return (self.core.store.values().get(var) or "").strip()

    def _set(self, var: str, value: str) -> None:
        self.core.store.set_many({var: value})
        self.changed.emit()
        self.refresh()

    def refresh(self) -> None:
        t = self.core.texture_store()
        self.mode.setCurrentIndex(max(0, self.mode.findData(self._stored(inflate_store.VAR))))
        state = t.state
        if t.source == "extra":
            state += " (set in Extra variables)"
        self.state.setText(state)
        custom = bool(self.core.paths.folders.get("textures"))
        self.folder.setText((mask_user(str(t.folder)) if t.folder else "no folder")
                            + (" (chosen in Maintenance > Folders)" if custom
                               else ". Choose another drive in Maintenance > Folders."))
        limit = self._stored(inflate_store.MAX_VAR)
        i = self.limit.findData(limit)
        if i >= 0:
            self.limit.setCurrentIndex(i)
        else:
            self.limit.setEditText(limit)
        u = inflate_store.usage(t.folder) if t.folder else inflate_store.Usage()
        free = inflate_store.free_bytes(t.folder) if t.folder else None
        cap = "read only" if t.max_bytes == 0 else human_size(t.max_bytes)
        where = mask_user(str(t.folder)) if t.folder else "no folder"
        self.info.setText(f"{where}: {human_size(u.bytes)} in {u.segments} files. Limit {cap}. "
                          + (f"{human_size(free)} free on that drive." if free is not None else "Free space unknown."))
        counts = self.core.last_texture_counts()
        if counts is None:
            self.last.setText("No run with cached textures yet.")
        else:
            text = (f"{counts.hits} reads from the cache ({counts.hit_mib} MB), {counts.written} written "
                    f"({counts.written_mib} MB), {counts.dropped} dropped")
            self.last.setText(text + (f", {counts.note}." if counts.note else "."))
        self.delete_btn.setEnabled(u.bytes > 0)

    def _mode_picked(self, _index: int) -> None:
        self._set(inflate_store.VAR, self.mode.currentData() or "")

    def _limit_typed(self) -> None:
        text = self.limit.currentText().strip()
        for i in range(self.limit.count()):
            if self.limit.itemText(i) == text:
                return self.set_limit(self.limit.itemData(i) or "")
        self.set_limit(text.removesuffix("GB").strip())

    def set_limit(self, value: str) -> None:
        if value and not value.isdigit():
            self.status.setText("Type the size limit as a whole number of GB.")
            self.status.setStyleSheet(f"color: {theme.ORANGE}")
            self.refresh()
            return
        self.status.setText("")
        self._set(inflate_store.MAX_VAR, value)

    def confirm_delete(self) -> None:
        t = self.core.texture_store()
        if not t.folder:
            return
        size = inflate_store.usage(t.folder).bytes
        prompt = (f"Delete the cached textures in {t.folder} ({human_size(size)})?\n\n"
                  "The game files are not touched. With cached textures on, the next runs fill the cache again.")
        buttons = QtWidgets.QMessageBox.StandardButton
        if QtWidgets.QMessageBox.question(self, "Delete cached textures?", mask_user(prompt),
                                          buttons.Yes | buttons.Cancel, buttons.Cancel) != buttons.Yes:
            return
        try:
            freed = self.core.delete_texture_store()
            self.status.setStyleSheet("")
            self.status.setText(f"Deleted {human_size(freed)} of cached textures.")
        except PrepareError as e:
            self.status.setStyleSheet(f"color: {theme.ORANGE}")
            self.status.setText(str(e))
        self.refresh()
