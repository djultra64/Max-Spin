"""Desktop-only integration fixtures for the optional interactive wizard. djultra64."""
import os

import pytest


@pytest.fixture
def native_desktop():
    if os.environ.get('MAXSPIN_TEST_DESKTOP') != 'hardware':
        pytest.skip('requires an isolated hardware-accelerated desktop')
    platform = os.environ.get('QT_QPA_PLATFORM', '').lower().split(':', 1)[0]
    if platform not in ('', 'windows', 'xcb', 'wayland'):
        pytest.fail('use a native desktop platform for the graphical installer tests')


@pytest.fixture
def qt(native_desktop):
    from PySide6.QtWidgets import QApplication
    from PySide6.QtCore import QCoreApplication, QEvent
    app = QApplication.instance() or QApplication([])
    yield app
    app.processEvents()
    for widget in app.topLevelWidgets():
        widget.close()
        worker = getattr(widget, 'worker', None)
        if worker is not None and worker.isRunning():
            worker.stop_requested.set()
            assert worker.wait(5000), 'installation worker did not stop during cleanup'
        widget.deleteLater()
    QCoreApplication.sendPostedEvents(None, QEvent.Type.DeferredDelete)
