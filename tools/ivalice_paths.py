"""Local folder locations for development tools, kept out of the source tree.

Every location can be set by an environment variable or by a per-user JSON file
(not part of the repository):
  Windows: %APPDATA%/ProjectIvalice/paths.json
  Linux:   ~/.config/project-ivalice/paths.json
with keys "private_home", "devboot", "rom", "ndsrecomp" and "pause_file".
Without either, generic folders under the user's home directory are used.
"""
import json
import os
from pathlib import Path


def _config_file():
    if os.name == 'nt':
        base = Path(os.environ.get('APPDATA', Path.home() / 'AppData/Roaming'))
        return base / 'ProjectIvalice' / 'paths.json'
    return Path(os.environ.get('XDG_CONFIG_HOME', Path.home() / '.config')) / 'project-ivalice' / 'paths.json'


def _load():
    try:
        data = json.loads(_config_file().read_text(encoding='utf-8'))
        return data if isinstance(data, dict) else {}
    except (OSError, ValueError):
        return {}


_CONFIG = _load()


def _pick(key, env, default):
    value = os.environ.get(env) or _CONFIG.get(key)
    return Path(value) if value else default


PRIVATE_HOME = _pick('private_home', 'IVALICE_PRIVATE_HOME', Path.home() / 'ivalice-private')
DEVBOOT = _pick('devboot', 'IVALICE_DEVBOOT', PRIVATE_HOME / 'DevBoot')
ROM = _pick('rom', 'IVALICE_ROM', PRIVATE_HOME / 'ROMs' / 'FFTA2_USA.nds')
NDSRECOMP = _pick('ndsrecomp', 'IVALICE_NDSRECOMP', Path.home() / 'ndsrecomp')
PAUSE_FILE = _pick('pause_file', 'IVALICE_PAUSE_FILE', PRIVATE_HOME / 'PAUSED.txt')
REPORTS = PRIVATE_HOME / 'Reports'
