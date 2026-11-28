#!/bin/sh
# Beasts & Bumpkins multiplayer - opens the Linux launcher window (needs python3 and python3-tk).
cd "$(dirname "$0")" || exit 1
if ! python3 -c 'import tkinter' 2>/dev/null; then
  echo "Python Tk is missing: install python3-tk (Debian/Ubuntu) or python3-tkinter (Fedora)."
  echo "Without a window: python3 linux/bbmp.py --help"
  exit 1
fi
exec python3 linux/bbmp_gui.py "$@"
