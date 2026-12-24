"""English and Spanish text for the portable setup wizard. Own work: djultra64.

The installer, the ISO reader and the resource preparer raise or report fixed
English or Spanish strings. They are translated here, at display time, so the
wizard can change language without restarting an installation.
"""
from __future__ import annotations

import errno
import re

LANGUAGES = ('en', 'es')


def system_language(locale=None) -> str:
    """Spanish when it is the preferred system language; English otherwise."""
    if locale is None:
        from PySide6.QtCore import QLocale
        locale = QLocale.system()
    preferred = locale.uiLanguages()
    name = preferred[0] if preferred else locale.name()
    return 'es' if re.split('[-_.]', name)[0].lower() == 'es' else 'en'


# key: (English, Spanish)
TEXT = {
    'window_title': ('Max Spin · Portable setup', 'Max Spin · Instalación portable'),
    'subtitle': ('Your game, files and saves in one folder.',
                 'Tu juego, tus archivos y tus partidas en una sola carpeta.'),
    'language': ('Language / Idioma:', 'Language / Idioma:'),
    'source_heading': ('1 · Choose your Top Spin USA ISO', '1 · Elige tu ISO de Top Spin USA'),
    'source_help': ('Select the ISO or XISO of Top Spin (USA) (En,Fr,De) for original Xbox, MS-053. '
                    'If you already extracted the disc, choose the folder containing default.xbe.',
                    'Selecciona la ISO o XISO de Top Spin (USA) (En,Fr,De) para Xbox original, MS-053. '
                    'Si ya extrajiste el disco, elige la carpeta que contiene default.xbe.'),
    'source_placeholder': ('Top Spin (USA) (En,Fr,De).iso', 'Top Spin (USA) (En,Fr,De).iso'),
    'extract_archive': ('Extract your archive first, then choose the Top Spin USA .iso file.',
                        'Extrae el archivo comprimido y luego selecciona el archivo .iso de Top Spin USA.'),
    'source_name': ('Original Xbox ISO or game folder', 'ISO o carpeta original de Xbox'),
    'browse_iso': ('Choose ISO…', 'Elegir ISO…'),
    'browse_source_folder': ('Choose folder…', 'Elegir carpeta…'),
    'browse': ('Browse…', 'Examinar…'),
    'continue': ('Continue', 'Continuar'),
    'destination_heading': ('2 · Choose the portable folder', '2 · Elige la carpeta portable'),
    'destination_help': ('Choose a new folder. Max Spin will keep the game, saves and settings there.',
                         'Elige una carpeta nueva. Max Spin guardará aquí el juego, las partidas '
                         'y la configuración.'),
    'destination_placeholder': ('Path to the new MaxSpin folder', 'Ruta de la nueva carpeta MaxSpin'),
    'destination_name': ('Portable folder', 'Carpeta portable'),
    'back': ('Back', 'Atrás'),
    'prepare': ('Set up Max Spin', 'Preparar Max Spin'),
    'progress_heading': ('Setting up Max Spin', 'Preparando Max Spin'),
    'ready_heading': ('Setup complete', 'Instalación completada'),
    'failed_heading': ('Setup failed', 'Error de instalación'),
    'launch_failed_heading': ('Launch failed', 'Error de inicio'),
    'cancelled_heading': ('Setup cancelled', 'Instalación cancelada'),
    'preparing_folder': ('Preparing the portable folder…', 'Preparando la carpeta portable…'),
    'cancel': ('Cancel', 'Cancelar'),
    'retry': ('Review and retry', 'Revisar y reintentar'),
    'play': ('Play', 'Jugar'),
    'stage_extract': ('Extracting your ISO…', 'Extrayendo tu ISO…'),
    'stage_extract_folder': ('Copying your game files…', 'Copiando los archivos de tu juego…'),
    'stage_copy': ('Copying Max Spin…', 'Copiando Max Spin…'),
    'stage_prepare': ('Preparing game resources…', 'Preparando los recursos del juego…'),
    'stage_validate': ('Checking your game…', 'Comprobando tu juego…'),
    'stage_complete': ('Max Spin is ready.', 'Max Spin está listo.'),
    'stage_other': ('Preparing Max Spin…', 'Preparando Max Spin…'),
    'completed': ('Max Spin is ready. You can move this folder whenever you like.',
                  'Max Spin está listo. Puedes mover esta carpeta cuando quieras.'),
    'failed': ('Max Spin could not be set up. {error}\nCheck your ISO or game folder, free space and '
               'folder permissions, then try again.',
               'No se pudo preparar Max Spin. {error}\nRevisa la ISO o carpeta del juego, el espacio '
               'disponible y los permisos de la carpeta; vuelve a intentarlo.'),
    'cancelled': ('Setup cancelled. You can review the game source and folder, then try again.',
                  'Instalación cancelada. Puedes revisar el juego de origen y la carpeta para volver a intentarlo.'),
    'cancelling': ('Cancelling and cleaning up the unfinished installation…',
                   'Cancelando y limpiando la instalación incompleta…'),
    'launch_failed': ('Max Spin could not start. {error}\nMake sure the portable folder still has all '
                      'its files, then press Play again.',
                      'No se pudo iniciar Max Spin. {error}\nComprueba que la carpeta portable conserva '
                      'todos sus archivos y vuelve a pulsar Jugar.'),
    'need_source': ('Choose your original Xbox ISO or game folder to continue.',
                    'Elige la ISO o la carpeta original de Xbox para continuar.'),
    'need_destination': ('Choose a new folder for Max Spin.',
                         'Elige una carpeta nueva para guardar Max Spin.'),

    'pick_destination': ('Choose the portable folder', 'Elige la carpeta portable'),
    'pick_iso': ('Choose your original Xbox ISO', 'Elige tu ISO original de Xbox'),
    'pick_folder': ('Choose your extracted game folder', 'Elige la carpeta extraída del juego'),
    'up': ('Up', 'Subir'),
    'go': ('Go', 'Ir'),
    'location': ('Current location', 'Ubicación actual'),
    'jump': ('Go to a drive or folder…', 'Ir a una unidad o carpeta…'),
    'home': ('Home folder', 'Carpeta personal'),
    'column_name': ('Name', 'Nombre'),
    'column_type': ('Type', 'Tipo'),
    'column_size': ('Size', 'Tamaño'),
    'type_folder': ('Folder', 'Carpeta'),
    'type_iso': ('Xbox image', 'Imagen Xbox'),
    'type_program': ('Xbox program', 'Programa Xbox'),
    'field_destination': ('Portable folder (new or empty):', 'Carpeta portable (nueva o vacía):'),
    'field_iso': ('Xbox ISO:', 'ISO de Xbox:'),
    'field_folder': ('Game folder (leave blank to use the one shown above):',
                     'Carpeta del juego (déjalo vacío para usar la de arriba):'),
    'choose_destination': ('Choose folder', 'Elegir carpeta'),
    'choose_iso': ('Choose ISO', 'Elegir ISO'),
    'choose_folder': ('Use this game folder', 'Usar esta carpeta'),
    'error_list': ('That folder cannot be read. Check its permissions or choose another one.',
                   'No se puede leer esa carpeta. Comprueba sus permisos o elige otra.'),
    'error_open': ('That folder cannot be opened. Check the path and permissions.',
                   'No se puede abrir esa carpeta. Comprueba la ruta y los permisos.'),
    'error_name': ('Type a name for the folder.', 'Escribe el nombre de la carpeta.'),
    'error_no_iso': ('Choose your original Xbox ISO.', 'Elige la ISO original de Xbox.'),
    'error_bad_iso': ('Select an ISO file that exists and can be read.',
                      'Selecciona un archivo ISO que exista y se pueda leer.'),
    'error_occupied': ('That folder already has files. Choose a new or empty folder.',
                       'Esa carpeta contiene archivos. Elige una carpeta nueva o vacía.'),
    'error_not_game': ('That folder has no default.xbe. Choose the folder with the extracted game files.',
                       'Esa carpeta no tiene default.xbe. Elige la carpeta con los archivos extraídos '
                       'del juego.'),

    'damaged_iso': ('The Xbox ISO looks damaged or incomplete. Copy or dump your disc again.',
                    'La ISO de Xbox parece dañada o incompleta. Vuelve a copiar o volcar tu disco.'),
    'bad_names': ('The game contains unexpected or duplicate file names. Use an unmodified copy of your disc.',
                  'El juego contiene nombres de archivo inesperados o duplicados. Usa una copia sin '
                  'modificar de tu disco.'),
    'linked_folder': ('Choose a local folder without links or redirections. On Windows, try C:\\MaxSpin outside OneDrive.',
                      'Elige una carpeta local sin enlaces ni redirecciones. En Windows, prueba C:\\MaxSpin fuera de OneDrive.'),
    'source_changed': ('The game files changed while they were being copied. Close other programs using '
                       'them and try again.',
                       'Los archivos del juego cambiaron durante la copia. Cierra otros programas que '
                       'los usen y vuelve a intentarlo.'),
    'package_damaged': ('The Max Spin package is damaged. Extract the downloaded package again.',
                        'El paquete de Max Spin está dañado. Vuelve a extraer el paquete descargado.'),
    'game_differs': ('Your game files differ from the supported Xbox edition of Top Spin, or are damaged.',
                     'Tus archivos no coinciden con la edición de Top Spin para Xbox compatible, o están '
                     'dañados.'),
    'disk_full': ('There is not enough disk space. Free up space or choose another drive.',
                  'No hay espacio suficiente en el disco. Libera espacio o elige otra unidad.'),
    'access_denied': ('Access was denied. Choose a folder you can write to, such as one inside your '
                      'user folder.',
                      'Acceso denegado. Elige una carpeta en la que puedas escribir, por ejemplo dentro '
                      'de tu carpeta personal.'),
    'read_only': ('That drive is read-only. Choose another destination.',
                  'Esa unidad es de solo lectura. Elige otro destino.'),
    'file_missing': ('A required file was not found. Extract the whole Max Spin package and keep its '
                     'files together.',
                     'Falta un archivo necesario. Extrae el paquete completo de Max Spin y mantén juntos '
                     'sus archivos.'),
    'in_use': ('Another program is using a file. Close it and try again.',
               'Otro programa está usando un archivo. Ciérralo y vuelve a intentarlo.'),
    'path_long': ('The path is too long. Choose a shorter folder, for example C:\\MaxSpin.',
                  'La ruta es demasiado larga. Elige una carpeta más corta, por ejemplo C:\\MaxSpin.'),
    'blocked': ('Windows blocked a Max Spin program. Check your antivirus or app control history.',
                'Windows bloqueó un programa de Max Spin. Revisa el historial del antivirus o del '
                'control de aplicaciones.'),
    'read_error': ('The drive reported a read or write error. Check the disk and try again.',
                   'La unidad informó un error de lectura o escritura. Revisa el disco y vuelve a intentarlo.'),
}


