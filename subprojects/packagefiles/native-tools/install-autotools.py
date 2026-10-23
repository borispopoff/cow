"""Publish an external subproject's staged prefix during meson install."""
import os
from pathlib import Path
import shutil
import sys
source = Path(sys.argv[1])
destination = Path(os.environ['MESON_INSTALL_DESTDIR_PREFIX'])
shutil.copytree(source, destination, dirs_exist_ok=True, symlinks=True)
