"""Bilingual wizard and extracted-folder selection. Own work: djultra64."""
import ast
import errno
from pathlib import Path
import sys
import time

import pytest

ROOT = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(ROOT))


def wait_for(qt, condition):
    deadline = time.monotonic() + 5
    while not condition() and time.monotonic() < deadline:
        qt.processEvents()
        time.sleep(0.005)
    assert condition()


def visible_texts(widget):
    from PySide6.QtWidgets import QAbstractButton, QLabel, QLineEdit
    texts = [widget.windowTitle()]
    for child in widget.findChildren(QLabel) + widget.findChildren(QAbstractButton):
        texts.append(child.text())
    for child in widget.findChildren(QLineEdit):
        texts += [child.placeholderText(), child.accessibleName()]
    return '\n'.join(texts)


class FakeLocale:
    def __init__(self, *languages):
        self.languages = list(languages)

    def uiLanguages(self):
        return self.languages

    def name(self):
        return 'C'


@pytest.mark.parametrize('languages,expected', [
    (('es-MX', 'es'), 'es'), (('es-Latn-ES',), 'es'), (('es_AR',), 'es'),
    (('en-US', 'es-MX'), 'en'), (('fr-FR',), 'en'), (('de-DE',), 'en'), (('et-EE',), 'en'), ((), 'en'),
])
def test_english_unless_the_preferred_system_language_is_spanish(languages, expected):
    from portable.i18n import system_language
    assert system_language(FakeLocale(*languages)) == expected


@pytest.mark.parametrize('language', ['en', 'es'])
def test_supported_edition_visible_before_installation(language):
    from portable.i18n import text
    hint = text(language, 'source_help')
    for name in ('USA', 'MS-053', 'XISO', 'default.xbe'):
        assert name in hint


@pytest.mark.parametrize('language,action', [('en', 'Extract'), ('es', 'Extrae')])
def test_ask_for_disc_not_archive(qt, tmp_path, language, action):
    from portable import ui
    iso = tmp_path/'Top Spin (USA) (En,Fr,De).XISO'
    archive = iso.with_suffix('.7Z')
    for path in (iso, archive):
        path.touch()
    dialog = ui.PortablePathDialog(None, destination=False, directory=tmp_path, language=language)
    names = [dialog.tree.topLevelItem(i).text(0) for i in range(dialog.tree.topLevelItemCount())]
    assert iso.name in names and archive.name not in names
    dialog.selection_edit.setText(str(archive))
    dialog.accept()
    assert dialog.selected_path is None and action in dialog.error_label.text()
    dialog.selection_edit.setText(str(iso))
    dialog.accept()
    assert dialog.selected_path == iso
    window = ui.InstallWindow(tmp_path, language=language)
    window.iso_edit.setText(str(archive))
    window.next_button.click()
    assert window.pages.currentIndex() == 0
    assert action in window.notice.text() and 'USA' in window.notice.text()


@pytest.mark.parametrize('detected,button', [('en', 'Continue'), ('es', 'Continuar')])
def test_wizard_opens_in_detected_language(qt, monkeypatch, tmp_path, detected, button):
    from portable import i18n
    from portable.ui import InstallWindow
    monkeypatch.setattr(i18n, 'system_language', lambda locale=None: detected)
    window = InstallWindow(tmp_path, installer=lambda *a, **k: None)
    assert window.next_button.text() == button
    assert window.language_buttons[detected].isChecked()


def test_both_languages_are_complete_and_placeholders_match():
    from string import Formatter
    from portable.i18n import TEXT
    for key, pair in TEXT.items():
        assert len(pair) == 2 and all(pair), key
        fields = [{name for _, name, _, _ in Formatter().parse(text) if name} for text in pair]
        assert fields[0] == fields[1], key