def text(language: str, key: str, **values) -> str:
    template = TEXT[key][LANGUAGES.index(language)]
    return template.format(**values) if values else template


# Fixed messages from the installer: source -> (English, Spanish).
_SPANISH_SOURCES = {
    'Elige otra carpeta para instalar el juego, fuera del paquete descargado.':
        'Choose another folder for the game, outside the downloaded package.',
    'La carpeta elegida contiene archivos. Elige una carpeta vacía.':
        'The selected folder already has files. Choose an empty folder.',
    'La carpeta que contiene el destino no existe.':
        'The folder that should contain the destination does not exist.',
    'El paquete está incompleto. Descarga el paquete completo de Max Spin.':
        'The package is incomplete. Download the complete Max Spin package.',
    'El paquete contiene una ruta inválida.': 'The package contains an invalid path.',
    'Este paquete no incluye el instalador portátil completo.':
        'This package does not include the complete portable installer.',
    'Instalación cancelada.': 'Setup cancelled.',
    'Un recurso preparado contiene una redirección de carpetas.':
        'A prepared resource contains a folder redirection.',
    'Un recurso preparado apunta fuera de la instalación.':
        'A prepared resource points outside the installation.',
    'Elige un destino fuera de la carpeta del juego original.':
        'Choose a destination outside the original game folder.',
    'La carpeta de destino cambió. Elige una carpeta vacía.':
        'The destination folder changed. Choose an empty folder.',
    'La instalación está incompleta.': 'The installation is incomplete.',
    'Plataforma no compatible.': 'This platform is not supported.',
    'Argumentos incorrectos. Abre Max Spin sin opciones.':
        'Invalid arguments. Open Max Spin without options.',
    'Comprobando la ISO y el paquete…': 'Checking your game and the package…',
    'Copiando Max Spin…': 'Copying Max Spin…',
    'Preparando los recursos del juego…': 'Preparing game resources…',
    'Preparando los sombreadores de Vulkan…': 'Preparing Vulkan shaders…',
    'Max Spin está listo para jugar.': 'Max Spin is ready to play.',
    'Preparando los menús…': 'Preparing menus…',
    'Preparando los gráficos de la interfaz…': 'Preparing interface graphics…',
    'Adaptando la interfaz a PC…': 'Adapting the interface for PC…',
    'Comprobando los recursos preparados…': 'Checking prepared resources…',
}

