#!/usr/bin/env bash
# SPDX-License-Identifier: Apache-2.0
# Install local desktop entries only; no root, system packages or audio changes.
set -euo pipefail
root="$(cd -- "$(dirname -- "${BASH_SOURCE[0]}")/.." && pwd -P)"
exec python3 - "$root" "$@" <<'PY'
import os
import pathlib
import sys

root = pathlib.Path(sys.argv[1])
args = sys.argv[2:]
data = pathlib.Path(os.environ.get("XDG_DATA_HOME") or pathlib.Path.home() / ".local/share")
config = pathlib.Path(os.environ.get("XDG_CONFIG_HOME") or pathlib.Path.home() / ".config")
menu = data / "applications" / "ax310-control.desktop"
autostart = config / "autostart" / "ax310-control.desktop"
if args == ["--remove"]:
    for path in (menu, autostart):
        if path.exists():
            path.unlink()
    print("Accesos de AX310 Control retirados. El código y audio se conservan.")
    sys.exit(0)
if args not in ([], ["--menu-only"]):
    sys.exit("Uso: bash scripts/install-desktop.sh [--menu-only|--remove]")

binary = root / "out/build/gcc-release/src/ax310_app"
if not os.access(binary, os.X_OK):
    sys.exit("Primero compila la versión gcc-release.")

# Desktop Entry Exec arguments use double quoting. Escape percent field codes
# and the reserved characters in a quoted executable path.
def exec_arg(text):
    text = text.replace("%", "%%")
    for char in ('\\', '"', '`', '$'):
        text = text.replace(char, '\\' + char)
    # The desktop-entry string layer also interprets backslash escape sequences.
    return '"' + text.replace('\\', '\\\\') + '"'

def write(path, start_minimised):
    path.parent.mkdir(parents=True, exist_ok=True)
    entry = (
        "[Desktop Entry]\n"
        "Type=Application\n"
        "Name=AX310 Control\n"
        "GenericName=Control de audio y botones RGB\n"
        "Comment=AVerMedia Live Streamer AX310 para Linux\n"
        f"Exec={exec_arg(str(binary))}" + (" --start-minimised" if start_minimised else "") + "\n"
        "Icon=audio-card\n"
        "Terminal=false\n"
        "Categories=AudioVideo;Audio;Mixer;\n"
        "StartupNotify=false\n"
    )
    path.write_text(entry, encoding="utf-8")
    print(f"Instalado: {path}")

write(menu, False)
if args == ["--menu-only"]:
    autostart.unlink(missing_ok=True)
else:
    write(autostart, True)
print("Busca AX310 Control en el menú de aplicaciones.")
PY