def test_switching_language_preserves_page_and_paths(qt, tmp_path):
    from portable.ui import InstallWindow
    window = InstallWindow(tmp_path, installer=lambda *a, **k: None, language='en')
    window.show()
    assert window.language_buttons['es'].isVisible() and window.language_buttons['es'].text() == 'Español'
    window.iso_edit.setText('D:/juego')
    window.next_button.click()
    window.destination_edit.setText('D:/MaxSpin')
    window.install_button.setFocus()
    assert 'Choose the portable folder' in visible_texts(window)
    window.language_buttons['es'].click()
    assert window.pages.currentIndex() == 1
    assert (window.iso_edit.text(), window.destination_edit.text()) == ('D:/juego', 'D:/MaxSpin')
    spanish = visible_texts(window)
    assert 'Elige la carpeta portable' in spanish and 'Choose' not in spanish
    window.language_buttons['en'].click()
    english = visible_texts(window)
    assert 'Choose the portable folder' in english and 'Elige' not in english


def test_validation_and_startup_messages_follow_the_language(qt, tmp_path):
    from portable.ui import InstallWindow
    window = InstallWindow(tmp_path, installer=lambda *a, **k: None, language='en',
                           initial_error='No se pudo iniciar Max Spin: La instalación está incompleta.')
    assert window.notice.text() == 'Max Spin could not start: The installation is incomplete.'
    window.set_language('es')
    assert window.notice.text() == 'No se pudo iniciar Max Spin: La instalación está incompleta.'
    window.next_button.click()
    assert 'ISO' in window.notice.text() and 'Elige' in window.notice.text()
    window.set_language('en')
    assert 'ISO' in window.notice.text() and 'Choose' in window.notice.text()


def test_switching_language_during_install_keeps_worker_and_progress(qt, tmp_path):
    from portable.ui import InstallWindow
    import threading
    release = threading.Event()
    calls = []

    def installer(iso, target, payload, progress, cancelled):
        calls.append(iso)
        progress('prepare', 2, 11, 'Preparando los controles: menu')
        assert release.wait(5)
        return target

    window = InstallWindow(tmp_path, installer=installer, language='en')
    window.iso_edit.setText(str(tmp_path / 'original.iso'))
    window.show_destination()
    window.destination_edit.setText(str(tmp_path / 'portable'))
    window.begin_install()
    wait_for(qt, lambda: window.progress_bar.maximum() == 1000)
    try:
        worker = window.worker
        assert window.status_label.text() == 'Preparing game resources…'
        assert window.detail_label.text() == 'Preparing controls: menu'
        window.language_buttons['es'].click()
        assert window.status_label.text() == 'Preparando los recursos del juego…'
        assert window.detail_label.text() == 'Preparando los controles: menu'
        assert window.worker is worker and window.pages.currentIndex() == 2
        assert window.progress_bar.value() == 181
        assert window.cancel_button.isEnabled() and not window.play_button.isEnabled()
    finally:
        release.set()
    wait_for(qt, lambda: window.play_button.isEnabled())
    window.language_buttons['en'].click()
    assert 'ready' in window.status_label.text()
    assert window.detail_label.text() == str(tmp_path / 'portable')
    assert window.play_button.isEnabled() and len(calls) == 1


@pytest.mark.parametrize('error,english,spanish', [
    (ValueError('La carpeta elegida contiene archivos. Elige una carpeta vacía.'),
     'Choose an empty folder', 'Elige una carpeta vacía'),
    (ValueError('El paquete está incompleto o dañado: bin/topspin_menu'),
     'Extract the downloaded Max Spin package again: bin/topspin_menu', 'bin/topspin_menu'),
    (ValueError('Not a supported original Xbox ISO (XISO or XGD1)'),
     'original Xbox disc', 'disco de Xbox original'),
    (ValueError('Truncated Xbox ISO extent'), 'damaged or incomplete', 'dañada o incompleta'),
    (OSError(errno.ENOSPC, 'No space left on device'), 'Free up space', 'Libera espacio'),
    (PermissionError(errno.EACCES, 'Permission denied', 'X:/juego'), 'Access was denied', 'Acceso denegado'),
    (OSError('[WinError 4551] directiva de control de aplicaciones'), 'Windows blocked', 'Windows bloqueó'),
])
def test_practical_errors_are_translated_and_retranslated(qt, tmp_path, error, english, spanish):
    from portable.ui import InstallWindow

    def installer(*args, **kwargs):
        raise error

    window = InstallWindow(tmp_path, installer=installer, language='en')
    window.iso_edit.setText(str(tmp_path / 'original.iso'))
    window.show_destination()
    window.destination_edit.setText(str(tmp_path / 'portable'))
    window.begin_install()
    wait_for(qt, lambda: window.retry_button.isEnabled())
    assert english in window.status_label.text()
    assert window.status_label.text().startswith('Max Spin could not be set up.')
    window.set_language('es')
    assert spanish in window.status_label.text()
    assert window.status_label.text().startswith('No se pudo preparar Max Spin.')
    assert window.retry_button.isEnabled()