# English sources are shown through a practical message in both languages.
_ENGLISH_SOURCES = {
    'path_long': ('Installation path too long',),
    'damaged_iso': (
        'Truncated Xbox ISO extent', 'Xbox ISO changed or was truncated while reading',
        'Xbox ISO extent lies outside the image', 'Invalid Xbox volume descriptor footer',
        'Invalid Xbox root directory extent', 'Xbox directory exceeds safe parsing limits',
        'Cyclic or aliased Xbox directory table', 'Xbox directory tables exceed safe parsing limits',
        'Cyclic or shared Xbox directory tree pointer', 'Xbox directory pointer is outside its table',
        'Invalid Xbox directory padding pointer', 'Truncated Xbox directory record',
        'Truncated or sector-crossing Xbox directory filename',
        'Xbox image exceeds safe entry or path-depth limits', 'Overlapping Xbox directory records',
        'Overlapping Xbox file or directory extents', 'Xbox ISO was truncated during extraction'),
    'bad_names': (
        'Unsafe or ambiguous filename in Xbox ISO', 'Duplicate or case-aliased Xbox filename',
        'Unexpected Xbox filename in the game folder', 'Too many files in the game folder'),
    'linked_folder': (
        'Elige una carpeta local sin enlaces ni redirecciones.',
        'Use a plain extracted game folder without links', 'Extraction path contains a link or non-directory',
        'cache root cannot be a symlink', 'build directory must be an existing plain directory'),
    'source_changed': ('Game folder changed during import', 'Game file changed during import'),
    'package_damaged': (
        'expected the documented CC0 controller artwork',
        'generated menu does not match the compiled resource guards',
        'generated UI layout does not match the compiled resource guards',
        'build manifest already exists; use a new build directory'),
}

