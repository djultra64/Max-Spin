"""Two-input portable game wizard, in English and Spanish. Own work: djultra64."""
from __future__ import annotations

import os
from pathlib import Path
import tempfile
import threading

from PySide6.QtCore import QCoreApplication, QDir, QEvent, QThread, QTimer, Qt, Signal, Slot
from PySide6.QtWidgets import (
    QApplication, QButtonGroup, QComboBox, QDialog, QHBoxLayout, QLabel, QLineEdit,
    QProgressBar, QPushButton, QStackedWidget, QTreeWidget, QTreeWidgetItem, QVBoxLayout, QWidget,
)

from portable import VERSION, i18n
from portable.xdvdfs import ARCHIVES, DISC_IMAGES


def path_text(edit):
    return edit.text().strip().strip('"')


class PortablePathDialog(QDialog):
    """Read-only Qt browser with no native dialog or persistent settings.

    QFileDialog always saves history via internal QSettings, including when
    DontUseNativeDialog is set. In Windows that writes to the registry. Building
    the picker from plain widgets avoids that side effect on both platforms.
    QFileSystemModel also initializes Windows shell caches while gathering file
    metadata, even with an icon provider override. Read-only pathlib enumeration
    keeps the browser independent of the shell and its profile writes.
    """
    def __init__(self, parent, *, destination: bool, directory: Path,
                 source_folder: bool = False, language: str | None = None):
        super().__init__(parent)
        self.destination = destination
        self.source_folder = source_folder and not destination
        self.language = language or i18n.system_language()
        self.selected_path = None
        self.directory = directory.resolve()
        if not self.directory.is_dir():
            self.directory = Path.cwd()
        kind = 'destination' if destination else 'folder' if self.source_folder else 'iso'
        self.setWindowTitle(self._t('pick_' + kind))
        self.resize(760, 480)
        layout = QVBoxLayout(self)
        navigation = QHBoxLayout()
        up = self._button('up', lambda: self.navigate(self.directory.parent))
        navigation.addWidget(up)
        self.location_edit = QLineEdit(str(self.directory))
        self.location_edit.setAccessibleName(self._t('location'))
        self.location_edit.returnPressed.connect(lambda: self.navigate(Path(path_text(self.location_edit))))
        navigation.addWidget(self.location_edit, 1)
        go = self._button('go', lambda: self.navigate(Path(path_text(self.location_edit))))
        navigation.addWidget(go)
        layout.addLayout(navigation)
        locations = QComboBox()
        locations.addItem(self._t('jump'), '')
        locations.addItem(self._t('home'), str(Path.home()))
        for drive in QDir.drives():
            locations.addItem(drive.absoluteFilePath(), drive.absoluteFilePath())
        locations.activated.connect(lambda index: self.navigate(Path(locations.itemData(index)))
                                    if locations.itemData(index) else None)
        layout.addWidget(locations)
        self.tree = QTreeWidget()
        self.tree.setHeaderLabels([self._t('column_name'), self._t('column_type'), self._t('column_size')])
        self.tree.setRootIsDecorated(False)
        self.tree.setColumnWidth(0, 390)
        self.tree.setSortingEnabled(True)
        self.tree.sortItems(0, Qt.SortOrder.AscendingOrder)
        self.tree.itemClicked.connect(self.select_item)
        self.tree.itemDoubleClicked.connect(self.open_item)
        layout.addWidget(self.tree, 1)
        layout.addWidget(QLabel(self._t('field_' + kind)))
        self.selection_edit = QLineEdit('MaxSpin' if destination else '')
        self.selection_edit.returnPressed.connect(self.accept)
        layout.addWidget(self.selection_edit)
        self.error_label = QLabel('')
        self.error_label.setWordWrap(True)
        layout.addWidget(self.error_label)
        buttons = QHBoxLayout()
        buttons.addStretch(1)
        cancel = self._button('cancel', self.reject)
        choose = self._button('choose_' + kind, self.accept)
        buttons.addWidget(cancel)
        buttons.addWidget(choose)
        layout.addLayout(buttons)
        self.list_directory()

    def _t(self, key):
        return i18n.text(self.language, key)

    def _button(self, key, callback):
        button = QPushButton(self._t(key))
        # Enter in a text field must only act on that field, not also press
        # the dialog's first button and leave the folder just typed.
        button.setAutoDefault(False)
        button.clicked.connect(callback)
        return button

    def list_directory(self):
        self.tree.clear()
        suffixes = () if self.destination else ('.xbe',) if self.source_folder else DISC_IMAGES
        file_type = 'type_program' if self.source_folder else 'type_iso'
        try:
            paths = sorted(self.directory.iterdir(), key=lambda path: path.name.casefold())
            for path in paths:
                is_directory = path.is_dir()
                if not is_directory and path.suffix.lower() not in suffixes:
                    continue
                try:
                    size = '' if is_directory else f'{path.stat().st_size:,} bytes'
                except OSError:
                    size = ''
                item = QTreeWidgetItem([path.name, self._t('type_folder' if is_directory else file_type), size])
                item.setData(0, Qt.ItemDataRole.UserRole, str(path))
                self.tree.addTopLevelItem(item)
        except OSError:
            self.error_label.setText(self._t('error_list'))

    def navigate(self, path):
        path = path.resolve()
        if not path.is_dir():
            self.error_label.setText(self._t('error_open'))
            return
        self.directory = path
        self.location_edit.setText(str(path))
        self.error_label.clear()
        self.list_directory()
        if not self.destination:
            self.selection_edit.clear()

    def select_item(self, item, column):
        path = Path(item.data(0, Qt.ItemDataRole.UserRole))
        if self.destination or (path.is_dir() if self.source_folder else path.is_file()):
            self.selection_edit.setText(path.name)

    def open_item(self, item, column):
        path = Path(item.data(0, Qt.ItemDataRole.UserRole))
        if path.is_dir():
            self.navigate(path)
            if self.destination:
                self.selection_edit.setText('MaxSpin')
        elif not self.destination and not self.source_folder:
            self.selection_edit.setText(path.name)
            self.accept()

    def accept(self):
        name = path_text(self.selection_edit)
        if not name and not self.source_folder:
            self.error_label.setText(self._t('error_name' if self.destination else 'error_no_iso'))
            return
        path = (self.directory / name).absolute()
        if self.source_folder:
            try:
                if not any(child.name.casefold() == 'default.xbe' and child.is_file()
                           for child in path.iterdir()):
                    self.error_label.setText(self._t('error_not_game'))
                    return
            except OSError:
                self.error_label.setText(self._t('error_list'))
                return
        elif not self.destination and path.suffix.lower() in ARCHIVES:
            self.error_label.setText(self._t('extract_archive'))
            return
        elif not self.destination and (not path.is_file() or path.suffix.lower() not in DISC_IMAGES):
            self.error_label.setText(self._t('error_bad_iso'))
            return
        if self.destination:
            try:
                if path.exists() and (not path.is_dir() or any(path.iterdir())):
                    self.error_label.setText(self._t('error_occupied'))
                    return
            except OSError:
                self.error_label.setText(self._t('error_list'))
                return
        self.selected_path = path
        super().accept()