def test_progress_heading_tracks_the_result_and_language(qt, tmp_path):
    from portable.ui import InstallWindow
    window = InstallWindow(tmp_path, installer=lambda *a, **k: None, language='en')
    assert window.progress_heading.text() == 'Setting up Max Spin'
    window.install_failed('disk error')
    assert window.progress_heading.text() == 'Setup failed'
    window.set_language('es')
    assert window.progress_heading.text() == 'Error de instalación'
    window.update_progress('copy', 1, 10, 'old filename')
    window.install_cancelled()
    assert window.progress_heading.text() == 'Instalación cancelada'
    assert not window.detail_label.text()
    window.install_completed(tmp_path)
    assert window.progress_heading.text() == 'Instalación completada'
    window.set_language('en')
    assert window.progress_heading.text() == 'Setup complete'
    assert str(tmp_path) == window.detail_label.text()


def test_system_error_keeps_the_affected_path(qt):
    from portable.i18n import translate_message
    message = str(PermissionError(errno.EACCES, 'Permission denied', 'X:/juego/default.xbe'))
    assert 'X:/juego/default.xbe' in translate_message('en', message)


def test_launch_failure_is_translated(qt, tmp_path):
    from portable.ui import InstallWindow

    def launcher(root):
        raise ValueError('La instalación está incompleta.')

    window = InstallWindow(tmp_path, installer=lambda *a, **k: None, launcher=launcher, language='en')
    window.install_completed(tmp_path)
    window.play_button.click()
    assert 'could not start. The installation is incomplete.' in window.status_label.text()
    window.set_language('es')
    assert 'No se pudo iniciar Max Spin. La instalación está incompleta.' in window.status_label.text()


def fixed_messages(path):
    """Literal texts that a shipped module raises or reports as progress."""
    found = []
    for node in ast.walk(ast.parse(path.read_text(encoding='utf-8'))):
        if isinstance(node, ast.Raise) and isinstance(node.exc, ast.Call) and node.exc.args:
            found.append(node.exc.args[0])
        elif isinstance(node, ast.Call) and getattr(node.func, 'id', '') in ('report', 'step') and node.args:
            found.append(node.args[-1])
    texts = []
    for argument in found:
        if isinstance(argument, ast.BinOp):
            argument = argument.left
        if isinstance(argument, ast.JoinedStr):
            argument = argument.values[0]
        if isinstance(argument, ast.Constant) and isinstance(argument.value, str):
            texts.append(argument.value)
    return texts


# Programming-contract errors that no wizard input can produce.
INTERNAL = {'Entry is not a file belonging to this Xbox ISO', 'Read limit must be a nonnegative integer',
            'Expected a game file from this folder', 'Xbox ISO extraction cancelled'}


@pytest.mark.parametrize('relative', ['portable/install.py', 'portable/xdvdfs.py',
                                      'native-linux/tools/setup_game.py'])
def test_every_installer_message_has_a_translation(relative):
    from portable.i18n import is_known
    messages = fixed_messages(ROOT / relative)
    assert messages
    assert [text for text in messages if text not in INTERNAL and not is_known(text)] == []