_EXACT = {source: (english, source) for source, english in _SPANISH_SOURCES.items()}
_EXACT.update({source: TEXT[key] for key, sources in _ENGLISH_SOURCES.items() for source in sources})
_EXACT['Not a supported original Xbox ISO (XISO or XGD1)'] = (
    'This is not a supported ISO of an original Xbox disc (XISO or XGD1). Compressed files and '
    'Xbox 360 images do not work.',
    'No es una ISO admitida de un disco de Xbox original (XISO o XGD1). No sirven archivos '
    'comprimidos ni imágenes de Xbox 360.')
_EXACT['Extract the archive before choosing the ISO.'] = TEXT['extract_archive']
_EXACT['European edition detected. Select Top Spin USA (MS-053).'] = (
    'This is the European edition. Select the Top Spin (USA) (En,Fr,De) ISO for original Xbox (MS-053).',
    'Esta es la edición europea. Selecciona la ISO de Top Spin (USA) (En,Fr,De) para Xbox original (MS-053).')
_EXACT['Xbox ISO must be a regular file'] = TEXT['error_bad_iso']
_EXACT['Checking the saved copy'] = ('Checking the saved copy', 'Comprobando la copia guardada')
_EXACT['Max Spin is already running.'] = ('Max Spin is already running.', 'Max Spin ya está en ejecución.')
_EXACT['Session locking unavailable'] = (
    'Warning: file locking unavailable. Run only one Max Spin game or setup at a time.',
    'Aviso: no se pueden bloquear archivos. Ejecuta solo una partida o instalación de Max Spin a la vez.')