def make_file_dialog(parent, *, destination: bool, directory: Path,
                     source_folder: bool = False, language: str | None = None) -> PortablePathDialog:
    return PortablePathDialog(parent, destination=destination, directory=directory,
                              source_folder=source_folder, language=language)


class InstallThread(QThread):
    # ISO progress counts can exceed Qt's signed 32-bit "int" signal type.
    progress_changed = Signal(str, object, object, str)
    completed = Signal(object)
    failed = Signal(str)
    cancelled = Signal()

    def __init__(self, installer, iso, destination, payload, parent=None):
        super().__init__(parent)
        self.installer = installer
        self.iso, self.destination, self.payload = iso, destination, payload
        self.stop_requested = threading.Event()

    def run(self):
        try:
            root = self.installer(self.iso, self.destination, self.payload,
                                  progress=self.progress_changed.emit,
                                  cancelled=self.stop_requested.is_set)
        except InterruptedError:
            self.cancelled.emit()
        except (ValueError, OSError) as error:
            self.failed.emit(str(error))
        except Exception as error:
            self.failed.emit(f'{type(error).__name__}: {error}')
        else:
            self.completed.emit(root)


class InstallWindow(QWidget):
    def __init__(self, payload: Path, installer=None, launcher=None, initial_error=None, language=None):
        super().__init__()
        if installer is None:
            from portable.install import install
            installer = install
        if launcher is None:
            from portable.app import launch
            launcher = launch
        self.payload = Path(payload).resolve()
        self.installer, self.launcher = installer, launcher
        self.language = language or i18n.system_language()
        # Every translatable string is kept as a renderer, so changing language
        # never rebuilds widgets or disturbs paths, pages or a running install.
        self._texts = {}
        self.worker = None
        self.installed_root = None
        self.source_is_folder = False
        self.close_when_stopped = False
        self._fixed(self, 'window_title', 'setWindowTitle')
        self.resize(650, 360)
        outer = QVBoxLayout(self)
        outer.setContentsMargins(28, 24, 28, 24)
        header = QHBoxLayout()
        title = QLabel(f'Max Spin {VERSION}')
        title.setStyleSheet('font-size: 28px; font-weight: bold;')
        header.addWidget(title)
        header.addStretch(1)
        header.addWidget(self._label('language'))
        self.language_group = QButtonGroup(self)
        self.language_buttons = {}
        for code, name in (('en', 'English'), ('es', 'Español')):
            button = QPushButton(name)
            button.setCheckable(True)
            button.setChecked(code == self.language)
            button.clicked.connect(lambda _checked=False, code=code: self.set_language(code))
            self.language_group.addButton(button)
            self.language_buttons[code] = button
            header.addWidget(button)
        outer.addLayout(header)
        outer.addWidget(self._label('subtitle', wrap=True))
        self.pages = QStackedWidget()
        outer.addWidget(self.pages, 1)
        _, iso_layout = self._page('source_heading')
        iso_layout.addWidget(self._label('source_help', wrap=True))
        self.iso_edit = QLineEdit()
        self._fixed(self.iso_edit, 'source_placeholder', 'setPlaceholderText')
        self._fixed(self.iso_edit, 'source_name', 'setAccessibleName')
        iso_layout.addWidget(self.iso_edit)
        sources = QHBoxLayout()
        sources.addStretch(1)
        self.iso_button = self._button('browse_iso', self.choose_iso)
        self.folder_button = self._button('browse_source_folder', self.choose_folder)
        sources.addWidget(self.iso_button)
        sources.addWidget(self.folder_button)
        iso_layout.addLayout(sources)
        self.next_button = self._button('continue', self.show_destination)
        iso_layout.addWidget(self.next_button)
        _, destination_layout = self._page('destination_heading')
        destination_layout.addWidget(self._label('destination_help', wrap=True))
        self.destination_edit = QLineEdit()
        self._fixed(self.destination_edit, 'destination_placeholder', 'setPlaceholderText')
        self._fixed(self.destination_edit, 'destination_name', 'setAccessibleName')
        row = QHBoxLayout()
        row.addWidget(self.destination_edit, 1)
        row.addWidget(self._button('browse', self.choose_destination))
        destination_layout.addLayout(row)
        controls = QHBoxLayout()
        self.back_button = self._button('back', lambda: self.pages.setCurrentIndex(0))
        self.install_button = self._button('prepare', self.begin_install)
        controls.addWidget(self.back_button)
        controls.addWidget(self.install_button, 1)
        destination_layout.addLayout(controls)
        self.progress_heading, progress_layout = self._page('progress_heading')
        self.status_label = self._label('preparing_folder', wrap=True)
        self.progress_bar = QProgressBar()
        self.progress_bar.setRange(0, 0)
        self.detail_label = QLabel('')
        self.detail_label.setWordWrap(True)
        progress_layout.addWidget(self.status_label)
        progress_layout.addWidget(self.progress_bar)
        progress_layout.addWidget(self.detail_label)
        actions = QHBoxLayout()
        self.cancel_button = self._button('cancel', self.cancel_install)
        self.retry_button = self._button('retry', self.retry)
        self.retry_button.setEnabled(False)
        self.play_button = self._button('play', self.play)
        self.play_button.setEnabled(False)
        self.game = None
        self.play_timer = QTimer(self)
        self.play_timer.timeout.connect(self.poll_game)
        for button in (self.cancel_button, self.retry_button, self.play_button):
            actions.addWidget(button)
        progress_layout.addLayout(actions)
        self.notice = QLabel('')
        self.notice.setWordWrap(True)
        if initial_error:
            self._external(self.notice, initial_error)
        outer.addWidget(self.notice)

    def _t(self, key, **values):
        return i18n.text(self.language, key, **values)

    def _show(self, widget, render, setter='setText'):
        self._texts[widget, setter] = render
        getattr(widget, setter)(render())

    def _fixed(self, widget, key, setter='setText'):
        self._show(widget, lambda: self._t(key), setter)

    def _external(self, widget, message):
        self._show(widget, lambda: i18n.translate_message(self.language, message))

    def _failure(self, key, message):
        self._show(self.status_label, lambda: self._t(
            key, error=i18n.translate_message(self.language, message)))

    def set_language(self, language):
        self.language = language
        self.language_buttons[language].setChecked(True)
        for (widget, setter), render in self._texts.items():
            getattr(widget, setter)(render())

    def _label(self, key, wrap=False):
        label = QLabel()
        label.setWordWrap(wrap)
        self._fixed(label, key)
        return label

    def _button(self, key, callback):
        button = QPushButton()
        self._fixed(button, key)
        button.clicked.connect(lambda _checked=False: callback())
        return button

    def _page(self, heading):
        page = QWidget()
        layout = QVBoxLayout(page)
        layout.setContentsMargins(0, 18, 0, 0)
        label = self._label(heading)
        label.setStyleSheet('font-size: 17px; font-weight: bold;')
        layout.addWidget(label)
        self.pages.addWidget(page)
        return label, layout

    def _choose(self, destination, source_folder=False):
        edit = self.destination_edit if destination else self.iso_edit
        current = path_text(edit)
        if current:
            directory = Path(current).parent
        elif destination:
            # An AppImage's mount and its parent can both be temporary.
            directory = self.payload.parent
            appdir = os.environ.get('APPDIR')
            if appdir and self.payload.is_relative_to(Path(appdir).resolve()):
                image = os.environ.get('APPIMAGE')
                directory = Path(image).parent.resolve() if image else Path.home()
            if (directory.is_relative_to(Path(tempfile.gettempdir()).resolve())
                    or not directory.is_dir() or not os.access(directory, os.W_OK)):
                directory = Path.home()
        else:
            directory = self.payload
        dialog = make_file_dialog(self, destination=destination, directory=directory,
                                  source_folder=source_folder, language=self.language)
        if dialog.exec() == QDialog.DialogCode.Accepted and dialog.selected_path is not None:
            edit.setText(str(dialog.selected_path))
        dialog.deleteLater()

    def choose_iso(self):
        self._choose(False)

    def choose_folder(self):
        self._choose(False, source_folder=True)

    def choose_destination(self):
        self._choose(True)

    def show_destination(self):
        if not path_text(self.iso_edit):
            self._fixed(self.notice, 'need_source')
            return
        source = Path(path_text(self.iso_edit))
        if source.suffix.lower() in ARCHIVES and not source.is_dir():
            self._fixed(self.notice, 'extract_archive')
            return
        self._show(self.notice, lambda: '')
        self.pages.setCurrentIndex(1)

    def begin_install(self):
        if self.worker is not None and self.worker.isRunning():
            return
        destination = path_text(self.destination_edit)
        if not destination:
            self._fixed(self.notice, 'need_destination')
            return
        self._show(self.notice, lambda: '')
        self.pages.setCurrentIndex(2)
        self._fixed(self.progress_heading, 'progress_heading')
        self._fixed(self.status_label, 'preparing_folder')
        self._show(self.detail_label, lambda: '')
        self.progress_bar.setRange(0, 0)
        self.cancel_button.setEnabled(True)
        self.retry_button.setEnabled(False)
        self.play_button.setEnabled(False)
        source = Path(path_text(self.iso_edit))
        self.source_is_folder = source.is_dir()
        self.worker = InstallThread(self.installer, source, Path(destination), self.payload, self)
        self.worker.progress_changed.connect(self.update_progress)
        self.worker.completed.connect(self.install_completed)
        self.worker.failed.connect(self.install_failed)
        self.worker.cancelled.connect(self.install_cancelled)
        self.worker.finished.connect(self.worker_finished)
        self.worker.start()

    @Slot(str, object, object, str)
    def update_progress(self, stage, done, total, detail):
        extract = 'stage_extract_folder' if self.source_is_folder else 'stage_extract'
        stages = {'extract': extract, 'extraction': extract,
                  'copy': 'stage_copy', 'payload': 'stage_copy',
                  'prepare': 'stage_prepare', 'preparation': 'stage_prepare',
                  'validate': 'stage_validate', 'complete': 'stage_complete'}
        self._fixed(self.status_label, stages.get(stage, 'stage_other'))
        self._external(self.detail_label, detail)
        if total > 0:
            self.progress_bar.setRange(0, 1000)
            self.progress_bar.setValue(max(0, min(1000, int(done * 1000 / total))))
        else:
            self.progress_bar.setRange(0, 0)

    @Slot(object)
    def install_completed(self, root):
        self.installed_root = Path(root)
        self._fixed(self.progress_heading, 'ready_heading')
        self._fixed(self.status_label, 'completed')
        path = str(self.installed_root)
        self._show(self.detail_label, lambda: path)
        self.progress_bar.setRange(0, 100)
        self.progress_bar.setValue(100)
        self.cancel_button.setEnabled(False)
        self.play_button.setEnabled(True)

    @Slot(str)
    def install_failed(self, error):
        self._fixed(self.progress_heading, 'failed_heading')
        self._failure('failed', error)
        self._show(self.detail_label, lambda: '')
        self.progress_bar.setRange(0, 100)
        self.progress_bar.setValue(0)
        self.cancel_button.setEnabled(False)
        self.retry_button.setEnabled(True)

    @Slot()
    def install_cancelled(self):
        self._fixed(self.progress_heading, 'cancelled_heading')
        self._show(self.detail_label, lambda: '')
        self._fixed(self.status_label, 'cancelled')
        self.progress_bar.setRange(0, 100)
        self.progress_bar.setValue(0)
        self.cancel_button.setEnabled(False)
        self.retry_button.setEnabled(True)

    def cancel_install(self):
        if self.worker is not None and self.worker.isRunning():
            self.worker.stop_requested.set()
            self.cancel_button.setEnabled(False)
            self._fixed(self.status_label, 'cancelling')

    def worker_finished(self):
        if self.close_when_stopped:
            self.close()

    def retry(self):
        if self.worker is not None and self.worker.isRunning():
            return
        self._show(self.notice, lambda: '')
        self.pages.setCurrentIndex(0)

    def play(self):
        if self.installed_root is None or not self.play_button.isEnabled():
            return
        self.play_button.setEnabled(False)
        try:
            self.game = self.launcher(self.installed_root)
        except (ValueError, OSError) as error:
            self._fixed(self.progress_heading, 'launch_failed_heading')
            self._failure('launch_failed', str(error))
            self.play_button.setEnabled(True)
            return
        self._fixed(self.progress_heading, 'ready_heading')
        self._fixed(self.status_label, 'completed')
        self.play_timer.start(250 if self.game is not None and os.name == 'posix' else 3000)

    def poll_game(self):
        # The Windows supervisor reports its own startup failures.
        if self.game is not None and os.name == 'posix':
            status = self.game.poll()
            if status is None:
                return
            if status:
                self._fixed(self.progress_heading, 'launch_failed_heading')
                self._external(self.status_label, f'Max Spin stopped. See Logs/MaxSpin.log. Exit code: {status}')
        self.game = None
        self.play_timer.stop()
        self.play_button.setEnabled(True)

    def closeEvent(self, event):
        if self.worker is not None and self.worker.isRunning():
            self.close_when_stopped = True
            self.cancel_install()
            event.ignore()
        else:
            event.accept()


def run(payload: Path, launcher, initial_error=None) -> int:
    application = QApplication.instance() or QApplication(['Max Spin'])
    application.setApplicationName('Max Spin')
    window = InstallWindow(payload, launcher=launcher, initial_error=initial_error)
    window.show()
    try:
        return application.exec()
    finally:
        # Destroy widgets and their completed QThreads while QApplication is
        # alive. Deferring this to Python shutdown crashes Windows after cancel.
        window.deleteLater()
        QCoreApplication.sendPostedEvents(None, QEvent.Type.DeferredDelete)