def test_extracted_folder_picker_requires_the_game_and_writes_nothing(qt, tmp_path):
    from portable.ui import make_file_dialog
    game = tmp_path / 'Top Spin'
    game.mkdir()
    (tmp_path / 'other').mkdir()
    (game / 'Default.XBE').write_bytes(b'x')
    (game / 'readme.txt').write_text('keep')
    before = set(tmp_path.rglob('*'))
    dialog = make_file_dialog(None, destination=False, directory=tmp_path, source_folder=True, language='en')
    dialog.selection_edit.setText('other')
    dialog.accept()
    assert dialog.selected_path is None and 'default.xbe' in dialog.error_label.text()
    dialog.selection_edit.setText('Top Spin')
    dialog.accept()
    assert dialog.selected_path == game
    inside = make_file_dialog(None, destination=False, directory=tmp_path, source_folder=True, language='es')
    inside.navigate(game)
    assert inside.selection_edit.text() == ''
    assert [inside.tree.topLevelItem(i).text(0) for i in range(inside.tree.topLevelItemCount())] == ['Default.XBE']
    inside.select_item(inside.tree.topLevelItem(0), 0)
    inside.accept()
    assert inside.selected_path == game
    assert set(tmp_path.rglob('*')) == before


def test_wizard_folder_button_fills_source_and_installs_from_folder(qt, monkeypatch, tmp_path):
    from PySide6.QtWidgets import QDialog
    from portable import ui
    game = tmp_path / 'extracted'
    game.mkdir()
    (game / 'default.xbe').write_bytes(b'x')
    opened = []

    def choose(dialog):
        opened.append(dialog.source_folder)
        dialog.navigate(game)
        dialog.accept()
        return QDialog.DialogCode.Accepted

    monkeypatch.setattr(ui.PortablePathDialog, 'exec', choose)
    calls = []

    def installer(iso, target, payload, progress, cancelled):
        calls.append(iso)
        progress('extract', 1, 2, 'default.xbe')
        return target

    window = ui.InstallWindow(tmp_path, installer=installer, language='en')
    window.folder_button.click()
    assert opened == [True] and window.iso_edit.text() == str(game)
    window.next_button.click()
    window.destination_edit.setText(str(tmp_path / 'portable'))
    window.begin_install()
    wait_for(qt, lambda: window.play_button.isEnabled())
    assert calls == [game]


def test_folder_source_progress_does_not_claim_to_extract_an_iso(qt, tmp_path):
    from portable.ui import InstallWindow
    window = InstallWindow(tmp_path, installer=lambda *a, **k: None, language='en')
    window.source_is_folder = True
    window.update_progress('extract', 1, 2, 'default.xbe')
    assert window.status_label.text() == 'Copying your game files…'
    window.source_is_folder = False
    window.update_progress('extract', 1, 2, 'default.xbe')
    assert window.status_label.text() == 'Extracting your ISO…'


@pytest.mark.parametrize('destination,source_folder', [(False, False), (True, False), (False, True)])
def test_picker_is_fully_translated(qt, tmp_path, destination, source_folder):
    from portable.ui import make_file_dialog
    dialog = make_file_dialog(None, destination=destination, directory=tmp_path,
                              source_folder=source_folder, language='en')
    english = visible_texts(dialog)
    assert 'Cancel' in english and 'Cancelar' not in english and 'Elige' not in english
    assert dialog.tree.headerItem().text(0) == 'Name'


def test_enter_in_the_location_field_stays_in_the_typed_folder(qt, tmp_path):
    from PySide6.QtCore import Qt
    from PySide6.QtTest import QTest
    from portable.ui import make_file_dialog
    child = tmp_path / 'child'
    child.mkdir()
    dialog = make_file_dialog(None, destination=False, directory=tmp_path, language='en')
    dialog.show()
    dialog.location_edit.setFocus()
    dialog.location_edit.setText(str(child))
    QTest.keyClick(dialog.location_edit, Qt.Key.Key_Return)
    assert dialog.directory == child.resolve()
    dialog.close()