_EXACT['The prepared game is missing. Run Easy Setup again.'] = (
    'The prepared game is missing. Run Easy Setup again.',
    'Falta el juego preparado. Vuelve a ejecutar la instalación sencilla (Easy Setup).')

# Messages followed by a file or nested detail: prefix -> (English, Spanish).
_PREFIXES = {
    'Max Spin stopped. See Logs/MaxSpin.log. Exit code: ': (
        'Max Spin stopped. See Logs/MaxSpin.log. Exit code: ',
        'Max Spin se detuvo. Consulta Logs/MaxSpin.log. Código de salida: '),
    'Not enough space (required / available): ': (
        'Not enough space (required / available): ', 'Falta espacio (necesario / disponible): '),
    'Expected a regular file at ': ('Expected a regular file at ', 'Se esperaba un archivo normal en '),
    'Falta un archivo de Top Spin USA (MS-053): ': (
        'A required Top Spin USA (MS-053) file is missing. Check the disc or folder for ',
        'Falta un archivo de Top Spin USA (MS-053). Revisa el disco o la carpeta y busca '),
    'Este archivo difiere de Top Spin USA (MS-053) sin modificar: ': (
        'Use an unmodified Top Spin USA (MS-053) disc. This file differs from the original: ',
        'Usa el disco de Top Spin USA (MS-053) sin modificar. Este archivo difiere del original: '),
    'No se pudo iniciar Max Spin: ': ('Max Spin could not start: ', 'No se pudo iniciar Max Spin: '),
    'El paquete está incompleto o dañado: ': (
        'The package is incomplete or damaged. Extract the downloaded Max Spin package again: ',
        'El paquete está incompleto o dañado. Vuelve a extraer el paquete de Max Spin: '),
    'El paquete cambió o está dañado: ': (
        'The package changed or is damaged: ', 'El paquete cambió o está dañado: '),
    'Preparando los controles: ': ('Preparing controls: ', 'Preparando los controles: '),
    'Extraction destination already exists: ': (
        'The destination already exists: ', 'El destino ya existe: '),
}
for _source, _key in (
        ('expected a regular non-symlink file: ', 'linked_folder'),
        ('resource output already exists: ', 'package_damaged'),
        ('controller artwork identity mismatch: ', 'package_damaged'),
        ('not a native executable: ', 'package_damaged'),
        ('missing original executable: ', 'game_differs'),
        ('Original UI archive differs: ', 'game_differs')):
    _PREFIXES[_source] = tuple(sentence + ' ' for sentence in TEXT[_key])

_SYSTEM_CODES = {
    'Errno': {errno.ENOSPC: 'disk_full', getattr(errno, 'EDQUOT', errno.ENOSPC): 'disk_full',
              errno.EACCES: 'access_denied', errno.EPERM: 'access_denied', errno.EROFS: 'read_only',
              errno.ENOENT: 'file_missing', errno.ENAMETOOLONG: 'path_long', errno.EIO: 'read_error'},
    'WinError': {2: 'file_missing', 3: 'file_missing', 5: 'access_denied', 19: 'read_only',
                 23: 'read_error', 32: 'in_use', 33: 'in_use', 39: 'disk_full', 112: 'disk_full',
                 206: 'path_long', 225: 'blocked', 1260: 'blocked', 4551: 'blocked'},
}


def is_known(message: str) -> bool:
    return message in _EXACT or message.startswith(tuple(_PREFIXES))


def translate_message(language: str, message: str) -> str:
    """Translate installer text; unknown text and file paths pass through."""
    index = LANGUAGES.index(language)
    if message in _EXACT:
        return _EXACT[message][index]
    for prefix, translated in _PREFIXES.items():
        if message.startswith(prefix):
            return translated[index] + translate_message(language, message[len(prefix):])
    system = re.match(r'\[(Errno|WinError) (\d+)\]', message)
    if system:
        key = _SYSTEM_CODES[system[1]].get(int(system[2]))
        if key:
            # Keep the system's own line: it names the affected file.
            return text(language, key) + '\n' + message
    return message
