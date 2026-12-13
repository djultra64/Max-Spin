"""Shared path handling for the standalone and managed installers. djultra64."""
import os
from pathlib import Path
import sys


def system_home(path: Path) -> Path:
    """Expand the Bazzite system alias before validating every remaining path component."""
    if sys.platform != 'linux' or '..' in path.parts:
        return path
    home = Path('/home')
    if path == home or not path.is_relative_to(home):
        return path
    try:
        # A user namespace may map the system link's owner to the local or
        # overflow UID. Substitute only this literal system path. Never follow
        # a link-supplied target. Callers check /var/home and each descendant.
        if os.readlink(home) in ('var/home', '/var/home'):
            return Path('/var/home') / path.relative_to(home)
    except OSError:
        pass  # Normal /home directory or unavailable path. Keep the ordinary checks.
    return path
