"""Builds the single-file Map Workshop page (dist/Map-Workshop.html) from src.html and data.json.

src.html holds the whole application (markup, style, script); data.json holds the object
tables it needs. The page reads the game's own files (VIDEO.BOX, BEASTS.EXE, MISSIONS.BOX)
in the browser at run time: no game data is bundled except these tables.
"""
import os
here = os.path.dirname(os.path.abspath(__file__))
src = open(os.path.join(here, 'src.html'), encoding='utf-8').read()
data = open(os.path.join(here, 'data.json'), encoding='utf-8').read()
assert src.count('__DATA__') == 1
page = src.replace('__DATA__', data)
head = ('<!doctype html>\n<html lang="en">\n<head>\n<meta charset="utf-8">\n'
        '<meta name="viewport" content="width=device-width,initial-scale=1,viewport-fit=cover">\n'
        '<style>:root{color-scheme:dark}body{margin:0}[hidden]{display:none!important}</style>\n'
        '</head>\n<body>\n')
out = os.path.join(here, '..', 'dist', 'Map-Workshop.html')
os.makedirs(os.path.dirname(out), exist_ok=True)
open(out, 'w', encoding='utf-8').write(head + page + '\n</body>\n</html>\n')
print(out, len(page))
